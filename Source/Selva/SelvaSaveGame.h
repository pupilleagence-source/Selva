// Selva - données d'une partie sauvegardée (un fichier par emplacement).
//
// Seul l'hôte sauvegarde : il possède le monde (constructions, arbres, objets au sol, sacs,
// horloge) et les données de chaque joueur (position, survie, inventaire, bûches portées,
// dernier couchage). Les invités n'ont rien à garder chez eux : à leur retour sur la partie de
// l'hôte, ils retrouvent leurs affaires (reconnus par leur identifiant en ligne, sinon leur nom).
//
// Format : un USaveGame sérialisé par propriétés nommées (UGameplayStatics). Un champ ajouté plus
// tard garde sa valeur par défaut dans une ancienne sauvegarde ; un champ retiré est ignoré.
// SaveVersion sert aux conversions éventuelles.
//
// Les heures absolues du serveur (pourriture, cuisson...) ne survivent pas à un rechargement :
// elles sont enregistrées en durée restante (SpoilIn) et recalculées au chargement.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "SelvaFoliageCut.h"
#include "SelvaMapTypes.h"
#include "UObject/Interface.h"
#include "SelvaSaveGame.generated.h"

/** Une pile d'objets (inventaire, sac, objet au sol). */
USTRUCT(BlueprintType)
struct FSelvaSavedStack
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FName ItemId;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	int32 Count = 0;

	/** Secondes avant pourriture (0 = ne pourrit pas). */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	float SpoilIn = 0.f;
};

/** Usure d'une arme (coups ou tirs déjà portés), voir USelvaCombatComponent. */
USTRUCT(BlueprintType)
struct FSelvaSavedWear
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FName ItemId;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	int32 Used = 0;
};

/** Roche (ASelvaRock) au sol ou portée à bras : maillage (vide : forme provisoire), position et échelle. */
USTRUCT(BlueprintType)
struct FSelvaSavedRock
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FSoftObjectPath Mesh;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FTransform Transform;
};

/** Un joueur : tout ce qui le suit d'une session à l'autre. */
USTRUCT(BlueprintType)
struct FSelvaSavedPlayer
{
	GENERATED_BODY()

	/** Identifiant en ligne (Steam, EOS... ; vide si aucun). Clé principale pour retrouver un invité. */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FString PlayerKey;

	/** Nom affiché : clé de secours si l'identifiant change (LAN, sous-système de test). */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FString PlayerName;

	/** Le joueur qui héberge : toujours rendu à l'hôte, quel que soit son identifiant. */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	bool bHost = false;

	/** Faux si le joueur était mort (en attente de réapparition) : il repart de son couchage. */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	bool bHasPosition = false;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FRotator Rotation = FRotator::ZeroRotator;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	float Health = 100.f;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	float Hunger = 100.f;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	float Thirst = 100.f;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	float Stamina = 100.f;

	/** Sommeil (absent des anciennes sauvegardes : plein). */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	float Rest = 100.f;

	/** Expérience totale et rangs des compétences (ESelvaSkill), gardés même mort. */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	int32 Xp = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	TArray<int32> SkillRanks;

	/** Inventaire complet (l'équipement de départ manquant est redonné au chargement). */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	TArray<FSelvaSavedStack> Inventory;

	/** Bûches portées à bras. */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	int32 CarriedLogs = 0;

	/** Roches portées à bras (seules l'allure et l'échelle comptent). */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	TArray<FSelvaSavedRock> CarriedRocks;

	/** Dernier couchage : point de réapparition. */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	bool bHasRestPoint = false;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FVector RestPoint = FVector::ZeroVector;

	/** Dernier point de passage de grotte. */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	bool bHasCaveCheckpoint = false;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FTransform CaveCheckpoint;

	/** Équipement porté (gilet et plaques, essence du lance-flammes), voir USelvaEquipmentComponent. */
	UPROPERTY()
	TArray<uint8> Equipment;

	/** Usure des armes du sac (durabilité). */
	UPROPERTY()
	TArray<FSelvaSavedWear> WeaponWear;

	/** Objet tenu en main (vide : la hache). */
	UPROPERTY()
	FName EquippedItem;
};

/** Un compagnon IA : son corps (même fiche qu'un joueur) et l'ordre qu'il suivait. */
USTRUCT(BlueprintType)
struct FSelvaSavedCompanion
{
	GENERATED_BODY()

