// Selva - bûches portées visibles.

#include "SelvaCarriedLogsComponent.h"

#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "SelvaBuildCatalog.h"
#include "SelvaCharacter.h"
#include "SelvaPlayerState.h"
#include "SelvaRock.h"
#include "SelvaShapes.h"

USelvaCarriedLogsComponent::USelvaCarriedLogsComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickInterval = 0.f;
	SetIsReplicatedByDefault(false);
}

int32 USelvaCarriedLogsComponent::ReadCarriedCount() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const ASelvaPlayerState* PS = Pawn ? Pawn->GetPlayerState<ASelvaPlayerState>() : nullptr;
	return PS ? FMath::Clamp(PS->GetLogCount(), 0, 4) : 0;
}

void USelvaCarriedLogsComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (GetNetMode() == NM_DedicatedServer)
	{
		SetComponentTickEnabled(false);
		return;
	}
	const int32 Count = ReadCarriedCount();
	if (Count != Shown)
	{
		Rebuild(Count);
	}
	const uint32 RocksHash = ReadRocksHash();
	if (!bRocksShown || RocksHash != ShownRocksHash)
	{
		ShownRocksHash = RocksHash;
		bRocksShown = true;
		RebuildRocks();
	}
	if (Shown > 0 || FirstPersonRocks.Num() > 0 || BodyRocks.Num() > 0)
	{
		ApplyPose(DeltaTime);
	}
}

uint32 USelvaCarriedLogsComponent::ReadRocksHash() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const ASelvaPlayerState* PS = Pawn ? Pawn->GetPlayerState<ASelvaPlayerState>() : nullptr;
	if (!PS)
	{
		return 0;
	}
	uint32 Hash = GetTypeHash(PS->GetRockCount()) + 1;
	for (const FSelvaHeldRock& Rock : PS->GetHeldRocks())
	{
		Hash = HashCombine(Hash, HashCombine(GetTypeHash(Rock.Mesh.Get()), GetTypeHash(Rock.Scale)));
	}
	return Hash;
}

void USelvaCarriedLogsComponent::RebuildRocks()
{
	for (UStaticMeshComponent* Mesh : FirstPersonRocks)
	{
		if (Mesh) { Mesh->DestroyComponent(); }
	}
	for (UStaticMeshComponent* Mesh : BodyRocks)
	{
		if (Mesh) { Mesh->DestroyComponent(); }
	}
	FirstPersonRocks.Reset();
	BodyRocks.Reset();
	RockScales.Reset();
	RockCenters.Reset();
	ASelvaCharacter* Character = Cast<ASelvaCharacter>(GetOwner());
	const ASelvaPlayerState* PS = Character ? Character->GetPlayerState<ASelvaPlayerState>() : nullptr;
	if (!PS || !Character || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, SelvaShapes::SpherePath);
	for (const FSelvaHeldRock& Rock : PS->GetHeldRocks())
	{
		// Taille réelle de la roche, réduite au besoin à RockMaxSize (lisibilité à l'écran).
		UStaticMesh* Real = Rock.Mesh ? Rock.Mesh.Get() : ASelvaRock::GetDefaultMesh();
		UStaticMesh* MeshAsset = Real ? Real : Sphere;
		const FVector Scale = (Rock.Scale.IsNearlyZero() ? FVector::OneVector : Rock.Scale) * (Rock.Mesh || !Real ? 1.f : ASelvaRock::GetDefaultMeshScale());
		FVector Size = Real ? Real->GetBoundingBox().GetSize() * Scale : ASelvaRock::GetPlaceholderSize() * Scale;
		FVector Relative = Real ? Scale : ASelvaRock::GetPlaceholderSize() * Scale / 100.f;
		const float Biggest = Size.GetMax();
		if (Biggest > RockMaxSize && Biggest > KINDA_SMALL_NUMBER)
		{
			Relative *= RockMaxSize / Biggest;
		}
		const FVector Center = Real ? Real->GetBoundingBox().GetCenter() * Relative : FVector::ZeroVector;
		RockScales.Add(Relative);
		RockCenters.Add(Center);
		for (int32 View = 0; View < 2; ++View)
		{
			const bool bFirstPerson = View == 0;
			USceneComponent* Parent = bFirstPerson ? static_cast<USceneComponent*>(Character->GetFirstPersonCamera()) : Character->GetRootComponent();
			if (!Parent)
			{
				continue;
			}
			UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Character);
			Mesh->SetupAttachment(Parent);
			Mesh->SetMobility(EComponentMobility::Movable);
			Mesh->SetStaticMesh(MeshAsset);
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->SetGenerateOverlapEvents(false);
			if (bFirstPerson)
			{
				Mesh->SetOnlyOwnerSee(true);
				Mesh->SetCastShadow(false);
				Mesh->bCastDynamicShadow = false;
			}
			else
			{
				Mesh->SetOwnerNoSee(true);
				Mesh->SetCastShadow(true);
			}
			Mesh->RegisterComponent();
			if (!Real)
			{
				SelvaShapes::ApplyColor(Mesh, FLinearColor(0.36f, 0.35f, 0.32f), 0.95f);
			}
			(bFirstPerson ? FirstPersonRocks : BodyRocks).Add(Mesh);
		}
	}
	ApplyPose(0.f);
}

