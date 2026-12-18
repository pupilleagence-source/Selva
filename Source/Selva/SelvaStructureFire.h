// Selva - feu sur une construction en bois (lance-flammes, specs/equipement-objets.md).
//
// Créé par le serveur sur un chantier ou une structure en bois touché par la flamme. Les flammes
// et la lumière sont vues par tous. Le feu blesse ce qui se tient dedans, gagne les constructions
// en bois voisines au bout de 10 s, et détruit la structure au bout de 25 s (rien n'est rendu).
// Forme provisoire : cônes orange du moteur et une lumière.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaStructureFire.generated.h"

class ASelvaBuildSite;
class UPointLightComponent;
class UStaticMeshComponent;

UCLASS()
class SELVA_API ASelvaStructureFire : public AActor
{
	GENERATED_BODY()

public:
	ASelvaStructureFire();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Serveur : met le feu à la structure (rien si elle brûle déjà ou n'est pas en bois). */
	static ASelvaStructureFire* Ignite(ASelvaBuildSite* Site, AActor* By);
	/** Le feu qui brûle cette structure, s'il y en a un. */
	static ASelvaStructureFire* FindFor(const ASelvaBuildSite* Site);

	ASelvaBuildSite* GetSite() const { return Site; }
	float GetBurnTime() const { return BurnTime; }

	/** Délai avant de gagner les voisines, et avant la destruction (s). */
	UPROPERTY(EditAnywhere, Category = "Selva|Feu")
	float SpreadTime = 10.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Feu")
	float DestroyTime = 25.f;

	/** Distance de propagation (cm, entre centres), dégâts par 0,5 s et rayon de brûlure. */
	UPROPERTY(EditAnywhere, Category = "Selva|Feu")
	float SpreadRadius = 350.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Feu")
	float BurnDamage = 4.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Feu")
	float BurnRadius = 220.f;

protected:
	UPROPERTY(Replicated)
	TObjectPtr<ASelvaBuildSite> Site;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Flames;

	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> Light;

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

private:
	void ServerBurnTick();

	TWeakObjectPtr<AActor> Igniter;
	float BurnTime = 0.f;
	bool bSpread = false;
	FTimerHandle BurnTimer;
};
