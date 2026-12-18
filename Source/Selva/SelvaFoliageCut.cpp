// Selva - végétation de la carte qu'on coupe.

#include "SelvaFoliageCut.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "Net/UnrealNetwork.h"
#include "Selva.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaTree.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** Au-delà, un arbre de la carte ne se coupe pas (fromagers et géants de la canopée). */
	constexpr float GiantTreeHeight = 3200.f;

	/** Instance cachée : envoyée loin sous la carte, minuscule (les index des autres ne bougent pas). */
	const FVector HiddenOffset(0.f, 0.f, -200000.f);

	bool NameHas(const FString& Name, const TCHAR* Part)
	{
		return Name.Contains(Part, ESearchCase::IgnoreCase);
	}

	/** Portée « large » autour de la ligne de visée, selon la taille de la plante. */
	float AimAllowance(ESelvaFoliageKind Kind)
	{
		switch (Kind)
		{
		case ESelvaFoliageKind::Fern:   return 60.f;
		case ESelvaFoliageKind::Leaves: return 70.f;
		case ESelvaFoliageKind::Bush:   return 80.f;
		case ESelvaFoliageKind::Palm:   return 60.f;
		case ESelvaFoliageKind::Tree:   return 70.f;
		default:                        return 0.f;
		}
	}

	bool IsMapFoliageOwner(const AActor* Actor)
	{
		// Acteurs « nus » posés par les scripts de carte (Tools/Ile/build_depart.py) ou peinture de feuillage.
		if (!Actor)
		{
			return false;
		}
		// Étiquette « SelvaFoliage » : végétation posée autrement (bac à sable, tests).
		if (Actor->ActorHasTag(TEXT("SelvaFoliage")))
		{
			return true;
		}
		if (!Actor->IsNetStartupActor())
		{
			return false;
		}
		return Actor->GetClass() == AActor::StaticClass() || Actor->GetClass()->GetName() == TEXT("InstancedFoliageActor");
	}
}

// ---------------------------------------------------------------------------------------
// État répliqué
// ---------------------------------------------------------------------------------------

ASelvaFoliageCutState::ASelvaFoliageCutState()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(4.f);
	SetReplicateMovement(false);
	SetCanBeDamaged(false);
	PrimaryActorTick.bCanEverTick = false;

	static ConstructorHelpers::FObjectFinder<USoundBase> Hit(TEXT("/Engine/VREditor/Sounds/UI/Object_Snaps_To_Grid.Object_Snaps_To_Grid"));
	HitSound = Hit.Object;
}

void ASelvaFoliageCutState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaFoliageCutState, Cuts);
}

void ASelvaFoliageCutState::OnRep_Cuts()
{
	if (USelvaFoliageSubsystem* Subsystem = USelvaFoliageSubsystem::Get(this))
	{
		Subsystem->ApplyCuts(Cuts);
	}
}

void ASelvaFoliageCutState::Multicast_Hit_Implementation(FVector_NetQuantize Where, bool bCut)
{
	if (HitSound && GetNetMode() != NM_DedicatedServer)
	{
		UGameplayStatics::PlaySoundAtLocation(this, HitSound, Where, bCut ? 1.f : 0.7f, bCut ? 0.8f : 1.1f);
	}
}

// ---------------------------------------------------------------------------------------
// Sous-système
// ---------------------------------------------------------------------------------------

USelvaFoliageSubsystem* USelvaFoliageSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	return World ? World->GetSubsystem<USelvaFoliageSubsystem>() : nullptr;
}

void USelvaFoliageSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	BuildIndex();
	LevelAddedHandle = FWorldDelegates::LevelAddedToWorld.AddUObject(this, &USelvaFoliageSubsystem::OnLevelAdded);
	LevelRemovedHandle = FWorldDelegates::LevelRemovedFromWorld.AddUObject(this, &USelvaFoliageSubsystem::OnLevelRemoved);
	if (InWorld.GetNetMode() != NM_Client)
	{
		GetState(true);
	}
	UE_LOG(LogSelva, Log, TEXT("Végétation coupable : %d composants d'instances"), Indexed.Num());
}

void USelvaFoliageSubsystem::Deinitialize()
{
	FWorldDelegates::LevelAddedToWorld.Remove(LevelAddedHandle);
	FWorldDelegates::LevelRemovedFromWorld.Remove(LevelRemovedHandle);
	Super::Deinitialize();
}

