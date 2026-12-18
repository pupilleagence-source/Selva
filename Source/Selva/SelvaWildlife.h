// Selva - faune sauvage : réglages de la carte.
//
// Les animaux sont posés et retirés par USelvaWildlifeSubsystem (autour des joueurs, selon le
// milieu, l'heure et le budget). Cet acteur ne garde que les réglages propres à une carte :
// bEnabled (faux : aucune apparition), Rules (Target 0 : espèce absente de la carte), DensityScale
// et MaxAnimals. Un seul acteur par carte ; s'il n'est pas placé, ASelvaGameMode en crée un avec
// les réglages par défaut (EnsureInWorld).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaAnimal.h"
#include "SelvaWildlife.generated.h"

USTRUCT(BlueprintType)
struct FSelvaWildlifeRule
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Selva|Faune")
	ESelvaAnimalSpecies Species = ESelvaAnimalSpecies::Capybara;

	/** 0 : espèce absente de cette carte. (Le nombre exact est géré par le sous-système.) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Selva|Faune", meta = (ClampMin = "0"))
	int32 Target = 4;
};

UCLASS()
class SELVA_API ASelvaWildlife : public AActor
{
	GENERATED_BODY()

public:
	ASelvaWildlife();

	/** Serveur : crée l'acteur s'il n'y en a pas dans le monde. */
	static void EnsureInWorld(UWorld* World);

	/** Faux : aucun animal n'est posé (carte de test). */
	UPROPERTY(EditAnywhere, Category = "Selva|Faune")
	bool bEnabled = true;

	UPROPERTY(EditAnywhere, Category = "Selva|Faune")
	TArray<FSelvaWildlifeRule> Rules;

	/** Multiplie le nombre d'animaux autour de chaque joueur sur cette carte. */
	UPROPERTY(EditAnywhere, Category = "Selva|Faune", meta = (ClampMin = "0"))
	float DensityScale = 1.f;

	/** Plafond d'animaux vivants sur cette carte (0 : profil de la machine). */
	UPROPERTY(EditAnywhere, Category = "Selva|Faune", meta = (ClampMin = "0"))
	int32 MaxAnimals = 0;

	/** Anciens réglages (avant le sous-système), gardés pour les cartes déjà enregistrées. */
	UPROPERTY(EditAnywhere, Category = "Selva|Faune")
	float MinDistance = 4000.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Faune")
	float MaxDistance = 9000.f;

	/** Jamais posé plus près d'un joueur (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Faune")
	float PlayerClearance = 3000.f;

	/** Délai entre deux renouvellements (s). */
	UPROPERTY(EditAnywhere, Category = "Selva|Faune", meta = (ClampMin = "10"))
	float RefillInterval = 300.f;

	/** Pente maximale du sol (degrés). */
	UPROPERTY(EditAnywhere, Category = "Selva|Faune")
	float MaxSlope = 30.f;

	/** Serveur : quelques passages d'apparition tout de suite. Renvoie le nombre d'animaux posés. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Faune")
	int32 Refill();

};
