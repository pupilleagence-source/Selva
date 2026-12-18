// Selva - camp de capture provisoire. Voir SelvaCaptureCamp.h.

#include "SelvaCaptureCamp.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"
#include "Net/UnrealNetwork.h"
#include "Selva.h"
#include "SelvaShapes.h"

namespace
{
	// Cage : intérieur de 3 m sur 3 m, murs de 2,5 m, porte sur le côté +X (vers le feu).
	constexpr float CageHalf = 160.f;
	constexpr float WallHeight = 250.f;
	constexpr float WallThick = 20.f;
	constexpr int32 MaxPosts = 4;
	const FVector CrateSpots[] = { FVector(900.f, 650.f, 0.f), FVector(-750.f, 850.f, 0.f), FVector(350.f, -1050.f, 0.f) };
	const FVector PostSpots[] = { FVector(1500.f, 450.f, 0.f), FVector(-1300.f, -700.f, 0.f), FVector(0.f, 1500.f, 0.f), FVector(-200.f, -1600.f, 0.f) };
}

ASelvaCaptureCamp::ASelvaCaptureCamp()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	PrimaryActorTick.bCanEverTick = false;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	// Cage de tôle : trois murs, toit, sol de pierre (pour frotter le lien), porte.
	MakeBlock(TEXT("CageBack"), FVector(-CageHalf, 0.f, WallHeight * 0.5f), FVector(WallThick, CageHalf * 2.f + WallThick, WallHeight), true);
	MakeBlock(TEXT("CageLeft"), FVector(0.f, -CageHalf, WallHeight * 0.5f), FVector(CageHalf * 2.f, WallThick, WallHeight), true);
	MakeBlock(TEXT("CageRight"), FVector(0.f, CageHalf, WallHeight * 0.5f), FVector(CageHalf * 2.f, WallThick, WallHeight), true);
	MakeBlock(TEXT("CageRoof"), FVector(0.f, 0.f, WallHeight + 5.f), FVector(CageHalf * 2.f + WallThick, CageHalf * 2.f + WallThick, 10.f), true);
	MakeBlock(TEXT("CageStone"), FVector(-CageHalf + 45.f, CageHalf - 45.f, 20.f), FVector(50.f, 50.f, 40.f), true);
	Door = MakeBlock(TEXT("CageDoor"), FVector(CageHalf, 0.f, WallHeight * 0.5f), FVector(WallThick, CageHalf * 2.f + WallThick, WallHeight), true);

	// Feu, tentes.
	Fire = MakeBlock(TEXT("Fire"), FVector(550.f, 0.f, 25.f), FVector(80.f, 80.f, 50.f), false);
	MakeBlock(TEXT("TentA"), FVector(-800.f, -550.f, 110.f), FVector(350.f, 250.f, 220.f), true);
	MakeBlock(TEXT("TentB"), FVector(700.f, -500.f, 110.f), FVector(300.f, 250.f, 220.f), true);

	// Caisses (cachettes du sac) et postes de garde.
	for (int32 i = 0; i < UE_ARRAY_COUNT(CrateSpots); ++i)
	{
		Crates.Add(MakeBlock(*FString::Printf(TEXT("Crate%d"), i), CrateSpots[i] + FVector(0.f, 0.f, 45.f), FVector(110.f, 80.f, 90.f), true));
	}
	for (int32 i = 0; i < MaxPosts; ++i)
	{
		Posts.Add(MakeBlock(*FString::Printf(TEXT("GuardPost%d"), i), PostSpots[i] + FVector(0.f, 0.f, 100.f), FVector(40.f, 40.f, 200.f), true));
	}
}

UStaticMeshComponent* ASelvaCaptureCamp::MakeBlock(const TCHAR* Name, const FVector& Location, const FVector& Size, bool bCollide)
{
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(SelvaShapes::CubePath);
	UStaticMeshComponent* Block = CreateDefaultSubobject<UStaticMeshComponent>(Name);
	Block->SetupAttachment(Root);
	Block->SetStaticMesh(Cube.Object);
	Block->SetRelativeLocation(Location);
	Block->SetRelativeScale3D(Size / 100.f); // le cube du moteur fait 1 m
	Block->SetCollisionProfileName(bCollide ? TEXT("BlockAll") : TEXT("NoCollision"));
	Block->SetCanEverAffectNavigation(false);
	Blocks.Add(Block);
	return Block;
}

