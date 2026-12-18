// Selva - arbre abattable (prototype S0), répliqué.

#include "SelvaTree.h"
#include "SelvaAudio.h"

#include "SelvaFoliageCut.h"
#include "SelvaSaveSubsystem.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Selva.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaLog.h"
#include "SelvaShapes.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr int32 NumFoliage = 3;
	const FLinearColor TrunkColor(0.085f, 0.05f, 0.025f);
}

ASelvaTree::ASelvaTree()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false; // activé seulement pendant secousse/chute

	bReplicates = true;
	SetReplicateMovement(false); // la chute est animée localement sur chaque machine
	SetNetUpdateFrequency(10.f);

	Pivot = CreateDefaultSubobject<USceneComponent>(TEXT("Pivot"));
	Pivot->SetMobility(EComponentMobility::Movable); // l'arbre bouge quand il tombe
	SetRootComponent(Pivot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(SelvaShapes::CylinderPath);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(SelvaShapes::SpherePath);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(SelvaShapes::ConePath);
	SphereMesh = Sphere.Object;
	ConeMesh = Cone.Object;

	Trunk = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Trunk"));
	Trunk->SetupAttachment(Pivot);
	Trunk->SetMobility(EComponentMobility::Movable);
	Trunk->SetStaticMesh(Cylinder.Object);
	Trunk->SetCollisionProfileName(TEXT("BlockAll"));

	for (int32 Index = 0; Index < NumFoliage; ++Index)
	{
		UStaticMeshComponent* Leaves = CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("Foliage%d"), Index));
		Leaves->SetupAttachment(Pivot);
		Leaves->SetMobility(EComponentMobility::Movable);
		Leaves->SetStaticMesh(Sphere.Object);
		// Le feuillage arrête les traces de visée (pour pouvoir viser l'arbre) mais pas les joueurs.
		Leaves->SetCollisionProfileName(TEXT("NoCollision"));
		Leaves->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Leaves->SetCollisionResponseToAllChannels(ECR_Ignore);
		Leaves->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		Foliage.Add(Leaves);
	}

	Model = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Model"));
	Model->SetupAttachment(Pivot);
	Model->SetMobility(EComponentMobility::Movable);
	Model->SetCollisionProfileName(TEXT("NoCollision"));
	Model->SetVisibility(false);

	static ConstructorHelpers::FObjectFinder<USoundBase> Chop(TEXT("/Engine/VREditor/Sounds/UI/Object_Snaps_To_Grid.Object_Snaps_To_Grid"));
	static ConstructorHelpers::FObjectFinder<USoundBase> Fall(TEXT("/Engine/VREditor/Sounds/UI/Drop_Item_From_ContentBrowser.Drop_Item_From_ContentBrowser"));
	ChopSound = Chop.Object;
	FallSound = Fall.Object;

	LogClass = ASelvaLog::StaticClass();
}

void ASelvaTree::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaTree, Health);
	DOREPLIFETIME(ASelvaTree, bFelled);
	DOREPLIFETIME(ASelvaTree, FallYaw);
	// Forme et modèle : un arbre de la carte remplacé à la volée (USelvaFoliageSubsystem) les reçoit.
	DOREPLIFETIME(ASelvaTree, TrunkHeight);
	DOREPLIFETIME(ASelvaTree, TrunkRadius);
	DOREPLIFETIME(ASelvaTree, ModelMesh);
	DOREPLIFETIME(ASelvaTree, ModelMaterials);
	DOREPLIFETIME(ASelvaTree, ModelScale);
	DOREPLIFETIME(ASelvaTree, ModelYaw);
	DOREPLIFETIME(ASelvaTree, MaxHealth);
}

void ASelvaTree::OnRep_Shape()
{
	if (FallAlpha < 0.f)
	{
		RebuildShape();
	}
}

void ASelvaTree::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RebuildShape();
}

void ASelvaTree::BeginPlay()
{
	Super::BeginPlay();
	RebuildShape();
	StandingRotation = GetActorQuat();
	if (HasAuthority())
	{
		Health = MaxHealth;
	}
}

