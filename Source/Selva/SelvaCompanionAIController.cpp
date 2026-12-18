// Selva - compagnon IA : contrôleur (hôte uniquement).

#include "SelvaCompanionAIController.h"
#include "SelvaSkillsComponent.h"

#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaAnimal.h"
#include "SelvaBuildSite.h"
#include "SelvaCharacter.h"
#include "SelvaCombatComponent.h"
#include "SelvaCompanionSettings.h"
#include "SelvaCompanionSubsystem.h"
#include "SelvaDownedComponent.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaLog.h"
#include "SelvaPlayerState.h"
#include "SelvaStructureRecipe.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaTree.h"

namespace
{
	bool IsAliveSurvivor(const ASelvaCharacter* Character)
	{
		const USelvaSurvivalComponent* Survival = IsValid(Character) ? Character->GetSurvival() : nullptr;
		return Survival && !Survival->IsDead() && Character->GetController() != nullptr;
	}

	const USelvaDownedComponent* GetDowned(const AActor* Actor)
	{
		return Actor ? Actor->FindComponentByClass<USelvaDownedComponent>() : nullptr;
	}

	bool IsSiteOpen(const ASelvaBuildSite* Site)
	{
		return IsValid(Site) && !Site->IsPreview() && !Site->IsRemoved() && !Site->IsComplete();
	}

	FName ItemIdFor(ESelvaResource Resource)
	{
		return SelvaResources::GetItemId(Resource);
	}
}

ASelvaCompanionAIController::ASelvaCompanionAIController()
{
	bWantsPlayerState = true; // bûches, nom et personnage passent par le PlayerState, comme pour un joueur
	PrimaryActorTick.bCanEverTick = true;
	bSetControlRotationFromPawnOrientation = false;
	SetGenericTeamId(FGenericTeamId(2)); // survivants (les mutants sont l'équipe 1)
}

ASelvaCompanionAIController* ASelvaCompanionAIController::FromPawn(const AActor* Pawn)
{
	const APawn* AsPawn = Cast<APawn>(Pawn);
	return AsPawn ? Cast<ASelvaCompanionAIController>(AsPawn->GetController()) : nullptr;
}

ASelvaCharacter* ASelvaCompanionAIController::GetCharacter() const
{
	return Cast<ASelvaCharacter>(GetPawn());
}

ASelvaPlayerState* ASelvaCompanionAIController::GetSelvaPlayerState() const
{
	return GetPlayerState<ASelvaPlayerState>();
}

const USelvaSurvivorProfile* ASelvaCompanionAIController::GetProfile() const
{
	if (const USelvaSurvivorProfile* Profile = USelvaSurvivorProfile::GetBuiltIn(SurvivorId))
	{
		return Profile;
	}
	return USelvaSurvivorProfile::GetBuiltIn(TEXT("Elio"));
}

void ASelvaCompanionAIController::SetSurvivor(FName InSurvivorId)
{
	SurvivorId = InSurvivorId;
	if (ASelvaPlayerState* PS = GetSelvaPlayerState())
	{
		PS->SetIsABot(true);
		PS->SetSurvivorId(SurvivorId);
		PS->SetPlayerName(SurvivorId.ToString());
		PS->ForceNetUpdate();
	}
}

void ASelvaCompanionAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	if (ASelvaPlayerState* PS = GetSelvaPlayerState())
	{
		PS->SetIsABot(true);
	}
	if (!SurvivorId.IsNone())
	{
		SetSurvivor(SurvivorId);
	}
	Mode = EMode::Order;
	bFleeing = false;
	bHelpHeld = false;
	bEquippedPreferred = false;
	DecisionTimer = 0.f;
	SetActivity(ESelvaCompanionActivity::Idle);
	PublishState();
}

void ASelvaCompanionAIController::OnUnPossess()
{
	SetHelpHeld(false);
	StopMoving();
	ClearFocus(EAIFocusPriority::Gameplay);
	if (USelvaCompanionSubsystem* Subsystem = USelvaCompanionSubsystem::Get(this))
	{
		Subsystem->ReleaseClaims(this);
	}
	Super::OnUnPossess();
}

ASelvaBuildSite* ASelvaCompanionAIController::GetWorkSite() const
{
	return Cast<ASelvaBuildSite>(WorkSite.Get());
}

// ---------------------------------------------------------------------------------------
// Ordres et état
// ---------------------------------------------------------------------------------------

void ASelvaCompanionAIController::SetOrder(ESelvaCompanionOrder InOrder, APawn* Issuer, const FVector& Point, AActor* Target)
{
	const APawn* Me = GetPawn();
	Order = InOrder;
	OrderIssuer = Issuer;
	OrderTarget = Target;
	OrderPoint = Point;
	bHasOrderPoint = !Point.IsNearlyZero();
	if ((Order == ESelvaCompanionOrder::Wait) && Me)
	{
		OrderPoint = Me->GetActorLocation(); // attendre là où il est
		bHasOrderPoint = true;
	}
	if (Order == ESelvaCompanionOrder::Gather && !bHasOrderPoint)
	{
		OrderPoint = Issuer ? Issuer->GetActorLocation() : (Me ? Me->GetActorLocation() : FVector::ZeroVector);
		bHasOrderPoint = true;
	}
	WorkItem = nullptr;
	WorkSite = Cast<ASelvaBuildSite>(Target);
	ActionTimer = 0.f;
	bAtFollowPlace = false;
	if (Order != ESelvaCompanionOrder::Follow && Order != ESelvaCompanionOrder::Free)
	{
		bHasFollowPlace = false; // il en reprendra une en revenant au suivi
	}
	bReportedIdle = false;
	Blacklist.Reset();
	StopMoving();
	if (USelvaCompanionSubsystem* Subsystem = USelvaCompanionSubsystem::Get(this))
	{
		Subsystem->ReleaseClaims(this);
	}
	RefreshLeader();
	DecisionTimer = 0.f;
	PublishState();
	UE_LOG(LogSelva, Log, TEXT("[Compagnon] %s : ordre %s de %s%s"), *SurvivorId.ToString(), *SelvaCompanions::OrderName(Order),
		*GetNameSafe(Issuer), bHasOrderPoint ? *FString::Printf(TEXT(" (point %s)"), *OrderPoint.ToCompactString()) : TEXT(""));
}

void ASelvaCompanionAIController::SetActivity(ESelvaCompanionActivity NewActivity)
{
	Activity = NewActivity;
}

void ASelvaCompanionAIController::PublishState()
{
	ASelvaPlayerState* PS = GetSelvaPlayerState();
	if (!PS)
	{
		return;
	}
	const uint8 NewOrder = static_cast<uint8>(Order);
	const uint8 NewActivity = static_cast<uint8>(Activity);
	if (PS->CompanionOrder != NewOrder || PS->CompanionActivity != NewActivity)
	{
		PS->CompanionOrder = NewOrder;
		PS->CompanionActivity = NewActivity;
		PS->ForceNetUpdate();
	}
}

void ASelvaCompanionAIController::Notify(const FString& Text) const
{
	UE_LOG(LogSelva, Log, TEXT("[Compagnon] %s : %s"), *SurvivorId.ToString(), *Text);
	if (ASelvaCharacter* Human = Cast<ASelvaCharacter>(OrderIssuer.Get()); Human && Human->IsPlayerControlled())
	{
		Human->Client_ShowNotice(FString::Printf(TEXT("%s : %s"), *SurvivorId.ToString(), *Text));
	}
}

FString ASelvaCompanionAIController::Describe() const
{
	const ASelvaCharacter* Me = GetCharacter();
	const USelvaSurvivalComponent* Survival = Me ? Me->GetSurvival() : nullptr;
	const AActor* Target = Threat.IsValid() ? Threat.Get() : (WorkItem.IsValid() ? WorkItem.Get() : (Patient.IsValid() ? static_cast<AActor*>(Patient.Get()) : WorkSite.Get()));
	return FString::Printf(TEXT("%s (%s) : ordre %s, %s, vie %.0f %%, bûches %d, bâtons %d, pierres %d, cible %s, meneur %s, en %s | ramassés %d, livrés %d, posés au tas %d, coups %d (retenus %d), relevés %d, soins %d, rattrapages %d"),
		*SurvivorId.ToString(), GetProfile() ? *GetProfile()->Role.ToString() : TEXT("?"), *SelvaCompanions::OrderName(Order),
		*SelvaCompanions::ActivityName(Activity), Survival ? Survival->GetHealthPct() * 100.f : 0.f,
		CountCarried(ESelvaResource::Log), CountCarried(ESelvaResource::Stick), CountCarried(ESelvaResource::Stone),
		*GetNameSafe(Target), *GetNameSafe(Leader.Get()), Me ? *Me->GetActorLocation().ToCompactString() : TEXT("-"),
		StatPickedUp, StatDelivered, StatDropped, StatHits, StatHeldBack, StatRevives, StatHeals, StatCatchUps)
		+ FString::Printf(TEXT(" | vitesse %.1f cm/s, accélération %.1f"), Me ? Me->GetVelocity().Size2D() : 0.f,
			Me && Me->GetCharacterMovement() ? Me->GetCharacterMovement()->GetCurrentAcceleration().Size2D() : 0.f);
}

