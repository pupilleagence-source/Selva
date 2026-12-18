// Selva - réglages de la carte GPS.

#include "SelvaMapSettings.h"

#include "Engine/World.h"
#include "Misc/PackageName.h"

USelvaMapSettings::USelvaMapSettings()
{
	SectionName = TEXT("Selva - Carte GPS");
}

FVector2D FSelvaMapCalibration::WorldToMap(const FVector& World) const
{
	const FVector2D Rel = (FVector2D(World.X, World.Y) - WorldOrigin) / FMath::Max(CmPerMapMeter, 1.f);
	return Rel.GetRotated(-RotationDegrees);
}

FVector FSelvaMapCalibration::MapToWorld(const FVector2D& MapPos) const
{
	const FVector2D Rel = MapPos.GetRotated(RotationDegrees) * FMath::Max(CmPerMapMeter, 1.f) + WorldOrigin;
	return FVector(Rel.X, Rel.Y, 0.f);
}

FSelvaMapCalibration USelvaMapSettings::GetCalibrationForMap(const FString& MapName) const
{
	if (!MapName.IsEmpty())
	{
		const FString Short = FPackageName::GetShortName(MapName);
		for (const FSelvaMapCalibration& Calib : MapCalibrations)
		{
			if (!Calib.Map.IsEmpty() && (Calib.Map.Equals(Short, ESearchCase::IgnoreCase) || Calib.Map.Equals(MapName, ESearchCase::IgnoreCase)
				|| FPackageName::GetShortName(Calib.Map).Equals(Short, ESearchCase::IgnoreCase)))
			{
				return Calib;
			}
		}
	}
	FSelvaMapCalibration Default;
	Default.WorldOrigin = WorldOrigin;
	Default.CmPerMapMeter = CmPerMapMeter;
	Default.RotationDegrees = RotationDegrees;
	return Default;
}

FSelvaMapCalibration USelvaMapSettings::GetCalibration(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return Get()->GetCalibrationForMap(World ? UWorld::RemovePIEPrefix(World->GetMapName()) : FString());
}
