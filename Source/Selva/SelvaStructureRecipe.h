// Selva - recette de structure (abri, feu de camp, mur, plateforme...), pilotée par les données.
//
// Une recette est un Data Asset : nom, liste ORDONNÉE de pièces (chaque pièce = un ou plusieurs
// maillages avec leur transform, et la ressource qu'il faut apporter pour la rendre solide),
// et des règles de pose. Le coût total se déduit des pièces : une seule source de vérité.
// Ajouter une structure = créer un nouvel asset de ce type (dans /Game, n'importe où) : le catalogue
// (SelvaBuildCatalog) le trouve tout seul et le range dans le livre de construction selon Category.
// Des recettes par défaut existent aussi en code (mur, plancher, porte, râtelier, couchage...) ; un
// asset de même RecipeId les remplace. Sur le réseau, seule la RecipeId circule.
//
// Repère local de la structure : X = face avant (tournée vers le joueur qui pose), Z = haut,
// origine au sol au centre de l'emprise.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "SelvaResources.h"
#include "SelvaStructureRecipe.generated.h"

class UStaticMesh;

/** Onglet du livre de construction. */
UENUM(BlueprintType)
enum class ESelvaBuildCategory : uint8
{
	Shelter     UMETA(DisplayName = "Abris"),
	WallsFloors UMETA(DisplayName = "Murs et sols"),
	FireRest    UMETA(DisplayName = "Feu et repos"),
	Storage     UMETA(DisplayName = "Stockage"),
	Defense     UMETA(DisplayName = "Défenses"),
};

/** Rôle d'une structure terminée (ce que fait E dessus). */
UENUM(BlueprintType)
enum class ESelvaStructureFunction : uint8
{
	None,
	Fire    UMETA(DisplayName = "Feu (lumière)"),
	Bed     UMETA(DisplayName = "Couchage (repos)"),
	Storage UMETA(DisplayName = "Stockage (ranger / prendre)"),
	Door    UMETA(DisplayName = "Porte (ouvrir / fermer)"),
	// Construction v2 (USelvaStructureStateComponent) : valeurs ajoutées à la fin, ne pas réordonner.
	Chest       UMETA(DisplayName = "Coffre (objets partagés)"),
	DryingRack  UMETA(DisplayName = "Séchoir à viande"),
	WaterCollector UMETA(DisplayName = "Récupérateur d'eau de pluie"),
	Spikes      UMETA(DisplayName = "Pieux défensifs (blessent au contact)"),
	Trap        UMETA(DisplayName = "Piège"),
};

/** Sorte de piège (Function == Trap). */
UENUM(BlueprintType)
enum class ESelvaTrapKind : uint8
{
	Snare       UMETA(DisplayName = "Collet (petit gibier)"),
	SpringSpike UMETA(DisplayName = "Pieux à ressort (gibier, créatures)"),
	MutantCage  UMETA(DisplayName = "Piège à mutant (immobilise)"),
};

/**
 * Rôle d'aimantation : quelles structures s'accrochent les unes aux autres (grille de 3 m).
 *  - Foundation : se pose au sol (ou contre une autre fondation, au même niveau) ; offre ses 4 bords
 *    (murs, portails), ses 4 voisines et son dessus (escalier).
 *  - Wall : sur un bord de fondation ou de plancher d'étage, ou sur un autre mur ; offre son sommet
 *    (mur au-dessus) et, de chaque côté, la place d'un plancher d'étage.
 *  - Floor : plancher d'étage, posé sur un sommet de mur ou contre un autre plancher ; offre comme
 *    une fondation ses bords, ses voisins et son dessus.
 *  - Stairs : sur le dessus d'une fondation ou d'un plancher, dans l'un des 4 sens.
 *  - Edge : portail ou porte, sur un bord (comme un mur), sans rien offrir au-dessus.
 */
UENUM(BlueprintType)
enum class ESelvaSnapRole : uint8
{
	None,
	Foundation,
	Wall,
	Floor,
	Stairs,
	Edge,
};

