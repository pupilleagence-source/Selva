// Selva - outils pour les formes provisoires (prototype S0).

#include "SelvaShapes.h"

#include "Components/PrimitiveComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace SelvaShapes
{
	void ApplyColor(UPrimitiveComponent* Component, const FLinearColor& Color, float Roughness)
	{
		if (!Component)
		{
			return;
		}

		UMaterialInterface* BaseMaterial = LoadObject<UMaterialInterface>(nullptr, BaseMaterialPath);
		if (!BaseMaterial)
		{
			return;
		}

		const int32 NumMaterials = FMath::Max(1, Component->GetNumMaterials());
		for (int32 Index = 0; Index < NumMaterials; ++Index)
		{
			// Réutilise l'instance dynamique existante pour ne pas en recréer à chaque reconstruction.
			UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(Component->GetMaterial(Index));
			if (!MID || MID->Parent != BaseMaterial)
			{
				MID = UMaterialInstanceDynamic::Create(BaseMaterial, Component);
				Component->SetMaterial(Index, MID);
			}
			MID->SetVectorParameterValue(TEXT("Color"), Color);
			MID->SetScalarParameterValue(TEXT("Roughness"), Roughness);
		}
	}

	void ApplyGhost(UPrimitiveComponent* Component, const FLinearColor& Color, float Opacity)
	{
		if (!Component)
		{
			return;
		}
		UMaterialInterface* Ghost = LoadObject<UMaterialInterface>(nullptr, GhostMaterialPath);
		if (!Ghost)
		{
			if (UMaterialInterface* Fallback = LoadObject<UMaterialInterface>(nullptr, GhostFallbackMaterialPath))
			{
				for (int32 Index = 0; Index < FMath::Max(1, Component->GetNumMaterials()); ++Index)
				{
					Component->SetMaterial(Index, Fallback);
				}
			}
			return;
		}
		const int32 NumMaterials = FMath::Max(1, Component->GetNumMaterials());
		for (int32 Index = 0; Index < NumMaterials; ++Index)
		{
			UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(Component->GetMaterial(Index));
			if (!MID || MID->Parent != Ghost)
			{
				MID = UMaterialInstanceDynamic::Create(Ghost, Component);
				Component->SetMaterial(Index, MID);
			}
			MID->SetVectorParameterValue(TEXT("Color"), Color);
			MID->SetScalarParameterValue(TEXT("Opacity"), Opacity);
		}
	}
}
