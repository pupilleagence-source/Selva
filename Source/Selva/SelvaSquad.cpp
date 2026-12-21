// Selva - groupe de mutants (lot 3).

#include "SelvaSquad.h"

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaEnemyAIController.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaHealthComponent.h"

namespace
{
	constexpr float ObserveRadius = 2500.f;   // se tient à 25 m pour regarder
	constexpr float RingRadius = 900.f;       // cercle d'encerclement
	constexpr float LookoutRadius = 1800.f;   // le Guetteur reste en retrait
	constexpr float SlotTolerance = 220.f;    // « en place »
	constexpr float RetreatDistance = 4500.f;
	constexpr float ForgetAfter = 10.f;       // proie perdue de vue par tout le groupe depuis 10 s
	constexpr double StrikeTokenLife = 2.5;
	constexpr float WatchLookoutRadius = 3300.f; // silhouettes : le Guetteur reste un peu plus loin
}

const TCHAR* USelvaSquad::TacticName(ESelvaSquadTactic T)
{
	switch (T)
	{
	case ESelvaSquadTactic::Observe: return TEXT("observe");
	case ESelvaSquadTactic::Encircle: return TEXT("encercle");
	case ESelvaSquadTactic::Attack: return TEXT("attaque");
	case ESelvaSquadTactic::Retreat: return TEXT("se replie");
	default: return TEXT("rôde");
	}
}

const TCHAR* USelvaSquad::RoleName(ESelvaSquadRole R)
{
	switch (R)
	{
	case ESelvaSquadRole::Leader: return TEXT("Meneur");
	case ESelvaSquadRole::Beater: return TEXT("Rabatteur");
	case ESelvaSquadRole::Flanker: return TEXT("Flanqueur");
	case ESelvaSquadRole::Lookout: return TEXT("Guetteur");
	default: return TEXT("-");
	}
}

void USelvaSquad::Init(int32 InId, const TArray<ASelvaEnemyCharacter*>& InMembers)
{
	Id = InId;
	for (ASelvaEnemyCharacter* Enemy : InMembers)
	{
		if (ASelvaEnemyAIController* AI = Enemy ? Cast<ASelvaEnemyAIController>(Enemy->GetController()) : nullptr)
		{
			FMember& M = Members.AddDefaulted_GetRef();
			M.Controller = AI;
			AI->SetSquad(this);
		}
	}
	InitialCount = Members.Num();
	AssignRoles();
	ObserveDuration = FMath::FRandRange(4.f, 8.f);
	FString Roles;
	for (const FMember& M : Members)
	{
		Roles += FString::Printf(TEXT(" %s=%s"), *GetNameSafe(M.Controller.IsValid() ? M.Controller->GetPawn() : nullptr), RoleName(M.Role));
	}
	UE_LOG(LogSelva, Log, TEXT("[Groupe] G%d formé (%d) :%s"), Id, InitialCount, *Roles);
}

ASelvaEnemyAIController* USelvaSquad::GetController(const FMember& M) const
{
	ASelvaEnemyAIController* AI = M.Controller.Get();
	const ASelvaEnemyCharacter* Enemy = AI ? AI->GetEnemy() : nullptr;
	return (Enemy && !Enemy->IsDead()) ? AI : nullptr;
}

bool USelvaSquad::IsEmpty() const
{
	return NumAlive() == 0;
}

int32 USelvaSquad::NumAlive() const
{
	int32 Count = 0;
	for (const FMember& M : Members)
	{
		Count += GetController(M) ? 1 : 0;
	}
	return Count;
}

