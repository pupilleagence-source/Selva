// Selva - tests sans écran de la suite IA des mutants (lots 4 à 8).

#include "SelvaMutantTests.h"

#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"
#include "Selva.h"
#include "SelvaCharacter.h"
#include "SelvaDownedComponent.h"
#include "SelvaEnemyAIController.h"
#include "SelvaEnemyArchetype.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaGameMode.h"
#include "SelvaHealthComponent.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaPlayerState.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaMutantTestLots.h"

namespace SelvaMutantTests
{
	FRun::FRun(ASelvaCharacter* Caller, const FString& InLot)
		: Lot(InLot)
	{
		World = Caller ? Caller->GetWorld() : nullptr;
		PC = Caller ? Cast<APlayerController>(Caller->GetController()) : nullptr;
	}

	ASelvaCharacter* FRun::Host() const
	{
		return PC.IsValid() ? Cast<ASelvaCharacter>(PC->GetPawn()) : nullptr;
	}

	void FRun::Check(bool bOk, const FString& What)
	{
		(bOk ? Passed : Failed)++;
		UE_LOG(LogSelva, Log, TEXT("[Test] mutanttest %s %s : %s"), *Lot, bOk ? TEXT("OK") : TEXT("ECHEC"), *What);
	}

	void FRun::Note(const FString& What) const
	{
		UE_LOG(LogSelva, Log, TEXT("[Test] mutanttest %s : %s"), *Lot, *What);
	}

	void FRun::At(float Time, TFunction<void()> Step)
	{
		Steps.Add({ Time, MoveTemp(Step) });
	}

