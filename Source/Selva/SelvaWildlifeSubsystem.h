// Selva - faune sauvage : population, perception partagée, bruits, venin (serveur).
//
// Un sous-système par monde. Sur l'hôte seulement (les clients ne font que voir les animaux répliqués) :
//   - Apparitions : toutes les 1,5 s, si la carte n'a pas son compte, un groupe apparaît autour d'un
//     joueur, à 60-150 m, hors de sa vue, sur un sol qui convient à l'espèce (eau, berge, sous-bois,
//     clairière, canopée), selon l'heure (jaguar la nuit, singes le jour) et les zones de la carte GPS
//     (marais et forêt inondée : plus de caïmans et de capybaras). Budget : MaxAnimals sur la carte
//     (40, 20 en profil « PC léger »), au plus RingTarget autour de chaque joueur, comptés ensemble
//     quand les joueurs sont proches (pas de double apparition). Vols d'oiseaux et bancs de poissons
//     à part (6, 3 en léger).
//   - Disparitions : au-delà de 200 m de tout joueur et hors de leur vue (pas pendant une attaque).
//   - Niveau de détail : près d'un joueur l'animal réfléchit 4 fois par seconde, loin bien moins.
//   - Survivants (joueurs et compagnons) vus une fois pour tous : position, vitesse, accroupi, torche, vie.
//   - Eau : rivière du terrain, plans d'eau de la carte (Plane + matériau « Eau »), acteurs tagués
//     « Eau » / « Water », zones de test.
//   - Bruits : SelvaAI::ReportNoise (coups, arbres, tirs) prévient aussi les animaux.
//   - Venin : dégâts par seconde pendant quelques secondes (morsure du fer-de-lance).
// Réglages : variables console selva.Faune.* et acteur ASelvaWildlife posé dans la carte.
// Commandes : « Selva faune ... », « Selva faunetest ». Voir specs/faune-sauvage.md.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "SelvaAnimal.h"
#include "SelvaWildlifeSubsystem.generated.h"

class ASelvaFlock;
class ASelvaWildlife;

/** Un survivant (joueur ou compagnon IA) tel que les animaux le perçoivent. */
struct FSelvaSurvivorInfo
{
	TWeakObjectPtr<APawn> Pawn;
	FVector Location = FVector::ZeroVector;
	/** Direction du regard (à plat). */
	FVector Forward = FVector::ForwardVector;
	float Speed = 0.f;
	float HealthPct = 1.f;
	bool bSprinting = false;
	bool bCrouched = false;
	bool bTorch = false;
	bool bPlayer = false;
};

