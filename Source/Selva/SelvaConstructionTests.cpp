// Selva - tests de la construction v2.

#include "SelvaConstructionTests.h"

#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "SelvaAnimal.h"
#include "SelvaBuildCatalog.h"
#include "SelvaBuildSite.h"
#include "SelvaCaveActors.h"
#include "SelvaCharacter.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaHealthComponent.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "Selva.h"
#include "SelvaLog.h"
#include "SelvaPlayerState.h"
#include "SelvaStructureRecipe.h"
#include "SelvaStructureState.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaTree.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

/** Accès aux fonctions serveur du personnage (ami de ASelvaCharacter). */
struct FSelvaConstructionTestAccess
{
	static void Refill(ASelvaCharacter* C) { C->RpcTokens = 10.f; }
	static void Deposit(ASelvaCharacter* C, ASelvaBuildSite* Site) { Refill(C); C->Server_DepositToSite_Implementation(Site); }
	static void Use(ASelvaCharacter* C, ASelvaBuildSite* Site) { Refill(C); C->Server_UseStructure_Implementation(Site); }
	static void UseEx(ASelvaCharacter* C, ASelvaBuildSite* Site, FName ItemId, bool bAlt) { Refill(C); C->Server_UseStructureEx_Implementation(Site, ItemId, bAlt); }
	static void Repair(ASelvaCharacter* C, ASelvaBuildSite* Site) { Refill(C); C->Server_RepairStructure_Implementation(Site); }
	static void Dismantle(ASelvaCharacter* C, ASelvaBuildSite* Site) { Refill(C); C->Server_CancelSite_Implementation(Site); }
	// Invité : vraies RPC.
	static void RpcUseEx(ASelvaCharacter* C, ASelvaBuildSite* Site, FName ItemId, bool bAlt) { C->Server_UseStructureEx(Site, ItemId, bAlt); }
	static void RpcUse(ASelvaCharacter* C, ASelvaBuildSite* Site) { C->Server_UseStructure(Site); }
	static void RpcRepair(ASelvaCharacter* C, ASelvaBuildSite* Site) { C->Server_RepairStructure(Site); }
};

namespace
{
	using FAccess = FSelvaConstructionTestAccess;

