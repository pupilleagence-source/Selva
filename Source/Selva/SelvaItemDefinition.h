// Selva - définition d'un objet d'inventaire (Data Asset) et catalogue des objets.
//
// Un objet est décrit une seule fois par un USelvaItemDefinition (Data Asset, clic droit dans le
// Content Browser > Divers > Data Asset > SelvaItemDefinition). Sur le réseau, seul son
// identifiant (ItemId) circule : le catalogue (SelvaItems::Find) le résout des deux côtés.
//
// Catalogue : tous les Data Assets SelvaItemDefinition du projet, plus des définitions par défaut
// créées en code pour les objets de base (bûche, pierre, bâton, baie, viande, eau, médicaments,
// munitions, flèches, pile, hache, 4 pièces, équipement de départ briquet/couteau/GPS, matériaux et
// objets fabriqués : liane, os, tissu, noix de coco, corde, lance, arc, flèches en os, massue,
// hache en pierre, torche, gourde, bandage, viande brûlée). Un Data Asset portant le même ItemId remplace la version
// en code : on peut donc les remplacer un par un par de vrais assets (maillage, icône).

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "SelvaItemDefinition.generated.h"

class UStaticMesh;
class UTexture2D;

UENUM(BlueprintType)
enum class ESelvaItemCategory : uint8
{
	Resource    UMETA(DisplayName = "Ressource"),
	Food        UMETA(DisplayName = "Nourriture"),
	Drink       UMETA(DisplayName = "Boisson"),
	Medicine    UMETA(DisplayName = "Soin"),
	Ammo        UMETA(DisplayName = "Munitions"),
	Battery     UMETA(DisplayName = "Pile"),
	Weapon      UMETA(DisplayName = "Arme"),
	Collectible UMETA(DisplayName = "Objet de collection"),
	Tool        UMETA(DisplayName = "Outil"),
};

/** Ce que fait l'objet tenu en main (Q l'équipe, voir USelvaCombatComponent). */
UENUM(BlueprintType)
enum class ESelvaWeaponKind : uint8
{
	None  UMETA(DisplayName = "Aucune"),
	Melee UMETA(DisplayName = "Corps à corps"),
	Bow   UMETA(DisplayName = "Arc"),
	// Équipement (USelvaEquipmentComponent) : clic gauche géré par l'équipement, pas par le combat.
	Harpoon      UMETA(DisplayName = "Fusil-harpon"),
	Flamethrower UMETA(DisplayName = "Lance-flammes"),
	Grapple      UMETA(DisplayName = "Grappin"),
	Firearm      UMETA(DisplayName = "Arme à feu"),
};