void USelvaSquad::AssignRoles()
{
	// Meneur, Rabatteur, puis Flanqueurs ; à partir de 4, le dernier fait le Guetteur.
	TArray<FMember*> Alive;
	for (FMember& M : Members)
	{
		if (GetController(M))
		{
			Alive.Add(&M);
		}
		else
		{
			M.Role = ESelvaSquadRole::None;
		}
	}
	for (int32 Index = 0; Index < Alive.Num(); ++Index)
	{
		ESelvaSquadRole Role = ESelvaSquadRole::Flanker;
		if (Index == 0)
		{
			Role = ESelvaSquadRole::Leader;
		}
		else if (Index == 1 && Alive.Num() >= 3)
		{
			Role = ESelvaSquadRole::Beater;
		}
		else if (Index == Alive.Num() - 1 && Alive.Num() >= 4)
		{
			Role = ESelvaSquadRole::Lookout;
		}
		Alive[Index]->Role = Role;
	}
}

ESelvaSquadRole USelvaSquad::GetRole(const ASelvaEnemyAIController* Member) const
{
	const FMember* M = Members.FindByPredicate([Member](const FMember& X) { return X.Controller.Get() == Member; });
	return M ? M->Role : ESelvaSquadRole::None;
}

FSelvaSquadOrder USelvaSquad::GetOrder(const ASelvaEnemyAIController* Member) const
{
	FSelvaSquadOrder Order;
	Order.Tactic = Tactic;
	Order.Target = Target;
	const FMember* M = Members.FindByPredicate([Member](const FMember& X) { return X.Controller.Get() == Member; });
	if (!M)
	{
		Order.Tactic = ESelvaSquadTactic::Roam;
		return Order;
	}
	switch (Tactic)
	{
	case ESelvaSquadTactic::Observe:
	case ESelvaSquadTactic::Encircle:
		Order.Location = M->Slot;
		break;
	case ESelvaSquadTactic::Attack:
		// Le Guetteur garde sa place tant que le groupe est nombreux.
		if (M->Role == ESelvaSquadRole::Lookout && NumAlive() > 2)
		{
			Order.Tactic = ESelvaSquadTactic::Encircle;
			Order.Location = M->Slot;
		}
		break;
	case ESelvaSquadTactic::Retreat:
		Order.Location = RetreatPoint;
		break;
	default:
		break;
	}
	return Order;
}

FVector USelvaSquad::Centroid() const
{
	FVector Sum = FVector::ZeroVector;
	int32 Count = 0;
	for (const FMember& M : Members)
	{
		if (const ASelvaEnemyAIController* AI = GetController(M))
		{
			Sum += AI->GetPawn()->GetActorLocation();
			++Count;
		}
	}
	return Count > 0 ? Sum / Count : TargetLocation;
}

FVector USelvaSquad::GroundAt(const FVector& Point) const
{
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaSquadGround), false);
	if (GetWorld() && GetWorld()->LineTraceSingleByChannel(Hit, Point + FVector(0.f, 0.f, 2000.f), Point - FVector(0.f, 0.f, 3000.f), ECC_WorldStatic, Params))
	{
		return Hit.ImpactPoint + FVector(0.f, 0.f, 90.f);
	}
	return Point;
}

void USelvaSquad::UpdateTarget(int32 PlayerCount)
{
	// Ce qu'un membre voit, tout le groupe le sait.
	const double Now = GetWorld()->GetTimeSeconds();
	APawn* Seen = nullptr;
	FVector SeenLocation = FVector::ZeroVector;
	for (const FMember& M : Members)
	{
		ASelvaEnemyAIController* AI = GetController(M);
		AActor* Actor = nullptr;
		FVector Location;
		bool bSeen = false;
		if (AI && AI->GetSighting(Actor, Location, bSeen) && bSeen)
		{
			// On garde la proie actuelle si quelqu'un la voit encore (pas de va-et-vient).
			if (!Seen || Actor == Target.Get())
			{
				Seen = Cast<APawn>(Actor);
				SeenLocation = Location;
			}
		}
	}
	if (Seen && SelvaAI::IsLivingPlayerPawn(Seen))
	{
		if (Target.Get() != Seen)
		{
			UE_LOG(LogSelva, Log, TEXT("[Groupe] G%d a repéré %s"), Id, *Seen->GetName());
		}
		Target = Seen;
		TargetLocation = SeenLocation;
		LastTargetSeenTime = Now;
		for (const FMember& M : Members)
		{
			if (ASelvaEnemyAIController* AI = GetController(M))
			{
				AI->ShareSighting(Seen, SeenLocation);
			}
		}
	}
	if (!SelvaAI::IsLivingPlayerPawn(Target.Get()) || Now - LastTargetSeenTime > ForgetAfter)
	{
		Target = nullptr;
	}
	// À plusieurs joueurs, plus de frappeurs à la fois (coop).
	MaxStrikeTokens = 2 + FMath::Max(0, PlayerCount - 2) / 2;
}