void ASelvaCompanionAIController::RefreshLeader()
{
	auto IsHumanAlive = [](const APawn* Candidate)
	{
		const ASelvaCharacter* Character = Cast<ASelvaCharacter>(Candidate);
		return Character && Character->IsPlayerControlled() && IsAliveSurvivor(Character);
	};
	if (IsHumanAlive(OrderIssuer.Get()))
	{
		Leader = OrderIssuer;
		return;
	}
	const APawn* Me = GetPawn();
	APawn* Best = nullptr;
	float BestDist = TNumericLimits<float>::Max();
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Human = It->Get() ? It->Get()->GetPawn() : nullptr;
		if (Me && IsHumanAlive(Human))
		{
			const float Dist = FVector::Dist(Human->GetActorLocation(), Me->GetActorLocation());
			if (Dist < BestDist)
			{
				BestDist = Dist;
				Best = Human;
			}
		}
	}
	Leader = Best;
}

float ASelvaCompanionAIController::GetHealthPct() const
{
	const ASelvaCharacter* Me = GetCharacter();
	const USelvaSurvivalComponent* Survival = Me ? Me->GetSurvival() : nullptr;
	return Survival ? Survival->GetHealthPct() : 1.f;
}

void ASelvaCompanionAIController::KeepFed(float DeltaSeconds)
{
	// Provisoire : les compagnons se nourrissent seuls (cueillette hors écran), pour ne pas mourir de faim.
	FedTimer -= DeltaSeconds;
	if (FedTimer > 0.f)
	{
		return;
	}
	FedTimer = 5.f;
	if (USelvaSurvivalComponent* Survival = GetCharacter() ? GetCharacter()->GetSurvival() : nullptr)
	{
		if (Survival->GetHungerPct() < 0.5f)
		{
			Survival->Eat(30.f);
		}
		if (Survival->GetThirstPct() < 0.5f)
		{
			Survival->Drink(30.f);
		}
	}
}

// ---------------------------------------------------------------------------------------
// Tick et décision
// ---------------------------------------------------------------------------------------

void ASelvaCompanionAIController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	ASelvaCharacter* Me = GetCharacter();
	if (!Me || !HasAuthority())
	{
		return;
	}
	const USelvaSurvivalComponent* Survival = Me->GetSurvival();
	if (Survival && Survival->IsDead())
	{
		if (Activity != ESelvaCompanionActivity::Dead)
		{
			StopMoving();
			SetHelpHeld(false);
			ClearFocus(EAIFocusPriority::Gameplay);
			SetActivity(ESelvaCompanionActivity::Dead);
		}
		PublishState();
		return;
	}
	const USelvaDownedComponent* Downed = GetDowned(Me);
	if (Downed && Downed->IsIncapacitated())
	{
		StopMoving();
		SetHelpHeld(false);
		Mode = EMode::Order;
		SetActivity(ESelvaCompanionActivity::Downed);
		PublishState();
		return;
	}
	KeepFed(DeltaSeconds);
	DecisionTimer -= DeltaSeconds;
	if (DecisionTimer <= 0.f)
	{
		DecisionTimer = 0.2f;
		RefreshLeader();
		Decide();
	}
	Execute(DeltaSeconds);
	PublishState();
}

void ASelvaCompanionAIController::Decide()
{
	const USelvaSurvivorProfile* Profile = GetProfile();
	const float Now = GetWorld()->GetTimeSeconds();

	// Relève réussie (l'allié s'est relevé pendant qu'il tenait l'aide).
	if (Mode == EMode::Revive && bHelpHeld)
	{
		const ASelvaCharacter* Was = Patient.Get();
		const USelvaDownedComponent* Down = GetDowned(Was);
		if (IsAliveSurvivor(Was) && Down && !Down->IsIncapacitated())
		{
			++StatRevives;
			Notify(FString::Printf(TEXT("j'ai relevé %s"), *GetNameSafe(Was->GetPlayerState())));
			SetHelpHeld(false);
		}
	}
	float ThreatDistance = 0.f;
	AActor* Found = FindThreat(ThreatDistance);
	const float Hp = GetHealthPct();
	if (bFleeing && (Hp >= Profile->ResumeHealthPct || !Found || ThreatDistance > 2500.f))
	{
		bFleeing = false;
	}
	if (!bFleeing && Found && Hp < Profile->FleeHealthPct && ThreatDistance < 1500.f)
	{
		bFleeing = true;
		UE_LOG(LogSelva, Log, TEXT("[Compagnon] %s fuit %s (vie %.0f %%)"), *SurvivorId.ToString(), *Found->GetName(), Hp * 100.f);
	}
	if (bFleeing && Found)
	{
		Mode = EMode::Flee;
		Threat = Found;
		return;
	}
	const float ReviveRange = Order == ESelvaCompanionOrder::Wait ? 1500.f : 4500.f;
	if (ASelvaCharacter* Down = FindDownedAlly(ReviveRange); Down && (!Found || ThreatDistance > 700.f))
	{
		if (Patient.Get() != Down || Mode != EMode::Revive)
		{
			UE_LOG(LogSelva, Log, TEXT("[Compagnon] %s va relever %s"), *SurvivorId.ToString(), *Down->GetName());
		}
		Mode = EMode::Revive;
		Patient = Down;
		Threat = Found;
		return;
	}
	if (Found)
	{
		if (Threat.Get() != Found || Mode != EMode::Fight)
		{
			UE_LOG(LogSelva, Log, TEXT("[Compagnon] %s engage %s à %.0f m"), *SurvivorId.ToString(), *Found->GetName(), ThreatDistance / 100.f);
		}
		Mode = EMode::Fight;
		Threat = Found;
		return;
	}
	if (Now - LastHealTime >= Profile->HealCooldown)
	{
		if (ASelvaCharacter* Hurt = FindWoundedAlly(1500.f))
		{
			Mode = EMode::Heal;
			Patient = Hurt;
			return;
		}
	}
	if (Mode != EMode::Order)
	{
		ClearFocus(EAIFocusPriority::Gameplay);
	}
	Mode = EMode::Order;
	Threat = nullptr;
	Patient = nullptr;
}

void ASelvaCompanionAIController::Execute(float DeltaSeconds)
{
	if (Mode != EMode::Revive)
	{
		SetHelpHeld(false);
	}
	switch (Mode)
	{
	case EMode::Flee: TickFlee(DeltaSeconds); return;
	case EMode::Revive: TickRevive(DeltaSeconds); return;
	case EMode::Fight: TickFight(DeltaSeconds); return;
	case EMode::Heal: TickHeal(DeltaSeconds); return;
	default: break;
	}
	switch (Order)
	{
	case ESelvaCompanionOrder::Follow:
		TickFollow(DeltaSeconds, false);
		break;
	case ESelvaCompanionOrder::Defend:
		TickFollow(DeltaSeconds, true);
		break;
	case ESelvaCompanionOrder::Wait:
	case ESelvaCompanionOrder::MoveTo:
		TickHold(DeltaSeconds, OrderPoint);
		break;
	case ESelvaCompanionOrder::Gather:
	case ESelvaCompanionOrder::Build:
		TickWork(DeltaSeconds);
		break;
	case ESelvaCompanionOrder::Free:
		if (!TickWork(DeltaSeconds))
		{
			TickFollow(DeltaSeconds, false);
		}
		break;
	default:
		break;
	}
}

// ---------------------------------------------------------------------------------------
// Perception simple (hôte) : menaces, alliés à terre ou blessés
// ---------------------------------------------------------------------------------------

