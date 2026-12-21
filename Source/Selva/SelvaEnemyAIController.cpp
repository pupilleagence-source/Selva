// Selva - contrôleur IA des ennemis (hôte uniquement).

#include "SelvaEnemyAIController.h"

#include "Components/CapsuleComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationSystem.h"
#include "Navigation/PathFollowingComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AIPerceptionSystem.h"
#include "Perception/AISenseConfig_Damage.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Perception/AISense_Damage.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISense_Sight.h"
#include "Selva.h"
#include "SelvaEnemyArchetype.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaEnemyDirector.h"
#include "SelvaForestMemory.h"
#include "SelvaDownedComponent.h"
#include "SelvaCharacter.h"
#include "SelvaSurvivalComponent.h"
#include "NavigationSystem.h"
#include "SelvaLightSubsystem.h"
#include "SelvaWatchSubsystem.h"
#include "StateTree.h"

bool ASelvaEnemyAIController::bFrozen = false;
bool ASelvaEnemyAIController::bDebugDraw = false;

namespace
{
	constexpr float ThinkInterval = 0.2f;
	/** Une cible vue il y a moins de ce délai est considérée comme vue (on suit sa vraie position). */
	constexpr double VisibleGrace = 0.6;
}

ASelvaEnemyAIController::ASelvaEnemyAIController()
{
	PrimaryActorTick.bCanEverTick = true;
	bWantsPlayerState = false;
	bStartAILogicOnPossess = false;

	Perception = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("Perception"));
	SetPerceptionComponent(*Perception);

	SightConfig = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("SightConfig"));
	SightConfig->SightRadius = 2500.f;
	SightConfig->LoseSightRadius = 3000.f;
	SightConfig->PeripheralVisionAngleDegrees = 70.f;
	SightConfig->DetectionByAffiliation.bDetectEnemies = true;
	SightConfig->DetectionByAffiliation.bDetectNeutrals = true;
	SightConfig->DetectionByAffiliation.bDetectFriendlies = false;
	SightConfig->SetMaxAge(6.f);

	HearingConfig = CreateDefaultSubobject<UAISenseConfig_Hearing>(TEXT("HearingConfig"));
	HearingConfig->HearingRange = 2000.f;
	HearingConfig->DetectionByAffiliation.bDetectEnemies = true;
	HearingConfig->DetectionByAffiliation.bDetectNeutrals = true;
	HearingConfig->DetectionByAffiliation.bDetectFriendlies = false;
	HearingConfig->SetMaxAge(6.f);

	DamageConfig = CreateDefaultSubobject<UAISenseConfig_Damage>(TEXT("DamageConfig"));
	DamageConfig->SetMaxAge(6.f);

	Perception->ConfigureSense(*SightConfig);
	Perception->ConfigureSense(*HearingConfig);
	Perception->ConfigureSense(*DamageConfig);
	Perception->SetDominantSense(UAISense_Sight::StaticClass());
}

ETeamAttitude::Type ASelvaEnemyAIController::GetTeamAttitudeTowards(const AActor& Other) const
{
	// Les joueurs (sans équipe) sont des proies ; les autres mutants sont des alliés.
	if (const APawn* OtherPawn = Cast<APawn>(&Other))
	{
		if (const IGenericTeamAgentInterface* Agent = Cast<IGenericTeamAgentInterface>(OtherPawn->GetController()))
		{
			return Agent->GetGenericTeamId() == SelvaAI::MutantTeam ? ETeamAttitude::Friendly : ETeamAttitude::Hostile;
		}
		return SelvaAI::IsSurvivorPawn(OtherPawn) ? ETeamAttitude::Hostile : ETeamAttitude::Neutral;
	}
	return ETeamAttitude::Neutral;
}

ASelvaEnemyCharacter* ASelvaEnemyAIController::GetEnemy() const
{
	return Cast<ASelvaEnemyCharacter>(GetPawn());
}

const USelvaEnemyArchetype* ASelvaEnemyAIController::GetArchetype() const
{
	const ASelvaEnemyCharacter* Enemy = GetEnemy();
	return Enemy ? Enemy->GetArchetype() : USelvaEnemyArchetype::GetDefaultGreffe();
}

void ASelvaEnemyAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	const USelvaEnemyArchetype* A = GetArchetype();
	ConfigureSenses(*A);
	NextThinkTime = GetWorld()->GetTimeSeconds() + FMath::FRandRange(0.f, ThinkInterval); // étale les ennemis

	if (A->StateTree)
	{
		StateTreeComponent = NewObject<UStateTreeAIComponent>(this, TEXT("StateTree"));
		StateTreeComponent->SetStartLogicAutomatically(false);
		StateTreeComponent->RegisterComponent();
		StateTreeComponent->SetStateTree(A->StateTree);
		StateTreeComponent->StartLogic();
		UE_LOG(LogSelva, Log, TEXT("[IA] %s : StateTree %s"), *GetNameSafe(InPawn), *GetNameSafe(A->StateTree));
	}
	else
	{
		bBrainStarted = false; // cerveau natif, démarré au premier Tick
	}
}

void ASelvaEnemyAIController::OnUnPossess()
{
	if (IsHoldingVictim())
	{
		ReleaseVictim(TEXT("retiré"));
	}
	if (StateTreeComponent)
	{
		StateTreeComponent->StopLogic(TEXT("Unpossess"));
	}
	StopMoving();
	Super::OnUnPossess();
}

void ASelvaEnemyAIController::ConfigureSenses(const USelvaEnemyArchetype& A)
{
	SightConfig->SightRadius = A.SightRadius;
	SightConfig->LoseSightRadius = FMath::Max(A.LoseSightRadius, A.SightRadius + 100.f);
	SightConfig->PeripheralVisionAngleDegrees = A.PeripheralVisionAngle;
	SightConfig->SetMaxAge(A.TargetMemory);
	HearingConfig->HearingRange = A.HearingRange;
	HearingConfig->SetMaxAge(A.TargetMemory);
	DamageConfig->SetMaxAge(A.TargetMemory);
	Perception->ConfigureSense(*SightConfig);
	Perception->ConfigureSense(*HearingConfig);
	Perception->ConfigureSense(*DamageConfig);
	Perception->OnTargetPerceptionUpdated.RemoveDynamic(this, &ASelvaEnemyAIController::HandlePerceptionUpdated);
	Perception->OnTargetPerceptionUpdated.AddDynamic(this, &ASelvaEnemyAIController::HandlePerceptionUpdated);
}

// ---------------------------------------------------------------------------------------
// Perception et mémoire
// ---------------------------------------------------------------------------------------

void ASelvaEnemyAIController::HandlePerceptionUpdated(AActor* Actor, FAIStimulus Stimulus)
{
	if (!Stimulus.WasSuccessfullySensed() || !SelvaAI::IsLivingPlayerPawn(Actor))
	{
		return;
	}
	const TSubclassOf<UAISense> Sense = UAIPerceptionSystem::GetSenseClassForStimulus(this, Stimulus);
	const bool bSeen = Sense == UAISense_Sight::StaticClass() || Sense == UAISense_Damage::StaticClass();
	// Souffleur : ni les pas ni les tirs, seulement les voix.
	if (GetArchetype()->bHearsOnlyVoice && Sense == UAISense_Hearing::StaticClass()
		&& Stimulus.Tag != FGameplayTag(TAG_SelvaNoise_Voice).GetTagName())
	{
		return;
	}
	// Couronné : un bruit nouveau le fait s'arrêter net pour écouter (ses clics se taisent), puis charger.
	if (IsBlind() && Sense == UAISense_Hearing::StaticClass())
	{
		const double Now = GetWorld()->GetTimeSeconds();
		if (Now - LastHeardTime > 2.0 && !bCharging)
		{
			ListenTimeLeft = 0.5f;
			UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s s'arrête et écoute (bruit %s)"), *GetNameSafe(GetPawn()), *Stimulus.Tag.ToString());
		}
		LastHeardTime = Now;
	}
	// Ouïe : on ne connaît que l'endroit du bruit, pas la position exacte du joueur.
	Remember(Actor, bSeen ? Actor->GetActorLocation() : Stimulus.StimulusLocation, bSeen);
}

void ASelvaEnemyAIController::Remember(AActor* Actor, const FVector& Location, bool bSeen)
{
	const double Now = GetWorld()->GetTimeSeconds();
	FKnownTarget* Entry = Known.FindByPredicate([Actor](const FKnownTarget& K) { return K.Actor.Get() == Actor; });
	if (!Entry)
	{
		Entry = &Known.AddDefaulted_GetRef();
		Entry->Actor = Actor;
	}
	Entry->LastKnownLocation = Location;
	Entry->LastSensedTime = Now;
	Entry->bLure = false;
	if (bSeen)
	{
		Entry->LastSeenTime = Now;
	}
}

void ASelvaEnemyAIController::RememberLure(AActor* Actor, const FVector& Location)
{
	const double Now = GetWorld()->GetTimeSeconds();
	FKnownTarget* Entry = Known.FindByPredicate([Actor](const FKnownTarget& K) { return K.Actor.Get() == Actor; });
	if (Entry && !Entry->bLure && Now - Entry->LastSensedTime < 1.0)
	{
		return; // on le voit ou l'entend déjà : la lampe n'apprend rien de plus
	}
	if (!Entry)
	{
		Entry = &Known.AddDefaulted_GetRef();
		Entry->Actor = Actor;
	}
	Entry->LastKnownLocation = Location;
	Entry->LastSensedTime = Now;
	Entry->bLure = true;
}

