// Selva - test du lot 9 (première nuit et base attaquée) : Selva mutanttest 9 (~80 s).
//
// Première nuit, lancée à la main avec des délais courts, autour d'un feu de camp fictif posé devant l'hôte :
//   - le camp observé est le feu ; un groupe de silhouettes (des Enracinés, humains silencieux, pas des
//     mutants) apparaît et vient se tenir à ~28 m ;
//   - pendant 25 s : aucune ne frappe, l'hôte n'est pas blessé, le directeur reste au calme, des sons jouent ;
//   - l'hôte s'approche à 9 m de l'une d'elles : son groupe recule ;
//   - l'aube (forcée) : elles partent et disparaissent, en laissant des objets près du feu (pas de couchage
//     dans le test) et en déplaçant un bâton posé près du feu.
// Base attaquée : un mur terminé entre l'hôte et un Greffé (forêt qui a appris les bases) : le Greffé
// frappe le mur, qui perd des points de vie.

#include "SelvaMutantTestLots.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaBuildCatalog.h"
#include "SelvaBuildSite.h"
#include "SelvaCharacter.h"
#include "SelvaDownedComponent.h"
#include "SelvaEnemyAIController.h"
#include "SelvaEnemyArchetype.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaEnemyDirector.h"
#include "SelvaFirstNight.h"
#include "SelvaForestMemory.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaLightSubsystem.h"
#include "SelvaSquad.h"
#include "SelvaStructureState.h"
#include "SelvaSurvivalComponent.h"

namespace SelvaMutantTests
{
	namespace
	{
		struct FLot9
		{
			FVector Home = FVector::ZeroVector;
			FVector Fwd = FVector::ForwardVector;
			FVector Fire = FVector::ZeroVector;
			float Ground = 0.f;
			float HostHealth = 0.f;
			bool bStruck = false;
			float NearestWatcher = 1.e9f;
			TWeakObjectPtr<ASelvaEnemyCharacter> Approached;
			TWeakObjectPtr<ASelvaBuildSite> Wall;
			TWeakObjectPtr<ASelvaEnemyCharacter> Enemy;
			float WallMax = 0.f;
		};

		void Heal9(ASelvaCharacter* H)
		{
			if (USelvaDownedComponent* Downed = H->FindComponentByClass<USelvaDownedComponent>())
			{
				Downed->SetStanding(TEXT("test"));
			}
			H->GetSurvival()->Heal(1000.f);
		}

		USelvaSquad* SquadOf(const ASelvaEnemyCharacter* E)
		{
			const ASelvaEnemyAIController* AI = E ? Cast<ASelvaEnemyAIController>(E->GetController()) : nullptr;
			return AI ? AI->GetSquad() : nullptr;
		}

		/** Le mur coupe-t-il la ligne entre le point de départ et l'hôte ? */
		bool WallBlocks(UWorld* W, const ASelvaBuildSite* Wall, const FVector& From, const FVector& To)
		{
			FCollisionObjectQueryParams Objects;
			Objects.AddObjectTypesToQuery(ECC_WorldStatic);
			Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
			FHitResult Hit;
			return Wall && W->LineTraceSingleByObjectType(Hit, From, To, Objects, FCollisionQueryParams(SCENE_QUERY_STAT(SelvaTest9Wall), false))
				&& Hit.GetActor() == Wall;
		}
	}