void USelvaSquad::SetTactic(ESelvaSquadTactic NewTactic, const TCHAR* Why)
{
	if (Tactic == NewTactic)
	{
		return;
	}
	UE_LOG(LogSelva, Log, TEXT("[Groupe] G%d %s -> %s (%s, %d/%d vivants, proie %s)"), Id, TacticName(Tactic), TacticName(NewTactic), Why,
		NumAlive(), InitialCount, *GetNameSafe(Target.Get()));
	Tactic = NewTactic;
	TacticTime = 0.f;
	if (NewTactic == ESelvaSquadTactic::Observe || NewTactic == ESelvaSquadTactic::Encircle)
	{
		AssignRingAngles(0.f);
	}
	if (NewTactic == ESelvaSquadTactic::Retreat)
	{
		// Tous ensemble, à l'opposé de la proie.
		const FVector From = Centroid();
		FVector Away = (From - TargetLocation).GetSafeNormal2D();
		if (Away.IsNearlyZero())
		{
			Away = FVector::ForwardVector;
		}
		RetreatPoint = GroundAt(TargetLocation + Away * RetreatDistance);
		StrikeTokens.Reset();
		bRetreatHolding = false;
	}
	if (NewTactic == ESelvaSquadTactic::Roam)
	{
		for (const FMember& M : Members)
		{
			if (ASelvaEnemyAIController* AI = GetController(M))
			{
				AI->ForgetTargets();
			}
		}
	}
}

void USelvaSquad::AssignRingAngles(float LeaderBias)
{
	// Le Meneur se place du côté d'où vient le groupe, le Rabatteur en face (derrière la proie),
	// les Flanqueurs répartis sur les côtés, en gardant l'ordre actuel autour de la proie pour que
	// personne ne se croise.
	const FVector FromTarget = (Centroid() - TargetLocation).GetSafeNormal2D();
	const float Front = FMath::Atan2(FromTarget.Y, FromTarget.X) + LeaderBias;
	TArray<FMember*> Flankers;
	for (FMember& M : Members)
	{
		if (!GetController(M))
		{
			continue;
		}
		switch (M.Role)
		{
		case ESelvaSquadRole::Leader: M.SlotAngle = Front; break;
		case ESelvaSquadRole::Lookout: M.SlotAngle = Front; break;
		case ESelvaSquadRole::Beater: M.SlotAngle = Front + PI; break;
		default: Flankers.Add(&M); break;
		}
	}
	// Flanqueurs : triés par leur angle actuel autour de la proie, puis répartis de part et d'autre.
	Flankers.Sort([this](const FMember& A, const FMember& B)
	{
		const FVector PA = A.Controller->GetPawn()->GetActorLocation() - TargetLocation;
		const FVector PB = B.Controller->GetPawn()->GetActorLocation() - TargetLocation;
		return FMath::Atan2(PA.Y, PA.X) < FMath::Atan2(PB.Y, PB.X);
	});
	const int32 N = Flankers.Num();
	for (int32 Index = 0; Index < N; ++Index)
	{
		// Répartis entre le Meneur et le Rabatteur, des deux côtés (±50° à ±130°).
		const float Side = (Index % 2 == 0) ? 1.f : -1.f;
		const int32 Rank = Index / 2;
		const int32 PerSide = FMath::Max(1, (N + 1) / 2);
		const float Spread = FMath::DegreesToRadians(50.f + 80.f * (PerSide > 1 ? float(Rank) / float(PerSide - 1) : 0.5f));
		Flankers[Index]->SlotAngle = Front + Side * Spread;
	}
}

