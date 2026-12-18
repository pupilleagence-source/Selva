// Selva - test du lot 8 (surface) : Selva mutanttest 8.
//
// Un seuil de grotte (la ligne du jour) posé à 8 m devant l'hôte ; les mutants apparaissent de l'autre
// côté, dans la « grotte », et connaissent l'hôte.
//   - palier 0 (10 h de jeu) : le Greffé s'arrête à la ligne ; palier 1 (16 h) : il sort.
//   - palier 1 : le Couronné (palier 2) reste dedans malgré les voix ; palier 2 (26 h) : il sort.
//   - barricade : un Blindé l'enfonce ; un Greffé l'use une fois que la forêt a appris les bases.

#include "SelvaMutantTestLots.h"

#include "Engine/DamageEvents.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaCaveActors.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "SelvaCharacter.h"
#include "SelvaDownedComponent.h"
#include "SelvaEnemyAIController.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaForestMemory.h"
#include "SelvaSurvivalComponent.h"

namespace SelvaMutantTests
{
	namespace
	{
		struct FLot8
		{
			FVector Home = FVector::ZeroVector;
			FVector Fwd = FVector::ForwardVector;
			float Ground = 0.f;
			TWeakObjectPtr<ASelvaCaveThreshold> Threshold;
			TWeakObjectPtr<ASelvaBarricadeSocket> Barricade;
			TWeakObjectPtr<ASelvaEnemyCharacter> Enemy;
			bool bCrossed = false;
		};

		void Heal(ASelvaCharacter* H)
		{
			if (USelvaDownedComponent* Downed = H->FindComponentByClass<USelvaDownedComponent>())
			{
				Downed->SetStanding(TEXT("test"));
			}
			H->GetSurvival()->Heal(1000.f);
		}

		void SetHours(UWorld* World, ASelvaCaveThreshold* Threshold, float Hours)
		{
			ASelvaCaveThreshold::TestHoursOverride = Hours;
			if (Threshold)
			{
				Threshold->Refresh();
			}
		}
	}

