// Selva - réglages du suivi des compagnons IA (Réglages du projet > Jeu > Selva - Compagnons, ou DefaultGame.ini).
//
// Suivi « par rayon » : chaque compagnon prend une place libre dans un anneau autour du meneur (plutôt sur
// les côtés et derrière, écartée des autres) et n'en bouge plus tant que le meneur reste à moins de
// RelocateDistance de cette place. Il ne suit donc pas pas à pas : il flâne et regarde autour. Quand le
// meneur s'éloigne, il marche vers une nouvelle place (court seulement si elle est loin). Le rattrapage par
// téléportation (CatchUpDistance du contrôleur) reste au-delà. En défense, il garde la formation serrée.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "SelvaCompanionSettings.generated.h"

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Selva - Compagnons"))
class SELVA_API USelvaCompanionSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override { return TEXT("Game"); }
	static const USelvaCompanionSettings* Get() { return GetDefault<USelvaCompanionSettings>(); }

	/** Rayon intérieur de l'anneau des places (cm) : jamais plus près du meneur que ça en se plaçant. */
	UPROPERTY(Config, EditAnywhere, Category = "Suivi par rayon", meta = (ClampMin = "100"))
	float RingMinRadius = 500.f;

	/** Rayon extérieur de l'anneau des places (cm). */
	UPROPERTY(Config, EditAnywhere, Category = "Suivi par rayon", meta = (ClampMin = "200"))
	float RingMaxRadius = 1000.f;

	/** Le compagnon reste à sa place tant que le meneur en est à moins de cette distance (cm). */
	UPROPERTY(Config, EditAnywhere, Category = "Suivi par rayon", meta = (ClampMin = "300"))
	float RelocateDistance = 1500.f;

	/** Écart minimal entre les places de deux compagnons (cm). */
	UPROPERTY(Config, EditAnywhere, Category = "Suivi par rayon", meta = (ClampMin = "0"))
	float MinSpacing = 400.f;

	/** Au-delà de cette distance de sa nouvelle place, il court (cm) ; en deçà, il marche. */
	UPROPERTY(Config, EditAnywhere, Category = "Suivi par rayon", meta = (ClampMin = "0"))
	float RunDistance = 1800.f;

	/** Poussé à plus de cette distance de sa place (cm), il y retourne. */
	UPROPERTY(Config, EditAnywhere, Category = "Suivi par rayon", meta = (ClampMin = "50"))
	float PlaceTolerance = 250.f;

	/** Multiplicateur de l'anneau en ordre « Libre » (il s'écarte davantage). */
	UPROPERTY(Config, EditAnywhere, Category = "Suivi par rayon", meta = (ClampMin = "1"))
	float FreeRingScale = 1.5f;

	/** Intervalle (s) entre deux coups d'œil quand il flâne à sa place. */
	UPROPERTY(Config, EditAnywhere, Category = "Suivi par rayon", meta = (ClampMin = "0.5"))
	float LookAroundInterval = 4.f;
};