	FVector GroundAt(UWorld* World, const FVector& Point, const AActor* Ignore)
	{
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaC2Ground), false, Ignore);
		for (TActorIterator<ASelvaBuildSite> It(World); It; ++It)
		{
			Params.AddIgnoredActor(*It);
		}
		if (World->LineTraceSingleByChannel(Hit, Point + FVector(0.f, 0.f, 3000.f), Point - FVector(0.f, 0.f, 3000.f), ECC_WorldStatic, Params))
		{
			return Hit.ImpactPoint;
		}
		return Point;
	}

	int32 CountLogs(UWorld* World)
	{
		int32 Count = 0;
		for (TActorIterator<ASelvaLog> It(World); It; ++It)
		{
			Count += IsValid(*It) ? 1 : 0;
		}
		return Count;
	}

	int32 CountPickups(UWorld* World, FName ItemId)
	{
		int32 Count = 0;
		for (TActorIterator<ASelvaItemPickup> It(World); It; ++It)
		{
			Count += IsValid(*It) && It->GetItemId() == ItemId ? It->GetCount() : 0;
		}
		return Count;
	}

	ASelvaBuildSite* Spawn(UWorld* World, FName Id, const FVector& Where, float Yaw, APawn* Builder, bool bComplete = true)
	{
		USelvaStructureRecipe* Recipe = SelvaBuild::Find(Id);
		ASelvaBuildSite* Site = Recipe ? ASelvaBuildSite::SpawnSite(World, Recipe, Where, Yaw, Builder) : nullptr;
		if (Site)
		{
			Site->Tags.Add(TEXT("SelvaDebug"));
			if (bComplete)
			{
				Site->DebugDeposit(-1);
			}
		}
		return Site;
	}

	void SetCVar(const TCHAR* Name, const FString& Value)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Var->Set(*Value, ECVF_SetByCode);
		}
	}

	// ------------------------------------------------------------------------------------------
	// Suite principale
	// ------------------------------------------------------------------------------------------

	void RunSuite(ASelvaCharacter* C)
	{
		UWorld* World = C->GetWorld();
		ASelvaPlayerState* PS = C->GetPlayerState<ASelvaPlayerState>();
		USelvaInventoryComponent* Inv = C->GetInventory();
		USelvaSurvivalComponent* Survival = C->GetSurvival();
		int32 Passed = 0, Failed = 0;
		auto Check = [&](bool bOk, const FString& What)
		{
			UE_LOG(LogSelva, Log, TEXT("[C2Test] %s -> %s"), *What, bOk ? TEXT("OK") : TEXT("ECHEC"));
			(bOk ? Passed : Failed)++;
		};
		if (!PS || !Inv || !Survival)
		{
			UE_LOG(LogSelva, Error, TEXT("[C2Test] pion incomplet"));
			return;
		}
		const FVector Origin = C->GetActorLocation();
		const float Yaw = 0.f;
		auto Spot = [&](int32 Slot) { return GroundAt(World, Origin + FVector(900.f + 700.f * (Slot / 5), (Slot % 5 - 2) * 700.f, 0.f), C); };
		auto GoNear = [&](const ASelvaBuildSite* Site) { C->SetActorLocation(Site->GetActorLocation() + FVector(-170.f, -170.f, 120.f), false, nullptr, ETeleportType::TeleportPhysics); };
		auto ClearInv = [&](FName Id) { Inv->RemoveItem(Id, Inv->CountOf(Id)); };
		int32 Slot = 0;

		// 1. Catalogue : toutes les recettes v2, avec leur fonction, la corde dans les coûts.
		const TCHAR* NewIds[] = { TEXT("Fondation"), TEXT("PlancherEtage"), TEXT("Escalier"), TEXT("Portail"), TEXT("PorteBatons"), TEXT("PortePierres"),
			TEXT("Coffre"), TEXT("Sechoir"), TEXT("Recuperateur"), TEXT("Collet"), TEXT("PiegeRessort"), TEXT("PiegeMutant") };
		for (const TCHAR* Id : NewIds)
		{
			const USelvaStructureRecipe* Recipe = SelvaBuild::Find(Id);
			Check(Recipe && Recipe->GetTotalCost(ESelvaResource::Rope) > 0 || (Recipe && FString(Id) == TEXT("PortePierres")),
				FString::Printf(TEXT("recette %s (corde %d, PV %.0f)"), Id, Recipe ? Recipe->GetTotalCost(ESelvaResource::Rope) : -1, Recipe ? Recipe->GetMaxHealth() : 0.f));
		}
		Check(SelvaResources::GetItemId(ESelvaResource::Rope) == SelvaItems::Ids::Rope, TEXT("ressource corde = objet Rope"));
		const USelvaItemDefinition* Dried = SelvaItems::Find(SelvaItems::Ids::DriedMeat);
		const USelvaItemDefinition* Raw = SelvaItems::Find(SelvaItems::Ids::RawMeat);
		Check(Dried && !Dried->bSpoils && Dried->FoodValue > 0.f && Raw && Raw->bSpoils, TEXT("viande séchée : ne pourrit pas ; viande crue : pourrit"));
		for (USelvaStructureRecipe* Recipe : SelvaBuild::GetAll())
		{
			ASelvaBuildSite* Site = Spawn(World, Recipe->GetRecipeId(), Spot(Slot++), Yaw, C);
			const bool bOk = Site && Site->IsComplete() && Site->GetActiveFunction() == Recipe->Function && Site->GetState()
				&& FMath::IsNearlyEqual(Site->GetState()->GetHealth(), Recipe->GetMaxHealth());
			Check(bOk, FString::Printf(TEXT("%s terminé, fonction %d, PV %.0f"), *Recipe->GetRecipeId().ToString(), static_cast<int32>(Recipe->Function),
				Site && Site->GetState() ? Site->GetState()->GetHealth() : -1.f));
			if (Site)
			{
				Site->Destroy();
			}
		}
		Slot = 0;

		// 2. Recette multi-ressources : une fondation montée unité par unité (bûches, bâtons, pierres, corde).
		// Le bac à sable a des arbres : on dégage 12 m autour du camp d'essai (l'aimantation refuse un tronc).
		{
			const FVector Camp = Spot(Slot);
			for (TActorIterator<ASelvaTree> It(World); It; ++It)
			{
				if (FVector::Dist2D(It->GetActorLocation(), Camp) < 1200.f)
				{
					It->Destroy();
				}
			}
		}
		ASelvaBuildSite* Found = Spawn(World, TEXT("Fondation"), Spot(Slot++), Yaw, C, false);
		if (Found)
		{
			const USelvaStructureRecipe* R = Found->GetRecipe();
			GoNear(Found);
			for (const FName Id : { SelvaItems::Ids::Stick, SelvaItems::Ids::Stone, SelvaItems::Ids::Rope })
			{
				ClearInv(Id);
			}
			Inv->AddItem(SelvaItems::Ids::Stick, R->GetTotalCost(ESelvaResource::Stick));
			Inv->AddItem(SelvaItems::Ids::Stone, R->GetTotalCost(ESelvaResource::Stone));
			Inv->AddItem(SelvaItems::Ids::Rope, R->GetTotalCost(ESelvaResource::Rope));
			for (int32 Step = 0; Step < 80 && !Found->IsComplete(); ++Step)
			{
				ESelvaResource Needed;
				if (Found->GetNeededResource(Needed) && Needed == ESelvaResource::Log && PS->GetLogCount() == 0)
				{
					PS->AddLogs(2);
				}
				FAccess::Deposit(C, Found);
			}
			Check(Found->IsComplete() && Inv->CountOf(SelvaItems::Ids::Stick) == 0 && Inv->CountOf(SelvaItems::Ids::Stone) == 0 && Inv->CountOf(SelvaItems::Ids::Rope) == 0,
				FString::Printf(TEXT("fondation montée : %d bûches, %d bâtons, %d pierres, %d cordes"), R->GetTotalCost(ESelvaResource::Log), R->GetTotalCost(ESelvaResource::Stick),
					R->GetTotalCost(ESelvaResource::Stone), R->GetTotalCost(ESelvaResource::Rope)));
		}

		// 3. Aimantation : fondation voisine, murs sur les bords, escalier, étage, mur d'étage, portail.
		if (Found)
		{
			TArray<const AActor*> None;
			const FVector A = Found->GetActorLocation();
			const FVector Builder = A + FVector(0.f, 0.f, 100.f);
			auto Eval = [&](FName Id, const FVector& Point, int32 InYaw) { return ASelvaBuildSite::EvaluatePlacement(World, SelvaBuild::Find(Id), Point, InYaw, Builder, None); };

			FSelvaPlacementResult R = Eval(TEXT("Fondation"), A + FVector(320.f, 20.f, 0.f), 37);
			Check(R.bValid && R.bSnapped && FVector::Dist(R.Location, A + FVector(300.f, 0.f, 0.f)) < 2.f && R.SnapYaw == 0,
				FString::Printf(TEXT("fondation voisine aimantée en %s (lacet %d) : %s"), *(R.Location - A).ToCompactString(), R.SnapYaw, *R.Reason));
			ASelvaBuildSite* FoundB = R.bValid ? ASelvaBuildSite::SpawnSite(World, Found->GetRecipe(), R.Location, R.SnapYaw, C) : nullptr;
			if (FoundB) { FoundB->Tags.Add(TEXT("SelvaDebug")); FoundB->DebugDeposit(-1); }

			R = Eval(TEXT("Mur"), A + FVector(-140.f, 10.f, 60.f), 0);
			Check(R.bValid && R.bSnapped && FVector::Dist(R.Location, A + FVector(-150.f, 0.f, 60.f)) < 2.f,
				FString::Printf(TEXT("mur sur le bord de la fondation (%s, lacet %d) : %s"), *(R.Location - A).ToCompactString(), R.SnapYaw, *R.Reason));
			ASelvaBuildSite* Wall = R.bValid ? ASelvaBuildSite::SpawnSite(World, SelvaBuild::Find(TEXT("Mur")), R.Location, R.SnapYaw, C) : nullptr;
			if (Wall) { Wall->Tags.Add(TEXT("SelvaDebug")); Wall->DebugDeposit(-1); }
			R = Eval(TEXT("Mur"), A + FVector(-150.f, -5.f, 60.f), 180);
			Check(!R.bValid, FString::Printf(TEXT("second mur au même bord refusé (%s)"), *R.Reason));
			R = Eval(TEXT("Portail"), A + FVector(10.f, 150.f, 60.f), 90);
			Check(R.bValid && R.bSnapped && FVector::Dist(R.Location, A + FVector(0.f, 150.f, 60.f)) < 2.f && (R.SnapYaw == 90 || R.SnapYaw == -90),
				FString::Printf(TEXT("portail sur un bord (lacet %d) : %s"), R.SnapYaw, *R.Reason));
			R = Eval(TEXT("Escalier"), A + FVector(20.f, 0.f, 60.f), 100);
			Check(R.bValid && R.bSnapped && R.SnapYaw == 90 && FMath::IsNearlyEqual(R.Location.Z, A.Z + 60.f, 2.f),
				FString::Printf(TEXT("escalier sur la fondation, tourné d'un quart (lacet %d) : %s"), R.SnapYaw, *R.Reason));
			R = Eval(TEXT("PlancherEtage"), A + FVector(-20.f, 0.f, 260.f), 0);
			Check(R.bValid && R.bSnapped && FVector::Dist(R.Location, A + FVector(0.f, 0.f, 264.f)) < 2.f,
				FString::Printf(TEXT("plancher d'étage sur le haut du mur (%s) : %s"), *(R.Location - A).ToCompactString(), *R.Reason));
			ASelvaBuildSite* Upper = R.bValid ? ASelvaBuildSite::SpawnSite(World, SelvaBuild::Find(TEXT("PlancherEtage")), R.Location, R.SnapYaw, C) : nullptr;
			if (Upper) { Upper->Tags.Add(TEXT("SelvaDebug")); Upper->DebugDeposit(-1); }
			R = Eval(TEXT("Mur"), A + FVector(140.f, 0.f, 294.f), 0);
			Check(R.bValid && R.bSnapped && FMath::IsNearlyEqual(R.Location.Z, A.Z + 294.f, 2.f),
				FString::Printf(TEXT("mur d'étage sur le plancher (z %.0f) : %s"), R.Location.Z - A.Z, *R.Reason));
			R = Eval(TEXT("Mur"), A + FVector(-150.f, 0.f, 264.f), 0);
			Check(R.bValid && R.bSnapped && FMath::IsNearlyEqual(R.Location.Z, A.Z + 264.f, 2.f), FString::Printf(TEXT("mur posé sur un mur : %s"), *R.Reason));
			R = Eval(TEXT("PlancherEtage"), Origin + FVector(-3000.f, 0.f, 0.f), 0);
			Check(!R.bValid, FString::Printf(TEXT("plancher d'étage sans appui refusé (%s)"), *R.Reason));

			// Le portail double s'ouvre et se ferme.
			ASelvaBuildSite* Gate = Spawn(World, TEXT("Portail"), A + FVector(0.f, 150.f, 60.f), 90.f, C);
			if (Gate)
			{
				GoNear(Gate);
				FAccess::Use(C, Gate);
				const bool bOpen = Gate->IsDoorOpen();
				FAccess::Use(C, Gate);
				Check(bOpen && !Gate->IsDoorOpen(), TEXT("portail : ouvert puis fermé"));
			}
		}

		// 4. Couchage : dormir donne le point de réapparition.
		if (ASelvaBuildSite* Bed = Spawn(World, TEXT("Couchage"), Spot(Slot++), Yaw, C))
		{
			GoNear(Bed);
			PS->LastRestServerTime = -1000.f;
			PS->bHasRestPoint = false;
			FAccess::Use(C, Bed);
			Check(PS->bHasRestPoint && FVector::Dist2D(PS->RestPoint, Bed->GetActorLocation()) < 10.f, TEXT("couchage : point de réapparition au lit"));
		}

		// 5. Porte-bâtons et porte-pierres : par cinq, et le visuel suit.
		for (const TCHAR* Id : { TEXT("PorteBatons"), TEXT("PortePierres") })
		{
			ASelvaBuildSite* Holder = Spawn(World, Id, Spot(Slot++), Yaw, C);
			if (!Holder) { Check(false, Id); continue; }
			const ESelvaResource Res = Holder->GetRecipe()->StorageResource;
			const FName Item = SelvaResources::GetItemId(Res);
			ClearInv(Item);
			Inv->AddItem(Item, 12);
			GoNear(Holder);
			FAccess::Use(C, Holder);
			FAccess::Use(C, Holder);
			const int32 Stored = Holder->GetStoredUnits();
			FAccess::Use(C, Holder); // reste 2 : ranger encore
			FAccess::Use(C, Holder); // plus rien sur soi : reprendre 5
			Check(Stored == 10 && Holder->GetStoredUnits() == 7 && Inv->CountOf(Item) == 5,
				FString::Printf(TEXT("%s : rangés %d puis %d, sur soi %d"), Id, Stored, Holder->GetStoredUnits(), Inv->CountOf(Item)));
		}

		// 6. Coffre : ranger une pile, tout reprendre, limite de poids, pourrissement dedans.
		ASelvaBuildSite* Chest = Spawn(World, TEXT("Coffre"), Spot(Slot++), Yaw, C);
		if (Chest)
		{
			USelvaStructureStateComponent* S = Chest->GetState();
			GoNear(Chest);
			ClearInv(SelvaItems::Ids::Berries);
			Inv->AddItem(SelvaItems::Ids::Berries, 10);
			FAccess::UseEx(C, Chest, SelvaItems::Ids::Berries, false);
			Check(S->ChestCountOf(SelvaItems::Ids::Berries) == 10 && Inv->CountOf(SelvaItems::Ids::Berries) == 0, TEXT("coffre : 10 baies rangées"));
			FAccess::UseEx(C, Chest, SelvaItems::Ids::Lighter, false); // équipement de départ : pas rangé, donc tout reprendre
			Check(S->ChestCountOf(SelvaItems::Ids::Berries) == 0 && Inv->CountOf(SelvaItems::Ids::Berries) == 10 && Inv->CountOf(SelvaItems::Ids::Lighter) == 1,
				TEXT("coffre : briquet gardé, baies reprises"));
			const int32 Added = S->ChestAdd(SelvaItems::Ids::Stone, 500);
			Check(Added == FMath::FloorToInt(S->GetChestCapacity() / SelvaItems::Find(SelvaItems::Ids::Stone)->Weight) && S->ChestAdd(SelvaItems::Ids::Stone, 1) == 0,
				FString::Printf(TEXT("coffre : limite de poids (%d pierres, %.0f kg)"), Added, S->GetChestWeight()));
			S->ChestRemove(SelvaItems::Ids::Stone, Added);
			S->ChestAdd(SelvaItems::Ids::RawMeat, 2, World->GetTimeSeconds() - 1.f);
			S->TickWater(); // passage lent : pourrissement
			Check(S->ChestCountOf(SelvaItems::Ids::RawMeat) == 0 && S->ChestCountOf(SelvaItems::Ids::SpoiledMeat) == 2, TEXT("coffre : la viande crue y pourrit"));
		}

		// 7. Séchoir : suspendre, sécher, reprendre de la viande séchée (qui ne pourrit pas).
		ASelvaBuildSite* Rack = Spawn(World, TEXT("Sechoir"), Spot(Slot++), Yaw, C);
		if (Rack)
		{
			USelvaStructureStateComponent* S = Rack->GetState();
			GoNear(Rack);
			ClearInv(SelvaItems::Ids::RawMeat);
			ClearInv(SelvaItems::Ids::DriedMeat);
			Inv->AddItem(SelvaItems::Ids::RawMeat, 8);
			FAccess::UseEx(C, Rack, NAME_None, false);
			Check(S->GetDrying().Num() == 6 && Inv->CountOf(SelvaItems::Ids::RawMeat) == 2 && S->CountDried() == 0, TEXT("séchoir : 6 morceaux suspendus (2 restent)"));
			FAccess::UseEx(C, Rack, NAME_None, false);
			Check(Inv->CountOf(SelvaItems::Ids::DriedMeat) == 0, TEXT("séchoir : rien à prendre avant le séchage"));
			S->DebugAgeDrying(S->GetDryingSeconds() + 1.f);
			FAccess::UseEx(C, Rack, NAME_None, false);
			float DriedSpoil = -1.f;
			for (const FSelvaItemStack& Stack : Inv->GetSlots())
			{
				DriedSpoil = Stack.ItemId == SelvaItems::Ids::DriedMeat ? Stack.SpoilAt : DriedSpoil;
			}
			Check(Inv->CountOf(SelvaItems::Ids::DriedMeat) == 6 && S->GetDrying().Num() == 0 && DriedSpoil == 0.f,
				FString::Printf(TEXT("séchoir : 6 viandes séchées, sans date de pourrissement (%.0f)"), DriedSpoil));
		}

		// 8. Récupérateur d'eau : se remplit (plus vite sous la pluie), remplit la gourde, fait boire.
		ASelvaBuildSite* Water = Spawn(World, TEXT("Recuperateur"), Spot(Slot++), Yaw, C);
		if (Water)
		{
			USelvaStructureStateComponent* S = Water->GetState();
			GoNear(Water);
			SetCVar(TEXT("selva.Construction.Rain"), TEXT("0"));
			const float Dry = S->GetFillRate();
			SetCVar(TEXT("selva.Construction.Rain"), TEXT("1"));
			const float Wet = S->GetFillRate();
			S->DebugSetWater(0.f);
			for (int32 i = 0; i < 20; ++i) { S->TickWater(); }
			SetCVar(TEXT("selva.Construction.Rain"), TEXT("0"));
			Check(Wet > Dry * 4.f && S->GetWater() > 1.f, FString::Printf(TEXT("eau : pluie %.3f/s, beau temps %.3f/s, 20 s de pluie = %.2f gorgées"), Wet, Dry, S->GetWater()));
			S->DebugSetWater(2.f);
			ClearInv(SelvaItems::Ids::Canteen);
			ClearInv(SelvaItems::Ids::CanteenFull);
			Inv->AddItem(SelvaItems::Ids::Canteen, 1);
			FAccess::UseEx(C, Water, NAME_None, false);
			Check(Inv->CountOf(SelvaItems::Ids::CanteenFull) == 1 && FMath::IsNearlyEqual(S->GetWater(), 1.f), TEXT("eau : gourde remplie"));
			Survival->RestoreFromSave(Survival->GetHealth(), Survival->GetHunger(), 30.f, Survival->GetStamina(), Survival->GetRest());
			FAccess::UseEx(C, Water, NAME_None, true);
			Check(Survival->GetThirst() > 50.f && S->GetWater() < 0.5f, FString::Printf(TEXT("eau : bu (soif %.0f)"), Survival->GetThirst()));
			FAccess::UseEx(C, Water, NAME_None, true);
			Check(S->GetWater() < 0.5f, TEXT("eau : vide, refus"));
		}

		// 9. Pieux défensifs : blessent un animal dans l'emprise, s'usent.
		ASelvaBuildSite* Spikes = Spawn(World, TEXT("Pieux"), Spot(Slot++), Yaw, C);
		if (Spikes)
		{
			ASelvaAnimal* Boar = ASelvaAnimal::SpawnAnimal(World, ESelvaAnimalSpecies::Peccary, Spikes->GetActorLocation() + FVector(70.f, 0.f, 0.f), 0.f);
			const float Before = Boar ? Boar->GetHealth() : 0.f;
			Spikes->GetState()->ServerScan();
			Check(Boar && Boar->GetHealth() < Before && Spikes->GetState()->IsDamaged(),
				FString::Printf(TEXT("pieux : pécari blessé (%.0f -> %.0f), pieux usés (%.0f / %.0f)"), Before, Boar ? Boar->GetHealth() : 0.f,
					Spikes->GetState()->GetHealth(), Spikes->GetState()->GetMaxHealth()));
			const float After = Boar ? Boar->GetHealth() : 0.f;
			Spikes->GetState()->ServerScan();
			Check(Boar && FMath::IsNearlyEqual(Boar->GetHealth(), After), TEXT("pieux : une blessure par seconde au plus"));
			if (Boar) { Boar->Destroy(); }
		}

		// 10. Pièges : collet (petit gibier seulement), pieux à ressort, piège à mutant ; réarmement.
		if (ASelvaBuildSite* Snare = Spawn(World, TEXT("Collet"), Spot(Slot++), Yaw, C))
		{
			ASelvaAnimal* Jaguar = ASelvaAnimal::SpawnAnimal(World, ESelvaAnimalSpecies::Jaguar, Snare->GetActorLocation(), 0.f);
			Snare->GetState()->ServerScan();
			Check(Snare->GetState()->IsTrapArmed() && Jaguar && !Jaguar->IsDead(), TEXT("collet : un jaguar ne le déclenche pas"));
			if (Jaguar) { Jaguar->Destroy(); }
			ASelvaAnimal* Snake = ASelvaAnimal::SpawnAnimal(World, ESelvaAnimalSpecies::Snake, Snare->GetActorLocation(), 0.f);
			Snare->GetState()->ServerScan();
			Check(!Snare->GetState()->IsTrapArmed() && Snake && Snake->IsDead(), TEXT("collet : petit gibier pris"));
			GoNear(Snare);
			ClearInv(SelvaItems::Ids::Stick);
			FAccess::UseEx(C, Snare, NAME_None, false);
			Check(!Snare->GetState()->IsTrapArmed(), TEXT("collet : pas de réarmement sans bâton"));
			Inv->AddItem(SelvaItems::Ids::Stick, 1);
			FAccess::UseEx(C, Snare, NAME_None, false);
			Check(Snare->GetState()->IsTrapArmed() && Inv->CountOf(SelvaItems::Ids::Stick) == 0, TEXT("collet : réarmé avec un bâton"));
		}
		if (ASelvaBuildSite* Spring = Spawn(World, TEXT("PiegeRessort"), Spot(Slot++), Yaw, C))
		{
			ASelvaAnimal* Deer = ASelvaAnimal::SpawnAnimal(World, ESelvaAnimalSpecies::Tapir, Spring->GetActorLocation(), 0.f);
			const float Before = Deer ? Deer->GetHealth() : 0.f;
			Spring->GetState()->ServerScan();
			Check(Deer && Deer->GetHealth() < Before && !Spring->GetState()->IsTrapArmed(),
				FString::Printf(TEXT("pieux à ressort : tapir frappé (%.0f -> %.0f)"), Before, Deer ? Deer->GetHealth() : 0.f));
			if (Deer) { Deer->Destroy(); }
		}
		if (ASelvaBuildSite* Cage = Spawn(World, TEXT("PiegeMutant"), Spot(Slot++), Yaw, C))
		{
			TArray<ASelvaEnemyCharacter*> Enemies;
			ASelvaEnemyCharacter::SpawnGroup(World, Cage->GetActorLocation(), 1, nullptr, 2000.f, 2100.f, &Enemies);
			ASelvaEnemyCharacter* Enemy = Enemies.Num() > 0 ? Enemies[0] : nullptr;
			if (Enemy)
			{
				Enemy->SetActorLocation(Cage->GetActorLocation() + FVector(0.f, 0.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
				const float Before = Enemy->GetHealth() ? Enemy->GetHealth()->GetHealth() : 0.f;
				Cage->GetState()->ServerScan();
				Cage->GetState()->ServerScan();
				const bool bHeld = Enemy->GetCharacterMovement()->MovementMode == MOVE_None;
				Check(bHeld && !Cage->GetState()->IsTrapArmed() && Enemy->GetHealth() && Enemy->GetHealth()->GetHealth() < Before,
					FString::Printf(TEXT("piège à mutant : Greffé immobilisé et blessé (%.1f -> %.1f)"), Before, Enemy->GetHealth() ? Enemy->GetHealth()->GetHealth() : 0.f));
				GoNear(Cage);
				ClearInv(SelvaItems::Ids::Rope);
				Inv->AddItem(SelvaItems::Ids::Rope, 1);
				FAccess::UseEx(C, Cage, NAME_None, false);
				Check(Cage->GetState()->IsTrapArmed() && Enemy->GetCharacterMovement()->MovementMode != MOVE_None && Inv->CountOf(SelvaItems::Ids::Rope) == 0,
					TEXT("piège à mutant : réarmé avec une corde, Greffé libéré"));
				Enemy->Destroy();
			}
			else
			{
				Check(false, TEXT("piège à mutant : aucun Greffé apparu"));
			}
		}

		// 11. Dégâts, tir ami ignoré, réparation, destruction (le contenu tombe, rien d'autre).
		ASelvaBuildSite* Target = Spawn(World, TEXT("Mur"), Spot(Slot++), Yaw, C);
		if (Target)
		{
			USelvaStructureStateComponent* S = Target->GetState();
			const float Max = S->GetMaxHealth();
			UGameplayStatics::ApplyDamage(Target, 100.f, C->GetController(), C, UDamageType::StaticClass());
			Check(FMath::IsNearlyEqual(S->GetHealth(), Max), TEXT("dégâts : les coups d'un joueur n'abîment pas les constructions"));
			UGameplayStatics::ApplyDamage(Target, 200.f, nullptr, nullptr, UDamageType::StaticClass());
			Check(FMath::IsNearlyEqual(S->GetHealth(), Max - 200.f) && S->IsDamaged(), FString::Printf(TEXT("dégâts : %.0f / %.0f PV"), S->GetHealth(), Max));
			GoNear(Target);
			PS->TrySpendLogs(PS->GetLogCount());
			PS->AddLogs(2);
			FAccess::Repair(C, Target);
			Check(S->GetHealth() > Max - 200.f && PS->GetLogCount() == 1, FString::Printf(TEXT("réparation : une bûche rend %.0f PV (%.0f)"), S->GetRepairPerUnit(), S->GetHealth()));
			for (int32 i = 0; i < 6 && S->IsDamaged(); ++i)
			{
				PS->AddLogs(1);
				FAccess::Repair(C, Target);
			}
			Check(!S->IsDamaged(), FString::Printf(TEXT("réparation : solidité pleine (%.0f/%.0f)"), S->GetHealth(), Max));
			// Démontage d'une structure abîmée à moitié : un quart du coût.
			UGameplayStatics::ApplyDamage(Target, Max * 0.5f, nullptr, nullptr, UDamageType::StaticClass());
			const int32 LogsBefore = CountLogs(World);
			FAccess::Dismantle(C, Target);
			const int32 Expected = FMath::CeilToInt(6 * 0.5f * 0.5f);
			Check(CountLogs(World) - LogsBefore == Expected, FString::Printf(TEXT("démontage d'un mur abîmé : %d bûche(s) rendue(s) (attendu %d)"), CountLogs(World) - LogsBefore, Expected));
		}
		if (ASelvaBuildSite* Intact = Spawn(World, TEXT("Mur"), Spot(Slot++), Yaw, C))
		{
			GoNear(Intact);
			const int32 LogsBefore = CountLogs(World);
			FAccess::Dismantle(C, Intact);
			Check(CountLogs(World) - LogsBefore == 3, FString::Printf(TEXT("démontage d'un mur intact : %d bûches sur 6"), CountLogs(World) - LogsBefore));
		}
		if (Chest && IsValid(Chest))
		{
			USelvaStructureStateComponent* S = Chest->GetState();
			S->ChestAdd(SelvaItems::Ids::Bone, 4);
			const int32 BonesBefore = CountPickups(World, SelvaItems::Ids::Bone);
			const int32 LogsBefore = CountLogs(World);
			UGameplayStatics::ApplyDamage(Chest, 100000.f, nullptr, nullptr, UDamageType::StaticClass());
			Check(Chest->IsRemoved() && CountPickups(World, SelvaItems::Ids::Bone) - BonesBefore == 4 && CountLogs(World) == LogsBefore,
				TEXT("destruction du coffre : le contenu tombe, la structure est perdue"));
		}

		// 12. Barricade de grotte : PV, destruction qui rouvre l'emplacement.
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			const FVector Where = Spot(Slot++);
			ASelvaBarricadeSocket* Socket = World->SpawnActor<ASelvaBarricadeSocket>(ASelvaBarricadeSocket::StaticClass(), Where + FVector(0.f, 0.f, 175.f), FRotator::ZeroRotator, Params);
			ASelvaBuildSite* Barricade = Socket ? Spawn(World, TEXT("Barricade"), Where, 0.f, C) : nullptr;
			const bool bBuilt = Socket && Socket->IsBuilt();
			Check(Barricade && bBuilt && ASelvaBuildSite::FindBarricadeOn(Socket) == Barricade && FMath::IsNearlyEqual(Barricade->GetState()->GetHealth(), 400.f),
				TEXT("barricade : posée sur l'emplacement, 400 PV"));
			if (Barricade)
			{
				UGameplayStatics::ApplyDamage(Barricade, 450.f, nullptr, nullptr, UDamageType::StaticClass());
				Check(Barricade->IsRemoved() && !Socket->IsBuilt(), TEXT("barricade : enfoncée, l'entrée se rouvre"));
			}
			if (Socket) { Socket->Destroy(); }
		}

		// 13. Sauvegarde du composant : aller-retour (PV, coffre, séchoir, eau, piège).
		{
			ASelvaBuildSite* From = Spawn(World, TEXT("Coffre"), Spot(Slot++), Yaw, C);
			ASelvaBuildSite* To = Spawn(World, TEXT("Coffre"), Spot(Slot++), Yaw, C);
			ASelvaBuildSite* DryFrom = Spawn(World, TEXT("Sechoir"), Spot(Slot++), Yaw, C);
			ASelvaBuildSite* DryTo = Spawn(World, TEXT("Sechoir"), Spot(Slot++), Yaw, C);
			ASelvaBuildSite* TrapFrom = Spawn(World, TEXT("Collet"), Spot(Slot++), Yaw, C);
			ASelvaBuildSite* TrapTo = Spawn(World, TEXT("Collet"), Spot(Slot++), Yaw, C);
			if (From && To && DryFrom && DryTo && TrapFrom && TrapTo)
			{
				auto Copy = [](ASelvaBuildSite* A, ASelvaBuildSite* B)
				{
					TArray<uint8> Data;
					FMemoryWriter Writer(Data, true);
					A->GetState()->SerializeForSave(Writer);
					FMemoryReader Reader(Data, true);
					B->GetState()->SerializeForSave(Reader);
				};
				From->GetState()->ChestAdd(SelvaItems::Ids::Arrow, 12);
				From->GetState()->ChestAdd(SelvaItems::Ids::RawMeat, 1, World->GetTimeSeconds() + 500.f);
				UGameplayStatics::ApplyDamage(From, 30.f, nullptr, nullptr, UDamageType::StaticClass());
				DryFrom->GetState()->HangToDry(SelvaItems::Ids::RawMeat);
				DryFrom->GetState()->HangToDry(SelvaItems::Ids::RawFish);
				UGameplayStatics::ApplyDamage(TrapFrom, 1.f, nullptr, nullptr, UDamageType::StaticClass());
				ASelvaAnimal* Snake = ASelvaAnimal::SpawnAnimal(World, ESelvaAnimalSpecies::Snake, TrapFrom->GetActorLocation(), 0.f);
				TrapFrom->GetState()->ServerScan();
				Copy(From, To);
				Copy(DryFrom, DryTo);
				Copy(TrapFrom, TrapTo);
				const USelvaStructureStateComponent* T = To->GetState();
				float SpoilAt = 0.f;
				for (const FSelvaItemStack& Stack : T->GetChestItems()) { SpoilAt = Stack.ItemId == SelvaItems::Ids::RawMeat ? Stack.SpoilAt : SpoilAt; }
				Check(T->ChestCountOf(SelvaItems::Ids::Arrow) == 12 && T->ChestCountOf(SelvaItems::Ids::RawMeat) == 1 && FMath::IsNearlyEqual(SpoilAt, World->GetTimeSeconds() + 500.f, 2.f)
					&& FMath::IsNearlyEqual(T->GetHealth(), From->GetState()->GetHealth()),
					FString::Printf(TEXT("sauvegarde : coffre (12 flèches, viande à %.0f s de pourrir), PV %.0f"), SpoilAt - World->GetTimeSeconds(), T->GetHealth()));
				Check(DryTo->GetState()->GetDrying().Num() == 2 && DryTo->GetState()->CountDried() == 0, TEXT("sauvegarde : séchoir (2 morceaux en cours)"));
				Check(!TrapTo->GetState()->IsTrapArmed() && FMath::IsNearlyEqual(TrapTo->GetState()->GetHealth(), TrapFrom->GetState()->GetHealth()), TEXT("sauvegarde : piège déclenché"));
				if (Snake) { Snake->Destroy(); }
			}
		}

		// Ménage : les structures de test disparaissent (le joueur revient au départ).
		for (TActorIterator<ASelvaBuildSite> It(World); It; ++It)
		{
			if (It->Tags.Contains(TEXT("SelvaDebug")))
			{
				It->Destroy();
			}
		}
		C->SetActorLocation(Origin, false, nullptr, ETeleportType::TeleportPhysics);
		UE_LOG(LogSelva, Log, TEXT("[Test] construction2test terminé : %d OK, %d échec(s)"), Passed, Failed);
	}

	ASelvaBuildSite* FindTagged(UWorld* World, FName Id)
	{
		ASelvaBuildSite* Best = nullptr;
		for (TActorIterator<ASelvaBuildSite> It(World); It; ++It)
		{
			if (!It->IsPreview() && It->GetRecipeId() == Id)
			{
				Best = *It;
			}
		}
		return Best;
	}
}