void ASelvaEnemyAIController::SenseLights()
{
	// Une lampe qui brille au loin attire (la nuit, de plus loin). On va voir ce qui brille :
	// c'est l'endroit de la lumière qui est connu, pas le joueur.
	const USelvaEnemyArchetype* A = GetArchetype();
	APawn* Me = GetPawn();
	USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this);
	if (!Me || !Lights || A->LampReaction != ESelvaLightReaction::Attracted || IsTargetVisible())
	{
		return;
	}
	FVector Eye;
	FRotator EyeRotation;
	Me->GetActorEyesViewPoint(Eye, EyeRotation);
	TArray<FSelvaLightInfo> Found;
	Lights->GetAttractingLights(Eye, A->LampAttractMultiplier * SelvaAI::GetNightAggression(this), Me, Found);
	const FSelvaLightInfo* Best = nullptr;
	float BestDist = TNumericLimits<float>::Max();
	for (const FSelvaLightInfo& L : Found)
	{
		const float Dist = FVector::DistSquared(L.Location, Eye);
		if (SelvaAI::IsLivingPlayerPawn(L.Owner.Get()) && Dist < BestDist)
		{
			BestDist = Dist;
			Best = &L;
		}
	}
	if (Best)
	{
		RememberLure(Best->Owner.Get(), Best->Location);
		if (!bLoggedLure)
		{
			bLoggedLure = true;
			UE_LOG(LogSelva, Log, TEXT("[IA] %s attiré par la lumière de %s (%.0f m)"), *Me->GetName(), *GetNameSafe(Best->Owner.Get()), FMath::Sqrt(BestDist) / 100.f);
		}
	}
}

bool ASelvaEnemyAIController::ShouldAvoidFire() const
{
	return GetArchetype()->FireReaction == ESelvaLightReaction::Avoids || GetArchetype()->FireReaction == ESelvaLightReaction::Flees;
}

bool ASelvaEnemyAIController::ClampOutOfFire(FVector& Goal) const
{
	const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this);
	if (!Lights || !ShouldAvoidFire())
	{
		return false;
	}
	FVector Fire;
	float Radius = 0.f;
	const float Margin = GetArchetype()->FireProwlMargin;
	if (!Lights->FindFireRefuge(Goal, Margin, Fire, Radius))
	{
		return false;
	}
	// Au bord, du côté d'où l'on vient.
	const APawn* Me = GetPawn();
	FVector Out = ((Me ? Me->GetActorLocation() : Goal) - Fire).GetSafeNormal2D();
	if (Out.IsNearlyZero())
	{
		Out = FVector::ForwardVector;
	}
	Goal = Fire + Out * (Radius + Margin);
	Goal.Z = Me ? Me->GetActorLocation().Z : Goal.Z;
	return true;
}

bool ASelvaEnemyAIController::IsTargetInFireRefuge() const
{
	const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this);
	const FKnownTarget* K = FindKnown(Target.Get());
	FVector Fire;
	float Radius = 0.f;
	return Lights && K && ShouldAvoidFire() && Lights->FindFireRefuge(K->LastKnownLocation, 0.f, Fire, Radius);
}

bool ASelvaEnemyAIController::IsWatchedByPlayer() const
{
	const USelvaWatchSubsystem* Watch = USelvaWatchSubsystem::Get(this);
	return Watch && GetPawn() && Watch->IsWatched(GetPawn());
}

void ASelvaEnemyAIController::UpdateBeamFreeze(float DeltaSeconds)
{
	const USelvaEnemyArchetype* A = GetArchetype();
	APawn* Me = GetPawn();
	if (!Me || A->LampReaction != ESelvaLightReaction::FreezesInBeam)
	{
		return;
	}
	NextBeamCheck -= DeltaSeconds;
	if (NextBeamCheck <= 0.f)
	{
		NextBeamCheck = 0.1f;
		AActor* BeamOwner = nullptr;
		const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this);
		bInBeam = Lights && Lights->IsInBeam(Me, &BeamOwner);
		// Celui qui tient la lampe est repéré : quand le faisceau le lâche, il sait où aller.
		if (bInBeam && SelvaAI::IsLivingPlayerPawn(BeamOwner))
		{
			Remember(BeamOwner, BeamOwner->GetActorLocation(), true);
		}
		// Une torche brandie qui le touche (à bout de bras) le fige aussi, tant qu'elle brûle.
		// La lueur d'un feu de camp, elle, ne le fige pas.
		bTorchTouch = false;
		if (Lights)
		{
			TArray<FSelvaLightInfo> All;
			Lights->GetLights(All);
			for (const FSelvaLightInfo& L : All)
			{
				if (L.Kind == ESelvaLightKind::Torch && L.Owner.Get() != Me
					&& FVector::Dist(L.Location, Me->GetActorLocation()) < TorchTouchRange)
				{
					bTorchTouch = true;
					if (SelvaAI::IsLivingPlayerPawn(L.Owner.Get()))
					{
						Remember(L.Owner.Get(), L.Owner->GetActorLocation(), true);
					}
					break;
				}
			}
		}
	}
	BeamGraceLeft = (bInBeam || bTorchTouch) ? 0.3f : BeamGraceLeft - DeltaSeconds;
	const bool bFrozenByBeam = BeamGraceLeft > 0.f;
	if (bFrozenByBeam != bFrozenNow)
	{
		if (bFrozenByBeam)
		{
			StopMoving();
			if (ACharacter* EnemyCharacter = Cast<ACharacter>(Me))
			{
				EnemyCharacter->GetCharacterMovement()->StopMovementImmediately();
			}
			bStrikeCancelled = true; // un coup en préparation ne part pas
		}
		UE_LOG(LogSelva, Log, TEXT("[IA] %s %s"), *Me->GetName(), bFrozenByBeam ? (bTorchTouch && !bInBeam ? TEXT("figé par la torche") : TEXT("figé par le faisceau")) : TEXT("libéré de la lumière"));
	}
	bFrozenNow = bFrozenByBeam;
	if (bFrozenNow)
	{
		SetState(TAG_SelvaAI_State_Frozen);
	}
}

ESelvaSquadRole ASelvaEnemyAIController::GetSquadRole() const
{
	const USelvaSquad* S = Squad.Get();
	return S ? S->GetRole(this) : ESelvaSquadRole::None;
}

bool ASelvaEnemyAIController::GetSighting(AActor*& OutActor, FVector& OutLocation, bool& bOutSeen) const
{
	const FKnownTarget* K = FindKnown(Target.Get());
	if (!K)
	{
		return false;
	}
	OutActor = K->Actor.Get();
	bOutSeen = IsTargetVisible();
	OutLocation = bOutSeen && OutActor ? OutActor->GetActorLocation() : K->LastKnownLocation;
	return OutActor != nullptr;
}

void ASelvaEnemyAIController::ShareSighting(AActor* Actor, const FVector& Location)
{
	const FKnownTarget* K = FindKnown(Actor);
	if (K && GetWorld()->GetTimeSeconds() - K->LastSeenTime <= VisibleGrace)
	{
		return; // il la voit lui-même : sa propre vue est plus juste
	}
	Remember(Actor, Location, false);
	if (!Target.IsValid())
	{
		Target = Actor;
	}
	bAlertDone = true; // le groupe sait déjà : pas de nouveau cri
}

void ASelvaEnemyAIController::ForgetTargets()
{
	Known.Reset();
	Target = nullptr;
	bAlertDone = false;
}

bool ASelvaEnemyAIController::HasSquadHoldOrder() const
{
	const USelvaSquad* S = Squad.Get();
	if (!S)
	{
		return false;
	}
	const ESelvaSquadTactic T = S->GetOrder(this).Tactic;
	return T == ESelvaSquadTactic::Observe || T == ESelvaSquadTactic::Encircle || T == ESelvaSquadTactic::Retreat;
}

ESelvaAIStep ASelvaEnemyAIController::TickSquadOrder(float DeltaSeconds)
{
	USelvaSquad* S = Squad.Get();
	APawn* Me = GetPawn();
	if (!S || !Me || !HasSquadHoldOrder())
	{
		return ESelvaAIStep::Succeeded;
	}
	if (IsStaggered() || bFrozenNow)
	{
		return ESelvaAIStep::Running;
	}
	const FSelvaSquadOrder Order = S->GetOrder(this);
	const USelvaEnemyArchetype* A = GetArchetype();
	const float Dist = FVector::Dist2D(Me->GetActorLocation(), Order.Location);
	if (Order.Tactic == ESelvaSquadTactic::Retreat)
	{
		SetState(TAG_SelvaAI_State_Retreat);
		SetSpeed(A->RunSpeed);
		if (Dist > 300.f)
		{
			if (!IsMoving() || !CurrentMoveLocation.Equals(Order.Location, 200.f))
			{
				MoveToGoalLocation(Order.Location, 150.f);
			}
		}
		else
		{
			StopMoving();
		}
		return ESelvaAIStep::Running;
	}

	// Observer ou encercler : gagner sa place et fixer la proie.
	SetState(TAG_SelvaAI_State_Stalk);
	const bool bEncircle = Order.Tactic == ESelvaSquadTactic::Encircle;
	SetSpeed(bEncircle && Dist > 600.f ? A->RunSpeed * 0.85f : A->WalkSpeed * (bEncircle ? 1.6f : 1.3f));
	if (Dist > 150.f)
	{
		if (!IsMoving() || !CurrentMoveLocation.Equals(Order.Location, 150.f))
		{
			MoveToGoalLocation(Order.Location, 80.f);
		}
	}
	else
	{
		StopMoving();
		if (const AActor* T = Order.Target.Get())
		{
			FaceTowards(T->GetActorLocation(), DeltaSeconds);
		}
		else if (S->IsWatchOnly())
		{
			// Silhouettes sans joueur en vue : elles fixent le camp.
			FaceTowards(S->GetWatchFocus(), DeltaSeconds);
		}
	}
	return ESelvaAIStep::Running;
}

const ASelvaEnemyAIController::FKnownTarget* ASelvaEnemyAIController::FindKnown(const AActor* Actor) const
{
	return Known.FindByPredicate([Actor](const FKnownTarget& K) { return K.Actor.Get() == Actor; });
}

void ASelvaEnemyAIController::RefreshMemory()
{
	// Joueurs vus en ce moment : position exacte.
	TArray<AActor*> Seen;
	Perception->GetCurrentlyPerceivedActors(UAISense_Sight::StaticClass(), Seen);
	for (AActor* Actor : Seen)
	{
		if (SelvaAI::IsLivingPlayerPawn(Actor))
		{
			Remember(Actor, Actor->GetActorLocation(), true);
			WitnessTactics(Actor);
		}
	}
	// Oubli : trop ancien, mort ou parti.
	const double Now = GetWorld()->GetTimeSeconds();
	const float Memory = GetArchetype()->TargetMemory;
	Known.RemoveAll([Now, Memory](const FKnownTarget& K)
	{
		return !SelvaAI::IsLivingPlayerPawn(K.Actor.Get()) || Now - K.LastSensedTime > Memory;
	});
}