	void StartLot9(ASelvaCharacter* Caller)
	{
		TSharedRef<FRun> R = MakeShared<FRun>(Caller, TEXT("9"));
		UWorld* W = Caller->GetWorld();
		TSharedRef<FLot9> S = MakeShared<FLot9>();
		auto G = [S](const FVector& V) { return FVector(V.X, V.Y, S->Ground); };

		// --- Première nuit -------------------------------------------------------------------
		R->At(0.5f, [R, S, W, G]()
		{
			KillAllEnemies(W);
			ASelvaCharacter* H = R->Host();
			Heal9(H);
			S->Home = H->GetActorLocation();
			S->Fwd = H->GetActorForwardVector().GetSafeNormal2D();
			S->Ground = S->Home.Z - H->GetSimpleCollisionHalfHeight();
			S->Fire = G(S->Home + S->Fwd * 300.f);
			S->HostHealth = H->GetSurvival()->GetHealth();
			if (USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(W))
			{
				Lights->AddTestFire(S->Fire, USelvaLightSubsystem::CampfireRefugeRadius);
			}
			USelvaFirstNight* FN = USelvaFirstNight::Get(W);
			R->Check(FN != nullptr, TEXT("sous-système de la première nuit présent"));
			if (FN)
			{
				USelvaFirstNight::bFastForTest = true;
				FN->ForceStart();
			}
		});
		R->At(2.f, [R, S, W]()
		{
			const USelvaFirstNight* FN = USelvaFirstNight::Get(W);
			R->Check(FN && FN->GetStage() == ESelvaFirstNightStage::Watching, TEXT("la première nuit commence"));
			R->Check(FN && FN->IsFocusOnFire() && FVector::Dist2D(FN->GetFocus(), S->Fire) < 150.f, TEXT("le camp observé est le feu de camp"));
		});
		R->At(5.f, [R, W]()
		{
			const USelvaFirstNight* FN = USelvaFirstNight::Get(W);
			TArray<ASelvaEnemyCharacter*> Watchers;
			if (FN)
			{
				FN->GetWatchers(Watchers);
			}
			bool bAllWatchOnly = Watchers.Num() > 0;
			for (const ASelvaEnemyCharacter* E : Watchers)
			{
				const USelvaSquad* Squad = SquadOf(E);
				bAllWatchOnly &= Squad && Squad->IsWatchOnly();
			}
			R->Check(Watchers.Num() >= 2 && bAllWatchOnly, FString::Printf(TEXT("un groupe de silhouettes est apparu (%d)"), Watchers.Num()));
			bool bAllEnracines = Watchers.Num() > 0;
			for (const ASelvaEnemyCharacter* E : Watchers)
			{
				const USelvaEnemyArchetype* A = E->GetArchetype();
				bAllEnracines &= A && A->BuiltInId == TEXT("enracine") && A->bSilent;
			}
			R->Check(bAllEnracines, TEXT("les silhouettes sont des Enracinés silencieux, pas des mutants"));
			R->Check(USelvaFirstNight::IsHoldingDirector(W), TEXT("le directeur ne lance pas d'attaque pendant la première nuit"));
		});
		for (float Poll = 5.5f; Poll < 30.f; Poll += 0.5f)
		{
			R->At(Poll, [S, W]()
			{
				const USelvaFirstNight* FN = USelvaFirstNight::Get(W);
				TArray<ASelvaEnemyCharacter*> Watchers;
				if (FN)
				{
					FN->GetWatchers(Watchers);
				}
				for (const ASelvaEnemyCharacter* E : Watchers)
				{
					S->bStruck |= E->GetStateTag() == TAG_SelvaAI_State_Strike;
					S->NearestWatcher = FMath::Min(S->NearestWatcher, float(FVector::Dist2D(E->GetActorLocation(), S->Fire)));
				}
			});
		}
		R->At(30.f, [R, S, W]()
		{
			const USelvaFirstNight* FN = USelvaFirstNight::Get(W);
			TArray<ASelvaEnemyCharacter*> Watchers;
			if (FN)
			{
				FN->GetWatchers(Watchers);
			}
			R->Check(!S->bStruck, TEXT("aucune silhouette ne frappe"));
			R->Check(R->Host()->GetSurvival()->GetHealth() >= S->HostHealth - 0.5f, TEXT("l'hôte n'est pas blessé"));
			R->Check(S->NearestWatcher > USelvaSquad::WatchTooClose, FString::Printf(TEXT("elles restent à distance (la plus proche du feu : %.0f m)"), S->NearestWatcher / 100.f));
			int32 InPlace = 0;
			for (const ASelvaEnemyCharacter* E : Watchers)
			{
				const float D = FVector::Dist2D(E->GetActorLocation(), S->Fire);
				InPlace += (D > 2000.f && D < 3800.f) ? 1 : 0;
			}
			R->Check(Watchers.Num() > 0 && InPlace == Watchers.Num(), FString::Printf(TEXT("elles se tiennent à 20-38 m du camp (%d/%d)"), InPlace, Watchers.Num()));
			const USelvaEnemyDirector* Director = USelvaEnemyDirector::Get(W);
			R->Check(Director && Director->GetPhase() == ESelvaTensionPhase::Calm, TEXT("la tension reste au calme"));
			R->Check(FN && FN->GetSoundsPlayed() >= 2, FString::Printf(TEXT("bruits de nuit joués (%d)"), FN ? FN->GetSoundsPlayed() : 0));
			// L'hôte va vers l'une d'elles, à 9 m.
			if (Watchers.Num() > 0)
			{
				ASelvaEnemyCharacter* Target = Watchers[0];
				S->Approached = Target;
				const FVector Dir = (Target->GetActorLocation() - S->Fire).GetSafeNormal2D();
				const FVector Spot = Target->GetActorLocation() - Dir * 900.f;
				R->Host()->SetActorLocation(FVector(Spot.X, Spot.Y, Target->GetActorLocation().Z + 20.f), false, nullptr, ETeleportType::TeleportPhysics);
			}
		});
		R->At(37.f, [R, S]()
		{
			const USelvaSquad* Squad = SquadOf(S->Approached.Get());
			R->Check(Squad && Squad->GetWatchRetreats() >= 1, TEXT("un joueur qui s'approche les fait reculer"));
			R->Host()->SetActorLocation(S->Home, false, nullptr, ETeleportType::TeleportPhysics);
		});
		R->At(38.f, [S, W]()
		{
			// Un bâton laissé près du feu : un Enraciné le déplacera en partant.
			if (ASelvaItemPickup* Stick = ASelvaItemPickup::SpawnPickup(W, SelvaItems::Ids::Stick, 1, S->Fire + FVector(300.f, 0.f, 100.f), 0.f))
			{
				Stick->Tags.Add(TEXT("SelvaDebug"));
			}
			if (USelvaFirstNight* FN = USelvaFirstNight::Get(W))
			{
				FN->ForceLeave(TEXT("aube du test"));
			}
		});
		R->At(47.f, [R, S, W]()
		{
			const USelvaFirstNight* FN = USelvaFirstNight::Get(W);
			TArray<ASelvaEnemyCharacter*> Watchers;
			if (FN)
			{
				FN->GetWatchers(Watchers);
			}
			R->Check(FN && FN->GetStage() == ESelvaFirstNightStage::Done && Watchers.Num() == 0, TEXT("à l'aube, les silhouettes partent"));
			R->Check(!USelvaFirstNight::IsHoldingDirector(W), TEXT("après la première nuit, le directeur reprend la main"));
			int32 GiftsNearFire = 0;
			for (TActorIterator<ASelvaItemPickup> It(W); It; ++It)
			{
				if (It->ActorHasTag(USelvaFirstNight::GiftTag))
				{
					GiftsNearFire += FVector::Dist2D(It->GetActorLocation(), S->Fire) < 400.f ? 1 : 0;
					It->Destroy();
				}
				else if (It->ActorHasTag(TEXT("SelvaDebug")))
				{
					It->Destroy();
				}
			}
			R->Check(FN && FN->GetGiftsLeft() >= 1 && GiftsNearFire >= 1,
				FString::Printf(TEXT("à l'aube, de petits objets sont laissés près du feu (%d)"), GiftsNearFire));
			R->Check(FN && FN->HasMovedObject(), TEXT("à l'aube, un objet du camp a été déplacé"));
		});

		// --- Base attaquée -------------------------------------------------------------------
		auto SpawnWall = [S, W, G](float Yaw)
		{
			if (S->Wall.IsValid())
			{
				S->Wall->Destroy();
			}
			USelvaStructureRecipe* Recipe = SelvaBuild::Find(TEXT("Mur"));
			ASelvaBuildSite* Wall = Recipe ? ASelvaBuildSite::SpawnSite(W, Recipe, G(S->Home + S->Fwd * 500.f), Yaw, nullptr) : nullptr;
			if (Wall)
			{
				Wall->Tags.Add(TEXT("SelvaDebug"));
				Wall->DebugDeposit(-1);
			}
			S->Wall = Wall;
		};
		auto Line = [S](float Up) { return TPair<FVector, FVector>(S->Home + S->Fwd * 900.f + FVector(0.f, 0.f, Up), S->Home + FVector(0.f, 0.f, Up)); };
		R->At(48.f, [R, S, W, SpawnWall, Line]()
		{
			KillAllEnemies(W);
			if (USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(W))
			{
				Lights->ClearTestFires();
			}
			if (USelvaForestMemory* Memory = USelvaForestMemory::Get(W))
			{
				Memory->SetCounter(ESelvaForestTactic::Base, 3.f);
			}
			// Un mur en travers, à 5 m devant l'hôte (on essaie les deux orientations).
			SpawnWall(S->Fwd.Rotation().Yaw);
			const TPair<FVector, FVector> L = Line(30.f);
			if (!WallBlocks(W, S->Wall.Get(), L.Key, L.Value))
			{
				SpawnWall(S->Fwd.Rotation().Yaw + 90.f);
			}
			R->Check(S->Wall.IsValid() && S->Wall->IsComplete(), TEXT("mur terminé posé devant l'hôte"));
		});
		R->At(50.f, [R, S, W, Line]()
		{
			const TPair<FVector, FVector> L = Line(30.f);
			R->Check(WallBlocks(W, S->Wall.Get(), L.Key, L.Value), TEXT("le mur barre la route entre le mutant et l'hôte"));
			if (const ASelvaBuildSite* Wall = S->Wall.Get())
			{
				S->WallMax = Wall->GetState() ? Wall->GetState()->GetHealth() : 0.f;
			}
			S->Enemy = SpawnOne(W, S->Home, TEXT("greffe"), 900.f, 1000.f);
			if (ASelvaEnemyCharacter* E = S->Enemy.Get())
			{
				E->SetActorLocationAndRotation(FVector(S->Home.X, S->Home.Y, S->Ground + E->GetSimpleCollisionHalfHeight() + 5.f) + S->Fwd * 750.f,
					(-S->Fwd).Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			}
			R->Check(S->Enemy.IsValid(), TEXT("Greffé posé derrière le mur"));
		});
		for (float Poll = 50.5f; Poll < 76.f; Poll += 2.f)
		{
			R->At(Poll, [R, S]()
			{
				Heal9(R->Host());
				ASelvaEnemyCharacter* E = S->Enemy.Get();
				if (ASelvaEnemyAIController* AI = E ? Cast<ASelvaEnemyAIController>(E->GetController()) : nullptr)
				{
					AI->ReceiveAlert(R->Host(), R->Host()->GetActorLocation());
				}
			});
		}
		R->At(76.f, [R, S]()
		{
			const ASelvaBuildSite* Wall = S->Wall.Get();
			const float Health = (Wall && !Wall->IsRemoved() && Wall->GetState()) ? Wall->GetState()->GetHealth() : 0.f;
			R->Check(!Wall || Wall->IsRemoved() || Health < S->WallMax - 0.5f,
				FString::Printf(TEXT("base apprise : le Greffé frappe le mur (%.0f / %.0f PV)"), Health, S->WallMax));
		});

		R->OnEnd = [R, S, W]()
		{
			USelvaFirstNight::bFastForTest = false;
			if (USelvaFirstNight* FN = USelvaFirstNight::Get(W))
			{
				FN->Reset();
			}
			if (USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(W))
			{
				Lights->ClearTestFires();
			}
			if (USelvaForestMemory* Memory = USelvaForestMemory::Get(W))
			{
				Memory->Reset();
			}
			if (S->Wall.IsValid())
			{
				S->Wall->Destroy();
			}
			KillAllEnemies(W);
			Heal9(R->Host());
		};
		R->Start();
	}
}
