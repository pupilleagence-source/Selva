// Selva - forme de décor colorée.

#include "SelvaDecorShape.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "SelvaShapes.h"
#include "UObject/ConstructorHelpers.h"

ASelvaDecorShape::ASelvaDecorShape()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	Mesh->SetMobility(EComponentMobility::Static);
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));

	// Même ordre que ESelvaShape.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(SelvaShapes::CubePath);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(SelvaShapes::SpherePath);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(SelvaShapes::CylinderPath);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(SelvaShapes::ConePath);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(SelvaShapes::PlanePath);
	ShapeMeshes = { Cube.Object, Sphere.Object, Cylinder.Object, Cone.Object, Plane.Object };

	Mesh->SetStaticMesh(Sphere.Object);
}

void ASelvaDecorShape::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyShape();
}

void ASelvaDecorShape::BeginPlay()
{
	Super::BeginPlay();
	ApplyShape();
}

void ASelvaDecorShape::ApplyShape()
{
	const int32 Index = static_cast<int32>(Shape);
	if (ShapeMeshes.IsValidIndex(Index) && ShapeMeshes[Index])
	{
		Mesh->SetStaticMesh(ShapeMeshes[Index]);
	}
	SelvaShapes::ApplyColor(Mesh, Color, Roughness);
}
