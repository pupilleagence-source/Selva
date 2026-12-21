// Selva - directeur des ennemis (lot 3), hôte uniquement.
//
//   - Groupes : tout groupe de 2 mutants ou plus qui apparaît ensemble (SpawnGroup) devient un
//     USelvaSquad ; le directeur les fait vivre 4 fois par seconde.
//   - Cycle de tension : Calme -> Montée -> Pic -> Détente -> Calme. La première proie repérée
//     lance la montée ; la détente arrive au bout du pic ou plus tôt si les joueurs souffrent trop
//     (dégâts reçus). Les groupes n'encerclent qu'à partir de la montée, n'attaquent qu'au pic, se
//     replient à la détente.
//   - Budget : 6 mutants actifs à 1 ou 2 joueurs, +1 par joueur en plus, 8 au plus.
//   - Jeton « impressionnant » : un seul Veilleur, Souriant, Blindé... vivant à la fois.
//   - Apparitions automatiques : un groupe de 3 + 1 par joueur, hors de la vue de tous les joueurs,
//     à 40-60 m. Actives d'office sur les cartes de partie normale (Selva.AI.DirectorCartes, L_Ile par
//     défaut) ; ailleurs avec Selva.AI.Director 1 ou -SelvaDirector. Coupées partout avec
//     Selva.AI.Director 0 ou -SelvaNoDirector. Sur l'île : rien avant le palier 1, rien pendant la
//     première nuit (USelvaFirstNight : des silhouettes observent le camp sans attaquer).
//   - Coop : taille des groupes, frappeurs simultanés, durée du pic suivent le nombre de joueurs.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "SelvaSquad.h"
#include "SelvaEnemyDirector.generated.h"

class ASelvaEnemyCharacter;
class USelvaEnemyArchetype;

UCLASS()
class SELVA_API USelvaEnemyDirector : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static USelvaEnemyDirector* Get(const UObject* WorldContext);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;

	/** Hôte : forme un groupe avec ces mutants (2 ou plus, hors « impressionnants »). */
	USelvaSquad* CreateSquad(const TArray<ASelvaEnemyCharacter*>& Members);

	/** Un joueur a été blessé par un mutant : la tension monte. */
	void NotifyPlayerDamaged(float Amount);

	ESelvaTensionPhase GetPhase() const { return Phase; }
	float GetTension() const { return Tension; }
	int32 GetActiveCount() const;
	int32 GetBudget() const;
	bool IsImpressiveTokenFree(const ASelvaEnemyCharacter* Ignore = nullptr) const;
	int32 GetPlayerCount() const;

	/** Combien de mutants peuvent encore apparaître (budget, jeton impressionnant). */
	int32 GetSpawnAllowance(const USelvaEnemyArchetype* Archetype, int32 Wanted) const;

	/** Un point hors de la vue de tous les joueurs (ou faux). */
	bool FindHiddenSpawnPoint(const FVector& Around, float MinDistance, float MaxDistance, FVector& OutPoint) const;

	/** Test et réglage. */
	void ForcePhase(ESelvaTensionPhase NewPhase, bool bHold);
	void ForceAllSquads(ESelvaSquadTactic Tactic);
	void LogState() const;
	static const TCHAR* PhaseName(ESelvaTensionPhase P);

	/** Apparitions automatiques forcées sur toutes les cartes (Selva.AI.Director 1, -SelvaDirector). */
	static bool bAutoSpawn;
	/** Apparitions automatiques coupées partout, cartes de partie normale comprises (Selva.AI.Director 0, -SelvaNoDirector). */
	static bool bAutoSpawnOff;
	/** Carte de partie normale (liste Selva.AI.DirectorCartes) : le directeur y fait apparaître des mutants sans option. */
	static bool IsDirectorMap(const UWorld* World);
	/** Les apparitions automatiques tournent-elles sur cette carte ? */
	bool IsAutoSpawnActive() const;
	/** Durées du cycle divisées par 4 (tests). */
	static bool bFastCycle;

	// Durées du cycle (s), à 2 joueurs.
	float CalmMin = 45.f;
	float BuildUpDuration = 25.f;
	float PeakDuration = 40.f;
	float RelaxDuration = 30.f;
	float SpawnInterval = 30.f;

private:
	void SetPhase(ESelvaTensionPhase NewPhase, const TCHAR* Why);
	void TickCycle(float DeltaTime);
	void TickAutoSpawn(float DeltaTime);
	float Scale() const { return bFastCycle ? 0.25f : 1.f; }

	UPROPERTY(Transient) TArray<TObjectPtr<USelvaSquad>> Squads;
	ESelvaTensionPhase Phase = ESelvaTensionPhase::Calm;
	float PhaseTime = 0.f;
	float Tension = 0.f;
	float SquadTickLeft = 0.f;
	float SpawnLeft = 10.f;
	int32 NextSquadId = 1;
	bool bPhaseHeld = false;
	/** IsDirectorMap de ce monde, calculé une fois. */
	mutable int8 DirectorMapCache = -1;
};