AActor* ASelvaCompanionAIController::FindThreat(float& OutDistance) const
{
	const ASelvaCharacter* Me = GetCharacter();
	if (!Me)
	{
		return nullptr;
	}
	const USelvaSurvivorProfile* Profile = GetProfile();
	const APawn* L = Leader.Get();
	float SelfRange = Profile->EngageRange;
	float LeaderRange = Profile->EngageRange * 0.8f;
	switch (Order)
	{
	case ESelvaCompanionOrder::Wait: SelfRange = 700.f; LeaderRange = 0.f; break;
	case ESelvaCompanionOrder::Defend: SelfRange = FMath::Max(Profile->EngageRange, 2500.f); LeaderRange = SelfRange; break;
	case ESelvaCompanionOrder::Free: SelfRange = Profile->EngageRange * 1.2f; break;
	default: break;
	}
	const FVector MyLoc = Me->GetActorLocation();
	const FVector Eye = MyLoc + FVector(0.f, 0.f, 60.f);
	// Un ennemi qui traîne un allié à terre : prioritaire, de loin.
	TSet<const AActor*> Draggers;
	for (TActorIterator<ASelvaCharacter> It(GetWorld()); It; ++It)
	{
		if (const USelvaDownedComponent* Down = GetDowned(*It); Down && Down->GetDragger())
		{
			Draggers.Add(Down->GetDragger());
		}
	}
	auto Visible = [&](const AActor* Target, float Dist)
	{
		if (Dist < 600.f)
		{
			return true;
		}
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaCompanionSight), false, Me);
		Params.AddIgnoredActor(Target);
		return !GetWorld()->LineTraceSingleByChannel(Hit, Eye, Target->GetActorLocation() + FVector(0.f, 0.f, 40.f), ECC_Visibility, Params);
	};
	AActor* Best = nullptr;
	float BestScore = TNumericLimits<float>::Max();
	auto Consider = [&](AActor* Candidate, bool bDragging)
	{
		const float Dist = FVector::Dist(MyLoc, Candidate->GetActorLocation());
		const float LeaderDist = L ? FVector::Dist(L->GetActorLocation(), Candidate->GetActorLocation()) : TNumericLimits<float>::Max();
		const bool bInRange = bDragging ? Dist < 4000.f : (Dist <= SelfRange || LeaderDist <= LeaderRange);
		// Garde la cible engagée un peu plus loin (pas d'hésitation entre deux cibles).
		const bool bCurrent = Candidate == Threat.Get();
		if (!bInRange && !(bCurrent && Dist <= SelfRange * 1.4f))
		{
			return;
		}
		if (!Visible(Candidate, Dist))
		{
			return;
		}
		const float Score = Dist * (bCurrent ? 0.7f : 1.f) * (bDragging ? 0.3f : 1.f);
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = Candidate;
			OutDistance = Dist;
		}
	};
	for (TActorIterator<ASelvaEnemyCharacter> It(GetWorld()); It; ++It)
	{
		if (IsValid(*It) && !It->IsDead())
		{
			Consider(*It, Draggers.Contains(*It));
		}
	}
	for (TActorIterator<ASelvaAnimal> It(GetWorld()); It; ++It)
	{
		if (IsValid(*It) && !It->IsDead() && It->GetState() == ESelvaAnimalState::Attack)
		{
			Consider(*It, false);
		}
	}
	return Best;
}

ASelvaCharacter* ASelvaCompanionAIController::FindDownedAlly(float MaxDistance) const
{
	const APawn* Me = GetPawn();
	ASelvaCharacter* Best = nullptr;
	float BestDist = MaxDistance;
	for (TActorIterator<ASelvaCharacter> It(GetWorld()); It; ++It)
	{
		const USelvaDownedComponent* Down = *It != Me ? GetDowned(*It) : nullptr;
		if (Down && Down->IsDowned() && IsAliveSurvivor(*It))
		{
			const float Dist = FVector::Dist(Me->GetActorLocation(), It->GetActorLocation());
			if (Dist < BestDist)
			{
				BestDist = Dist;
				Best = *It;
			}
		}
	}
	return Best;
}

ASelvaCharacter* ASelvaCompanionAIController::FindWoundedAlly(float MaxDistance) const
{
	const APawn* Me = GetPawn();
	const USelvaSurvivorProfile* Profile = GetProfile();
	ASelvaCharacter* Best = nullptr;
	float BestPct = Profile->HealBelowPct;
	for (TActorIterator<ASelvaCharacter> It(GetWorld()); It; ++It)
	{
		const USelvaDownedComponent* Down = GetDowned(*It);
		if (!IsAliveSurvivor(*It) || (Down && Down->IsIncapacitated()))
		{
			continue;
		}
		const float Pct = It->GetSurvival()->GetHealthPct();
		if (Pct < BestPct && FVector::Dist(Me->GetActorLocation(), It->GetActorLocation()) <= MaxDistance)
		{
			BestPct = Pct;
			Best = *It;
		}
	}
	return Best;
}

// ---------------------------------------------------------------------------------------
// Comportements
// ---------------------------------------------------------------------------------------

int32 ASelvaCompanionAIController::GetFormationIndex() const
{
	TArray<ASelvaCompanionAIController*> All;
	if (USelvaCompanionSubsystem* Subsystem = USelvaCompanionSubsystem::Get(this))
	{
		Subsystem->GetCompanions(All);
	}
	const TArray<FName>& Roster = USelvaSurvivorProfile::GetRoster();
	All.RemoveAll([this](const ASelvaCompanionAIController* C) { return C->GetLeader() != GetLeader(); });
	All.Sort([&Roster](const ASelvaCompanionAIController& A, const ASelvaCompanionAIController& B)
	{
		return Roster.IndexOfByKey(A.GetSurvivorId()) < Roster.IndexOfByKey(B.GetSurvivorId());
	});
	return FMath::Max(0, All.IndexOfByKey(this));
}

FVector ASelvaCompanionAIController::GetFormationSpot(const APawn* LeaderPawn) const
{
	// Derrière le meneur, en éventail : derrière à gauche, derrière à droite, juste derrière...
	static const float Angles[] = { 145.f, 215.f, 180.f, 110.f, 250.f };
	const int32 Index = GetFormationIndex();
	const float Radius = FormationRadius * (Order == ESelvaCompanionOrder::Free ? 2.f : 1.f) + 90.f * (Index / 5);
	const float Yaw = LeaderPawn->GetActorRotation().Yaw + Angles[Index % 5];
	return LeaderPawn->GetActorLocation() + FRotator(0.f, Yaw, 0.f).Vector() * Radius;
}

void ASelvaCompanionAIController::TickFollow(float DeltaSeconds, bool bTight)
{
	APawn* Me = GetPawn();
	const APawn* L = Leader.Get();
	if (!L)
	{
		StopMoving();
		SetActivity(ESelvaCompanionActivity::Idle);
		return;
	}
	const float Dist = FVector::Dist(Me->GetActorLocation(), L->GetActorLocation());
	// Très loin (ou au-delà d'un passage) : il rattrape le meneur d'un coup, derrière lui.
	if (Dist > CatchUpDistance)
	{
		if (TeleportNear(L->GetActorLocation() - L->GetActorForwardVector() * 300.f, L->GetActorLocation()))
		{
			++StatCatchUps;
			UE_LOG(LogSelva, Log, TEXT("[Compagnon] %s rattrape %s (%.0f m)"), *SurvivorId.ToString(), *L->GetName(), Dist / 100.f);
		}
		return;
	}
	// Hors défense : suivi par rayon (une place dans l'anneau autour du meneur, pas de suivi pas à pas).
	if (!bTight)
	{
		TickLooseFollow(DeltaSeconds);
		return;
	}
	SetActivity(ESelvaCompanionActivity::Following);
	const FVector Spot = GetFormationSpot(L);
	const bool bLeaderMoving = L->GetVelocity().Size2D() > 60.f;
	// Arrêté près de sa place (on ne court pas pour quelques pas) quand le meneur ne bouge pas.
	const float Settle = bTight ? 120.f : (Order == ESelvaCompanionOrder::Free ? 600.f : 200.f);
	if (!bLeaderMoving && FVector::Dist2D(Me->GetActorLocation(), Spot) < Settle && FVector::Dist2D(Me->GetActorLocation(), L->GetActorLocation()) < Settle + FormationRadius * 1.5f)
	{
		StopMoving();
		SetFocalPoint(L->GetActorLocation() + FVector(0.f, 0.f, 60.f), EAIFocusPriority::Move);
		return;
	}
	MoveTowards(Spot, bTight ? 100.f : 140.f, Dist > 900.f, DeltaSeconds);
	// Bloqué loin derrière : rattrapage.
	if (StuckTime > 4.f && Dist > 1500.f)
	{
		if (TeleportNear(L->GetActorLocation() - L->GetActorForwardVector() * 300.f, L->GetActorLocation()))
		{
			++StatCatchUps;
			UE_LOG(LogSelva, Log, TEXT("[Compagnon] %s bloqué : rattrape %s"), *SurvivorId.ToString(), *L->GetName());
		}
	}
}