void ASelvaEnemyAIController::WitnessTactics(const AActor* Player)
{
	USelvaForestMemory* Memory = USelvaForestMemory::Get(this);
	const APawn* Me = GetPawn();
	if (!Memory || !Me || !Player)
	{
		return;
	}
	const FVector PlayerLoc = Player->GetActorLocation();
	// Feu : le joueur s'abrite dans la lueur d'un feu. Chaque feu ne compte qu'une fois.
	if (const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this))
	{
		FVector Fire;
		float Radius = 0.f;
		if (Lights->FindFireRefuge(PlayerLoc, 0.f, Fire, Radius))
		{
			Memory->RecordWitnessed(ESelvaForestTactic::Fire, Me, PlayerLoc,
				FString::Printf(TEXT("%d,%d"), FMath::RoundToInt(Fire.X / 100.f), FMath::RoundToInt(Fire.Y / 100.f)));
		}
	}
	// Repli en hauteur : le joueur est perché à plus de 3 m au-dessus, tout près. Une fois par
	// joueur et par tranche de 2 minutes.
	if (PlayerLoc.Z - Me->GetActorLocation().Z > 300.f && FVector::Dist2D(PlayerLoc, Me->GetActorLocation()) < 1500.f)
	{
		Memory->RecordWitnessed(ESelvaForestTactic::HighGround, Me, PlayerLoc,
			FString::Printf(TEXT("%s@%d"), *Player->GetName(), FMath::FloorToInt(GetWorld()->GetTimeSeconds() / 120.0)));
	}
}

void ASelvaEnemyAIController::SelectTarget()
{
	const APawn* Me = GetPawn();
	if (!Me)
	{
		Target = nullptr;
		return;
	}
	const FVector MyLoc = Me->GetActorLocation();
	const FKnownTarget* Current = FindKnown(Target.Get());
	const FKnownTarget* Best = nullptr;
	float BestScore = TNumericLimits<float>::Max();
	const double Now = GetWorld()->GetTimeSeconds();
	for (const FKnownTarget& K : Known)
	{
		// Le plus proche, en préférant un joueur vu à un joueur seulement entendu.
		float Score = FVector::Dist(MyLoc, K.LastKnownLocation);
		if (Now - K.LastSeenTime > VisibleGrace)
		{
			Score += 800.f;
		}
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = &K;
		}
	}
	// On garde sa cible tant qu'une autre n'est pas nettement plus intéressante (pas de va-et-vient).
	if (Current && Best && Best != Current)
	{
		float CurrentScore = FVector::Dist(MyLoc, Current->LastKnownLocation) + (Now - Current->LastSeenTime > VisibleGrace ? 800.f : 0.f);
		if (Best->Actor.IsValid() && BestScore > CurrentScore * 0.6f)
		{
			Best = Current;
		}
	}
	Target = Best ? Best->Actor : nullptr;
}

bool ASelvaEnemyAIController::HasTarget() const
{
	return FindKnown(Target.Get()) != nullptr;
}

bool ASelvaEnemyAIController::IsTargetVisible() const
{
	const FKnownTarget* K = FindKnown(Target.Get());
	return K && GetWorld()->GetTimeSeconds() - K->LastSeenTime <= VisibleGrace;
}

float ASelvaEnemyAIController::StrikeReach() const
{
	const APawn* Me = GetPawn();
	const float Radius = Me ? Me->GetSimpleCollisionRadius() : 34.f;
	return Radius + GetArchetype()->AttackRange;
}

bool ASelvaEnemyAIController::IsTargetInStrikeRange() const
{
	const AActor* T = Target.Get();
	const APawn* Me = GetPawn();
	if (!T || !Me || !IsTargetVisible())
	{
		return false;
	}
	return FVector::Dist2D(Me->GetActorLocation(), T->GetActorLocation()) <= StrikeReach() - 20.f
		&& FMath::Abs(Me->GetActorLocation().Z - T->GetActorLocation().Z) < 160.f;
}

bool ASelvaEnemyAIController::IsStrikeReady() const
{
	return GetWorld()->GetTimeSeconds() - LastStrikeEndTime >= GetArchetype()->AttackCooldown - GetArchetype()->AttackWindup - GetArchetype()->AttackRecovery;
}

void ASelvaEnemyAIController::EmitPlayerFootsteps()
{
	// Pas des joueurs envoyés à l'ouïe (en attendant USelvaNoiseLibrary) : courir s'entend
	// à 15 m, marcher à 5 m. Au plus un bruit par joueur toutes les 0,5 s, tous ennemis confondus.
	static TMap<TWeakObjectPtr<APawn>, double> LastStep;
	const double Now = GetWorld()->GetTimeSeconds();
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Player = It->Get() ? It->Get()->GetPawn() : nullptr;
		if (!SelvaAI::IsLivingPlayerPawn(Player))
		{
			continue;
		}
		const float Speed = Player->GetVelocity().Size2D();
		if (Speed < 80.f)
		{
			continue;
		}
		double& Last = LastStep.FindOrAdd(Player, -1000.0);
		if (Last > Now)
		{
			Last = -1000.0; // nouvelle partie (PIE relancé) : l'horloge est repartie de zéro
		}
		if (Now - Last < 0.5)
		{
			continue;
		}
		Last = Now;
		const float Range = Speed > 350.f ? 1500.f : 500.f;
		SelvaAI::ReportNoise(Player, Player->GetActorLocation(), 1.f, TAG_SelvaNoise_Footstep, Range);
	}
}

// ---------------------------------------------------------------------------------------
// Évènements
// ---------------------------------------------------------------------------------------

void ASelvaEnemyAIController::ExtendStagger(float Seconds)
{
	const USelvaEnemyArchetype* A = GetArchetype();
	if (A && A->Behavior == ESelvaEnemyBehavior::Smiler)
	{
		return; // le Souriant ne bronche pas
	}
	StaggerTimeLeft = FMath::Max(StaggerTimeLeft, Seconds);
	StopMoving();
	bStrikeCancelled = true;
}

void ASelvaEnemyAIController::NotifyDamaged(AActor* DamageCauser)
{
	const USelvaEnemyArchetype* A = GetArchetype();
	if (A->Behavior == ESelvaEnemyBehavior::Smiler)
	{
		return; // le Souriant ne bronche pas : seul le regard l'arrête
	}
	StaggerTimeLeft = A->StaggerDuration;
	StopMoving();
	// Un coup reçu pendant l'élan annule la frappe : le joueur qui frappe le premier est récompensé.
	if (StrikeTime < A->AttackWindup)
	{
		bStrikeCancelled = true;
	}
	APawn* Aggressor = Cast<APawn>(DamageCauser);
	if (!Aggressor && DamageCauser)
	{
		Aggressor = DamageCauser->GetInstigator();
	}
	if (SelvaAI::IsLivingPlayerPawn(Aggressor))
	{
		Remember(Aggressor, Aggressor->GetActorLocation(), true);
		Target = Aggressor;
		bAlertDone = true; // frappé : pas de cri, il riposte
	}
}

void ASelvaEnemyAIController::NotifyPawnDied()
{
	if (IsHoldingVictim())
	{
		ReleaseVictim(TEXT("mort"));
	}
	CrawlPhase = ECrawlPhase::None;
	if (StateTreeComponent)
	{
		StateTreeComponent->StopLogic(TEXT("Dead"));
	}
	StopMoving();
	ClearFocus(EAIFocusPriority::Gameplay);
	SetActorTickEnabled(false);
}

void ASelvaEnemyAIController::ReceiveAlert(AActor* AlertTarget, const FVector& Location)
{
	if (!SelvaAI::IsLivingPlayerPawn(AlertTarget) || (GetEnemy() && GetEnemy()->IsDead()))
	{
		return;
	}
	const bool bWasIdle = !HasTarget();
	Remember(AlertTarget, Location, false);
	if (bWasIdle)
	{
		Target = AlertTarget;
		bAlertDone = true;                               // c'est un autre qui a crié
		AlertDelayLeft = FMath::FRandRange(0.2f, 0.6f);  // temps de réaction humain
	}
}

// ---------------------------------------------------------------------------------------
// Étapes : rôder
// ---------------------------------------------------------------------------------------

void ASelvaEnemyAIController::BeginWander()
{
	SetSpeed(GetArchetype()->WalkSpeed);
	ClearFocus(EAIFocusPriority::Gameplay);
	bAlertDone = false;
	bWanderMoving = false;
	WanderPauseLeft = FMath::FRandRange(0.5f, 2.f);
	SetState(TAG_SelvaAI_State_Idle);
}

ESelvaAIStep ASelvaEnemyAIController::TickWander(float DeltaSeconds)
{
	if (IsStaggered() || bFrozenNow)
	{
		return ESelvaAIStep::Running;
	}
	if (bWanderMoving)
	{
		const APawn* Me = GetPawn();
		const bool bArrived = Me && FVector::Dist2D(Me->GetActorLocation(), WanderGoal) < 120.f;
		if (bArrived || !IsMoving())
		{
			StopMoving();
			bWanderMoving = false;
			const FVector2D Pause = GetArchetype()->WanderPause;
			WanderPauseLeft = FMath::FRandRange(Pause.X, FMath::Max(Pause.X, Pause.Y));
			// À l'arrêt : le geste d'ancienne vie (Smart Objects, plus tard) se jouera ici.
			SetState(TAG_SelvaAI_State_Idle);
		}
		return ESelvaAIStep::Running;
	}
	WanderPauseLeft -= DeltaSeconds;
	if (WanderPauseLeft <= 0.f)
	{
		WanderGoal = PickWanderPoint();
		SetSpeed(GetArchetype()->WalkSpeed);
		MoveToGoalLocation(WanderGoal, 80.f);
		bWanderMoving = true;
		SetState(TAG_SelvaAI_State_Wander);
	}
	return ESelvaAIStep::Running;
}

FVector ASelvaEnemyAIController::PickWanderPoint() const
{
	const ASelvaEnemyCharacter* Enemy = GetEnemy();
	const FVector Home = Enemy ? Enemy->GetHomeLocation() : FVector::ZeroVector;
	const float Radius = GetArchetype()->WanderRadius;
	if (const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld()))
	{
		FNavLocation Result;
		if (Nav->GetMainNavData() && Nav->GetRandomReachablePointInRadius(Home, Radius, Result))
		{
			return Result.Location;
		}
	}
	// Sans NavMesh : point au hasard, posé au sol.
	const FVector Flat = Home + FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector() * FMath::FRandRange(Radius * 0.2f, Radius);
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaWander), false, GetPawn());
	FVector Point = Flat;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Flat + FVector(0.f, 0.f, 3000.f), Flat - FVector(0.f, 0.f, 3000.f), ECC_WorldStatic, Params))
	{
		Point = Hit.ImpactPoint;
	}
	ClampOutOfFire(Point); // jamais dans la lueur d'un feu
	return Point;
}

