// Selva - cache derrière la cascade : acteurs de carte (voir l'en-tête).

#include "SelvaCacheActors.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Engine/DamageEvents.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Net/UnrealNetwork.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "Selva.h"
#include "SelvaLog.h"
#include "SelvaShapes.h"
#include "SelvaAITypes.h"
#include "SelvaCharacter.h"
#include "SelvaPlayerState.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaLightSubsystem.h"
#include "SelvaFireDamageType.h"
#include "SelvaSaveSubsystem.h"

namespace SelvaCacheShapes
{
	/** Couleur de la roche à piolet : ocre veinée (provisoire). */
	const FLinearColor RockOchre(0.42f, 0.26f, 0.12f);
	const FLinearColor RopeColor(0.5f, 0.4f, 0.22f);
	const FLinearColor CocoonColor(0.55f, 0.5f, 0.32f);

	UStaticMeshComponent* AddPart(AActor* Owner, const TCHAR* MeshPath, const FLinearColor& Color, const FTransform& Relative, bool bCollide)
	{
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(Owner);
		Part->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, MeshPath));
		Part->SetupAttachment(Owner->GetRootComponent());
		Part->SetRelativeTransform(Relative);
		Part->SetCollisionProfileName(bCollide ? TEXT("BlockAll") : TEXT("NoCollision"));
		Part->SetCanEverAffectNavigation(false);
		Part->RegisterComponent();
		SelvaShapes::ApplyColor(Part, Color);
		return Part;
	}

	/** Cylindre du moteur (100 cm, axe Z) étiré entre deux points relatifs. */
	FTransform Between(const FVector& A, const FVector& B, float Thickness)
	{
		const FVector Mid = (A + B) * 0.5f;
		const FVector Dir = (B - A);
		const float Length = FMath::Max(Dir.Size(), 1.f);
		const FRotator Rot = FRotationMatrix::MakeFromZ(Dir / Length).Rotator();
		return FTransform(Rot, Mid, FVector(Thickness / 100.f, Thickness / 100.f, Length / 100.f));
	}
}

// ---------------------------------------------------------------------------------------------
// Outils
// ---------------------------------------------------------------------------------------------

ESelvaClimbSurface SelvaCache::GetSurface(const FHitResult& Hit)
{
	const UPrimitiveComponent* Component = Hit.GetComponent();
	const AActor* Actor = Hit.GetActor();
	auto Has = [Component, Actor](FName Tag)
	{
		return (Component && Component->ComponentHasTag(Tag)) || (Actor && Actor->ActorHasTag(Tag));
	};
	if (Has(LadderTag))
	{
		return ESelvaClimbSurface::Ladder;
	}
	if (Has(RockTag))
	{
		return ESelvaClimbSurface::Rock;
	}
	if (const UPhysicalMaterial* Material = Hit.PhysMaterial.Get())
	{
		if (Material->GetName().Contains(TEXT("RochePiolet")))
		{
			return ESelvaClimbSurface::Rock;
		}
	}
	return ESelvaClimbSurface::None;
}

float SelvaCache::GetShotNoiseRange(const AActor* Shooter, FName AmmoId, float DefaultRange)
{
	// Le silencieux se visse sur le pistolet : toute arme qui tire des munitions de pistolet.
	if (AmmoId != SelvaItems::Ids::Ammo || !Shooter)
	{
		return DefaultRange;
	}
	const USelvaInventoryComponent* Inventory = Shooter->FindComponentByClass<USelvaInventoryComponent>();
	return Inventory && Inventory->CountOf(SelvaItems::Ids::Silencer) > 0 ? FMath::Min(DefaultRange, SilencedShotRange) : DefaultRange;
}

// ---------------------------------------------------------------------------------------------
// Paroi de roche à piolet
// ---------------------------------------------------------------------------------------------

ASelvaClimbWall::ASelvaClimbWall()
{
	Block = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Block"));
	RootComponent = Block;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(SelvaShapes::CubePath);
	Block->SetStaticMesh(Cube.Object);
	Block->SetCollisionProfileName(TEXT("BlockAll"));
	Block->ComponentTags.Add(SelvaCache::RockTag);
	Tags.Add(SelvaCache::RockTag);
}

void ASelvaClimbWall::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	SetSize(Size);
}