UCLASS()
class SELVA_API USelvaWildlifeSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static USelvaWildlifeSubsystem* Get(const UObject* WorldContext);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickableInEditor() const override { return false; }

	// --- Registre -----------------------------------------------------------------------
	void RegisterAnimal(ASelvaAnimal* Animal);
	void UnregisterAnimal(ASelvaAnimal* Animal);
	void RegisterFlock(ASelvaFlock* Flock);
	void UnregisterFlock(ASelvaFlock* Flock);
	const TArray<TWeakObjectPtr<ASelvaAnimal>>& GetAnimals() const { return Animals; }
	const TArray<TWeakObjectPtr<ASelvaFlock>>& GetFlocks() const { return Flocks; }
	int32 CountAlive(ESelvaAnimalSpecies* OnlySpecies = nullptr) const;
	int32 CountAliveNear(const FVector& Point, float Radius) const;
	/** Groupes vivants de cette espèce sur la carte (une harde ou un animal seul = un groupe). */
	int32 CountGroups(ESelvaAnimalSpecies Species) const;
	int32 NewHerdId() { return ++LastHerdId; }

	// --- Survivants -----------------------------------------------------------------------
	const TArray<FSelvaSurvivorInfo>& GetSurvivors() const;
	const FSelvaSurvivorInfo* FindSurvivor(const AActor* Pawn) const;
	/** Tests : relit tout de suite positions et regards. */
	void InvalidateSurvivors() { SurvivorsTime = -1.0; }

	// --- Monde ----------------------------------------------------------------------------
	/** Nuit (horloge jour-nuit) ; les tests peuvent la forcer. */
	bool IsNight() const;
	/** Tests : -1 horloge, 0 jour forcé, 1 nuit forcée. */
	int32 ForcedNight = -1;
	/** Ce point (au sol) est-il sous l'eau ? OutSurfaceZ : hauteur de l'eau. */
	bool IsWaterAt(const FVector& Point, float* OutSurfaceZ = nullptr) const;
	/**
	 * De l'eau DOUCE à moins de Radius (échantillons à plat, sol vérifié sous chaque échantillon) ; OutWaterPoint :
	 * le point d'eau trouvé. La mer ouverte ne compte pas (bAllowSea pour l'accepter) ; un chenal étroit du même
	 * plan d'eau (rivière creusée au niveau de la mer) compte.
	 */
	bool IsNearWater(const FVector& Point, float Radius, FVector* OutWaterPoint = nullptr, bool bAllowSea = false) const;
	/** Plage : sol bas (moins de 6 m au-dessus de la mer) à moins de 40 m de la mer ouverte. */
	bool IsOnBeach(const FVector& Ground) const;
	/** Des arbres autour (houppiers au-dessus du sol sur au moins 2 des 8 directions à 25 m). */
	bool HasTreesAround(const FVector& Ground) const;
	/** Plantes de sous-bois (fougères, buissons, bananiers : 25 à 400 cm de rayon) dont le pied est à moins de Radius. */
	int32 CountUnderstory(const FVector& Ground, float Radius, TMap<FString, int32>* OutNames = nullptr) const;
	/** Lisière : le bord des buissons entre Ground et le découvert Open (vrai si le découvert est à 8 m devant). */
	bool FindEdgeSpot(const FVector& Ground, const FVector& Open, FVector& OutEdge) const;
	/** Tests : une mare circulaire à cet endroit. */
	void AddTestWater(const FVector& Center, float Radius, float SurfaceZ);
	void ClearTestWater() { TestWater.Reset(); }
	/** Sol sous ce point (trace vers le bas depuis 30 m plus haut). */
	bool TraceGround(const FVector& Point, FVector& OutGround, FVector* OutNormal = nullptr, AActor** OutActor = nullptr) const;
	/** Zone de la carte GPS sous ce point (vide hors zone ou carte sans données). */
	FString GetMapZoneAt(const FVector& Point) const;

	// --- Bruits, cris, venin ----------------------------------------------------------------
	/** Un bruit de jeu (coup, arbre, tir...) entendu jusqu'à Range. */
	void OnNoise(AActor* Instigator, const FVector& Location, float Loudness, float Range);
	/** Cri d'alarme d'un animal : les autres animaux à portée se méfient. */
	void BroadcastAlarmCall(ASelvaAnimal* Caller, AActor* Source, float Radius);
	void ApplyVenom(AActor* Victim, AActor* Source, float DamagePerSecond, int32 Seconds);
	bool HasVenom(const AActor* Victim) const;
	void ClearVenom() { Venoms.Reset(); }

	// --- Population ---------------------------------------------------------------------------
	bool IsSpawningEnabled() const;
	void SetSpawningEnabled(bool bEnable) { bSpawningEnabled = bEnable; }
	int32 GetMaxAnimals() const;
	int32 GetMaxFlocks() const;
	int32 GetRingTarget() const;
	float GetDensity() const;
	/** Tests : budget forcé (0 : réglages). */
	int32 MaxAnimalsOverride = 0;
	/** Un passage d'apparition : renvoie le nombre d'animaux (et vols) posés. */
	int32 SpawnPass();
	/** Retire ce qui est loin et hors de vue ; renvoie le nombre retiré. */
	int32 DespawnPass();
	void UpdateSignificance();
	/** Pose un groupe de cette espèce sur un sol qui lui convient autour de Around (MinR..MaxR). */
	int32 TrySpawnSpecies(ESelvaAnimalSpecies Species, const FVector& Around, float MinRadius, float MaxRadius, bool bCheckView, TArray<ASelvaAnimal*>* OutSpawned = nullptr);
	/** Le milieu convient-il à cette espèce ? OutSpot : point de pose (sol, ou surface de l'eau). */
	bool IsHabitatSpot(ESelvaHabitat Habitat, const FVector& Ground, FVector& OutSpot) const;
	/** Un joueur voit-il ce point (dans son champ, à moins de MaxDistance, ligne de vue) ? */
	bool IsSeenByPlayer(const FVector& Point, float MaxDistance, bool bConeOnly = false, float Margin = 0.f) const; // Margin : rayon du groupe autour du point (cm)

	/** Distances (cm). */
	float SpawnMinDistance = 4000.f; // 13 déc. : 40 m (avant 60 m, aucune bête vue près de la plage de départ)
	float SpawnMaxDistance = 12000.f;
	float DespawnDistance = 20000.f;
	/** Un tirage toutes les 6 à 10 s (1,5 s avant le 13 déc. : 108 groupes en 23 min). */
	float SpawnInterval = 6.f;
	float SpawnIntervalMax = 10.f;

	/** Carte de grotte (pas de faune). */
	static bool IsCaveMap(const FString& MapName) { return MapName.Contains(TEXT("Grotte")); }

	/** Commandes « Selva faune ... » et « Selva faunetest ». */
	bool HandleDebugCommand(APawn* Pawn, const TArray<FString>& Parts);

	/** Derniers points d'apparition (distance au joueur le plus proche, tests). */
	TArray<float> LastSpawnDistances;