void USelvaSquad::ComputeSlots(float Radius, float InLookoutRadius)
{
	for (FMember& M : Members)
	{
		const ASelvaEnemyAIController* AI = GetController(M);
		if (!AI)
		{
			continue;
		}
		const float R = M.Role == ESelvaSquadRole::Lookout ? InLookoutRadius : Radius;
		M.Slot = GroundAt(TargetLocation + FVector(FMath::Cos(M.SlotAngle), FMath::Sin(M.SlotAngle), 0.f) * R);
		M.bInSlot = FVector::Dist2D(AI->GetPawn()->GetActorLocation(), M.Slot) <= SlotTolerance;
	}
}

bool USelvaSquad::TryTakeStrikeToken(const ASelvaEnemyAIController* Member)
{
	const double Now = GetWorld()->GetTimeSeconds();
	for (auto It = StrikeTokens.CreateIterator(); It; ++It)
	{
		if (!It->Key.IsValid() || Now - It->Value > StrikeTokenLife)
		{
			It.RemoveCurrent();
		}
	}
	if (double* Held = StrikeTokens.Find(Member))
	{
		*Held = Now;
		return true;
	}
	if (StrikeTokens.Num() >= MaxStrikeTokens)
	{
		return false;
	}
	StrikeTokens.Add(Member, Now);
	return true;
}

void USelvaSquad::ReleaseStrikeToken(const ASelvaEnemyAIController* Member)
{
	StrikeTokens.Remove(Member);
}

void USelvaSquad::ForceTactic(ESelvaSquadTactic NewTactic)
{
	bForced = NewTactic != ESelvaSquadTactic::Roam;
	SetTactic(NewTactic, TEXT("forcé"));
}