/** Un maillage d'une pièce. */
USTRUCT(BlueprintType)
struct FSelvaPieceMesh
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Construction")
	TObjectPtr<UStaticMesh> Mesh;

	/** Transform relative à l'origine de la structure. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Construction")
	FTransform Transform;

	/** Couleur une fois construite (matériau simple du prototype). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Construction")
	FLinearColor Color = FLinearColor(0.2f, 0.11f, 0.05f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Construction")
	float Roughness = 0.9f;
};

/** Une pièce : devient solide quand Amount unités de Resource ont été apportées. */
USTRUCT(BlueprintType)
struct FSelvaStructurePiece
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Construction")
	FName Name;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Construction")
	TArray<FSelvaPieceMesh> Meshes;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Construction")
	ESelvaResource Resource = ESelvaResource::Log;

	/** 0 = pièce gratuite, construite dès la pose du plan (ex. marquage au sol). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Construction", meta = (ClampMin = "0"))
	int32 Amount = 1;

	/** Battant de porte : tourne autour de DoorHinge quand la porte (terminée) s'ouvre. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Construction")
	bool bDoorLeaf = false;

	/** Battant droit d'un portail double : charnière et angle en miroir (Y et lacet opposés). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Construction")
	bool bDoorLeafRight = false;
};

UCLASS(BlueprintType)
class SELVA_API USelvaStructureRecipe : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Identifiant stable (réseau, sauvegardes). Vide : nom de l'asset sans le préfixe « DA_Structure_ ». */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Construction")
	FName RecipeId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Construction")
	FText DisplayName;

	/** Une ligne affichée dans le livre de construction. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Construction", meta = (MultiLine = true))
	FText Description;

	/** Onglet du livre de construction, puis ordre dans l'onglet (croissant). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Construction")
	ESelvaBuildCategory Category = ESelvaBuildCategory::Shelter;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Construction")
	int32 SortOrder = 0;

	// --- Fonction une fois terminée --------------------------------------------------------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Fonction")
	ESelvaStructureFunction Function = ESelvaStructureFunction::None;

	/** Stockage : ressource rangée et nombre maximum d'unités. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Fonction", meta = (EditCondition = "Function == ESelvaStructureFunction::Storage"))
	ESelvaResource StorageResource = ESelvaResource::Log;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Fonction", meta = (ClampMin = "1", EditCondition = "Function == ESelvaStructureFunction::Storage"))
	int32 StorageCapacity = 12;

	/** Stockage : position (repère de la structure) de la première unité rangée, et pas entre deux unités (X, Y) et entre deux couches (Z). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Fonction", meta = (EditCondition = "Function == ESelvaStructureFunction::Storage"))
	FVector StorageOrigin = FVector(0.f, -32.f, 20.f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Fonction", meta = (EditCondition = "Function == ESelvaStructureFunction::Storage"))
	FVector StorageStep = FVector(0.f, 32.f, 28.f);

	/** Stockage : unités par couche. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Fonction", meta = (ClampMin = "1", EditCondition = "Function == ESelvaStructureFunction::Storage"))
	int32 StoragePerLayer = 3;

	/** Porte : axe vertical de rotation des battants (repère de la structure) et angle d'ouverture. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Fonction", meta = (EditCondition = "Function == ESelvaStructureFunction::Door"))
	FVector DoorHinge = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Fonction", meta = (EditCondition = "Function == ESelvaStructureFunction::Door"))
	float DoorOpenYaw = -100.f;

	/** Piège : sorte, rayon de déclenchement (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Fonction", meta = (EditCondition = "Function == ESelvaStructureFunction::Trap"))
	ESelvaTrapKind TrapKind = ESelvaTrapKind::Snare;

	/** Coffre : poids maximum (kg) ; séchoir : morceaux ; récupérateur : gorgées. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Fonction")
	float ContainerCapacity = 0.f;

	/** Points de vie de la structure terminée (0 = calculé d'après le coût). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Construction")
	float MaxHealth = 0.f;

	/** Aimantation (voir ESelvaSnapRole) et hauteur du dessus / du sommet (cm, repère de la structure). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Pose")
	ESelvaSnapRole SnapRole = ESelvaSnapRole::None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Pose")
	float SnapTopZ = 0.f;

	/** Pièces terminées traversables par les personnages (pièges : la proie doit pouvoir y entrer). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Construction")
	bool bWalkThrough = false;

	/** Points de vie effectifs (MaxHealth, ou 60 par bûche, 12 par bâton, 25 par pierre, 10 par corde). */
	float GetMaxHealth() const;

	/** Ressource qui répare (la plus utilisée du coût). */
	ESelvaResource GetRepairResource() const;

	/** Pièces dans l'ordre de construction. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Construction")
	TArray<FSelvaStructurePiece> Pieces;

	// --- Règles de pose ------------------------------------------------------------------

	/** Demi-dimensions de l'emprise (boîte testée contre les obstacles), en cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Pose")
	FVector FootprintExtent = FVector(150.f, 150.f, 100.f);

	/** Décalage du centre de l'emprise dans le repère de la structure (Z ignoré). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Pose")
	FVector FootprintOffset = FVector::ZeroVector;

	/** Distance de pose devant le joueur, et distance maximale acceptée (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Pose")
	float PlaceDistance = 380.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Pose")
	float MaxPlaceDistance = 600.f;

	/** Pente maximale du sol (degrés) et écart de hauteur toléré entre les coins (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Pose")
	float MaxSlopeDegrees = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Pose")
	float MaxHeightVariation = 40.f;

	/** Pas de rotation (molette) en degrés. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Pose")
	float RotationStep = 15.f;

	/** Identifiant utilisé sur le réseau (RecipeId, ou nom de l'asset sans « DA_Structure_ »). */
	FName GetRecipeId() const;

	/** Coût total, déduit des pièces. */
	TArray<FSelvaResourceAmount> GetTotalCost() const;
	int32 GetTotalCost(ESelvaResource Resource) const;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;
};