void ASelvaClimbWall::SetSize(const FVector& InSize)
{
	Size = InSize.ComponentMax(FVector(20.f));
	// Le cube du moteur a son pivot au centre, comme l'acteur.
	Block->SetWorldScale3D(Size / 100.f);
	SelvaShapes::ApplyColor(Block, SelvaCacheShapes::RockOchre, 0.95f);
}

// ---------------------------------------------------------------------------------------------
// Point d'ancrage et échelle de corde
// ---------------------------------------------------------------------------------------------

ASelvaRopeAnchor::ASelvaRopeAnchor()
{
	bReplicates = true;
	bAlwaysRelevant = true;

	Peg = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Peg"));
	RootComponent = Peg;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(SelvaShapes::CylinderPath);
	Peg->SetStaticMesh(Cylinder.Object);
	Peg->SetRelativeScale3D(FVector(0.12f, 0.12f, 0.5f));
	Peg->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	Peg->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);

	LadderSurface = CreateDefaultSubobject<UBoxComponent>(TEXT("LadderSurface"));
	LadderSurface->SetupAttachment(Peg);
	LadderSurface->SetUsingAbsoluteScale(true);
	LadderSurface->ComponentTags.Add(SelvaCache::LadderTag);
	LadderSurface->SetCollisionProfileName(TEXT("NoCollision"));
}

void ASelvaRopeAnchor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaRopeAnchor, bDeployed);
}

void ASelvaRopeAnchor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	SelvaShapes::ApplyColor(Peg, FLinearColor(0.3f, 0.3f, 0.32f));
	RebuildLadder();
}

void ASelvaRopeAnchor::BeginPlay()
{
	Super::BeginPlay();
	RebuildLadder();
}

void ASelvaRopeAnchor::SetDeployed(bool bNew)
{
	if (!HasAuthority() || bDeployed == bNew)
	{
		return;
	}
	bDeployed = bNew;
	ForceNetUpdate();
	OnRep_Deployed();
	UE_LOG(LogSelva, Log, TEXT("[Cache] %s : échelle de corde %s"), *GetName(), bDeployed ? TEXT("déroulée") : TEXT("retirée"));
}

void ASelvaRopeAnchor::OnRep_Deployed()
{
	RebuildLadder();
}

void ASelvaRopeAnchor::RebuildLadder()
{
	for (UStaticMeshComponent* Part : LadderParts)
	{
		if (Part)
		{
			Part->DestroyComponent();
		}
	}
	LadderParts.Reset();
	// Surface de l'échelle : plaque fine qui pend sous l'ancrage, devant la paroi.
	LadderSurface->SetBoxExtent(FVector(6.f, 45.f, LadderLength * 0.5f));
	LadderSurface->SetWorldLocationAndRotation(GetActorLocation() + FRotator(0.f, GetActorRotation().Yaw, 0.f).Vector() * 10.f - FVector(0.f, 0.f, LadderLength * 0.5f + 10.f),
		FRotator(0.f, GetActorRotation().Yaw, 0.f));
	// Visibilité : la surface ne bloque que les tracés (escalade), jamais le passage des joueurs.
	LadderSurface->SetCollisionProfileName(bDeployed ? TEXT("OverlapAllDynamic") : TEXT("NoCollision"));
	if (bDeployed)
	{
		LadderSurface->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	}
	if (!bDeployed || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	// Deux montants et un barreau tous les 35 cm (formes provisoires), dans le repère de l'acteur
	// sans son échelle (l'ancrage est un cylindre mis à l'échelle).
	const FTransform Frame(FRotator(0.f, GetActorRotation().Yaw, 0.f), GetActorLocation());
	auto Add = [this, &Frame](const FVector& A, const FVector& B, float Thick)
	{
		UStaticMeshComponent* Part = SelvaCacheShapes::AddPart(this, SelvaShapes::CylinderPath, SelvaCacheShapes::RopeColor, FTransform::Identity, false);
		Part->SetWorldTransform(SelvaCacheShapes::Between(Frame.TransformPosition(A), Frame.TransformPosition(B), Thick));
		LadderParts.Add(Part);
	};
	const float X = 10.f;
	Add(FVector(X, -30.f, 0.f), FVector(X, -30.f, -LadderLength), 3.f);
	Add(FVector(X, 30.f, 0.f), FVector(X, 30.f, -LadderLength), 3.f);
	for (float Z = -35.f; Z > -LadderLength; Z -= 35.f)
	{
		Add(FVector(X, -30.f, Z), FVector(X, 30.f, Z), 3.5f);
	}
}

FString ASelvaRopeAnchor::CanDeploy(const APawn* Pawn) const
{
	if (bDeployed)
	{
		return TEXT("L'échelle est déjà déroulée");
	}
	const USelvaInventoryComponent* Inventory = Pawn ? Pawn->FindComponentByClass<USelvaInventoryComponent>() : nullptr;
	if (!Inventory || Inventory->CountOf(SelvaItems::Ids::IceAxe) <= 0)
	{
		return TEXT("Il faudrait un piolet pour accrocher l'échelle");
	}
	return FString();
}

FString ASelvaRopeAnchor::GetAimText(const APawn* Viewer) const
{
	if (bDeployed)
	{
		return TEXT("Échelle de corde");
	}
	const FString Refusal = CanDeploy(Viewer);
	return Refusal.IsEmpty() ? TEXT("E : dérouler l'échelle de corde") : TEXT("Point d'ancrage");
}

void ASelvaRopeAnchor::SerializeForSave(FArchive& Ar)
{
	bool bSaved = bDeployed;
	Ar << bSaved;
	if (Ar.IsLoading() && HasAuthority())
	{
		SetDeployed(bSaved);
	}
}

// ---------------------------------------------------------------------------------------------
// Mur de cocons
// ---------------------------------------------------------------------------------------------

ASelvaCocoonWall::ASelvaCocoonWall()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.25f;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetCanBeDamaged(true);
	Tags.Add(TEXT("SelvaCible")); // les armes de mêlée le frappent comme une créature

	Blocker = CreateDefaultSubobject<UBoxComponent>(TEXT("Blocker"));
	RootComponent = Blocker;
	Blocker->SetCollisionProfileName(TEXT("BlockAll"));
	Blocker->SetCanEverAffectNavigation(true);
}

