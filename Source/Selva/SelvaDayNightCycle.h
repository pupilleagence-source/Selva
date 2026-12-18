// Selva - pilote visuel du cycle jour-nuit.
//
// Lit l'horloge répliquée de ASelvaGameState et règle, sur chaque machine, les lumières
// déjà posées dans la carte : soleil (course, intensité, couleur), lumière du ciel,
// brouillard (plus dense la nuit, brume au lever du soleil). Il ajoute ses propres
// composants : une lune (2e lumière d'atmosphère, disque visible, intensité selon la
// lunaison) et un post-traitement de nuit (exposition bridée pour que la nuit reste
// vraiment sombre, couleurs froides et désaturées, vignette, grain).
//
// Les valeurs de jour sont lues dans la carte au lancement : le réglage artistique
// de la carte reste la référence de midi. Pas de réplication : chaque machine calcule
// la même chose à partir de la même heure.
//
// À poser une fois dans la carte (sinon le GameState en crée un automatiquement).
// Les lumières sont trouvées seules si les champs Sun / SkyLight / Fog restent vides.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaDayNightCycle.generated.h"

class ADirectionalLight;
class ASkyLight;
class AExponentialHeightFog;
class UDirectionalLightComponent;
class UPostProcessComponent;
class ASelvaGameState;

UCLASS()
class SELVA_API ASelvaDayNightCycle : public AActor
{
	GENERATED_BODY()

public:
	ASelvaDayNightCycle();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/**
	 * Réglage de la nuit à chaud (commande « Selva nuit a b c d e », pour les essais) : exposition min et max (EV100),
	 * multiple du ciel la nuit, pleine lune (lux), part sans lune. Les valeurs absentes gardent la leur.
	 */
	void SetNightTuning(const TArray<float>& Values);

	// --- Lumières de la carte (vides = recherche automatique) ---------------------------

	/** Soleil : lumière directionnelle d'atmosphère n° 0 de la carte. Doit être Movable (forcé au lancement sinon). */
	UPROPERTY(EditInstanceOnly, Category = "Selva|Jour et nuit|Carte")
	TObjectPtr<ADirectionalLight> Sun;

	UPROPERTY(EditInstanceOnly, Category = "Selva|Jour et nuit|Carte")
	TObjectPtr<ASkyLight> SkyLight;

	UPROPERTY(EditInstanceOnly, Category = "Selva|Jour et nuit|Carte")
	TObjectPtr<AExponentialHeightFog> Fog;

	// --- Composants propres -------------------------------------------------------------

	/** Lune : lumière d'atmosphère n° 1 (disque visible dans le ciel), froide et faible. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Jour et nuit")
	TObjectPtr<UDirectionalLightComponent> MoonLight;

	/** Post-traitement de nuit, sans limite de volume, poids = obscurité (0 le jour, 1 la nuit). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Jour et nuit")
	TObjectPtr<UPostProcessComponent> NightPostProcess;

	// --- Ce qui est piloté ----------------------------------------------------------------

	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Pilotage")
	bool bDriveSun = true;

	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Pilotage")
	bool bDriveSkyLight = true;

	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Pilotage")
	bool bDriveFog = true;

	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Pilotage")
	bool bDriveMoon = true;

	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Pilotage")
	bool bDrivePostProcess = true;

	// --- Soleil ---------------------------------------------------------------------------

	/** Vrai : le soleil de la carte (orientation posée dans l'éditeur) donne la direction et la hauteur de midi. */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Soleil")
	bool bUseLevelSunAsNoon = true;

	/** Hauteur du soleil à midi (degrés) si bUseLevelSunAsNoon est faux. */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Soleil", meta = (ClampMin = "10", ClampMax = "89"))
	float SunNoonElevation = 65.f;

	/** Profondeur du soleil sous l'horizon à minuit (degrés). */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Soleil", meta = (ClampMin = "5", ClampMax = "89"))
	float SunMidnightDepth = 35.f;

	/** Couleur du soleil haut dans le ciel (Kelvin). */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Soleil")
	float SunHighTemperature = 6000.f;

