// Selva - commandes console de test de l'IA (hors build final).
//
//   Selva.AI.Spawn [N=3] [type] [DistMin=1500] [DistMax=2500] : N mutants groupés autour de l'hôte
//                                                       (type : greffe, veilleur, souriant ; Greffé par défaut)
//   Selva.AI.Kill                                       : tue tous les ennemis
//   Selva.AI.Freeze [0|1]                               : fige ou relance toutes les IA
//   Selva.AI.Debug [0|1]                                : état, cible et guidage au-dessus des têtes
//   Selva.AI.Fire [Rayon=450]                           : feu de camp fictif (refuge) aux pieds de l'hôte ; 0 = les retire
//   Selva.AI.MarkAll [0|1]                              : tous les joueurs sont marqués par les Souriants
//   Selva.AI.Light off|lamp|torch [all]                 : lampe ou torche du joueur hôte (all : de tous les joueurs)
// Elles agissent sur le monde de l'hôte, quelle que soit la fenêtre (hôte ou invité en PIE).

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Selva.h"
#include "SelvaEnemyAIController.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaEnemyArchetype.h"
#include "SelvaHealthComponent.h"
#include "SelvaLightSubsystem.h"
#include "SelvaPlayerLightComponent.h"
#include "SelvaWatchSubsystem.h"
#include "SelvaEnemyDirector.h"
#include "SelvaForestMemory.h"
#include "SelvaDownedComponent.h"
#include "SelvaCaptureSubsystem.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaCharacter.h"

