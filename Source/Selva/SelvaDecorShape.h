// Selva - forme de décor colorée (sol, rochers, buissons...) pour le prototype S0.
//
// Simple acteur statique : une forme de base du moteur + une couleur. Placé dans la carte
// depuis l'éditeur (ou via MCP). Non répliqué : il fait partie de la carte chez chacun.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaDecorShape.generated.h"

class UStaticMeshComponent;

UENUM(BlueprintType)
enum class ESelvaShape : uint8
{
	Cube,
	Sphere,
	Cylinder,
	Cone,
	Plane
};

UCLASS()
class SELVA_API ASelvaDecorShape : public AActor
{
	GENERATED_BODY()

public:
	ASelvaDecorShape();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Décor")
	ESelvaShape Shape = ESelvaShape::Sphere;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Décor")
	FLinearColor Color = FLinearColor(0.25f, 0.25f, 0.23f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Décor", meta = (ClampMin = "0", ClampMax = "1"))
	float Roughness = 0.9f;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Décor")
	TObjectPtr<UStaticMeshComponent> Mesh;

private:
	void ApplyShape();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMesh>> ShapeMeshes;
};