	void FRun::Start()
	{
		UWorld* W = World.Get();
		if (!W || !PC.IsValid())
		{
			UE_LOG(LogSelva, Warning, TEXT("[Test] mutanttest %s : pas de joueur"), *Lot);
			return;
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] mutanttest %s : début"), *Lot);
		float Last = 0.f;
		TSharedRef<FRun> Self = AsShared();
		for (FStep& Step : Steps)
		{
			Last = FMath::Max(Last, Step.Time);
			FTimerHandle Handle;
			TFunction<void()> Fn = Step.Fn;
			W->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([Self, Fn]()
			{
				if (Self->Host())
				{
					Fn();
				}
				else
				{
					Self->Check(false, TEXT("étape sautée : le joueur n'a pas de pion"));
				}
			}), FMath::Max(Step.Time, 0.01f), false);
		}
		FTimerHandle EndHandle;
		W->GetTimerManager().SetTimer(EndHandle, FTimerDelegate::CreateLambda([Self]()
		{
			if (Self->OnEnd)
			{
				Self->OnEnd();
			}
			UE_LOG(LogSelva, Log, TEXT("[Test] mutanttest %s terminé : %d OK, %d échec(s)"), *Self->Lot, Self->Passed, Self->Failed);
		}), Last + 1.f, false);
	}

	// --- Outils communs -----------------------------------------------------------------------

	void KillAllEnemies(UWorld* World)
	{
		for (TActorIterator<ASelvaEnemyCharacter> It(World); It; ++It)
		{
			if (AController* C = It->GetController())
			{
				C->Destroy();
			}
			It->Destroy();
		}
	}

	ASelvaEnemyCharacter* SpawnOne(UWorld* World, const FVector& Center, FName Type, float MinDistance, float MaxDistance)
	{
		TArray<ASelvaEnemyCharacter*> Spawned;
		ASelvaEnemyCharacter::SpawnGroup(World, Center, 1, USelvaEnemyArchetype::GetBuiltIn(Type), MinDistance, MaxDistance, &Spawned);
		return Spawned.Num() > 0 ? Spawned[0] : nullptr;
	}

	int32 CountEnemies(UWorld* World, FName Type)
	{
		int32 N = 0;
		for (TActorIterator<ASelvaEnemyCharacter> It(World); It; ++It)
		{
			if (!It->IsDead() && (Type.IsNone() || (It->GetArchetype() && It->GetArchetype()->BuiltInId == Type)))
			{
				++N;
			}
		}
		return N;
	}

	ASelvaItemBag* NearestBag(UWorld* World, const FVector& Where, float MaxDistance)
	{
		ASelvaItemBag* Best = nullptr;
		float BestDist = MaxDistance;
		for (TActorIterator<ASelvaItemBag> It(World); It; ++It)
		{
			const float D = FVector::Dist(It->GetActorLocation(), Where);
			if (D < BestDist)
			{
				BestDist = D;
				Best = *It;
			}
		}
		return Best;
	}

	void KillPlayer(ASelvaCharacter* H)
	{
		USelvaDownedComponent* Downed = H->FindComponentByClass<USelvaDownedComponent>();
		if (Downed)
		{
			Downed->bCanGoDown = false;
			Downed->SetStanding(TEXT("test"));
		}
		H->GetSurvival()->ApplyDamage(1.e6f);
		if (Downed)
		{
			Downed->bCanGoDown = true;
		}
	}

	// --- Lot 4 : à terre, traînage, mort, sac, réapparition ------------------------------------

	static void StartLot4(ASelvaCharacter* Caller)
	{
		using namespace SelvaItems;
		TSharedRef<FRun> R = MakeShared<FRun>(Caller, TEXT("4"));
		UWorld* W = Caller->GetWorld();
		struct FState { FVector DeathSpot; FVector RestPoint; FTransform Checkpoint; };
		TSharedRef<FState> S = MakeShared<FState>();

		R->At(0.5f, [R, W]()
		{
			KillAllEnemies(W);
			USelvaDownedComponent::TestDownedTime = 0.f;
			ASelvaCharacter* H = R->Host();
			USelvaDownedComponent* Downed = H->FindComponentByClass<USelvaDownedComponent>();
			H->GetSurvival()->ApplyDamage(1.e6f);
			R->Check(Downed && Downed->IsDowned() && !H->GetSurvival()->IsDead(), TEXT("vie à 0 : à terre, pas mort"));
			H->GetSurvival()->ApplyDamage(50.f);
			R->Check(!H->GetSurvival()->IsDead(), TEXT("à terre : plus de dégâts"));
			// Un Greffé tout près : il doit saisir le joueur à terre et le traîner vers le noir.
			ASelvaEnemyCharacter* E = SpawnOne(W, H->GetActorLocation(), TEXT("greffe"), 350.f, 450.f);
			R->Check(E != nullptr, TEXT("un Greffé apparaît à 4 m"));
		});
		R->At(10.f, [R, W]()
		{
			ASelvaCharacter* H = R->Host();
			USelvaDownedComponent* Downed = H->FindComponentByClass<USelvaDownedComponent>();
			R->Check(Downed && Downed->WasDragged(), TEXT("le Greffé a traîné le joueur à terre"));
			KillAllEnemies(W);
		});
		R->At(10.5f, [R]()
		{
			ASelvaCharacter* H = R->Host();
			USelvaDownedComponent* Downed = H->FindComponentByClass<USelvaDownedComponent>();
			R->Check(Downed && !Downed->GetDragger(), TEXT("Greffé tué : il lâche le joueur"));
			if (Downed)
			{
				Downed->Revive(H);
			}
			R->Check(Downed && !Downed->IsIncapacitated() && H->GetSurvival()->GetHealth() >= 30.f, TEXT("relevé avec 30 points de vie"));
		});
		// Mort en surface : sac sur le lieu de la mort, kit de départ gardé, réapparition au dernier abri.
		R->At(11.f, [R, S, W]()
		{
			ASelvaCharacter* H = R->Host();
			ASelvaPlayerState* PS = H->GetPlayerState<ASelvaPlayerState>();
			USelvaInventoryComponent* Inv = H->GetInventory();
			Inv->AddItem(Ids::Stick, 3);
			Inv->AddItem(Ids::Stone, 2);
			S->RestPoint = H->GetActorLocation() + FVector(1200.f, 0.f, 0.f);
			PS->RestPoint = S->RestPoint;
			PS->bHasRestPoint = true;
			S->DeathSpot = H->GetActorLocation();
			KillPlayer(H);
			R->Check(H->GetSurvival()->IsDead(), TEXT("mort (minute écoulée)"));
			R->Check(Inv->CountOf(Ids::Lighter) > 0 && Inv->CountOf(Ids::Knife) > 0 && Inv->CountOf(Ids::Gps) > 0,
				TEXT("kit de départ gardé (briquet, couteau, GPS)"));
			R->Check(Inv->CountOf(Ids::Stick) == 0 && Inv->CountOf(Ids::Stone) == 0, TEXT("le reste part dans le sac"));
			ASelvaItemBag* Bag = NearestBag(W, S->DeathSpot, 400.f);
			R->Check(Bag != nullptr, TEXT("sac posé sur le lieu de la mort"));
			bool bHasStick = false;
			if (Bag)
			{
				for (const FSelvaItemStack& Stack : Bag->GetContents())
				{
					bHasStick |= Stack.ItemId == Ids::Stick && Stack.Count == 3;
				}
			}
			R->Check(bHasStick, TEXT("le sac contient les 3 bâtons"));
			R->Check(PS->bHasDeathBag && Bag && FVector::Dist(FVector(PS->DeathBagLocation), Bag->GetActorLocation()) < 50.f,
				TEXT("repère GPS du sac (répliqué) à sa place"));
		});
		R->At(19.f, [R, S, W]()
		{
			ASelvaCharacter* H = R->Host();
			ASelvaPlayerState* PS = H->GetPlayerState<ASelvaPlayerState>();
			R->Check(!H->GetSurvival()->IsDead() && FVector::Dist2D(H->GetActorLocation(), S->RestPoint) < 400.f,
				FString::Printf(TEXT("réapparition au dernier abri (%.0f cm)"), FVector::Dist2D(H->GetActorLocation(), S->RestPoint)));
			R->Check(H->GetInventory()->CountOf(Ids::Knife) > 0, TEXT("couteau toujours là"));
			ASelvaItemBag* Bag = NearestBag(W, S->DeathSpot, 400.f);
			if (Bag)
			{
				Bag->TransferTo(H->GetInventory());
			}
			R->Check(H->GetInventory()->CountOf(Ids::Stick) == 3, TEXT("affaires reprises dans le sac"));
			R->Check(!PS->bHasDeathBag, TEXT("sac vidé : repère GPS effacé"));
			PS->bHasRestPoint = false;
		});
		// Mort en grotte : réveil pendu au point de passage, sac à côté, couper la liane au couteau.
		R->At(20.f, [R, S]()
		{
			ASelvaCharacter* H = R->Host();
			ASelvaPlayerState* PS = H->GetPlayerState<ASelvaPlayerState>();
			S->Checkpoint = FTransform(FRotator::ZeroRotator, H->GetActorLocation() + FVector(0.f, 900.f, 0.f));
			PS->CaveCheckpoint = S->Checkpoint;
			PS->bHasCaveCheckpoint = true;
			PS->CaveZoneCount = 1;
			KillPlayer(H);
			R->Check(H->GetSurvival()->IsDead(), TEXT("mort en grotte"));
			R->Check(PS->bHasDeathBag && FVector::Dist2D(FVector(PS->DeathBagLocation), S->Checkpoint.GetLocation()) < 300.f,
				TEXT("en grotte, le sac est posé à côté du point de passage"));
		});
		R->At(28.f, [R, S]()
		{
			ASelvaCharacter* H = R->Host();
			USelvaDownedComponent* Downed = H->FindComponentByClass<USelvaDownedComponent>();
			R->Check(FVector::Dist2D(H->GetActorLocation(), S->Checkpoint.GetLocation()) < 300.f, TEXT("réveil au point de passage"));
			R->Check(Downed && Downed->GetPlight() == ESelvaPlayerPlight::Hanging, TEXT("réveil pendu par les pieds"));
			if (Downed)
			{
				Downed->SetHelpHeld(true);
			}
		});
		R->At(32.f, [R]()
		{
			ASelvaCharacter* H = R->Host();
			USelvaDownedComponent* Downed = H->FindComponentByClass<USelvaDownedComponent>();
			R->Check(Downed && Downed->GetPlight() == ESelvaPlayerPlight::Standing, TEXT("H 3 s au couteau : liane coupée"));
			if (Downed)
			{
				Downed->SetHelpHeld(false);
			}
			H->GetPlayerState<ASelvaPlayerState>()->bHasCaveCheckpoint = false;
		});
		R->Start();
	}

	bool HandleDebugCommand(ASelvaCharacter* Caller, const TArray<FString>& Parts)
	{
		if (Parts.Num() < 1 || Parts[0] != TEXT("mutanttest"))
		{
			return false;
		}
		const FString Lot = Parts.Num() > 1 ? Parts[1] : TEXT("4");
		if (!Caller)
		{
			return true;
		}
		if (Lot == TEXT("4")) { StartLot4(Caller); }
		else if (Lot == TEXT("5")) { StartLot5(Caller); }
		else if (Lot == TEXT("6")) { StartLot6(Caller); }
		else if (Lot == TEXT("7")) { StartLot7(Caller, Parts.Num() > 2 ? Parts[2] : FString()); }
		else if (Lot == TEXT("8")) { StartLot8(Caller); }
		else if (Lot == TEXT("9")) { StartLot9(Caller); }
		else { UE_LOG(LogSelva, Warning, TEXT("[Test] mutanttest : lot inconnu %s"), *Lot); }
		return true;
	}
}
