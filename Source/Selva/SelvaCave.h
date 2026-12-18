// Selva - grottes : zone de grotte et points de passage.
//
// À placer dans le niveau (éditeur) :
//  - ASelvaCaveZone : boîte qui couvre l'intérieur d'une grotte (régler son étendue).
//  - ASelvaCaveCheckpoint : point de passage ; le traverser l'enregistre pour ce joueur.
// Mort DANS une zone de grotte avec un point de passage enregistré : réapparition au point de
// passage, et le sac est posé juste à côté (voir ASelvaGameMode::HandlePawnDeath). Ailleurs :
// règles normales (sac sur le lieu de la mort, réapparition au dernier couchage ou au départ).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaCave.generated.h"

class UBoxComponent;
class USphereComponent;

UCLASS()
class SELVA_API ASelvaCaveZone : public AActor
{
	GENERATED_BODY()

public:
	ASelvaCaveZone();

protected:
	virtual void NotifyActorBeginOverlap(AActor* OtherActor) override;
	virtual void NotifyActorEndOverlap(AActor* OtherActor) override;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Grotte")
	TObjectPtr<UBoxComponent> Box;
};

UCLASS()
class SELVA_API ASelvaCaveCheckpoint : public AActor
{
	GENERATED_BODY()

public:
	ASelvaCaveCheckpoint();

protected:
	virtual void NotifyActorBeginOverlap(AActor* OtherActor) override;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Grotte")
	TObjectPtr<USphereComponent> Sphere;
};
