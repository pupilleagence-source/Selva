// Selva - première nuit (scénario public de l'acte 1 : « des silhouettes observent le camp sans attaquer »).
// Hôte uniquement.
//
// Sur une carte de partie normale (Selva.AI.DirectorCartes, L_Ile par défaut), la nuit du jour 1 :
//   - quand la nuit tombe (obscurité >= 60 %), un premier groupe de 2 Greffés (3 à partir de 2 joueurs)
//     apparaît hors de vue à 35-50 m du camp, puis s'arrête à 28 m pour l'observer (USelvaSquad,
//     mode « silhouettes ») ; un 2e groupe vient d'un autre côté à partir de 3 joueurs ;
//   - le camp = le feu de camp allumé le plus proche des joueurs (à 40 m au plus), sinon le milieu du groupe ;
//   - elles ne frappent jamais : un joueur à moins de 14 m ou un coup les fait reculer à 45 m, elles
//     reviennent ensuite d'un peu plus loin sur le cercle ;
//   - toutes les 35 à 80 s, des coups sur du bois ou un chuchotement viennent de l'une d'elles ; à moins
//     de 60 m de G1, une fois sur deux, le son vient de la bouche de la grotte ; une seule fois dans la
//     nuit, la forêt imite une voix de joueur (voix volées, si un joueur a accepté) ;
//   - pendant toute la nuit, le directeur ne lance aucune attaque ;
//   - à l'aube (jour 2), elles partent ; chacune disparaît une fois hors de vue et loin de tous.
//
// Réglages et tests : Selva.PremiereNuit 0|1, Selva.PremiereNuit.Go / .Stop / .Etat,
// Selva mutanttest 9. Voir specs/premiere-nuit.md.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "SelvaFirstNight.generated.h"

class APawn;
class ASelvaEnemyCharacter;
class USelvaSquad;

UENUM()
enum class ESelvaFirstNightStage : uint8
{
	Waiting,   // jour 1, avant la nuit
	Watching,  // les silhouettes observent le camp
	Leaving,   // l'aube : elles partent
	Done       // fini pour cette partie (ou partie reprise après la première nuit)
};

UCLASS()
class SELVA_API USelvaFirstNight : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static USelvaFirstNight* Get(const UObject* WorldContext);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;

	/** Vrai pendant la première nuit (silhouettes présentes ou en train de partir) : le directeur n'attaque pas. */
	static bool IsHoldingDirector(const UObject* WorldContext);

	ESelvaFirstNightStage GetStage() const { return Stage; }
	static const TCHAR* StageName(ESelvaFirstNightStage S);
	/** Le point observé (feu de camp ou milieu du groupe). */
	FVector GetFocus() const { return Focus; }
	bool IsFocusOnFire() const { return bFocusIsFire; }
	/** Silhouettes vivantes en ce moment. */
	void GetWatchers(TArray<ASelvaEnemyCharacter*>& Out) const;
	int32 GetSquadsSpawned() const { return SquadsSpawned; }
	int32 GetSoundsPlayed() const { return SoundsPlayed; }

	/** Tests et essais : commence tout de suite, quelle que soit l'heure et la carte. */
	void ForceStart();
	/** Les silhouettes partent (comme à l'aube). */
	void ForceLeave(const TCHAR* Why);
	/** Retire tout et revient à l'attente (tests). */
	void Reset();
	void LogState() const;

	/** Tests : délais courts (groupe au bout de 2 s, sons toutes les 4 à 6 s, départ sans attendre d'être hors de vue). */
	static bool bFastForTest;

private:
	bool IsEnabledHere() const;
	bool IsFirstNightNow() const;
	int32 WantedSquads() const;
	int32 LiveSquads() const;
	void UpdateFocus();
	bool SpawnWatchers();
	void TickSounds(float Step);
	void TickLeaving();
	void GetPlayerPawns(TArray<APawn*>& Out) const;
	bool IsSeenByAnyPlayer(const AActor* Actor) const;
	FName KnockKey() const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USelvaSquad>> WatchSquads;

	ESelvaFirstNightStage Stage = ESelvaFirstNightStage::Waiting;
	FVector Focus = FVector::ZeroVector;
	bool bFocusIsFire = false;
	bool bForced = false;
	bool bVoiceDone = false;
	float ThinkLeft = 0.f;
	float StageTime = 0.f;
	float NextSpawnIn = 0.f;
	float NextSoundIn = 0.f;
	int32 SquadsSpawned = 0;
	int32 SoundsPlayed = 0;
	int32 VoiceTries = 0;
};
