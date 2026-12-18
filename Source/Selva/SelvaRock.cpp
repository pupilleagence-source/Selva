// Selva - roche portée à bras.

#include "SelvaRock.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "SelvaShapes.h"
#include "UObject/ConstructorHelpers.h"

ASelvaRock::ASelvaRock()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetNetCullDistanceSquared(FMath::Square(10000.f));
	SetNetUpdateFrequency(2.f); // presque statique

	// La boîte de collision est la racine : visée (E), décor et chantiers. Elle épouse les bornes du
	// maillage, ce qui marche aussi pour un rocher importé sans collision simple.
	UBoxComponent* Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Collision"));
	Box->SetBoxExtent(GetPlaceholderSize() * 0.5f);
	Box->SetMobility(EComponentMobility::Movable);
	Box->SetCollisionProfileName(TEXT("BlockAll"));
	Box->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore); // on marche dessus, comme sur une bûche
	Box->SetCanEverAffectNavigation(false);
	SetRootComponent(Box);

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Box);
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetCollisionProfileName(TEXT("NoCollision"));
	Mesh->SetCanEverAffectNavigation(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(SelvaShapes::SpherePath);
	Mesh->SetStaticMesh(Sphere.Object);
	Mesh->SetRelativeScale3D(GetPlaceholderSize() / 100.f);
}

void ASelvaRock::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaRock, RockMesh);
}

void ASelvaRock::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshLook();
}

void ASelvaRock::BeginPlay()
{
	Super::BeginPlay();
	RefreshLook();
}

void ASelvaRock::OnRep_Look()
{
	RefreshLook();
}

void ASelvaRock::RefreshLook()
{
	UBoxComponent* Box = Cast<UBoxComponent>(GetRootComponent());
	if (RockMesh)
	{
		// Vrai rocher : taille donnée par l'échelle de l'acteur ; la boîte suit ses bornes, posée au sol.
		Mesh->SetStaticMesh(RockMesh);
		const FBox Bounds = RockMesh->GetBoundingBox();
		const FVector Extent = Bounds.GetExtent().ComponentMax(FVector(5.f));
		if (Box)
		{
			Box->SetBoxExtent(Extent);
		}
		Mesh->SetRelativeScale3D(FVector::OneVector);
		Mesh->SetRelativeLocation(-Bounds.GetCenter());
		Mesh->SetRelativeRotation(FRotator::ZeroRotator);
		return;
	}
	// Rocher par défaut (Rain Forest Pack), ramené à la taille provisoire, tourné au hasard.
	if (UStaticMesh* Default = GetDefaultMesh())
	{
		const float Scale = GetDefaultMeshScale();
		const FBox Bounds = Default->GetBoundingBox();
		const FIntVector DefCell(FMath::RoundToInt(GetActorLocation().X / 10.f), FMath::RoundToInt(GetActorLocation().Y / 10.f), 0);
		const FRotator Spin(0.f, static_cast<float>((GetTypeHash(DefCell) * 2654435761u >> 12) % 360), 0.f);
		Mesh->SetStaticMesh(Default);
		Mesh->SetRelativeScale3D(FVector(Scale));
		Mesh->SetRelativeRotation(Spin);
		Mesh->SetRelativeLocation(-Spin.RotateVector(Bounds.GetCenter() * Scale));
		if (Box)
		{
			Box->SetBoxExtent((Bounds.GetExtent() * Scale).ComponentMax(FVector(5.f)));
		}
		return;
	}
	// Forme provisoire : sphère grise aplatie, légèrement différente d'une roche à l'autre.
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, SelvaShapes::SpherePath);
	Mesh->SetStaticMesh(Sphere);
	// Graine tirée de la position (la même sur toutes les machines, contrairement au nom).
	const FIntVector Cell(FMath::RoundToInt(GetActorLocation().X / 10.f), FMath::RoundToInt(GetActorLocation().Y / 10.f), 0);
	const uint32 Seed = GetTypeHash(Cell) * 2654435761u;
	const FVector Wobble(1.f + ((Seed & 0xF) / 15.f - 0.5f) * 0.25f, 1.f + (((Seed >> 4) & 0xF) / 15.f - 0.5f) * 0.25f, 1.f + (((Seed >> 8) & 0xF) / 15.f - 0.5f) * 0.3f);
	const FVector Size = GetPlaceholderSize() * Wobble;
	Mesh->SetRelativeScale3D(Size / 100.f);
	Mesh->SetRelativeLocation(FVector::ZeroVector);
	Mesh->SetRelativeRotation(FRotator(0.f, static_cast<float>((Seed >> 12) % 360), ((Seed >> 20) % 11) - 5.f));
	if (Box)
	{
		Box->SetBoxExtent(Size * 0.5f);
	}
	SelvaShapes::ApplyColor(Mesh, PlaceholderColor, 0.95f);
}

