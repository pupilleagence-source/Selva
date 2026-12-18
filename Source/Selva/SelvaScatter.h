// Selva - végétation et rochers dispersés sur le terrain (instances, donc peu coûteux).
//
// Un seul acteur porte toute la végétation basse de la carte : chaque « couche » (fougères,
// petits palmiers, rochers, lianes...) est une liste de maillages dispersés au hasard dans un
// anneau autour de la clairière, posés sur ASelvaTerrain (hauteur calculée, pas de trace).
// Le tirage dépend uniquement de Seed : même résultat à chaque régénération.
//
// Comme le terrain, le résultat est généré dans l'éditeur puis sauvegardé avec la carte
// (composants d'instances). En jeu rien n'est recalculé et rien n'est répliqué : le décor fait
// partie de la carte chez chaque joueur.
//
// Pour régénérer après un changement de réglage : incrémenter « Rebuild ».

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaScatter.generated.h"

class UHierarchicalInstancedStaticMeshComponent;
class UStaticMesh;

USTRUCT(BlueprintType)
struct FSelvaScatterLayer
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion")
	FName Name;

	/** Variantes tirées au hasard (à parts égales). */
	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion")
	TArray<TObjectPtr<UStaticMesh>> Meshes;

	/** Nombre de tirages (les tirages rejetés ne sont pas remplacés). */
	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion", meta = (ClampMin = "0"))
	int32 Count = 100;

	/** Anneau autour du centre du terrain (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion", meta = (ClampMin = "0"))
	float MinRadius = 0.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion", meta = (ClampMin = "0"))
	float MaxRadius = 6000.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion", meta = (ClampMin = "0.01"))
	float MinScale = 0.8f;

	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion", meta = (ClampMin = "0.01"))
	float MaxScale = 1.3f;

	/** Enfoncement dans le sol (cm, multiplié par l'échelle). */
	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion")
	float Sink = 0.f;

	/** Suit la pente du terrain (rochers, couvre-sol). */
	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion")
	bool bAlignToSlope = false;

	/** Inclinaison aléatoire maximale (degrés). */
	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion", meta = (ClampMin = "0", ClampMax = "90"))
	float MaxTilt = 0.f;

	/** 0 = uniforme ; vers 1 = regroupé en taches (bruit basse fréquence). */
	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion", meta = (ClampMin = "0", ClampMax = "0.95"))
	float Clumping = 0.f;

	/** Taille des taches (1 / cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion")
	float ClumpScale = 0.0016f;

	/** Distance minimale aux troncs des arbres abattables (cm). 0 = aucune. */
	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion", meta = (ClampMin = "0"))
	float TreeClearance = 0.f;

	/**
	 * Si > 0 : au lieu de l'anneau, chaque tirage se place à cette distance (cm) d'un arbre pris
	 * au hasard (lianes contre les troncs, fougères au pied des arbres).
	 */
	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion", meta = (ClampMin = "0"))
	float AroundTreeDistance = 0.f;

	/** Pente du sol acceptée (degrés) : la végétation évite les parois, les rochers de falaise les cherchent. */
	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion", meta = (ClampMin = "0", ClampMax = "90"))
	float MinSlope = 0.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion", meta = (ClampMin = "0", ClampMax = "90"))
	float MaxSlope = 90.f;

	/** Hauteur acceptée au-dessus de l'eau (cm), sur les cartes qui ont de l'eau. Négatif = dans l'eau. */
	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion")
	float MinAboveWater = 10.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion")
	float MaxAboveWater = 1000000.f;

	/** Bloque les joueurs et la construction (rochers). La végétation basse reste traversable. */
	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion")
	bool bCollision = false;

	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion")
	bool bCastShadow = true;

	/** Distance à laquelle les instances disparaissent (cm). 0 = jamais. */
	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion", meta = (ClampMin = "0"))
	float CullDistance = 0.f;
};

UCLASS()
class SELVA_API ASelvaScatter : public AActor
{
	GENERATED_BODY()

public:
	ASelvaScatter();

	virtual void OnConstruction(const FTransform& Transform) override;

	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion")
	TArray<FSelvaScatterLayer> ScatterLayers;

	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion")
	int32 Seed = 1;

	/** Incrémenter pour régénérer (éditeur). */
	UPROPERTY(EditAnywhere, Category = "Selva|Dispersion")
	int32 Rebuild = 0;

	/** Nombre d'instances posées à la dernière génération (information). */
	UPROPERTY(VisibleAnywhere, Category = "Selva|Dispersion")
	int32 InstanceCount = 0;

private:
	void Generate();

	/** Composants générés, sauvegardés avec la carte. */
	UPROPERTY()
	TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> Generated;

	UPROPERTY()
	int32 GeneratedRebuild = -1;
};
