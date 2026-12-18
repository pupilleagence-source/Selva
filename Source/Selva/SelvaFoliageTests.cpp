// Selva - tests de la végétation qu'on coupe et du ramassage facilité.

#include "SelvaFoliageTests.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "EngineUtils.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "Selva.h"
#include "SelvaBuildCatalog.h"
#include "SelvaCharacter.h"
#include "SelvaCombatComponent.h"
#include "SelvaFoliageCut.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaLog.h"
#include "SelvaShapes.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaTree.h"

/** Accès aux fonctions serveur du personnage et de l'arbre (ami de ASelvaCharacter et ASelvaTree). */
struct FSelvaFoliageTestAccess
{
	static void Refill(ASelvaCharacter* C)
	{
		C->RpcTokens = 10.f;
		C->LastFoliageCutServerTime = -100.f;
		if (USelvaSurvivalComponent* Survival = C->GetSurvival())
		{
			Survival->RestoreStamina(1000.f);
		}
	}
	static void Cut(ASelvaCharacter* C, UInstancedStaticMeshComponent* Component, int32 Index)
	{
		FName Owner, Name;
		if (USelvaFoliageSubsystem::MakeKey(Component, Owner, Name))
		{
			Refill(C);
			C->Server_CutFoliage_Implementation(Owner, Name, Index);
		}
	}
	static void Chop(ASelvaTree* Tree, float Damage, const FVector& From)
	{
		Tree->LastChopServerTime = -100.f;
		Tree->ApplyChop(Damage, From);
	}
	static void FinishFall(ASelvaTree* Tree) { Tree->GetWorldTimerManager().ClearTimer(Tree->FinishTimer); Tree->FinishFall(); }
	/** Regarde le point Target et met la visée à jour (comme une image de jeu). */
	static void LookAt(ASelvaCharacter* C, const FVector& Target)
	{
		FVector Start, Direction;
		C->GetAimPoint(Start, Direction);
		if (AController* Controller = C->GetController())
		{
			Controller->SetControlRotation((Target - Start).Rotation());
		}
		C->LastPickupAssistTime = -100.f;
		C->UpdateAim();
	}
	static FVector Eye(const ASelvaCharacter* C)
	{
		FVector Start, Direction;
		C->GetAimPoint(Start, Direction);
		return Start;
	}
	static float Range(const ASelvaCharacter* C) { return C->InteractRange; }
};

namespace
{
	using FAccess = FSelvaFoliageTestAccess;

	const TCHAR* Pack = TEXT("/Game/RainforestPack/Meshes/");