void USelvaFoliageSubsystem::OnLevelAdded(ULevel* Level, UWorld* World)
{
	if (World != GetWorld() || !bIndexed)
	{
		return;
	}
	// Une zone chargée en cours de partie : ses plantes deviennent coupables, celles déjà coupées sont cachées.
	BuildIndex();
	if (const ASelvaFoliageCutState* CutState = State.Get())
	{
		ApplyCuts(CutState->Cuts);
	}
}

void USelvaFoliageSubsystem::OnLevelRemoved(ULevel* Level, UWorld* World)
{
	if (World != GetWorld() || !bIndexed)
	{
		return;
	}
	// Zone déchargée : on oublie ses instances cachées (elles le seront de nouveau à son retour).
	TArray<FSelvaCutFoliage> Stale;
	for (const TPair<FSelvaCutFoliage, FTransform>& Pair : Hidden)
	{
		const UInstancedStaticMeshComponent* Component = FindComponent(Pair.Key.Owner, Pair.Key.Component);
		if (!Component || Component->GetComponentLevel() == Level)
		{
			Stale.Add(Pair.Key);
		}
	}
	for (const FSelvaCutFoliage& Cut : Stale)
	{
		Hidden.Remove(Cut);
	}
	BuildIndex();
}

ESelvaFoliageKind USelvaFoliageSubsystem::Classify(const UStaticMesh* Mesh)
{
	if (!Mesh)
	{
		return ESelvaFoliageKind::None;
	}
	const FString Name = Mesh->GetName();
	// Ni herbes, ni lierres, ni rochers, ni racines, ni géants, ni murs de plantes grimpantes.
	static const TCHAR* Excluded[] = {
		TEXT("Grass"), TEXT("Ivy"), TEXT("Rock"), TEXT("Stone"), TEXT("Root"), TEXT("Ceiba"), TEXT("Wall"), TEXT("Hanging"),
		TEXT("GroundCover"), TEXT("GroundLeaves"), TEXT("DeadLeaves"), TEXT("DeadBranch"), TEXT("DeadTrunk"), TEXT("Cliff"),
		TEXT("Vista"), TEXT("Water"), TEXT("LeafPlane"), TEXT("Showcase"), TEXT("Moss"), TEXT("Log") };
	for (const TCHAR* Part : Excluded)
	{
		if (NameHas(Name, Part))
		{
			return ESelvaFoliageKind::None;
		}
	}
	if (NameHas(Name, TEXT("FernTree")) || NameHas(Name, TEXT("Banana")) || NameHas(Name, TEXT("SmallPalm"))
		|| NameHas(Name, TEXT("FanPalm")) || NameHas(Name, TEXT("PalmTree_S")))
	{
		return ESelvaFoliageKind::Palm;
	}
	if (NameHas(Name, TEXT("Fern")) || NameHas(Name, TEXT("HartTongue")))
	{
		return ESelvaFoliageKind::Fern;
	}
	if (NameHas(Name, TEXT("Monstera")) || NameHas(Name, TEXT("Taro")) || NameHas(Name, TEXT("BroadLeaf"))
		|| NameHas(Name, TEXT("Heliconia")) || NameHas(Name, TEXT("Galanga")))
	{
		return ESelvaFoliageKind::Leaves;
	}
	if (NameHas(Name, TEXT("Bush")) || NameHas(Name, TEXT("SmallTree")) || NameHas(Name, TEXT("TiPlant")))
	{
		return ESelvaFoliageKind::Bush;
	}
	if (NameHas(Name, TEXT("Tree")))
	{
		return ESelvaFoliageKind::Tree;
	}
	return ESelvaFoliageKind::None;
}

FString USelvaFoliageSubsystem::GetKindName(ESelvaFoliageKind Kind)
{
	switch (Kind)
	{
	case ESelvaFoliageKind::Fern:   return TEXT("Fougère");
	case ESelvaFoliageKind::Leaves: return TEXT("Grandes feuilles");
	case ESelvaFoliageKind::Bush:   return TEXT("Arbuste");
	case ESelvaFoliageKind::Palm:   return TEXT("Palmier");
	case ESelvaFoliageKind::Tree:   return TEXT("Arbre");
	default:                        return FString();
	}
}