namespace SelvaConstructionTests
{
	bool HandleDebugCommand(ASelvaCharacter* C, const TArray<FString>& Parts)
	{
#if UE_BUILD_SHIPPING
		return false;
#else
		if (!C || Parts.IsEmpty())
		{
			return false;
		}
		if (Parts[0] == TEXT("construction2test"))
		{
			RunSuite(C);
			return true;
		}
		if (Parts[0] != TEXT("c2") || Parts.Num() < 2)
		{
			return false;
		}
		UWorld* World = C->GetWorld();
		if (Parts[1] == TEXT("netsetup"))
		{
			// Camp de test près de l'hôte : fondation, mur abîmé, portail, coffre garni, séchoir, récupérateur, collet.
			const FVector Base = GroundAt(World, C->GetActorLocation() + FVector(600.f, 0.f, 0.f), C);
			ASelvaBuildSite* Found = Spawn(World, TEXT("Fondation"), Base, 0.f, C);
			Spawn(World, TEXT("Mur"), Base + FVector(-150.f, 0.f, 60.f), 0.f, C);
			Spawn(World, TEXT("Portail"), Base + FVector(150.f, 0.f, 60.f), 0.f, C);
			ASelvaBuildSite* Chest = Spawn(World, TEXT("Coffre"), GroundAt(World, Base + FVector(0.f, 400.f, 0.f), C), 0.f, C);
			Spawn(World, TEXT("Sechoir"), GroundAt(World, Base + FVector(0.f, -400.f, 0.f), C), 0.f, C);
			ASelvaBuildSite* Water = Spawn(World, TEXT("Recuperateur"), GroundAt(World, Base + FVector(400.f, 400.f, 0.f), C), 0.f, C);
			Spawn(World, TEXT("Collet"), GroundAt(World, Base + FVector(400.f, -400.f, 0.f), C), 0.f, C);
			if (Chest) { Chest->GetState()->ChestAdd(SelvaItems::Ids::Arrow, 7); }
			if (Water) { Water->GetState()->DebugSetWater(3.f); }
			if (ASelvaBuildSite* Wall = FindTagged(World, TEXT("Mur"))) { UGameplayStatics::ApplyDamage(Wall, 120.f, nullptr, nullptr, UDamageType::StaticClass()); }
			UE_LOG(LogSelva, Log, TEXT("[C2Net] hôte : camp posé (%s)"), Found ? TEXT("ok") : TEXT("sans fondation"));
			return true;
		}
		if (Parts[1] == TEXT("gonear") && Parts.Num() > 2)
		{
			// Rapproche le demandeur (invité compris) d'une construction : le serveur déplace le pion.
			if (ASelvaBuildSite* Site = FindTagged(World, FName(*Parts[2])))
			{
				C->SetActorLocation(Site->GetActorLocation() + FVector(-170.f, -170.f, 120.f), false, nullptr, ETeleportType::TeleportPhysics);
				UE_LOG(LogSelva, Log, TEXT("[C2Net] %s amené près de %s"), *C->GetName(), *Parts[2]);
			}
			return true;
		}
		if (Parts[1] == TEXT("givelogs"))
		{
			if (ASelvaPlayerState* PS = C->GetPlayerState<ASelvaPlayerState>())
			{
				PS->AddLogs(2);
			}
			return true;
		}
		if (Parts[1] == TEXT("report"))
		{
			for (TActorIterator<ASelvaBuildSite> It(World); It; ++It)
			{
				const USelvaStructureStateComponent* S = It->GetState();
				UE_LOG(LogSelva, Log, TEXT("[C2Net] hôte : %s PV %.0f coffre %d eau %.1f séchoir %d porte %d piège %d"), *It->GetRecipeId().ToString(), S ? S->GetHealth() : -1.f,
					S ? S->GetChestItems().Num() : -1, S ? S->GetWater() : -1.f, S ? S->GetDrying().Num() : -1, It->IsDoorOpen(), S ? S->IsTrapArmed() : -1);
			}
			return true;
		}
		return false;
#endif
	}