	void StartLot8(ASelvaCharacter* Caller)
	{
		TSharedRef<FRun> R = MakeShared<FRun>(Caller, TEXT("8"));
		UWorld* W = Caller->GetWorld();
		TSharedRef<FLot8> S = MakeShared<FLot8>();
		auto G = [S](const FVector& V) { return FVector(V.X, V.Y, S->Ground); };
		// Côté grotte : au-delà du seuil (Fwd positif).
		auto InCave = [S](const AActor* A) { return A && S->Threshold.IsValid() && FVector::DotProduct(A->GetActorLocation() - S->Threshold->GetActorLocation(), S->Fwd) > 0.f; };
		auto SpawnInCave = [R, S, W, G](FName Type)
		{
			S->Enemy = SpawnOne(W, S->Home, Type, 1400.f, 1500.f);
			if (ASelvaEnemyCharacter* E = S->Enemy.Get())
			{
				E->SetActorLocationAndRotation(G(S->Home + S->Fwd * 1500.f) + FVector(0.f, 0.f, E->GetSimpleCollisionHalfHeight() + 5.f),
					(-S->Fwd).Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			}
			S->bCrossed = false;
			if (S->Threshold.IsValid())
			{
				S->Threshold->Refresh();
			}
		};
		auto Call = [R, S](bool bVoice)
		{
			// L'hôte appelle : alerte directe (Greffé) ou voix (Couronné, qui n'entend que les bruits).
			Heal(R->Host());
			if (ASelvaEnemyCharacter* E = S->Enemy.Get())
			{
				if (bVoice)
				{
					SelvaAI::ReportNoise(R->Host(), R->Host()->GetActorLocation(), 1.f, TAG_SelvaNoise_Voice, 3000.f);
				}
				else if (ASelvaEnemyAIController* AI = Cast<ASelvaEnemyAIController>(E->GetController()))
				{
					AI->ReceiveAlert(R->Host(), R->Host()->GetActorLocation());
				}
			}
		};
		auto Watch = [S, InCave]()
		{
			if (S->Enemy.IsValid() && !InCave(S->Enemy.Get()))
			{
				S->bCrossed = true;
			}
		};

		R->At(0.5f, [R, S, W]()
		{
			KillAllEnemies(W);
			ASelvaCharacter* H = R->Host();
			Heal(H);
			S->Home = H->GetActorLocation();
			S->Fwd = H->GetActorForwardVector().GetSafeNormal2D();
			S->Ground = S->Home.Z - H->GetSimpleCollisionHalfHeight();
			ASelvaCaveThreshold::TestHoursOverride = 14.9f;
			R->Check(ASelvaCaveThreshold::GetSurfaceTier(W) == 0, TEXT("14,9 h : palier 0"));
			ASelvaCaveThreshold::TestHoursOverride = 15.f;
			const int32 T1 = ASelvaCaveThreshold::GetSurfaceTier(W);
			ASelvaCaveThreshold::TestHoursOverride = 25.f;
			const int32 T2 = ASelvaCaveThreshold::GetSurfaceTier(W);
			ASelvaCaveThreshold::TestHoursOverride = 35.f;
			const int32 T3 = ASelvaCaveThreshold::GetSurfaceTier(W);
			ASelvaCaveThreshold::TestHoursOverride = 45.f;
			const int32 T4 = ASelvaCaveThreshold::GetSurfaceTier(W);
			R->Check(T1 == 1 && T2 == 2 && T3 == 3 && T4 == 4, TEXT("paliers à 15, 25, 35 et 45 h"));
			// Le seuil : 40 m de large, 6 m de haut, à 8 m devant l'hôte.
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			S->Threshold = W->SpawnActor<ASelvaCaveThreshold>(FVector(S->Home.X, S->Home.Y, S->Ground + 300.f) + S->Fwd * 800.f, S->Fwd.Rotation(), Params);
			if (S->Threshold.IsValid())
			{
				S->Threshold->SetActorScale3D(FVector(1.f, 10.f, 1.5f));
			}
			SetHours(W, S->Threshold.Get(), 10.f);
			R->Check(S->Threshold.IsValid() && !S->Threshold->IsLifted(), TEXT("seuil de grotte posé, 10 h de jeu : palier 0"));
		});
		// Palier 0 : le Greffé ne sort pas.
		R->At(1.f, [SpawnInCave]() { SpawnInCave(TEXT("greffe")); });
		for (float Poll = 1.2f; Poll < 9.f; Poll += 0.4f)
		{
			R->At(Poll, [Call, Watch, Poll]() { Watch(); if (FMath::Fmod(Poll, 2.f) < 0.4f) { Call(false); } });
		}
		R->At(9.f, [R, S, W, Call]()
		{
			R->Check(S->Enemy.IsValid() && !S->bCrossed, TEXT("palier 0 : le Greffé s'arrête à la ligne du jour"));
			SetHours(W, S->Threshold.Get(), 16.f);
			Call(false);
		});
		for (float Poll = 9.4f; Poll < 17.f; Poll += 0.4f)
		{
			R->At(Poll, [Call, Watch, Poll]() { Watch(); if (FMath::Fmod(Poll, 2.f) < 0.4f) { Call(false); } });
		}
		R->At(17.f, [R, S, W, SpawnInCave]()
		{
			R->Check(S->bCrossed, TEXT("palier 1 (16 h) : le Greffé sort"));
			KillAllEnemies(W);
			SpawnInCave(TEXT("couronne"));
		});
		// Palier 1 : le Couronné (palier 2) ne sort pas, même appelé à la voix.
		for (float Poll = 17.4f; Poll < 26.f; Poll += 0.4f)
		{
			R->At(Poll, [Call, Watch, Poll]() { Watch(); if (FMath::Fmod(Poll, 2.f) < 0.4f) { Call(true); } });
		}
		R->At(26.f, [R, S, W, Call]()
		{
			R->Check(S->Enemy.IsValid() && !S->bCrossed, TEXT("palier 1 : le Couronné reste dans la grotte"));
			SetHours(W, S->Threshold.Get(), 26.f);
			Call(true);
		});
		for (float Poll = 26.4f; Poll < 35.f; Poll += 0.4f)
		{
			R->At(Poll, [Call, Watch, Poll]() { Watch(); if (FMath::Fmod(Poll, 2.f) < 0.4f) { Call(true); } });
		}
		R->At(35.f, [R, S, W]()
		{
			R->Check(S->bCrossed, TEXT("palier 2 (26 h) : le Couronné sort"));
			KillAllEnemies(W);
			if (S->Threshold.IsValid())
			{
				S->Threshold->Destroy();
			}
			// Barricade à 5 m devant l'hôte, Blindé derrière.
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			S->Barricade = W->SpawnActor<ASelvaBarricadeSocket>(FVector(S->Home.X, S->Home.Y, S->Ground + 175.f) + S->Fwd * 500.f, S->Fwd.Rotation(), Params);
			if (S->Barricade.IsValid())
			{
				S->Barricade->SetBuilt(true);
			}
			R->Check(S->Barricade.IsValid() && S->Barricade->IsBuilt(), TEXT("barricade posée"));
			S->Enemy = SpawnOne(W, S->Home, TEXT("blinde"), 900.f, 1000.f);
			if (ASelvaEnemyCharacter* E = S->Enemy.Get())
			{
				E->SetActorLocationAndRotation(FVector(S->Home.X, S->Home.Y, S->Ground + E->GetSimpleCollisionHalfHeight() + 5.f) + S->Fwd * 800.f,
					(-S->Fwd).Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			}
		});
		for (float Poll = 35.5f; Poll < 52.f; Poll += 2.f)
		{
			R->At(Poll, [Call]() { Call(false); });
		}
		R->At(52.f, [R, S, W]()
		{
			R->Check(S->Barricade.IsValid() && !S->Barricade->IsBuilt(), TEXT("le Blindé enfonce la barricade"));
			KillAllEnemies(W);
			// Un Greffé seul ne s'y attaque que si la forêt a appris les bases.
			if (USelvaForestMemory* Memory = USelvaForestMemory::Get(W))
			{
				Memory->SetCounter(ESelvaForestTactic::Base, 3.f);
			}
			if (S->Barricade.IsValid())
			{
				S->Barricade->SetBuilt(true);
			}
			S->Enemy = SpawnOne(W, S->Home, TEXT("greffe"), 900.f, 1000.f);
			if (ASelvaEnemyCharacter* E = S->Enemy.Get())
			{
				E->SetActorLocationAndRotation(FVector(S->Home.X, S->Home.Y, S->Ground + E->GetSimpleCollisionHalfHeight() + 5.f) + S->Fwd * 800.f,
					(-S->Fwd).Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			}
		});
		for (float Poll = 52.5f; Poll < 62.f; Poll += 2.f)
		{
			R->At(Poll, [Call]() { Call(false); });
		}
		R->At(62.f, [R, S]()
		{
			const bool bWorn = S->Barricade.IsValid() && (!S->Barricade->IsBuilt() || S->Barricade->GetWear() < S->Barricade->MaxDurability);
			R->Check(bWorn, FString::Printf(TEXT("base apprise : le Greffé use la barricade (%.0f/%.0f)"),
				S->Barricade.IsValid() ? S->Barricade->GetWear() : -1.f, S->Barricade.IsValid() ? S->Barricade->MaxDurability : -1.f));
		});
		R->At(62.5f, [R, S, W]()
		{
			// Sauvegarde : l'usure revient au chargement ; une ancienne sauvegarde (sans usure) la rend neuve.
			KillAllEnemies(W);
			ASelvaBarricadeSocket* B = S->Barricade.Get();
			if (!B)
			{
				R->Check(false, TEXT("sauvegarde de l'usure : pas de barricade"));
				return;
			}
			if (!B->IsBuilt())
			{
				B->SetBuilt(true);
			}
			B->ApplyWear(37.f, nullptr);
			const float Worn = B->GetWear();
			TArray<uint8> Bytes;
			FMemoryWriter Writer(Bytes);
			B->SerializeForSave(Writer);
			B->SetBuilt(false);
			B->SetBuilt(true);
			const bool bFreshBefore = FMath::IsNearlyEqual(B->GetWear(), B->MaxDurability);
			FMemoryReader Reader(Bytes);
			B->SerializeForSave(Reader);
			R->Check(bFreshBefore && B->IsBuilt() && FMath::IsNearlyEqual(B->GetWear(), Worn),
				FString::Printf(TEXT("sauvegarde : la barricade rechargée garde son usure (%.0f/%.0f)"), B->GetWear(), B->MaxDurability));
			TArray<uint8> Old;
			FMemoryWriter OldWriter(Old);
			bool bBuilt = true, bLogs = false;
			OldWriter << bBuilt << bLogs;
			FMemoryReader OldReader(Old);
			B->SerializeForSave(OldReader);
			R->Check(B->IsBuilt() && FMath::IsNearlyEqual(B->GetWear(), B->MaxDurability), TEXT("ancienne sauvegarde sans usure : barricade neuve"));
		});
		R->OnEnd = [R, S, W]()
		{
			ASelvaCaveThreshold::TestHoursOverride = -1.f;
			KillAllEnemies(W);
			if (S->Threshold.IsValid())
			{
				S->Threshold->Destroy();
			}
			if (S->Barricade.IsValid())
			{
				S->Barricade->Destroy();
			}
			if (USelvaForestMemory* Memory = USelvaForestMemory::Get(W))
			{
				Memory->Reset();
			}
			Heal(R->Host());
		};
		R->Start();
	}
}