void ASelvaCaptureCamp::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaCaptureCamp, bDoorOpen);
	DOREPLIFETIME(ASelvaCaptureCamp, GuardPosts);
}

void ASelvaCaptureCamp::BeginPlay()
{
	Super::BeginPlay();
	ApplyLook();
	OnRep_Door();
	OnRep_Guards();
}

void ASelvaCaptureCamp::ApplyLook()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	for (UStaticMeshComponent* Block : Blocks)
	{
		SelvaShapes::ApplyColor(Block, FLinearColor(0.32f, 0.32f, 0.3f), 0.9f); // blocs gris
	}
	SelvaShapes::ApplyColor(Door, FLinearColor(0.22f, 0.2f, 0.18f), 0.6f);
	SelvaShapes::ApplyColor(Fire, FLinearColor(1.f, 0.4f, 0.08f), 1.f);
}

FTransform ASelvaCaptureCamp::GetCageSpot(int32 Index) const
{
	// Quatre places dans la cage, tournées vers la porte.
	const FVector Local(20.f - 90.f * ((Index / 2) % 2), -55.f + 110.f * (Index % 2), 100.f);
	return FTransform(GetActorRotation(), GetActorTransform().TransformPosition(Local));
}

FVector ASelvaCaptureCamp::GetDoorLocation() const
{
	return GetActorTransform().TransformPosition(FVector(CageHalf, 0.f, 100.f));
}

bool ASelvaCaptureCamp::IsInsideCage(const FVector& Point) const
{
	const FVector Local = GetActorTransform().InverseTransformPosition(Point);
	return FMath::Abs(Local.X) < CageHalf && FMath::Abs(Local.Y) < CageHalf && Local.Z < WallHeight + 100.f;
}

bool ASelvaCaptureCamp::IsInsideCamp(const FVector& Point) const
{
	return FVector::Dist2D(Point, GetActorLocation()) < CampRadius;
}

void ASelvaCaptureCamp::SetDoorOpen(bool bOpen)
{
	if (HasAuthority() && bDoorOpen != bOpen)
	{
		bDoorOpen = bOpen;
		OnRep_Door();
		UE_LOG(LogSelva, Log, TEXT("[Capture] Porte de la cage %s"), bOpen ? TEXT("ouverte") : TEXT("refermée"));
	}
}

void ASelvaCaptureCamp::OnRep_Door()
{
	if (Door)
	{
		Door->SetVisibility(!bDoorOpen);
		Door->SetCollisionEnabled(bDoorOpen ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
	}
}

void ASelvaCaptureCamp::OnRep_Guards()
{
	for (int32 i = 0; i < Posts.Num(); ++i)
	{
		Posts[i]->SetVisibility(i < GuardPosts);
		Posts[i]->SetCollisionEnabled(i < GuardPosts ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	}
}

FVector ASelvaCaptureCamp::GetStashLocation() const
{
	const int32 Index = StashIndex % UE_ARRAY_COUNT(CrateSpots);
	// À côté de la caisse, côté camp.
	return GetActorTransform().TransformPosition(CrateSpots[Index] * 0.85f + FVector(0.f, 0.f, 60.f));
}

void ASelvaCaptureCamp::OnEscaped(const AActor* Who, float Seconds)
{
	++EscapeCount;
	StashIndex += 1 + FMath::RandRange(0, 1); // le sac change de cachette
	GuardPosts = FMath::Min(MaxPosts, GuardPosts + 1); // une ronde de plus
	OnRep_Guards();
	UE_LOG(LogSelva, Log, TEXT("[Capture] %s s'est évadé du camp en %.0f s (%d évasions : nouvelle cachette du sac, %d postes de garde)"),
		*GetNameSafe(Who), Seconds, EscapeCount, GuardPosts);
}
