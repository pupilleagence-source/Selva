// Selva - « est-il regardé ? » (lot 2) : condition générique IsWatchedByPlayer.
//
// Chaque joueur dit à l'hôte, 10 fois par seconde, quels mutants « sensibles au regard » il voit :
// dans le champ de la caméra et sans obstacle (USelvaWatchReporterComponent, sur le joueur).
// L'hôte revalide (angle large + trace) et note l'heure. Un mutant est regardé si un rapport validé
// a moins de WatchFreshness secondes. La première fois qu'un joueur voit un mutant, il est « marqué »
// par lui (le Souriant ne poursuit que les joueurs qui l'ont vu).
// La lumière ne compte pas : un Souriant dans le noir mais dans le champ de vision est regardé.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "SelvaWatchSubsystem.generated.h"

class APawn;
class ASelvaEnemyCharacter;

UCLASS()
class SELVA_API USelvaWatchSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static USelvaWatchSubsystem* Get(const UObject* WorldContext);

	/** Un rapport validé est « frais » pendant cette durée (rapports à 10 Hz, non fiables). */
	static constexpr float WatchFreshness = 0.2f;

	/** Hôte : Player voit Watched en ce moment (déjà validé). Marque le joueur au premier regard. */
	void ReportSeen(APawn* Player, AActor* Watched);

	/** Regardé par au moins un joueur vivant (marqué ou non : le regard marque aussitôt). */
	bool IsWatched(const AActor* Watched, APawn** OutWatcher = nullptr) const;

	bool IsMarked(const AActor* Watched, const APawn* Player) const;
	void GetMarkedPlayers(const AActor* Watched, TArray<APawn*>& Out) const;
	void Mark(AActor* Watched, APawn* Player);
	void Forget(const AActor* Watched);

	/** Depuis ViewLocation, une partie de Target (tête, torse ou jambes) est-elle visible sans obstacle ? */
	static bool HasClearView(const UWorld* World, const FVector& ViewLocation, const AActor* Viewer, const AActor* Target);

	/** Test : tout joueur vivant est marqué par tout mutant sensible au regard. */
	static bool bMarkAllForTest;

private:
	struct FWatchEntry
	{
		TWeakObjectPtr<APawn> Player;
		double LastSeenTime = -1000.0;
		bool bMarked = false;
	};
	TMap<TWeakObjectPtr<AActor>, TArray<FWatchEntry>> Entries;
};

/**
 * Sur le joueur : côté propriétaire, liste 10 fois par seconde les mutants sensibles au regard
 * visibles à l'écran et l'envoie à l'hôte (RPC non fiable) ; côté hôte, valide et transmet au
 * USelvaWatchSubsystem.
 */
UCLASS(ClassGroup = (Selva), meta = (BlueprintSpawnableComponent))
class SELVA_API USelvaWatchReporterComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USelvaWatchReporterComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Le mutant est-il à l'écran de ce joueur local et sans obstacle ? */
	bool IsOnScreenAndVisible(const ASelvaEnemyCharacter* Enemy) const;

protected:
	UFUNCTION(Server, Unreliable)
	void Server_ReportSeen(const TArray<ASelvaEnemyCharacter*>& Seen);

private:
	float TimeToNextReport = 0.f;
	bool bLoggedFirstReport = false;
};
