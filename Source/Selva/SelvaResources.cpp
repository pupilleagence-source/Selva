// Selva - ressources.

#include "SelvaResources.h"

#include "Engine/World.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaLog.h"
#include "SelvaRock.h"

namespace SelvaResources
{
	FString GetDisplayName(ESelvaResource Resource, bool bPlural)
	{
		switch (Resource)
		{
		case ESelvaResource::Log:
			return bPlural ? TEXT("Bûches") : TEXT("Bûche");
		case ESelvaResource::Stick:
			return bPlural ? TEXT("Bâtons") : TEXT("Bâton");
		case ESelvaResource::Stone:
			return bPlural ? TEXT("Pierres") : TEXT("Pierre");
		case ESelvaResource::Rope:
			return bPlural ? TEXT("Cordes") : TEXT("Corde");
		case ESelvaResource::Rock:
			return bPlural ? TEXT("Roches") : TEXT("Roche");
		case ESelvaResource::Pebble:
			return bPlural ? TEXT("Cailloux") : TEXT("Caillou");
		default:
			return TEXT("?");
		}
	}

	FString GetResultText(ESelvaActionResult Result)
	{
		switch (Result)
		{
		case ESelvaActionResult::Ok: return FString();
		case ESelvaActionResult::TooFar: return TEXT("Trop loin");
		case ESelvaActionResult::Obstructed: return TEXT("Obstrué");
		case ESelvaActionResult::NotGround: return TEXT("Uniquement sur le sol");
		case ESelvaActionResult::TooSteep: return TEXT("Sol trop pentu ou irrégulier");
		case ESelvaActionResult::NoResource: return TEXT("Plus de ressource");
		case ESelvaActionResult::OutOfReach: return TEXT("Hors de portée");
		case ESelvaActionResult::TooManyPlans: return TEXT("Trop de plans en cours");
		case ESelvaActionResult::TooFast: return TEXT("Trop rapide");
		case ESelvaActionResult::HandsFull: return TEXT("Mains pleines (2 bûches ou 2 roches, une sorte à la fois)");
		case ESelvaActionResult::StorageFull: return TEXT("Plein");
		case ESelvaActionResult::StorageEmpty: return TEXT("Vide");
		case ESelvaActionResult::NotReady: return TEXT("Pas encore (un repos par minute)");
		case ESelvaActionResult::Rested: return TEXT("Bien dormi : sommeil et endurance rendus, point de repos enregistré");
		case ESelvaActionResult::Repaired: return TEXT("Réparé");
		case ESelvaActionResult::NoRoom: return TEXT("Plus de place dans le sac");
		case ESelvaActionResult::NothingToDo: return TEXT("Rien à prendre ni à déposer");
		default: return TEXT("Action impossible");
		}
	}

	TSubclassOf<AActor> GetPickupClass(ESelvaResource Resource)
	{
		switch (Resource)
		{
		case ESelvaResource::Log:
			return ASelvaLog::StaticClass();
		case ESelvaResource::Rock:
			return ASelvaRock::StaticClass();
		default:
			return ASelvaItemPickup::StaticClass();
		}
	}

	FName GetItemId(ESelvaResource Resource)
	{
		switch (Resource)
		{
		case ESelvaResource::Stick: return SelvaItems::Ids::Stick;
		case ESelvaResource::Stone: return SelvaItems::Ids::Stone;
		case ESelvaResource::Rope: return SelvaItems::Ids::Rope;
		case ESelvaResource::Pebble: return SelvaItems::Ids::Pebble;
		default: return NAME_None;
		}
	}

	void SpawnOnGround(UWorld* World, ESelvaResource Resource, int32 Count, const FVector& Location, float Yaw)
	{
		if (!World || Count <= 0)
		{
			return;
		}
		const FName ItemId = GetItemId(Resource);
		if (!ItemId.IsNone())
		{
			// Une seule pile au sol pour toutes les unités.
			ASelvaItemPickup::SpawnPickup(World, ItemId, Count, Location, Yaw);
			return;
		}
		if (Resource == ESelvaResource::Rock)
		{
			for (int32 Unit = 0; Unit < Count; ++Unit)
			{
				const FVector Spot = Location + FRotator(0.f, Yaw + 50.f * Unit, 0.f).Vector() * (Unit > 0 ? 55.f : 0.f);
				ASelvaRock::SpawnRock(World, Spot, Yaw + 37.f * Unit, FSelvaHeldRock());
			}
			return;
		}
		for (int32 Unit = 0; Unit < Count; ++Unit)
		{
			FVector Spot = Location + FRotator(0.f, Yaw + 40.f * Unit, 0.f).Vector() * (Unit > 0 ? 45.f : 0.f);
			FHitResult Hit;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaSpawnResource), false);
			if (World->LineTraceSingleByChannel(Hit, Spot + FVector(0.f, 0.f, 200.f), Spot - FVector(0.f, 0.f, 800.f), ECC_WorldStatic, Params))
			{
				Spot = Hit.ImpactPoint;
			}
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			World->SpawnActor<ASelvaLog>(ASelvaLog::StaticClass(), Spot + FVector(0.f, 0.f, 16.f), FRotator(0.f, Yaw + 90.f + 25.f * Unit, 0.f), SpawnParams);
		}
	}
}
