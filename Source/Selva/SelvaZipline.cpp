// Selva - tyrolienne (voir l'en-tête).

#include "SelvaZipline.h"

#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "Selva.h"
#include "SelvaPlayerState.h"
#include "SelvaResources.h"
#include "SelvaShapes.h"

namespace
{
	const FLinearColor ZipRope(0.5f, 0.42f, 0.25f);
	const FLinearColor ZipMetal(0.3f, 0.31f, 0.33f);
	/** Ventre du câble au milieu, par mètre de longueur (cm). */
	constexpr float SagPerMeter = 1.5f;

	UStaticMeshComponent* AddZipPart(AActor* Owner, const TCHAR* Shape, const FLinearColor& Color)
	{
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(Owner);
		Part->SetupAttachment(Owner->GetRootComponent());
		Part->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, Shape));
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCanEverAffectNavigation(false);
		Part->SetUsingAbsoluteLocation(true);
		Part->SetUsingAbsoluteRotation(true);
		Part->SetUsingAbsoluteScale(true);
		Part->RegisterComponent();
		SelvaShapes::ApplyColor(Part, Color);
		return Part;
	}

	/** Place un cylindre du moteur (100 cm sur Z) entre deux points. */
	void PlaceSegment(UStaticMeshComponent* Part, const FVector& From, const FVector& To, float Diameter)
	{
		const FVector Span = To - From;
		Part->SetWorldLocationAndRotation((From + To) * 0.5f, FRotationMatrix::MakeFromZ(Span.GetSafeNormal()).Rotator());
		Part->SetWorldScale3D(FVector(Diameter / 100.f, Diameter / 100.f, FMath::Max(Span.Size(), 1.f) / 100.f));
	}
}

ASelvaZipline::ASelvaZipline()
{
	bReplicates = true;
	bAlwaysRelevant = true; // longue : visible de loin, peu coûteuse
	SetNetUpdateFrequency(1.f);
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false; // seulement quand des bûches glissent

	// Capsule le long du câble : visée (E, F) seulement.
	Cable = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Cable"));
	Cable->InitCapsuleSize(35.f, 100.f);
	Cable->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Cable->SetCollisionObjectType(ECC_WorldDynamic);
	Cable->SetCollisionResponseToAllChannels(ECR_Ignore);
	Cable->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	Cable->SetCanEverAffectNavigation(false);
	RootComponent = Cable;
}

void ASelvaZipline::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaZipline, PointA);
	DOREPLIFETIME(ASelvaZipline, PointB);
}

ASelvaZipline* ASelvaZipline::SpawnZipline(UWorld* World, const FVector& A, const FVector& B, APawn* Builder)
{
	if (!World)
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.Instigator = Builder;
	Params.bDeferConstruction = true;
	ASelvaZipline* Line = World->SpawnActor<ASelvaZipline>(ASelvaZipline::StaticClass(), (A + B) * 0.5f, FRotator::ZeroRotator, Params);
	if (Line)
	{
		Line->PointA = A;
		Line->PointB = B;
		Line->FinishSpawning(FTransform((A + B) * 0.5f));
		UE_LOG(LogSelva, Log, TEXT("[Équipement] tyrolienne %s posée par %s : %.0f m, dénivelé %.0f m"), *Line->GetName(), *GetNameSafe(Builder),
			Line->GetLength() / 100.f, (B.Z - A.Z) / 100.f);
	}
	return Line;
}

void ASelvaZipline::BeginPlay()
{
	Super::BeginPlay();
	if (IsFixedRoute())
	{
		// Posée dans la carte : mêmes points chez le serveur et chez chaque client (données du niveau).
		PointA = GetActorLocation();
		PointB = FixedEndB;
	}
	RebuildVisual();
}

void ASelvaZipline::OnRep_Points()
{
	RebuildVisual();
}

FVector ASelvaZipline::GetPointAt(float Alpha) const
{
	Alpha = FMath::Clamp(Alpha, 0.f, 1.f);
	const float Sag = GetLength() / 100.f * SagPerMeter * 4.f * Alpha * (1.f - Alpha);
	return FMath::Lerp(FVector(PointA), FVector(PointB), Alpha) - FVector(0.f, 0.f, Sag);
}