UCLASS(BlueprintType)
class SELVA_API USelvaItemDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Identifiant unique, stable (sert au réseau et aux sauvegardes). Ex. "Stone", "Coin_1". */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Objet")
	FName ItemId;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Objet")
	FText DisplayName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Objet", meta = (MultiLine = true))
	FText Description;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Objet")
	ESelvaItemCategory Category = ESelvaItemCategory::Resource;

	/**
	 * Poids d'une unité (kg). L'inventaire est limité par le poids total, pas par le nombre :
	 * on peut porter 1000 flèches et rien d'autre. 0 = ne pèse rien.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Objet", meta = (ClampMin = "0"))
	float Weight = 0.1f;

	/** Quantité maximale par pile (en pratique illimitée : c'est le poids qui limite). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Objet", meta = (ClampMin = "1"))
	int32 MaxStack = 9999;

	/**
	 * Équipement de départ (briquet, couteau, GPS) : donné à chaque apparition, ne se lâche pas,
	 * reste sur le joueur à sa mort (le reste tombe dans le sac).
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Objet")
	bool bStarterGear = false;

	/**
	 * Outil ou arme clé trouvé dans le monde (grand sac, gilet, fusil-harpon, grappin...) : il
	 * appartient au groupe et reste sur le joueur à sa mort. Les munitions et l'essence, elles,
	 * partent dans le sac.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Objet")
	bool bKeptOnDeath = false;

	/** Pourrit après un cycle jour-nuit complet (ASelvaGameState::DayNightCycleSeconds). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Objet")
	bool bSpoils = false;

	/** Objet obtenu quand il pourrit (ex. viande avariée). Vide : disparaît. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Objet", meta = (EditCondition = "bSpoils"))
	FName SpoilsInto;

	// --- Cuisson (feu de camp allumé, voir USelvaCampfireComponent) ----------------------------
	/** Version cuite : rend l'objet cuisable au feu. La viande cuite ne pourrit pas. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cuisson")
	FName CookedVersion;

	/** Version brûlée, obtenue si on oublie l'objet sur le feu. Vide : il reste cuit. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cuisson")
	FName BurntVersion;

	/** Temps de cuisson sur un feu allumé (s). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cuisson", meta = (ClampMin = "1"))
	float CookSeconds = 40.f;

	/** Temps supplémentaire, une fois cuit, avant de brûler (s). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cuisson", meta = (ClampMin = "1"))
	float BurnSeconds = 30.f;

	/** Objet unique : un seul exemplaire possible dans l'inventaire (ex. les pièces). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Objet")
	bool bUnique = false;

	/**
	 * Porté à bras, hors inventaire (bûches : règle des 2 bûches du système de construction).
	 * L'inventaire refuse ces objets.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Objet")
	bool bCarriedInHands = false;

	// --- Utilisation -------------------------------------------------------------------------
	/** Ajouté à la faim / la soif / la vie quand on l'utilise (manger, boire, se soigner). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Utilisation")
	float FoodValue = 0.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Utilisation")
	float WaterValue = 0.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Utilisation")
	float HealValue = 0.f;

	/** Une unité est retirée à chaque utilisation. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Utilisation")
	bool bConsumedOnUse = false;

	/** Objet rendu après utilisation (ex. gourde pleine -> gourde vide). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Utilisation")
	FName UseLeaves;

	/**
	 * Objet à utiliser (Q) sans effet de survie direct : torche à allumer, gourde à remplir...
	 * L'effet est donné par USelvaCraftingComponent (OnItemUsed).
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Utilisation")
	bool bActivatable = false;

	// --- Combat (voir USelvaCombatComponent) ------------------------------------------------------
	/** Arme ou outil à tenir en main : Q l'équipe (ou le range), clic gauche frappe ou tire. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat")
	ESelvaWeaponKind WeaponKind = ESelvaWeaponKind::None;

	/** Dégâts d'un coup (corps à corps). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat", meta = (EditCondition = "WeaponKind == ESelvaWeaponKind::Melee"))
	float MeleeDamage = 20.f;

	/** Allonge depuis les yeux (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat", meta = (EditCondition = "WeaponKind == ESelvaWeaponKind::Melee"))
	float MeleeRange = 220.f;

	/** Durée d'un coup, donc cadence (s). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat", meta = (ClampMin = "0.2"))
	float AttackInterval = 0.6f;

	/** Endurance coûtée par coup ou par tir. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat")
	float StaminaCost = 8.f;

	/** Efficacité sur les arbres (1 = hache, 0 = ne coupe pas). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat")
	float ChopFactor = 0.f;

	/** Munition : dégâts d'une flèche tirée arc bandé à fond. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat")
	float ProjectileDamage = 0.f;

	/** Arc : multiplie la vitesse et les dégâts des flèches (arc à poulies 1,4). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat", meta = (EditCondition = "WeaponKind == ESelvaWeaponKind::Bow"))
	float BowPower = 1.f;

	/** Arc : chance de retrouver la flèche plantée dans le décor (arc à poulies : presque toujours). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat", meta = (EditCondition = "WeaponKind == ESelvaWeaponKind::Bow"))
	float ArrowRecoverChance = 0.75f;

	/** Arme à feu, fusil-harpon : munition consommée à chaque tir. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat")
	FName AmmoId;

	/** Arme à feu : portée (cm) et dispersion (degrés). Tir automatique tant qu'on maintient. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat", meta = (EditCondition = "WeaponKind == ESelvaWeaponKind::Firearm"))
	float FireRange = 8000.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat", meta = (EditCondition = "WeaponKind == ESelvaWeaponKind::Firearm"))
	float Spread = 1.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat", meta = (EditCondition = "WeaponKind == ESelvaWeaponKind::Firearm"))
	bool bAutomatic = false;

	/** Arme à feu : clic droit vise à la lunette (champ de vision en degrés, 0 : pas de lunette). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat", meta = (EditCondition = "WeaponKind == ESelvaWeaponKind::Firearm"))
	float ScopeFov = 0.f;

	// --- Combat approfondi (coup chargé, parade, usure) ------------------------------------------
	/** Coup chargé (clic maintenu) : multiplicateurs des dégâts, de l'endurance et de la durée du coup. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat|Coup chargé")
	float HeavyDamageMult = 1.8f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat|Coup chargé")
	float HeavyStaminaMult = 2.2f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat|Coup chargé")
	float HeavySpeedMult = 1.4f;

	/** Recul infligé par un coup chargé (cm/s). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat|Coup chargé")
	float HeavyKnockback = 500.f;

	/** Parade (clic droit maintenu, arme de corps à corps) : part des dégâts arrêtée (0 à 1). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat|Parade", meta = (ClampMin = "0", ClampMax = "1"))
	float BlockReduction = 0.6f;

	/** Usure : coups ou tirs avant de casser (0 : inusable, ex. équipement de départ). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat|Usure", meta = (ClampMin = "0"))
	int32 MaxDurability = 0;

	/** Réparation (Q sur l'arme cassée) : objet consommé et nombre. Provisoire. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat|Usure")
	FName RepairItem;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat|Usure")
	int32 RepairCount = 1;

	/** Peut être examiné en main et tourné à la souris (pièces, objets d'histoire). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Utilisation")
	bool bInspectable = false;

	/** Document : Q l'ouvre en plein écran (croquis, notes), Q ou Échap le referme. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Utilisation")
	TSoftObjectPtr<UTexture2D> ReadImage;

	// --- Apparence -----------------------------------------------------------------------------
	/** Maillage au sol et en inspection. Vide : forme simple du moteur (WorldScale, WorldColor). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Apparence")
	TSoftObjectPtr<UStaticMesh> WorldMesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Apparence")
	FVector WorldScale = FVector(0.2f);

	/** Taille visée (cm, plus grande dimension) du vrai maillage au sol ; 0 : WorldScale tel quel. La forme
	 *  de repli garde WorldScale, si bien qu'un pack absent du projet ne fausse pas la taille. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Apparence")
	float WorldMeshFitSize = 0.f;
	/** Pose du maillage au sol et en inspection (objet couché sur le côté...). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Apparence")
	FRotator WorldRotation = FRotator::ZeroRotator;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Apparence")
	FLinearColor WorldColor = FLinearColor(0.5f, 0.5f, 0.5f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Apparence")
	TSoftObjectPtr<UTexture2D> Icon;

	/** Maillage chargé (WorldMesh, sinon forme de repli). */
	UStaticMesh* LoadMesh() const;

	bool IsUsable() const { return FoodValue > 0.f || WaterValue > 0.f || HealValue > 0.f || bInspectable || bActivatable || !ReadImage.IsNull() || WeaponKind != ESelvaWeaponKind::None; }
	bool IsCookable() const { return !CookedVersion.IsNone(); }

	virtual FPrimaryAssetId GetPrimaryAssetId() const override { return FPrimaryAssetId(TEXT("SelvaItem"), ItemId); }

	/** Forme de repli quand WorldMesh est vide (chemin d'une forme du moteur). */
	FString FallbackShapePath;
};