	UStaticMesh* PackMesh(const TCHAR* Folder, const TCHAR* Name)
	{
		const FString Path = FString::Printf(TEXT("%s%s/%s.%s"), Pack, Folder, Name, Name);
		return LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	FVector GroundAt(UWorld* World, const FVector& Point, const AActor* Ignore)
	{
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaFoliageTestGround), false, Ignore);
		if (World->LineTraceSingleByChannel(Hit, Point + FVector(0.f, 0.f, 3000.f), Point - FVector(0.f, 0.f, 3000.f), ECC_WorldStatic, Params))
		{
			return Hit.ImpactPoint;
		}
		return Point;
	}

	int32 CountPickups(UWorld* World, FName ItemId, const FVector& Near, float Radius)
	{
		int32 Total = 0;
		for (TActorIterator<ASelvaItemPickup> It(World); It; ++It)
		{
			if (IsValid(*It) && !It->IsActorBeingDestroyed() && It->GetItemId() == ItemId && FVector::Dist2D(It->GetActorLocation(), Near) < Radius)
			{
				Total += It->GetCount();
			}
		}
		return Total;
	}

	int32 CountLogs(UWorld* World)
	{
		int32 Total = 0;
		for (TActorIterator<ASelvaLog> It(World); It; ++It)
		{
			Total += IsValid(*It) && !It->IsActorBeingDestroyed() ? 1 : 0;
		}
		return Total;
	}

	/** Un composant d'instances sur l'acteur de test, une instance par point. */
	UInstancedStaticMeshComponent* AddPlants(AActor* Holder, const TCHAR* Name, UStaticMesh* Mesh, const TArray<FTransform>& Where, bool bCollision)
	{
		UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(Holder, Name);
		Component->SetMobility(EComponentMobility::Static);
		Component->SetStaticMesh(Mesh);
		Component->SetCollisionEnabled(bCollision ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
		if (Holder->GetRootComponent())
		{
			Component->SetupAttachment(Holder->GetRootComponent());
		}
		else
		{
			Holder->SetRootComponent(Component);
		}
		Component->RegisterComponent();
		Holder->AddInstanceComponent(Component);
		for (const FTransform& Transform : Where)
		{
			Component->AddInstance(Transform, true);
		}
		return Component;
	}

	FVector InstanceAt(const UInstancedStaticMeshComponent* Component, int32 Index)
	{
		FTransform Transform;
		Component->GetInstanceTransform(Index, Transform, true);
		return Transform.GetLocation();
	}

	void RunSuite(ASelvaCharacter* C)
	{
		UWorld* World = C->GetWorld();
		USelvaFoliageSubsystem* Foliage = USelvaFoliageSubsystem::Get(C);
		int32 Passed = 0, Failed = 0;
		auto Check = [&](bool bOk, const FString& What)
		{
			UE_LOG(LogSelva, Log, TEXT("[CoupeTest] %s -> %s"), *What, bOk ? TEXT("OK") : TEXT("ECHEC"));
			(bOk ? Passed : Failed)++;
		};
		if (!Foliage)
		{
			UE_LOG(LogSelva, Error, TEXT("[CoupeTest] pas de sous-système de végétation"));
			return;
		}

		// 1. Sortes, d'après les maillages du Rain Forest Pack.
		UStaticMesh* Fern = PackMesh(TEXT("Plants"), TEXT("SM_Fern_01"));
		UStaticMesh* Monstera = PackMesh(TEXT("Plants"), TEXT("SM_Monstera_01"));
		UStaticMesh* Bush = PackMesh(TEXT("Plants"), TEXT("SM_SmallBush01"));
		UStaticMesh* Palm = PackMesh(TEXT("Plants"), TEXT("SM_SmallPalm_01"));
		UStaticMesh* Tree = PackMesh(TEXT("Trees"), TEXT("SM_EbonyTreeVines01"));
		UStaticMesh* Ceiba = PackMesh(TEXT("Trees"), TEXT("SM_CeibaTree01"));
		UStaticMesh* Grass = PackMesh(TEXT("Grass"), TEXT("SM_TallGrass01"));
		UStaticMesh* Ivy = PackMesh(TEXT("GroundCover"), TEXT("SM_GroundIvy_01"));
		if (!Fern || !Monstera || !Bush || !Palm || !Tree || !Ceiba || !Grass || !Ivy)
		{
			UE_LOG(LogSelva, Error, TEXT("[CoupeTest] Rain Forest Pack absent de Content/RainforestPack : suite impossible"));
			UE_LOG(LogSelva, Log, TEXT("[CoupeTest] Résultat : 0 OK, 1 ECHEC"));
			return;
		}
		using K = ESelvaFoliageKind;
		Check(USelvaFoliageSubsystem::Classify(Fern) == K::Fern && USelvaFoliageSubsystem::Classify(Monstera) == K::Leaves
			&& USelvaFoliageSubsystem::Classify(Bush) == K::Bush && USelvaFoliageSubsystem::Classify(Palm) == K::Palm
			&& USelvaFoliageSubsystem::Classify(Tree) == K::Tree, TEXT("sortes : fougère, grandes feuilles, arbuste, palmier, arbre"));
		Check(USelvaFoliageSubsystem::Classify(Ceiba) == K::None && USelvaFoliageSubsystem::Classify(Grass) == K::None
			&& USelvaFoliageSubsystem::Classify(Ivy) == K::None, TEXT("fromager, herbe et lierre ne se coupent pas"));
		const USelvaItemDefinition* Leaf = SelvaItems::Find(SelvaItems::Ids::Leaf);
		Check(Leaf && Leaf->Weight > 0.f && Leaf->Weight < 0.2f && !Leaf->bCarriedInHands, TEXT("objet Feuilles, léger, au sac"));

		// Mains nues (efficacité 1) et place nette autour du joueur.
		if (USelvaCombatComponent* Combat = C->GetCombat())
		{
			Combat->ServerEquip(NAME_None);
		}
		const FVector Origin = C->GetActorLocation();
		const FVector Forward = FRotator(0.f, C->GetActorRotation().Yaw, 0.f).Vector();
		const FVector Side(-Forward.Y, Forward.X, 0.f);
		for (TActorIterator<ASelvaTree> It(World); It; ++It)
		{
			if (FVector::Dist2D(It->GetActorLocation(), Origin) < 1500.f)
			{
				It->Destroy();
			}
		}
		for (TActorIterator<ASelvaItemPickup> It(World); It; ++It)
		{
			if (FVector::Dist2D(It->GetActorLocation(), Origin) < 1500.f)
			{
				It->Destroy();
			}
		}
		auto Spot = [&](float Ahead, float Across, float Scale = 1.f, float Yaw = 0.f)
		{
			return FTransform(FRotator(0.f, Yaw, 0.f), GroundAt(World, Origin + Forward * Ahead + Side * Across, C), FVector(Scale));
		};

		// 2. Des plantes en instances devant le joueur, comme celles des cartes.
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* Holder = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
		Holder->Tags.Add(TEXT("SelvaFoliage"));
		Holder->Tags.Add(TEXT("SelvaDebug"));
		UInstancedStaticMeshComponent* Ferns = AddPlants(Holder, TEXT("CoupeFerns"), Fern, { Spot(200.f, 0.f), Spot(200.f, 250.f) }, false);
		UInstancedStaticMeshComponent* Bushes = AddPlants(Holder, TEXT("CoupeBushes"), Bush, { Spot(200.f, -250.f) }, false);
		UInstancedStaticMeshComponent* Palms = AddPlants(Holder, TEXT("CoupePalms"), Palm, { Spot(-200.f, 0.f) }, false);
		// Arbres : un à taille d'arbre de forêt (~10 m), un autre, et un fromager géant.
		const float TreeTop = Tree->GetBounds().Origin.Z + Tree->GetBounds().BoxExtent.Z;
		const float TreeScale = 1000.f / FMath::Max(TreeTop, 1.f);
		UInstancedStaticMeshComponent* Trees = AddPlants(Holder, TEXT("CoupeTrees"), Tree, { Spot(0.f, 600.f, TreeScale, 30.f), Spot(0.f, -600.f, TreeScale) }, true);
		const float CeibaTop = Ceiba->GetBounds().Origin.Z + Ceiba->GetBounds().BoxExtent.Z;
		UInstancedStaticMeshComponent* Giants = AddPlants(Holder, TEXT("CoupeGiant"), Ceiba, { Spot(900.f, 0.f, 4500.f / FMath::Max(CeibaTop, 1.f)) }, true);
		Foliage->BuildIndex();
		TArray<UInstancedStaticMeshComponent*> Indexed;
		Foliage->GetIndexed(Indexed);
		Check(Indexed.Contains(Ferns) && Indexed.Contains(Bushes) && Indexed.Contains(Palms) && Indexed.Contains(Trees) && !Indexed.Contains(Giants),
			FString::Printf(TEXT("index : 4 composants coupables, pas le fromager (%d indexés)"), Indexed.Num()));

		// 3. Visée : une fougère sans collision est trouvée par le cône, pas celle d'à côté.
		const FVector FernPoint = InstanceAt(Ferns, 0) + FVector(0.f, 0.f, 30.f);
		FAccess::LookAt(C, FernPoint);
		int32 AimIndex = INDEX_NONE;
		UInstancedStaticMeshComponent* Aimed = C->GetAimedFoliage(AimIndex);
		Check(Aimed == Ferns && AimIndex == 0, TEXT("visée : fougère sans collision trouvée (cône)"));
		FAccess::LookAt(C, FernPoint + FVector(0.f, 0.f, 600.f));
		Aimed = C->GetAimedFoliage(AimIndex);
		Check(Aimed != Ferns, TEXT("visée : regard en l'air, plus de fougère"));

		// 4. Fougère : un coup, feuilles au sol, instance cachée et répliquée.
		const int32 CutsBefore = Foliage->GetCutCount();
		const int32 LeavesBefore = CountPickups(World, SelvaItems::Ids::Leaf, InstanceAt(Ferns, 0), 400.f);
		const FVector FernBase = InstanceAt(Ferns, 0);
		FAccess::Cut(C, Ferns, 0);
		Check(Foliage->IsCut(Ferns, 0) && InstanceAt(Ferns, 0).Z < FernBase.Z - 10000.f && Foliage->GetCutCount() == CutsBefore + 1,
			TEXT("fougère coupée d'un coup, cachée, dans la liste répliquée"));
		Check(CountPickups(World, SelvaItems::Ids::Leaf, FernBase, 400.f) > LeavesBefore, TEXT("fougère : des feuilles au sol"));
		Check(!Foliage->IsCut(Ferns, 1), TEXT("l'autre fougère reste"));
		FAccess::Cut(C, Ferns, 0);
		Check(Foliage->GetCutCount() == CutsBefore + 1, TEXT("une plante coupée ne se recoupe pas"));

		// 5. Arbuste : deux coups, bâtons.
		const FVector BushBase = InstanceAt(Bushes, 0);
		FAccess::Cut(C, Bushes, 0);
		Check(!Foliage->IsCut(Bushes, 0) && Foliage->GetHitCount(Bushes, 0) == 1, TEXT("arbuste : tient au premier coup"));
		FAccess::Cut(C, Bushes, 0);
		Check(Foliage->IsCut(Bushes, 0) && CountPickups(World, SelvaItems::Ids::Stick, BushBase, 400.f) >= 1
			&& CountPickups(World, SelvaItems::Ids::Leaf, BushBase, 400.f) >= 1, TEXT("arbuste : coupé au deuxième, bâtons et feuilles"));

		// 6. Palmier bas : trois coups, feuilles et bâton.
		const FVector PalmBase = InstanceAt(Palms, 0);
		FAccess::Cut(C, Palms, 0);
		FAccess::Cut(C, Palms, 0);
		const bool bStanding = !Foliage->IsCut(Palms, 0);
		FAccess::Cut(C, Palms, 0);
		Check(bStanding && Foliage->IsCut(Palms, 0) && CountPickups(World, SelvaItems::Ids::Leaf, PalmBase, 400.f) >= 2,
			TEXT("palmier bas : coupé au troisième coup, feuilles"));

		// 7. Trop loin : refusé.
		{
			const FVector Far = InstanceAt(Ferns, 1);
			const FVector Saved = C->GetActorLocation();
			C->SetActorLocation(Saved - Forward * 900.f, false, nullptr, ETeleportType::TeleportPhysics);
			FAccess::Cut(C, Ferns, 1);
			Check(!Foliage->IsCut(Ferns, 1), FString::Printf(TEXT("fougère à %.0f m : coup refusé"), FVector::Dist2D(C->GetActorLocation(), Far) / 100.f));
			C->SetActorLocation(Saved, false, nullptr, ETeleportType::TeleportPhysics);
		}

		// 8. Arbre de la carte : remplacé au premier coup par un arbre abattable du même modèle.
		const FVector TreeBase = InstanceAt(Trees, 0);
		const int32 LogsBefore = CountLogs(World);
		{
			const FVector Saved = C->GetActorLocation();
			C->SetActorLocation(TreeBase - Side * 150.f + FVector(0.f, 0.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
			FAccess::Cut(C, Trees, 0);
			ASelvaTree* Proxy = nullptr;
			for (TActorIterator<ASelvaTree> It(World); It; ++It)
			{
				if (It->ActorHasTag(TEXT("SelvaFoliageProxy")) && FVector::Dist2D(It->GetActorLocation(), TreeBase) < 10.f)
				{
					Proxy = *It;
				}
			}
			Check(Proxy && Proxy->ModelMesh == Tree && FMath::IsNearlyEqual(Proxy->ModelScale, TreeScale, 0.01f) && FMath::IsNearlyEqual(Proxy->ModelYaw, 30.f, 0.5f),
				TEXT("arbre : remplacé par un arbre abattable (même modèle, taille, orientation)"));
			Check(Foliage->IsCut(Trees, 0) && Proxy && Proxy->GetHealth() < Proxy->GetMaxHealth(), TEXT("arbre : instance cachée, premier coup porté"));
			Check(Proxy && Proxy->LogsOnFell >= 2 && Proxy->GetMaxHealth() >= 75.f, FString::Printf(TEXT("arbre de 10 m : %d bûches, %.0f PV"), Proxy ? Proxy->LogsOnFell : 0, Proxy ? Proxy->GetMaxHealth() : 0.f));

			// Sauvegarde pendant qu'il est debout : il n'y est pas (il repoussera).
			TArray<FSelvaCutFoliage> Permanent;
			Foliage->GetPermanentCuts(Permanent);
			FSelvaCutFoliage TreeKey;
			USelvaFoliageSubsystem::MakeKey(Trees, TreeKey.Owner, TreeKey.Component);
			TreeKey.Index = 0;
			Check(!Permanent.Contains(TreeKey) && Permanent.Num() == Foliage->GetCutCount() - 1, TEXT("sauvegarde : arbre entamé non compté"));

			// Abattu : bûches, bâtons, feuilles, lianes (modèle « Vines »), coupe définitive.
			if (Proxy)
			{
				int32 Guard = 0;
				while (!Proxy->IsFelled() && Guard++ < 50)
				{
					FAccess::Chop(Proxy, 25.f, C->GetActorLocation());
				}
				FAccess::FinishFall(Proxy);
			}
			Check(CountLogs(World) == LogsBefore + (Proxy ? Proxy->LogsOnFell : 99), FString::Printf(TEXT("arbre abattu : %d bûches"), CountLogs(World) - LogsBefore));
			Check(CountPickups(World, SelvaItems::Ids::Stick, TreeBase, 800.f) >= 3 && CountPickups(World, SelvaItems::Ids::Leaf, TreeBase, 800.f) >= 2
				&& CountPickups(World, SelvaItems::Ids::Vine, TreeBase, 800.f) >= 2, TEXT("arbre abattu : bâtons, feuilles et lianes"));
			Foliage->GetPermanentCuts(Permanent);
			Check(Permanent.Contains(TreeKey), TEXT("sauvegarde : arbre abattu compté"));
			C->SetActorLocation(Saved, false, nullptr, ETeleportType::TeleportPhysics);
		}

		// 9. Fromager : hors d'atteinte, même visé.
		Check(Foliage->GetInstanceKind(Giants, 0) == K::None, TEXT("fromager géant : ne se coupe pas"));

		// 10. Chargement : un arbre entamé repousse, les coupes définitives restent.
		{
			const FVector TreeBase2 = InstanceAt(Trees, 1);
			const FVector Saved = C->GetActorLocation();
			C->SetActorLocation(TreeBase2 + Side * 150.f + FVector(0.f, 0.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
			FAccess::Cut(C, Trees, 1);
			C->SetActorLocation(Saved, false, nullptr, ETeleportType::TeleportPhysics);
			const bool bProxied = Foliage->IsCut(Trees, 1);
			TArray<FSelvaCutFoliage> Permanent;
			Foliage->GetPermanentCuts(Permanent);
			Foliage->RestoreCuts(Permanent);
			int32 Proxies = 0;
			for (TActorIterator<ASelvaTree> It(World); It; ++It)
			{
				Proxies += It->ActorHasTag(TEXT("SelvaFoliageProxy")) && !It->IsActorBeingDestroyed() ? 1 : 0;
			}
			Check(bProxied && !Foliage->IsCut(Trees, 1) && FVector::Dist(InstanceAt(Trees, 1), TreeBase2) < 1.f && Proxies == 0,
				TEXT("chargement : arbre entamé revenu, remplaçant retiré"));
			Check(Foliage->IsCut(Ferns, 0) && Foliage->IsCut(Bushes, 0) && Foliage->IsCut(Palms, 0) && Foliage->IsCut(Trees, 0),
				TEXT("chargement : fougère, arbuste, palmier, arbre abattu restent coupés"));
			Foliage->RestoreCuts({});
			Check(!Foliage->IsCut(Ferns, 0) && FVector::Dist(InstanceAt(Ferns, 0), FernBase) < 1.f, TEXT("partie neuve : la fougère est revenue à sa place"));
		}
		Holder->Destroy();
		Foliage->BuildIndex();

		// 11. Ramassage facilité : un objet à 15° de la visée est pris, un à 35° ne l'est pas.
		{
			for (TActorIterator<ASelvaItemPickup> It(World); It; ++It)
			{
				if (FVector::Dist2D(It->GetActorLocation(), Origin) < 1500.f)
				{
					It->Destroy();
				}
			}
			const FVector Eye = FAccess::Eye(C);
			ASelvaItemPickup* Pickup = ASelvaItemPickup::SpawnPickup(World, SelvaItems::Ids::Pebble, 1, Origin + Forward * 200.f, 0.f);
			const FVector PickupPoint = Pickup ? Pickup->GetComponentsBoundingBox(true).GetCenter() : Origin;
			auto Turned = [&](float Degrees)
			{
				const FVector To = PickupPoint - Eye;
				return Eye + FRotator(0.f, Degrees, 0.f).RotateVector(To);
			};
			FAccess::LookAt(C, PickupPoint);
			Check(Pickup && C->GetAimedPickup() == Pickup, TEXT("ramassage : visé en plein"));
			FAccess::LookAt(C, Turned(15.f));
			Check(Pickup && C->GetAimedPickup() == Pickup, TEXT("ramassage : visé à 15°, pris quand même"));
			FAccess::LookAt(C, Turned(35.f));
			Check(C->GetAimedPickup() != Pickup, TEXT("ramassage : à 35°, pas pris"));
			// Plus loin que l'ancienne portée (3 m depuis les yeux).
			ASelvaItemPickup* FarPickup = ASelvaItemPickup::SpawnPickup(World, SelvaItems::Ids::Stick, 1, Origin + Forward * 300.f + Side * 120.f, 0.f);
			const FVector FarPoint = FarPickup ? FarPickup->GetComponentsBoundingBox(true).GetCenter() : Origin;
			FAccess::LookAt(C, FarPoint + (FarPoint - Eye).GetSafeNormal() * 60.f + FVector(0.f, 0.f, 20.f));
			Check(FarPickup && C->GetAimedPickup() == FarPickup, FString::Printf(TEXT("ramassage : à %.1f m des yeux, visé à côté"), FVector::Dist(Eye, FarPoint) / 100.f));
			// Derrière un mur : rien.
			AStaticMeshActor* Wall = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(),
				FTransform(FRotator(0.f, C->GetActorRotation().Yaw, 0.f), Origin + Forward * 120.f, FVector(0.2f, 3.f, 4.f)), Params);
			if (Wall)
			{
				Wall->SetMobility(EComponentMobility::Movable);
				Wall->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, SelvaShapes::CubePath));
				Wall->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
			}
			FAccess::LookAt(C, PickupPoint + FVector(0.f, 0.f, 60.f));
			Check(C->GetAimedPickup() != Pickup, TEXT("ramassage : derrière une roche, pas pris"));
			if (Wall) { Wall->Destroy(); }
			if (Pickup) { Pickup->Destroy(); }
			if (FarPickup) { FarPickup->Destroy(); }
		}

		// 12. Bûche : le rondin choisi, couché sur 1,40 m.
		{
			ASelvaLog* Log = World->SpawnActor<ASelvaLog>(ASelvaLog::StaticClass(), Origin + Forward * 150.f + FVector(0.f, 0.f, 30.f), FRotator::ZeroRotator, Params);
			UStaticMesh* LogMesh = SelvaBuild::GetLogMesh();
			const bool bModel = LogMesh && !SelvaBuild::IsBasicShape(LogMesh);
			FBox Box(ForceInit);
			if (Log)
			{
				Log->ForEachComponent<UStaticMeshComponent>(false, [&](UStaticMeshComponent* Component)
				{
					if (Component->IsVisible())
					{
						Box += Component->Bounds.GetBox();
					}
				});
			}
			const FVector Size = Box.IsValid ? Box.GetSize() : FVector::ZeroVector;
			Check(Log && Size.X > 120.f && Size.X < 160.f && Size.Y < 45.f && Size.Z < 45.f,
				FString::Printf(TEXT("bûche : %s, %.0f x %.0f x %.0f cm"), bModel ? *LogMesh->GetPathName() : TEXT("cylindre (modèle absent)"), Size.X, Size.Y, Size.Z));
			Check(bModel && LogMesh->GetPathName().Contains(TEXT("Free_4k_Wood_Log_Scan")), TEXT("bûche : modèle « Free 4k Wood Log Scan » chargé"));
			if (Log) { Log->Destroy(); }
		}

		UE_LOG(LogSelva, Log, TEXT("[CoupeTest] Résultat : %d OK, %d ECHEC"), Passed, Failed);
	}
}

namespace SelvaFoliageTests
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
		if (Parts[0] == TEXT("coupetest"))
		{
			RunSuite(C);
			return true;
		}
		if (Parts[0] == TEXT("coupe") && Parts.Num() > 1 && Parts[1] == TEXT("report"))
		{
			if (USelvaFoliageSubsystem* Foliage = USelvaFoliageSubsystem::Get(C))
			{
				TArray<UInstancedStaticMeshComponent*> Indexed;
				Foliage->GetIndexed(Indexed);
				int32 Instances = 0;
				for (const UInstancedStaticMeshComponent* Component : Indexed)
				{
					Instances += Component->GetInstanceCount();
					UE_LOG(LogSelva, Log, TEXT("[Coupe] %s / %s : %s, %d instances"), *GetNameSafe(Component->GetOwner()), *Component->GetName(),
						*USelvaFoliageSubsystem::GetKindName(Foliage->GetKind(Component)), Component->GetInstanceCount());
				}
				UE_LOG(LogSelva, Log, TEXT("[Coupe] %d composants coupables, %d plantes, %d coupées"), Indexed.Num(), Instances, Foliage->GetCutCount());
			}
			return true;
		}
		return false;
#endif
	}
}
