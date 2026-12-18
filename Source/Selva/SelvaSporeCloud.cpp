// Selva - nuage de spores. Voir SelvaSporeCloud.h.

#include "SelvaSporeCloud.h"

#include "Components/PostProcessComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaShapes.h"
#include "UObject/ConstructorHelpers.h"

ASelvaSporeCloud::ASelvaSporeCloud()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicatingMovement(false);

	Sphere = CreateDefaultSubobject<USphereComponent>(TEXT("Sphere"));
	Sphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Sphere->SetSphereRadius(Radius);
	RootComponent = Sphere;

	// Volume local : la caméra dans la sphère voit flou, assombri, teinté de vert-brun.
	Blur = CreateDefaultSubobject<UPostProcessComponent>(TEXT("Blur"));
	Blur->SetupAttachment(Sphere);
	Blur->bUnbound = false;
	Blur->BlendRadius = 120.f;
	Blur->Priority = 5.f;
	FPostProcessSettings& S = Blur->Settings;
	S.bOverride_DepthOfFieldFocalDistance = true;
	S.DepthOfFieldFocalDistance = 15.f;
	S.bOverride_DepthOfFieldFstop = true;
	S.DepthOfFieldFstop = 0.7f;
	S.bOverride_DepthOfFieldSensorWidth = true;
	S.DepthOfFieldSensorWidth = 144.f;
	S.bOverride_VignetteIntensity = true;
	S.VignetteIntensity = 1.4f;
	S.bOverride_ColorSaturation = true;
	S.ColorSaturation = FVector4(0.8f, 0.85f, 0.55f, 0.7f);
	S.bOverride_SceneColorTint = true;
	S.SceneColorTint = FLinearColor(0.85f, 0.85f, 0.65f);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(SelvaShapes::SpherePath);
	for (int32 I = 0; I < 6; ++I)
	{
		UStaticMeshComponent* Puff = CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("Puff%d"), I));
		Puff->SetupAttachment(Sphere);
		Puff->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Puff->SetCastShadow(false);
		if (SphereMesh.Succeeded())
		{
			Puff->SetStaticMesh(SphereMesh.Object);
		}
		Puffs.Add(Puff);
	}
}

ASelvaSporeCloud* ASelvaSporeCloud::Spawn(UWorld* World, const FVector& Location, float InRadius, float InDuration, AActor* Source)
{
	if (!World)
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.Owner = Source;
	Params.bDeferConstruction = true;
	ASelvaSporeCloud* Cloud = World->SpawnActor<ASelvaSporeCloud>(Location, FRotator::ZeroRotator, Params);
	if (Cloud)
	{
		Cloud->Radius = InRadius;
		Cloud->Duration = InDuration;
		Cloud->FinishSpawning(FTransform(Location));
		UE_LOG(LogSelva, Log, TEXT("[Spores] %s libère un nuage de spores (%.1f m, %.0f s)"), *GetNameSafe(Source), InRadius / 100.f, InDuration);
	}
	return Cloud;
}

void ASelvaSporeCloud::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaSporeCloud, Radius);
	DOREPLIFETIME(ASelvaSporeCloud, Duration);
}

void ASelvaSporeCloud::BeginPlay()
{
	Super::BeginPlay();
	ApplyShape();
	if (HasAuthority())
	{
		SetLifeSpan(Duration);
	}
}

void ASelvaSporeCloud::OnRep_Shape()
{
	ApplyShape();
}

void ASelvaSporeCloud::ApplyShape()
{
	Sphere->SetSphereRadius(Radius);
	FRandomStream Rand(GetUniqueID());
	for (int32 I = 0; I < Puffs.Num(); ++I)
	{
		UStaticMeshComponent* Puff = Puffs[I];
		const FVector Dir = Rand.VRand() * FVector(1.f, 1.f, 0.4f);
		Puff->SetRelativeLocation(Dir * Radius * Rand.FRandRange(0.f, 0.55f));
		Puff->SetRelativeScale3D(FVector(Radius / 100.f * Rand.FRandRange(0.6f, 1.f)));
		SelvaShapes::ApplyGhost(Puff, FLinearColor(0.55f, 0.52f, 0.32f), 0.12f);
	}
}

bool ASelvaSporeCloud::IsInside(const FVector& Point) const
{
	return FVector::DistSquared(Point, GetActorLocation()) <= FMath::Square(Radius);
}

void ASelvaSporeCloud::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	// Le nuage s'étale puis se dissipe (le flou baisse sur la dernière seconde et demie).
	const float Fade = FMath::Clamp((Duration - Age) / 1.5f, 0.f, 1.f);
	Blur->BlendWeight = Fade;
	if (!HasAuthority())
	{
		return;
	}
	NextCough -= DeltaSeconds;
	if (NextCough > 0.f)
	{
		return;
	}
	NextCough = 1.2f;
	// Les joueurs dedans toussent : un bruit que les mutants entendent à 15 m.
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Pawn = It->Get() ? It->Get()->GetPawn() : nullptr;
		if (!SelvaAI::IsLivingPlayerPawn(Pawn) || !IsInside(Pawn->GetActorLocation()))
		{
			continue;
		}
		SelvaAI::ReportNoise(Pawn, Pawn->GetActorLocation(), 1.f, TAG_SelvaNoise_Cough, 1500.f);
		if (!Coughers.Contains(Pawn))
		{
			Coughers.Add(Pawn);
			UE_LOG(LogSelva, Log, TEXT("[Spores] %s tousse dans les spores"), *Pawn->GetName());
		}
	}
}
