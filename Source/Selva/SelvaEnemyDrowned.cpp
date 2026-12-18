// Selva - Noyés : flottent face dans l'eau, inertes comme des sacs. Un joueur passe près d'eux : ils se
// redressent, nagent très vite et saisissent un plongeur pour lui arracher son tuyau d'air (l'air fond
// cinq fois plus vite) en le tirant vers le fond. Un coup (du plongeur ou d'un allié) leur fait lâcher
// prise. Ils sortent de l'eau pour courir après une proie restée près du bord, mais jamais vers un feu :
// près d'un feu, ils attendent dans l'eau. Ils se tuent au harpon, ou à l'arme quand ils flottent.

#include "SelvaEnemyAIController.h"

#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Selva.h"
#include "SelvaEnemyArchetype.h"
#include "SelvaLightSubsystem.h"
#include "SelvaWater.h"

namespace
{
	constexpr float WakeRadius = 600.f;     // un joueur à 6 m (à plat, toute la profondeur) le réveille
	constexpr float GrabRange = 170.f;
	constexpr float HoldTime = 6.f;         // il lâche après 6 s (puis 8 s avant de ressaisir)
	constexpr float RegrabDelay = 8.f;
	constexpr float DragDownSpeed = 70.f;   // vers le fond, cm/s
	constexpr float ShoreChase = 1000.f;    // sort de l'eau pour une proie à 10 m du bord au plus
	constexpr float FireMargin = 350.f;     // une proie dans la lueur d'un feu (+ marge) : il reste dans l'eau

	bool IsSwimming(const APawn* Pawn)
	{
		const ACharacter* C = Cast<ACharacter>(Pawn);
		const UCharacterMovementComponent* Move = C ? C->GetCharacterMovement() : nullptr;
		return Move && Move->MovementMode == MOVE_Swimming;
	}
}

APawn* ASelvaEnemyAIController::PickDrownedTarget() const
{
	const APawn* Me = GetPawn();
	APawn* Best = nullptr;
	float BestDist = TNumericLimits<float>::Max();
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* P = (*It).IsValid() ? (*It)->GetPawn() : nullptr;
		if (!P || !SelvaAI::IsLivingPlayerPawn(P) || SelvaAI::IsDownedPlayer(P))
		{
			continue;
		}
		const float D = FVector::Dist(P->GetActorLocation(), Me->GetActorLocation());
		if (D < BestDist)
		{
			BestDist = D;
			Best = P;
		}
	}
	return Best;
}

void ASelvaEnemyAIController::WakeDrowned(AActor* By)
{
	ACharacter* Me = Cast<ACharacter>(GetPawn());
	if (!Me || DrownPhase != EDrownPhase::Floating)
	{
		return;
	}
	DrownPhase = EDrownPhase::Swimming;
	Me->SetActorRotation(FRotator(0.f, Me->GetActorRotation().Yaw, 0.f));
	if (SelvaAI::IsLivingPlayerPawn(By))
	{
		Remember(Cast<APawn>(By), By->GetActorLocation(), true);
	}
	UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s se redresse dans l'eau (%s)"), *Me->GetName(), *GetNameSafe(By));
}

void ASelvaEnemyAIController::ReleaseDiver(const TCHAR* Why, float Stagger)
{
	if (DrownPhase != EDrownPhase::Holding)
	{
		return;
	}
	UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s lâche %s : %s"), *GetNameSafe(GetPawn()), *GetNameSafe(DrownVictim.Get()), Why);
	DrownVictim.Reset();
	DrownPhase = EDrownPhase::Swimming;
	DrownStagger = Stagger;
	DrownGrabReadyAt = GetWorld()->GetTimeSeconds() + RegrabDelay;
}

void ASelvaEnemyAIController::HandleDrownedHit(AActor* Aggressor)
{
	if (DrownPhase == EDrownPhase::Floating)
	{
		WakeDrowned(Aggressor);
	}
	else if (DrownPhase == EDrownPhase::Holding)
	{
		ReleaseDiver(Aggressor == DrownVictim.Get() ? TEXT("le plongeur se débat et frappe") : TEXT("frappé par un allié"), 1.5f);
	}
}