void ASelvaTree::RebuildShape()
{
	FRandomStream Random(Seed);

	// Cylindre moteur : 100 cm de haut, pivot au centre -> on le remonte de la moitié.
	Trunk->SetRelativeScale3D(FVector(TrunkRadius / 50.f, TrunkRadius / 50.f, TrunkHeight / 100.f));
	Trunk->SetRelativeLocation(FVector(0.f, 0.f, TrunkHeight * 0.5f));
	SelvaShapes::ApplyColor(Trunk, TrunkColor, 0.95f);

	// Vrai modèle : le cylindre reste comme collision invisible, les formes de feuillage disparaissent.
	const bool bHasModel = ModelMesh != nullptr;
	Model->SetStaticMesh(ModelMesh);
	Model->EmptyOverrideMaterials();
	for (int32 Slot = 0; Slot < ModelMaterials.Num(); ++Slot)
	{
		if (ModelMaterials[Slot])
		{
			Model->SetMaterial(Slot, ModelMaterials[Slot]);
		}
	}
	Model->SetVisibility(bHasModel);
	Model->SetRelativeScale3D(FVector(ModelScale));
	Model->SetRelativeRotation(FRotator(0.f, ModelYaw, 0.f));
	Model->SetRelativeLocation(FVector(0.f, 0.f, ModelZOffset * ModelScale));
	Trunk->SetVisibility(!bHasModel);
	Trunk->SetCastShadow(!bHasModel);
	for (UStaticMeshComponent* Leaves : Foliage)
	{
		Leaves->SetVisibility(!bHasModel);
		Leaves->SetCastShadow(!bHasModel);
		Leaves->SetCollisionEnabled(bHasModel ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryOnly);
	}
	if (bHasModel)
	{
		return;
	}

	// Vert jungle, légèrement varié d'un arbre à l'autre.
	const FLinearColor TreeLeafColor(
		Random.FRandRange(0.03f, 0.08f),
		Random.FRandRange(0.18f, 0.32f),
		Random.FRandRange(0.02f, 0.06f));

	for (int32 Index = 0; Index < Foliage.Num(); ++Index)
	{
		UStaticMeshComponent* Leaves = Foliage[Index];
		if (bConifer)
		{
			// Trois cônes empilés, de plus en plus petits.
			Leaves->SetStaticMesh(ConeMesh);
			const float Width = (3.2f - Index * 0.8f) * Random.FRandRange(0.9f, 1.1f);
			const float Height = 2.4f - Index * 0.4f;
			Leaves->SetRelativeScale3D(FVector(Width, Width, Height));
			Leaves->SetRelativeLocation(FVector(0.f, 0.f, TrunkHeight * (0.45f + Index * 0.22f) + 100.f));
		}
		else
		{
			// Trois boules de feuillage autour du sommet.
			Leaves->SetStaticMesh(SphereMesh);
			const float Size = Random.FRandRange(2.6f, 4.0f) * (Index == 0 ? 1.25f : 1.f);
			const float Angle = Index * 120.f + Random.FRandRange(-25.f, 25.f);
			const float Offset = Index == 0 ? 0.f : Random.FRandRange(80.f, 140.f);
			const FVector Dir = FRotator(0.f, Angle, 0.f).Vector();
			Leaves->SetRelativeScale3D(FVector(Size, Size, Size * 0.8f));
			Leaves->SetRelativeLocation(Dir * Offset + FVector(0.f, 0.f, TrunkHeight + Random.FRandRange(-60.f, 60.f) - (Index == 0 ? 0.f : 80.f)));
		}
		SelvaShapes::ApplyColor(Leaves, TreeLeafColor * Random.FRandRange(0.85f, 1.15f), 0.85f);
	}
}

void ASelvaTree::ApplyChop(float Damage, const FVector& InstigatorLocation)
{
	if (!HasAuthority() || bFelled)
	{
		return;
	}

	// Cadence minimale côté serveur (protège contre l'envoi massif de RPC).
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now - LastChopServerTime < 0.3f)
	{
		return;
	}
	LastChopServerTime = Now;

	Health = FMath::Max(0.f, Health - Damage);
	Multicast_OnChopped();

	if (Health <= 0.f)
	{
		// Tombe à l'opposé de celui qui a porté le dernier coup.
		const FVector Away = (GetActorLocation() - InstigatorLocation).GetSafeNormal2D();
		FallYaw = Away.IsNearlyZero() ? FMath::FRandRange(0.f, 360.f) : Away.Rotation().Yaw;
		bFelled = true;
		StartFall();
		ForceNetUpdate();

		GetWorldTimerManager().SetTimer(FinishTimer, this, &ASelvaTree::FinishFall, FallDuration + LieOnGroundDuration, false);
	}
}

void ASelvaTree::Multicast_OnChopped_Implementation()
{
	ShakeTimeLeft = 0.25f;
	SetActorTickEnabled(true);
	SelvaSound::PlayAt(this, TEXT("Arbre.Hache"), GetActorLocation() + FVector(0.f, 0.f, 120.f));
}

void ASelvaTree::OnRep_Felled()
{
	// État initial d'un joueur qui arrive pendant la chute : animation sans son.
	if (bFelled)
	{
		StartFall(HasActorBegunPlay());
	}
}

void ASelvaTree::StartFall(bool bPlaySound)
{
	if (FallAlpha >= 0.f)
	{
		return; // déjà en chute
	}
	FallAlpha = 0.f;
	ShakeTimeLeft = 0.f;
	Trunk->SetRelativeRotation(FRotator::ZeroRotator);
	// Pendant la chute, le tronc ne bloque plus les joueurs.
	Trunk->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Trunk->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	SetActorTickEnabled(true);
	bFallAudible = bPlaySound;
	if (bPlaySound)
	{
		SelvaSound::PlayAt(this, TEXT("Arbre.Craque"), GetActorLocation() + FVector(0.f, 0.f, 150.f));
		SelvaSound::PlayAt(this, TEXT("Arbre.Chute"), GetActorLocation() + FVector(0.f, 0.f, TrunkHeight * 0.6f));
	}
}

