// Selva - réglages de la carte GPS (Réglages du projet > Jeu > Selva - Carte GPS, ou DefaultGame.ini).
//
// Les données de la carte (Content/Data/Map/ile-x2-carte.json) sont en MÈTRES, origine = point de
// départ (plage de la barque), +X est, +Y sud : le nord GPS est -Y, comme dans le monde (convention
// de L_Ile, voir le GPS du HUD). Le passage carte -> monde est :
//     monde (cm) = WorldOrigin + Rotation( carte (m) × CmPerMapMeter )
// Repère par carte (MapCalibrations, DefaultGame.ini) : chaque niveau (L_Ile, L_Sandbox...) a son
// origine, son échelle et sa rotation ; un niveau absent de la liste prend les valeurs par défaut
// (WorldOrigin, CmPerMapMeter, RotationDegrees), réglées sur L_Ile.
// L_Ile (île ×2) : recalage du trait de côte des données sur la terre de la carte v4 telle que le relief
// l'a posée (Tools/Ile/gen_relief.py), recouvrement 98 % : origine (2200 ; 820) m, 101 cm par mètre.
// Le point de départ des données n'est donc PAS la barque du monde (2425,7 ; 1181,8) m : la zone de
// départ a été agrandie à part (×2) et les lieux proches du départ (G1, cascade) sont décalés de ~150 m.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "SelvaMapSettings.generated.h"

/** Repère carte <-> monde d'un niveau. */
USTRUCT()
struct SELVA_API FSelvaMapCalibration
{
	GENERATED_BODY()

	/** Nom court du niveau (L_Ile) ou chemin (/Game/Maps/L_Ile). */
	UPROPERTY(EditAnywhere, Category = "Repère")
	FString Map;

	/** Position dans le monde (cm, X et Y) de l'origine des données (point de départ). */
	UPROPERTY(EditAnywhere, Category = "Repère")
	FVector2D WorldOrigin = FVector2D::ZeroVector;

	/** Centimètres du monde pour un mètre des données. */
	UPROPERTY(EditAnywhere, Category = "Repère", meta = (ClampMin = "1"))
	float CmPerMapMeter = 100.f;

	/** Rotation des données autour de l'origine (degrés, sens horaire vu du dessus). */
	UPROPERTY(EditAnywhere, Category = "Repère")
	float RotationDegrees = 0.f;

	/** Monde (cm) -> carte (m). Nord = -Y (monde et carte), Est = +X. */
	FVector2D WorldToMap(const FVector& World) const;
	/** Carte (m) -> monde (cm, Z = 0). */
	FVector MapToWorld(const FVector2D& MapPos) const;
	/** Lacet du monde (degrés) -> cap sur la carte (radians écran, 0 = vers +X carte). */
	float WorldYawToMapAngle(float WorldYawDegrees) const { return FMath::DegreesToRadians(WorldYawDegrees - RotationDegrees); }
};

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Selva - Carte GPS"))
class SELVA_API USelvaMapSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	USelvaMapSettings();

	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	/** Par défaut (niveau absent de MapCalibrations) : position dans le monde (cm) de l'origine des données. */
	UPROPERTY(Config, EditAnywhere, Category = "Repère")
	FVector2D WorldOrigin = FVector2D(220000.f, 82000.f);

	/** Par défaut : centimètres du monde pour un mètre des données. */
	UPROPERTY(Config, EditAnywhere, Category = "Repère", meta = (ClampMin = "1"))
	float CmPerMapMeter = 101.f;

	/** Par défaut : rotation des données autour de l'origine (degrés, sens horaire vu du dessus). */
	UPROPERTY(Config, EditAnywhere, Category = "Repère")
	float RotationDegrees = 0.f;

	/** Repère propre à chaque niveau (L_Ile, L_Sandbox...). */
	UPROPERTY(Config, EditAnywhere, Category = "Repère")
	TArray<FSelvaMapCalibration> MapCalibrations;

	/** Fichier des données, relatif au dossier Content (copié tel quel au packaging). */
	UPROPERTY(Config, EditAnywhere, Category = "Données")
	FString DataFile = TEXT("Data/Map/ile-x2-carte.json");

	/** Distance (m) à laquelle un lieu se découvre. */
	UPROPERTY(Config, EditAnywhere, Category = "Découverte", meta = (ClampMin = "5"))
	float DiscoveryRadius = 60.f;

	/** Marqueurs personnels au plus par joueur. */
	UPROPERTY(Config, EditAnywhere, Category = "Marqueurs", meta = (ClampMin = "1"))
	int32 MaxMarkersPerPlayer = 24;

	static const USelvaMapSettings* Get() { return GetDefault<USelvaMapSettings>(); }

	/** Repère du niveau du contexte (préfixe PIE retiré), ou celui par défaut. */
	static FSelvaMapCalibration GetCalibration(const UObject* WorldContext);
	/** Repère d'un niveau par son nom court ou son chemin (vide : défaut). */
	FSelvaMapCalibration GetCalibrationForMap(const FString& MapName) const;
};
