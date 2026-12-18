// Selva - recettes de fabrication (voir l'en-tête).

#include "SelvaCraftRecipe.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaLog.h"
#include "SelvaResources.h"
#include "SelvaSled.h"
#include "EngineUtils.h"

FString USelvaCraftRecipe::GetName() const
{
	if (!DisplayName.IsEmpty())
	{
		return DisplayName.ToString();
	}
	const USelvaItemDefinition* Def = SelvaItems::Find(ResultId);
	FString Name = Def ? Def->DisplayName.ToString() : ResultId.ToString();
	return ResultCount > 1 ? FString::Printf(TEXT("%s ×%d"), *Name, ResultCount) : Name;
}

FString USelvaCraftRecipe::GetDescriptionText() const
{
	if (!Description.IsEmpty())
	{
		return Description.ToString();
	}
	const USelvaItemDefinition* Def = SelvaItems::Find(ResultId);
	return Def ? Def->Description.ToString() : FString();
}

namespace
{
	TMap<FName, TObjectPtr<USelvaCraftRecipe>>& RecipeCatalog()
	{
		static TMap<FName, TObjectPtr<USelvaCraftRecipe>> Map;
		return Map;
	}

	void BuildRecipeCatalog()
	{
		TMap<FName, TObjectPtr<USelvaCraftRecipe>>& Map = RecipeCatalog();
		if (Map.Num() > 0)
		{
			return;
		}
		using namespace SelvaItems;
		int32 Order = 0;
		struct FIngredient { FName Id; int32 Count; };
		auto Add = [&Map, &Order](FName Id, ESelvaCraftCategory Category, FName Result, int32 ResultCount,
			std::initializer_list<FIngredient> Ingredients, const TCHAR* Desc = nullptr)
		{
			USelvaCraftRecipe* Recipe = NewObject<USelvaCraftRecipe>(GetTransientPackage(), *FString::Printf(TEXT("SelvaCraft_%s"), *Id.ToString()));
			Recipe->AddToRoot();
			Recipe->RecipeId = Id;
			Recipe->Category = Category;
			Recipe->SortOrder = Order++;
			Recipe->ResultId = Result;
			Recipe->ResultCount = ResultCount;
			if (Desc)
			{
				Recipe->Description = FText::FromString(Desc);
			}
			for (const FIngredient& Ingredient : Ingredients)
			{
				FSelvaItemAmount& Amount = Recipe->Ingredients.AddDefaulted_GetRef();
				Amount.ItemId = Ingredient.Id;
				Amount.Count = Ingredient.Count;
			}
			Map.Add(Id, Recipe);
		};

		// Armes : de la lance de départ à l'arc, munitions en lots.
		Add(TEXT("Spear"), ESelvaCraftCategory::Weapons, Ids::Spear, 1, { { Ids::Stick, 2 }, { Ids::Stone, 1 }, { Ids::Vine, 1 } },
			TEXT("Un bâton, une pierre taillée, une liane. Pour chasser, pêcher et se défendre."));
		Add(TEXT("BoneClub"), ESelvaCraftCategory::Weapons, Ids::Club, 1, { { Ids::Stick, 1 }, { Ids::Bone, 3 }, { Ids::Vine, 1 } },
			TEXT("Des os liés au bout d'un bâton : lourd et brutal."));
		Add(TEXT("Bow"), ESelvaCraftCategory::Weapons, Ids::Bow, 1, { { Ids::Stick, 2 }, { Ids::Rope, 1 } },
			TEXT("Un bois souple et une corde tendue. Tire des flèches."));
		Add(TEXT("Arrows"), ESelvaCraftCategory::Weapons, Ids::Arrow, 5, { { Ids::Stick, 2 }, { Ids::Stone, 1 } },
			TEXT("Cinq flèches à pointe de pierre."));
		Add(TEXT("PebbleArrows"), ESelvaCraftCategory::Weapons, Ids::Arrow, 3, { { Ids::Stick, 2 }, { Ids::Pebble, 3 } },
			TEXT("Trois flèches à pointe de caillou éclaté : moins bonnes qu'avec une pierre, mais les cailloux traînent partout."));
		Add(TEXT("BoneArrows"), ESelvaCraftCategory::Weapons, Ids::BoneArrow, 5, { { Ids::Stick, 2 }, { Ids::Bone, 1 } },
			TEXT("Cinq flèches à pointe d'os, plus perçantes."));

		// Outils.
		Add(TEXT("StoneAxe"), ESelvaCraftCategory::Tools, Ids::StoneAxe, 1, { { Ids::Stick, 1 }, { Ids::Stone, 2 }, { Ids::Rope, 1 } });
		Add(TEXT("Torch"), ESelvaCraftCategory::Tools, Ids::Torch, 1, { { Ids::Stick, 1 }, { Ids::Cloth, 1 } },
			TEXT("Un bâton et un chiffon. Q : l'allumer, trois minutes de lumière."));
		// Traîneau : 4 bûches portées et une corde, posé au sol devant soi (ASelvaSled).
		Add(TEXT("Sled"), ESelvaCraftCategory::Tools, Ids::Sled, 1, { { Ids::Rope, 1 } },
			TEXT("Quatre bûches portées et une corde (deux allers-retours). F : le tirer. Porte 8 bûches ou un gros gibier."));
		Map[TEXT("Sled")]->LogCost = 4;
		Map[TEXT("Sled")]->PlacedActorClass = ASelvaSled::StaticClass();

		// Survie.
		Add(TEXT("Canteen"), ESelvaCraftCategory::Survival, Ids::Canteen, 1, { { Ids::Coconut, 1 }, { Ids::Vine, 1 } },
			TEXT("Une noix de coco vidée et une anse en liane. Se remplit à la rivière (Q les pieds dans l'eau)."));
		Add(TEXT("Bandage"), ESelvaCraftCategory::Survival, Ids::Bandage, 1, { { Ids::Cloth, 2 } },
			TEXT("Deux bandes de tissu. Soigne un peu."));

		// Matériaux.
		Add(TEXT("Rope"), ESelvaCraftCategory::Materials, Ids::Rope, 1, { { Ids::Vine, 3 } },
			TEXT("Trois lianes tressées. Sert à l'arc et à la hache."));

		// Les Data Assets du projet remplacent les recettes en code de même RecipeId.
		IAssetRegistry& Registry = FAssetRegistryModule::GetRegistry();
		TArray<FAssetData> Assets;
		Registry.GetAssetsByClass(USelvaCraftRecipe::StaticClass()->GetClassPathName(), Assets, true);
		for (const FAssetData& Asset : Assets)
		{
			if (USelvaCraftRecipe* Loaded = Cast<USelvaCraftRecipe>(Asset.GetAsset()))
			{
				if (!Loaded->RecipeId.IsNone() && !Loaded->ResultId.IsNone())
				{
					Loaded->AddToRoot();
					Map.Add(Loaded->RecipeId, Loaded);
				}
			}
		}
	}
}