float ASelvaZipline::GetClosestAlpha(const FVector& Location) const
{
	const FVector AB = FVector(PointB) - FVector(PointA);
	const float LenSq = AB.SizeSquared();
	return LenSq > 1.f ? FMath::Clamp(FVector::DotProduct(Location - FVector(PointA), AB) / LenSq, 0.f, 1.f) : 0.f;
}

float ASelvaZipline::GetDistanceToCable(const FVector& Location) const
{
	return FVector::Dist(Location, GetPointAt(GetClosestAlpha(Location)));
}

int32 ASelvaZipline::GetNearestEnd(const FVector& Location, float& OutDistance) const
{
	const float DA = FVector::Dist(Location, PointA);
	const float DB = FVector::Dist(Location, PointB);
	OutDistance = FMath::Min(DA, DB);
	return DA <= DB ? 0 : 1;
}

int32 ASelvaZipline::GetRideDirection(float FromAlpha) const
{
	// On glisse vers le bout le plus bas ; on admet une petite remontée (corde presque à plat).
	const float Here = GetPointAt(FromAlpha).Z;
	const bool bTowardB = PointB.Z <= Here + MaxClimb;
	const bool bTowardA = PointA.Z <= Here + MaxClimb;
	if (bTowardB && bTowardA)
	{
		// Les deux sont possibles : le bout le plus loin (on part d'un bout vers l'autre).
		return FromAlpha < 0.5f ? 1 : -1;
	}
	return bTowardB ? 1 : (bTowardA ? -1 : 0);
}

void ASelvaZipline::RebuildVisual()
{
	if (FVector(PointA).Equals(FVector(PointB), 1.f))
	{
		return;
	}
	// Capsule de visée alignée sur la corde.
	const FVector Mid = (FVector(PointA) + FVector(PointB)) * 0.5f;
	const FVector Span = FVector(PointB) - FVector(PointA);
	SetActorLocationAndRotation(Mid, FRotationMatrix::MakeFromZ(Span.GetSafeNormal()).Rotator());
	Cable->SetCapsuleHalfHeight(Span.Size() * 0.5f + 35.f);
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	for (UStaticMeshComponent* Part : Parts)
	{
		if (Part)
		{
			Part->DestroyComponent();
		}
	}
	Parts.Reset();
	// Câble en 8 segments (ventre au milieu), colliers et crochets aux ancrages.
	constexpr int32 Segments = 8;
	for (int32 i = 0; i < Segments; ++i)
	{
		UStaticMeshComponent* Seg = AddZipPart(this, SelvaShapes::CylinderPath, ZipRope);
		PlaceSegment(Seg, GetPointAt(float(i) / Segments), GetPointAt(float(i + 1) / Segments), 2.5f);
		Parts.Add(Seg);
	}
	for (const FVector& End : { FVector(PointA), FVector(PointB) })
	{
		UStaticMeshComponent* Collar = AddZipPart(this, SelvaShapes::CylinderPath, ZipRope);
		Collar->SetWorldLocation(End);
		Collar->SetWorldScale3D(FVector(0.4f, 0.4f, 0.15f));
		Parts.Add(Collar);
		UStaticMeshComponent* Hook = AddZipPart(this, SelvaShapes::CubePath, ZipMetal);
		Hook->SetWorldLocation(End + FVector(0.f, 0.f, 12.f));
		Hook->SetWorldScale3D(FVector(0.08f, 0.08f, 0.15f));
		Parts.Add(Hook);
	}
}

FString ASelvaZipline::GetAimText(const APawn* Viewer) const
{
	FString Text = FString::Printf(TEXT("Tyrolienne  %.0f m"), GetLength() / 100.f);
	const ASelvaPlayerState* PS = Viewer ? Viewer->GetPlayerState<ASelvaPlayerState>() : nullptr;
	float EndDist = 0.f;
	if (Viewer)
	{
		GetNearestEnd(Viewer->GetActorLocation(), EndDist);
	}
	if (PS && PS->GetLogCount() > 0 && EndDist < 400.f)
	{
		Text += TEXT("   E : envoyer les bûches");
	}
	else if (Viewer && GetRideDirection(GetClosestAlpha(Viewer->GetActorLocation())) != 0)
	{
		Text += TEXT("   E : descendre");
	}
	else
	{
		Text += TEXT("   (elle monte : on ne la remonte pas)");
	}
	if (EndDist < 400.f)
	{
		Text += TEXT("   F : décrocher");
	}
	return Text;
}

