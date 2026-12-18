// Selva - recette de structure.

#include "SelvaStructureRecipe.h"

TArray<FSelvaResourceAmount> USelvaStructureRecipe::GetTotalCost() const
{
	TArray<FSelvaResourceAmount> Cost;
	for (const FSelvaStructurePiece& Piece : Pieces)
	{
		if (Piece.Amount <= 0)
		{
			continue;
		}
		FSelvaResourceAmount* Entry = Cost.FindByPredicate([&](const FSelvaResourceAmount& A) { return A.Resource == Piece.Resource; });
		if (!Entry)
		{
			Entry = &Cost.AddDefaulted_GetRef();
			Entry->Resource = Piece.Resource;
		}
		Entry->Count += Piece.Amount;
	}
	return Cost;
}

int32 USelvaStructureRecipe::GetTotalCost(ESelvaResource Resource) const
{
	int32 Total = 0;
	for (const FSelvaStructurePiece& Piece : Pieces)
	{
		if (Piece.Resource == Resource)
		{
			Total += FMath::Max(0, Piece.Amount);
		}
	}
	return Total;
}

FName USelvaStructureRecipe::GetRecipeId() const
{
	if (!RecipeId.IsNone())
	{
		return RecipeId;
	}
	FString Name = GetName();
	Name.RemoveFromStart(TEXT("DA_Structure_"));
	return FName(*Name);
}

FPrimaryAssetId USelvaStructureRecipe::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(TEXT("SelvaStructure"), GetFName());
}

float USelvaStructureRecipe::GetMaxHealth() const
{
	if (MaxHealth > 0.f)
	{
		return MaxHealth;
	}
	float Health = 0.f;
	for (const FSelvaResourceAmount& Cost : GetTotalCost())
	{
		switch (Cost.Resource)
		{
		case ESelvaResource::Log: Health += 60.f * Cost.Count; break;
		case ESelvaResource::Stick: Health += 12.f * Cost.Count; break;
		case ESelvaResource::Stone: Health += 25.f * Cost.Count; break;
		case ESelvaResource::Rope: Health += 10.f * Cost.Count; break;
		case ESelvaResource::Rock: Health += 70.f * Cost.Count; break;
		case ESelvaResource::Pebble: Health += 4.f * Cost.Count; break;
		default: break;
		}
	}
	return FMath::Max(50.f, Health);
}

ESelvaResource USelvaStructureRecipe::GetRepairResource() const
{
	ESelvaResource Best = ESelvaResource::Log;
	int32 BestCount = -1;
	for (const FSelvaResourceAmount& Cost : GetTotalCost())
	{
		if (Cost.Count > BestCount)
		{
			BestCount = Cost.Count;
			Best = Cost.Resource;
		}
	}
	return Best;
}