const USelvaCraftRecipe* SelvaCrafting::Find(FName RecipeId)
{
	BuildRecipeCatalog();
	const TObjectPtr<USelvaCraftRecipe>* Found = RecipeCatalog().Find(RecipeId);
	return Found ? Found->Get() : nullptr;
}

void SelvaCrafting::GetAll(TArray<const USelvaCraftRecipe*>& Out)
{
	BuildRecipeCatalog();
	for (const TPair<FName, TObjectPtr<USelvaCraftRecipe>>& Pair : RecipeCatalog())
	{
		Out.Add(Pair.Value);
	}
	Out.Sort([](const USelvaCraftRecipe& A, const USelvaCraftRecipe& B)
	{
		return A.Category != B.Category ? A.Category < B.Category : A.SortOrder < B.SortOrder;
	});
}

FString SelvaCrafting::GetCategoryName(ESelvaCraftCategory Category)
{
	switch (Category)
	{
	case ESelvaCraftCategory::Weapons: return TEXT("Armes");
	case ESelvaCraftCategory::Tools: return TEXT("Outils");
	case ESelvaCraftCategory::Survival: return TEXT("Survie");
	case ESelvaCraftCategory::Materials: return TEXT("Matériaux");
	default: return TEXT("?");
	}
}

int32 SelvaCrafting::CountNearbyLogs(const AActor* Around, TArray<ASelvaLog*>* OutLogs)
{
	const UWorld* World = Around ? Around->GetWorld() : nullptr;
	if (!World)
	{
		return 0;
	}
	int32 Count = 0;
	for (TActorIterator<ASelvaLog> It(const_cast<UWorld*>(World)); It; ++It)
	{
		if (IsValid(*It) && !It->IsActorBeingDestroyed() && FVector::Dist(It->GetActorLocation(), Around->GetActorLocation()) <= NearbyLogRadius)
		{
			++Count;
			if (OutLogs)
			{
				OutLogs->Add(*It);
			}
		}
	}
	return Count;
}

