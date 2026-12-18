// Selva - tests des pierres.

#include "SelvaRockTests.h"

#include "EngineUtils.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Selva.h"
#include "SelvaBuildCatalog.h"
#include "SelvaBuildSite.h"
#include "SelvaCharacter.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaLog.h"
#include "SelvaPlayerState.h"
#include "SelvaRock.h"
#include "SelvaShapes.h"
#include "SelvaStructureRecipe.h"
#include "SelvaTree.h"

/** Accès aux fonctions serveur du personnage (ami de ASelvaCharacter). */
struct FSelvaRockTestAccess
{
	static void Refill(ASelvaCharacter* C) { C->RpcTokens = 10.f; }
	static void PickupRock(ASelvaCharacter* C, ASelvaRock* Rock) { Refill(C); C->Server_PickupRock_Implementation(Rock); }
	static void PickupLog(ASelvaCharacter* C, ASelvaLog* Log) { Refill(C); C->Server_PickupLog_Implementation(Log); }
	static void Drop(ASelvaCharacter* C) { Refill(C); C->Server_DropLog_Implementation(); }
	static void Throw(ASelvaCharacter* C, const FVector& Dir) { Refill(C); C->Server_ThrowLog_Implementation(FVector_NetQuantizeNormal(Dir)); }
	static void Deposit(ASelvaCharacter* C, ASelvaBuildSite* Site) { Refill(C); C->Server_DepositToSite_Implementation(Site); }
	static void Dismantle(ASelvaCharacter* C, ASelvaBuildSite* Site) { Refill(C); C->Server_CancelSite_Implementation(Site); }
	static float Speed(ASelvaCharacter* C) { C->UpdateCarrySpeed(); return C->GetCharacterMovement()->MaxWalkSpeed; }
	static float ThrowRange(const ASelvaCharacter* C) { return C->ThrowRange * C->RockThrowRangeFactor; }
};

namespace
{
	using FAccess = FSelvaRockTestAccess;