bool ASelvaCompanionAIController::FindGroundBelow(const FVector& Point, float MaxRise, FVector& Out) const
{
	// Le sol sous Point, en visant sous ce qui est plus de MaxRise au-dessus (houppiers de la végétation).
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaCompanionPlace), false, GetPawn());
	for (int32 Pass = 0; Pass < 4; ++Pass)
	{
		FHitResult Hit;
		if (!GetWorld()->LineTraceSingleByChannel(Hit, Point + FVector(0.f, 0.f, 400.f), Point - FVector(0.f, 0.f, 1500.f), ECC_WorldStatic, Params))
		{
			return false;
		}
		if (Hit.ImpactPoint.Z <= Point.Z + MaxRise)
		{
			Out = Hit.ImpactPoint;
			return Hit.ImpactNormal.Z > 0.6f; // pas une paroi
		}
		if (!Hit.GetComponent())
		{
			return false;
		}
		Params.AddIgnoredComponent(Hit.GetComponent());
	}
	return false;
}

bool ASelvaCompanionAIController::PickFollowPlace(const APawn* LeaderPawn, float RingScale)
{
	const USelvaCompanionSettings* Settings = USelvaCompanionSettings::Get();
	const APawn* Me = GetPawn();
	const ACharacter* MeChar = Cast<ACharacter>(Me);
	if (!Me || !LeaderPawn || !MeChar)
	{
		return false;
	}
	const float MinR = Settings->RingMinRadius * RingScale;
	const float MaxR = FMath::Max(Settings->RingMaxRadius * RingScale, MinR + 50.f);
	const FVector LeaderLoc = LeaderPawn->GetActorLocation();
	const FVector MyLoc = Me->GetActorLocation();
	const float LeaderYaw = LeaderPawn->GetActorRotation().Yaw;
	const float HalfHeight = MeChar->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float Radius = MeChar->GetCapsuleComponent()->GetScaledCapsuleRadius();

	// Places des autres compagnons du même meneur (et leurs positions, s'ils n'en ont pas encore).
	TArray<FVector> Taken;
	if (USelvaCompanionSubsystem* Subsystem = USelvaCompanionSubsystem::Get(this))
	{
		TArray<ASelvaCompanionAIController*> All;
		Subsystem->GetCompanions(All);
		for (const ASelvaCompanionAIController* Other : All)
		{
			if (Other != this && Other->GetLeader() == LeaderPawn && Other->GetPawn())
			{
				Taken.Add(Other->HasFollowPlace() ? Other->GetFollowPlace() : Other->GetPawn()->GetActorLocation());
			}
		}
	}
	UNavigationSystemV1* Nav = HasNavMesh() ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld()) : nullptr;
	if (Nav)
	{
		// Navmesh absent sous le meneur (carte sans navmesh construit à cet endroit) : on se passe de lui,
		// le déplacement se fait alors en guidage direct.
		FNavLocation LeaderNav;
		if (!Nav->ProjectPointToNavigation(LeaderLoc, LeaderNav, FVector(150.f, 150.f, 300.f)))
		{
			Nav = nullptr;
		}
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaCompanionPlace), false, Me);
	Params.AddIgnoredActor(LeaderPawn);
	const FVector Eye = LeaderLoc + FVector(0.f, 0.f, 60.f);
	const float MyBearing = (MyLoc - LeaderLoc).IsNearlyZero(1.f) ? 180.f : FRotator::NormalizeAxis((MyLoc - LeaderLoc).Rotation().Yaw - LeaderYaw);

	float BestScore = -TNumericLimits<float>::Max();
	FVector Best = FVector::ZeroVector;
	int32 NoGround = 0, NoNav = 0, Blocked = 0, Crowded = 0;
	static const float Bearings[] = { 180.f, 150.f, 210.f, 120.f, 240.f, 90.f, 270.f, 60.f, 300.f, 30.f, 330.f, 0.f };
	for (const float Bearing : Bearings)
	{
		for (const float T : { 0.35f, 0.7f, 0.05f, 0.95f })
		{
			const float R = FMath::Lerp(MinR, MaxR, T);
			const FVector Probe = LeaderLoc + FRotator(0.f, LeaderYaw + Bearing, 0.f).Vector() * R;
			FVector Ground;
			// Un relief raisonnable par rapport au meneur (pas sur un rocher haut ni dans un arbre).
			if (!FindGroundBelow(FVector(Probe.X, Probe.Y, LeaderLoc.Z), 250.f, Ground))
			{
				++NoGround;
				continue;
			}
			if (Nav)
			{
				FNavLocation NavLoc;
				if (!Nav->ProjectPointToNavigation(Ground, NavLoc, FVector(120.f, 120.f, 250.f)))
				{
					++NoNav;
					continue;
				}
				Ground = NavLoc.Location;
			}
			const FVector Stand = Ground + FVector(0.f, 0.f, HalfHeight + 5.f);
			if (GetWorld()->OverlapBlockingTestByChannel(Stand, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(Radius, HalfHeight), Params))
			{
				++Blocked;
				continue;
			}
			bool bCrowded = false;
			float Spacing = TNumericLimits<float>::Max();
			for (const FVector& Other : Taken)
			{
				const float D = FVector::Dist2D(Other, Ground);
				Spacing = FMath::Min(Spacing, D);
				bCrowded |= D < Settings->MinSpacing;
			}
			if (bCrowded)
			{
				++Crowded;
				continue;
			}
			// Note : derrière et sur les côtés, près de sa position actuelle (moins de marche), à vue du meneur.
			const float Front = FMath::Cos(FMath::DegreesToRadians(Bearing)); // 1 devant, -1 derrière
			float Score = -Front * 300.f;
			Score -= FVector::Dist2D(Ground, MyLoc) * 0.25f;
			// Plutôt au milieu de l'anneau : du jeu avant de devoir bouger quand le meneur fait quelques pas.
			Score -= FMath::Abs(R - (MinR + MaxR) * 0.5f) * 0.8f;
			Score -= FMath::Abs(FRotator::NormalizeAxis(Bearing - MyBearing)) * 2.f;
			Score += FMath::Min(Spacing, 1500.f) * 0.1f;
			FHitResult Sight;
			if (!GetWorld()->LineTraceSingleByChannel(Sight, Eye, Stand + FVector(0.f, 0.f, 40.f), ECC_Visibility, Params))
			{
				Score += 250.f;
			}
			if (Score > BestScore)
			{
				BestScore = Score;
				Best = Ground;
			}
		}
	}
	if (BestScore == -TNumericLimits<float>::Max())
	{
		UE_LOG(LogSelva, Verbose, TEXT("[Compagnon] %s : pas de place libre autour du meneur (sol %d, navmesh %d, encombré %d, trop près des autres %d)"),
			*SurvivorId.ToString(), NoGround, NoNav, Blocked, Crowded);
		return false;
	}
	FollowPlace = Best;
	bHasFollowPlace = true;
	bAtFollowPlace = false;
	++StatRelocations;
	return true;
}

void ASelvaCompanionAIController::TickLooseFollow(float DeltaSeconds)
{
	const USelvaCompanionSettings* Settings = USelvaCompanionSettings::Get();
	APawn* Me = GetPawn();
	const APawn* L = Leader.Get();
	const float Now = GetWorld()->GetTimeSeconds();
	const float RingScale = Order == ESelvaCompanionOrder::Free ? Settings->FreeRingScale : 1.f;
	const FVector MyLoc = Me->GetActorLocation();
	const FVector LeaderLoc = L->GetActorLocation();

	// Nouvelle place si le meneur s'est éloigné de la sienne (ou s'il n'en a pas).
	if ((!bHasFollowPlace || FVector::Dist2D(LeaderLoc, FollowPlace) > Settings->RelocateDistance * RingScale) && Now >= NextPlaceTry)
	{
		if (!PickFollowPlace(L, RingScale))
		{
			// Pas de place libre (grotte étroite, foule) : formation serrée derrière lui, et on réessaie plus tard.
			bHasFollowPlace = false;
			NextPlaceTry = Now + 1.f;
		}
	}
	if (!bHasFollowPlace)
	{
		SetActivity(ESelvaCompanionActivity::Following);
		const FVector Spot = GetFormationSpot(L);
		if (MoveTowards(Spot, 140.f, FVector::Dist(MyLoc, LeaderLoc) > 900.f, DeltaSeconds))
		{
			SetFocalPoint(LeaderLoc + FVector(0.f, 0.f, 60.f), EAIFocusPriority::Move);
		}
		return;
	}

	// En route vers sa place (ou il en a été poussé).
	const float ToPlace = FVector::Dist2D(MyLoc, FollowPlace);
	if (!bAtFollowPlace || ToPlace > Settings->PlaceTolerance)
	{
		bAtFollowPlace = false;
		SetActivity(ESelvaCompanionActivity::Following);
		if (MoveTowards(FollowPlace, 90.f, ToPlace > Settings->RunDistance, DeltaSeconds))
		{
			bAtFollowPlace = true;
			NextLookTime = Now;
		}
		else if (StuckTime > 4.f)
		{
			// Place injoignable : il en prend une autre.
			bHasFollowPlace = false;
			StuckTime = 0.f;
			if (FVector::Dist(MyLoc, LeaderLoc) > 1500.f && TeleportNear(LeaderLoc - L->GetActorForwardVector() * 300.f, LeaderLoc))
			{
				++StatCatchUps;
				UE_LOG(LogSelva, Log, TEXT("[Compagnon] %s bloqué : rattrape %s"), *SurvivorId.ToString(), *L->GetName());
			}
		}
		return;
	}

	// À sa place : il ne bouge pas, il flâne et regarde autour (le meneur, souvent).
	StopMoving();
	SetActivity(ESelvaCompanionActivity::Idle);
	if (Now >= NextLookTime)
	{
		NextLookTime = Now + Settings->LookAroundInterval * FMath::FRandRange(0.7f, 1.5f);
		const FVector Look = FMath::FRand() < 0.55f
			? LeaderLoc + FVector(0.f, 0.f, 60.f)
			: MyLoc + FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector() * 800.f + FVector(0.f, 0.f, 40.f);
		SetFocalPoint(Look, EAIFocusPriority::Move);
	}
}