int32 SelvaCrafting::GetCarriedLogs(const USelvaInventoryComponent* Inventory)
{
	const APawn* Pawn = Inventory ? Cast<APawn>(Inventory->GetOwner()) : nullptr;
	const ISelvaResourceHolder* Holder = Pawn ? Cast<ISelvaResourceHolder>(Pawn->GetPlayerState()) : nullptr;
	return Holder ? Holder->GetResourceCount(ESelvaResource::Log) : 0;
}

int32 SelvaCrafting::CountPossible(const USelvaCraftRecipe* Recipe, const USelvaInventoryComponent* Inventory)
{
	if (!Recipe || !Inventory || (Recipe->Ingredients.IsEmpty() && Recipe->LogCost <= 0))
	{
		return 0;
	}
	int32 Times = MAX_int32;
	for (const FSelvaItemAmount& Ingredient : Recipe->Ingredients)
	{
		Times = FMath::Min(Times, Inventory->CountOf(Ingredient.ItemId) / FMath::Max(1, Ingredient.Count));
	}
	if (Recipe->LogCost > 0)
	{
		// Bûches portées à bras, plus celles posées aux pieds du joueur (on n'en porte que deux).
		const int32 Logs = GetCarriedLogs(Inventory) + SelvaCrafting::CountNearbyLogs(Inventory->GetOwner());
		Times = FMath::Min(Times, Logs / Recipe->LogCost);
	}
	return Times;
}

ESelvaCraftCheck SelvaCrafting::Check(const USelvaCraftRecipe* Recipe, const USelvaInventoryComponent* Inventory)
{
	const USelvaItemDefinition* Result = Recipe ? SelvaItems::Find(Recipe->ResultId) : nullptr;
	const bool bPlaced = Recipe && Recipe->PlacedActorClass;
	if (!Result || !Inventory || (Result->bCarriedInHands && !bPlaced))
	{
		return ESelvaCraftCheck::Invalid;
	}
	if (CountPossible(Recipe, Inventory) <= 0)
	{
		return ESelvaCraftCheck::MissingIngredients;
	}
	if (bPlaced)
	{
		return ESelvaCraftCheck::Ok; // posé au sol : ni poids ni place dans le sac
	}
	if (Result->bUnique && Inventory->CountOf(Result->ItemId) > 0)
	{
		return ESelvaCraftCheck::TooHeavy;
	}
	// Poids après fabrication : on retire les ingrédients, on ajoute le résultat.
	float Delta = Result->Weight * Recipe->ResultCount;
	for (const FSelvaItemAmount& Ingredient : Recipe->Ingredients)
	{
		if (const USelvaItemDefinition* Def = SelvaItems::Find(Ingredient.ItemId))
		{
			Delta -= Def->Weight * Ingredient.Count;
		}
	}
	if (Delta > 0.f && Inventory->GetCurrentWeight() + Delta > Inventory->GetMaxWeight() + KINDA_SMALL_NUMBER)
	{
		return ESelvaCraftCheck::TooHeavy;
	}
	return ESelvaCraftCheck::Ok;
}
