// Selva - acteurs du bestiaire (lot 7). Voir SelvaBestiaryActors.h.

#include "SelvaBestiaryActors.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "UObject/ConstructorHelpers.h"
#include "Selva.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaFireDamageType.h"
#include "SelvaShapes.h"

namespace
{
	bool IsFireDamage(const FDamageEvent& DamageEvent)
	{
		return DamageEvent.DamageTypeClass && DamageEvent.DamageTypeClass->IsChildOf(USelvaFireDamageType::StaticClass());
	}

	UStaticMeshComponent* MakeShapePart(AActor* Owner, const TCHAR* Name, UStaticMesh* Mesh, USceneComponent* Parent)
	{
		UStaticMeshComponent* C = Owner->CreateDefaultSubobject<UStaticMeshComponent>(Name);
		C->SetStaticMesh(Mesh);
		C->SetupAttachment(Parent);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return C;
	}

	FVector GroundBelow(UWorld* World, const FVector& Location)
	{
		FHitResult Hit;
		FCollisionObjectQueryParams Objects(ECC_WorldStatic);
		if (World->LineTraceSingleByObjectType(Hit, Location + FVector(0.f, 0.f, 100.f), Location - FVector(0.f, 0.f, 600.f), Objects))
		{
			return Hit.ImpactPoint;
		}
		return Location - FVector(0.f, 0.f, 90.f);
	}
}

// ------------------------------------------------------------------------------------------
// Mur de racines
// ------------------------------------------------------------------------------------------

ASelvaRootWall::ASelvaRootWall()
{
	bReplicates = true;
	SetReplicatingMovement(true);
	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
	Box->SetBoxExtent(FVector(30.f, 250.f, 150.f));
	Box->SetCollisionProfileName(TEXT("BlockAll"));
	Box->SetCanEverAffectNavigation(false);
	RootComponent = Box;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(SelvaShapes::CylinderPath);
	for (int32 I = 0; I < 7; ++I)
	{
		UStaticMeshComponent* Root = MakeShapePart(this, *FString::Printf(TEXT("Root%d"), I), CylinderMesh.Object, Box);
		const float Y = -225.f + 75.f * I;
		Root->SetRelativeLocationAndRotation(FVector(0.f, Y, 0.f), FRotator(0.f, 0.f, (I % 2 ? 12.f : -10.f)));
		Root->SetRelativeScale3D(FVector(0.35f, 0.35f, 3.f));
		Roots.Add(Root);
	}
	InitialLifeSpan = 45.f;
}

ASelvaRootWall* ASelvaRootWall::Spawn(UWorld* World, const FVector& Location, const FVector& Facing, float Width, AActor* Source)
{
	if (!World)
	{
		return nullptr;
	}
	const FVector Ground = GroundBelow(World, Location);
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASelvaRootWall* Wall = World->SpawnActor<ASelvaRootWall>(Ground + FVector(0.f, 0.f, 150.f), Facing.GetSafeNormal2D().Rotation(), Params);
	if (Wall)
	{
		Wall->Box->SetBoxExtent(FVector(30.f, Width * 0.5f, 150.f));
		for (UStaticMeshComponent* Root : Wall->Roots)
		{
			SelvaShapes::ApplyColor(Root, FLinearColor(0.16f, 0.09f, 0.04f), 0.9f);
		}
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s fait jaillir un mur de racines (%.1f m) en %s"), *GetNameSafe(Source), Width / 100.f, *Wall->GetActorLocation().ToCompactString());
	}
	return Wall;
}

float ASelvaRootWall::TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	if (!HasAuthority() || IsActorBeingDestroyed())
	{
		return 0.f;
	}
	const float Amount = DamageAmount * (IsFireDamage(DamageEvent) ? USelvaFireDamageType::PlantMultiplier : 1.f);
	Health -= Amount;
	if (Health <= 0.f)
	{
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] Mur de racines tranché"));
		Destroy();
	}
	return Amount;
}

// ------------------------------------------------------------------------------------------
// Forme pendue inerte
// ------------------------------------------------------------------------------------------