int32 USelvaFoliageSubsystem::GetHitsToCut(ESelvaFoliageKind Kind)
{
	switch (Kind)
	{
	case ESelvaFoliageKind::Fern:   return 1;
	case ESelvaFoliageKind::Leaves: return 1;
	case ESelvaFoliageKind::Bush:   return 2;
	case ESelvaFoliageKind::Palm:   return 3;
	default:                        return 0;
	}
}

float USelvaFoliageSubsystem::GetMeshTop(const UStaticMesh* Mesh)
{
	if (!Mesh)
	{
		return 0.f;
	}
	const FBoxSphereBounds Bounds = Mesh->GetBounds();
	return FMath::Max(Bounds.Origin.Z + Bounds.BoxExtent.Z, 1.f);
}

bool USelvaFoliageSubsystem::MakeKey(const UInstancedStaticMeshComponent* Component, FName& OutOwner, FName& OutComponent)
{
	const AActor* Owner = Component ? Component->GetOwner() : nullptr;
	const ULevel* Level = Owner ? Owner->GetLevel() : nullptr;
	if (!Owner || !Level)
	{
		return false;
	}
	// Le nom du niveau évite qu'un même nom d'acteur dans deux zones (sous-niveaux) se confonde.
	FString LevelName = FPackageName::GetShortName(Level->GetOutermost()->GetName());
	LevelName = UWorld::RemovePIEPrefix(LevelName);
	OutOwner = FName(*FString::Printf(TEXT("%s:%s"), *LevelName, *Owner->GetName()));
	OutComponent = Component->GetFName();
	return true;
}

bool USelvaFoliageSubsystem::MakeCut(const UInstancedStaticMeshComponent* Component, int32 Index, FSelvaCutFoliage& Out) const
{
	if (!Component || !Component->IsValidInstance(Index) || !MakeKey(Component, Out.Owner, Out.Component))
	{
		return false;
	}
	Out.Index = Index;
	return true;
}

void USelvaFoliageSubsystem::BuildIndex()
{
	Indexed.Reset();
	ByKey.Reset();
	bIndexed = true;
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	for (ULevel* Level : World->GetLevels())
	{
		if (Level && Level->bIsVisible)
		{
			IndexLevel(Level);
		}
	}
}

void USelvaFoliageSubsystem::IndexLevel(ULevel* Level)
{
	for (AActor* Actor : Level->Actors)
	{
		if (!IsMapFoliageOwner(Actor))
		{
			continue;
		}
		TInlineComponentArray<UInstancedStaticMeshComponent*> Components(Actor);
		for (UInstancedStaticMeshComponent* Component : Components)
		{
			const ESelvaFoliageKind Kind = Component ? Classify(Component->GetStaticMesh()) : ESelvaFoliageKind::None;
			if (Kind == ESelvaFoliageKind::None || Component->GetInstanceCount() == 0)
			{
				continue;
			}
			FName Owner, Name;
			if (!MakeKey(Component, Owner, Name) || ByKey.Contains({ Owner, Name }))
			{
				continue;
			}
			ByKey.Add({ Owner, Name }, Indexed.Num());
			Indexed.Add({ Component, Kind });
		}
	}
}

void USelvaFoliageSubsystem::GetIndexed(TArray<UInstancedStaticMeshComponent*>& Out) const
{
	for (const FIndexed& Entry : Indexed)
	{
		if (UInstancedStaticMeshComponent* Component = Entry.Component.Get())
		{
			Out.Add(Component);
		}
	}
}

UInstancedStaticMeshComponent* USelvaFoliageSubsystem::FindComponent(FName Owner, FName Component) const
{
	const int32* Slot = ByKey.Find({ Owner, Component });
	return Slot && Indexed.IsValidIndex(*Slot) ? Indexed[*Slot].Component.Get() : nullptr;
}

ESelvaFoliageKind USelvaFoliageSubsystem::GetKind(const UInstancedStaticMeshComponent* Component) const
{
	FName Owner, Name;
	if (!MakeKey(Component, Owner, Name))
	{
		return ESelvaFoliageKind::None;
	}
	const int32* Slot = ByKey.Find({ Owner, Name });
	return Slot && Indexed.IsValidIndex(*Slot) && Indexed[*Slot].Component.Get() == Component ? Indexed[*Slot].Kind : ESelvaFoliageKind::None;
}

