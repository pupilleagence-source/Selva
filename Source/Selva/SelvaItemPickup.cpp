// Selva - objet ramassable.

#include "SelvaItemPickup.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "SelvaItemDefinition.h"
#include "SelvaPlayerState.h"
#include "SelvaPropVisuals.h"
#include "SelvaShapes.h"

namespace
{
	/** Sol sous un point, sans s'arrêter sur les joueurs : un sac posé à l'endroit d'une mort
	 *  restait sinon accroché en l'air, dans la capsule du joueur tombé. */
	bool SelvaPickupGroundTrace(const UWorld* World, const FVector& Location, FHitResult& OutHit)
	{
		FCollisionResponseParams Responses = FCollisionResponseParams::DefaultResponseParam;
		Responses.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
		return World->LineTraceSingleByChannel(OutHit, Location + FVector(0.f, 0.f, 50.f), Location - FVector(0.f, 0.f, 500.f),
			ECC_WorldStatic, FCollisionQueryParams::DefaultQueryParam, Responses);
	}
}

ASelvaItemPickup::ASelvaItemPickup()
{
	bReplicates = true;
	SetNetCullDistanceSquared(FMath::Square(8000.f));
	SetNetUpdateFrequency(2.f); // presque statique

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	Mesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block); // visée (E)
	Mesh->SetCanEverAffectNavigation(false);
}

void ASelvaItemPickup::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaItemPickup, ItemId);
	DOREPLIFETIME(ASelvaItemPickup, Count);
}

const USelvaItemDefinition* ASelvaItemPickup::GetDefinition() const
{
	return SelvaItems::Find(ItemId);
}

void ASelvaItemPickup::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshVisual();
}

void ASelvaItemPickup::BeginPlay()
{
	Super::BeginPlay();
	RefreshVisual();
}

void ASelvaItemPickup::OnRep_Item()
{
	RefreshVisual();
}

void ASelvaItemPickup::RefreshVisual()
{
	const USelvaItemDefinition* Def = GetDefinition();
	if (!Def)
	{
		if (IsBag())
		{
			SelvaShapes::ApplyColor(Mesh, FLinearColor(0.25f, 0.2f, 0.12f)); // toile brune
		}
		return;
	}
	// Vrai modèle 3D (SelvaPropVisuals) s'il est installé, sinon la forme provisoire.
	const FSelvaPropVisual* Visual = SelvaPropVisuals::Find(ItemId);
	// Variante tirée de la position (la même chez tous les joueurs).
	const FVector Spot = GetActorLocation();
	const uint32 Seed = HashCombine(GetTypeHash(FMath::RoundToInt(Spot.X)), GetTypeHash(FMath::RoundToInt(Spot.Y)));
	UObject* Real = Visual ? SelvaPropVisuals::LoadModelVariant(*Visual, Seed) : nullptr;
	if (Model && (!Real || Model->GetClass() != (Cast<UStaticMesh>(Real) ? UStaticMeshComponent::StaticClass() : USkeletalMeshComponent::StaticClass())))
	{
		Model->DestroyComponent();
		Model = nullptr;
	}
	if (Real)
	{
		const FVector Scale(Visual->Scale);
		// Le modèle, posé : son dessous au niveau du sol (le point d'apparition est 5 cm au-dessus).
		const FBox Box = SelvaPropVisuals::ModelBounds(Real).TransformBy(FTransform(Visual->GroundRotation, FVector::ZeroVector, Scale));
		const FVector Offset(-Box.GetCenter().X, -Box.GetCenter().Y, -5.f - Box.Min.Z);
		// Boîte de visée invisible à la taille du modèle (au moins 12 cm, pour viser les petits objets).
		const FVector Size = Box.GetSize().ComponentMax(FVector(12.f));
		Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, SelvaShapes::CubePath));
		Mesh->SetRelativeScale3D(Size / 100.f);
		Mesh->SetVisibility(false);
		if (!Model)
		{
			Model = SelvaPropVisuals::CreateModelComponent(Mesh, Real);
			Model->SetUsingAbsoluteScale(true);
			Model->RegisterComponent();
		}
		else if (UStaticMeshComponent* Static = Cast<UStaticMeshComponent>(Model))
		{
			Static->SetStaticMesh(Cast<UStaticMesh>(Real));
		}
		else if (USkeletalMeshComponent* Skeletal = Cast<USkeletalMeshComponent>(Model))
		{
			Skeletal->SetSkeletalMesh(Cast<USkeletalMesh>(Real));
		}
		// Le modèle est enfant de la boîte : échelle absolue, position ramenée dans le repère de la boîte.
		Model->EmptyOverrideMaterials();
		Model->SetRelativeLocationAndRotation(Offset / (Size / 100.f), Visual->GroundRotation);
		Model->SetRelativeScale3D(Scale);
		SelvaPropVisuals::ApplyTint(Model, ItemId);
		return;
	}
	Mesh->SetVisibility(true);
	UStaticMesh* Loaded = Def->LoadMesh();
	Mesh->SetStaticMesh(Loaded);
	// Vrai maillage chargé, ou forme de repli (maillage vide, ou absent du projet : pack non installé) ?
	const bool bRealMesh = Loaded && !Def->WorldMesh.IsNull() && Def->WorldMesh.Get() == Loaded;
	FVector Scale = Def->WorldScale;
	if (bRealMesh && Def->WorldMeshFitSize > 0.f)
	{
		const float Biggest = Loaded->GetBoundingBox().GetSize().GetMax();
		Scale = FVector(Biggest > KINDA_SMALL_NUMBER ? Def->WorldMeshFitSize / Biggest : 1.f);
	}
	Mesh->SetRelativeScale3D(Scale);
	if (!bRealMesh)
	{
		SelvaShapes::ApplyColor(Mesh, Def->WorldColor);
	}
}