// ---------------------------------------------------------------------------------------
// Étapes : chasser
// ---------------------------------------------------------------------------------------

void ASelvaEnemyAIController::BeginHunt()
{
	LastHuntActivity = GetWorld()->GetTimeSeconds();
	// Le cri ne part qu'à la vue de la cible (un bruit ou une lampe au loin : il va voir en silence).
	if (!bAlertDone && HasTarget() && IsTargetVisible() && !bFrozenNow && GetWorld()->GetTimeSeconds() - LastCryTime > 8.0)
	{
		// Premier repérage : il s'arrête, se tourne vers la cible et pousse un cri sec qui
		// prévient les mutants proches.
		bAlertDone = true;
		LastCryTime = GetWorld()->GetTimeSeconds();
		const USelvaEnemyArchetype* A = GetArchetype();
		AlertTimeLeft = A->AlertDuration;
		StopMoving();
		SetState(TAG_SelvaAI_State_Alert);
		APawn* Me = GetPawn();
		const FKnownTarget* K = FindKnown(Target.Get());
		if (Me && K)
		{
			SelvaAI::ReportNoise(Me, Me->GetActorLocation(), 1.f, TAG_SelvaNoise_Cry, A->AlertRadius);
			for (TActorIterator<ASelvaEnemyCharacter> It(GetWorld()); It; ++It)
			{
				if (*It != Me && !It->IsDead() && FVector::Dist(It->GetActorLocation(), Me->GetActorLocation()) <= A->AlertRadius)
				{
					if (ASelvaEnemyAIController* Other = Cast<ASelvaEnemyAIController>(It->GetController()))
					{
						Other->ReceiveAlert(Target.Get(), K->LastKnownLocation);
					}
				}
			}
			UE_LOG(LogSelva, Log, TEXT("[IA] %s crie : cible %s"), *Me->GetName(), *GetNameSafe(Target.Get()));
		}
	}
	else
	{
		AlertTimeLeft = 0.f;
	}
}

ESelvaAIStep ASelvaEnemyAIController::TickHunt(float DeltaSeconds)
{
	if (IsStaggered())
	{
		return ESelvaAIStep::Running;
	}
	if (bFrozenNow)
	{
		StopMoving();
		return ESelvaAIStep::Running;
	}
	APawn* Me = GetPawn();
	AActor* T = Target.Get();
	// Proie morte : on l'oublie tout de suite, sans attendre la prochaine réflexion (sinon il
	// enchaîne encore un coup ou deux sur le corps).
	if (T && !SelvaAI::IsLivingPlayerPawn(T))
	{
		Known.RemoveAll([T](const FKnownTarget& Entry) { return Entry.Actor.Get() == T; });
		Target = nullptr;
		T = nullptr;
	}
	const FKnownTarget* K = FindKnown(T);
	if (!Me || !T || !K)
	{
		StopMoving();
		return ESelvaAIStep::Failed;
	}
	const USelvaEnemyArchetype* A = GetArchetype();

	// Proie à terre : on ne la frappe plus, on la traîne vers le noir (ou on va chercher les autres).
	if (SelvaAI::IsDownedPlayer(T))
	{
		return TickDrag(DeltaSeconds, T);
	}
	if (DragTarget.IsValid())
	{
		DragTarget = nullptr; // relevé entre-temps
		bDragDone = false;
	}

	if (AlertDelayLeft > 0.f)
	{
		AlertDelayLeft -= DeltaSeconds;
		FaceTowards(K->LastKnownLocation, DeltaSeconds);
		return ESelvaAIStep::Running;
	}
	if (AlertTimeLeft > 0.f)
	{
		AlertTimeLeft -= DeltaSeconds;
		FaceTowards(K->LastKnownLocation, DeltaSeconds);
		return ESelvaAIStep::Running;
	}
	if (RecoilTimeLeft > 0.f)
	{
		// Recule devant la torche, sans la quitter des yeux.
		SetState(TAG_SelvaAI_State_Recoil);
		FaceTowards(K->LastKnownLocation, DeltaSeconds);
		return ESelvaAIStep::Running;
	}
	// La cible est dans la lueur d'un feu : il n'entre pas, il rôde au bord.
	if (bWaitingFireOut && !IsTargetInFireRefuge())
	{
		bWaitingFireOut = false;
		UE_LOG(LogSelva, Log, TEXT("[IA] %s : le feu est mort, il attaque"), *Me->GetName());
	}
	if (IsTargetInFireRefuge())
	{
		return TickProwl(DeltaSeconds, K->LastKnownLocation);
	}

	if (IsTargetVisible())
	{
		if (!bAlertDone)
		{
			BeginHunt(); // première vue après une approche silencieuse : le cri maintenant
			return ESelvaAIStep::Running;
		}
		if (TryRecoilFromTorch(T))
		{
			return ESelvaAIStep::Running;
		}
		SetState(TAG_SelvaAI_State_Hunt);
		SetSpeed(A->RunSpeed);
		// En groupe : on ne frappe qu'à l'assaut (le groupe passe à l'observation au prochain ordre),
		// et quelques frappeurs à la fois ; les autres attendent leur tour à 3 m.
		USelvaSquad* S = Squad.Get();
		if (S && S->GetTactic() != ESelvaSquadTactic::Attack)
		{
			S = nullptr;
			const float Wait = FVector::Dist2D(Me->GetActorLocation(), T->GetActorLocation());
			if (Wait < 350.f)
			{
				StopMoving();
				FaceTowards(T->GetActorLocation(), DeltaSeconds);
				return ESelvaAIStep::Running;
			}
		}
		const float DistToTarget = FVector::Dist2D(Me->GetActorLocation(), T->GetActorLocation());
		if (IsTargetInStrikeRange())
		{
			StopMoving();
			FaceTowards(T->GetActorLocation(), DeltaSeconds);
			return (IsStrikeReady() && (!S || S->TryTakeStrikeToken(this))) ? ESelvaAIStep::Succeeded : ESelvaAIStep::Running;
		}
		if (S && DistToTarget < 350.f && !S->TryTakeStrikeToken(this))
		{
			StopMoving();
			FaceTowards(T->GetActorLocation(), DeltaSeconds);
			return ESelvaAIStep::Running;
		}
		if (!IsMoving() || CurrentMoveActor.Get() != T)
		{
			MoveToGoalActor(T, StrikeReach() - 60.f);
		}
		return ESelvaAIStep::Running;
	}

	// Cible non vue : on court vers sa dernière position connue, puis on attend qu'elle réapparaisse
	// (ou qu'elle sorte de la mémoire, ce qui termine la chasse).
	if (IsBlind())
	{
		// Couronné : il écoute, immobile et muet, puis charge droit sur le bruit.
		if (ListenTimeLeft > 0.f)
		{
			ListenTimeLeft -= DeltaSeconds;
			StopMoving();
			bCharging = false;
			SetState(TAG_SelvaAI_State_Idle);
			FaceTowards(K->LastKnownLocation, DeltaSeconds);
			return ESelvaAIStep::Running;
		}
		if (FVector::Dist2D(Me->GetActorLocation(), K->LastKnownLocation) > 150.f)
		{
			if (!bCharging)
			{
				bCharging = true;
				UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s charge vers le bruit (%.0f m)"), *Me->GetName(), FVector::Dist(Me->GetActorLocation(), K->LastKnownLocation) / 100.f);
			}
			SetState(TAG_SelvaAI_State_Hunt);
			SetSpeed(A->RunSpeed);
			if (!IsMoving() || CurrentMoveActor.IsValid() || !CurrentMoveLocation.Equals(K->LastKnownLocation, 100.f))
			{
				MoveToGoalLocation(K->LastKnownLocation, 100.f);
			}
		}
		else
		{
			bCharging = false;
			StopMoving();
			SetState(TAG_SelvaAI_State_Search); // arrivé : il tourne la tête, clique, attend un autre bruit
		}
		return ESelvaAIStep::Running;
	}
	if (K->bLure)
	{
		// Attiré par une lampe : approche rapide mais prudente, sans crier.
		SetState(TAG_SelvaAI_State_Lured);
		SetSpeed(FMath::Max(A->WalkSpeed * 1.8f, A->RunSpeed * 0.55f));
	}
	else
	{
		SetState(TAG_SelvaAI_State_Search);
		SetSpeed(A->RunSpeed * 0.75f);
	}
	if (FVector::Dist2D(Me->GetActorLocation(), K->LastKnownLocation) > 150.f)
	{
		if (!IsMoving() || CurrentMoveActor.IsValid() || !CurrentMoveLocation.Equals(K->LastKnownLocation, 100.f))
		{
			MoveToGoalLocation(K->LastKnownLocation, 100.f);
		}
	}
	else
	{
		StopMoving();
	}
	return ESelvaAIStep::Running;
}

bool ASelvaEnemyAIController::IsDragging() const
{
	const USelvaDownedComponent* Downed = DragTarget.IsValid() ? DragTarget->FindComponentByClass<USelvaDownedComponent>() : nullptr;
	return Downed && Downed->GetDragger() == GetPawn();
}