private:
	void RefreshWaterSources() const;
	void TickVenom(double Now);
	const ASelvaWildlife* GetSettingsActor() const;
	bool IsSpeciesAllowed(ESelvaAnimalSpecies Species) const;
	void RunFaunaTest(APawn* Pawn);
	void RunIslandChecks(APawn* Pawn, const TFunctionRef<void(bool, const FString&)>& Check);
	void LogStats(const APawn* Pawn) const;

	TArray<TWeakObjectPtr<ASelvaAnimal>> Animals;
	TArray<TWeakObjectPtr<ASelvaFlock>> Flocks;
	int32 LastHerdId = 0;

	mutable TArray<FSelvaSurvivorInfo> Survivors;
	mutable double SurvivorsTime = -1.0;
	/** Tests : seul ce survivant compte (les compagnons ne faussent pas « seul » ou « en groupe »). */
	TWeakObjectPtr<APawn> TestOnlyPawn;

	struct FWaterRegion
	{
		FBox2D Area = FBox2D(ForceInit);
		float SurfaceZ = 0.f;
		float Radius = 0.f; // > 0 : disque (zones de test)
		FVector2D Center = FVector2D::ZeroVector;
		/** Grande eau (mer, fleuve autour de l'île : un seul plan de plusieurs km). */
		bool bOpen = false;
	};
	/** Sous ce point (au sol), quelle eau ? Région trouvée (ou nullptr pour le terrain / les rubans d'eau). */
	bool FindWaterAt(const FVector& Point, float& OutSurfaceZ, bool& bOutOpen) const;
	/** Un point d'une grande eau est-il un chenal (terre de part et d'autre à moins de 25 m) ? */
	bool IsChannel(const FVector& Point, float SurfaceZ) const;
	mutable TArray<FWaterRegion> WaterRegions;
	/** Rubans d'eau en pente (ruisseau, cascade) : hauteur de l'eau par case de 4 m. */
	mutable TMap<FIntPoint, float> WaterCells;
	/** Cases de 50 m : eau intérieure (true) ou mer (false). */
	mutable TMap<FIntPoint, bool> ChannelCells;
	/** Niveau de la mer (plan ouvert le plus bas), -1e9 sans mer. */
	mutable float SeaLevel = -1e9f;
	mutable TArray<TWeakObjectPtr<class ASelvaTerrain>> Terrains;
	mutable double WaterRefreshTime = -1000.0;
	/** Composants de végétation instanciée du niveau (relevés toutes les 30 s) pour CountUnderstory. */
	mutable TArray<TWeakObjectPtr<class UInstancedStaticMeshComponent>> PlantComponents;
	mutable double PlantComponentsTime = -1000.0;
	TArray<FWaterRegion> TestWater;

	struct FVenom
	{
		TWeakObjectPtr<AActor> Victim;
		TWeakObjectPtr<AActor> Source;
		float DamagePerSecond = 0.f;
		int32 TicksLeft = 0;
		double NextTick = 0.0;
	};
	TArray<FVenom> Venoms;

	mutable TWeakObjectPtr<ASelvaWildlife> SettingsActor;
	mutable bool bSettingsSearched = false;
	bool bSpawningEnabled = true;
	bool bBegun = false;
	double NextSpawnTime = 0.0;
	double NextDespawnTime = 0.0;
	double NextSignificanceTime = 0.0;
};