void ASelvaCompanionAIController::TickHold(float DeltaSeconds, const FVector& Spot)
{
	const APawn* Me = GetPawn();
	if (FVector::Dist2D(Me->GetActorLocation(), Spot) > 160.f)
	{
		SetActivity(ESelvaCompanionActivity::Moving);
		MoveTowards(Spot, 110.f, FVector::Dist2D(Me->GetActorLocation(), Spot) > 900.f, DeltaSeconds);
		if (StuckTime > 8.f && Order == ESelvaCompanionOrder::MoveTo)
		{
			TeleportNear(Spot, Spot + Me->GetActorForwardVector() * 100.f); // dépannage
		}
		return;
	}
	StopMoving();
	SetActivity(ESelvaCompanionActivity::Waiting);
}

void ASelvaCompanionAIController::TickFlee(float DeltaSeconds)
{
	const APawn* Me = GetPawn();
	const AActor* T = Threat.Get();
	if (!T)
	{
		Mode = EMode::Order;
		return;
	}
	SetActivity(ESelvaCompanionActivity::Fleeing);
	ClearFocus(EAIFocusPriority::Gameplay);
	const FVector MyLoc = Me->GetActorLocation();
	FVector Goal = MyLoc + (MyLoc - T->GetActorLocation()).GetSafeNormal2D() * 900.f;
	// Vers le meneur s'il est plus loin de la menace que lui.
	if (const APawn* L = Leader.Get(); L && FVector::Dist(L->GetActorLocation(), T->GetActorLocation()) > FVector::Dist(MyLoc, T->GetActorLocation()) + 300.f)
	{
		Goal = L->GetActorLocation();
	}
	MoveTowards(Goal, 150.f, true, DeltaSeconds);
}

void ASelvaCompanionAIController::TickRevive(float DeltaSeconds)
{
	const APawn* Me = GetPawn();
	ASelvaCharacter* Down = Patient.Get();
	const USelvaDownedComponent* DownComp = GetDowned(Down);
	if (!Down || !DownComp || !DownComp->IsDowned())
	{
		if (bHelpHeld && IsAliveSurvivor(Down) && DownComp && !DownComp->IsIncapacitated())
		{
			++StatRevives; // il tenait l'aide jusqu'au bout : relevé
			Notify(FString::Printf(TEXT("j'ai relevé %s"), *GetNameSafe(Down->GetPlayerState())));
		}
		SetHelpHeld(false);
		Mode = EMode::Order;
		return;
	}
	SetActivity(ESelvaCompanionActivity::Reviving);
	if (FVector::Dist(Me->GetActorLocation(), Down->GetActorLocation()) > 170.f)
	{
		SetHelpHeld(false);
		MoveTowards(Down->GetActorLocation(), 120.f, true, DeltaSeconds);
		if (StuckTime > 6.f)
		{
			TeleportNear(Down->GetActorLocation(), Down->GetActorLocation()); // dépannage
		}
		return;
	}
	StopMoving();
	SetFocus(Down, EAIFocusPriority::Gameplay);
	SetHelpHeld(true); // même geste que H : USelvaDownedComponent relève l'allié le plus proche
}

void ASelvaCompanionAIController::TickHeal(float DeltaSeconds)
{
	ASelvaCharacter* Me = GetCharacter();
	ASelvaCharacter* Hurt = Patient.Get();
	if (!IsAliveSurvivor(Hurt))
	{
		Mode = EMode::Order;
		return;
	}
	SetActivity(ESelvaCompanionActivity::Healing);
	if (Hurt != Me && FVector::Dist(Me->GetActorLocation(), Hurt->GetActorLocation()) > 190.f)
	{
		ActionTimer = 0.f;
		MoveTowards(Hurt->GetActorLocation(), 140.f, false, DeltaSeconds);
		return;
	}
	StopMoving();
	if (Hurt != Me)
	{
		SetFocus(Hurt, EAIFocusPriority::Gameplay);
	}
	ActionTimer += DeltaSeconds;
	if (ActionTimer < 1.2f)
	{
		return; // le temps de panser
	}
	ActionTimer = 0.f;
	const USelvaSurvivorProfile* Profile = GetProfile();
	float Amount = Profile->HealAmount;
	USelvaInventoryComponent* Inventory = Me->GetInventory();
	if (Inventory && Inventory->CountOf(SelvaItems::Ids::Bandage) > 0 && Inventory->RemoveItem(SelvaItems::Ids::Bandage, 1))
	{
		Amount *= 2.f; // un vrai bandage
	}
	Hurt->GetSurvival()->Heal(Amount);
	LastHealTime = GetWorld()->GetTimeSeconds();
	++StatHeals;
	UE_LOG(LogSelva, Log, TEXT("[Compagnon] %s soigne %s (+%.0f PV)"), *SurvivorId.ToString(), *Hurt->GetName(), Amount);
	if (Hurt->IsPlayerControlled())
	{
		Hurt->Client_ShowNotice(FString::Printf(TEXT("%s te soigne (+%.0f PV)"), *SurvivorId.ToString(), Amount));
	}
	ClearFocus(EAIFocusPriority::Gameplay);
	Mode = EMode::Order;
}

bool ASelvaCompanionAIController::IsAllyInLine(const AActor* Target) const
{
	const APawn* Me = GetPawn();
	const FVector Eye = Me->GetActorLocation();
	const FVector ToTarget = Target->GetActorLocation() - Eye;
	const float TargetDist = ToTarget.Size();
	for (TActorIterator<ASelvaCharacter> It(GetWorld()); It; ++It)
	{
		if (*It == Me || !IsAliveSurvivor(*It))
		{
			continue;
		}
		const FVector ToAlly = It->GetActorLocation() - Eye;
		const float AllyDist = ToAlly.Size();
		if (AllyDist < TargetDist + 30.f && AllyDist < 350.f
			&& FVector::DotProduct(ToAlly.GetSafeNormal(), ToTarget.GetSafeNormal()) > FMath::Cos(FMath::DegreesToRadians(28.f)))
		{
			return true;
		}
	}
	return false;
}