void ASelvaCocoonWall::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaCocoonWall, bCleared);
	DOREPLIFETIME(ASelvaCocoonWall, Health);
}

void ASelvaCocoonWall::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Blocker->SetBoxExtent(FVector(40.f, Size.X * 0.5f, Size.Y * 0.5f));
}

void ASelvaCocoonWall::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority())
	{
		Health = MaxHealth;
	}
	Blocker->SetBoxExtent(FVector(40.f, Size.X * 0.5f, Size.Y * 0.5f));
	RebuildVisual();
}

void ASelvaCocoonWall::RebuildVisual()
{
	for (UStaticMeshComponent* Part : Cocoons)
	{
		if (Part)
		{
			Part->DestroyComponent();
		}
	}
	Cocoons.Reset();
	Blocker->SetCollisionEnabled(bCleared ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	// Cocons de sève empilés (sphères allongées) ; une fois ouvert, il en reste au bord du passage.
	FRandomStream Random(GetTypeHash(GetName()));
	const int32 Count = bCleared ? 6 : 26;
	for (int32 I = 0; I < Count; ++I)
	{
		float Y = Random.FRandRange(-0.5f, 0.5f) * Size.X;
		if (bCleared)
		{
			Y = (I % 2 ? 1.f : -1.f) * Size.X * Random.FRandRange(0.45f, 0.55f);
		}
		const float Z = Random.FRandRange(-0.5f, 0.5f) * Size.Y;
		const FVector Scale(Random.FRandRange(0.35f, 0.55f), Random.FRandRange(0.35f, 0.6f), Random.FRandRange(0.6f, 1.f));
		const FRotator Rot(Random.FRandRange(-25.f, 25.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-20.f, 20.f));
		const float Shade = Random.FRandRange(0.8f, 1.15f);
		Cocoons.Add(SelvaCacheShapes::AddPart(this, SelvaShapes::SpherePath, SelvaCacheShapes::CocoonColor * Shade, FTransform(Rot, FVector(Random.FRandRange(-20.f, 20.f), Y, Z), Scale), false));
	}
}

float ASelvaCocoonWall::TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	if (!HasAuthority() || bCleared || DamageAmount <= 0.f)
	{
		return 0.f;
	}
	const bool bFire = DamageEvent.DamageTypeClass && DamageEvent.DamageTypeClass->IsChildOf(USelvaFireDamageType::StaticClass());
	// Se taille de près (le pion lui-même porte le coup) ; flèches et balles s'y enfoncent sans effet.
	const bool bMelee = DamageCauser && DamageCauser->IsA<APawn>() && FVector::Dist(DamageCauser->GetActorLocation(), GetActorLocation()) < 400.f + Size.X * 0.5f;
	if (!bFire && !bMelee)
	{
		return 0.f;
	}
	if (bFire)
	{
		SetCleared(true, TEXT("brûlé"));
		return DamageAmount;
	}
	Health = FMath::Max(0.f, Health - DamageAmount);
	ForceNetUpdate();
	if (Health <= 0.f)
	{
		SetCleared(true, TEXT("taillé"));
	}
	return DamageAmount;
}

