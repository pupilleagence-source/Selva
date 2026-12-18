// Selva - catalogue des structures constructibles (livre de construction).
//
// Sources, dans l'ordre :
//   1. Recettes par défaut créées en code (abri, feu de camp, mur, plancher, porte, râtelier à bûches,
//      couchage), faites de bûches, de bâtons et de pierres, avec le vrai modèle de bûche s'il est
//      présent dans le projet (sinon un cylindre du moteur).
//   2. Tous les Data Assets USelvaStructureRecipe du projet : un asset de même RecipeId remplace la
//      recette en code (DA_Structure_Abri remplace « Abri », DA_Structure_FeuDeCamp « FeuDeCamp »).
//
// Le catalogue est construit à la première demande, à l'identique sur le serveur et les clients :
// sur le réseau, seule la RecipeId circule (ASelvaBuildSite::RecipeId, Server_PlaceStructure).

#pragma once

#include "CoreMinimal.h"
#include "SelvaStructureRecipe.h"

class UStaticMesh;
class UPrimitiveComponent;

namespace SelvaBuild
{
	/** Recette par identifiant (nullptr si inconnue). */
	SELVA_API USelvaStructureRecipe* Find(FName RecipeId);

	/** Toutes les recettes, triées par onglet puis par ordre (ordre du livre). */
	SELVA_API const TArray<USelvaStructureRecipe*>& GetAll();

	/** Recettes d'un onglet du livre, dans l'ordre. */
	SELVA_API void GetCategory(ESelvaBuildCategory Category, TArray<USelvaStructureRecipe*>& Out);

	/** Nombre d'onglets et nom affiché d'un onglet. */
	constexpr int32 NumCategories = 5;
	SELVA_API FString GetCategoryName(ESelvaBuildCategory Category);

	/** Modèle de bûche du projet (Megascans) s'il existe, sinon le cylindre du moteur. */
	SELVA_API UStaticMesh* GetLogMesh();

	/**
	 * Transform qui étire un maillage le long d'un segment : son plus grand axe (Z en cas d'égalité,
	 * comme le cylindre du moteur) va de Start à End, et son épaisseur devient Diameter.
	 */
	SELVA_API FTransform FitAlong(const UStaticMesh* Mesh, const FVector& Start, const FVector& End, float Diameter);

	/** Couleur unie sur une forme du moteur ; un vrai modèle garde ses propres matériaux. */
	SELVA_API void ApplyLook(UPrimitiveComponent* Component, const UStaticMesh* Mesh, const FLinearColor& Color, float Roughness = 0.9f);

	/** Vrai si le maillage est une forme de base du moteur (/Engine/BasicShapes). */
	SELVA_API bool IsBasicShape(const UStaticMesh* Mesh);
}
