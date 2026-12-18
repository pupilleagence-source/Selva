// Selva - bûche ramassable (prototype S0), répliquée.

#include "SelvaLog.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "SelvaBuildCatalog.h"
#include "SelvaShapes.h"
#include "UObject/ConstructorHelpers.h"

ASelvaLog::ASelvaLog()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetReplicateMovement(true);

	// Cylindre couché : 30 cm de diamètre, 140 cm de long.
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Root);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(SelvaShapes::CylinderPath);
	Mesh->SetStaticMesh(Cylinder.Object);
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetRelativeScale3D(FVector(0.3f, 0.3f, 1.4f));
	// Le cylindre est vertical par défaut : on le couche (son axe Z devient l'axe X de l'acteur).
	Mesh->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));

	// Vrai modèle (le rondin choisi, voir SelvaBuild::GetLogMesh) ajusté au cylindre dans OnConstruction. Le
	// cylindre reste la collision ; il devient invisible si le modèle est présent.
	Model = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Model"));
	Model->SetupAttachment(Root);
	Model->SetMobility(EComponentMobility::Movable);
	Model->SetCollisionProfileName(TEXT("NoCollision"));

	// Bloque la visée (pour être ramassée) et le décor, mais pas les joueurs (on marche dessus).
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	Mesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
}

void ASelvaLog::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyModel();
}

void ASelvaLog::ApplyModel()
{
	// Rondin de 140 cm sur 30 cm, couché le long de l'axe X de l'acteur, comme le cylindre de collision.
	UStaticMesh* LogMesh = SelvaBuild::GetLogMesh();
	const bool bModel = LogMesh && !SelvaBuild::IsBasicShape(LogMesh);
	Model->SetStaticMesh(bModel ? LogMesh : nullptr);
	Model->SetVisibility(bModel);
	if (bModel)
	{
		Model->SetRelativeTransform(SelvaBuild::FitAlong(LogMesh, FVector(-70.f, 0.f, 0.f), FVector(70.f, 0.f, 0.f), 30.f));
	}
	Mesh->SetVisibility(!bModel);
	Mesh->SetCastShadow(!bModel);
}

void ASelvaLog::BeginPlay()
{
	Super::BeginPlay();
	ApplyModel();
	SelvaShapes::ApplyColor(Mesh, FLinearColor(0.24f, 0.13f, 0.06f), 0.95f);
}

bool ASelvaLog::TryConsume()
{
	if (!HasAuthority() || bConsumed)
	{
		return false;
	}
	bConsumed = true;
	Destroy();
	return true;
}