void ASelvaCompanionAIController::TickFight(float DeltaSeconds)
{
	ASelvaCharacter* Me = GetCharacter();
	AActor* T = Threat.Get();
	USelvaCombatComponent* Combat = Me->GetCombat();
	if (!T || !Combat)
	{
		Mode = EMode::Order;
		return;
	}
	SetActivity(ESelvaCompanionActivity::Fighting);
	// Arme préférée (lance d'Elio, massue de Leny) si elle est dans le sac ; jamais d'arc ni d'arme à feu.
	const USelvaSurvivorProfile* Profile = GetProfile();
	if (!bEquippedPreferred)
	{
		bEquippedPreferred = true;
		if (!Profile->PreferredWeapon.IsNone() && Me->GetInventory() && Me->GetInventory()->CountOf(Profile->PreferredWeapon) > 0)
		{
			Combat->ServerEquip(Profile->PreferredWeapon);
		}
	}
	const USelvaItemDefinition* Weapon = Combat->GetWeapon();
	if (!Weapon || Weapon->WeaponKind != ESelvaWeaponKind::Melee)
	{
		Combat->ServerEquip(NAME_None);
		Weapon = Combat->GetWeapon();
	}
	SetFocus(T, EAIFocusPriority::Gameplay);
	const float Now = GetWorld()->GetTimeSeconds();
	const FVector MyLoc = Me->GetActorLocation();
	const FVector TLoc = T->GetActorLocation();
	const FBox Bounds = T->GetComponentsBoundingBox(false, true);
	const float TargetRadius = Bounds.IsValid ? FMath::Min(FVector2D(Bounds.GetExtent()).Size(), 120.f) : 40.f;
	const float Gap = FVector::Dist2D(MyLoc, TLoc) - TargetRadius;
	const float Reach = Weapon ? Weapon->MeleeRange : 200.f;

	if (Now < BackOffUntil)
	{
		// Souffle : il recule en gardant la cible en face.
		MoveTowards(MyLoc + (MyLoc - TLoc).GetSafeNormal2D() * 300.f, 50.f, false, DeltaSeconds);
		return;
	}
	if (Gap > Reach * 0.7f)
	{
		MoveTowards(TLoc, Reach * 0.45f + TargetRadius, Gap > 600.f, DeltaSeconds);
		return;
	}
	StopMoving();
	if (Now < NextSwingTime)
	{
		return;
	}
	USelvaSurvivalComponent* Survival = Me->GetSurvival();
	if (Weapon && Survival && Survival->GetStamina() < Weapon->StaminaCost + 2.f)
	{
		BackOffUntil = Now + 1.5f;
		return;
	}
	if (IsAllyInLine(T))
	{
		// Pas de tir ami : il retient son coup et se décale.
		++StatHeldBack;
		NextSwingTime = Now + 0.4f;
		SteerSide = -SteerSide;
		Me->AddMovementInput(FRotator(0.f, Me->GetActorRotation().Yaw + 90.f * SteerSide, 0.f).Vector(), 1.f);
		return;
	}
	UpdateControlRotation(DeltaSeconds, true); // visée exacte avant de frapper
	const float Done = Combat->ServerAIMelee(T);
	NextSwingTime = Now + Combat->GetAttackInterval() * 1.1f + FMath::FRandRange(0.f, 0.25f);
	if (Done > 0.f)
	{
		++StatHits;
	}
}

// ---------------------------------------------------------------------------------------
// Ramasser, rapporter, construire
// ---------------------------------------------------------------------------------------

int32 ASelvaCompanionAIController::CountCarried(ESelvaResource Resource) const
{
	const ASelvaPlayerState* PS = GetSelvaPlayerState();
	return PS ? PS->GetResourceCount(Resource) : 0;
}

bool ASelvaCompanionAIController::HasRoomFor(ESelvaResource Resource) const
{
	const ASelvaPlayerState* PS = GetSelvaPlayerState();
	return PS && PS->GetResourceCount(Resource) < PS->GetResourceCapacity(Resource);
}

bool ASelvaCompanionAIController::IsCarryFull() const
{
	return CountCarried(ESelvaResource::Log) >= ASelvaPlayerState::MaxCarriedLogs
		|| CountCarried(ESelvaResource::Stick) + CountCarried(ESelvaResource::Stone) >= 10;
}

bool ASelvaCompanionAIController::CarriesNeeded(ASelvaBuildSite* Site, ESelvaResource& OutResource) const
{
	return Site && Site->GetNeededResource(OutResource) && CountCarried(OutResource) > 0;
}

ASelvaBuildSite* ASelvaCompanionAIController::ResolveSite()
{
	if (ASelvaBuildSite* Current = Cast<ASelvaBuildSite>(WorkSite.Get()); IsSiteOpen(Current))
	{
		return Current;
	}
	WorkSite = nullptr;
	const APawn* Me = GetPawn();
	const APawn* L = Leader.Get();
	FVector Anchor = bHasOrderPoint ? OrderPoint : Me->GetActorLocation();
	if (Order == ESelvaCompanionOrder::Free)
	{
		if (!L)
		{
			return nullptr;
		}
		Anchor = L->GetActorLocation();
	}
	else if (Order == ESelvaCompanionOrder::Build)
	{
		if (const AActor* Target = OrderTarget.Get())
		{
			Anchor = Target->GetActorLocation();
		}
	}
	const float Radius = Order == ESelvaCompanionOrder::Build ? 4000.f : 3000.f;
	ASelvaBuildSite* Best = nullptr;
	float BestDist = Radius;
	for (TActorIterator<ASelvaBuildSite> It(GetWorld()); It; ++It)
	{
		ESelvaResource Needed;
		if (IsSiteOpen(*It) && It->GetNeededResource(Needed))
		{
			const float Dist = FVector::Dist(Anchor, It->GetActorLocation());
			if (Dist < BestDist)
			{
				BestDist = Dist;
				Best = *It;
			}
		}
	}
	WorkSite = Best;
	return Best;
}

AActor* ASelvaCompanionAIController::FindResourceItem(const TArray<ESelvaResource>& Wanted, const FVector& Around) const
{
	const APawn* Me = GetPawn();
	const USelvaCompanionSubsystem* Subsystem = USelvaCompanionSubsystem::Get(this);
	const bool bPileMode = !GetWorkSite();
	const float Now = GetWorld()->GetTimeSeconds();
	AActor* Best = nullptr;
	float BestDist = TNumericLimits<float>::Max();
	auto Consider = [&](AActor* Item)
	{
		const FVector Loc = Item->GetActorLocation();
		if (FVector::Dist(Loc, Around) > GatherRadius || (bPileMode && Subsystem && Subsystem->IsNearPile(Loc))
			|| (Subsystem && Subsystem->IsClaimedByOther(Item, this)))
		{
			return;
		}
		if (const float* Until = Blacklist.Find(Item); Until && *Until > Now)
		{
			return;
		}
		const float Dist = FVector::Dist(Loc, Me->GetActorLocation());
		if (Dist < BestDist)
		{
			BestDist = Dist;
			Best = Item;
		}
	};
	if (Wanted.Contains(ESelvaResource::Log))
	{
		for (TActorIterator<ASelvaLog> It(GetWorld()); It; ++It)
		{
			if (IsValid(*It) && !It->IsActorBeingDestroyed())
			{
				Consider(*It);
			}
		}
	}
	for (TActorIterator<ASelvaItemPickup> It(GetWorld()); It; ++It)
	{
		if (!IsValid(*It) || It->IsBag() || It->IsEmpty() || It->IsActorBeingDestroyed())
		{
			continue;
		}
		for (const ESelvaResource Resource : Wanted)
		{
			if (Resource != ESelvaResource::Log && It->GetItemId() == ItemIdFor(Resource))
			{
				Consider(*It);
				break;
			}
		}
	}
	return Best;
}

ASelvaTree* ASelvaCompanionAIController::FindTree(const FVector& Around) const
{
	const APawn* Me = GetPawn();
	const USelvaCompanionSubsystem* Subsystem = USelvaCompanionSubsystem::Get(this);
	ASelvaTree* Best = nullptr;
	float BestDist = TNumericLimits<float>::Max();
	for (TActorIterator<ASelvaTree> It(GetWorld()); It; ++It)
	{
		if (!IsValid(*It) || It->IsFelled() || FVector::Dist2D(It->GetActorLocation(), Around) > GatherRadius
			|| (Subsystem && Subsystem->IsClaimedByOther(*It, this)))
		{
			continue;
		}
		const float Dist = FVector::Dist2D(It->GetActorLocation(), Me->GetActorLocation());
		if (Dist < BestDist)
		{
			BestDist = Dist;
			Best = *It;
		}
	}
	return Best;
}

bool ASelvaCompanionAIController::TryPickup(AActor* Item)
{
	ASelvaCharacter* Me = GetCharacter();
	ASelvaPlayerState* PS = GetSelvaPlayerState();
	if (!Me || !PS || !IsValid(Item) || FVector::Dist(Me->GetActorLocation(), Item->GetActorLocation()) > Me->InteractRange)
	{
		return false;
	}
	bool bTaken = false;
	if (ASelvaLog* Log = Cast<ASelvaLog>(Item))
	{
		// Même règle que Server_PickupLog : deux bûches au plus, portées à bras.
		if (PS->GetLogCount() < ASelvaPlayerState::MaxCarriedLogs && Log->TryConsume())
		{
			PS->GiveResource(ESelvaResource::Log, 1);
			++StatPickedUp;
			bTaken = true;
		}
	}
	else if (ASelvaItemPickup* Pickup = Cast<ASelvaItemPickup>(Item))
	{
		const int32 Taken = Me->GetInventory() ? Pickup->TransferTo(Me->GetInventory()) : 0;
		StatPickedUp += Taken;
		bTaken = Taken > 0;
	}
	MaxLogsCarried = FMath::Max(MaxLogsCarried, PS->GetLogCount());
	if (!bTaken)
	{
		Blacklist.Add(Item, GetWorld()->GetTimeSeconds() + 20.f);
	}
	else
	{
		Me->PlayBodyGesture(ESelvaBodyGesture::Gather);
	}
	return bTaken;
}