bool USelvaFoliageSubsystem::IsCut(const UInstancedStaticMeshComponent* Component, int32 Index) const
{
	FSelvaCutFoliage Cut;
	return MakeCut(Component, Index, Cut) && Hidden.Contains(Cut);
}

ESelvaFoliageKind USelvaFoliageSubsystem::GetInstanceKind(const UInstancedStaticMeshComponent* Component, int32 Index) const
{
	const ESelvaFoliageKind Kind = GetKind(Component);
	if (Kind == ESelvaFoliageKind::None || !Component->IsValidInstance(Index) || IsCut(Component, Index))
	{
		return ESelvaFoliageKind::None;
	}
	if (Kind == ESelvaFoliageKind::Tree)
	{
		FTransform Transform;
		Component->GetInstanceTransform(Index, Transform, true);
		if (GetMeshTop(Component->GetStaticMesh()) * Transform.GetScale3D().Z > GiantTreeHeight)
		{
			return ESelvaFoliageKind::None;
		}
	}
	return Kind;
}

int32 USelvaFoliageSubsystem::GetHitCount(const UInstancedStaticMeshComponent* Component, int32 Index) const
{
	FSelvaCutFoliage Cut;
	const int32* Count = MakeCut(Component, Index, Cut) ? Hits.Find(Cut) : nullptr;
	return Count ? *Count : 0;
}

int32 USelvaFoliageSubsystem::GetCutCount() const
{
	const ASelvaFoliageCutState* CutState = State.Get();
	return CutState ? CutState->Cuts.Num() : 0;
}

bool USelvaFoliageSubsystem::FindTarget(const FVector& Start, const FVector& Direction, float Range, const FHitResult* AimHit, const AActor* Ignore,
	UInstancedStaticMeshComponent*& OutComponent, int32& OutIndex) const
{
	OutComponent = nullptr;
	OutIndex = INDEX_NONE;
	const UWorld* World = GetWorld();
	if (!World || Indexed.IsEmpty())
	{
		return false;
	}

	// 1. La visée touche une plante qui a une collision (arbres, palmiers) : c'est elle.
	if (AimHit && AimHit->bBlockingHit)
	{
		UInstancedStaticMeshComponent* HitComponent = Cast<UInstancedStaticMeshComponent>(AimHit->GetComponent());
		if (HitComponent && GetInstanceKind(HitComponent, AimHit->Item) != ESelvaFoliageKind::None)
		{
			OutComponent = HitComponent;
			OutIndex = AimHit->Item;
			return true;
		}
	}

	// 2. Sinon la plante la plus proche de la ligne de visée (fougères et feuillages sans collision).
	struct FCandidate
	{
		UInstancedStaticMeshComponent* Component = nullptr;
		int32 Index = INDEX_NONE;
		FVector Point = FVector::ZeroVector;
		float Score = 0.f;
	};
	TArray<FCandidate> Candidates;
	const FVector Dir = Direction.GetSafeNormal();
	const FSphere Query(Start, Range + 150.f);
	for (const FIndexed& Entry : Indexed)
	{
		UInstancedStaticMeshComponent* Component = Entry.Component.Get();
		if (!Component || !Component->IsVisible() || !Component->Bounds.GetSphere().Intersects(Query))
		{
			continue;
		}
		FSelvaCutFoliage Cut;
		if (!MakeKey(Component, Cut.Owner, Cut.Component))
		{
			continue;
		}
		const float Top = GetMeshTop(Component->GetStaticMesh());
		const float Allowance = AimAllowance(Entry.Kind);
		const TArray<int32> Near = Component->GetInstancesOverlappingSphere(Start, Range + 150.f, true);
		for (const int32 Index : Near)
		{
			FTransform Transform;
			if (!Component->GetInstanceTransform(Index, Transform, true))
			{
				continue;
			}
			const float Height = Top * Transform.GetScale3D().Z;
			if (Height < 5.f || (Entry.Kind == ESelvaFoliageKind::Tree && Height > GiantTreeHeight))
			{
				continue;
			}
			Cut.Index = Index;
			if (Hidden.Contains(Cut))
			{
				continue;
			}
			// Trois points le long de la plante (un tronc d'arbre : seulement le bas, à hauteur de hache).
			const float Sampled = Entry.Kind == ESelvaFoliageKind::Tree ? FMath::Min(Height, 260.f) : Height;
			const FVector Base = Transform.GetLocation();
			for (const float Fraction : { 0.15f, 0.45f, 0.8f })
			{
				const FVector Point = Base + FVector(0.f, 0.f, Sampled * Fraction);
				const float Along = FVector::DotProduct(Point - Start, Dir);
				if (Along < 20.f || Along > Range)
				{
					continue;
				}
				const float Off = FVector::Dist(Point, Start + Dir * Along);
				const float Allowed = Allowance + Along * 0.1f; // cône d'environ 6°
				if (Off > Allowed)
				{
					continue;
				}
				Candidates.Add({ Component, Index, Point, Off / Allowed + 0.3f * Along / Range });
			}
		}
	}
	Candidates.Sort([](const FCandidate& A, const FCandidate& B) { return A.Score < B.Score; });

	// À vue seulement : pas de fougère coupée à travers un mur ou un rocher.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaFoliageSight), false, Ignore);
	for (int32 Tried = 0; Tried < FMath::Min(Candidates.Num(), 4); ++Tried)
	{
		const FCandidate& Candidate = Candidates[Tried];
		FHitResult Block;
		if (World->LineTraceSingleByChannel(Block, Start, Candidate.Point, ECC_Visibility, Params)
			&& Block.GetComponent() != Candidate.Component
			&& Block.Distance < FVector::Dist(Start, Candidate.Point) - 40.f)
		{
			continue;
		}
		OutComponent = Candidate.Component;
		OutIndex = Candidate.Index;
		return true;
	}
	return false;
}

