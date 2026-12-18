// Selva - eau où l'on nage, et souffle sous l'eau. Voir SelvaWater.h.

#include "SelvaWater.h"
#include "SelvaWaterVolume.h"
#include "SelvaSwimMovement.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"
#include "Selva.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaShapes.h"
#include "SelvaCaveExtras.h"

// ---------------------------------------------------------------------------------------------
// Zone d'eau
// ---------------------------------------------------------------------------------------------

ASelvaWaterZone::ASelvaWaterZone()
{
	Zone = CreateDefaultSubobject<UBoxComponent>(TEXT("Zone"));
	Zone->SetCollisionProfileName(TEXT("Trigger"));
	Zone->SetCanEverAffectNavigation(false);
	Zone->ShapeColor = FColor(40, 120, 160);
	USceneComponent* OldRoot = RootComponent;
	RootComponent = Zone;
	if (OldRoot)
	{
		OldRoot->SetupAttachment(Zone);
	}
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(SelvaShapes::PlanePath);
	Surface = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Surface"));
	Surface->SetupAttachment(Zone);
	Surface->SetStaticMesh(Plane.Object);
	Surface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Surface->SetCastShadow(false);

	bWaterVolume = true;
	bPhysicsOnContact = true; // pas de pinceau : on nage dès que la capsule touche l'eau
	FluidFriction = 0.3f;
	Priority = 5;
	bReplicates = true;
	ApplySize();
}

void ASelvaWaterZone::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplySize();
}

void ASelvaWaterZone::ApplySize()
{
	Zone->SetBoxExtent(HalfSize);
	Surface->SetRelativeLocation(FVector(0.f, 0.f, HalfSize.Z - 2.f));
	Surface->SetRelativeScale3D(FVector(HalfSize.X / 50.f, HalfSize.Y / 50.f, 1.f));
	Surface->SetVisibility(bShowSurface);
}

void ASelvaWaterZone::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaWaterZone, HalfSize);
	DOREPLIFETIME(ASelvaWaterZone, bShowSurface);
}

float ASelvaWaterZone::GetSurfaceZ() const
{
	return GetActorLocation().Z + HalfSize.Z;
}

ASelvaWaterZone* ASelvaWaterZone::Spawn(UWorld* World, const FVector& Center, const FVector& InHalfSize)
{
	if (!World)
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.bDeferConstruction = true;
	ASelvaWaterZone* Water = World->SpawnActor<ASelvaWaterZone>(Center, FRotator::ZeroRotator, Params);
	if (Water)
	{
		Water->HalfSize = InHalfSize;
		Water->FinishSpawning(FTransform(Center));
		Water->ApplySize();
		SelvaShapes::ApplyColor(Water->Surface, FLinearColor(0.05f, 0.18f, 0.2f), 0.1f);
		UE_LOG(LogSelva, Log, TEXT("[Eau] zone d'eau %s (surface à %.0f)"), *Center.ToCompactString(), Water->GetSurfaceZ());
	}
	return Water;
}

bool ASelvaWaterZone::FindWater(const UWorld* World, const FVector& Point, float Margin, float* OutSurfaceZ, FBox* OutBox)
{
	if (!World)
	{
		return false;
	}
	for (TActorIterator<APhysicsVolume> It(const_cast<UWorld*>(World)); It; ++It)
	{
		const APhysicsVolume* Volume = *It;
		if (!Volume->bWaterVolume || Volume->IsActorBeingDestroyed())
		{
			continue;
		}
		FBox Box;
		if (const ASelvaWaterZone* Water = Cast<ASelvaWaterZone>(Volume))
		{
			Box = FBox(Water->GetActorLocation() - Water->HalfSize, Water->GetActorLocation() + Water->HalfSize);
		}
		else
		{
			Box = Volume->GetComponentsBoundingBox(true);
		}
		if (Box.ExpandBy(Margin).IsInsideOrOn(Point))
		{
			if (OutSurfaceZ)
			{
				*OutSurfaceZ = Box.Max.Z;
			}
			if (OutBox)
			{
				*OutBox = Box;
			}
			return true;
		}
	}
	return false;
}

bool ASelvaWaterZone::FindSurface(const UWorld* World, const FVector& Point, float MarginAbove, float& OutSurfaceZ, FBox* OutBox)
{
	if (!World)
	{
		return false;
	}
	bool bFound = false;
	for (TActorIterator<APhysicsVolume> It(const_cast<UWorld*>(World)); It; ++It)
	{
		const APhysicsVolume* Volume = *It;
		if (!Volume->bWaterVolume || Volume->IsActorBeingDestroyed())
		{
			continue;
		}
		FBox Box;
		if (const ASelvaWaterZone* Water = Cast<ASelvaWaterZone>(Volume))
		{
			Box = FBox(Water->GetActorLocation() - Water->HalfSize, Water->GetActorLocation() + Water->HalfSize);
		}
		else
		{
			Box = Volume->GetComponentsBoundingBox(true);
		}
		if (!Box.IsValid || Point.X < Box.Min.X || Point.X > Box.Max.X || Point.Y < Box.Min.Y || Point.Y > Box.Max.Y
			|| Point.Z < Box.Min.Z || Point.Z > Box.Max.Z + MarginAbove)
		{
			continue;
		}
		// Deux eaux superposées : la plus haute surface sous le point (ou la plus proche au-dessus).
		if (!bFound || Box.Max.Z > OutSurfaceZ)
		{
			OutSurfaceZ = Box.Max.Z;
			if (OutBox)
			{
				*OutBox = Box;
			}
			bFound = true;
		}
	}
	return bFound;
}