	FVector GroundAt(UWorld* World, const FVector& Point, const AActor* Ignore)
	{
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaRockTestGround), false, Ignore);
		for (TActorIterator<ASelvaRock> It(World); It; ++It)
		{
			Params.AddIgnoredActor(*It);
		}
		if (World->LineTraceSingleByChannel(Hit, Point + FVector(0.f, 0.f, 3000.f), Point - FVector(0.f, 0.f, 3000.f), ECC_WorldStatic, Params))
		{
			return Hit.ImpactPoint;
		}
		return Point;
	}

	TArray<ASelvaRock*> Rocks(UWorld* World)
	{
		TArray<ASelvaRock*> Out;
		for (TActorIterator<ASelvaRock> It(World); It; ++It)
		{
			if (IsValid(*It) && !It->IsActorBeingDestroyed())
			{
				Out.Add(*It);
			}
		}
		return Out;
	}

	/** Roches apparues depuis Before. */
	TArray<ASelvaRock*> NewRocks(UWorld* World, const TSet<ASelvaRock*>& Before)
	{
		TArray<ASelvaRock*> Out;
		for (ASelvaRock* Rock : Rocks(World))
		{
			if (!Before.Contains(Rock))
			{
				Out.Add(Rock);
			}
		}
		return Out;
	}

	TSet<ASelvaRock*> Snapshot(UWorld* World)
	{
		return TSet<ASelvaRock*>(Rocks(World));
	}

	void EmptyHands(ASelvaPlayerState* PS)
	{
		PS->TryConsumeResource(ESelvaResource::Rock, PS->GetRockCount());
		PS->TrySpendLogs(PS->GetLogCount());
	}

	void RunSuite(ASelvaCharacter* C)
	{
		UWorld* World = C->GetWorld();
		ASelvaPlayerState* PS = C->GetPlayerState<ASelvaPlayerState>();
		USelvaInventoryComponent* Inv = C->GetInventory();
		int32 Passed = 0, Failed = 0;
		auto Check = [&](bool bOk, const FString& What)
		{
			UE_LOG(LogSelva, Log, TEXT("[RockTest] %s -> %s"), *What, bOk ? TEXT("OK") : TEXT("ECHEC"));
			(bOk ? Passed : Failed)++;
		};
		if (!PS || !Inv)
		{
			UE_LOG(LogSelva, Error, TEXT("[RockTest] pion incomplet"));
			return;
		}
		const FVector Origin = C->GetActorLocation();
		const FVector Forward = FRotator(0.f, C->GetActorRotation().Yaw, 0.f).Vector();
		// Les arbres proches gêneraient les lancers et les chantiers : on dégage 10 m.
		for (TActorIterator<ASelvaTree> It(World); It; ++It)
		{
			if (FVector::Dist2D(It->GetActorLocation(), Origin) < 1000.f)
			{
				It->Destroy();
			}
		}
		EmptyHands(PS);
		auto Near = [&](float Ahead, float Side = 0.f)
		{
			return GroundAt(World, Origin + Forward * Ahead + FVector(-Forward.Y, Forward.X, 0.f) * Side, C);
		};
		auto SpawnRock = [&](float Ahead, float Side, UStaticMesh* Mesh = nullptr, FVector Scale = FVector::OneVector)
		{
			FSelvaHeldRock Look;
			Look.Mesh = Mesh;
			Look.Scale = Scale;
			ASelvaRock* Rock = ASelvaRock::SpawnRock(World, Near(Ahead, Side), 0.f, Look, C);
			if (Rock)
			{
				Rock->Tags.Add(TEXT("SelvaDebug"));
			}
			return Rock;
		};

		// 1. Catalogue : caillou et pierre dans le sac, roche à bras.
		const USelvaItemDefinition* Pebble = SelvaItems::Find(SelvaItems::Ids::Pebble);
		const USelvaItemDefinition* Stone = SelvaItems::Find(SelvaItems::Ids::Stone);
		Check(Pebble && Stone && Pebble->Weight > 0.f && Pebble->Weight < Stone->Weight && !Pebble->bCarriedInHands,
			FString::Printf(TEXT("caillou %.2f kg < pierre %.2f kg, dans le sac"), Pebble ? Pebble->Weight : -1.f, Stone ? Stone->Weight : -1.f));
		Check(SelvaResources::GetItemId(ESelvaResource::Pebble) == SelvaItems::Ids::Pebble && SelvaResources::GetItemId(ESelvaResource::Rock).IsNone()
			&& SelvaResources::IsCarriedInHands(ESelvaResource::Rock), TEXT("ressources : caillou = objet Pebble, roche = à bras"));

		// 2. Caillou et pierre au sol : E les met dans l'inventaire.
		{
			const int32 PebblesBefore = Inv->CountOf(SelvaItems::Ids::Pebble);
			const int32 StonesBefore = Inv->CountOf(SelvaItems::Ids::Stone);
			ASelvaItemPickup* P = ASelvaItemPickup::SpawnPickup(World, SelvaItems::Ids::Pebble, 3, Near(100.f), 0.f);
			ASelvaItemPickup* S = ASelvaItemPickup::SpawnPickup(World, SelvaItems::Ids::Stone, 1, Near(100.f, 60.f), 0.f);
			const int32 TookP = P ? P->TransferTo(Inv) : 0;
			const int32 TookS = S ? S->TransferTo(Inv) : 0;
			Check(TookP == 3 && TookS == 1 && Inv->CountOf(SelvaItems::Ids::Pebble) == PebblesBefore + 3 && Inv->CountOf(SelvaItems::Ids::Stone) == StonesBefore + 1,
				FString::Printf(TEXT("ramassage : %d caillou(x), %d pierre dans le sac"), TookP, TookS));
		}

		// 3. Roches : deux à deux mains, pas une de plus.
		const float SpeedEmpty = FAccess::Speed(C);
		ASelvaRock* R1 = SpawnRock(120.f, -60.f);
		ASelvaRock* R2 = SpawnRock(120.f, 0.f);
		ASelvaRock* R3 = SpawnRock(120.f, 60.f);
		FAccess::PickupRock(C, R1);
		const float SpeedOne = FAccess::Speed(C);
		FAccess::PickupRock(C, R2);
		const float SpeedTwo = FAccess::Speed(C);
		FAccess::PickupRock(C, R3);
		Check(PS->GetRockCount() == 2 && !IsValid(R1) && !IsValid(R2) && IsValid(R3) && R3 && !R3->IsActorBeingDestroyed(),
			FString::Printf(TEXT("2 roches portées, la troisième reste au sol (portées %d)"), PS->GetRockCount()));
		Check(SpeedOne < SpeedEmpty && SpeedTwo < SpeedOne, FString::Printf(TEXT("ralentissement : %.0f -> %.0f -> %.0f cm/s"), SpeedEmpty, SpeedOne, SpeedTwo));
		{
			// Comparaison avec deux bûches : une roche pèse plus lourd.
			EmptyHands(PS);
			PS->AddLogs(2);
			const float SpeedLogs = FAccess::Speed(C);
			PS->TrySpendLogs(2);
			Check(SpeedTwo < SpeedLogs, FString::Printf(TEXT("2 roches (%.0f) plus lentes que 2 bûches (%.0f)"), SpeedTwo, SpeedLogs));
			FSelvaHeldRock Plain;
			PS->AddRock(Plain);
			PS->AddRock(Plain);
		}

		// 4. Une seule sorte de charge à la fois.
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ASelvaLog* Log = World->SpawnActor<ASelvaLog>(ASelvaLog::StaticClass(), Near(140.f, -120.f) + FVector(0.f, 0.f, 16.f), FRotator::ZeroRotator, Params);
			FAccess::PickupLog(C, Log);
			Check(PS->GetLogCount() == 0 && IsValid(Log) && PS->GetResourceCapacity(ESelvaResource::Log) == 0,
				TEXT("roches en main : la bûche est refusée"));
			EmptyHands(PS);
			FAccess::PickupLog(C, Log);
			ASelvaRock* R4 = SpawnRock(120.f, -60.f);
			FAccess::PickupRock(C, R4);
			Check(PS->GetLogCount() == 1 && PS->GetRockCount() == 0 && IsValid(R4), TEXT("bûche en main : la roche est refusée"));
			EmptyHands(PS);
			if (IsValid(R4)) { R4->Destroy(); }
			if (IsValid(R3)) { R3->Destroy(); }
		}

		// 5. G : poser devant soi, G maintenu : lancer (moins loin qu'une bûche).
		{
			PS->AddRock(FSelvaHeldRock());
			PS->AddRock(FSelvaHeldRock());
			TSet<ASelvaRock*> Before = Snapshot(World);
			FAccess::Drop(C);
			TArray<ASelvaRock*> Dropped = NewRocks(World, Before);
			const float DropDist = Dropped.Num() == 1 ? FVector::Dist2D(Dropped[0]->GetActorLocation(), C->GetActorLocation()) : -1.f;
			Check(PS->GetRockCount() == 1 && Dropped.Num() == 1 && DropDist > 30.f && DropDist < 200.f,
				FString::Printf(TEXT("G : roche posée à %.0f cm, reste %d"), DropDist, PS->GetRockCount()));
			Before = Snapshot(World);
			FAccess::Throw(C, Forward);
			TArray<ASelvaRock*> Thrown = NewRocks(World, Before);
			const float ThrowDist = Thrown.Num() == 1 ? FVector::Dist2D(Thrown[0]->GetActorLocation(), C->GetActorLocation()) : -1.f;
			Check(PS->GetRockCount() == 0 && Thrown.Num() == 1 && ThrowDist >= 140.f && ThrowDist <= FAccess::ThrowRange(C) + 60.f,
				FString::Printf(TEXT("G maintenu : roche lancée à %.0f cm (max %.0f)"), ThrowDist, FAccess::ThrowRange(C)));
			for (ASelvaRock* Rock : Dropped) { Rock->Destroy(); }
			for (ASelvaRock* Rock : Thrown) { Rock->Destroy(); }
		}

		// 6. L'allure suit la roche : maillage et échelle gardés quand on la porte puis la repose.
		{
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, SelvaShapes::CubePath);
			ASelvaRock* Shaped = SpawnRock(120.f, 0.f, Cube, FVector(0.4f, 0.3f, 0.25f));
			FAccess::PickupRock(C, Shaped);
			const bool bHeld = PS->GetRockCount() == 1 && PS->GetHeldRocks()[0].Mesh == Cube;
			TSet<ASelvaRock*> Before = Snapshot(World);
			FAccess::Drop(C);
			TArray<ASelvaRock*> Again = NewRocks(World, Before);
			const bool bSame = Again.Num() == 1 && Again[0]->RockMesh == Cube && Again[0]->GetActorScale3D().Equals(FVector(0.4f, 0.3f, 0.25f), 0.01f);
			Check(bHeld && bSame, TEXT("maillage et échelle gardés (prise puis pose)"));
			for (ASelvaRock* Rock : Again) { Rock->Destroy(); }
		}

		// 7. Construction : muret de roches (6 roches à bras, 10 cailloux du sac), puis démontage.
		const FVector Camp = GroundAt(World, Origin + Forward * 300.f, C);
		ASelvaBuildSite* Wall = nullptr;
		if (USelvaStructureRecipe* Recipe = SelvaBuild::Find(TEXT("MuretRoches")))
		{
			Check(Recipe->GetTotalCost(ESelvaResource::Rock) == 6 && Recipe->GetTotalCost(ESelvaResource::Pebble) == 10,
				FString::Printf(TEXT("muret : %d roches, %d cailloux, PV %.0f"), Recipe->GetTotalCost(ESelvaResource::Rock), Recipe->GetTotalCost(ESelvaResource::Pebble), Recipe->GetMaxHealth()));
			Wall = ASelvaBuildSite::SpawnSite(World, Recipe, Camp, C->GetActorRotation().Yaw, C);
		}
		else
		{
			Check(false, TEXT("recette MuretRoches absente"));
		}
		if (Wall)
		{
			Wall->Tags.Add(TEXT("SelvaDebug"));
			Inv->RemoveItem(SelvaItems::Ids::Pebble, Inv->CountOf(SelvaItems::Ids::Pebble));
			Inv->AddItem(SelvaItems::Ids::Pebble, 10);
			int32 RocksGiven = 0, Trips = 0;
			for (int32 Step = 0; Step < 60 && !Wall->IsComplete(); ++Step)
			{
				ESelvaResource Needed;
				if (Wall->GetNeededResource(Needed) && Needed == ESelvaResource::Rock && PS->GetRockCount() == 0)
				{
					// Un voyage : deux roches ramassées au sol près du chantier.
					++Trips;
					for (int32 i = 0; i < 2; ++i)
					{
						FAccess::PickupRock(C, SpawnRock(110.f, -40.f + 80.f * i));
						++RocksGiven;
					}
				}
				FAccess::Deposit(C, Wall);
			}
			Check(Wall->IsComplete() && Trips == 3 && Inv->CountOf(SelvaItems::Ids::Pebble) == 0 && PS->GetRockCount() == 0,
				FString::Printf(TEXT("muret monté en %d voyages (%d roches), cailloux restants %d"), Trips, RocksGiven, Inv->CountOf(SelvaItems::Ids::Pebble)));
			Check(!Wall->IsFlammable(), TEXT("muret de roches : ininflammable"));
			TSet<ASelvaRock*> Before = Snapshot(World);
			const int32 PebblesOnGround = [&] { int32 N = 0; for (TActorIterator<ASelvaItemPickup> It(World); It; ++It) { N += It->GetItemId() == SelvaItems::Ids::Pebble ? It->GetCount() : 0; } return N; }();
			FAccess::Dismantle(C, Wall);
			const int32 Refunded = NewRocks(World, Before).Num();
			const int32 PebblesAfter = [&] { int32 N = 0; for (TActorIterator<ASelvaItemPickup> It(World); It; ++It) { N += IsValid(*It) && It->GetItemId() == SelvaItems::Ids::Pebble ? It->GetCount() : 0; } return N; }();
			Check(Refunded == FMath::CeilToInt(6 * ASelvaBuildSite::DismantleRefundRatio) && PebblesAfter > PebblesOnGround,
				FString::Printf(TEXT("démontage : %d roche(s) au sol, %d caillou(x) rendus"), Refunded, PebblesAfter - PebblesOnGround));
			for (ASelvaRock* Rock : NewRocks(World, Before)) { Rock->Destroy(); }
		}

		// 8. Foyer de roches : un feu, monté avec roches, cailloux et bûches.
		if (USelvaStructureRecipe* Recipe = SelvaBuild::Find(TEXT("FoyerRoches")))
		{
			ASelvaBuildSite* Hearth = ASelvaBuildSite::SpawnSite(World, Recipe, GroundAt(World, Origin - Forward * 300.f, C), 0.f, C);
			if (Hearth)
			{
				Hearth->Tags.Add(TEXT("SelvaDebug"));
				Inv->AddItem(SelvaItems::Ids::Pebble, 8);
				for (int32 Step = 0; Step < 40 && !Hearth->IsComplete(); ++Step)
				{
					ESelvaResource Needed;
					if (Hearth->GetNeededResource(Needed))
					{
						if (Needed == ESelvaResource::Rock && PS->GetRockCount() == 0) { EmptyHands(PS); PS->AddRock(FSelvaHeldRock()); PS->AddRock(FSelvaHeldRock()); }
						if (Needed == ESelvaResource::Log && PS->GetLogCount() == 0) { EmptyHands(PS); PS->AddLogs(2); }
					}
					FAccess::Deposit(C, Hearth);
				}
				const USelvaStructureRecipe* Fire = SelvaBuild::Find(TEXT("FeuDeCamp"));
				Check(Hearth->IsComplete() && Hearth->GetActiveFunction() == ESelvaStructureFunction::Fire && Fire && Recipe->GetMaxHealth() > Fire->GetMaxHealth() * 2.f,
					FString::Printf(TEXT("foyer de roches : feu, PV %.0f (feu de camp %.0f)"), Recipe->GetMaxHealth(), Fire ? Fire->GetMaxHealth() : -1.f));
				EmptyHands(PS);
				Hearth->Destroy();
			}
		}

		// 9. Mort ou déconnexion : les roches portées tombent au sol, rien n'est perdu.
		{
			PS->AddRock(FSelvaHeldRock());
			PS->AddRock(FSelvaHeldRock());
			TSet<ASelvaRock*> Before = Snapshot(World);
			C->DropAllCarriedLogs();
			TArray<ASelvaRock*> Fallen = NewRocks(World, Before);
			Check(PS->GetRockCount() == 0 && Fallen.Num() == 2, FString::Printf(TEXT("roches lâchées au sol : %d"), Fallen.Num()));
			for (ASelvaRock* Rock : Fallen) { Rock->Destroy(); }
		}

		// Ménage.
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->Tags.Contains(TEXT("SelvaDebug")) && (It->IsA<ASelvaRock>() || It->IsA<ASelvaBuildSite>()))
			{
				It->Destroy();
			}
		}
		EmptyHands(PS);
		C->SetActorLocation(Origin, false, nullptr, ETeleportType::TeleportPhysics);
		UE_LOG(LogSelva, Log, TEXT("[Test] pierrestest terminé : %d OK, %d échec(s)"), Passed, Failed);
	}
}