void USelvaCarriedLogsComponent::ApplyRockPose(const FVector& Bob)
{
	auto Place = [this](const TArray<TObjectPtr<UStaticMeshComponent>>& Meshes, const FVector& Base, const FVector& Stack)
	{
		for (int32 Index = 0; Index < Meshes.Num(); ++Index)
		{
			if (UStaticMeshComponent* Mesh = Meshes[Index])
			{
				const FVector Scale = RockScales.IsValidIndex(Index) ? RockScales[Index] : FVector::OneVector;
				const FVector Center = RockCenters.IsValidIndex(Index) ? RockCenters[Index] : FVector::ZeroVector;
				Mesh->SetRelativeTransform(FTransform(FRotator(0.f, 25.f * Index, 0.f), Base + Stack * Index - Center, Scale));
			}
		}
	};
	Place(FirstPersonRocks, FirstPersonRockLocation + Bob, FirstPersonRockStack);
	Place(BodyRocks, BodyRockLocation, BodyRockStack);
}

void USelvaCarriedLogsComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Rebuild(0);
	RockScales.Reset();
	for (UStaticMeshComponent* Mesh : FirstPersonRocks) { if (Mesh) { Mesh->DestroyComponent(); } }
	for (UStaticMeshComponent* Mesh : BodyRocks) { if (Mesh) { Mesh->DestroyComponent(); } }
	FirstPersonRocks.Reset();
	BodyRocks.Reset();
	Super::EndPlay(EndPlayReason);
}

void USelvaCarriedLogsComponent::Rebuild(int32 Count)
{
	Shown = Count;
	ASelvaCharacter* Character = Cast<ASelvaCharacter>(GetOwner());
	if (!Character)
	{
		return;
	}
	UStaticMesh* LogMesh = SelvaBuild::GetLogMesh();
	auto Resize = [&](TArray<TObjectPtr<UStaticMeshComponent>>& Logs, USceneComponent* Parent, bool bFirstPerson)
	{
		while (Logs.Num() > Count)
		{
			if (UStaticMeshComponent* Mesh = Logs.Pop())
			{
				Mesh->DestroyComponent();
			}
		}
		while (Parent && Logs.Num() < Count)
		{
			UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Character);
			Mesh->SetupAttachment(Parent);
			Mesh->SetMobility(EComponentMobility::Movable);
			Mesh->SetStaticMesh(LogMesh);
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->SetGenerateOverlapEvents(false);
			if (bFirstPerson)
			{
				// Vu seulement par son porteur, sans ombre parasite sur la caméra.
				Mesh->SetOnlyOwnerSee(true);
				Mesh->SetCastShadow(false);
				Mesh->bCastDynamicShadow = false;
			}
			else
			{
				Mesh->SetOwnerNoSee(true);
				Mesh->SetCastShadow(true);
			}
			Mesh->RegisterComponent();
			SelvaBuild::ApplyLook(Mesh, LogMesh, FLinearColor(0.24f, 0.13f, 0.06f), 0.95f);
			Logs.Add(Mesh);
		}
	};
	Resize(FirstPersonLogs, Character->GetFirstPersonCamera(), true);
	Resize(BodyLogs, Character->GetRootComponent(), false);
	ApplyPose(0.f);
}

void USelvaCarriedLogsComponent::ApplyPose(float DeltaTime)
{
	const AActor* Owner = GetOwner();
	UStaticMesh* LogMesh = SelvaBuild::GetLogMesh();
	const float Half = LogLength * 0.5f;

	// Léger balancement à la marche (vue subjective).
	const float Speed = Owner ? Owner->GetVelocity().Size2D() : 0.f;
	BobTime += DeltaTime * FMath::Clamp(Speed / 250.f, 0.f, 2.f) * 2.f * PI;
	const FVector Bob(0.f, FMath::Sin(BobTime * 0.5f) * WalkBob * 0.5f, FMath::Abs(FMath::Sin(BobTime)) * -WalkBob);

	auto Place = [&](UStaticMeshComponent* Mesh, const FVector& Base, const FRotator& Rotation, const FVector& Stack, int32 Index)
	{
		if (!Mesh)
		{
			return;
		}
		// La bûche est couchée le long de l'axe X tourné par Rotation, centrée sur Base (+ empilement).
		const FVector Center = Base + Stack * Index;
		const FVector Axis = Rotation.RotateVector(FVector::ForwardVector);
		Mesh->SetRelativeTransform(SelvaBuild::FitAlong(LogMesh, Center - Axis * Half, Center + Axis * Half, LogDiameter));
	};
	for (int32 Index = 0; Index < FirstPersonLogs.Num(); ++Index)
	{
		Place(FirstPersonLogs[Index], FirstPersonLocation + Bob, FirstPersonRotation, FirstPersonStack, Index);
	}
	for (int32 Index = 0; Index < BodyLogs.Num(); ++Index)
	{
		Place(BodyLogs[Index], BodyLocation, BodyRotation, BodyStack, Index);
	}
	ApplyRockPose(Bob);
}