ESelvaAIStep ASelvaEnemyAIController::TickDrag(float DeltaSeconds, AActor* Prey)
{
	APawn* Me = GetPawn();
	USelvaDownedComponent* Downed = Prey ? Prey->FindComponentByClass<USelvaDownedComponent>() : nullptr;
	if (!Me || !Downed)
	{
		return ESelvaAIStep::Failed;
	}
	const USelvaEnemyArchetype* A = GetArchetype();
	if (DragTarget.Get() != Prey)
	{
		DragTarget = Prey;
		bDragDone = false;
		DragTime = 0.f;
	}
	AActor* Other = Downed->GetDragger();
	// Un autre le traîne (ou l'a déjà traîné) : on le laisse, on va chercher ceux qui sont debout.
	if ((Other && Other != Me) || (!Other && Downed->WasDragged() && !bDragDone))
	{
		Known.RemoveAll([Prey](const FKnownTarget& K) { return K.Actor.Get() == Prey; });
		Target = nullptr;
		return ESelvaAIStep::Failed;
	}
	if (Other == Me)
	{
		if (IsStaggered())
		{
			Downed->EndDrag(TEXT("frappé par un allié"));
			bDragDone = true;
			return ESelvaAIStep::Running;
		}
		DragTime += DeltaSeconds;
		SetState(TAG_SelvaAI_State_Hunt);
		SetSpeed(A->WalkSpeed * 0.9f);
		if (FVector::Dist2D(Me->GetActorLocation(), DragGoal) < 200.f || DragTime > 15.f)
		{
			StopMoving();
			Downed->EndDrag(TEXT("emmené dans le noir"));
			bDragDone = true;
			return ESelvaAIStep::Running;
		}
		if (!IsMoving())
		{
			MoveToGoalLocation(DragGoal, 120.f);
		}
		return ESelvaAIStep::Running;
	}
	// Déjà traîné une fois : il le garde, tourné vers les autres.
	if (bDragDone)
	{
		StopMoving();
		FaceTowards(Prey->GetActorLocation(), DeltaSeconds);
		return ESelvaAIStep::Running;
	}
	// Le saisir.
	SetState(TAG_SelvaAI_State_Hunt);
	SetSpeed(A->RunSpeed);
	if (FVector::Dist2D(Me->GetActorLocation(), Prey->GetActorLocation()) > 170.f)
	{
		if (!IsMoving() || CurrentMoveActor.Get() != Prey)
		{
			MoveToGoalActor(Prey, 90.f);
		}
		return ESelvaAIStep::Running;
	}
	StopMoving();
	// Vers le noir : à l'opposé des joueurs encore debout (et des feux), à 15 m.
	FVector Away = FVector::ZeroVector;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APawn* P = It->Get() ? It->Get()->GetPawn() : nullptr;
		if (P && P != Prey && SelvaAI::IsLivingPlayerPawn(P) && !SelvaAI::IsDownedPlayer(P))
		{
			Away += (Prey->GetActorLocation() - P->GetActorLocation()).GetSafeNormal2D();
		}
	}
	if (const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this))
	{
		FVector Fire;
		float Radius = 0.f;
		if (Lights->FindNearestFire(Prey->GetActorLocation(), 3000.f, Fire, Radius))
		{
			Away += (Prey->GetActorLocation() - Fire).GetSafeNormal2D() * 2.f;
		}
	}
	if (Away.IsNearlyZero())
	{
		Away = (Me->GetActorLocation() - Prey->GetActorLocation()).GetSafeNormal2D();
	}
	DragGoal = Prey->GetActorLocation() + Away.GetSafeNormal2D() * 1500.f;
	if (UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld()))
	{
		FNavLocation OnNav;
		if (Nav->ProjectPointToNavigation(DragGoal, OnNav, FVector(500.f, 500.f, 1000.f)))
		{
			DragGoal = OnNav.Location;
		}
	}
	if (Downed->BeginDrag(Me))
	{
		DragTime = 0.f;
		MoveToGoalLocation(DragGoal, 120.f);
	}
	return ESelvaAIStep::Running;
}

ESelvaAIStep ASelvaEnemyAIController::TickProwl(float DeltaSeconds, const FVector& TargetLocation)
{
	APawn* Me = GetPawn();
	const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this);
	FVector Fire;
	float Radius = 0.f;
	if (!Me || !Lights || !Lights->FindFireRefuge(TargetLocation, 0.f, Fire, Radius))
	{
		return ESelvaAIStep::Running;
	}
	const USelvaEnemyArchetype* A = GetArchetype();
	// Mémoire de la forêt, feu 1 : la forêt a compris le feu. Plus de ronde au bord : ils se postent
	// dans le noir, à l'écart de la lueur, immobiles, et attendent qu'il meure.
	const USelvaForestMemory* Memory = USelvaForestMemory::Get(this);
	if (Memory && Memory->GetResponseLevel(ESelvaForestTactic::Fire) >= 1)
	{
		if (!bWaitingFireOut)
		{
			bWaitingFireOut = true;
			UE_LOG(LogSelva, Log, TEXT("[IA] %s attend que le feu meure (lueur %.1f m)"), *Me->GetName(), Radius / 100.f);
		}
		SetState(TAG_SelvaAI_State_Stalk);
		if (TickFireCounter(DeltaSeconds, Fire, Radius, Target.Get()))
		{
			return ESelvaAIStep::Running;
		}
		const FVector MyLoc = Me->GetActorLocation();
		FVector FromFire = (MyLoc - Fire).GetSafeNormal2D();
		if (FromFire.IsNearlyZero())
		{
			FromFire = FVector::ForwardVector;
		}
		FVector Post = Fire + FromFire * (Radius + A->FireProwlMargin + 300.f);
		Post.Z = MyLoc.Z;
		if (FVector::Dist2D(MyLoc, Post) > 200.f)
		{
			SetSpeed(A->WalkSpeed);
			if (!IsMoving() || !CurrentMoveLocation.Equals(Post, 150.f))
			{
				MoveToGoalLocation(Post, 80.f);
			}
		}
		else
		{
			StopMoving();
			FaceTowards(TargetLocation, DeltaSeconds);
		}
		return ESelvaAIStep::Running;
	}
	if (GetEnemy() && GetEnemy()->GetStateTag() != TAG_SelvaAI_State_Prowl)
	{
		UE_LOG(LogSelva, Log, TEXT("[IA] %s rôde au bord du feu (à %.1f m du feu, lueur %.1f m)"), *Me->GetName(),
			FVector::Dist2D(Me->GetActorLocation(), Fire) / 100.f, Radius / 100.f);
	}
	SetState(TAG_SelvaAI_State_Prowl);
	SetSpeed(A->WalkSpeed * 1.5f);
	const float Ring = Radius + A->FireProwlMargin;
	const FVector MyLoc = Me->GetActorLocation();
	FVector FromFire = (MyLoc - Fire).GetSafeNormal2D();
	if (FromFire.IsNearlyZero())
	{
		FromFire = FVector::ForwardVector;
	}
	ProwlRepathLeft -= DeltaSeconds;
	const float DistToFire = FVector::Dist2D(MyLoc, Fire);
	if (DistToFire > Ring + 400.f)
	{
		// Encore loin : rejoindre le bord de la lueur, en courant.
		SetSpeed(A->RunSpeed);
		FVector Edge = Fire + FromFire * Ring;
		Edge.Z = MyLoc.Z;
		if (!IsMoving() || !CurrentMoveLocation.Equals(Edge, 150.f))
		{
			MoveToGoalLocation(Edge, 80.f);
		}
		return ESelvaAIStep::Running;
	}
	if (ProwlRepathLeft <= 0.f || !IsMoving())
	{
		ProwlRepathLeft = FMath::FRandRange(1.5f, 3.f);
		if (FMath::FRand() < 0.2f)
		{
			ProwlDirection = -ProwlDirection;
		}
		if (FMath::FRand() < 0.25f)
		{
			StopMoving(); // s'arrête et fixe le feu un moment
		}
		else
		{
			const float Angle = FMath::Atan2(FromFire.Y, FromFire.X) + ProwlDirection * FMath::DegreesToRadians(35.f);
			FVector Goal = Fire + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Ring;
			Goal.Z = MyLoc.Z;
			MoveToGoalLocation(Goal, 60.f);
		}
	}
	if (!IsMoving())
	{
		FaceTowards(TargetLocation, DeltaSeconds);
	}
	return ESelvaAIStep::Running;
}

namespace
{
	/** Feu 2 : un seul mutant par feu jette les mottes (les autres attendent ou lancent des pierres). */
	TMap<FIntPoint, TWeakObjectPtr<AController>> GFireClodThrowers;
}

bool ASelvaEnemyAIController::TickFireCounter(float DeltaSeconds, const FVector& Fire, float Radius, AActor* T)
{
	const USelvaForestMemory* Memory = USelvaForestMemory::Get(this);
	USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this);
	APawn* Me = GetPawn();
	const int32 Level = Memory ? Memory->GetResponseLevel(ESelvaForestTactic::Fire) : 0;
	if (!Me || !Lights || Level < 2)
	{
		return false;
	}
	const USelvaEnemyArchetype* A = GetArchetype();
	const FIntPoint Key(FMath::RoundToInt(Fire.X / 100.f), FMath::RoundToInt(Fire.Y / 100.f));
	TWeakObjectPtr<AController>& Thrower = GFireClodThrowers.FindOrAdd(Key);
	if (!Thrower.IsValid() || !Thrower->GetPawn())
	{
		Thrower = this;
		ClodTime = 0.f;
	}
	const FVector MyLoc = Me->GetActorLocation();
	if (Thrower.Get() == this)
	{
		// Feu 2 : au bord de la lueur, il jette des mottes de terre jusqu'à étouffer le feu (4 s).
		FVector FromFire = (MyLoc - Fire).GetSafeNormal2D();
		if (FromFire.IsNearlyZero())
		{
			FromFire = FVector::ForwardVector;
		}
		// Lancer depuis le bord de la lueur (le déplacement ne l'emmène jamais plus près du feu).
		FVector Edge = Fire + FromFire * (Radius + A->FireProwlMargin);
		Edge.Z = MyLoc.Z;
		if (FVector::Dist2D(MyLoc, Edge) > 250.f)
		{
			SetSpeed(A->RunSpeed);
			if (!IsMoving() || !CurrentMoveLocation.Equals(Edge, 100.f))
			{
				MoveToGoalLocation(Edge, 60.f);
			}
			return true;
		}
		StopMoving();
		FaceTowards(Fire, DeltaSeconds);
		if (ClodTime <= 0.f)
		{
			UE_LOG(LogSelva, Log, TEXT("[Mémoire] %s jette des mottes de terre sur le feu"), *Me->GetName());
		}
		ClodTime += DeltaSeconds;
		if (ClodTime >= 4.f)
		{
			Lights->ExtinguishFire(Fire, 200.f, Me);
			GFireClodThrowers.Remove(Key);
			ClodTime = 0.f;
		}
		return true;
	}
	// Feu 3 : les autres harcèlent à coups de pierres ceux qui restent dans la lueur.
	StoneCooldown -= DeltaSeconds;
	if (Level >= 3 && StoneCooldown <= 0.f && SelvaAI::IsLivingPlayerPawn(T) && !SelvaAI::IsDownedPlayer(T)
		&& FVector::Dist(MyLoc, T->GetActorLocation()) < 2500.f && IsTargetVisible())
	{
		StoneCooldown = FMath::FRandRange(2.5f, 4.f);
		FaceTowards(T->GetActorLocation(), 1.f);
		if (ASelvaEnemyCharacter* Enemy = GetEnemy())
		{
			Enemy->PlayAttack();
		}
		UGameplayStatics::ApplyDamage(T, 6.f, this, Me, nullptr);
		SelvaAI::ReportNoise(Me, T->GetActorLocation(), 0.6f, TAG_SelvaNoise_Impact, 1500.f);
		UE_LOG(LogSelva, Log, TEXT("[Mémoire] %s jette une pierre sur %s depuis le noir"), *Me->GetName(), *T->GetName());
	}
	return false;
}