namespace
{
	UWorld* FindHostWorld()
	{
		if (!GEngine)
		{
			return nullptr;
		}
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (World && (Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game)
				&& World->GetNetMode() != NM_Client)
			{
				return World;
			}
		}
		return nullptr;
	}

	APawn* FindHostPawn(UWorld* World)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (It->Get() && It->Get()->IsLocalController() && It->Get()->GetPawn())
			{
				return It->Get()->GetPawn();
			}
		}
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (It->Get() && It->Get()->GetPawn())
			{
				return It->Get()->GetPawn();
			}
		}
		return nullptr;
	}

	bool ParseToggle(const TArray<FString>& Args, bool bCurrent)
	{
		return Args.Num() > 0 ? FCString::Atoi(*Args[0]) != 0 : !bCurrent;
	}

	FAutoConsoleCommand SpawnCmd(TEXT("Selva.AI.Spawn"), TEXT("Selva.AI.Spawn [N=3] [DistMin=1500] [DistMax=2500] : Greffés groupés autour de l'hôte"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			UWorld* World = FindHostWorld();
			APawn* Host = World ? FindHostPawn(World) : nullptr;
			if (!Host)
			{
				UE_LOG(LogSelva, Warning, TEXT("[IA] Selva.AI.Spawn : aucune partie hôte en cours"));
				return;
			}
			TArray<FString> Rest = Args;
			const int32 Count = Rest.Num() > 0 ? FMath::Clamp(FCString::Atoi(*Rest[0]), 1, 12) : 3;
			if (Rest.Num() > 0)
			{
				Rest.RemoveAt(0);
			}
			USelvaEnemyArchetype* Archetype = nullptr;
			if (Rest.Num() > 0 && !Rest[0].IsNumeric())
			{
				Archetype = USelvaEnemyArchetype::GetBuiltIn(FName(*Rest[0]));
				if (!Archetype)
				{
					UE_LOG(LogSelva, Warning, TEXT("[IA] Type inconnu : %s (greffe, veilleur, souriant)"), *Rest[0]);
					return;
				}
				Rest.RemoveAt(0);
			}
			const float MinDist = Rest.Num() > 0 ? FCString::Atof(*Rest[0]) : 1500.f;
			const float MaxDist = Rest.Num() > 1 ? FCString::Atof(*Rest[1]) : FMath::Max(MinDist + 200.f, 2500.f);
			ASelvaEnemyCharacter::SpawnGroup(World, Host->GetActorLocation(), Count, Archetype, MinDist, MaxDist);
		}));

	FAutoConsoleCommand KillCmd(TEXT("Selva.AI.Kill"), TEXT("Selva.AI.Kill : tue tous les ennemis"),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			if (UWorld* World = FindHostWorld())
			{
				for (TActorIterator<ASelvaEnemyCharacter> It(World); It; ++It)
				{
					It->GetHealth()->Kill();
				}
			}
		}));

	FAutoConsoleCommand FreezeCmd(TEXT("Selva.AI.Freeze"), TEXT("Selva.AI.Freeze [0|1] : fige ou relance les IA"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			ASelvaEnemyAIController::bFrozen = ParseToggle(Args, ASelvaEnemyAIController::bFrozen);
			UE_LOG(LogSelva, Log, TEXT("[IA] Figées : %d"), ASelvaEnemyAIController::bFrozen ? 1 : 0);
		}));

	FAutoConsoleCommand FireCmd(TEXT("Selva.AI.Fire"), TEXT("Selva.AI.Fire [Rayon=450] : feu de camp fictif aux pieds de l'hôte (0 = retire)"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			UWorld* World = FindHostWorld();
			APawn* Host = World ? FindHostPawn(World) : nullptr;
			USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(World);
			if (!Host || !Lights)
			{
				return;
			}
			const float Radius = Args.Num() > 0 ? FCString::Atof(*Args[0]) : USelvaLightSubsystem::CampfireRefugeRadius;
			if (Radius <= 0.f)
			{
				Lights->ClearTestFires();
				return;
			}
			Lights->AddTestFire(Host->GetActorLocation(), Radius);
			UE_LOG(LogSelva, Log, TEXT("[IA] Feu de test (%.0f cm) à %s"), Radius, *Host->GetActorLocation().ToCompactString());
		}));

	FAutoConsoleCommand MarkAllCmd(TEXT("Selva.AI.MarkAll"), TEXT("Selva.AI.MarkAll [0|1] : tous les joueurs marqués par les Souriants"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			USelvaWatchSubsystem::bMarkAllForTest = ParseToggle(Args, USelvaWatchSubsystem::bMarkAllForTest);
			UE_LOG(LogSelva, Log, TEXT("[IA] Tous marqués : %d"), USelvaWatchSubsystem::bMarkAllForTest ? 1 : 0);
		}));

	FAutoConsoleCommand LightCmd(TEXT("Selva.AI.Light"), TEXT("Selva.AI.Light off|lamp|torch [all] : lampe ou torche du joueur hôte (ou de tous)"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			UWorld* World = FindHostWorld();
			if (!World || Args.Num() == 0)
			{
				return;
			}
			const ESelvaPlayerLightMode Mode = Args[0] == TEXT("lamp") ? ESelvaPlayerLightMode::Flashlight
				: Args[0] == TEXT("torch") ? ESelvaPlayerLightMode::Torch : ESelvaPlayerLightMode::Off;
			const bool bAll = Args.Num() > 1 && Args[1] == TEXT("all");
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
			{
				APawn* Pawn = It->Get() ? It->Get()->GetPawn() : nullptr;
				if (!Pawn || (!bAll && Pawn != FindHostPawn(World)))
				{
					continue;
				}
				if (USelvaPlayerLightComponent* Light = Pawn->FindComponentByClass<USelvaPlayerLightComponent>())
				{
					Light->RequestMode(Mode);
				}
			}
		}));

	// --- Lot 3 : directeur et groupes -----------------------------------------------------
	FAutoConsoleCommand DirectorCmd(TEXT("Selva.AI.Director"), TEXT("Selva.AI.Director [0|1] [fast] : apparitions automatiques du directeur, forcées partout (1) ou coupées partout, île comprise (0) ; fast = cycle 4 fois plus court"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			// 1 : partout ; 0 : nulle part, même sur les cartes de partie normale (Selva.AI.DirectorCartes).
			const bool bOn = ParseToggle(Args, USelvaEnemyDirector::bAutoSpawn && !USelvaEnemyDirector::bAutoSpawnOff);
			USelvaEnemyDirector::bAutoSpawn = bOn;
			USelvaEnemyDirector::bAutoSpawnOff = !bOn;
			USelvaEnemyDirector::bFastCycle = Args.Contains(TEXT("fast"));
			UE_LOG(LogSelva, Log, TEXT("[Directeur] apparitions automatiques %d, cycle rapide %d"),
				USelvaEnemyDirector::bAutoSpawn ? 1 : 0, USelvaEnemyDirector::bFastCycle ? 1 : 0);
		}));

	FAutoConsoleCommand TensionCmd(TEXT("Selva.AI.Tension"), TEXT("Selva.AI.Tension calm|buildup|peak|relax [hold] : force la phase de tension (hold = la garde)"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			UWorld* World = FindHostWorld();
			USelvaEnemyDirector* Director = World ? USelvaEnemyDirector::Get(World) : nullptr;
			if (!Director || Args.Num() == 0)
			{
				return;
			}
			const ESelvaTensionPhase Phase = Args[0] == TEXT("buildup") ? ESelvaTensionPhase::BuildUp
				: Args[0] == TEXT("peak") ? ESelvaTensionPhase::Peak
				: Args[0] == TEXT("relax") ? ESelvaTensionPhase::Relax : ESelvaTensionPhase::Calm;
			Director->ForcePhase(Phase, Args.Num() > 1 && Args[1] == TEXT("hold"));
		}));

	FAutoConsoleCommand SquadsCmd(TEXT("Selva.AI.Squads"), TEXT("Selva.AI.Squads [roam|observe|encircle|attack|retreat] : état des groupes (ou force leur tactique)"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			UWorld* World = FindHostWorld();
			USelvaEnemyDirector* Director = World ? USelvaEnemyDirector::Get(World) : nullptr;
			if (!Director)
			{
				return;
			}
			if (Args.Num() > 0)
			{
				const ESelvaSquadTactic T = Args[0] == TEXT("observe") ? ESelvaSquadTactic::Observe
					: Args[0] == TEXT("encircle") ? ESelvaSquadTactic::Encircle
					: Args[0] == TEXT("attack") ? ESelvaSquadTactic::Attack
					: Args[0] == TEXT("retreat") ? ESelvaSquadTactic::Retreat : ESelvaSquadTactic::Roam;
				Director->ForceAllSquads(T);
			}
			Director->LogState();
		}));

	// --- Lot 5 : mémoire de la forêt ------------------------------------------------------
	FAutoConsoleCommand MemoryCmd(TEXT("Selva.AI.Memory"), TEXT("Selva.AI.Memory [show|reset|set <feu|pieges|tir|hauteur|base|voix> <N>|smoke <Rayon> <Durée>] : mémoire de la forêt"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			UWorld* World = FindHostWorld();
			USelvaForestMemory* Memory = World ? USelvaForestMemory::Get(World) : nullptr;
			if (!Memory)
			{
				return;
			}
			ESelvaForestTactic Tactic;
			if (Args.Num() > 0 && Args[0] == TEXT("reset"))
			{
				Memory->Reset();
			}
			else if (Args.Num() > 2 && Args[0] == TEXT("set") && USelvaForestMemory::ParseTactic(Args[1], Tactic))
			{
				Memory->SetCounter(Tactic, FCString::Atof(*Args[2]));
			}
			else if (Args.Num() > 0 && Args[0] == TEXT("smoke"))
			{
				if (const APawn* Host = FindHostPawn(World))
				{
					Memory->AddSmokeZone(Host->GetActorLocation(), Args.Num() > 1 ? FCString::Atof(*Args[1]) : 800.f, Args.Num() > 2 ? FCString::Atof(*Args[2]) : 60.f);
				}
			}
			Memory->LogState();
		}));

	// --- Lot 4 : à terre et capture ---------------------------------------------------------
	TArray<APawn*> PickPlayers(UWorld* World, const FString& Who)
	{
		TArray<APawn*> Out;
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APawn* Pawn = It->Get() ? It->Get()->GetPawn() : nullptr;
			const bool bHost = It->Get() && It->Get()->IsLocalController();
			if (Pawn && (Who == TEXT("all") || (Who == TEXT("host") && bHost) || (Who == TEXT("client") && !bHost)))
			{
				Out.Add(Pawn);
			}
		}
		return Out;
	}

	FAutoConsoleCommand CaptureCmd(TEXT("Selva.Capture.Test"), TEXT("Selva.Capture.Test down|die|help|helpoff|revive|free [host|client|all] | enable 0|1 | time Secondes : à terre, mort, capture"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			UWorld* World = FindHostWorld();
			if (!World || Args.Num() == 0)
			{
				return;
			}
			if (Args[0] == TEXT("enable"))
			{
				USelvaCaptureSubsystem::bEnabled = ParseToggle(TArray<FString>(Args.GetData() + 1, Args.Num() - 1), USelvaCaptureSubsystem::bEnabled);
				UE_LOG(LogSelva, Log, TEXT("[Capture] Capture en surface : %d"), USelvaCaptureSubsystem::bEnabled ? 1 : 0);
				return;
			}
			if (Args[0] == TEXT("time"))
			{
				USelvaDownedComponent::TestDownedTime = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 0.f;
				return;
			}
			for (APawn* Pawn : PickPlayers(World, Args.Num() > 1 ? Args[1] : FString(TEXT("host"))))
			{
				const ASelvaCharacter* Character = Cast<ASelvaCharacter>(Pawn);
				USelvaSurvivalComponent* Survival = Character ? Character->GetSurvival() : nullptr;
				USelvaDownedComponent* Downed = Pawn->FindComponentByClass<USelvaDownedComponent>();
				if (!Survival || !Downed)
				{
					continue;
				}
				if (Args[0] == TEXT("down"))
				{
					Survival->ApplyDamage(1.e6f);
				}
				else if (Args[0] == TEXT("die"))
				{
					Downed->bCanGoDown = false;
					Downed->SetStanding(TEXT("commande"));
					Survival->ApplyDamage(1.e6f);
					Downed->bCanGoDown = true;
				}
				else if (Args[0] == TEXT("help") || Args[0] == TEXT("helpoff"))
				{
					Downed->SetHelpHeld(Args[0] == TEXT("help"));
				}
				else if (Args[0] == TEXT("revive"))
				{
					Downed->Revive(nullptr);
				}
				else if (Args[0] == TEXT("free"))
				{
					Downed->SetStanding(TEXT("commande"));
				}
			}
		}));

	FAutoConsoleCommand DebugCmd(TEXT("Selva.AI.Debug"), TEXT("Selva.AI.Debug [0|1] : affiche état et cible au-dessus des ennemis"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			ASelvaEnemyAIController::bDebugDraw = ParseToggle(Args, ASelvaEnemyAIController::bDebugDraw);
		}));
}

#endif