void ASelvaCocoonWall::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority() || bCleared)
	{
		return;
	}
	// Une torche allumée tenue contre les cocons les fait brûler.
	const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this);
	bool bTorch = false;
	if (Lights)
	{
		for (TActorIterator<ASelvaCharacter> It(GetWorld()); It; ++It)
		{
			if (FVector::Dist(It->GetActorLocation(), GetActorLocation()) < TorchRange + Size.X * 0.5f && Lights->IsHoldingTorch(*It))
			{
				bTorch = true;
				break;
			}
		}
	}
	TorchTime = bTorch ? TorchTime + DeltaSeconds : 0.f;
	if (TorchTime >= BurnSeconds)
	{
		SetCleared(true, TEXT("brûlé à la torche"));
	}
}

void ASelvaCocoonWall::SetCleared(bool bNew, const TCHAR* How)
{
	if (!HasAuthority() || bCleared == bNew)
	{
		return;
	}
	bCleared = bNew;
	Health = bNew ? 0.f : MaxHealth;
	TorchTime = 0.f;
	ForceNetUpdate();
	OnRep_Cleared();
	UE_LOG(LogSelva, Log, TEXT("[Cache] %s : mur de cocons %s"), *GetName(), bNew ? How : TEXT("refermé"));
}

void ASelvaCocoonWall::OnRep_Cleared()
{
	RebuildVisual();
}