	/** Couleur du soleil près de l'horizon (Kelvin) : aube et couchant orangés. */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Soleil")
	float SunHorizonTemperature = 3000.f;

	/** Le soleil ne bouge que par pas de cette taille (degrés) : évite de recalculer les ombres virtuelles à chaque image. */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Soleil", meta = (ClampMin = "0.01"))
	float RotationStepDegrees = 0.2f;

	// --- Lune -----------------------------------------------------------------------------

	/** Éclairement de la pleine lune (lux), à l'échelle des cartes (soleil de midi à 9 lux). La nuit sans lune descend à MoonlessFraction de cette valeur. */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Lune", meta = (ClampMin = "0"))
	float MoonFullIntensity = 0.7f;

	/** Part de lumière qui reste les nuits sans lune (étoiles). Hugo (8 déc.) : la nuit doit être presque invisible sans briquet ni torche. */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Lune", meta = (ClampMin = "0", ClampMax = "1"))
	float MoonlessFraction = 0.25f;

	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Lune")
	FLinearColor MoonColor = FLinearColor(0.55f, 0.68f, 1.f);

	/** Hauteur maximale de la lune au milieu de la nuit (degrés). */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Lune", meta = (ClampMin = "10", ClampMax = "89"))
	float MoonHighElevation = 50.f;

	/** Décalage de la lune par rapport à l'axe du soleil (degrés), pour qu'elle ne suive pas exactement la même route. */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Lune")
	float MoonYawOffset = 25.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Lune")
	bool bMoonCastShadows = true;

	// --- Ciel et brouillard -----------------------------------------------------------------

	/** Lumière du ciel la nuit, en part de celle du jour. Ignoré si la lumière du ciel est en capture temps réel (elle s'assombrit seule). */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Ciel", meta = (ClampMin = "0", ClampMax = "1"))
	float NightSkyLightScale = 0.06f;

	/**
	 * Lumière du ciel la nuit quand elle est en capture temps réel, en multiple de celle du jour.
	 * La capture s'assombrit seule avec la lune, mais sous les arbres il ne reste alors presque rien :
	 * ce multiple redonne la lumière ambiante qui laisse lire les troncs et le sol à l'ombre de la lune.
	 */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Ciel", meta = (ClampMin = "0"))
	float NightSkyRealTimeBoost = 1.5f;
	/**
	 * Rebond de la lumière du ciel la nuit (IndirectLightingIntensity). Le jour, une carte peut pousser ce rebond (les démos du
	 * Rain Forest Pack sont à 3) ; la nuit on revient à cette valeur, celle avec laquelle la nuit a été réglée dans L_Jungle,
	 * sinon le sous-bois ressort gris comme un jour couvert.
	 */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Ciel", meta = (ClampMin = "0"))
	float NightSkyIndirectIntensity = 1.f;

	/** Densité du brouillard la nuit, en multiple de celle du jour. */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Ciel", meta = (ClampMin = "0"))
	float NightFogDensityScale = 1.6f;

	/** Brume du petit matin : densité multipliée par cette valeur entre l'aube et le milieu de matinée. */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Ciel", meta = (ClampMin = "1"))
	float DawnMistDensityScale = 2.5f;

	/** Teinte du brouillard en pleine nuit (presque noir, un peu bleu). */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Ciel")
	FLinearColor NightFogColor = FLinearColor(0.003f, 0.004f, 0.008f);

	// --- Post-traitement de nuit -------------------------------------------------------------

	/** Exposition la plus claire autorisée la nuit (EV100). Plus haut = nuit plus noire. L'œil ne s'habitue jamais complètement. Réglé en jeu sur L_Jungle : à -1,5 la forêt était noire. */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Nuit", meta = (UIMin = "-6", UIMax = "4"))
	float NightExposureMinEV = -1.f;

