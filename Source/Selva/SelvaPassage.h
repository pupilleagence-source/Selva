// Selva - passage dans la même carte (porte d'un lieu enterré).
//
// Le relief est un champ de hauteur sans trou : on ne peut pas descendre à pied sous sa surface. Une porte
// d'un lieu enterré (bunker 1 du plateau) est donc un passage : le joueur qui entre dans la zone de la porte
// est déplacé, par le serveur, jusqu'au point d'arrivée (de l'autre côté, sous la terre), tourné dans le
// sens donné. Les deux sens sont deux passages qui se répondent ; l'arrivée est placée hors de la zone du
// passage d'en face, et un court délai par joueur évite tout aller-retour.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaPassage.generated.h"

class UBoxComponent;
class UTextRenderComponent;

UCLASS()
class SELVA_API ASelvaPassage : public AActor
{
	GENERATED_BODY()

public:
	ASelvaPassage();

	/** Point d'arrivée (monde, cm) : les pieds du joueur s'y posent. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Passage")
	float TargetX = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Passage")
	float TargetY = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Passage")
	float TargetZ = 0.f;

	/** Direction du regard à l'arrivée (degrés, lacet monde). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Passage")
	float TargetYaw = 0.f;

	/** Demi-taille de la zone de la porte (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Passage")
	float HalfWidth = 80.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Passage")
	float HalfDepth = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Passage")
	float HalfHeight = 110.f;

	/** Texte affiché au-dessus de la porte (vide = rien). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Passage")
	FString LabelText;

	virtual void OnConstruction(const FTransform& Transform) override;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Passage")
	TObjectPtr<UBoxComponent> Zone;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Passage")
	TObjectPtr<UTextRenderComponent> Label;

	UFUNCTION()
	void OnZoneBegin(UPrimitiveComponent* OverlappedComp, AActor* Other, UPrimitiveComponent* OtherComp, int32 BodyIndex,
		bool bFromSweep, const FHitResult& Sweep);

private:
	/** Dernier passage de chaque joueur (temps du monde), pour le délai anti aller-retour. */
	TMap<TWeakObjectPtr<AActor>, double> LastUse;
};
