// Selva - bassin d'essai de la nage. Voir SelvaSwimPool.h.

#include "SelvaSwimPool.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "UObject/ConstructorHelpers.h"
#include "Selva.h"
#include "SelvaShapes.h"
#include "SelvaWater.h"

namespace
{
	const FLinearColor Stone(0.32f, 0.31f, 0.28f);
	const FLinearColor Sand(0.55f, 0.48f, 0.34f);
	const FLinearColor Tile(0.2f, 0.3f, 0.3f);
	const FLinearColor Dark(0.22f, 0.21f, 0.2f);
}

ASelvaSwimPool::ASelvaSwimPool()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	constexpr float T = 60.f;              // mur mince
	constexpr float BankDepth = 300.f;     // berge +X
	constexpr float LedgeDepth = 220.f;    // rebord -Y
	constexpr float TerraceDepth = 300.f;  // terrasse -X
	const float OuterX = InnerX + BankDepth;
	const float OuterY = InnerY + T;

	// Fond (dalle sous tout le bassin).
	AddBlock(TEXT("Floor"), FVector(0.f, 0.f, FloorTop - 10.f), FVector(2.f * InnerX + BankDepth + TerraceDepth + 200.f, 2.f * InnerY + LedgeDepth + T + 200.f, 20.f), FRotator::ZeroRotator, Tile);

	// +X : berge 80 cm au-dessus de l'eau, puis rampe vers le sol.
	AddBlock(TEXT("Bank"), FVector(InnerX + BankDepth * 0.5f, -LedgeDepth * 0.5f + T * 0.5f, BankTop * 0.5f), FVector(BankDepth, 2.f * InnerY + LedgeDepth + T, BankTop), FRotator::ZeroRotator, Stone);
	{
		const float Run = 1000.f;
		const float Pitch = FMath::RadiansToDegrees(FMath::Atan2(BankTop, Run));
		const float Len = FMath::Sqrt(Run * Run + BankTop * BankTop);
		const FRotator R(-Pitch, 0.f, 0.f);
		const FVector TopCenter(OuterX + Run * 0.5f, 0.f, BankTop * 0.5f);
		AddBlock(TEXT("BankRamp"), TopCenter - R.RotateVector(FVector::UpVector) * 10.f, FVector(Len, 400.f, 20.f), R, Dark);
	}

	// +Y : mur haut (2,10 m au-dessus de l'eau).
	AddBlock(TEXT("HighWall"), FVector(-TerraceDepth * 0.5f, InnerY + T * 0.5f, HighWallTop * 0.5f), FVector(2.f * InnerX + TerraceDepth, T, HighWallTop), FRotator::ZeroRotator, Stone);

	// -Y : rebord bas (50 cm au-dessus de l'eau), assez large pour s'y tenir.
	AddBlock(TEXT("LowLedge"), FVector(-TerraceDepth * 0.5f, -InnerY - LedgeDepth * 0.5f, LowLedgeTop * 0.5f), FVector(2.f * InnerX + TerraceDepth, LedgeDepth, LowLedgeTop), FRotator::ZeroRotator, Stone);

	// -X : plage en pente douce depuis la terrasse jusqu'au fond, puis terrasse et rampe extérieure.
	{
		const float Run = BeachBottomX + InnerX; // 800
		const float Rise = BeachTop - FloorTop;   // 320
		const float Pitch = FMath::RadiansToDegrees(FMath::Atan2(Rise, Run));
		const float Len = FMath::Sqrt(Run * Run + Rise * Rise);
		const FRotator R(-Pitch, 0.f, 0.f);
		const FVector TopCenter((-InnerX + BeachBottomX) * 0.5f, 0.f, (BeachTop + FloorTop) * 0.5f);
		AddBlock(TEXT("Beach"), TopCenter - R.RotateVector(FVector::UpVector) * 10.f, FVector(Len, 2.f * InnerY, 20.f), R, Sand);
		// Remplissage sous la plage (pas de vide où se coincer).
		AddBlock(TEXT("BeachFill"), FVector(-InnerX + Run * 0.25f, 0.f, (BeachTop * 0.5f) * 0.5f), FVector(Run * 0.5f, 2.f * InnerY, BeachTop * 0.5f), FRotator::ZeroRotator, Sand);
	}
	AddBlock(TEXT("Terrace"), FVector(-InnerX - TerraceDepth * 0.5f, 0.f, BeachTop * 0.5f), FVector(TerraceDepth, 2.f * InnerY, BeachTop), FRotator::ZeroRotator, Sand);
	{
		const float Run = 900.f;
		const float Pitch = FMath::RadiansToDegrees(FMath::Atan2(BeachTop, Run));
		const float Len = FMath::Sqrt(Run * Run + BeachTop * BeachTop);
		const FRotator R(Pitch, 0.f, 0.f);
		const FVector TopCenter(-InnerX - TerraceDepth - Run * 0.5f, 0.f, BeachTop * 0.5f);
		AddBlock(TEXT("TerraceRamp"), TopCenter - R.RotateVector(FVector::UpVector) * 10.f, FVector(Len, 400.f, 20.f), R, Dark);
	}
	(void)OuterY;

	// Surface translucide, visible d'en haut et d'en dessous.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(SelvaShapes::PlanePath);
	SurfaceTop = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SurfaceTop"));
	SurfaceBottom = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SurfaceBottom"));
	for (UStaticMeshComponent* Comp : { SurfaceTop.Get(), SurfaceBottom.Get() })
	{
		Comp->SetupAttachment(RootComponent);
		Comp->SetStaticMesh(Plane.Object);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCastShadow(false);
		Comp->SetRelativeScale3D(FVector(InnerX / 50.f, InnerY / 50.f, 1.f));
	}
	SurfaceTop->SetRelativeLocation(FVector(0.f, 0.f, WaterTop - 1.f));
	SurfaceBottom->SetRelativeLocationAndRotation(FVector(0.f, 0.f, WaterTop - 1.5f), FRotator(0.f, 0.f, 180.f));
}

