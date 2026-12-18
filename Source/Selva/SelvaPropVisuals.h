// Selva - vrais modèles 3D des objets (remplacent les formes provisoires du moteur).
//
// Une table relie l'identifiant d'un objet (SelvaItems::Ids) à un maillage du projet, avec :
//  - la pose au sol (objet ramassable, inspection, feu de camp) ;
//  - la pose en main (USelvaCombatComponent) dans le repère de la prise de la hache de pompier :
//    manche le long de +Z, tranchant ou bouche du canon vers +X, la main en HeldGrip.
//
// Si le maillage manque (pack Fab pas installé sur la machine), l'objet garde sa forme provisoire :
// rien ne casse. Les modèles Poly Haven (CC0) sont dans le dépôt (Content/Props/PolyHaven) ; les
// modèles Fab sont dans Content/Fab, hors dépôt. Voir ASSETS.md.

#pragma once

#include "CoreMinimal.h"

class APawn;
class UMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;
class USceneComponent;
class USelvaItemDefinition;

struct FSelvaPropVisual
{
	FName ItemId;
	/** Chemin complet du maillage (/Game/...). */
	const TCHAR* MeshPath = nullptr;
	/** Échelle du maillage (1 = taille réelle du modèle). */
	float Scale = 1.f;
	/** Pose au sol (objet couché sur le côté...). */
	FRotator GroundRotation = FRotator::ZeroRotator;
	/** En main : faux = garde les formes provisoires de USelvaCombatComponent. */
	bool bHeld = false;
	/** Position de l'origine du maillage et rotation, dans le repère de la main (voir HeldGrip). */
	FVector HeldLocation = FVector::ZeroVector;
	FRotator HeldRotation = FRotator::ZeroRotator;
	float HeldScale = 1.f;
	/** Teinte multipliée à la couleur (paramètre « Tint » de M_SelvaProp), blanc = aucune. */
	FLinearColor Tint = FLinearColor::White;
};

namespace SelvaPropVisuals
{
	/** Entrée de la table, ou nullptr. */
	SELVA_API const FSelvaPropVisual* Find(FName ItemId);

	/**
	 * Modèle de l'entrée s'il est installé sur cette machine (UStaticMesh ou USkeletalMesh, montré
	 * dans sa pose de référence), sinon nullptr (sans alerte).
	 */
	SELVA_API UObject* LoadModel(const FSelvaPropVisual& Visual);

	/** Comme LoadModel, mais tire une des variantes de l'objet (cailloux, bûches, os) selon Seed. */
	SELVA_API UObject* LoadModelVariant(const FSelvaPropVisual& Visual, uint32 Seed);

	/** Modèle tenu en main : le même qu'au sol, sauf exception (épée sortie de son fourreau). */
	SELVA_API UObject* LoadHeldModel(const FSelvaPropVisual& Visual);

	/** Boîte englobante locale d'un modèle (UStaticMesh ou USkeletalMesh). */
	SELVA_API FBox ModelBounds(const UObject* Model);

	/** Crée (sans l'enregistrer) le composant qui montre le modèle sous Parent. */
	SELVA_API UMeshComponent* CreateModelComponent(USceneComponent* Parent, UObject* Model);

	/** Catalogue d'objets : branche les vrais modèles présents (WorldMesh si statique, WorldScale, WorldRotation). */
	void ApplyToDefinition(USelvaItemDefinition* Def);

	/** Applique la teinte de l'entrée (pièces de couleurs différentes sur un même modèle). */
	SELVA_API void ApplyTint(UMeshComponent* Component, FName ItemId);

	/**
	 * Ajoute le vrai modèle tenu en main sous Root (repère de la main). Renvoie nullptr si l'objet
	 * n'a pas de modèle en main ou si le maillage manque : l'appelant garde alors ses formes.
	 */
	SELVA_API UMeshComponent* AddHeldModel(USceneComponent* Root, FName ItemId, bool bFirstPerson);

	/** Ajoute le vrai modèle de l'objet sous Root à la pose donnée (briquet tenu...), ou nullptr. */
	SELVA_API UMeshComponent* AddModel(USceneComponent* Root, FName ItemId, const FTransform& Pose, bool bFirstPerson);

	/** Réglage en jeu de la prise (commande « heldpose ») : HeldAt et HeldRot comme dans la table. */
	SELVA_API void DebugSetHeld(FName ItemId, const FVector& HeldAt, const FRotator& HeldRot, float HeldScale);

	/** Pose brute en main (origine et rotation dans le repère de la main), relevée par « heldsave ». */
	SELVA_API void DebugSetHeldRaw(FName ItemId, const FVector& Location, const FRotator& Rotation, float Scale);

	/** Journal des boîtes englobantes (repère du maillage, cm) des modèles de la table. */
	SELVA_API void LogBounds(const TArray<FString>& Ids);

	/** Commandes de test côté serveur : « propshow » pose tous les objets devant le joueur. */
	SELVA_API bool ServerDebugCommand(APawn* Pawn, const TArray<FString>& Parts);
}
