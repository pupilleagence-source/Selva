// Selva - cueillette : matériaux de fabrication posés au sol dans la jungle (serveur).
//
// Lianes et noix de coco au pied des arbres, os et lambeaux de tissu épars autour des points de
// départ (restes d'un campement, d'une carcasse). Le serveur en pose au lancement de la partie,
// puis complète toutes les RefillInterval secondes ce qui a été ramassé. Les objets posés sont
// des ASelvaItemPickup ordinaires, tagués « SelvaForage ».
//
// Un seul acteur par carte. S'il n'est pas placé dans le niveau, ASelvaGameMode en crée un avec
// les réglages par défaut (EnsureInWorld). Le placer dans la carte permet de régler les nombres.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaForage.generated.h"

USTRUCT(BlueprintType)
struct FSelvaForageRule
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Selva|Cueillette")
	FName ItemId;

	/** Nombre d'objets au sol visé sur la carte. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Selva|Cueillette", meta = (ClampMin = "0"))
	int32 Target = 10;

	/** Au pied d'un arbre (sinon autour des points de départ, dans SpreadRadius). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Selva|Cueillette")
	bool bNearTrees = false;

	/** Quantité par objet posé. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Selva|Cueillette", meta = (ClampMin = "1"))
	int32 CountPerPickup = 1;
};

UCLASS()
class SELVA_API ASelvaForage : public AActor
{
	GENERATED_BODY()

public:
	ASelvaForage();

	virtual void BeginPlay() override;

	/** Serveur : crée l'acteur s'il n'y en a pas dans le monde. */
	static void EnsureInWorld(UWorld* World);

	UPROPERTY(EditAnywhere, Category = "Selva|Cueillette")
	TArray<FSelvaForageRule> Rules;

	/** Rayon autour des points de départ pour les objets épars (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Cueillette")
	float SpreadRadius = 4500.f;

	/** Délai entre deux réapprovisionnements (s). */
	UPROPERTY(EditAnywhere, Category = "Selva|Cueillette", meta = (ClampMin = "10"))
	float RefillInterval = 600.f;

	/** Pente maximale du sol pour poser un objet (degrés). */
	UPROPERTY(EditAnywhere, Category = "Selva|Cueillette")
	float MaxSlope = 35.f;

	/** Serveur : complète chaque règle jusqu'à son objectif. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Cueillette")
	void Refill();

private:
	bool FindGroundSpot(const FVector& Around, float MinRadius, float MaxRadius, FVector& OutSpot) const;
	FTimerHandle RefillTimer;
};