bool ASelvaEnemyAIController::TryRecoilFromTorch(AActor* T)
{
	const USelvaEnemyArchetype* A = GetArchetype();
	APawn* Me = GetPawn();
	const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this);
	const double Now = GetWorld()->GetTimeSeconds();
	if (!Me || !T || !Lights || A->TorchReaction != ESelvaLightReaction::BacksAway || Now - LastRecoilTime < 2.0
		|| FVector::Dist2D(Me->GetActorLocation(), T->GetActorLocation()) > A->TorchBackAwayDistance || !Lights->IsHoldingTorch(T))
	{
		return false;
	}
	// Un pas en arrière (deux mètres et demi), face à la flamme, puis il revient.
	FVector Goal = Me->GetActorLocation() + (Me->GetActorLocation() - T->GetActorLocation()).GetSafeNormal2D() * 250.f;
	ClampOutOfFire(Goal);
	SetSpeed(A->WalkSpeed * 2.f);
	MoveToGoalLocation(Goal, 40.f);
	if (ACharacter* EnemyCharacter = Cast<ACharacter>(Me))
	{
		EnemyCharacter->GetCharacterMovement()->bOrientRotationToMovement = false;
	}
	RecoilTimeLeft = 0.9f;
	LastRecoilTime = Now;
	if (ASelvaEnemyCharacter* Enemy = GetEnemy())
	{
		Enemy->BurnFungus(T); // la flamme de si près brûle les champignons (Entrelacs, Souche)
	}
	SetState(TAG_SelvaAI_State_Recoil);
	UE_LOG(LogSelva, Log, TEXT("[IA] %s recule devant la torche de %s"), *Me->GetName(), *T->GetName());
	return true;
}

// ---------------------------------------------------------------------------------------
// Étapes : figé, Souriant
// ---------------------------------------------------------------------------------------

void ASelvaEnemyAIController::BeginFreeze()
{
	StopMoving();
	SetState(TAG_SelvaAI_State_Frozen);
}

ESelvaAIStep ASelvaEnemyAIController::TickFreeze(float DeltaSeconds)
{
	StopMoving();
	SetState(TAG_SelvaAI_State_Frozen);
	return ESelvaAIStep::Running;
}

void ASelvaEnemyAIController::BeginSmiler()
{
	UnwatchedTime = 0.f;
	bSmilerRushing = false;
	bSmilerWasWatched = false;
	StopMoving();
	SetState(TAG_SelvaAI_State_Idle);
}

ESelvaAIStep ASelvaEnemyAIController::TickSmiler(float DeltaSeconds)
{
	APawn* Me = GetPawn();
	const USelvaWatchSubsystem* Watch = USelvaWatchSubsystem::Get(this);
	if (!Me || !Watch)
	{
		return ESelvaAIStep::Running;
	}
	const USelvaEnemyArchetype* A = GetArchetype();
	UCharacterMovementComponent* Move = Cast<ACharacter>(Me) ? Cast<ACharacter>(Me)->GetCharacterMovement() : nullptr;
	ContactCooldownLeft -= DeltaSeconds;

	// Regardé : arrêt net, dans la pose où on l'a surpris.
	APawn* Watcher = nullptr;
	if (Watch->IsWatched(Me, &Watcher))
	{
		UnwatchedTime = 0.f;
		if (!bSmilerWasWatched)
		{
			bSmilerWasWatched = true;
			StopMoving();
			if (Move)
			{
				Move->StopMovementImmediately();
			}
			UE_LOG(LogSelva, Log, TEXT("[IA] %s figé : regardé par %s"), *Me->GetName(), *GetNameSafe(Watcher));
		}
		bSmilerRushing = false;
		bFrozenNow = true;
		SetState(TAG_SelvaAI_State_Frozen);
		return ESelvaAIStep::Running;
	}
	bSmilerWasWatched = false;

	// Le regard vient de le quitter : petit délai (latence réseau), ou repos après un contact.
	UnwatchedTime += DeltaSeconds;
	if (UnwatchedTime < A->DepartDelay || ContactCooldownLeft > 0.f)
	{
		if (bSmilerRushing)
		{
			StopMoving();
			bSmilerRushing = false;
		}
		return ESelvaAIStep::Running;
	}

	// Le joueur marqué le plus proche.
	TArray<APawn*> Marked;
	Watch->GetMarkedPlayers(Me, Marked);
	APawn* Best = nullptr;
	float BestDist = TNumericLimits<float>::Max();
	for (APawn* Player : Marked)
	{
		if (SelvaAI::IsDownedPlayer(Player))
		{
			continue; // déjà à terre : il passe au suivant
		}
		const float Dist = FVector::DistSquared(Player->GetActorLocation(), Me->GetActorLocation());
		if (Dist < BestDist)
		{
			BestDist = Dist;
			Best = Player;
		}
	}
	bFrozenNow = false;
	if (!Best)
	{
		// Personne ne l'a encore vu : il attend, immobile, qu'on le croise.
		if (bSmilerRushing)
		{
			StopMoving();
			bSmilerRushing = false;
		}
		SetState(TAG_SelvaAI_State_Idle);
		return ESelvaAIStep::Running;
	}
	Target = Best;

	const float Reach = Me->GetSimpleCollisionRadius() + Best->GetSimpleCollisionRadius() + A->AttackRange;
	const FVector ToTarget = Best->GetActorLocation() - Me->GetActorLocation();
	if (ToTarget.Size2D() <= Reach && FMath::Abs(ToTarget.Z) < 160.f)
	{
		// Contact : saisie et mise à terre (lot 4). Un allié devra le relever.
		StopMoving();
		if (Move)
		{
			Move->StopMovementImmediately();
		}
		bSmilerRushing = false;
		ContactCooldownLeft = A->ContactCooldown;
		FaceTowards(Best->GetActorLocation(), 1.f);
		if (ASelvaEnemyCharacter* Enemy = GetEnemy())
		{
			Enemy->PlayAttack();
		}
		SetState(TAG_SelvaAI_State_Strike);
		UGameplayStatics::ApplyDamage(Best, A->ContactDamage, this, Me, nullptr);
		bool bTakenDown = false;
		if (const ASelvaCharacter* Survivor = Cast<ASelvaCharacter>(Best))
		{
			USelvaSurvivalComponent* Survival = Survivor->GetSurvival();
			const USelvaDownedComponent* Downed = Survivor->FindComponentByClass<USelvaDownedComponent>();
			if (Survival && !Survival->IsDead() && Downed && !Downed->IsIncapacitated())
			{
				Survival->ApplyDamage(1.e6f); // passe à terre (pas de mort directe)
			}
			bTakenDown = Downed && Downed->IsDowned();
		}
		if (USelvaEnemyDirector* Director = USelvaEnemyDirector::Get(this))
		{
			Director->NotifyPlayerDamaged(A->ContactDamage);
		}
		UE_LOG(LogSelva, Log, TEXT("[IA] %s saisit %s (%.0f)%s"), *Me->GetName(), *Best->GetName(), A->ContactDamage, bTakenDown ? TEXT(" et le met à terre") : TEXT(""));
		return ESelvaAIStep::Running;
	}

	SetSpeed(A->SprintSpeed);
	SetState(TAG_SelvaAI_State_Rush);
	if (!bSmilerRushing || !IsMoving() || CurrentMoveActor.Get() != Best)
	{
		if (!bSmilerRushing)
		{
			UE_LOG(LogSelva, Log, TEXT("[IA] %s fonce vers %s (%.0f m)"), *Me->GetName(), *Best->GetName(), ToTarget.Size() / 100.f);
		}
		bSmilerRushing = true;
		MoveToGoalActor(Best, Reach * 0.5f);
	}
	return ESelvaAIStep::Running;
}

// ---------------------------------------------------------------------------------------
// Étapes : frapper
// ---------------------------------------------------------------------------------------

void ASelvaEnemyAIController::BeginStrike()
{
	StopMoving();
	StrikeTime = 0.f;
	bStrikeImpactDone = false;
	bStrikeCancelled = false;
	SetState(TAG_SelvaAI_State_Strike);
	if (ASelvaEnemyCharacter* Enemy = GetEnemy())
	{
		Enemy->PlayAttack();
	}
}

