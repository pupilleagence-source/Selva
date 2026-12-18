// Selva - mouvement du personnage joueur, avec une vraie nage. Voir SelvaSwimMovement.h.

#include "SelvaSwimMovement.h"

#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PhysicsVolume.h"
#include "Selva.h"
#include "SelvaWater.h"

namespace
{
	constexpr float NoWater = -1.0e6f;
}

USelvaCharacterMovement::USelvaCharacterMovement()
{
	MaxSwimSpeed = 260.f; // réglée à chaque image par le personnage (sprint, charge)
	BrakingDecelerationSwimming = 0.f; // la glisse est calculée ici (SwimDrag)
	Buoyancy = 1.f;
	NavAgentProps.bCanSwim = true;
}

bool USelvaCharacterMovement::GetWaterSurfaceAt(const FVector& Point, float Margin, float& OutSurfaceZ) const
{
	return ASelvaWaterZone::FindSurface(GetWorld(), Point, Margin, OutSurfaceZ);
}

float USelvaCharacterMovement::GetFloatPointZ() const
{
	if (!UpdatedComponent)
	{
		return 0.f;
	}
	// Repère des pieds : la poitrine est au même endroit debout ou accroupi.
	const float FeetZ = UpdatedComponent->GetComponentLocation().Z - (CharacterOwner ? CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 96.f);
	const float Standing = CharacterOwner ? CharacterOwner->GetDefaultHalfHeight() : 96.f;
	return FeetZ + Standing + FloatOffset;
}

float USelvaCharacterMovement::GetDepthOf(const FVector& Point) const
{
	float Surface = 0.f;
	return GetWaterSurfaceAt(Point, 400.f, Surface) ? Surface - Point.Z : NoWater;
}

float USelvaCharacterMovement::GetFloatDepth() const
{
	if (!UpdatedComponent)
	{
		return NoWater;
	}
	FVector Point = UpdatedComponent->GetComponentLocation();
	Point.Z = GetFloatPointZ();
	return GetDepthOf(Point);
}

bool USelvaCharacterMovement::IsInWater() const
{
	return GetFloatDepth() > 0.f;
}

float USelvaCharacterMovement::ImmersionDepth() const
{
	return IsSwimming() ? 1.f : FMath::Clamp(GetFloatDepth() / 50.f, 0.f, 1.f);
}

float USelvaCharacterMovement::GetMaxAcceleration() const
{
	return IsSwimming() ? SwimAcceleration : Super::GetMaxAcceleration();
}

void USelvaCharacterMovement::PhysicsVolumeChanged(APhysicsVolume* NewVolume)
{
	// Le moteur passe en nage dès qu'on touche un volume d'eau ; ici, seule la profondeur décide
	// (UpdateCharacterStateBeforeMovement), et la sortie se fait dans PhysSwimming.
}

void USelvaCharacterMovement::UpdateCharacterStateBeforeMovement(float DeltaSeconds)
{
	Super::UpdateCharacterStateBeforeMovement(DeltaSeconds);
	if (!CharacterOwner || !CanEverSwim() || IsSwimming())
	{
		return;
	}
	// Pendant l'élan d'une sortie d'eau, on ne replonge pas (les pieds sont encore dans l'eau).
	if (IsHoisting() && Velocity.Z > 0.f)
	{
		return;
	}
	if ((IsMovingOnGround() || IsFalling()) && IsInWater())
	{
		SetMovementMode(MOVE_Swimming);
	}
}

void USelvaCharacterMovement::OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode)
{
	Super::OnMovementModeChanged(PreviousMovementMode, PreviousCustomMode);
	if (MovementMode != MOVE_Falling)
	{
		HoistTimeLeft = 0.f;
	}
}