bool ASelvaCompanionAIController::DepositOne(ASelvaBuildSite* Site)
{
	// Même règle que Server_DepositToSite : une unité de ce qu'attend le plan, rendue si refusée.
	ASelvaPlayerState* PS = GetSelvaPlayerState();
	ESelvaResource Needed;
	if (!PS || !IsSiteOpen(Site) || !Site->GetNeededResource(Needed) || !PS->TryConsumeResource(Needed, 1))
	{
		return false;
	}
	if (Site->DepositResource(Needed) != ESelvaActionResult::Ok)
	{
		PS->GiveResource(Needed, 1);
		return false;
	}
	++StatDelivered;
	if (ASelvaCharacter* Me = GetCharacter())
	{
		Me->PlayBodyGesture(ESelvaBodyGesture::Build);
	}
	return true;
}

void ASelvaCompanionAIController::DropAtPile()
{
	ASelvaCharacter* Me = GetCharacter();
	ASelvaPlayerState* PS = GetSelvaPlayerState();
	if (!Me || !PS)
	{
		return;
	}
	const FVector Spot = OrderPoint;
	const float Yaw = Me->GetActorRotation().Yaw;
	int32 Dropped = 0;
	if (const int32 Logs = PS->GetLogCount(); Logs > 0 && PS->TrySpendLogs(Logs))
	{
		SelvaResources::SpawnOnGround(GetWorld(), ESelvaResource::Log, Logs, Spot, Yaw);
		Dropped += Logs;
	}
	int32 Offset = 1;
	for (const ESelvaResource Resource : { ESelvaResource::Stick, ESelvaResource::Stone })
	{
		const int32 Count = CountCarried(Resource);
		if (Count > 0 && PS->TryConsumeResource(Resource, Count))
		{
			SelvaResources::SpawnOnGround(GetWorld(), Resource, Count, Spot + FRotator(0.f, Yaw + 120.f * Offset, 0.f).Vector() * 70.f, Yaw);
			Dropped += Count;
		}
		++Offset;
	}
	if (USelvaCompanionSubsystem* Subsystem = USelvaCompanionSubsystem::Get(this))
	{
		Subsystem->AddPile(Spot);
	}
	StatDropped += Dropped;
	UE_LOG(LogSelva, Log, TEXT("[Compagnon] %s pose %d ressource(s) au tas %s"), *SurvivorId.ToString(), Dropped, *Spot.ToCompactString());
}

bool ASelvaCompanionAIController::TickWork(float DeltaSeconds)
{
	ASelvaCharacter* Me = GetCharacter();
	USelvaCompanionSubsystem* Subsystem = USelvaCompanionSubsystem::Get(this);
	const bool bBuild = Order == ESelvaCompanionOrder::Build;
	const bool bGather = Order == ESelvaCompanionOrder::Gather;
	const float Now = GetWorld()->GetTimeSeconds();
	ASelvaBuildSite* Site = ResolveSite();
	if (bBuild && !Site)
	{
		Notify(TEXT("plus de plan à monter par ici, je te suis"));
		SetOrder(ESelvaCompanionOrder::Follow, OrderIssuer.Get(), FVector::ZeroVector, nullptr);
		return true;
	}
	if (!bBuild && !bGather && !Site)
	{
		return false; // Libre : rien à construire près du meneur
	}
	const FVector MyLoc = Me->GetActorLocation();
	const FVector Anchor = Site ? Site->GetActorLocation() : OrderPoint;
	ESelvaResource Needed = ESelvaResource::Log;
	const bool bSiteNeeds = Site && Site->GetNeededResource(Needed);

	// 1) Il porte ce qu'attend le plan : il va le déposer, pièce par pièce.
	ESelvaResource Carried;
	if (Site && CarriesNeeded(Site, Carried))
	{
		SetActivity(ESelvaCompanionActivity::Delivering);
		const FVector SiteLoc = Site->GetActorLocation();
		const FVector Extent = Site->GetRecipe() ? Site->GetRecipe()->FootprintExtent : FVector(150.f);
		const float Edge = FMath::Min(FVector2D(Extent).Size() + 80.f, 480.f);
		const FVector Spot = SiteLoc + (MyLoc - SiteLoc).GetSafeNormal2D() * Edge;
		if (FVector::Dist2D(MyLoc, SiteLoc) <= 520.f || MoveTowards(Spot, 120.f, FVector::Dist2D(MyLoc, SiteLoc) > 1200.f, DeltaSeconds))
		{
			StopMoving();
			SetFocalPoint(SiteLoc, EAIFocusPriority::Move);
			if (Now >= ActionTimer)
			{
				DepositOne(Site);
				ActionTimer = Now + 0.35f;
			}
		}
		else if (StuckTime > 8.f)
		{
			TeleportNear(Spot, SiteLoc); // dépannage
		}
		return true;
	}
	if (ActionTimer > Now + 1.f)
	{
		ActionTimer = 0.f;
	}

	// 2) Ce qu'il faut chercher : la ressource du plan, sinon tout (tas).
	TArray<ESelvaResource> Wanted;
	if (Site)
	{
		if (bSiteNeeds && HasRoomFor(Needed))
		{
			Wanted.Add(Needed);
		}
	}
	else
	{
		for (const ESelvaResource Resource : { ESelvaResource::Log, ESelvaResource::Stick, ESelvaResource::Stone })
		{
			if (HasRoomFor(Resource))
			{
				Wanted.Add(Resource);
			}
		}
	}
	AActor* Item = WorkItem.Get();
	const bool bItemStillWanted = IsValid(Item) && !Item->IsActorBeingDestroyed() && !Item->IsA<ASelvaTree>()
		&& ((Item->IsA<ASelvaLog>() && Wanted.Contains(ESelvaResource::Log))
			|| (Cast<ASelvaItemPickup>(Item) && Wanted.ContainsByPredicate([Item](ESelvaResource R) { return R != ESelvaResource::Log && Cast<ASelvaItemPickup>(Item)->GetItemId() == ItemIdFor(R); })));
	if (!bItemStillWanted)
	{
		Item = Wanted.IsEmpty() ? nullptr : FindResourceItem(Wanted, Anchor);
		WorkItem = Item;
		ActionTimer = 0.f;
	}
	const int32 CarriedTotal = CountCarried(ESelvaResource::Log) + CountCarried(ESelvaResource::Stick) + CountCarried(ESelvaResource::Stone);

	// 3) Mode tas : plein, ou plus rien à ramasser : il pose tout au tas.
	if (!Site && CarriedTotal > 0 && (IsCarryFull() || !Item))
	{
		SetActivity(ESelvaCompanionActivity::Delivering);
		if (MoveTowards(OrderPoint, 160.f, FVector::Dist2D(MyLoc, OrderPoint) > 1200.f, DeltaSeconds))
		{
			DropAtPile();
			WorkItem = nullptr;
		}
		else if (StuckTime > 8.f)
		{
			TeleportNear(OrderPoint, OrderPoint + FVector(100.f, 0.f, 0.f));
		}
		return true;
	}

	// 4) Ramasser.
	if (Item)
	{
		bReportedIdle = false;
		if (Subsystem)
		{
			Subsystem->Claim(Item, this);
		}
		SetActivity(ESelvaCompanionActivity::Gathering);
		const float Dist = FVector::Dist2D(MyLoc, Item->GetActorLocation());
		if (MoveTowards(Item->GetActorLocation(), 120.f, Dist > 1200.f, DeltaSeconds))
		{
			SetFocalPoint(Item->GetActorLocation(), EAIFocusPriority::Move);
			ActionTimer += DeltaSeconds;
			if (ActionTimer >= GetProfile()->PickupTime)
			{
				TryPickup(Item);
				ActionTimer = 0.f;
				WorkItem = nullptr;
			}
		}
		else
		{
			ActionTimer = 0.f;
			if (StuckTime > 6.f)
			{
				Blacklist.Add(Item, Now + 30.f); // inaccessible : il en cherche un autre
				WorkItem = nullptr;
				StuckTime = 0.f;
			}
		}
		return true;
	}

	// 5) Le plan attend des bûches et il n'en traîne plus : il abat un arbre.
	if (bSiteNeeds && Needed == ESelvaResource::Log && HasRoomFor(ESelvaResource::Log))
	{
		ASelvaTree* Tree = Cast<ASelvaTree>(WorkItem.Get());
		if (!IsValid(Tree) || Tree->IsFelled())
		{
			Tree = FindTree(Anchor);
			WorkItem = Tree;
		}
		if (Tree)
		{
			bReportedIdle = false;
			if (Subsystem)
			{
				Subsystem->Claim(Tree, this);
			}
			SetActivity(ESelvaCompanionActivity::Chopping);
			const float Reach = Tree->TrunkRadius * Tree->GetActorScale3D().X + 95.f;
			if (MoveTowards(Tree->GetActorLocation(), Reach, false, DeltaSeconds))
			{
				SetFocalPoint(Tree->GetActorLocation() + FVector(0.f, 0.f, 100.f), EAIFocusPriority::Move);
				USelvaCombatComponent* Combat = Me->GetCombat();
				if (Now >= NextChopTime && Me->GetSurvival() && Me->GetSurvival()->ConsumeStamina(Me->ChopStaminaCost))
				{
					const float Factor = Combat ? FMath::Max(Combat->GetChopFactor(), 0.25f) : 1.f;
					Me->PlayBodyGesture(ESelvaBodyGesture::Chop);
					Tree->ApplyChop(Me->ChopDamage * Factor * (USelvaSkillsComponent::Get(Me) ? USelvaSkillsComponent::Get(Me)->GetMeleeFactor() : 1.f), MyLoc);
					if (Combat)
					{
						Combat->ServerWear(Combat->GetEquippedId(), 1);
					}
					SelvaAI::ReportNoise(Me, Tree->GetActorLocation(), 1.f, TAG_SelvaNoise_Impact, 2500.f);
					++StatChops;
					NextChopTime = Now + FMath::Max(0.8f, Combat ? Combat->GetAttackInterval() : 0.8f);
				}
			}
			else if (StuckTime > 6.f)
			{
				Blacklist.Add(Tree, Now + 60.f);
				WorkItem = nullptr;
			}
			return true;
		}
	}

	// 6) Rien à faire pour l'instant : il attend près du plan ou du tas.
	if (!bReportedIdle)
	{
		bReportedIdle = true;
		Notify(Site ? FString::Printf(TEXT("plus rien d'utile au plan à portée (%s attendu)"), *SelvaResources::GetDisplayName(Needed))
			: FString(TEXT("plus rien à ramasser par ici")));
	}
	if (Order == ESelvaCompanionOrder::Free)
	{
		return false;
	}
	TickHold(DeltaSeconds, Site ? Site->GetActorLocation() + (MyLoc - Site->GetActorLocation()).GetSafeNormal2D() * 450.f : OrderPoint);
	SetActivity(ESelvaCompanionActivity::Idle);
	return true;
}