void USelvaSquad::Tick(float DeltaSeconds, ESelvaTensionPhase Phase, int32 PlayerCount)
{
	if (IsEmpty())
	{
		return;
	}
	const int32 AliveBefore = NumAlive();
	// Un membre mort : les rôles se redistribuent.
	int32 WithRole = 0;
	for (const FMember& M : Members)
	{
		WithRole += (GetController(M) && M.Role != ESelvaSquadRole::None) ? 1 : 0;
	}
	if (WithRole != AliveBefore || Members.ContainsByPredicate([this](const FMember& M) { return !GetController(M) && M.Role != ESelvaSquadRole::None; }))
	{
		AssignRoles();
	}

	if (bWatchOnly)
	{
		TickWatch(DeltaSeconds, PlayerCount);
		return;
	}

	UpdateTarget(PlayerCount);
	TacticTime += DeltaSeconds;
	CooldownLeft -= DeltaSeconds;

	const bool bHasTarget = Target.IsValid();
	const float AliveRatio = InitialCount > 0 ? float(NumAlive()) / float(InitialCount) : 0.f;

	switch (Tactic)
	{
	case ESelvaSquadTactic::Roam:
		if (bHasTarget)
		{
			SetTactic(ESelvaSquadTactic::Observe, TEXT("proie repérée"));
		}
		break;

	case ESelvaSquadTactic::Observe:
		ComputeSlots(ObserveRadius, ObserveRadius + 500.f);
		if (!bHasTarget)
		{
			SetTactic(ESelvaSquadTactic::Roam, TEXT("proie perdue"));
		}
		else if (Phase == ESelvaTensionPhase::Relax)
		{
			SetTactic(ESelvaSquadTactic::Retreat, TEXT("détente"));
		}
		else if (TacticTime >= ObserveDuration && Phase != ESelvaTensionPhase::Calm)
		{
			SetTactic(ESelvaSquadTactic::Encircle, TEXT("assez observé"));
		}
		break;

	case ESelvaSquadTactic::Encircle:
	{
		ComputeSlots(RingRadius, LookoutRadius);
		int32 InSlot = 0;
		for (const FMember& M : Members)
		{
			InSlot += (GetController(M) && M.bInSlot) ? 1 : 0;
		}
		const int32 Alive = NumAlive();
		if (!bHasTarget)
		{
			SetTactic(ESelvaSquadTactic::Roam, TEXT("proie perdue"));
		}
		else if (Phase == ESelvaTensionPhase::Relax)
		{
			SetTactic(ESelvaSquadTactic::Retreat, TEXT("détente"));
		}
		else if (Phase == ESelvaTensionPhase::Peak && (InSlot * 10 >= Alive * 7 || TacticTime > 15.f))
		{
			UE_LOG(LogSelva, Log, TEXT("[Groupe] G%d encerclement : %d/%d en place autour de %s"), Id, InSlot, Alive, *GetNameSafe(Target.Get()));
			SetTactic(ESelvaSquadTactic::Attack, InSlot * 10 >= Alive * 7 ? TEXT("encerclée") : TEXT("trop long"));
		}
		break;
	}

	case ESelvaSquadTactic::Attack:
		ComputeSlots(RingRadius, LookoutRadius);
		if (!bHasTarget)
		{
			SetTactic(ESelvaSquadTactic::Roam, TEXT("proie perdue"));
		}
		else if (Phase == ESelvaTensionPhase::Relax)
		{
			SetTactic(ESelvaSquadTactic::Retreat, TEXT("détente"));
		}
		else if (AliveRatio <= 0.5f && !bForced)
		{
			SetTactic(ESelvaSquadTactic::Retreat, TEXT("trop de pertes"));
		}
		else if (TacticTime > 30.f && !bForced)
		{
			SetTactic(ESelvaSquadTactic::Retreat, TEXT("assaut trop long"));
		}
		break;

	case ESelvaSquadTactic::Retreat:
	{
		bool bAllArrived = true;
		for (const FMember& M : Members)
		{
			if (const ASelvaEnemyAIController* AI = GetController(M))
			{
				bAllArrived &= FVector::Dist2D(AI->GetPawn()->GetActorLocation(), RetreatPoint) < 600.f;
			}
		}
		// Arrivés (ou trop long) : ils restent là, groupés, le temps de souffler, puis rôdent à nouveau.
		// Pendant ce temps aucun ne repart seul à l'attaque.
		if (!bRetreatHolding && ((bAllArrived && TacticTime > 3.f) || TacticTime > 15.f))
		{
			bRetreatHolding = true;
			CooldownLeft = RetreatRest;
			UE_LOG(LogSelva, Log, TEXT("[Groupe] G%d %s, attend %.0f s"), Id, bAllArrived ? TEXT("repli terminé") : TEXT("repli trop long"), RetreatRest);
		}
		if (bRetreatHolding && CooldownLeft <= 0.f && Phase != ESelvaTensionPhase::Relax)
		{
			bForced = false;
			SetTactic(ESelvaSquadTactic::Roam, TEXT("fin du repos"));
		}
		break;
	}
	}
}

FString USelvaSquad::Describe() const
{
	return FString::Printf(TEXT("G%d %s%s, %d/%d vivants, proie %s, %d frappeurs max"), Id, TacticName(Tactic),
		bWatchOnly ? (bWatchLeaving ? TEXT(" (silhouettes, départ)") : TEXT(" (silhouettes)")) : TEXT(""), NumAlive(), InitialCount,
		*GetNameSafe(Target.Get()), MaxStrikeTokens);
}

// ------------------------------------------------------------------------------------------
// Silhouettes de la première nuit
// ------------------------------------------------------------------------------------------

void USelvaSquad::SetWatchOnly(const FVector& Focus)
{
	bWatchOnly = true;
	bWatchLeaving = false;
	bForced = true;
	WatchFocus = Focus;
	TargetLocation = Focus;
	LastWatchHealth = -1.f;
	StrikeTokens.Reset();
	SetTactic(ESelvaSquadTactic::Observe, TEXT("silhouettes : observent le camp"));
	// Places calculées tout de suite : les membres lisent leur ordre avant le prochain passage du groupe.
	ComputeSlots(WatchRadius, WatchLookoutRadius);
}