bool USelvaCharacterMovement::TryHoist(float SurfaceZ)
{
	if (!CharacterOwner || !UpdatedComponent || !GetWorld())
	{
		return false;
	}
	const FVector Accel2D(Acceleration.X, Acceleration.Y, 0.f);
	if (Accel2D.Size() < 0.3f * GetMaxAcceleration())
	{
		return false; // il faut nager vers le bord
	}
	const FVector Dir = Accel2D.GetSafeNormal();
	float Radius = 0.f, HalfHeight = 0.f;
	CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleSize(Radius, HalfHeight);
	const FVector Center = UpdatedComponent->GetComponentLocation();
	const ECollisionChannel Channel = UpdatedComponent->GetCollisionObjectType();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaHoist), false, CharacterOwner);
	FCollisionResponseParams Response;
	InitCollisionParams(Params, Response);
	UWorld* World = GetWorld();

	// 1. Un bord en face, à hauteur de l'eau.
	const FVector WallStart(Center.X, Center.Y, SurfaceZ - 10.f);
	FHitResult Wall;
	if (!World->LineTraceSingleByChannel(Wall, WallStart, WallStart + Dir * (Radius + 35.f), Channel, Params, Response))
	{
		return false;
	}
	if (Wall.ImpactNormal.Z > 0.6f || FVector::DotProduct(Wall.ImpactNormal, Dir) > -0.5f)
	{
		return false; // pente douce (on y reprend pied) ou bord pris de biais
	}

	// 2. Son dessus : plat, pas plus haut que MaxHoistHeight au-dessus de l'eau.
	const FVector Probe = Wall.ImpactPoint + Dir * (Radius + 12.f);
	const FVector TopStart(Probe.X, Probe.Y, SurfaceZ + MaxHoistHeight + 8.f);
	const FCollisionShape Ball = FCollisionShape::MakeSphere(6.f);
	if (World->OverlapBlockingTestByChannel(TopStart, FQuat::Identity, Channel, Ball, Params, Response))
	{
		return false; // le mur continue au-dessus : trop haut
	}
	FHitResult Top;
	if (!World->SweepSingleByChannel(Top, TopStart, FVector(Probe.X, Probe.Y, SurfaceZ - 40.f), FQuat::Identity, Channel, Ball, Params, Response)
		|| !IsWalkable(Top))
	{
		return false;
	}
	const float TopZ = Top.ImpactPoint.Z;
	if (TopZ < SurfaceZ - 30.f)
	{
		return false; // marche sous l'eau : on y reprend pied en nageant
	}

	// 3. De la place pour se tenir debout dessus.
	const FVector Stand(Probe.X, Probe.Y, TopZ + HalfHeight + 3.f);
	if (World->OverlapBlockingTestByChannel(Stand, FQuat::Identity, Channel, FCollisionShape::MakeCapsule(Radius, HalfHeight), Params, Response))
	{
		return false;
	}

	// 4. Élan : juste assez pour que les pieds passent le bord, puis PhysFalling pousse vers l'avant.
	const float FeetZ = Center.Z - HalfHeight;
	const float Rise = FMath::Max(TopZ - FeetZ + 22.f, 30.f);
	const float Vz = FMath::Sqrt(2.f * FMath::Abs(GetGravityZ()) * Rise);
	Velocity = Dir * 60.f + FVector(0.f, 0.f, Vz);
	HoistDir = Dir;
	HoistTopZ = TopZ;
	HoistTimeLeft = 1.2f;
	++HoistCount;
	SetMovementMode(MOVE_Falling);
	UE_LOG(LogSelva, Verbose, TEXT("[Nage] %s se hisse sur un bord à %.0f cm au-dessus de l'eau"), *GetNameSafe(CharacterOwner), TopZ - SurfaceZ);
	return true;
}

void USelvaCharacterMovement::PhysFalling(float DeltaTime, int32 Iterations)
{
	if (HoistTimeLeft > 0.f && UpdatedComponent && CharacterOwner)
	{
		HoistTimeLeft -= DeltaTime;
		const float FeetZ = UpdatedComponent->GetComponentLocation().Z - CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		// Contre le bord tant que les pieds sont dessous, puis on passe dessus.
		const float Forward = FeetZ > HoistTopZ + 2.f ? HoistForwardSpeed : 60.f;
		Velocity.X = HoistDir.X * Forward;
		Velocity.Y = HoistDir.Y * Forward;
	}
	Super::PhysFalling(DeltaTime, Iterations);
}

