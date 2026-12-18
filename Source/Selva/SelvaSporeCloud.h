// Selva - nuage de spores (bestiaire provisoire : Entrelacs, Souche).
//
// Libéré quand on frappe un mutant à champignons. Chez chaque joueur, la vue se brouille dans le
// nuage (volume de post-traitement local). Sur l'hôte, les joueurs dedans toussent : un bruit que
// les mutants entendent (on ne peut pas retenir son souffle). Le nuage se dissipe en quelques secondes.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaSporeCloud.generated.h"

class UPostProcessComponent;
class USphereComponent;
class UStaticMeshComponent;

UCLASS()
class SELVA_API ASelvaSporeCloud : public AActor
{
	GENERATED_BODY()

public:
	ASelvaSporeCloud();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Serveur : pose un nuage. */
	static ASelvaSporeCloud* Spawn(UWorld* World, const FVector& Location, float Radius, float Duration, AActor* Source);

	bool IsInside(const FVector& Point) const;

private:
	UFUNCTION() void OnRep_Shape();
	void ApplyShape();

	UPROPERTY(VisibleAnywhere) TObjectPtr<USphereComponent> Sphere;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPostProcessComponent> Blur;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Puffs;

	UPROPERTY(ReplicatedUsing = OnRep_Shape) float Radius = 350.f;
	UPROPERTY(ReplicatedUsing = OnRep_Shape) float Duration = 8.f;

	float Age = 0.f;
	float NextCough = 0.f;
	TSet<TWeakObjectPtr<AActor>> Coughers;
};