ASelvaFoliageCutState* USelvaFoliageSubsystem::GetState(bool bCreate)
{
	if (ASelvaFoliageCutState* Existing = State.Get())
	{
		return Existing;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	for (TActorIterator<ASelvaFoliageCutState> It(World); It; ++It)
	{
		State = *It;
		return *It;
	}
	if (!bCreate || World->GetNetMode() == NM_Client)
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.ObjectFlags |= RF_Transient;
	ASelvaFoliageCutState* Spawned = World->SpawnActor<ASelvaFoliageCutState>(ASelvaFoliageCutState::StaticClass(), FTransform::Identity, Params);
	State = Spawned;
	return Spawned;
}

void USelvaFoliageSubsystem::HideInstance(UInstancedStaticMeshComponent* Component, int32 Index)
{
	FSelvaCutFoliage Cut;
	if (!MakeCut(Component, Index, Cut) || Hidden.Contains(Cut))
	{
		return;
	}
	FTransform Original;
	Component->GetInstanceTransform(Index, Original, false);
	Hidden.Add(Cut, Original);
	FTransform Away = Original;
	Away.SetLocation(Original.GetLocation() + HiddenOffset);
	Away.SetScale3D(FVector(0.001f));
	Component->UpdateInstanceTransform(Index, Away, false, true, true);
}

void USelvaFoliageSubsystem::ShowInstance(const FSelvaCutFoliage& Cut)
{
	const FTransform* Original = Hidden.Find(Cut);
	UInstancedStaticMeshComponent* Component = FindComponent(Cut.Owner, Cut.Component);
	if (Original && Component && Component->IsValidInstance(Cut.Index))
	{
		Component->UpdateInstanceTransform(Cut.Index, *Original, false, true, true);
	}
	Hidden.Remove(Cut);
}

void USelvaFoliageSubsystem::ApplyCuts(const TArray<FSelvaCutFoliage>& Cuts)
{
	if (!bIndexed)
	{
		BuildIndex();
	}
	const TSet<FSelvaCutFoliage> Wanted(Cuts);
	TArray<FSelvaCutFoliage> ToShow;
	for (const TPair<FSelvaCutFoliage, FTransform>& Pair : Hidden)
	{
		if (!Wanted.Contains(Pair.Key))
		{
			ToShow.Add(Pair.Key);
		}
	}
	for (const FSelvaCutFoliage& Cut : ToShow)
	{
		ShowInstance(Cut);
	}
	for (const FSelvaCutFoliage& Cut : Cuts)
	{
		if (!Hidden.Contains(Cut))
		{
			if (UInstancedStaticMeshComponent* Component = FindComponent(Cut.Owner, Cut.Component))
			{
				HideInstance(Component, Cut.Index);
			}
		}
	}
}

void USelvaFoliageSubsystem::MarkCut(const FSelvaCutFoliage& Cut)
{
	if (ASelvaFoliageCutState* CutState = GetState(true))
	{
		CutState->Cuts.AddUnique(Cut);
		CutState->ForceNetUpdate();
	}
	if (UInstancedStaticMeshComponent* Component = FindComponent(Cut.Owner, Cut.Component))
	{
		HideInstance(Component, Cut.Index);
	}
}

ASelvaTree* USelvaFoliageSubsystem::ServerHit(UInstancedStaticMeshComponent* Component, int32 Index, float ChopDamage, float ToolFactor, APawn* Instigator)
{
	UWorld* World = GetWorld();
	const ESelvaFoliageKind Kind = GetInstanceKind(Component, Index);
	FSelvaCutFoliage Cut;
	if (!World || World->GetNetMode() == NM_Client || Kind == ESelvaFoliageKind::None || ToolFactor <= 0.f || !MakeCut(Component, Index, Cut))
	{
		return nullptr;
	}
	FTransform Transform;
	Component->GetInstanceTransform(Index, Transform, true);
	const FVector Base = Transform.GetLocation();
	const FVector From = Instigator ? Instigator->GetActorLocation() : Base;
	UStaticMesh* Mesh = Component->GetStaticMesh();
	ASelvaFoliageCutState* CutState = GetState(true);

	if (Kind == ESelvaFoliageKind::Tree)
	{
		// Arbre de la carte : un ASelvaTree du même modèle prend sa place, la suite est celle des arbres abattables.
		const float Height = GetMeshTop(Mesh) * Transform.GetScale3D().Z;
		const float HeightM = Height / 100.f;
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.bDeferConstruction = true;
		const FTransform Spot(FRotator::ZeroRotator, Base);
		ASelvaTree* Tree = World->SpawnActor<ASelvaTree>(ASelvaTree::StaticClass(), Spot, Params);
		if (!Tree)
		{
			return nullptr;
		}
		Tree->ModelMesh = Mesh;
		for (int32 Slot = 0; Slot < Component->GetNumMaterials(); ++Slot)
		{
			Tree->ModelMaterials.Add(Component->OverrideMaterials.IsValidIndex(Slot) ? Component->OverrideMaterials[Slot].Get() : nullptr);
		}
		Tree->ModelScale = FMath::Max(Transform.GetScale3D().Z, 0.05f);
		Tree->ModelYaw = Transform.Rotator().Yaw;
		Tree->TrunkHeight = FMath::Clamp(Height * 0.6f, 200.f, 900.f);
		Tree->TrunkRadius = FMath::Clamp(14.f + HeightM * 1.2f, 15.f, 55.f);
		Tree->MaxHealth = FMath::Clamp(50.f + HeightM * 6.f, 75.f, 220.f);
		Tree->LogsOnFell = FMath::Clamp(FMath::RoundToInt(HeightM / 6.f) + 1, 2, 5);
		Tree->Seed = Index;
		Tree->Tags.Add(TEXT("SelvaFoliageProxy"));
		Tree->FinishSpawning(Spot);
		Proxies.Add(Tree, Cut);
		MarkCut(Cut);
		Tree->ApplyChop(ChopDamage, From);
		UE_LOG(LogSelva, Log, TEXT("Arbre de la carte %s/%d remplacé par %s (%.0f m, %d bûches)"), *Cut.Owner.ToString(), Index, *Tree->GetName(), HeightM, Tree->LogsOnFell);
		return Tree;
	}

	// Plantes : un, deux ou trois coups selon la sorte.
	int32& Count = Hits.FindOrAdd(Cut);
	++Count;
	const bool bCut = Count >= GetHitsToCut(Kind);
	if (CutState)
	{
		CutState->Multicast_Hit(Base + FVector(0.f, 0.f, 60.f), bCut);
	}
	if (bCut)
	{
		Hits.Remove(Cut);
		MarkCut(Cut);
		const float Yaw = (Base - From).GetSafeNormal2D().Rotation().Yaw;
		SpawnDrops(Kind, Mesh, Base, Yaw);
	}
	return nullptr;
}

void USelvaFoliageSubsystem::SpawnDrops(ESelvaFoliageKind Kind, const UStaticMesh* Mesh, const FVector& Where, float Yaw)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const bool bVines = Mesh && NameHas(Mesh->GetName(), TEXT("Vines"));
	int32 Leaves = 0, Sticks = 0, Vines = 0;
	switch (Kind)
	{
	case ESelvaFoliageKind::Fern:
		Leaves = FMath::RandRange(1, 2);
		break;
	case ESelvaFoliageKind::Leaves:
		Leaves = FMath::RandRange(2, 3);
		break;
	case ESelvaFoliageKind::Bush:
		Sticks = FMath::RandRange(1, 2);
		Leaves = 1;
		Vines = FMath::FRand() < 0.3f ? 1 : 0;
		break;
	case ESelvaFoliageKind::Palm:
		Leaves = 2;
		Sticks = 1;
		Vines = bVines || FMath::FRand() < 0.5f ? 1 : 0;
		break;
	case ESelvaFoliageKind::Tree:
		// Les bûches et 3 bâtons viennent de ASelvaTree::FinishFall ; la cime donne feuilles et lianes.
		Leaves = 2;
		Vines = bVines ? 2 : (FMath::FRand() < 0.5f ? 1 : 0);
		break;
	default:
		return;
	}
	// Posés en éventail devant la plante, du côté opposé à celui qui coupe.
	const FVector Forward = FRotator(0.f, Yaw, 0.f).Vector();
	const FVector Side(-Forward.Y, Forward.X, 0.f);
	const float Reach = Kind == ESelvaFoliageKind::Tree ? 260.f : 40.f;
	auto Drop = [&](FName Id, int32 Count, float Offset)
	{
		if (Count > 0)
		{
			ASelvaItemPickup::SpawnPickup(World, Id, Count, Where + Forward * Reach + Side * Offset + FVector(0.f, 0.f, 80.f), Yaw + Offset);
		}
	};
	Drop(SelvaItems::Ids::Leaf, Leaves, -35.f);
	Drop(SelvaItems::Ids::Stick, Sticks, 0.f);
	Drop(SelvaItems::Ids::Vine, Vines, 35.f);
}