// ---------------------------------------------------------------------------------------------
// Souffle
// ---------------------------------------------------------------------------------------------

USelvaBreathComponent::USelvaBreathComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.1f;
	SetIsReplicatedByDefault(true);
}

void USelvaBreathComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(USelvaBreathComponent, Air, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USelvaBreathComponent, MaxAir, COND_OwnerOnly);
	DOREPLIFETIME(USelvaBreathComponent, bUnderwater);
	DOREPLIFETIME(USelvaBreathComponent, bHosePulled);
}

void USelvaBreathComponent::PullHose(float Seconds, const AActor* By)
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (!bHosePulled)
	{
		UE_LOG(LogSelva, Log, TEXT("[Eau] %s arrache le tuyau d'air de %s"), *GetNameSafe(By), *GetNameSafe(GetOwner()));
	}
	HosePulledUntil = FMath::Max(HosePulledUntil, Now + Seconds);
	bHosePulled = true;
}

void USelvaBreathComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	if (!Character || !Character->HasAuthority())
	{
		return;
	}
	const UCharacterMovementComponent* Move = Character->GetCharacterMovement();
	// L'eau des grottes (ASelvaCaveWater) gère sa propre apnée : on ne compte pas deux fois.
	const bool bCaveWater = Move && Cast<ASelvaCaveWater>(Move->GetPhysicsVolume()) != nullptr;
	// Apnée quand la tête est sous la surface (nager la tête hors de l'eau ne coûte pas d'air).
	// Tuba (point d'accroche, objet « Tuba ») : on respire tant que la tête est à moins de SnorkelDepth.
	bool bHeadUnder = Move && Move->MovementMode == MOVE_Swimming;
	HeadDepth = 0.f;
	if (const USelvaCharacterMovement* SwimMove = Cast<USelvaCharacterMovement>(Move); SwimMove && bHeadUnder)
	{
		HeadDepth = SwimMove->GetDepthOf(Character->GetPawnViewLocation());
		bHeadUnder = HeadDepth > 2.f;
		const USelvaInventoryComponent* Inv = Character->FindComponentByClass<USelvaInventoryComponent>();
		if (bHeadUnder && Inv && Inv->CountOf(SnorkelItemId) > 0 && HeadDepth < SnorkelDepth)
		{
			bHeadUnder = false;
		}
	}
	bUnderwater = bTestForceUnderwater || (bHeadUnder && !bCaveWater);

	// Réserve selon la bouteille portée.
	float NewMax = LungAir;
	if (const USelvaInventoryComponent* Inventory = Character->FindComponentByClass<USelvaInventoryComponent>())
	{
		if (Inventory->CountOf(SelvaItems::Ids::BigOxygenTank) > 0)
		{
			NewMax = BigTankAir;
		}
		else if (Inventory->CountOf(SelvaItems::Ids::OxygenTank) > 0)
		{
			NewMax = TankAir;
		}
	}
	if (NewMax != MaxAir)
	{
		Air = FMath::Min(Air, NewMax);
		MaxAir = NewMax;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	if (bHosePulled && Now >= HosePulledUntil)
	{
		bHosePulled = false;
	}
	if (bUnderwater)
	{
		Air = FMath::Max(0.f, Air - DeltaTime * (bHosePulled ? PulledDrain : 1.f));
	}
	else
	{
		Air = FMath::Min(MaxAir, Air + DeltaTime * RecoverPerSecond);
	}
	// Noyade progressive sans air (DrownDamage, DrownDamageRamp, DrownDamageMax).
	if (bUnderwater && Air <= 0.f)
	{
		DrownClock -= DeltaTime;
		if (DrownClock <= 0.f)
		{
			DrownClock += 1.f; // une fois par seconde sans dériver (images longues comprises)
			// Noyade progressive : les dégâts montent avec le temps passé sans air.
			DrownSeconds += 1.f;
			const float Damage = FMath::Min(DrownDamage + DrownDamageRamp * (DrownSeconds - 1.f), DrownDamageMax);
			UGameplayStatics::ApplyDamage(GetOwner(), Damage, nullptr, nullptr, nullptr);
			UE_LOG(LogSelva, Log, TEXT("[Eau] %s se noie"), *GetNameSafe(GetOwner()));
		}
	}
	else
	{
		DrownClock = 0.f;
		DrownSeconds = 0.f;
	}
}