void ASelvaZipline::ServerSendLogs(int32 Count, bool bTowardB)
{
	if (!HasAuthority() || Count <= 0)
	{
		return;
	}
	Multicast_Cargo(bTowardB, Count);
	// Arrivée : les bûches tombent au sol sous l'ancrage d'arrivée.
	FTimerHandle Handle;
	const float Travel = GetLength() / FMath::Max(RideSpeed, 100.f);
	GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, Count, bTowardB]()
	{
		ArriveCargo(Count, bTowardB);
	}), FMath::Max(Travel, 0.1f), false);
	UE_LOG(LogSelva, Log, TEXT("[Équipement] %d bûche(s) envoyée(s) sur %s vers %s (%.1f s)"), Count, *GetName(), bTowardB ? TEXT("B") : TEXT("A"), Travel);
}

void ASelvaZipline::ArriveCargo(int32 Count, bool bTowardB)
{
	const FVector End = bTowardB ? FVector(PointB) : FVector(PointA);
	const FVector Other = bTowardB ? FVector(PointA) : FVector(PointB);
	// Un mètre avant l'ancrage, côté corde, puis au sol (SpawnOnGround cherche le sol).
	const FVector Drop = End + (Other - End).GetSafeNormal2D() * 150.f;
	FHitResult Ground;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaZipCargo), false, this);
	FVector Spot = Drop;
	if (GetWorld()->LineTraceSingleByChannel(Ground, Drop, Drop - FVector(0.f, 0.f, 3000.f), ECC_WorldStatic, Params))
	{
		Spot = Ground.ImpactPoint;
	}
	SelvaResources::SpawnOnGround(GetWorld(), ESelvaResource::Log, Count, Spot, (End - Other).Rotation().Yaw);
	UE_LOG(LogSelva, Log, TEXT("[Équipement] %d bûche(s) arrivée(s) en %s"), Count, *Spot.ToCompactString());
}

void ASelvaZipline::Multicast_Cargo_Implementation(bool bTowardB, int32 Count)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	for (int32 i = 0; i < FMath::Min(Count, 4); ++i)
	{
		FCargo& Item = Cargo.AddDefaulted_GetRef();
		Item.Mesh = AddZipPart(this, SelvaShapes::CylinderPath, FLinearColor(0.35f, 0.22f, 0.12f));
		Item.Mesh->SetWorldScale3D(FVector(0.22f, 0.22f, 1.2f));
		Item.Direction = bTowardB ? 1.f : -1.f;
		// Les bûches se suivent à un mètre d'écart.
		Item.Alpha = (bTowardB ? 0.f : 1.f) - Item.Direction * i * 100.f / FMath::Max(GetLength(), 1.f);
	}
	SetActorTickEnabled(true);
}

void ASelvaZipline::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Step = RideSpeed * DeltaSeconds / FMath::Max(GetLength(), 1.f);
	const FVector Along = (FVector(PointB) - FVector(PointA)).GetSafeNormal();
	for (int32 i = Cargo.Num() - 1; i >= 0; --i)
	{
		FCargo& Item = Cargo[i];
		Item.Alpha += Item.Direction * Step;
		// Arrivée au bout : la bûche disparaît (le serveur la fait tomber au sol).
		if ((Item.Direction > 0.f && Item.Alpha > 1.f) || (Item.Direction < 0.f && Item.Alpha < 0.f))
		{
			if (Item.Mesh)
			{
				Item.Mesh->DestroyComponent();
			}
			Cargo.RemoveAt(i);
			continue;
		}
		if (Item.Mesh)
		{
			// Suspendue sous la corde, en travers.
			const FVector Point = GetPointAt(FMath::Clamp(Item.Alpha, 0.f, 1.f)) - FVector(0.f, 0.f, 30.f);
			Item.Mesh->SetWorldLocationAndRotation(Point, FRotationMatrix::MakeFromZ(FVector::CrossProduct(Along, FVector::UpVector).GetSafeNormal()).Rotator());
			Item.Mesh->SetVisibility(Item.Alpha >= 0.f && Item.Alpha <= 1.f);
		}
	}
	if (Cargo.IsEmpty())
	{
		SetActorTickEnabled(false);
	}
}