UStaticMeshComponent* ASelvaSwimPool::AddBlock(const TCHAR* Name, const FVector& Center, const FVector& Size, const FRotator& Rotation, const FLinearColor& Color)
{
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(SelvaShapes::CubePath);
	UStaticMeshComponent* Block = CreateDefaultSubobject<UStaticMeshComponent>(Name);
	Block->SetupAttachment(RootComponent);
	Block->SetStaticMesh(Cube.Object);
	Block->SetRelativeLocationAndRotation(Center, Rotation);
	Block->SetRelativeScale3D(Size / 100.f);
	Block->SetCollisionProfileName(TEXT("BlockAll"));
	Block->ComponentTags.Add(FName(*Color.ToString()));
	Blocks.Add(Block);
	return Block;
}

void ASelvaSwimPool::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() != NM_DedicatedServer && !bColorsApplied)
	{
		bColorsApplied = true;
		for (UStaticMeshComponent* Block : Blocks)
		{
			FLinearColor Color = Stone;
			if (Block->ComponentTags.Num() > 0)
			{
				Color.InitFromString(Block->ComponentTags[0].ToString());
			}
			SelvaShapes::ApplyColor(Block, Color, 0.9f);
		}
		SelvaShapes::ApplyGhost(SurfaceTop, FLinearColor(0.1f, 0.42f, 0.45f), 0.38f);
		SelvaShapes::ApplyGhost(SurfaceBottom, FLinearColor(0.12f, 0.45f, 0.5f), 0.5f);
	}
	if (HasAuthority())
	{
		const FVector Center = ToWorld(FVector(0.f, 0.f, (FloorTop + WaterTop) * 0.5f));
		Water = ASelvaWaterZone::Spawn(GetWorld(), Center, FVector(InnerX, InnerY, (WaterTop - FloorTop) * 0.5f));
		if (Water.IsValid())
		{
			Water->bShowSurface = false;
			Water->bAlwaysRelevant = true;
			Water->OnConstruction(Water->GetActorTransform());
			Water->ForceNetUpdate();
		}
		UE_LOG(LogSelva, Log, TEXT("[Nage] bassin d'essai %s, surface de l'eau à %.0f"), *GetActorLocation().ToCompactString(), GetWaterSurfaceZ());
	}
}

void ASelvaSwimPool::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HasAuthority() && Water.IsValid())
	{
		Water->Destroy();
	}
	Super::EndPlay(EndPlayReason);
}

ASelvaSwimPool* ASelvaSwimPool::Spawn(UWorld* World, const FVector& Location, float Yaw)
{
	if (!World)
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<ASelvaSwimPool>(ASelvaSwimPool::StaticClass(), FTransform(FRotator(0.f, Yaw, 0.f), Location), Params);
}