namespace SelvaItems
{
	/** Définition de l'objet, ou nullptr si inconnu. Utilisable sur client et serveur. */
	SELVA_API const USelvaItemDefinition* Find(FName ItemId);

	/** Toutes les définitions connues (assets + défauts en code). */
	SELVA_API void GetAll(TArray<const USelvaItemDefinition*>& Out);

	/** Identifiants des objets de base. */
	namespace Ids
	{
		inline const FName Log(TEXT("Log"));
		inline const FName Stone(TEXT("Stone"));
		inline const FName Pebble(TEXT("Pebble"));
		inline const FName Stick(TEXT("Stick"));
		inline const FName Berries(TEXT("Berries"));
		inline const FName Meat(TEXT("CookedMeat"));
		inline const FName RawMeat(TEXT("RawMeat"));
		inline const FName SpoiledMeat(TEXT("SpoiledMeat"));
		inline const FName DriedMeat(TEXT("DriedMeat"));
		inline const FName Arrow(TEXT("Arrow"));
		inline const FName Lighter(TEXT("Lighter"));
		inline const FName Knife(TEXT("Knife"));
		inline const FName Gps(TEXT("Gps"));
		inline const FName Water(TEXT("WaterBottle"));
		inline const FName Meds(TEXT("Meds"));
		inline const FName Ammo(TEXT("PistolAmmo"));
		inline const FName Battery(TEXT("Battery"));
		inline const FName Axe(TEXT("Axe"));
		inline const FName Coin1(TEXT("Coin_1"));
		inline const FName Coin2(TEXT("Coin_2"));
		inline const FName Coin3(TEXT("Coin_3"));
		inline const FName Coin4(TEXT("Coin_4"));
		// Fabrication et cuisson.
		inline const FName Vine(TEXT("Vine"));
		inline const FName Leaf(TEXT("Leaf"));
		inline const FName Bone(TEXT("Bone"));
		inline const FName Cloth(TEXT("Cloth"));
		inline const FName Coconut(TEXT("Coconut"));
		inline const FName Rope(TEXT("Rope"));
		inline const FName Spear(TEXT("Spear"));
		inline const FName Bow(TEXT("Bow"));
		inline const FName BoneArrow(TEXT("BoneArrow"));
		inline const FName Club(TEXT("BoneClub"));
		inline const FName StoneAxe(TEXT("StoneAxe"));
		inline const FName Torch(TEXT("Torch"));
		inline const FName Canteen(TEXT("Canteen"));
		inline const FName CanteenFull(TEXT("CanteenFull"));
		inline const FName Bandage(TEXT("Bandage"));
		inline const FName BurntMeat(TEXT("BurntMeat"));
		// Chasse.
		inline const FName Hide(TEXT("Hide"));
		// Outils de grotte (verrous ASelvaGate).
		inline const FName Pickaxe(TEXT("Pickaxe"));
		inline const FName IceAxe(TEXT("IceAxe"));
		inline const FName OxygenTank(TEXT("OxygenTank"));
		inline const FName BigOxygenTank(TEXT("BigOxygenTank"));
		// Équipement (USelvaEquipmentComponent, specs/equipement-objets.md).
		inline const FName Sled(TEXT("Sled"));
		inline const FName BigBackpack(TEXT("BigBackpack"));
		inline const FName Vest(TEXT("BallisticVest"));
		inline const FName ArmorPlate(TEXT("ArmorPlate"));
		inline const FName HarpoonGun(TEXT("HarpoonGun"));
		inline const FName Harpoon(TEXT("Harpoon"));
		inline const FName RawFish(TEXT("RawFish"));
		inline const FName CookedFish(TEXT("CookedFish"));
		inline const FName Grapple(TEXT("Grapple"));
		inline const FName Flamethrower(TEXT("Flamethrower"));
		inline const FName FuelCan(TEXT("FuelCan"));
		inline const FName CompoundBow(TEXT("CompoundBow"));
		inline const FName TemplarSword(TEXT("TemplarSword"));
		inline const FName Famas(TEXT("Famas"));
		inline const FName RifleAmmo(TEXT("RifleAmmo"));
		inline const FName SniperRifle(TEXT("SniperRifle"));
		inline const FName SniperAmmo(TEXT("SniperAmmo"));
		// Cache de la cascade (specs/cache-cascade-piolet.md).
		inline const FName MedKit(TEXT("MedKit"));
		inline const FName Silencer(TEXT("PistolSilencer"));
		// Grotte G1
		inline const FName Headlamp(TEXT("Headlamp"));
		inline const FName BunkerSketch(TEXT("BunkerSketch"));
		// Butin ajouté avec les vrais modèles (SelvaPropVisuals).
		inline const FName Machete(TEXT("Machete"));
		inline const FName Pistol(TEXT("Pistol"));
		inline const FName CannedFood(TEXT("CannedFood"));
	}
}