void ASelvaCompanionAIController::SetHelpHeld(bool bHeld)
{
	if (bHelpHeld == bHeld)
	{
		return;
	}
	bHelpHeld = bHeld;
	if (APawn* Me = GetPawn())
	{
		if (USelvaDownedComponent* Down = Me->FindComponentByClass<USelvaDownedComponent>())
		{
			Down->SetHelpHeld(bHeld);
		}
	}
}

// ---------------------------------------------------------------------------------------
// Déplacement
// ---------------------------------------------------------------------------------------

bool ASelvaCompanionAIController::HasNavMesh() const
{
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	return Nav && Nav->GetDefaultNavDataInstance(FNavigationSystem::DontCreate) != nullptr;
}

void ASelvaCompanionAIController::StopMoving()
{
	if (bPathing)
	{
		StopMovement();
		bPathing = false;
	}
	if (const ASelvaCharacter* Me = GetCharacter(); Me && Me->GetSurvival())
	{
		Me->GetSurvival()->RequestSprint(false);
	}
}

bool ASelvaCompanionAIController::MoveTowards(const FVector& Goal, float Acceptance, bool bSprint, float DeltaSeconds)
{
	ASelvaCharacter* Me = GetCharacter();
	if (!Me)
	{
		return false;
	}
	const FVector Loc = Me->GetActorLocation();
	const float Dist = FVector::Dist2D(Loc, Goal);
	if (Dist <= Acceptance)
	{
		StopMoving();
		StuckTime = 0.f;
		return true;
	}
	if (!MoveGoal.Equals(Goal, 120.f))
	{
		MoveGoal = Goal;
		bPathing = false;
		bForceDirect = false;
		BestGoalDistance = Dist;
		StuckTime = 0.f;
	}
	if (Dist < BestGoalDistance - 25.f)
	{
		BestGoalDistance = Dist;
		StuckTime = 0.f;
	}
	else
	{
		StuckTime += DeltaSeconds;
	}
	if (USelvaSurvivalComponent* Survival = Me->GetSurvival())
	{
		Survival->RequestSprint(bSprint);
	}
	SetFocalPoint(FVector(Goal.X, Goal.Y, Loc.Z + 50.f), EAIFocusPriority::Move);

	// NavMesh : chemin du moteur ; s'il échoue ou cale, guidage direct.
	if (bPathing && StuckTime > 3.f)
	{
		StopMovement();
		bPathing = false;
		bForceDirect = true;
	}
	if (!bForceDirect && HasNavMesh())
	{
		if (!bPathing || GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			const EPathFollowingRequestResult::Type Result = MoveToLocation(Goal, FMath::Max(30.f, Acceptance * 0.7f), false, true, true, true, nullptr, true);
			bPathing = Result != EPathFollowingRequestResult::Failed;
			bForceDirect = !bPathing;
		}
		if (bPathing)
		{
			return false;
		}
	}

	// Guidage direct : droit vers le but, en contournant ce qui bloque devant.
	const FVector Ahead = (Goal - Loc).GetSafeNormal2D();
	const float Radius = Me->GetCapsuleComponent()->GetScaledCapsuleRadius() * 0.9f;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaCompanionSteer), false, Me);
	auto IsBlocked = [&](const FVector& Dir)
	{
		FHitResult Hit;
		if (!GetWorld()->SweepSingleByChannel(Hit, Loc + FVector(0.f, 0.f, 20.f), Loc + FVector(0.f, 0.f, 20.f) + Dir * 110.f, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(Radius), Params))
		{
			return false;
		}
		return Hit.bBlockingHit && !Cast<APawn>(Hit.GetActor()) && Hit.ImpactNormal.Z < 0.7f;
	};
	FVector Dir = Ahead;
	if (IsBlocked(Ahead))
	{
		for (const float Angle : { 35.f, -35.f, 70.f, -70.f, 110.f, -110.f })
		{
			const FVector Candidate = FRotator(0.f, Angle * SteerSide, 0.f).RotateVector(Ahead);
			if (!IsBlocked(Candidate))
			{
				Dir = Candidate;
				break;
			}
		}
	}
	if (StuckTime > 2.f)
	{
		SteerSide = -SteerSide; // il essaie l'autre côté
		StuckTime = 0.5f;
		if (Me->CanJump())
		{
			Me->Jump();
		}
	}
	Me->AddMovementInput(Dir, 1.f);
	return false;
}

bool ASelvaCompanionAIController::TeleportNear(const FVector& Spot, const FVector& FaceTowards)
{
	ASelvaCharacter* Me = GetCharacter();
	if (!Me)
	{
		return false;
	}
	const float HalfHeight = Me->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float Radius = Me->GetCapsuleComponent()->GetScaledCapsuleRadius();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaCompanionTeleport), false, Me);
	for (int32 Index = 0; Index < 13; ++Index)
	{
		const FVector Point = Index == 0 ? Spot : Spot + FRotator(0.f, 30.f * Index, 0.f).Vector() * (Index < 7 ? 150.f : 280.f);
		// Le sol sous le point. Un houppier (végétation dispersée) bloque aussi la visée : ce qui est bien plus haut
		// que le point visé n'est pas le sol où il doit arriver, on vise en dessous (sinon il atterrit dans les arbres).
		FHitResult Ground;
		FCollisionQueryParams TraceParams = Params;
		bool bFound = false;
		for (int32 Pass = 0; Pass < 4; ++Pass)
		{
			if (!GetWorld()->LineTraceSingleByChannel(Ground, Point + FVector(0.f, 0.f, 400.f), Point - FVector(0.f, 0.f, 1500.f), ECC_WorldStatic, TraceParams))
			{
				break;
			}
			if (Ground.ImpactPoint.Z <= Spot.Z + 150.f || !Ground.GetComponent())
			{
				bFound = Ground.ImpactPoint.Z <= Spot.Z + 150.f;
				break;
			}
			TraceParams.AddIgnoredComponent(Ground.GetComponent());
		}
		if (!bFound)
		{
			continue;
		}
		const FVector Candidate = Ground.ImpactPoint + FVector(0.f, 0.f, HalfHeight + 5.f);
		if (GetWorld()->OverlapBlockingTestByChannel(Candidate, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(Radius, HalfHeight), Params))
		{
			continue;
		}
		StopMoving();
		Me->SetActorLocationAndRotation(Candidate, FRotator(0.f, (FaceTowards - Candidate).Rotation().Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
		StuckTime = 0.f;
		BestGoalDistance = TNumericLimits<float>::Max();
		return true;
	}
	return false;
}