void USelvaSquad::LeaveForGood()
{
	if (!bWatchOnly || bWatchLeaving)
	{
		return;
	}
	bWatchLeaving = true;
	if (Tactic == ESelvaSquadTactic::Retreat)
	{
		// Déjà en repli : ils y restent, sans retour.
		CooldownLeft = 1.e9f;
		UE_LOG(LogSelva, Log, TEXT("[Groupe] G%d silhouettes : partent pour de bon"), Id);
		return;
	}
	TargetLocation = WatchFocus;
	SetTactic(ESelvaSquadTactic::Retreat, TEXT("silhouettes : fin de la nuit"));
}

void USelvaSquad::TickWatch(float DeltaSeconds, int32 PlayerCount)
{
	// La proie ne sert qu'à la regarder : les places se prennent autour du camp.
	UpdateTarget(PlayerCount);
	TargetLocation = WatchFocus;
	TacticTime += DeltaSeconds;
	CooldownLeft -= DeltaSeconds;

	// Touché (ou un membre tué) : la vie totale du groupe baisse.
	float HealthSum = 0.f;
	for (const FMember& M : Members)
	{
		const ASelvaEnemyAIController* AI = GetController(M);
		const ASelvaEnemyCharacter* Enemy = AI ? AI->GetEnemy() : nullptr;
		if (const USelvaHealthComponent* Health = Enemy ? Enemy->GetHealth() : nullptr)
		{
			HealthSum += Health->GetHealth();
		}
	}
	const bool bHurt = LastWatchHealth >= 0.f && HealthSum < LastWatchHealth - 0.5f;
	LastWatchHealth = HealthSum;

	// Un joueur qui s'approche trop : ils se dérobent (on ne les voit jamais de près la première nuit).
	bool bApproached = false;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It && !bApproached; ++It)
	{
		const APawn* Player = It->Get() ? It->Get()->GetPawn() : nullptr;
		if (!SelvaAI::IsLivingPlayerPawn(Player))
		{
			continue;
		}
		for (const FMember& M : Members)
		{
			const ASelvaEnemyAIController* AI = GetController(M);
			if (AI && AI->GetPawn() && FVector::Dist2D(AI->GetPawn()->GetActorLocation(), Player->GetActorLocation()) < WatchTooClose)
			{
				bApproached = true;
				break;
			}
		}
	}

	if (Tactic == ESelvaSquadTactic::Retreat)
	{
		bool bAllArrived = true;
		for (const FMember& M : Members)
		{
			if (const ASelvaEnemyAIController* AI = GetController(M))
			{
				bAllArrived &= FVector::Dist2D(AI->GetPawn()->GetActorLocation(), RetreatPoint) < 600.f;
			}
		}
		if (!bRetreatHolding && ((bAllArrived && TacticTime > 3.f) || TacticTime > 15.f))
		{
			bRetreatHolding = true;
			CooldownLeft = bWatchLeaving ? 1.e9f : FMath::FRandRange(40.f, 80.f);
		}
		if (bRetreatHolding && CooldownLeft <= 0.f && !bWatchLeaving)
		{
			SetTactic(ESelvaSquadTactic::Observe, TEXT("silhouettes : reviennent observer"));
			// Un peu plus loin sur le cercle (pas assez pour traverser le camp en revenant).
			const float Shift = FMath::DegreesToRadians(FMath::FRandRange(35.f, 55.f)) * (FMath::RandBool() ? 1.f : -1.f);
			AssignRingAngles(Shift);
			ComputeSlots(WatchRadius, WatchLookoutRadius);
		}
		return;
	}

	if (Tactic != ESelvaSquadTactic::Observe)
	{
		SetTactic(ESelvaSquadTactic::Observe, TEXT("silhouettes"));
	}
	ComputeSlots(WatchRadius, WatchLookoutRadius);
	if (bHurt || bApproached)
	{
		++WatchRetreats;
		SetTactic(ESelvaSquadTactic::Retreat, bHurt ? TEXT("silhouettes : touchées") : TEXT("silhouettes : joueur trop près"));
	}
}