void USelvaFoliageSubsystem::OnProxyTreeFelled(ASelvaTree* Tree)
{
	FSelvaCutFoliage Cut;
	if (!Tree || !Proxies.RemoveAndCopyValue(Tree, Cut))
	{
		return;
	}
	const FVector Where = Tree->GetActorLocation();
	SpawnDrops(ESelvaFoliageKind::Tree, Tree->ModelMesh, Where, Tree->GetActorRotation().Yaw);
	MarkCut(Cut); // déjà caché : la coupe devient définitive (gardée par la sauvegarde)
}

void USelvaFoliageSubsystem::GetPermanentCuts(TArray<FSelvaCutFoliage>& Out) const
{
	Out.Reset();
	const ASelvaFoliageCutState* CutState = State.Get();
	if (!CutState)
	{
		return;
	}
	TSet<FSelvaCutFoliage> Standing;
	for (const TPair<TWeakObjectPtr<ASelvaTree>, FSelvaCutFoliage>& Pair : Proxies)
	{
		const ASelvaTree* Tree = Pair.Key.Get();
		if (Tree && !Tree->IsFelled())
		{
			Standing.Add(Pair.Value);
		}
	}
	for (const FSelvaCutFoliage& Cut : CutState->Cuts)
	{
		if (!Standing.Contains(Cut))
		{
			Out.Add(Cut);
		}
	}
}

void USelvaFoliageSubsystem::RestoreCuts(const TArray<FSelvaCutFoliage>& Saved)
{
	// Arbres remplaçants en cours : ils disparaissent, l'arbre de la carte revient (ou reste coupé s'il l'était).
	for (const TPair<TWeakObjectPtr<ASelvaTree>, FSelvaCutFoliage>& Pair : Proxies)
	{
		if (ASelvaTree* Tree = Pair.Key.Get())
		{
			Tree->Destroy();
		}
	}
	Proxies.Reset();
	Hits.Reset();
	if (!bIndexed)
	{
		BuildIndex();
	}
	if (ASelvaFoliageCutState* CutState = GetState(true))
	{
		CutState->Cuts = Saved;
		CutState->ForceNetUpdate();
	}
	ApplyCuts(Saved);
	UE_LOG(LogSelva, Log, TEXT("Végétation : %d plante(s) coupée(s) rétablie(s)"), Saved.Num());
}