void ASelvaCocoonWall::SerializeForSave(FArchive& Ar)
{
	bool bSaved = bCleared;
	float SavedHealth = Health;
	Ar << bSaved << SavedHealth;
	if (Ar.IsLoading() && HasAuthority())
	{
		SetCleared(bSaved, TEXT("rechargé"));
		if (!bSaved)
		{
			Health = FMath::Clamp(SavedHealth, 1.f, MaxHealth);
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Réserve
// ---------------------------------------------------------------------------------------------

ASelvaCacheReserve::ASelvaCacheReserve()
{
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(SelvaShapes::CubePath);
	for (int32 I = 0; I < 3; ++I)
	{
		UStaticMeshComponent* Crate = CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("Crate%d"), I));
		Crate->SetupAttachment(Root);
		Crate->SetStaticMesh(Cube.Object);
		Crate->SetRelativeLocation(FVector(0.f, (I - 1) * 110.f, 30.f));
		Crate->SetRelativeScale3D(FVector(0.6f, 0.9f, 0.6f));
		Crate->SetCollisionProfileName(TEXT("BlockAll"));
		Crates.Add(Crate);
	}
	Loot = MakeDefaultLoot();
}

TArray<FSelvaCacheLoot> ASelvaCacheReserve::MakeDefaultLoot()
{
	using namespace SelvaItems;
	// Sur les trois caisses (y = -110, 0, 110 ; dessus à 60 cm). Quantités [H] : environ deux combats par arme.
	TArray<FSelvaCacheLoot> Out;
	auto Put = [&Out](FName Id, int32 Count, float Y, float X)
	{
		FSelvaCacheLoot L;
		L.ItemId = Id;
		L.Count = Count;
		L.Offset = FVector(X, Y, 75.f);
		Out.Add(L);
	};
	// Caisse 1 : munitions.
	Put(Ids::Ammo, 24, -110.f, -15.f);       // pistolet
	Put(Ids::RifleAmmo, 60, -110.f, 15.f);   // FAMAS
	Put(Ids::SniperAmmo, 6, -140.f, 0.f);    // fusil de précision
	Put(Ids::Arrow, 12, -80.f, 0.f);         // arc à poulies
	// Caisse 2 : soins.
	Put(Ids::MedKit, 2, 0.f, -15.f);
	Put(Ids::Bandage, 6, 0.f, 15.f);
	Put(Ids::Meds, 2, 30.f, 0.f);            // antibiotiques : en attendant un système d'infection
	// Caisse 3 : l'objet unique.
	Put(Ids::Silencer, 1, 110.f, 0.f);
	return Out;
}

void ASelvaCacheReserve::BeginPlay()
{
	Super::BeginPlay();
	for (UStaticMeshComponent* Crate : Crates)
	{
		SelvaShapes::ApplyColor(Crate, FLinearColor(0.2f, 0.17f, 0.1f));
	}
	if (HasAuthority())
	{
		// Le garnissage attend qu'un joueur approche : une partie rechargée a déjà restauré son état.
		GetWorldTimerManager().SetTimer(CheckTimer, this, &ASelvaCacheReserve::ServerCheck, 1.f, true, 2.f);
	}
}

void ASelvaCacheReserve::ServerCheck()
{
	if (bStocked)
	{
		GetWorldTimerManager().ClearTimer(CheckTimer);
		return;
	}
	for (TActorIterator<ASelvaCharacter> It(GetWorld()); It; ++It)
	{
		if (SelvaAI::IsSurvivorPawn(*It) && FVector::Dist(It->GetActorLocation(), GetActorLocation()) < StockRange)
		{
			Stock();
			return;
		}
	}
}

int32 ASelvaCacheReserve::Stock()
{
	if (!HasAuthority() || bStocked)
	{
		return 0;
	}
	bStocked = true;
	int32 Placed = 0;
	for (const FSelvaCacheLoot& L : Loot)
	{
		if (L.ItemId.IsNone() || L.Count <= 0 || !SelvaItems::Find(L.ItemId))
		{
			UE_LOG(LogSelva, Warning, TEXT("[Cache] %s : objet inconnu %s"), *GetName(), *L.ItemId.ToString());
			continue;
		}
		if (ASelvaItemPickup::SpawnPickup(GetWorld(), L.ItemId, L.Count, GetActorTransform().TransformPosition(L.Offset), GetActorRotation().Yaw))
		{
			++Placed;
		}
	}
	UE_LOG(LogSelva, Log, TEXT("[Cache] %s : réserve garnie (%d lots)"), *GetName(), Placed);
	return Placed;
}

void ASelvaCacheReserve::SerializeForSave(FArchive& Ar)
{
	bool bSaved = bStocked;
	Ar << bSaved;
	if (Ar.IsLoading() && HasAuthority())
	{
		bStocked = bSaved;
	}
}

// ---------------------------------------------------------------------------------------------
// Hamac
// ---------------------------------------------------------------------------------------------

ASelvaCacheHammock::ASelvaCacheHammock()
{
	Cloth = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Cloth"));
	RootComponent = Cloth;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(SelvaShapes::CubePath);
	Cloth->SetStaticMesh(Cube.Object);
	Cloth->SetRelativeScale3D(FVector(2.f, 0.8f, 0.06f));
	Cloth->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	Cloth->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
}

FString ASelvaCacheHammock::GetAimText(const APawn* Viewer) const
{
	return TEXT("E : se reposer dans le hamac");
}

FString ASelvaCacheHammock::ServerRest(APawn* Pawn)
{
	ASelvaCharacter* Character = Cast<ASelvaCharacter>(Pawn);
	ASelvaPlayerState* PS = Character ? Character->GetPlayerState<ASelvaPlayerState>() : nullptr;
	if (!HasAuthority() || !PS || FVector::Dist(Pawn->GetActorLocation(), GetActorLocation()) > UseRange + 150.f)
	{
		return FString();
	}
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now - PS->LastRestServerTime < RestInterval)
	{
		return TEXT("Pas encore reposé : attends un peu");
	}
	PS->LastRestServerTime = Now;
	PS->RestPoint = GetActorLocation() + FVector(0.f, 0.f, 100.f);
	PS->bHasRestPoint = true;
	if (USelvaSurvivalComponent* Survival = Character->GetSurvival())
	{
		Survival->RestoreStamina(Survival->GetMaxStamina());
		Survival->Sleep();
	}
	UE_LOG(LogSelva, Log, TEXT("[Cache] %s se repose dans le hamac %s"), *GetNameSafe(PS), *GetName());
	if (USelvaSaveSubsystem* SaveSystem = USelvaSaveSubsystem::Get(this))
	{
		SaveSystem->OnPlayerRested(Character->GetController());
	}
	return TEXT("Reposé. Tu te réveilleras ici.");
}