ASelvaHangedShape::ASelvaHangedShape()
{
	bReplicates = true;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(SelvaShapes::CylinderPath);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(SelvaShapes::SpherePath);
	Body = MakeShapePart(this, TEXT("Body"), CylinderMesh.Object, Root);
	Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly); // on peut le frapper (rien ne se passe)
	Body->SetCollisionResponseToAllChannels(ECR_Ignore);
	Body->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	Body->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Head = MakeShapePart(this, TEXT("Head"), SphereMesh.Object, Root);
	Vine = MakeShapePart(this, TEXT("Vine"), CylinderMesh.Object, Root);
}

ASelvaHangedShape* ASelvaHangedShape::Spawn(UWorld* World, const FVector& Ceiling, float Height)
{
	if (!World)
	{
		return nullptr;
	}
	// Mêmes proportions que le Pendu (formes de MakePendu, capsule de Height cm).
	const float S = Height / 180.f;
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector Center = Ceiling - FVector(0.f, 0.f, Height * 0.5f + 100.f * S);
	ASelvaHangedShape* Shape = World->SpawnActor<ASelvaHangedShape>(Center, FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f), Params);
	if (Shape)
	{
		const FLinearColor Wrap(0.26f, 0.2f, 0.14f);
		Shape->Body->SetRelativeLocation(FVector(0.f, 0.f, -5.f * S));
		Shape->Body->SetRelativeScale3D(FVector(0.32f, 0.28f, 1.6f) * S);
		Shape->Head->SetRelativeLocation(FVector(0.f, 0.f, 78.f * S));
		Shape->Head->SetRelativeScale3D(FVector(0.24f) * S);
		Shape->Vine->SetRelativeLocation(FVector(0.f, 0.f, 140.f * S));
		Shape->Vine->SetRelativeScale3D(FVector(0.04f, 0.04f, 1.0f) * S);
		SelvaShapes::ApplyColor(Shape->Body, Wrap);
		SelvaShapes::ApplyColor(Shape->Head, Wrap);
		SelvaShapes::ApplyColor(Shape->Vine, FLinearColor(0.12f, 0.16f, 0.06f));
	}
	return Shape;
}

float ASelvaHangedShape::TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	// Inerte : un vieux corps desséché. Brûler sa liane le fait tomber, sans plus.
	if (HasAuthority() && IsFireDamage(DamageEvent))
	{
		Destroy();
	}
	return 0.f;
}

// ------------------------------------------------------------------------------------------
// Cocon
// ------------------------------------------------------------------------------------------

float ASelvaCocoon::HatchTime = 15.f;

ASelvaCocoon::ASelvaCocoon()
{
	bReplicates = true;
	PrimaryActorTick.bCanEverTick = true;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(SelvaShapes::SpherePath);
	Shell = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Shell"));
	Shell->SetStaticMesh(SphereMesh.Object);
	Shell->SetRelativeScale3D(FVector(0.6f, 0.6f, 0.9f));
	Shell->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	Shell->SetCanEverAffectNavigation(false);
	RootComponent = Shell;
}

ASelvaCocoon* ASelvaCocoon::Spawn(UWorld* World, const FVector& Location)
{
	if (!World)
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	ASelvaCocoon* Cocoon = World->SpawnActor<ASelvaCocoon>(GroundBelow(World, Location) + FVector(0.f, 0.f, 45.f), FRotator::ZeroRotator, Params);
	if (Cocoon)
	{
		SelvaShapes::ApplyColor(Cocoon->Shell, FLinearColor(0.6f, 0.55f, 0.42f), 0.5f);
	}
	return Cocoon;
}

void ASelvaCocoon::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority())
	{
		return;
	}
	Age += DeltaSeconds;
	if (Age >= HatchTime)
	{
		TArray<ASelvaEnemyCharacter*> Spawned;
		ASelvaEnemyCharacter::SpawnGroup(GetWorld(), GetActorLocation(), 1, nullptr, 0.f, 80.f, &Spawned);
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] Un cocon éclot : %d Greffé"), Spawned.Num());
		Destroy();
	}
}

float ASelvaCocoon::TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	if (!HasAuthority() || IsActorBeingDestroyed())
	{
		return 0.f;
	}
	Health -= DamageAmount * (IsFireDamage(DamageEvent) ? 3.f : 1.f);
	if (Health <= 0.f)
	{
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] Cocon %s"), IsFireDamage(DamageEvent) ? TEXT("brûlé") : TEXT("crevé"));
		Destroy();
	}
	return DamageAmount;
}