	/** Survivant tenu (Elio, Allan, Leny, Ronnie). */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FName SurvivorId;

	/** Position, survie, sac, bûches portées, équipement, usure, objet en main. */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FSelvaSavedPlayer Body;

	/** ESelvaCompanionOrder. */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	uint8 Order = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FVector OrderPoint = FVector::ZeroVector;
};

/** Données propres à un composant (feu de camp, etc.), voir ISelvaSaveable. */
USTRUCT()
struct FSelvaSavedComponent
{
	GENERATED_BODY()

	/** Nom de la classe du composant (ex. SelvaCampfireComponent). */
	UPROPERTY()
	FName ComponentClass;

	UPROPERTY()
	TArray<uint8> Data;
};

/** Une construction (chantier en cours ou structure terminée). */
USTRUCT(BlueprintType)
struct FSelvaSavedStructure
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FName RecipeId;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	float Yaw = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	int32 PiecesBuilt = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	int32 UnitsInCurrentPiece = 0;

	/** Râtelier : bûches rangées. */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	int32 StoredUnits = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	bool bDoorOpen = false;

	UPROPERTY()
	TArray<FSelvaSavedComponent> Components;
};

/** Arbre placé dans la carte et entamé à la hache. */
USTRUCT(BlueprintType)
struct FSelvaSavedTree
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FName Name;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	float Health = 0.f;
};

/** Bûche au sol. */
USTRUCT(BlueprintType)
struct FSelvaSavedLog
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FSoftClassPath LogClass;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FTransform Transform;
};

/** Objet au sol. */
USTRUCT(BlueprintType)
struct FSelvaSavedPickup
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FSelvaSavedStack Stack;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	float Yaw = 0.f;

	/** Étiquettes de l'acteur (ex. « SelvaForage » : objet de cueillette, compté par le réapprovisionnement). */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	TArray<FName> Tags;
};

/** État d'un acteur placé dans la carte (verrou, seuil, barricade de grotte...), voir ISelvaSaveable. */
USTRUCT()
struct FSelvaSavedActorState
{
	GENERATED_BODY()

	/** Nom de l'acteur dans la carte. */
	UPROPERTY()
	FName ActorName;

	UPROPERTY()
	FName ActorClass;

	UPROPERTY()
	TArray<uint8> Data;
};

/** Traîneau ou tyrolienne posés par les joueurs. */
USTRUCT()
struct FSelvaSavedGear
{
	GENERATED_BODY()

	/** « Sled » (traîneau) ou « Zipline » (tyrolienne). */
	UPROPERTY()
	FName Kind;

	/** Traîneau : sa place ; tyrolienne : ses deux ancrages. */
	UPROPERTY()
	FVector A = FVector::ZeroVector;

	UPROPERTY()
	FVector B = FVector::ZeroVector;

	UPROPERTY()
	float Yaw = 0.f;

	/** Bûches chargées sur le traîneau. */
	UPROPERTY()
	int32 Logs = 0;
};

/** Sac laissé à la mort d'un joueur. */
USTRUCT(BlueprintType)
struct FSelvaSavedBag
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FString OwnerName;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	TArray<FSelvaSavedStack> Contents;
};

/** Résumé d'un emplacement, pour une liste de parties (menu, console). */
USTRUCT(BlueprintType)
struct FSelvaSaveSlotInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FString SlotName;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	bool bAutosave = false;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FDateTime SavedAt;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	FString MapPath;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	int32 Day = 1;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	float TimeOfDay = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	int32 PlayerCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Sauvegarde")
	double PlayTimeSeconds = 0.0;

	/** Ex. « Partie1 · Jour 3 · 21:40 · 2 joueurs · 05/12 10:12 ». */
	FString Describe() const;
};

/** État d'une autre carte de la partie (quittée par un passage de grotte) : une USelvaSaveGame en octets. */
USTRUCT()
struct FSelvaSavedMapState
{
	GENERATED_BODY()

	UPROPERTY()
	FString MapPath;

	UPROPERTY()
	TArray<uint8> Data;
};

