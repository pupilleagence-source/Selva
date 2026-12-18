// Selva - feu sur une construction en bois (voir l'en-tête).

#include "SelvaStructureFire.h"

#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaBuildSite.h"
#include "SelvaFireDamageType.h"
#include "SelvaShapes.h"

namespace
{
	constexpr float BurnTickSeconds = 0.5f;
}

ASelvaStructureFire::ASelvaStructureFire()
{
	bReplicates = true;
	SetNetUpdateFrequency(2.f);
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
}

void ASelvaStructureFire::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaStructureFire, Site);
}

ASelvaStructureFire* ASelvaStructureFire::FindFor(const ASelvaBuildSite* InSite)
{
	if (!InSite)
	{
		return nullptr;
	}
	for (TActorIterator<ASelvaStructureFire> It(InSite->GetWorld()); It; ++It)
	{
		if (It->Site == InSite && !It->IsActorBeingDestroyed())
		{
			return *It;
		}
	}
	return nullptr;
}

ASelvaStructureFire* ASelvaStructureFire::Ignite(ASelvaBuildSite* InSite, AActor* By)
{
	if (!InSite || !InSite->HasAuthority() || !InSite->IsFlammable() || FindFor(InSite))
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.bDeferConstruction = true;
	ASelvaStructureFire* Fire = InSite->GetWorld()->SpawnActor<ASelvaStructureFire>(ASelvaStructureFire::StaticClass(), InSite->GetActorTransform(), Params);
	if (Fire)
	{
		Fire->Site = InSite;
		Fire->Igniter = By;
		Fire->FinishSpawning(InSite->GetActorTransform());
		UE_LOG(LogSelva, Log, TEXT("[Équipement] %s prend feu (allumé par %s)"), *InSite->GetName(), *GetNameSafe(By));
	}
	return Fire;
}

void ASelvaStructureFire::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority())
	{
		GetWorldTimerManager().SetTimer(BurnTimer, this, &ASelvaStructureFire::ServerBurnTick, BurnTickSeconds, true);
	}
	if (GetNetMode() == NM_DedicatedServer)
	{
		SetActorTickEnabled(false);
		return;
	}
	// Flammes provisoires : quelques cônes orangés sur l'emprise de la structure, et une lumière.
	FVector Extent(100.f, 100.f, 100.f);
	FVector Center = GetActorLocation();
	if (Site)
	{
		FVector Origin;
		Site->GetActorBounds(true, Origin, Extent);
		Center = Origin;
	}
	const int32 Count = FMath::Clamp(FMath::RoundToInt(Extent.Size2D() / 80.f), 3, 8);
	for (int32 i = 0; i < Count; ++i)
	{
		UStaticMeshComponent* Flame = NewObject<UStaticMeshComponent>(this);
		Flame->SetupAttachment(Root);
		Flame->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, SelvaShapes::ConePath));
		Flame->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Flame->SetCastShadow(false);
		Flame->SetUsingAbsoluteLocation(true);
		Flame->SetUsingAbsoluteRotation(true);
		Flame->RegisterComponent();
		const FVector Offset(FMath::FRandRange(-Extent.X, Extent.X) * 0.7f, FMath::FRandRange(-Extent.Y, Extent.Y) * 0.7f, FMath::FRandRange(-0.3f, 0.6f) * Extent.Z);
		Flame->SetWorldLocation(Center + Offset);
		Flame->SetWorldScale3D(FVector(0.5f, 0.5f, 0.9f));
		SelvaShapes::ApplyColor(Flame, FLinearColor(1.f, 0.35f, 0.05f));
		Flames.Add(Flame);
	}
	Light = NewObject<UPointLightComponent>(this);
	Light->SetupAttachment(Root);
	Light->SetUsingAbsoluteLocation(true);
	Light->RegisterComponent();
	Light->SetWorldLocation(Center + FVector(0.f, 0.f, Extent.Z * 0.5f));
	Light->SetLightColor(FLinearColor(1.f, 0.5f, 0.15f));
	Light->SetIntensityUnits(ELightUnits::Candelas);
	Light->SetIntensity(400.f);
	Light->SetAttenuationRadius(1500.f);
	Light->SetCastShadows(false);
}

void ASelvaStructureFire::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// Flammes qui dansent (cosmétique, chez chacun).
	const float T = GetWorld()->GetTimeSeconds();
	for (int32 i = 0; i < Flames.Num(); ++i)
	{
		if (Flames[i])
		{
			const float Wave = 0.75f + 0.35f * FMath::Sin(T * 9.f + i * 1.7f);
			Flames[i]->SetWorldScale3D(FVector(0.5f, 0.5f, 0.9f * Wave));
		}
	}
	if (Light)
	{
		Light->SetIntensity(400.f * (0.85f + 0.15f * FMath::Sin(T * 13.f)));
	}
}

void ASelvaStructureFire::ServerBurnTick()
{
	if (!Site || Site->IsRemoved() || Site->IsActorBeingDestroyed())
	{
		Destroy();
		return;
	}
	BurnTime += BurnTickSeconds;
	const FVector Center = Site->GetActorLocation();

	// Ce qui se tient dans le feu brûle (joueurs compris : on ne reste pas dans une cabane en feu).
	TArray<AActor*> Pawns;
	UGameplayStatics::GetAllActorsOfClass(this, APawn::StaticClass(), Pawns);
	for (AActor* Actor : Pawns)
	{
		if (FVector::Dist2D(Actor->GetActorLocation(), Center) < BurnRadius && FMath::Abs(Actor->GetActorLocation().Z - Center.Z) < 300.f)
		{
			UGameplayStatics::ApplyDamage(Actor, BurnDamage, nullptr, this, USelvaFireDamageType::StaticClass());
		}
	}
	if (FMath::Fmod(BurnTime, 2.f) < BurnTickSeconds)
	{
		SelvaAI::ReportNoise(this, Center, 0.6f, TAG_SelvaNoise_Impact, 2500.f);
	}

	// Propagation aux constructions en bois voisines.
	if (!bSpread && BurnTime >= SpreadTime)
	{
		bSpread = true;
		for (TActorIterator<ASelvaBuildSite> It(GetWorld()); It; ++It)
		{
			if (*It != Site && It->IsFlammable() && FVector::Dist(It->GetActorLocation(), Center) < SpreadRadius)
			{
				Ignite(*It, this);
			}
		}
	}
	if (BurnTime >= DestroyTime)
	{
		GetWorldTimerManager().ClearTimer(BurnTimer);
		ASelvaBuildSite* Burnt = Site;
		Site = nullptr;
		Burnt->BurnDown();
		Destroy();
	}
}
