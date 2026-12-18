// Selva - acteurs du bestiaire (lot 7), en formes provisoires (aucun modèle importé).
//
//   ASelvaRootWall    : mur de racines que la Souche fait jaillir pour couper une galerie. Bloque les
//                       joueurs ; on le tranche (80 PV, le feu x3) ; il se résorbe après 45 s.
//   ASelvaHangedShape : forme inerte pendue au plafond, du même dessin qu'un Pendu (on ne sait pas
//                       lequel est vivant ; un faisceau rasant fait balancer les vivants seulement).
//   ASelvaCocoon      : cocon pondu par la Porteuse ; éclot en Greffé au bout de 15 s si on ne le
//                       brûle ou ne le crève pas avant.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaBestiaryActors.generated.h"

class UBoxComponent;
class UStaticMeshComponent;

UCLASS()
class SELVA_API ASelvaRootWall : public AActor
{
	GENERATED_BODY()

public:
	ASelvaRootWall();
	virtual float TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	/** Serveur : mur de Width cm, face à Facing (sa normale), posé au sol sous Location. */
	static ASelvaRootWall* Spawn(UWorld* World, const FVector& Location, const FVector& Facing, float Width, AActor* Source);

	float GetHealth() const { return Health; }

protected:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> Box;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Roots;
	float Health = 80.f;
};

UCLASS()
class SELVA_API ASelvaHangedShape : public AActor
{
	GENERATED_BODY()

public:
	ASelvaHangedShape();
	virtual float TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	/** Serveur : forme inerte pendue sous Ceiling (point du plafond). */
	static ASelvaHangedShape* Spawn(UWorld* World, const FVector& Ceiling, float Height);

protected:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Body;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Head;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Vine;
};

UCLASS()
class SELVA_API ASelvaCocoon : public AActor
{
	GENERATED_BODY()

public:
	ASelvaCocoon();
	virtual void Tick(float DeltaSeconds) override;
	virtual float TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	static ASelvaCocoon* Spawn(UWorld* World, const FVector& Location);

	/** Durée avant éclosion (réglable par les tests). */
	static float HatchTime;

protected:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Shell;
	float Age = 0.f;
	float Health = 30.f;
};
