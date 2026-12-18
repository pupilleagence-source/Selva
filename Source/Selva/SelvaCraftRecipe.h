// Selva - recettes de fabrication (Data Asset) et catalogue.
//
// Une recette transforme des objets de l'inventaire (bâtons, pierres, lianes, os, tissu...) en un
// objet fabriqué (lance, arc, flèches, torche, gourde, bandage...). Elle est décrite par un
// USelvaCraftRecipe (Data Asset : clic droit > Divers > Data Asset > SelvaCraftRecipe) ou par une
// recette par défaut créée en code ; un Data Asset de même RecipeId remplace la version en code.
// Sur le réseau, seul RecipeId circule (SelvaCrafting::Find le résout des deux côtés).
//
// La fabrication se fait dans le menu de fabrication (V), voir USelvaCraftingComponent.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "SelvaCraftRecipe.generated.h"

class USelvaInventoryComponent;
class ASelvaLog;

UENUM(BlueprintType)
enum class ESelvaCraftCategory : uint8
{
	Weapons   UMETA(DisplayName = "Armes"),
	Tools     UMETA(DisplayName = "Outils"),
	Survival  UMETA(DisplayName = "Survie"),
	Materials UMETA(DisplayName = "Matériaux"),
};

/** Une quantité d'un objet d'inventaire. */
USTRUCT(BlueprintType)
struct FSelvaItemAmount
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Selva|Fabrication")
	FName ItemId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Selva|Fabrication", meta = (ClampMin = "1"))
	int32 Count = 1;
};

UCLASS(BlueprintType)
class SELVA_API USelvaCraftRecipe : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Identifiant unique et stable (réseau). Ex. "Spear". */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Recette")
	FName RecipeId;

	/** Nom affiché ; vide : nom de l'objet obtenu. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Recette")
	FText DisplayName;

	/** Description ; vide : description de l'objet obtenu. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Recette", meta = (MultiLine = true))
	FText Description;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Recette")
	ESelvaCraftCategory Category = ESelvaCraftCategory::Tools;

	/** Ordre dans la liste (croissant). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Recette")
	int32 SortOrder = 0;

	/** Ce qui est consommé. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Recette")
	TArray<FSelvaItemAmount> Ingredients;

	/** Ce qui est obtenu. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Recette")
	FName ResultId;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Recette", meta = (ClampMin = "1"))
	int32 ResultCount = 1;

	/** Bûches portées à bras consommées en plus des ingrédients (traîneau : 4). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Recette", meta = (ClampMin = "0"))
	int32 LogCost = 0;

	/**
	 * Objet trop grand pour le sac (traîneau) : la fabrication pose cet acteur au sol devant le
	 * joueur au lieu de remplir l'inventaire. Vide : objet d'inventaire (ResultId).
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Recette")
	TSubclassOf<AActor> PlacedActorClass;

	FString GetName() const;
	FString GetDescriptionText() const;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override { return FPrimaryAssetId(TEXT("SelvaCraftRecipe"), RecipeId); }
};

/** Pourquoi une recette n'est pas réalisable. */
enum class ESelvaCraftCheck : uint8
{
	Ok,
	MissingIngredients,
	TooHeavy,   // le résultat ne rentre pas (poids, objet unique déjà possédé)
	Invalid,
};

namespace SelvaCrafting
{
	/** Recette par identifiant (nullptr si inconnue). Client et serveur. */
	SELVA_API const USelvaCraftRecipe* Find(FName RecipeId);

	/** Toutes les recettes, triées par catégorie puis SortOrder. */
	SELVA_API void GetAll(TArray<const USelvaCraftRecipe*>& Out);

	SELVA_API FString GetCategoryName(ESelvaCraftCategory Category);

	/** Teste la recette avec cet inventaire (même calcul sur le client et le serveur). */
	SELVA_API ESelvaCraftCheck Check(const USelvaCraftRecipe* Recipe, const USelvaInventoryComponent* Inventory);

	/** Combien de fois la recette peut être faite avec ce qu'on porte (ingrédients et bûches portées). */
	SELVA_API int32 CountPossible(const USelvaCraftRecipe* Recipe, const USelvaInventoryComponent* Inventory);

	/** Bûches portées par le propriétaire de l'inventaire (PlayerState, répliqué à tous). */
	SELVA_API int32 GetCarriedLogs(const USelvaInventoryComponent* Inventory);

	/** Bûches posées au sol près du joueur, comptées pour une recette à bûches (traîneau). */
	inline constexpr float NearbyLogRadius = 400.f;
	SELVA_API int32 CountNearbyLogs(const AActor* Around, TArray<ASelvaLog*>* OutLogs = nullptr);
}