namespace SelvaRockTests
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
		if (Parts[0] == TEXT("pierrestest"))
		{
			RunSuite(C);
			return true;
		}
		if (Parts[0] != TEXT("rock") || Parts.Num() < 2)
		{
			return false;
		}
		UWorld* World = C->GetWorld();
		ASelvaPlayerState* PS = C->GetPlayerState<ASelvaPlayerState>();
		if (Parts[1] == TEXT("spawn"))
		{
			const int32 Count = Parts.Num() > 2 ? FMath::Clamp(FCString::Atoi(*Parts[2]), 1, 50) : 4;
			const FVector Forward = FRotator(0.f, C->GetActorRotation().Yaw, 0.f).Vector();
			for (int32 i = 0; i < Count; ++i)
			{
				const FVector Spot = C->GetActorLocation() + Forward * (200.f + 60.f * (i / 5)) + FVector(-Forward.Y, Forward.X, 0.f) * (60.f * (i % 5) - 120.f);
				ASelvaRock::SpawnRock(World, GroundAt(World, Spot, C), 37.f * i, FSelvaHeldRock(), C);
			}
			UE_LOG(LogSelva, Log, TEXT("[Rock] %d roche(s) posée(s)"), Count);
			return true;
		}
		if (Parts[1] == TEXT("give") && PS)
		{
			UE_LOG(LogSelva, Log, TEXT("[Rock] roche donnée : %s"), PS->AddRock(FSelvaHeldRock()) ? TEXT("oui") : TEXT("mains prises"));
			return true;
		}
		if (Parts[1] == TEXT("report"))
		{
			UE_LOG(LogSelva, Log, TEXT("[Rock] %d roche(s) au sol, %d portée(s) par %s"), Rocks(World).Num(), PS ? PS->GetRockCount() : -1, *C->GetName());
			return true;
		}
		return false;
#endif
	}
}