ESelvaAIStep ASelvaEnemyAIController::TickStrike(float DeltaSeconds)
{
	const USelvaEnemyArchetype* A = GetArchetype();
	APawn* Me = GetPawn();
	AActor* T = Target.Get();
	StrikeTime += DeltaSeconds;
	// La proie meurt ou tombe à terre pendant l'élan : le coup s'arrête là.
	if (!bStrikeImpactDone && (!SelvaAI::IsLivingPlayerPawn(T) || SelvaAI::IsDownedPlayer(T)))
	{
		bStrikeCancelled = true;
		bStrikeImpactDone = true;
		StrikeTime = FMath::Max(StrikeTime, A->AttackWindup);
	}
	if (T && StrikeTime < A->AttackWindup)
	{
		FaceTowards(T->GetActorLocation(), DeltaSeconds);
	}
	if (!bStrikeImpactDone && StrikeTime >= A->AttackWindup)
	{
		bStrikeImpactDone = true;
		if (!bStrikeCancelled && Me && SelvaAI::IsLivingPlayerPawn(T))
		{
			const FVector ToTarget = T->GetActorLocation() - Me->GetActorLocation();
			const bool bInReach = ToTarget.Size2D() <= StrikeReach() + 40.f && FMath::Abs(ToTarget.Z) < 160.f;
			// La Souche attrape tout autour d'elle, tant qu'il lui reste des bras.
			const bool bGrab = A->GrabPull > 0.f;
			const bool bInFront = bGrab || FVector::DotProduct(Me->GetActorForwardVector(), ToTarget.GetSafeNormal2D()) > 0.35f;
			const bool bHasArms = A->ArmCount <= 0 || (GetEnemy() && GetEnemy()->GetArmsLeft() > 0);
			if (bInReach && bInFront && !bHasArms)
			{
				UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s n'a plus de bras pour saisir %s"), *Me->GetName(), *T->GetName());
			}
			if (bInReach && bInFront && bHasArms)
			{
				UGameplayStatics::ApplyDamage(T, A->AttackDamage, this, Me, nullptr);
				if (bGrab)
				{
					if (ACharacter* Prey = Cast<ACharacter>(T))
					{
						Prey->LaunchCharacter(-ToTarget.GetSafeNormal2D() * A->GrabPull + FVector(0.f, 0.f, 120.f), true, true);
						UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s saisit %s et le tire vers lui"), *Me->GetName(), *T->GetName());
					}
				}
				UE_LOG(LogSelva, Log, TEXT("[IA] %s frappe %s (%.0f)"), *Me->GetName(), *T->GetName(), A->AttackDamage);
				if (USelvaEnemyDirector* Director = USelvaEnemyDirector::Get(this))
				{
					Director->NotifyPlayerDamaged(A->AttackDamage);
				}
			}
		}
	}
	if (StrikeTime >= A->AttackWindup + A->AttackRecovery)
	{
		if (USelvaSquad* S = Squad.Get())
		{
			S->ReleaseStrikeToken(this); // au suivant
		}
		LastStrikeEndTime = GetWorld()->GetTimeSeconds();
		return ESelvaAIStep::Succeeded;
	}
	return ESelvaAIStep::Running;
}

void ASelvaEnemyAIController::EndStep()
{
	StopMoving();
}

// ---------------------------------------------------------------------------------------
// Déplacement
// ---------------------------------------------------------------------------------------

void ASelvaEnemyAIController::SetSpeed(float Speed)
{
	RequestedSpeed = Speed;
	if (const ACharacter* EnemyCharacter = Cast<ACharacter>(GetPawn()))
	{
		EnemyCharacter->GetCharacterMovement()->MaxWalkSpeed = Speed;
	}
}

void ASelvaEnemyAIController::SetState(const FGameplayTag& Tag)
{
	if (ASelvaEnemyCharacter* Enemy = GetEnemy())
	{
		Enemy->SetStateTag(Tag);
	}
}

void ASelvaEnemyAIController::MoveToGoalActor(AActor* Goal, float Acceptance)
{
	FVector GoalLocation = Goal ? Goal->GetActorLocation() : FVector::ZeroVector;
	if (Goal && ClampOutOfFire(GoalLocation))
	{
		MoveToGoalLocation(GoalLocation, Acceptance); // la cible est dans la lueur : jusqu'au bord seulement
		return;
	}
	bSteering = false;
	CurrentMoveActor = Goal;
	const EPathFollowingRequestResult::Type Result = MoveToActor(Goal, FMath::Max(10.f, Acceptance), true, true, true, nullptr, true);
	if (Result == EPathFollowingRequestResult::Failed)
	{
		bSteering = true;
		SteerGoalActor = Goal;
		SteerAcceptance = Acceptance;
		StuckTime = 0.f;
	}
}

void ASelvaEnemyAIController::MoveToGoalLocation(const FVector& InGoal, float Acceptance)
{
	FVector Goal = InGoal;
	ClampOutOfFire(Goal);
	bSteering = false;
	CurrentMoveActor = nullptr;
	CurrentMoveLocation = Goal;
	const EPathFollowingRequestResult::Type Result = MoveToLocation(Goal, Acceptance, true, true, true, true, nullptr, true);
	if (Result == EPathFollowingRequestResult::Failed)
	{
		bSteering = true;
		SteerGoalActor = nullptr;
		SteerGoalLocation = Goal;
		SteerAcceptance = Acceptance;
		StuckTime = 0.f;
	}
}

void ASelvaEnemyAIController::StopMoving()
{
	bSteering = false;
	SteerGoalActor = nullptr;
	CurrentMoveActor = nullptr;
	SteerDetourLeft = 0.f;
	StopMovement();
}

bool ASelvaEnemyAIController::IsMoving() const
{
	return bSteering || GetMoveStatus() == EPathFollowingStatus::Moving;
}

void ASelvaEnemyAIController::TickSteering(float DeltaSeconds)
{
	APawn* Me = GetPawn();
	if (!bSteering || !Me)
	{
		return;
	}
	const FVector Goal = SteerGoalActor.IsValid() ? SteerGoalActor->GetActorLocation() : SteerGoalLocation;
	FVector ToGoal = Goal - Me->GetActorLocation();
	ToGoal.Z = 0.f;
	if (ToGoal.Size() <= SteerAcceptance)
	{
		bSteering = false; // arrivé
		return;
	}
	FVector Desired = ToGoal.GetSafeNormal();

	// Évitement simple : un balayage devant soi ; s'il touche un obstacle non praticable (tronc,
	// rocher), on essaie des directions de plus en plus écartées et on garde le détour un moment.
	NextObstacleCheck -= DeltaSeconds;
	if (SteerDetourLeft > 0.f)
	{
		SteerDetourLeft -= DeltaSeconds;
		Desired = SteerDirection;
	}
	else if (NextObstacleCheck <= 0.f)
	{
		// Plus il va vite, plus il regarde loin et souvent (le Souriant sprinte à 20 m/s).
		const float Speed = Me->GetVelocity().Size2D();
		NextObstacleCheck = FMath::Clamp(0.15f * 430.f / FMath::Max(Speed, 1.f), 0.03f, 0.15f);
		const float LookAhead = FMath::Max(160.f, Speed * 0.2f);
		const FVector Start = Me->GetActorLocation() + FVector(0.f, 0.f, 20.f);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaSteer), false, Me);
		if (SteerGoalActor.IsValid())
		{
			Params.AddIgnoredActor(SteerGoalActor.Get());
		}
		const FCollisionShape Sphere = FCollisionShape::MakeSphere(30.f);
		auto IsBlocked = [&](const FVector& Dir)
		{
			FHitResult Hit;
			return Me->GetWorld()->SweepSingleByChannel(Hit, Start, Start + Dir * LookAhead, FQuat::Identity, ECC_Pawn, Sphere, Params)
				&& Hit.ImpactNormal.Z < 0.6f && !Cast<APawn>(Hit.GetActor());
		};
		if (IsBlocked(Desired))
		{
			static const float Angles[] = { 35.f, -35.f, 70.f, -70.f, 110.f, -110.f };
			for (float Angle : Angles)
			{
				const FVector Dir = Desired.RotateAngleAxis(Angle, FVector::UpVector);
				if (!IsBlocked(Dir))
				{
					SteerDirection = Dir;
					SteerDetourLeft = 0.6f;
					Desired = Dir;
					break;
				}
			}
		}
	}

	// Coincé (vitesse nulle malgré l'envie d'avancer) : détour au hasard.
	if (Me->GetVelocity().Size2D() < 20.f)
	{
		StuckTime += DeltaSeconds;
		if (StuckTime > 0.8f)
		{
			StuckTime = 0.f;
			SteerDirection = Desired.RotateAngleAxis(FMath::RandBool() ? 90.f : -90.f, FVector::UpVector);
			SteerDetourLeft = 0.8f;
		}
	}
	else
	{
		StuckTime = 0.f;
	}
	// Feu à éviter : ne jamais entrer dans sa lueur, la longer.
	if (ShouldAvoidFire())
	{
		if (const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this))
		{
			FVector Fire;
			float Radius = 0.f;
			const FVector MyLoc = Me->GetActorLocation();
			if (Lights->FindFireRefuge(MyLoc + Desired * 120.f, GetArchetype()->FireProwlMargin * 0.5f, Fire, Radius))
			{
				const FVector Out = (MyLoc - Fire).GetSafeNormal2D();
				if (FVector::Dist2D(MyLoc, Fire) < Radius)
				{
					Desired = Out; // déjà dedans (feu allumé à côté de lui) : il sort
				}
				else
				{
					FVector Tangent = FVector::CrossProduct(FVector::UpVector, Out);
					if (FVector::DotProduct(Tangent, Desired) < 0.f)
					{
						Tangent = -Tangent;
					}
					Desired = (Tangent + Out * 0.3f).GetSafeNormal();
				}
			}
		}
	}
	Me->AddMovementInput(Desired, 1.f);
}

void ASelvaEnemyAIController::FaceTowards(const FVector& Location, float DeltaSeconds)
{
	APawn* Me = GetPawn();
	if (!Me)
	{
		return;
	}
	const FVector Dir = (Location - Me->GetActorLocation()).GetSafeNormal2D();
	if (Dir.IsNearlyZero())
	{
		return;
	}
	const FRotator Current = Me->GetActorRotation();
	const float Rate = 300.f; // degrés par seconde : il se tourne lentement vers vous
	const FRotator Wanted(0.f, Dir.Rotation().Yaw, 0.f);
	Me->SetActorRotation(FMath::RInterpConstantTo(Current, Wanted, DeltaSeconds, Rate));
}

// ---------------------------------------------------------------------------------------
// Boucle
// ---------------------------------------------------------------------------------------