void ASelvaItemPickup::RemoveCount(int32 Amount)
{
	Count = FMath::Max(0, Count - Amount);
	ForceNetUpdate();
	if (Count <= 0)
	{
		Destroy();
	}
}

ASelvaItemPickup* ASelvaItemPickup::SpawnPickup(UWorld* World, FName ItemId, int32 Count, const FVector& Location, float Yaw)
{
	if (!World || Count <= 0)
	{
		return nullptr;
	}
	// Posé sur le sol sous le point demandé.
	FVector Spot = Location;
	FHitResult Hit;
	if (SelvaPickupGroundTrace(World, Location, Hit))
	{
		Spot = Hit.ImpactPoint + FVector(0.f, 0.f, 5.f);
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.bDeferConstruction = true;
	ASelvaItemPickup* Pickup = World->SpawnActor<ASelvaItemPickup>(ASelvaItemPickup::StaticClass(), Spot, FRotator(0.f, Yaw, 0.f), Params);
	if (Pickup)
	{
		Pickup->ItemId = ItemId;
		Pickup->Count = Count;
		Pickup->FinishSpawning(FTransform(FRotator(0.f, Yaw, 0.f), Spot));
	}
	return Pickup;
}

int32 ASelvaItemPickup::TransferTo(USelvaInventoryComponent* Inventory)
{
	if (!Inventory || IsEmpty())
	{
		return 0;
	}
	const int32 Added = Inventory->AddItem(ItemId, Count, SpoilAt);
	if (Added > 0)
	{
		RemoveCount(Added);
	}
	return Added;
}

FString ASelvaItemPickup::GetLabel() const
{
	const USelvaItemDefinition* Def = GetDefinition();
	FString Text = Def ? Def->DisplayName.ToString() : ItemId.ToString();
	if (Count > 1)
	{
		Text += FString::Printf(TEXT(" ×%d"), Count);
	}
	return Text;
}

// ---------------------------------------------------------------------------------------
// Sac de mort
// ---------------------------------------------------------------------------------------

ASelvaItemBag::ASelvaItemBag()
{
	ItemId = NAME_None;
	SetNetCullDistanceSquared(FMath::Square(20000.f)); // visible de loin : on revient le chercher
	if (UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, SelvaShapes::SpherePath))
	{
		Mesh->SetStaticMesh(Sphere);
	}
	Mesh->SetRelativeScale3D(FVector(0.5f, 0.5f, 0.35f));
}

void ASelvaItemBag::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaItemBag, OwnerName);
}

int32 ASelvaItemBag::TransferTo(USelvaInventoryComponent* Inventory)
{
	if (!Inventory)
	{
		return 0;
	}
	int32 Taken = 0;
	for (int32 i = Contents.Num() - 1; i >= 0; --i)
	{
		const int32 Added = Inventory->AddItem(Contents[i].ItemId, Contents[i].Count, Contents[i].SpoilAt);
		Taken += Added;
		Contents[i].Count -= Added;
		if (Contents[i].Count <= 0)
		{
			Contents.RemoveAt(i);
		}
	}
	if (Contents.Num() == 0)
	{
		Destroy();
	}
	return Taken;
}

void ASelvaItemBag::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Sac vidé : le repère « Tes affaires » disparaît de la carte de son propriétaire.
	if (ASelvaPlayerState* PS = Cast<ASelvaPlayerState>(OwnerState.Get()); PS && HasAuthority() && PS->DeathBag.Get() == this)
	{
		PS->bHasDeathBag = false;
		PS->DeathBag = nullptr;
		PS->ForceNetUpdate();
	}
	Super::EndPlay(EndPlayReason);
}

FString ASelvaItemBag::GetLabel() const
{
	return OwnerName.IsEmpty() ? TEXT("Sac") : FString::Printf(TEXT("Sac de %s"), *OwnerName);
}

ASelvaItemBag* ASelvaItemBag::SpawnBag(UWorld* World, TArray<FSelvaItemStack>&& InContents, const FVector& Location, const FString& InOwnerName)
{
	if (!World)
	{
		return nullptr;
	}
	FVector Spot = Location;
	FHitResult Hit;
	if (SelvaPickupGroundTrace(World, Location, Hit))
	{
		Spot = Hit.ImpactPoint + FVector(0.f, 0.f, 15.f);
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASelvaItemBag* Bag = World->SpawnActor<ASelvaItemBag>(ASelvaItemBag::StaticClass(), Spot, FRotator::ZeroRotator, Params);
	if (Bag)
	{
		Bag->Contents = MoveTemp(InContents);
		Bag->OwnerName = InOwnerName;
		Bag->Count = 1;
	}
	return Bag;
}