UCLASS()
class SELVA_API USelvaSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	// 2 : roches au sol et portées (ASelvaRock).
	static constexpr int32 CurrentVersion = 2;

	// --- En-tête ---------------------------------------------------------------------------
	UPROPERTY()
	int32 SaveVersion = CurrentVersion;

	UPROPERTY()
	FString SlotName;

	/** Pourquoi : « manuelle », « repos », « auto », « quitter ». */
	UPROPERTY()
	FString Reason;

	UPROPERTY()
	FDateTime SavedAt;

	/** Carte (ex. /Game/Maps/L_Jungle) : le chargement y retourne. */
	UPROPERTY()
	FString MapPath;

	/** Temps de jeu cumulé (s, temps réel). */
	UPROPERTY()
	double PlayTimeSeconds = 0.0;

	// --- Horloge ---------------------------------------------------------------------------
	/** Heures de jeu depuis le jour 1 à 0 h (le jour et l'heure s'en déduisent). */
	UPROPERTY()
	double TotalGameHours = 8.0;

	UPROPERTY()
	float CycleSeconds = 2400.f;

	UPROPERTY()
	bool bClockPaused = false;

	/** Pour l'affichage seulement (déduits de TotalGameHours). */
	UPROPERTY()
	int32 Day = 1;

	UPROPERTY()
	float TimeOfDay = 8.f;

	// --- Monde -----------------------------------------------------------------------------
	UPROPERTY()
	TArray<FSelvaSavedStructure> Structures;

	/** Arbres de la carte abattus (noms des acteurs). */
	UPROPERTY()
	TArray<FName> FelledTrees;

	/** Arbres de la carte entamés. */
	UPROPERTY()
	TArray<FSelvaSavedTree> DamagedTrees;

	/** Végétation de la carte coupée (fougères, arbustes, palmiers, arbres remplacés puis abattus). */
	UPROPERTY()
	TArray<FSelvaCutFoliage> FoliageCuts;

	UPROPERTY()
	TArray<FSelvaSavedLog> Logs;

	/** Roches au sol (version 2 et plus ; une sauvegarde plus ancienne garde les roches de la carte). */
	UPROPERTY()
	TArray<FSelvaSavedRock> Rocks;

	UPROPERTY()
	TArray<FSelvaSavedPickup> Pickups;

	UPROPERTY()
	TArray<FSelvaSavedBag> Bags;

	/** Traîneaux et tyroliennes. */
	UPROPERTY()
	TArray<FSelvaSavedGear> Gear;

	/** Acteurs de la carte qui ont leur propre état (grottes : verrous, seuils, barricades). */
	UPROPERTY()
	TArray<FSelvaSavedActorState> LevelActors;

	/** Carte GPS : lieux découverts et marqueurs du groupe. */
	UPROPERTY()
	TArray<FName> DiscoveredPlaces;

	UPROPERTY()
	TArray<FSelvaMapMarker> MapMarkers;

	// --- Joueurs ---------------------------------------------------------------------------
	UPROPERTY()
	TArray<FSelvaSavedPlayer> Players;

	/** Compagnons IA (places sans joueur) avec leurs affaires. */
	UPROPERTY()
	TArray<FSelvaSavedCompanion> Companions;

	/** Les autres cartes visitées (jungle, grottes) telles qu'on les a laissées, avec les couchages qui s'y trouvent. */
	UPROPERTY()
	TArray<FSelvaSavedMapState> OtherMaps;

	/** Mémoire de la forêt : niveau de réponse par tactique au moment de la sauvegarde. Les compteurs
	 *  eux-mêmes sont gardés à part (USelvaForestMemory) ; recharger n'en fait gagner qu'un au plus. */
	UPROPERTY()
	TArray<int32> ForestMemoryLevels;

	FSelvaSaveSlotInfo MakeInfo() const;
};

UINTERFACE(MinimalAPI, NotBlueprintable)
class USelvaSaveable : public UInterface
{
	GENERATED_BODY()
};

/**
 * Objet qui a son propre état à sauvegarder. Deux usages :
 *  - composant d'une construction (ASelvaBuildSite), ex. feu de camp : allumé, bois restant, viande
 *    posée ; appelé après la restauration de la construction ;
 *  - acteur placé dans la carte (retrouvé par son nom), ex. verrou, seuil, barricade de grotte.
 * SerializeForSave écrit ou lit selon Ar.IsLoading() : toujours lire dans le même ordre qu'écrire,
 * et convertir les heures serveur en durées. Côté serveur seulement.
 */
class SELVA_API ISelvaSaveable
{
	GENERATED_BODY()

public:
	virtual void SerializeForSave(FArchive& Ar) = 0;
};