void ASelvaEnemyAIController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	ASelvaEnemyCharacter* Enemy = GetEnemy();
	if (!Enemy || Enemy->IsDead())
	{
		return;
	}
	if (bFrozen)
	{
		StopMoving();
		return;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	if (Now >= NextThinkTime)
	{
		NextThinkTime = Now + ThinkInterval;
		EmitPlayerFootsteps();
		RefreshMemory();
		SenseLights();
		SelectTarget();
	}

	if (StaggerTimeLeft > 0.f)
	{
		StaggerTimeLeft -= DeltaSeconds;
		Enemy->SetStateTag(TAG_SelvaAI_State_Stagger);
	}

	if (RecoilTimeLeft > 0.f)
	{
		RecoilTimeLeft -= DeltaSeconds;
		if (RecoilTimeLeft <= 0.f)
		{
			Enemy->GetCharacterMovement()->bOrientRotationToMovement = true;
		}
	}
	// Bestiaire du lot 7 (parois, plafond, enterré...) : prend la main quand il le faut.
	if (TickBestiary(DeltaSeconds))
	{
		return;
	}
	UpdateBeamFreeze(DeltaSeconds);
	if (UpdateLampFlee(DeltaSeconds))
	{
		TickSteering(DeltaSeconds);
		return;
	}

	if (!StateTreeComponent)
	{
		TickNativeBrain(DeltaSeconds);
	}
	ApplyGait(DeltaSeconds);
	TickBlindCharge(DeltaSeconds);
	TickSteering(DeltaSeconds);

	if (bDebugDraw)
	{
		DrawDebug();
	}
}

bool ASelvaEnemyAIController::IsBlind() const
{
	return GetArchetype()->Behavior == ESelvaEnemyBehavior::Blind;
}

void ASelvaEnemyAIController::TickBlindCharge(float DeltaSeconds)
{
	// Couronné lancé à pleine charge qui bute contre un mur : il s'assomme (3 s).
	ACharacter* Me = Cast<ACharacter>(GetPawn());
	if (!Me || !IsBlind() || !bCharging || IsStaggered())
	{
		BlockedTime = 0.f;
		return;
	}
	const float Speed = Me->GetVelocity().Size2D();
	BlockedTime = (Speed < 150.f && IsMoving()) ? BlockedTime + DeltaSeconds : 0.f;
	if (BlockedTime < 0.25f)
	{
		return;
	}
	BlockedTime = 0.f;
	FHitResult Hit;
	const FVector Start = Me->GetActorLocation();
	const FVector Dir = (CurrentMoveLocation - Start).GetSafeNormal2D();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaBlindWall), false, Me);
	if (!Dir.IsNearlyZero() && GetWorld()->LineTraceSingleByChannel(Hit, Start, Start + Dir * (Me->GetSimpleCollisionRadius() + 80.f), ECC_WorldStatic, Params))
	{
		bCharging = false;
		ExtendStagger(3.f);
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s se fracasse contre %s : sonné"), *Me->GetName(), *GetNameSafe(Hit.GetActor()));
	}
}

bool ASelvaEnemyAIController::UpdateLampFlee(float DeltaSeconds)
{
	const USelvaEnemyArchetype* A = GetArchetype();
	APawn* Me = GetPawn();
	if (!Me || A->LampReaction != ESelvaLightReaction::Flees)
	{
		return false;
	}
	if (FleeTimeLeft > 0.f)
	{
		FleeTimeLeft -= DeltaSeconds;
		SetState(TAG_SelvaAI_State_Recoil);
		if (FleeTimeLeft <= 0.f)
		{
			StopMoving();
		}
		return true;
	}
	NextFleeCheck -= DeltaSeconds;
	if (NextFleeCheck > 0.f)
	{
		return false;
	}
	NextFleeCheck = 0.15f;
	// Une lumière vive braquée sur lui, d'assez près (15 m) : il fuit hors du faisceau.
	AActor* BeamOwner = nullptr;
	const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this);
	if (!Lights || !Lights->IsInBeam(Me, &BeamOwner) || !SelvaAI::IsLivingPlayerPawn(BeamOwner)
		|| FVector::Dist(BeamOwner->GetActorLocation(), Me->GetActorLocation()) > 1500.f)
	{
		return false;
	}
	Remember(BeamOwner, BeamOwner->GetActorLocation(), true);
	bStrikeCancelled = true;
	if (BrainMode == EBrainMode::Strike)
	{
		bStrikeImpactDone = true;
	}
	const FVector Away = (Me->GetActorLocation() - BeamOwner->GetActorLocation()).GetSafeNormal2D();
	// De côté autant qu'en arrière : il sort du cône plutôt que de reculer dedans.
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Away) * (FMath::RandBool() ? 1.f : -1.f);
	FVector Goal = Me->GetActorLocation() + (Away + Side * 0.8f).GetSafeNormal2D() * 700.f;
	ClampOutOfFire(Goal);
	SetSpeed(FMath::Max(A->RunSpeed, A->BurstSpeed));
	MoveToGoalLocation(Goal, 60.f);
	FleeTimeLeft = 1.2f;
	SetState(TAG_SelvaAI_State_Recoil);
	UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s fuit la lampe de %s"), *Me->GetName(), *BeamOwner->GetName());
	return true;
}

void ASelvaEnemyAIController::ApplyGait(float DeltaSeconds)
{
	const USelvaEnemyArchetype* A = GetArchetype();
	ACharacter* Me = Cast<ACharacter>(GetPawn());
	if (!Me)
	{
		return;
	}
	float& MaxSpeed = Me->GetCharacterMovement()->MaxWalkSpeed;
	// Entrelacs : en course, des bonds très rapides coupés d'arrêts nets.
	if (A->BurstSpeed > 0.f && RequestedSpeed > A->WalkSpeed * 1.5f)
	{
		BurstClock -= DeltaSeconds;
		if (BurstClock <= 0.f)
		{
			bBurstOn = !bBurstOn;
			const FVector2D Range = bBurstOn ? A->BurstTime : A->BurstPause;
			BurstClock = FMath::FRandRange(Range.X, Range.Y);
		}
		MaxSpeed = bBurstOn ? A->BurstSpeed : 40.f;
	}
	// Souche : à portée de sa cible, elle s'enracine et ne bouge plus ; ses bras vont chercher.
	if (A->RootMargin >= 0.f)
	{
		const AActor* T = Target.Get();
		const float Dist = T ? FVector::Dist2D(T->GetActorLocation(), Me->GetActorLocation()) : TNumericLimits<float>::Max();
		const bool bWantRoot = SelvaAI::IsLivingPlayerPawn(T) && Dist <= StrikeReach() + A->RootMargin;
		const bool bWantFree = !bWantRoot && Dist > StrikeReach() + A->RootMargin + 300.f;
		if (bWantRoot && !bRooted)
		{
			bRooted = true;
			UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s s'enracine (cible à %.1f m)"), *Me->GetName(), Dist / 100.f);
		}
		else if (bRooted && bWantFree)
		{
			bRooted = false;
			UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s se déracine"), *Me->GetName());
		}
		if (bRooted)
		{
			MaxSpeed = 0.f;
		}
	}
}

void ASelvaEnemyAIController::TickNativeBrain(float DeltaSeconds)
{
	if (!bBrainStarted)
	{
		bBrainStarted = true;
		if (GetArchetype()->Behavior == ESelvaEnemyBehavior::Smiler)
		{
			BrainMode = EBrainMode::Smiler;
			BeginSmiler();
		}
		else
		{
			BrainMode = EBrainMode::Wander;
			BeginWander();
		}
	}
	// Groupe : observer, encercler, se replier priment sur la chasse individuelle (sauf coup en cours).
	if (Squad.IsValid() && BrainMode != EBrainMode::Smiler)
	{
		const bool bHold = HasSquadHoldOrder();
		if (bHold && BrainMode != EBrainMode::Strike && !IsDragging())
		{
			if (BrainMode != EBrainMode::Squad)
			{
				EndStep();
				BrainMode = EBrainMode::Squad;
			}
			TickSquadOrder(DeltaSeconds);
			return;
		}
		if (!bHold && BrainMode == EBrainMode::Squad)
		{
			EndStep();
			BrainMode = EBrainMode::Wander;
			BeginWander();
			// À l'assaut, seul le Meneur pousse le cri (s'il voit la proie).
			bAlertDone = GetSquadRole() != ESelvaSquadRole::Leader;
		}
	}

	switch (BrainMode)
	{
	case EBrainMode::Squad:
		BrainMode = EBrainMode::Wander;
		BeginWander();
		break;

	case EBrainMode::Wander:
		TickWander(DeltaSeconds);
		if (HasTarget())
		{
			EndStep();
			BrainMode = EBrainMode::Hunt;
			BeginHunt();
		}
		break;

	case EBrainMode::Hunt:
	{
		const ESelvaAIStep Step = TickHunt(DeltaSeconds);
		if (Step == ESelvaAIStep::Succeeded)
		{
			BrainMode = EBrainMode::Strike;
			BeginStrike();
		}
		else if (Step == ESelvaAIStep::Failed)
		{
			EndStep();
			BrainMode = EBrainMode::Wander;
			BeginWander();
		}
		break;
	}

	case EBrainMode::Strike:
		if (TickStrike(DeltaSeconds) != ESelvaAIStep::Running)
		{
			BrainMode = EBrainMode::Hunt;
			BeginHunt();
		}
		break;

	case EBrainMode::Smiler:
		TickSmiler(DeltaSeconds);
		break;
	}
}

void ASelvaEnemyAIController::DrawDebug() const
{
#if ENABLE_DRAW_DEBUG
	const ASelvaEnemyCharacter* Enemy = GetEnemy();
	if (!Enemy)
	{
		return;
	}
	const FString State = Enemy->GetStateTag().GetTagName().ToString().Replace(TEXT("Selva.AI.State."), TEXT(""));
	const FString Text = FString::Printf(TEXT("%s | cible %s%s | %s%s%s"), *State, *GetNameSafe(Target.Get()),
		IsTargetVisible() ? TEXT(" (vue)") : TEXT(""), bSteering ? TEXT("guidage") : TEXT("nav"),
		bInBeam ? TEXT(" | faisceau") : TEXT(""), IsWatchedByPlayer() ? TEXT(" | regardé") : TEXT(""));
	const FString SquadText = Squad.IsValid() ? FString::Printf(TEXT("\nG%d %s %s"), Squad->GetId(), USelvaSquad::RoleName(GetSquadRole()),
		USelvaSquad::TacticName(Squad->GetTactic())) : FString();
	DrawDebugString(GetWorld(), FVector(0.f, 0.f, 120.f), Text + SquadText, const_cast<ASelvaEnemyCharacter*>(Enemy), FColor::Orange, 0.f, true);
	if (const FKnownTarget* K = FindKnown(Target.Get()))
	{
		DrawDebugLine(GetWorld(), Enemy->GetActorLocation(), K->LastKnownLocation, IsTargetVisible() ? FColor::Red : FColor::Yellow, false, 0.f, 0, 2.f);
	}
#endif
}
