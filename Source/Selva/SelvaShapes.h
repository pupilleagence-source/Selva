// Selva - outils pour les formes provisoires (prototype S0).
//
// Tout le visuel du prototype utilise les formes de base du moteur (/Engine/BasicShapes)
// colorées via le paramètre « Color » de BasicShapeMaterial. Aucun asset externe.

#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UMaterialInstanceDynamic;
class UPrimitiveComponent;
class UStaticMesh;

namespace SelvaShapes
{
	// Chemins des formes du moteur (cylindre, cube, sphère, cône : 100 cm, pivot au centre ; plan : 100x100 cm).
	inline const TCHAR* CylinderPath = TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
	inline const TCHAR* CubePath = TEXT("/Engine/BasicShapes/Cube.Cube");
	inline const TCHAR* SpherePath = TEXT("/Engine/BasicShapes/Sphere.Sphere");
	inline const TCHAR* ConePath = TEXT("/Engine/BasicShapes/Cone.Cone");
	inline const TCHAR* PlanePath = TEXT("/Engine/BasicShapes/Plane.Plane");
	inline const TCHAR* BaseMaterialPath = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
	// Matériau translucide non éclairé créé dans le projet (paramètres « Color » et « Opacity »),
	// avec repli sur le fil de fer du moteur s'il est absent.
	inline const TCHAR* GhostMaterialPath = TEXT("/Game/Materials/M_SelvaGhost.M_SelvaGhost");
	inline const TCHAR* GhostFallbackMaterialPath = TEXT("/Engine/EngineDebugMaterials/WireframeMaterial.WireframeMaterial");

	/**
	 * Applique une couleur unie à tous les matériaux d'un composant
	 * (instance dynamique de BasicShapeMaterial, réutilisée si déjà présente).
	 */
	SELVA_API void ApplyColor(UPrimitiveComponent* Component, const FLinearColor& Color, float Roughness = 0.8f);

	/** Applique le matériau « fantôme » translucide (aperçus et plans de construction). */
	SELVA_API void ApplyGhost(UPrimitiveComponent* Component, const FLinearColor& Color = FLinearColor(0.55f, 0.8f, 1.f), float Opacity = 0.25f);
}