	/** Exposition la plus sombre autorisée la nuit (EV100) : près d'un feu, l'image s'assombrit jusque-là. */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Nuit", meta = (UIMin = "-6", UIMax = "8"))
	float NightExposureMaxEV = 2.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Nuit", meta = (ClampMin = "0", ClampMax = "2"))
	float NightSaturation = 0.6f;

	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Nuit")
	FLinearColor NightTint = FLinearColor(0.8f, 0.88f, 1.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Nuit", meta = (ClampMin = "0", ClampMax = "1"))
	float NightVignette = 0.6f;

	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Nuit", meta = (ClampMin = "0", ClampMax = "1"))
	float NightFilmGrain = 0.12f;

	// --- Grotte (joueur local dans une ASelvaCaveZone) ---------------------------------------

	/** Post-traitement de grotte : exposition bloquée dans le noir, l'œil ne s'habitue pas. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Jour et nuit")
	TObjectPtr<UPostProcessComponent> CavePostProcess;

	/** Lumière du ciel quand le joueur local est en grotte, en part de la normale : sans Lumen (réglage Bas), le ciel éclairerait la roche. */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Grotte", meta = (ClampMin = "0", ClampMax = "1"))
	float CaveSkyLightScale = 0.f;

	/** Exposition la plus claire autorisée en grotte (EV100). Plus haut = plus noir. */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Grotte", meta = (UIMin = "-6", UIMax = "4"))
	float CaveExposureMinEV = 1.5f;

	/** Exposition la plus sombre autorisée en grotte (EV100) : face à la lumière du jour d'une cheminée. */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Grotte", meta = (UIMin = "-6", UIMax = "8"))
	float CaveExposureMaxEV = 3.5f;

	/** Couleur du brouillard en grotte, en part de celle du dehors (le brouillard du dehors ferait un voile clair). */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Grotte", meta = (ClampMin = "0", ClampMax = "1"))
	float CaveFogColorScale = 0.04f;

	/** Temps de passage dehors / grotte (secondes). */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Grotte", meta = (ClampMin = "0.1"))
	float CaveBlendSeconds = 2.5f;

	/** Lumières de la carte qui figurent le jour (cheminées, fentes) : elles suivent le soleil. */
	UPROPERTY(EditAnywhere, Category = "Selva|Jour et nuit|Grotte")
	FName DaylightTag = TEXT("G1_Jour");

	/** Règle l'exposition de grotte en jeu (commande de test « Selva caveev min max »). */
	void SetCaveExposure(float MinEV, float MaxEV, float SkyScale = -1.f)
	{
		if (SkyScale >= 0.f)
		{
			CaveSkyLightScale = SkyScale;
			LastSkyIntensity = -1.f;
		}
		CaveExposureMinEV = MinEV;
		CaveExposureMaxEV = MaxEV;
		ApplyNightPostProcessSettings();
	}

	/** 0 dehors, 1 en grotte (lissé). */
	UFUNCTION(BlueprintPure, Category = "Selva|Jour et nuit")
	float GetCaveAlpha() const { return CaveAlpha; }

private:
	void FindLevelLights();
	void CaptureDayValues();
	void ApplyNightPostProcessSettings();
	void Apply(const ASelvaGameState& GS, bool bForce);

	/** Direction vers un astre : hauteur (degrés) et azimut (degrés). */
	static FRotator LightRotationFromSky(float Elevation, float Azimuth);

	// Valeurs de jour lues dans la carte.
	float DaySunIntensity = 10.f;
	float NoonElevation = 65.f;
	float NoonAzimuth = 0.f;
	float DaySkyIntensity = 1.f;
	bool bSkyRealTime = false;
	float DayFogDensity = 0.02f;
	FLinearColor DayFogColor = FLinearColor::White;
	FLinearColor DayFogDirectional = FLinearColor::Black;
	bool bDayValuesCaptured = false;

	FRotator LastSunRotation = FRotator(1000.f, 0.f, 0.f);
	FRotator LastMoonRotation = FRotator(1000.f, 0.f, 0.f);
	float LastSkyIntensity = -1.f;
	bool bForceNextApply = false;
	float DaySkyIndirect = 1.f;
	float LastSkyIndirect = -1.f;
	bool bSunShadows = true;
	bool bMoonShadows = false;

	bool IsLocalPlayerInCave() const;
	float CaveAlpha = 0.f;
	bool bLoggedInCave = false;
	TArray<TPair<TWeakObjectPtr<ULightComponent>, float>> Daylights;
	float LastDaylightScale = -1.f;
};
