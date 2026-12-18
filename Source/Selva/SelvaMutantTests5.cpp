// Selva - test du lot 5 (mémoire de la forêt) : Selva mutanttest 5.
//
// 3 Greffés en groupe, phase de pic tenue. Trois feux successifs aux pieds de l'hôte, vus par les
// mutants : au troisième, la forêt apprend (feu 1) et le groupe attend dans le noir que le feu
// meure, sans frapper ; feu éteint, il attaque. Puis feu 2 (un mutant étouffe le feu), fumée (rien
// appris), et la règle « un rechargement fait gagner au plus une réponse ».

#include "SelvaMutantTestLots.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaCharacter.h"
#include "SelvaDownedComponent.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaEnemyDirector.h"
#include "SelvaForestMemory.h"
#include "SelvaLightSubsystem.h"
#include "SelvaSurvivalComponent.h"

namespace SelvaMutantTests
{
	void StartLot5(ASelvaCharacter* Caller)
	{
		TSharedRef<FRun> R = MakeShared<FRun>(Caller, TEXT("5"));
		UWorld* W = Caller->GetWorld();
		struct FState { FVector Fire; float Health = 0.f; int32 Strikes = 0; };
		TSharedRef<FState> S = MakeShared<FState>();
		const float FireRadius = 600.f;

		auto Memory = [W]() { return USelvaForestMemory::Get(W); };
		auto Lights = [W]() { return USelvaLightSubsystem::Get(W); };
		auto Enemies = [W]()
		{
			TArray<ASelvaEnemyCharacter*> Out;
			for (TActorIterator<ASelvaEnemyCharacter> It(W); It; ++It)
			{
				if (!It->IsDead())
				{
					Out.Add(*It);
				}
			}
			return Out;
		};
		auto PlaceFire = [R, S, Lights, FireRadius](int32 Index)
		{
			// Chaque feu un peu décalé (un autre feu pour la mémoire), l'hôte toujours dans la lueur.
			const FVector Offset(FMath::Cos(Index * 1.3f) * 150.f, FMath::Sin(Index * 1.3f) * 150.f, 0.f);
			S->Fire = R->Host()->GetActorLocation() + Offset;
			Lights()->ClearTestFires();
			Lights()->AddTestFire(S->Fire, FireRadius, 0.f);
			if (USelvaDownedComponent* Downed = R->Host()->FindComponentByClass<USelvaDownedComponent>())
			{
				Downed->SetStanding(TEXT("test")); // le premier groupe a pu le mettre à terre
			}
			R->Host()->GetSurvival()->Heal(1000.f);
		};

		R->At(0.5f, [R, W, Memory, PlaceFire]()
		{
			KillAllEnemies(W);
			Memory()->Reset();
			if (USelvaEnemyDirector* Director = USelvaEnemyDirector::Get(W))
			{
				Director->ForcePhase(ESelvaTensionPhase::Peak, true);
			}
			PlaceFire(0);
			const int32 N = ASelvaEnemyCharacter::SpawnGroup(W, R->Host()->GetActorLocation(), 3, nullptr, 1300.f, 1600.f);
			R->Check(N == 3, TEXT("3 Greffés en groupe à 13-16 m, pic tenu, feu n°1 aux pieds de l'hôte"));
		});
		R->At(8.f, [R, Memory, PlaceFire]()
		{
			R->Check(Memory()->GetCounter(ESelvaForestTactic::Fire) >= 1.f, FString::Printf(TEXT("feu n°1 vu (compteur %.0f)"), Memory()->GetCounter(ESelvaForestTactic::Fire)));
			R->Check(Memory()->GetResponseLevel(ESelvaForestTactic::Fire) == 0, TEXT("un feu ne suffit pas"));
			PlaceFire(1);
		});
		R->At(15.f, [R, Memory, PlaceFire]()
		{
			R->Check(Memory()->GetCounter(ESelvaForestTactic::Fire) >= 2.f, FString::Printf(TEXT("feu n°2 vu (compteur %.0f)"), Memory()->GetCounter(ESelvaForestTactic::Fire)));
			PlaceFire(2);
		});
		R->At(22.f, [R, S, Memory]()
		{
			R->Check(Memory()->GetResponseLevel(ESelvaForestTactic::Fire) >= 1, FString::Printf(TEXT("feu n°3 vu : la forêt apprend, réponse 1 (compteur %.0f)"), Memory()->GetCounter(ESelvaForestTactic::Fire)));
			S->Health = R->Host()->GetSurvival()->GetHealth();
		});
		R->At(30.f, [R, S, Enemies, FireRadius]()
		{
			int32 Waiting = 0;
			for (ASelvaEnemyCharacter* E : Enemies())
			{
				const float D = FVector::Dist2D(E->GetActorLocation(), S->Fire);
				if (E->GetStateTag() == TAG_SelvaAI_State_Stalk && D > FireRadius)
				{
					++Waiting;
				}
			}
			R->Check(Waiting >= 2, FString::Printf(TEXT("le groupe attend dans le noir, hors de la lueur (%d sur %d)"), Waiting, Enemies().Num()));
			R->Check(R->Host()->GetSurvival()->GetHealth() >= S->Health, TEXT("aucun coup pendant l'attente"));
		});
		R->At(30.5f, [R, S, Lights]()
		{
			Lights()->ClearTestFires(); // le feu meurt
			S->Health = R->Host()->GetSurvival()->GetHealth();
			R->Note(TEXT("le feu s'éteint"));
		});
		R->At(42.f, [R, S, Enemies]()
		{
			float Nearest = TNumericLimits<float>::Max();
			for (ASelvaEnemyCharacter* E : Enemies())
			{
				Nearest = FMath::Min(Nearest, FVector::Dist2D(E->GetActorLocation(), R->Host()->GetActorLocation()));
			}
			const bool bHit = R->Host()->GetSurvival()->GetHealth() < S->Health || R->Host()->GetSurvival()->IsDead();
			R->Check(bHit || Nearest < 250.f, FString::Printf(TEXT("feu éteint : ils attaquent (plus proche à %.1f m)"), Nearest / 100.f));
		});
		// Feu 2 : un mutant jette des mottes de terre et étouffe le feu.
		R->At(43.f, [R, W, Memory, PlaceFire]()
		{
			KillAllEnemies(W);
			Memory()->SetCounter(ESelvaForestTactic::Fire, 7.f);
			PlaceFire(3);
			const int32 N = ASelvaEnemyCharacter::SpawnGroup(W, R->Host()->GetActorLocation(), 3, nullptr, 1300.f, 1600.f);
			R->Check(N == 3 && Memory()->GetResponseLevel(ESelvaForestTactic::Fire) == 2, TEXT("feu 2 débloqué, nouveau groupe"));
		});
		R->At(62.f, [R, S, Lights]()
		{
			FVector Fire;
			float Radius = 0.f;
			R->Check(!Lights()->FindFireRefuge(S->Fire, 0.f, Fire, Radius), TEXT("feu 2 : un mutant a étouffé le feu à coups de mottes"));
		});
		// Fumée épaisse : rien n'est appris.
		R->At(63.f, [R, W, Memory, Enemies]()
		{
			TArray<ASelvaEnemyCharacter*> All = Enemies();
			ASelvaEnemyCharacter* Witness = All.Num() > 0 ? All[0] : nullptr;
			const FVector Where = R->Host()->GetActorLocation();
			Memory()->AddSmokeZone(Where, 800.f, 5.f);
			const float Before = Memory()->GetCounter(ESelvaForestTactic::Ranged);
			const bool bLearnt = Memory()->RecordWitnessed(ESelvaForestTactic::Ranged, Witness, Where, TEXT("test-fumee"));
			R->Check(Witness && !bLearnt && Memory()->GetCounter(ESelvaForestTactic::Ranged) == Before, TEXT("dans la fumée : rien appris"));
			R->Check(!Memory()->RecordWitnessed(ESelvaForestTactic::Ranged, nullptr, Where + FVector(5000.f, 0.f, 0.f), TEXT("test-sans-temoin")),
				TEXT("sans témoin : rien appris"));
			// Rechargement : au plus une réponse de plus que la partie chargée.
			Memory()->SetCounter(ESelvaForestTactic::Fire, 12.f);
			TArray<int32> Saved;
			Saved.Init(0, int32(ESelvaForestTactic::Count));
			Memory()->OnGameLoaded(Saved);
			R->Check(Memory()->GetResponseLevel(ESelvaForestTactic::Fire) == 1, TEXT("rechargement : la réponse 3 retombe à 1 (sauvegarde à 0)"));
			R->Check(Memory()->GetLevelsSnapshot().Num() == int32(ESelvaForestTactic::Count), TEXT("niveaux gardés dans la sauvegarde de partie"));
		});
		R->OnEnd = [R, W, Memory, Lights]()
		{
			KillAllEnemies(W);
			Lights()->ClearTestFires();
			Memory()->Reset();
			if (USelvaEnemyDirector* Director = USelvaEnemyDirector::Get(W))
			{
				Director->ForcePhase(ESelvaTensionPhase::Calm, false);
			}
		};
		R->Start();
	}
}