bool ASelvaEnemyAIController::TickDrowned(float DeltaSeconds)
{
	ACharacter* Me = Cast<ACharacter>(GetPawn());
	if (!Me || DrownPhase == EDrownPhase::Free)
	{
		return false;
	}
	UWorld* World = GetWorld();
	UCharacterMovementComponent* Move = Me->GetCharacterMovement();
	const float HalfHeight = Me->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const double Now = World->GetTimeSeconds();

	if (DrownPhase == EDrownPhase::Unset)
	{
		if (!ASelvaWaterZone::FindWater(World, Me->GetActorLocation(), 250.f, &DrownSurfaceZ, &DrownWater))
		{
			DrownPhase = EDrownPhase::Free;
			UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s : pas d'eau ici, il chasse à pied"), *Me->GetName());
			return false;
		}
		StopMoving();
		Move->StopMovementImmediately();
		Move->SetMovementMode(MOVE_None);
		Move->bOrientRotationToMovement = false;
		const FVector L = Me->GetActorLocation();
		Me->SetActorLocationAndRotation(FVector(L.X, L.Y, DrownSurfaceZ - 25.f), FRotator(-80.f, Me->GetActorRotation().Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
		DrownPhase = EDrownPhase::Floating;
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s flotte, face dans l'eau"), *Me->GetName());
		return true;
	}

	if (DrownPhase == EDrownPhase::Floating)
	{
		StopMoving();
		SetState(TAG_SelvaAI_State_Idle);
		APawn* Near = PickDrownedTarget();
		if (Near && FVector::Dist2D(Near->GetActorLocation(), Me->GetActorLocation()) < WakeRadius
			&& FMath::Abs(Near->GetActorLocation().Z - Me->GetActorLocation().Z) < 800.f)
		{
			WakeDrowned(Near);
		}
		return true;
	}

	APawn* Prey = PickDrownedTarget();

	if (DrownPhase == EDrownPhase::Ashore)
	{
		// Retour à l'eau quand la proie y retourne, ou quand elle s'abrite près d'un feu.
		FVector FireAt;
		float FireRadius = 0.f;
		const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this);
		const bool bTargetInWater = Prey && ASelvaWaterZone::FindWater(World, Prey->GetActorLocation(), 50.f);
		const bool bFire = Prey && Lights && Lights->FindFireRefuge(Prey->GetActorLocation(), FireMargin, FireAt, FireRadius);
		if (!bTargetInWater && !bFire)
		{
			return false; // il chasse à pied (cerveau commun)
		}
		DrownPhase = EDrownPhase::Swimming;
		Move->SetMovementMode(MOVE_None);
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s retourne à l'eau"), *Me->GetName());
	}

	if (DrownPhase == EDrownPhase::Holding)
	{
		ACharacter* Victim = Cast<ACharacter>(DrownVictim.Get());
		if (!Victim || !SelvaAI::IsLivingPlayerPawn(Victim) || SelvaAI::IsDownedPlayer(Victim) || !IsSwimming(Victim))
		{
			ReleaseDiver(TEXT("sa proie lui échappe"), 0.f);
			return true;
		}
		SetState(TAG_SelvaAI_State_Strike);
		DrownHoldLeft -= DeltaSeconds;
		if (DrownHoldLeft <= 0.f)
		{
			ReleaseDiver(TEXT("il lâche prise"), 0.f);
			return true;
		}
		if (USelvaBreathComponent* Breath = Victim->FindComponentByClass<USelvaBreathComponent>())
		{
			Breath->PullHose(0.3f, Me);
		}
		// Il le tire vers le fond, accroché dans son dos.
		FVector V = Victim->GetActorLocation();
		const float Floor = DrownWater.Min.Z + Victim->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 5.f;
		V.Z = FMath::Max(Floor, V.Z - DragDownSpeed * DeltaSeconds);
		Victim->SetActorLocation(V, true, nullptr, ETeleportType::TeleportPhysics);
		Victim->GetCharacterMovement()->StopMovementImmediately();
		const FVector Behind = Victim->GetActorLocation() - Victim->GetActorForwardVector() * 55.f - FVector(0.f, 0.f, 30.f);
		Me->SetActorLocationAndRotation(Behind, FRotator(0.f, Victim->GetActorRotation().Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
		return true;
	}

	// Il nage.
	SetState(Prey ? TAG_SelvaAI_State_Hunt : TAG_SelvaAI_State_Idle);
	bWaitingAtShore = false;
	if (DrownStagger > 0.f)
	{
		DrownStagger -= DeltaSeconds;
		return true;
	}
	if (!Prey)
	{
		return true;
	}
	const FVector MyLoc = Me->GetActorLocation();
	FVector Goal = Prey->GetActorLocation();
	const bool bTargetInWater = ASelvaWaterZone::FindWater(World, Goal, 50.f);
	if (!bTargetInWater)
	{
		FVector FireAt;
		float FireRadius = 0.f;
		const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this);
		const bool bFire = Lights && Lights->FindFireRefuge(Goal, FireMargin, FireAt, FireRadius);
		const FVector Edge(FMath::Clamp(Goal.X, DrownWater.Min.X, DrownWater.Max.X), FMath::Clamp(Goal.Y, DrownWater.Min.Y, DrownWater.Max.Y), Goal.Z);
		const bool bNearShore = FVector::Dist2D(Edge, Goal) < ShoreChase;
		if (!bFire && bNearShore)
		{
			// Il sort de l'eau et court (lourdement) après sa proie.
			DrownPhase = EDrownPhase::Ashore;
			Move->SetMovementMode(MOVE_Falling);
			Me->SetActorRotation(FRotator(0.f, Me->GetActorRotation().Yaw, 0.f));
			Remember(Prey, Goal, true);
			UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s sort de l'eau après %s"), *Me->GetName(), *Prey->GetName());
			return false;
		}
		// Près d'un feu (ou trop loin du bord) : il attend au bord, la tête hors de l'eau.
		bWaitingAtShore = true;
		Goal = Edge - (Edge - FVector(MyLoc.X, MyLoc.Y, Edge.Z)).GetSafeNormal2D() * 80.f;
		Goal.Z = DrownSurfaceZ - HalfHeight * 0.6f;
	}
	// Reste dans l'eau.
	Goal.X = FMath::Clamp(Goal.X, DrownWater.Min.X + 40.f, DrownWater.Max.X - 40.f);
	Goal.Y = FMath::Clamp(Goal.Y, DrownWater.Min.Y + 40.f, DrownWater.Max.Y - 40.f);
	Goal.Z = FMath::Clamp(Goal.Z, DrownWater.Min.Z + HalfHeight, DrownSurfaceZ - 20.f);
	const FVector ToGoal = Goal - MyLoc;
	const float Dist = ToGoal.Size();
	if (Dist > 10.f)
	{
		const float Step = FMath::Min(Dist, GetArchetype()->SwimSpeed * DeltaSeconds);
		Me->SetActorLocationAndRotation(MyLoc + ToGoal / Dist * Step, FRotator(0.f, ToGoal.Rotation().Yaw, 0.f), true, nullptr, ETeleportType::None);
	}
	// Saisit un plongeur à portée.
	if (bTargetInWater && IsSwimming(Prey) && Now >= DrownGrabReadyAt
		&& FVector::Dist(Prey->GetActorLocation(), Me->GetActorLocation()) < GrabRange)
	{
		DrownPhase = EDrownPhase::Holding;
		DrownVictim = Prey;
		DrownHoldLeft = HoldTime;
		Remember(Prey, Prey->GetActorLocation(), true);
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s saisit %s sous l'eau"), *Me->GetName(), *Prey->GetName());
	}
	return true;
}