void ASelvaTree::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (FallAlpha >= 0.f)
	{
		// Rotation autour du pied, accélérée comme une vraie chute (courbe quadratique).
		FallAlpha = FMath::Min(1.f, FallAlpha + DeltaSeconds / FallDuration);
		const float Angle = FMath::DegreesToRadians(88.f) * FallAlpha * FallAlpha;
		const FVector FallDir = FRotator(0.f, FallYaw, 0.f).Vector();
		const FVector Axis = FVector::CrossProduct(FVector::UpVector, FallDir).GetSafeNormal();
		SetActorRotation(FQuat(Axis, Angle) * StandingRotation);
		if (FallAlpha >= 1.f)
		{
			SetActorTickEnabled(false);
			if (bFallAudible)
			{
				bFallAudible = false;
				SelvaSound::PlayAt(this, TEXT("Arbre.Impact"), GetActorLocation() + FallDir * TrunkHeight * 0.6f);
			}
		}
		return;
	}

	if (ShakeTimeLeft > 0.f)
	{
		ShakeTimeLeft -= DeltaSeconds;
		const float Wobble = ShakeTimeLeft > 0.f ? FMath::Sin(ShakeTimeLeft * 60.f) * 2.5f * (ShakeTimeLeft / 0.25f) : 0.f;
		Trunk->SetRelativeRotation(FRotator(Wobble, 0.f, Wobble * 0.5f));
		Model->SetRelativeRotation(FRotator(Wobble * 0.6f, ModelYaw, Wobble * 0.3f));
		for (UStaticMeshComponent* Leaves : Foliage)
		{
			Leaves->AddLocalOffset(FVector(Wobble * 0.6f, 0.f, 0.f));
		}
		if (ShakeTimeLeft <= 0.f)
		{
			Trunk->SetRelativeRotation(FRotator::ZeroRotator);
			RebuildShape(); // remet le feuillage en place
			SetActorTickEnabled(false);
		}
	}
}

void ASelvaTree::SetHealthFromSave(float NewHealth)
{
	if (HasAuthority() && !bFelled)
	{
		Health = FMath::Clamp(NewHealth, 1.f, MaxHealth);
		ForceNetUpdate();
	}
}

void ASelvaTree::FinishFall()
{
	if (!HasAuthority())
	{
		return;
	}
	if (USelvaSaveSubsystem* SaveSystem = USelvaSaveSubsystem::Get(this))
	{
		SaveSystem->NoteTreeFelled(this); // la sauvegarde le retirera de la carte au chargement
	}

	UWorld* World = GetWorld();
	if (World && LogClass && LogsOnFell > 0)
	{
		// Bûches alignées le long du tronc couché, posées au sol.
		const FVector FallDir = FRotator(0.f, FallYaw, 0.f).Vector();
		const float Length = TrunkHeight * GetActorScale3D().Z;
		for (int32 Index = 0; Index < LogsOnFell; ++Index)
		{
			const float Along = Length * (0.2f + 0.6f * (LogsOnFell > 1 ? float(Index) / float(LogsOnFell - 1) : 0.5f));
			FVector Spot = GetActorLocation() + FallDir * Along + FVector(0.f, 0.f, 200.f);

			// Pose au sol (trace verticale).
			FHitResult Hit;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaLogDrop), false, this);
			if (World->LineTraceSingleByChannel(Hit, Spot, Spot - FVector(0.f, 0.f, 2000.f), ECC_WorldStatic, Params))
			{
				Spot = Hit.ImpactPoint;
			}

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			World->SpawnActor<ASelvaLog>(LogClass, Spot + FVector(0.f, 0.f, 16.f), FRotator(0.f, FallYaw + 90.f + FMath::FRandRange(-20.f, 20.f), 0.f), SpawnParams);
		}
	}

	// Branches tombées avec l'arbre : des bâtons (construction : porte, râtelier, couchage).
	{
		constexpr int32 SticksOnFell = 3;
		const FVector Side = FRotator(0.f, FallYaw + 90.f, 0.f).Vector();
		ASelvaItemPickup::SpawnPickup(World, SelvaItems::Ids::Stick, SticksOnFell, GetActorLocation() + Side * 120.f + FVector(0.f, 0.f, 60.f), FallYaw);
	}

	// Arbre de la carte remplacé au premier coup : feuilles, lianes, coupe définitive.
	if (USelvaFoliageSubsystem* FoliageCuts = USelvaFoliageSubsystem::Get(this))
	{
		FoliageCuts->OnProxyTreeFelled(this);
	}

	UE_LOG(LogSelva, Log, TEXT("Arbre %s abattu : %d bûches, bâtons"), *GetName(), LogsOnFell);
	Destroy();
}