	bool HandleLocalCommand(ASelvaCharacter* C, const TArray<FString>& Parts)
	{
#if UE_BUILD_SHIPPING
		return false;
#else
		if (!C || Parts.Num() < 2 || Parts[0] != TEXT("c2net"))
		{
			return false;
		}
		UWorld* World = C->GetWorld();
		const FString Role = C->HasAuthority() ? TEXT("hôte") : TEXT("invité");
		if (Parts[1] == TEXT("check"))
		{
			// Ce que voit ce joueur (état répliqué).
			int32 Sites = 0;
			for (TActorIterator<ASelvaBuildSite> It(World); It; ++It)
			{
				if (It->IsPreview())
				{
					continue;
				}
				++Sites;
				const USelvaStructureStateComponent* S = It->GetState();
				UE_LOG(LogSelva, Log, TEXT("[C2Net] %s voit %s terminé %d PV %.0f/%.0f coffre %d (flèches %d) eau %.1f séchoir %d porte %d piège %d"), *Role,
					*It->GetRecipeId().ToString(), It->IsComplete(), S ? S->GetHealth() : -1.f, S ? S->GetMaxHealth() : -1.f, S ? S->GetChestItems().Num() : -1,
					S ? S->ChestCountOf(SelvaItems::Ids::Arrow) : -1, S ? S->GetWater() : -1.f, S ? S->GetDrying().Num() : -1, It->IsDoorOpen(), S ? S->IsTrapArmed() : -1);
			}
			UE_LOG(LogSelva, Log, TEXT("[C2Net] %s : %d construction(s) visibles"), *Role, Sites);
			return true;
		}
		// Actions par les vraies RPC : c2net goto <Recette> | use <Recette> [ItemId] [alt] | door | repair.
		ASelvaBuildSite* Site = Parts.Num() > 2 ? FindTagged(World, FName(*Parts[2])) : nullptr;
		if (!Site)
		{
			UE_LOG(LogSelva, Warning, TEXT("[C2Net] %s : %s introuvable"), *Role, Parts.Num() > 2 ? *Parts[2] : TEXT("?"));
			return true;
		}
		if (Parts[1] == TEXT("use"))
		{
			const FName Item = Parts.Num() > 3 ? FName(*Parts[3]) : NAME_None;
			const bool bAlt = Parts.Num() > 4 && Parts[4] == TEXT("alt");
			const ESelvaStructureFunction Function = Site->GetActiveFunction();
			if (Function == ESelvaStructureFunction::Door || Function == ESelvaStructureFunction::Storage || Function == ESelvaStructureFunction::Bed)
			{
				FAccess::RpcUse(C, Site);
			}
			else
			{
				FAccess::RpcUseEx(C, Site, Item, bAlt);
			}
			UE_LOG(LogSelva, Log, TEXT("[C2Net] %s utilise %s"), *Role, *Site->GetRecipeId().ToString());
		}
		else if (Parts[1] == TEXT("repair"))
		{
			FAccess::RpcRepair(C, Site);
			UE_LOG(LogSelva, Log, TEXT("[C2Net] %s répare %s"), *Role, *Site->GetRecipeId().ToString());
		}
		return true;
#endif
	}
}