void USelvaCharacterMovement::PhysSwimming(float DeltaTime, int32 Iterations)
{
	if (DeltaTime < MIN_TICK_TIME || !UpdatedComponent || !CharacterOwner)
	{
		return;
	}
	RestorePreAdditiveRootMotionVelocity();

	FVector Location = UpdatedComponent->GetComponentLocation();
	FVector FloatPoint(Location.X, Location.Y, GetFloatPointZ());
	float SurfaceZ = 0.f;
	if (!GetWaterSurfaceAt(FloatPoint, 400.f, SurfaceZ) && !GetWaterSurfaceAt(Location, 0.f, SurfaceZ))
	{
		// Plus d'eau sous soi (sorti par le côté du volume) : on tombe.
		SetMovementMode(MOVE_Falling);
		StartNewPhysics(DeltaTime, Iterations);
		return;
	}
	const float Depth = SurfaceZ - FloatPoint.Z;

	// Sortie par un bord : en surface, en nageant vers lui.
	if (Depth < HoistMaxDepth && TryHoist(SurfaceZ))
	{
		StartNewPhysics(DeltaTime, Iterations);
		return;
	}

	++Iterations;
	bJustTeleported = false;
	const FVector OldLocation = Location;

	if (!HasAnimRootMotion() && !CurrentRootMotion.HasOverrideVelocity())
	{
		const float MaxSpeed = GetMaxSpeed();
		const float MaxAccel = FMath::Max(GetMaxAcceleration(), 1.f);
		if (!Acceleration.IsNearlyZero())
		{
			// Vers la vitesse voulue, avec une accélération modeste : l'eau résiste.
			const float Input = FMath::Clamp(Acceleration.Size() / MaxAccel, 0.f, 1.f);
			const FVector Target = Acceleration.GetSafeNormal() * MaxSpeed * Input;
			Velocity = FMath::VInterpConstantTo(Velocity, Target, DeltaTime, SwimAcceleration);
		}
		else
		{
			Velocity *= FMath::Exp(-SwimDrag * DeltaTime); // glisse
		}
		// Arrivé trop vite (plongeon) : l'eau freine fort.
		const float Speed = Velocity.Size();
		if (Speed > MaxSpeed * 1.05f && Speed > KINDA_SMALL_NUMBER)
		{
			Velocity *= FMath::Max(MaxSpeed, Speed - OverspeedBraking * DeltaTime) / Speed;
		}
		// Poussée d'Archimède : sans intention verticale, on remonte doucement.
		const bool bVerticalIntent = FMath::Abs(Acceleration.Z) > 0.25f * MaxAccel;
		if (!bVerticalIntent && Depth > 3.f && Velocity.Z < RiseSpeed)
		{
			Velocity.Z = FMath::FInterpConstantTo(Velocity.Z, RiseSpeed, DeltaTime, RiseAcceleration);
		}
	}
	ApplyRootMotionToVelocity(DeltaTime);

	const FVector Delta = Velocity * DeltaTime;
	FHitResult Hit(1.f);
	SafeMoveUpdatedComponent(Delta, UpdatedComponent->GetComponentQuat(), true, Hit);
	const bool bBlocked = Hit.Time < 1.f && Hit.bBlockingHit;
	if (bBlocked)
	{
		bool bSteppedUp = false;
		if (FMath::Abs(Hit.ImpactNormal.Z) < 0.2f && CanStepUp(Hit))
		{
			bSteppedUp = StepUp(FVector(0.f, 0.f, -1.f), Delta * (1.f - Hit.Time), Hit);
		}
		if (!bSteppedUp)
		{
			HandleImpact(Hit, DeltaTime, Delta);
			SlideAlongSurface(Delta, 1.f - Hit.Time, Hit.Normal, Hit, true);
		}
	}

	// La surface retient la poitrine : la tête reste dehors, on ne s'envole pas.
	Location = UpdatedComponent->GetComponentLocation();
	FloatPoint = FVector(Location.X, Location.Y, GetFloatPointZ());
	if (GetWaterSurfaceAt(FloatPoint, 400.f, SurfaceZ))
	{
		const float Over = FloatPoint.Z - (SurfaceZ - 0.5f);
		if (Over > 0.f)
		{
			FHitResult ClampHit;
			SafeMoveUpdatedComponent(FVector(0.f, 0.f, -Over), UpdatedComponent->GetComponentQuat(), true, ClampHit);
			Velocity.Z = FMath::Min(Velocity.Z, 0.f);
		}
	}

	// Après un choc (fond, bord), la vitesse est celle du déplacement réel. Sinon on garde la vitesse
	// voulue : à fréquence d'images élevée, un pas minuscule (poussée naissante) peut être ignoré par le
	// moteur, et la recalculer à partir du déplacement la remettrait à zéro à chaque image.
	if (bBlocked && !bJustTeleported && !HasAnimRootMotion() && !CurrentRootMotion.HasOverrideVelocity())
	{
		Velocity = (UpdatedComponent->GetComponentLocation() - OldLocation) / DeltaTime;
	}

	// Reprise de pied : sol praticable juste sous soi et eau assez peu profonde (plage, berge en pente).
	FFindFloorResult Floor;
	FindFloor(UpdatedComponent->GetComponentLocation(), Floor, false);
	if (Floor.IsWalkableFloor() && Floor.FloorDist < 10.f)
	{
		const float FloorZ = UpdatedComponent->GetComponentLocation().Z - CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() - Floor.FloorDist;
		float Surface2 = 0.f;
		if (!GetWaterSurfaceAt(FVector(Location.X, Location.Y, FloorZ + 1.f), 400.f, Surface2) || Surface2 - FloorZ < WadeExitDepth)
		{
			SetMovementMode(MOVE_Walking);
		}
	}
}
