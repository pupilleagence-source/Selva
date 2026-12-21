// Selva - outils internes des tests de la suite IA des mutants (Selva mutanttest <lot>).

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"

class APlayerController;
class ASelvaCharacter;
class ASelvaEnemyCharacter;
class ASelvaItemBag;
class UWorld;

namespace SelvaMutantTests
{
	/** Un test en cours : étapes à heure fixe (minuteurs du monde), bilan à la fin. */
	struct FRun : public TSharedFromThis<FRun>
	{
		FRun(ASelvaCharacter* Caller, const FString& InLot);

		ASelvaCharacter* Host() const;
		void Check(bool bOk, const FString& What);
		void Note(const FString& What) const;
		/** Étape à Time secondes après Start. */
		void At(float Time, TFunction<void()> Step);
		void Start();

		FString Lot;
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<APlayerController> PC;
		int32 Passed = 0;
		int32 Failed = 0;
		/** Appelé juste avant le bilan (remise en état). */
		TFunction<void()> OnEnd;

	private:
		struct FStep { float Time; TFunction<void()> Fn; };
		TArray<FStep> Steps;
	};

	void KillAllEnemies(UWorld* World);
	ASelvaEnemyCharacter* SpawnOne(UWorld* World, const FVector& Center, FName Type, float MinDistance, float MaxDistance);
	int32 CountEnemies(UWorld* World, FName Type);
	ASelvaItemBag* NearestBag(UWorld* World, const FVector& Where, float MaxDistance);
	void KillPlayer(ASelvaCharacter* Host);

	void StartLot5(ASelvaCharacter* Caller);
	void StartLot6(ASelvaCharacter* Caller);
	void StartLot7(ASelvaCharacter* Caller, const FString& Only);
	void StartLot8(ASelvaCharacter* Caller);
	void StartLot9(ASelvaCharacter* Caller);
}