UStaticMesh* ASelvaRock::GetDefaultMesh()
{
	static TWeakObjectPtr<UStaticMesh> Cached;
	static bool bTried = false;
	if (!bTried)
	{
		bTried = true;
		Cached = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/RainforestPack/Meshes/Rocks/SM_Rock01_Moss.SM_Rock01_Moss"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	return Cached.Get();
}

float ASelvaRock::GetDefaultMeshScale()
{
	const UStaticMesh* Default = GetDefaultMesh();
	const float Biggest = Default ? Default->GetBoundingBox().GetSize().GetMax() : 0.f;
	return Biggest > KINDA_SMALL_NUMBER ? GetPlaceholderSize().GetMax() / Biggest : 1.f;
}

FSelvaHeldRock ASelvaRock::MakeHeld() const
{
	FSelvaHeldRock Held;
	Held.Mesh = RockMesh;
	Held.Scale = GetActorScale3D();
	return Held;
}

bool ASelvaRock::TryConsume()
{
	if (!HasAuthority() || bConsumed)
	{
		return false;
	}
	bConsumed = true;
	Destroy();
	return true;
}

ASelvaRock* ASelvaRock::SpawnRock(UWorld* World, const FVector& Location, float Yaw, const FSelvaHeldRock& Look, const AActor* Ignore)
{
	if (!World)
	{
		return nullptr;
	}
	// Posée sur le sol sous le point demandé (sans s'arrêter sur les joueurs).
	FVector Spot = Location;
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaSpawnRock), false, Ignore);
	FCollisionResponseParams Responses = FCollisionResponseParams::DefaultResponseParam;
	Responses.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
	if (World->LineTraceSingleByChannel(Hit, Location + FVector(0.f, 0.f, 150.f), Location - FVector(0.f, 0.f, 600.f), ECC_WorldStatic, Params, Responses))
	{
		Spot = Hit.ImpactPoint;
	}
	const FVector Scale = Look.Scale.IsNearlyZero() ? FVector::OneVector : Look.Scale;
	float HalfHeight = GetPlaceholderSize().Z * 0.5f * Scale.Z;
	if (!Look.Mesh && GetDefaultMesh())
	{
		HalfHeight = GetDefaultMesh()->GetBoundingBox().GetExtent().Z * GetDefaultMeshScale() * Scale.Z;
	}
	else if (Look.Mesh)
	{
		HalfHeight = Look.Mesh->GetBoundingBox().GetExtent().Z * Scale.Z;
	}
	const FTransform Transform(FRotator(0.f, Yaw, 0.f), Spot + FVector(0.f, 0.f, HalfHeight * 0.85f), Scale);
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SpawnParams.bDeferConstruction = true;
	ASelvaRock* Rock = World->SpawnActor<ASelvaRock>(ASelvaRock::StaticClass(), Transform, SpawnParams);
	if (Rock)
	{
		Rock->RockMesh = Look.Mesh;
		Rock->FinishSpawning(Transform);
	}
	return Rock;
}
