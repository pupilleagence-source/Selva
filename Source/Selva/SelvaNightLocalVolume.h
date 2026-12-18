// Selva - volume de post-traitement qui ne vaut que la nuit (nuit locale d'une zone : la várzea).
//
// Un volume de post-traitement ordinaire s'applique jour et nuit : régler l'exposition de la nuit dans une zone
// changeait aussi son jour, et la zone ne ressemblait plus à la zone de départ. Celui-ci suit le poids du
// post-traitement de nuit du cycle jour-nuit (0 le jour, 1 en pleine nuit) : le jour, il est sans effet.

#pragma once

#include "CoreMinimal.h"
#include "Engine/PostProcessVolume.h"
#include "SelvaNightLocalVolume.generated.h"

class ASelvaDayNightCycle;

UCLASS()
class SELVA_API ASelvaNightLocalVolume : public APostProcessVolume
{
	GENERATED_BODY()

public:
	ASelvaNightLocalVolume();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Poids maximal (en pleine nuit). */
	UPROPERTY(EditAnywhere, Category = "Selva|Nuit locale", meta = (ClampMin = "0", ClampMax = "1"))
	float NightWeight = 1.f;

private:
	TWeakObjectPtr<ASelvaDayNightCycle> Cycle;
};
