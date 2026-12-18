// Selva - cueillette (voir l'en-tête).

#include "SelvaForage.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "TimerManager.h"
#include "Selva.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaTerrain.h"
#include "SelvaTree.h"

namespace
{
	const FName ForageTag(TEXT("SelvaForage"));
}

ASelvaForage::ASelvaForage()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false; // seuls les objets posés sont répliqués

	using namespace SelvaItems;
	auto Rule = [this](FName ItemId, int32 Target, bool bNearTrees, int32 CountPerPickup)
	{
		FSelvaForageRule& R = Rules.AddDefaulted_GetRef();
		R.ItemId = ItemId;
		R.Target = Target;
		R.bNearTrees = bNearTrees;
		R.CountPerPickup = CountPerPickup;
	};
	Rule(Ids::Vine, 30, true, 2);
	Rule(Ids::Coconut, 10, true, 1);
	Rule(Ids::Bone, 14, false, 1);
	Rule(Ids::Cloth, 10, false, 1);
	Rule(Ids::Stone, 20, false, 1);
	Rule(Ids::Pebble, 24, false, 3);
}

void ASelvaForage::EnsureInWorld(UWorld* World)
{
	if (!World || World->GetNetMode() == NM_Client)
	{
		return;
	}
	if (TActorIterator<ASelvaForage>(World))
	{
		return; // déjà placé dans la carte
	}
	FActorSpawnParameters Params;
	Params.Name = TEXT("SelvaForage_Auto");
	Params.NameMode = FActorSpawnParameters::ESpawnActorNameMode::Requested;
	World->SpawnActor<ASelvaForage>(ASelvaForage::StaticClass(), FTransform::Identity, Params);
}

void ASelvaForage::BeginPlay()
{
	Super::BeginPlay();
	if (!HasAuthority())
	{
		return;
	}
	// Laisse le terrain et les arbres se poser avant la première cueillette.
	FTimerHandle First;
	GetWorldTimerManager().SetTimer(First, this, &ASelvaForage::Refill, 2.f, false);
	GetWorldTimerManager().SetTimer(RefillTimer, this, &ASelvaForage::Refill, RefillInterval, true, RefillInterval);
}

bool ASelvaForage::FindGroundSpot(const FVector& Around, float MinRadius, float MaxRadius, FVector& OutSpot) const
{
	UWorld* World = GetWorld();
	const ASelvaTerrain* Terrain = nullptr;
	for (TActorIterator<ASelvaTerrain> It(World); It; ++It)
	{
		Terrain = *It;
		break;
	}
	for (int32 Attempt = 0; Attempt < 6; ++Attempt)
	{
		const float Angle = FMath::FRandRange(0.f, 2.f * PI);
		const float Radius = FMath::Sqrt(FMath::FRandRange(FMath::Square(MinRadius), FMath::Square(MaxRadius)));
		const FVector Point = Around + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Radius;
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaForage), false, this);
		if (!World->LineTraceSingleByChannel(Hit, Point + FVector(0.f, 0.f, 5000.f), Point - FVector(0.f, 0.f, 5000.f), ECC_WorldStatic, Params))
		{
			continue;
		}
		// Pas sur un arbre, un rocher ou une construction : seulement le sol, pas trop pentu.
		if (FVector::DotProduct(Hit.ImpactNormal, FVector::UpVector) < FMath::Cos(FMath::DegreesToRadians(MaxSlope))
			|| Cast<ASelvaTree>(Hit.GetActor()))
		{
			continue;
		}
		// Pas dans l'eau.
		if (Terrain && Terrain->HasWater())
		{
			const FVector Local = Terrain->GetActorTransform().InverseTransformPosition(Hit.ImpactPoint);
			if (Local.Z < Terrain->GetWaterLevel() + 10.f)
			{
				continue;
			}
		}
		OutSpot = Hit.ImpactPoint;
		return true;
	}
	return false;
}

void ASelvaForage::Refill()
{
	UWorld* World = GetWorld();
	if (!World || !HasAuthority())
	{
		return;
	}
	// Ce qui reste au sol, par objet.
	TMap<FName, int32> OnGround;
	for (TActorIterator<ASelvaItemPickup> It(World); It; ++It)
	{
		if (IsValid(*It) && It->ActorHasTag(ForageTag))
		{
			OnGround.FindOrAdd(It->GetItemId())++;
		}
	}
	TArray<const ASelvaTree*> Trees;
	for (TActorIterator<ASelvaTree> It(World); It; ++It)
	{
		if (!It->IsFelled())
		{
			Trees.Add(*It);
		}
	}
	TArray<FVector> Centers;
	for (TActorIterator<APlayerStart> It(World); It; ++It)
	{
		Centers.Add(It->GetActorLocation());
	}
	if (Centers.IsEmpty())
	{
		Centers.Add(GetActorLocation());
	}

	int32 Spawned = 0;
	for (const FSelvaForageRule& Rule : Rules)
	{
		if (!SelvaItems::Find(Rule.ItemId))
		{
			continue;
		}
		const int32 Missing = Rule.Target - OnGround.FindRef(Rule.ItemId);
		for (int32 i = 0; i < Missing; ++i)
		{
			FVector Spot;
			const bool bFound = Rule.bNearTrees && Trees.Num() > 0
				? FindGroundSpot(Trees[FMath::RandRange(0, Trees.Num() - 1)]->GetActorLocation(), 90.f, 220.f, Spot)
				: FindGroundSpot(Centers[FMath::RandRange(0, Centers.Num() - 1)], 300.f, SpreadRadius, Spot);
			if (!bFound)
			{
				continue;
			}
			if (ASelvaItemPickup* Pickup = ASelvaItemPickup::SpawnPickup(World, Rule.ItemId, Rule.CountPerPickup, Spot, FMath::FRandRange(0.f, 360.f)))
			{
				Pickup->Tags.Add(ForageTag);
				++Spawned;
			}
		}
	}
	if (Spawned > 0)
	{
		UE_LOG(LogSelva, Log, TEXT("Cueillette : %d objet(s) posé(s) au sol"), Spawned);
	}
}
