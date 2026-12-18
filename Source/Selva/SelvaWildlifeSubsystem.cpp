// Selva - faune sauvage : population, perception partagée, bruits, venin (voir l'en-tête).

#include "SelvaWildlifeSubsystem.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "StaticMeshResources.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/DamageType.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaCharacter.h"
#include "SelvaFlock.h"
#include "SelvaGameState.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaLightSubsystem.h"
#include "SelvaMapData.h"
#include "SelvaMapSettings.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaTerrain.h"
#include "SelvaTree.h"
#include "SelvaWildlife.h"
#include "UObject/UObjectIterator.h"

namespace
{
	TAutoConsoleVariable<int32> CVarFaunaProfile(TEXT("selva.Faune.Profil"), 0,
		TEXT("Faune : 0 normal (40 animaux, 6 vols ou bancs), 1 PC léger (20 animaux, 3 vols ou bancs, moins autour de chaque joueur)."));
	TAutoConsoleVariable<int32> CVarFaunaMax(TEXT("selva.Faune.Max"), 0,
		TEXT("Faune : nombre maximal d'animaux vivants sur la carte (0 : selon le profil)."));
	TAutoConsoleVariable<float> CVarFaunaDensity(TEXT("selva.Faune.Densite"), 1.f,
		TEXT("Faune : multiplicateur du nombre d'animaux autour de chaque joueur (1 : normal)."));
	TAutoConsoleVariable<int32> CVarFaunaActive(TEXT("selva.Faune.Active"), 1,
		TEXT("Faune : 0 coupe les apparitions automatiques (les animaux déjà là restent)."));

	bool IsLightProfile() { return CVarFaunaProfile.GetValueOnGameThread() == 1; }
}

USelvaWildlifeSubsystem* USelvaWildlifeSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<USelvaWildlifeSubsystem>() : nullptr;
}

bool USelvaWildlifeSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE) && Super::ShouldCreateSubsystem(Outer);
}

void USelvaWildlifeSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	bBegun = true;
	const double Now = InWorld.GetTimeSeconds();
	NextSpawnTime = Now + 5.0; // laisse le terrain, les arbres et les joueurs se poser
	NextDespawnTime = Now + 10.0;
	NextSignificanceTime = Now + 1.0;
}

TStatId USelvaWildlifeSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USelvaWildlifeSubsystem, STATGROUP_Tickables);
}

void USelvaWildlifeSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World || !bBegun || World->GetNetMode() == NM_Client)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	TickVenom(Now);
	if (Now >= NextSignificanceTime)
	{
		NextSignificanceTime = Now + 0.5;
		UpdateSignificance();
	}
	if (Now >= NextDespawnTime)
	{
		NextDespawnTime = Now + 3.0;
		DespawnPass();
	}
	if (Now >= NextSpawnTime)
	{
		NextSpawnTime = Now + FMath::FRandRange(SpawnInterval, FMath::Max(SpawnInterval, SpawnIntervalMax));
		if (IsSpawningEnabled())
		{
			SpawnPass();
		}
	}
}

// ---------------------------------------------------------------------------------------
// Registre
// ---------------------------------------------------------------------------------------

void USelvaWildlifeSubsystem::RegisterAnimal(ASelvaAnimal* Animal)
{
	if (Animal)
	{
		Animals.AddUnique(Animal);
	}
}

void USelvaWildlifeSubsystem::UnregisterAnimal(ASelvaAnimal* Animal)
{
	Animals.RemoveAllSwap([Animal](const TWeakObjectPtr<ASelvaAnimal>& Weak) { return !Weak.IsValid() || Weak.Get() == Animal; });
}

void USelvaWildlifeSubsystem::RegisterFlock(ASelvaFlock* Flock)
{
	if (Flock)
	{
		Flocks.AddUnique(Flock);
	}
}

void USelvaWildlifeSubsystem::UnregisterFlock(ASelvaFlock* Flock)
{
	Flocks.RemoveAllSwap([Flock](const TWeakObjectPtr<ASelvaFlock>& Weak) { return !Weak.IsValid() || Weak.Get() == Flock; });
}

int32 USelvaWildlifeSubsystem::CountAlive(ESelvaAnimalSpecies* OnlySpecies) const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<ASelvaAnimal>& Weak : Animals)
	{
		const ASelvaAnimal* Animal = Weak.Get();
		if (Animal && !Animal->IsDead() && !Animal->IsActorBeingDestroyed() && (!OnlySpecies || Animal->GetSpecies() == *OnlySpecies))
		{
			++Count;
		}
	}
	return Count;
}

int32 USelvaWildlifeSubsystem::CountGroups(ESelvaAnimalSpecies Species) const
{
	TSet<int32> Herds;
	int32 Solo = 0;
	for (const TWeakObjectPtr<ASelvaAnimal>& Weak : Animals)
	{
		const ASelvaAnimal* Animal = Weak.Get();
		if (Animal && !Animal->IsDead() && !Animal->IsActorBeingDestroyed() && Animal->GetSpecies() == Species)
		{
			if (Animal->GetHerdId() != 0)
			{
				Herds.Add(Animal->GetHerdId());
			}
			else
			{
				++Solo;
			}
		}
	}
	return Herds.Num() + Solo;
}

int32 USelvaWildlifeSubsystem::CountAliveNear(const FVector& Point, float Radius) const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<ASelvaAnimal>& Weak : Animals)
	{
		const ASelvaAnimal* Animal = Weak.Get();
		if (Animal && !Animal->IsDead() && !Animal->IsActorBeingDestroyed() && FVector::Dist2D(Animal->GetActorLocation(), Point) < Radius)
		{
			++Count;
		}
	}
	return Count;
}

// ---------------------------------------------------------------------------------------
// Survivants
// ---------------------------------------------------------------------------------------

const TArray<FSelvaSurvivorInfo>& USelvaWildlifeSubsystem::GetSurvivors() const
{
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	if (SurvivorsTime >= 0.0 && Now - SurvivorsTime < 0.1)
	{
		return Survivors;
	}
	SurvivorsTime = Now;
	Survivors.Reset();
	if (!World)
	{
		return Survivors;
	}
	const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(World);
	for (TActorIterator<ASelvaCharacter> It(const_cast<UWorld*>(World)); It; ++It)
	{
		ASelvaCharacter* Character = *It;
		if (!SelvaAI::IsLivingPlayerPawn(Character) || (TestOnlyPawn.IsValid() && TestOnlyPawn.Get() != Character))
		{
			continue;
		}
		FSelvaSurvivorInfo& Info = Survivors.AddDefaulted_GetRef();
		Info.Pawn = Character;
		Info.Location = Character->GetActorLocation();
		Info.Forward = FRotator(0.f, Character->GetBaseAimRotation().Yaw, 0.f).Vector();
		Info.Speed = Character->GetVelocity().Size2D();
		Info.bCrouched = Character->bIsCrouched;
		Info.bPlayer = Character->IsPlayerControlled();
		Info.bTorch = Lights && Lights->IsHoldingTorch(Character);
		if (const USelvaSurvivalComponent* Survival = Character->GetSurvival())
		{
			Info.HealthPct = Survival->GetHealthPct();
			Info.bSprinting = Survival->IsSprinting();
		}
	}
	return Survivors;
}

const FSelvaSurvivorInfo* USelvaWildlifeSubsystem::FindSurvivor(const AActor* Pawn) const
{
	if (!Pawn)
	{
		return nullptr;
	}
	for (const FSelvaSurvivorInfo& Info : GetSurvivors())
	{
		if (Info.Pawn.Get() == Pawn)
		{
			return &Info;
		}
	}
	return nullptr;
}

// ---------------------------------------------------------------------------------------
// Monde : nuit, eau, sol, zones
// ---------------------------------------------------------------------------------------

bool USelvaWildlifeSubsystem::IsNight() const
{
	if (ForcedNight >= 0)
	{
		return ForcedNight == 1;
	}
	const UWorld* World = GetWorld();
	const ASelvaGameState* GameState = World ? World->GetGameState<ASelvaGameState>() : nullptr;
	return GameState && GameState->IsNight();
}

void USelvaWildlifeSubsystem::RefreshWaterSources() const
{
	const UWorld* World = GetWorld();
	if (!World || World->GetTimeSeconds() - WaterRefreshTime < 60.0)
	{
		return;
	}
	WaterRefreshTime = World->GetTimeSeconds();
	Terrains.Reset();
	WaterRegions.Reset();
	WaterCells.Reset();
	SeaLevel = -1e9f;
	for (TActorIterator<ASelvaTerrain> It(const_cast<UWorld*>(World)); It; ++It)
	{
		if (It->HasWater())
		{
			Terrains.Add(*It);
		}
	}
	// Eau visible de la carte : maillages au matériau d'eau (L_Ile : plan « Eau_Fleuve » à 0 m = mer et fleuve
	// autour de l'île, plans des lacs et bassins, rubans du ruisseau et de la cascade) et acteurs tagués.
	// (Avant le 13 déc. : seuls les maillages « Plane » comptaient, le ruisseau et le bassin du cirque étaient
	// invisibles pour la faune.)
	for (TActorIterator<AActor> It(const_cast<UWorld*>(World)); It; ++It)
	{
		AActor* Actor = *It;
		const bool bTagged = Actor->ActorHasTag(TEXT("Eau")) || Actor->ActorHasTag(TEXT("Water"));
		const UStaticMeshComponent* Mesh = nullptr;
		if (const AStaticMeshActor* MeshActor = Cast<AStaticMeshActor>(Actor))
		{
			Mesh = MeshActor->GetStaticMeshComponent();
			const UMaterialInterface* Material = Mesh ? Mesh->GetMaterial(0) : nullptr;
			const FString MatName = Material ? Material->GetName() : FString();
			if (!bTagged && !(Mesh && Mesh->GetStaticMesh() && (MatName.Contains(TEXT("Eau")) || MatName.Contains(TEXT("Water")))))
			{
				continue;
			}
		}
		else if (!bTagged)
		{
			continue;
		}
		FVector Origin, Extent;
		Actor->GetActorBounds(false, Origin, Extent);
		if (Extent.Z > 60.f && Mesh && Mesh->GetStaticMesh())
		{
			// Ruban en pente : la hauteur de l'eau case par case, d'après les sommets du maillage.
			const UStaticMesh* Shape = Mesh->GetStaticMesh();
			const FStaticMeshRenderData* Render = Shape->GetRenderData();
			const FPositionVertexBuffer* Positions = Render && Render->LODResources.Num() > 0 ? &Render->LODResources[0].VertexBuffers.PositionVertexBuffer : nullptr;
			if (Positions && Positions->GetNumVertices() > 0 && Positions->GetVertexData())
			{
				const FTransform ToWorld = Mesh->GetComponentTransform();
				for (uint32 V = 0; V < Positions->GetNumVertices(); ++V)
				{
					const FVector P = ToWorld.TransformPosition(FVector(Positions->VertexPosition(V)));
					const FIntPoint Cell(FMath::FloorToInt(P.X / 400.f), FMath::FloorToInt(P.Y / 400.f));
					float& Z = WaterCells.FindOrAdd(Cell, -1e9f);
					Z = FMath::Max(Z, static_cast<float>(P.Z));
				}
				continue;
			}
		}
		FWaterRegion& Region = WaterRegions.AddDefaulted_GetRef();
		Region.Area = FBox2D(FVector2D(Origin - Extent), FVector2D(Origin + Extent));
		Region.SurfaceZ = Origin.Z + Extent.Z;
		Region.bOpen = false;
	}
	// La mer : le plus grand plan d'eau (s'il fait plus de 1 km), et ceux à la même hauteur. Un grand lac
	// plus haut (lac noir du marais) reste de l'eau douce.
	{
		const FWaterRegion* Largest = nullptr;
		for (const FWaterRegion& Region : WaterRegions)
		{
			if (!Largest || Region.Area.GetArea() > Largest->Area.GetArea())
			{
				Largest = &Region;
			}
		}
		if (Largest && FMath::Max(Largest->Area.GetSize().X, Largest->Area.GetSize().Y) > 100000.f)
		{
			SeaLevel = Largest->SurfaceZ;
			for (FWaterRegion& Region : WaterRegions)
			{
				Region.bOpen = FMath::Abs(Region.SurfaceZ - SeaLevel) < 50.f && FMath::Max(Region.Area.GetSize().X, Region.Area.GetSize().Y) > 100000.f;
			}
		}
	}
	// Une case de ruban isolée laisse des trous entre les sommets : on bouche d'une case autour.
	TMap<FIntPoint, float> Grown = WaterCells;
	for (const TPair<FIntPoint, float>& Cell : WaterCells)
	{
		for (int32 DX = -1; DX <= 1; ++DX)
		{
			for (int32 DY = -1; DY <= 1; ++DY)
			{
				float& Z = Grown.FindOrAdd(Cell.Key + FIntPoint(DX, DY), -1e9f);
				Z = FMath::Max(Z, Cell.Value);
			}
		}
	}
	WaterCells = MoveTemp(Grown);
}

bool USelvaWildlifeSubsystem::FindWaterAt(const FVector& Point, float& OutSurfaceZ, bool& bOutOpen) const
{
	RefreshWaterSources();
	bOutOpen = false;
	for (const TWeakObjectPtr<ASelvaTerrain>& Weak : Terrains)
	{
		const ASelvaTerrain* Terrain = Weak.Get();
		if (!Terrain)
		{
			continue;
		}
		const FVector Local = Terrain->GetActorTransform().InverseTransformPosition(Point);
		if (Local.Z < Terrain->GetWaterLevel() - 5.f && Terrain->GetMeshHeightAt(Local.X, Local.Y) < Terrain->GetWaterLevel() - 5.f)
		{
			OutSurfaceZ = Terrain->GetActorTransform().TransformPosition(FVector(Local.X, Local.Y, Terrain->GetWaterLevel())).Z;
			return true;
		}
	}
	const FVector2D XY(Point);
	auto Inside = [&XY](const FWaterRegion& Region)
	{
		return Region.Radius > 0.f ? FVector2D::Distance(XY, Region.Center) < Region.Radius : Region.Area.IsInside(XY);
	};
	for (const FWaterRegion& Region : TestWater)
	{
		if (Inside(Region) && Point.Z < Region.SurfaceZ - 5.f)
		{
			OutSurfaceZ = Region.SurfaceZ;
			return true;
		}
	}
	// Plans fermés d'abord (un lac posé au-dessus de la mer), puis la grande eau.
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		for (const FWaterRegion& Region : WaterRegions)
		{
			if (Region.bOpen == (Pass == 1) && Inside(Region) && Point.Z < Region.SurfaceZ - 5.f && Point.Z > Region.SurfaceZ - 3000.f)
			{
				OutSurfaceZ = Region.SurfaceZ;
				bOutOpen = Region.bOpen;
				return true;
			}
		}
		if (Pass == 0)
		{
			if (const float* Z = WaterCells.Find(FIntPoint(FMath::FloorToInt(Point.X / 400.f), FMath::FloorToInt(Point.Y / 400.f)));
				Z && Point.Z < *Z - 5.f && Point.Z > *Z - 600.f)
			{
				OutSurfaceZ = *Z;
				return true;
			}
		}
	}
	return false;
}

bool USelvaWildlifeSubsystem::IsChannel(const FVector& Point, float SurfaceZ) const
{
	// Eau intérieure au niveau de la mer (rivière, marais, forêt inondée) : moins de 40 % d'eau sur deux cercles
	// de 150 et 300 m. La mer, elle, en a au moins la moitié même au ras de la plage. Rangé par case de 50 m.
	const FIntPoint Cell(FMath::FloorToInt(Point.X / 5000.f), FMath::FloorToInt(Point.Y / 5000.f));
	if (const bool* Known = ChannelCells.Find(Cell))
	{
		return *Known;
	}
	const FVector Middle((Cell.X + 0.5f) * 5000.f, (Cell.Y + 0.5f) * 5000.f, Point.Z);
	int32 Wet = 0, Samples = 0;
	for (const float Radius : { 15000.f, 30000.f })
	{
		for (int32 i = 0; i < 16; ++i)
		{
			const float Angle = i * PI / 8.f;
			FVector Ground;
			++Samples;
			if (!TraceGround(Middle + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Radius, Ground) || Ground.Z < SurfaceZ - 30.f)
			{
				++Wet; // pas de sol (au-delà de la carte) ou sous la surface
			}
		}
	}
	const bool bChannel = Wet * 10 < Samples * 4;
	ChannelCells.Add(Cell, bChannel);
	return bChannel;
}

bool USelvaWildlifeSubsystem::IsOnBeach(const FVector& Ground) const
{
	RefreshWaterSources();
	if (SeaLevel < -1e8f || Ground.Z > SeaLevel + 600.f)
	{
		return false;
	}
	// Mer ouverte (pas un chenal) à moins de 40 m ; et pour le sable bas (moins de 1,5 m au-dessus de la mer, comme les pas sur le sable), à moins
	// de 120 m : 13 déc., une harde de pécaris sur le sable sous les cocotiers, à 60 m de l'eau.
	const bool bLowSand = Ground.Z < SeaLevel + 150.f;
	for (const float Ring : { 1500.f, 4000.f, 8000.f, 12000.f })
	{
		if (Ring > 4000.f && !bLowSand)
		{
			break;
		}
		for (int32 i = 0; i < 8; ++i)
		{
			const float Angle = i * PI / 4.f;
			FVector Sample;
			if (!TraceGround(Ground + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Ring, Sample))
			{
				continue;
			}
			float Surface = 0.f;
			bool bOpen = false;
			if (FindWaterAt(Sample, Surface, bOpen) && bOpen && !IsChannel(Sample, Surface))
			{
				return true;
			}
		}
	}
	return false;
}

int32 USelvaWildlifeSubsystem::CountUnderstory(const FVector& Ground, float Radius, TMap<FString, int32>* OutNames) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0;
	}
	const double Now = World->GetTimeSeconds();
	if (Now - PlantComponentsTime > 30.0)
	{
		PlantComponentsTime = Now;
		PlantComponents.Reset();
		for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
		{
			if (It->GetWorld() == World && It->GetStaticMesh() && It->GetInstanceCount() > 0)
			{
				PlantComponents.Add(*It);
			}
		}
	}
	int32 Count = 0;
	const FSphere Query(Ground, Radius + 400.f);
	for (const TWeakObjectPtr<UInstancedStaticMeshComponent>& Weak : PlantComponents)
	{
		const UInstancedStaticMeshComponent* Ism = Weak.Get();
		if (!Ism || !Ism->IsVisible() || !Ism->Bounds.GetSphere().Intersects(Query))
		{
			continue;
		}
		const float MeshRadius = Ism->GetStaticMesh()->GetBounds().SphereRadius;
		for (const int32 Index : Ism->GetInstancesOverlappingSphere(Ground, Radius, true))
		{
			FTransform T;
			if (!Ism->GetInstanceTransform(Index, T, true) || FVector::Dist2D(T.GetLocation(), Ground) > Radius
				|| FMath::Abs(T.GetLocation().Z - Ground.Z) > 300.f)
			{
				continue;
			}
			const float Size = MeshRadius * T.GetScale3D().GetAbsMax();
			if (Size < 25.f || Size > 400.f)
			{
				continue;
			}
			++Count;
			if (OutNames)
			{
				OutNames->FindOrAdd(Ism->GetStaticMesh()->GetName())++;
			}
		}
	}
	return Count;
}

bool USelvaWildlifeSubsystem::FindEdgeSpot(const FVector& Ground, const FVector& Open, FVector& OutEdge) const
{
	// Du point tiré, en ligne vers le joueur à découvert, par pas de 4 m : le dernier point dans les buissons avant
	// le découvert (ou, depuis le découvert, le premier point dans les buissons en s'éloignant du joueur).
	const FVector Dir = (Open - Ground).GetSafeNormal2D();
	if (Dir.IsNearlyZero())
	{
		return false;
	}
	auto Dense = [this](const FVector& P) { return CountUnderstory(P, 300.f) >= 4; };
	const bool bInside = Dense(Ground);
	FVector Last = Ground;
	for (int32 k = 1; k <= 12; ++k)
	{
		FVector Next;
		if (!TraceGround(Ground + Dir * (bInside ? 400.f : -400.f) * k, Next) || IsWaterAt(Next))
		{
			return false;
		}
		const bool bDense = Dense(Next);
		if (bInside && !bDense)
		{
			OutEdge = Last; // Next est déjà à découvert
			break;
		}
		if (!bInside && bDense)
		{
			OutEdge = Next;
			break;
		}
		Last = Next;
		if (k == 12)
		{
			return false;
		}
	}
	// Une vraie lisière : découvert à 8 m côté joueur (sinon c'est une trouée en pleine forêt).
	FVector Front;
	return TraceGround(OutEdge + Dir * 800.f, Front) && CountUnderstory(Front, 300.f) <= 1 && !IsOnBeach(OutEdge);
}

bool USelvaWildlifeSubsystem::HasTreesAround(const FVector& Ground) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	int32 Covered = 0;
	for (int32 i = 0; i < 8; ++i)
	{
		const float Angle = i * PI / 4.f;
		const FVector At = Ground + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * 2500.f;
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaWildlifeTrees), false);
		if (World->LineTraceSingleByChannel(Hit, At + FVector(0.f, 0.f, 300.f), At + FVector(0.f, 0.f, 4000.f), ECC_Visibility, Params))
		{
			if (++Covered >= 2)
			{
				return true;
			}
		}
	}
	return false;
}

bool USelvaWildlifeSubsystem::IsWaterAt(const FVector& Point, float* OutSurfaceZ) const
{
	float Surface = 0.f;
	bool bOpen = false;
	if (!FindWaterAt(Point, Surface, bOpen))
	{
		return false;
	}
	if (OutSurfaceZ)
	{
		*OutSurfaceZ = Surface;
	}
	return true;
}

bool USelvaWildlifeSubsystem::IsNearWater(const FVector& Point, float Radius, FVector* OutWaterPoint, bool bAllowSea) const
{
	RefreshWaterSources();
	// Échantillons à plat autour du point ; sous chacun, le vrai sol : de l'eau n'est là que si le sol est sous
	// sa surface (avant le 13 déc., la boîte de la mer couvrait toute l'île : toute la plage était une « berge »).
	// L'eau doit être à peu près au niveau du point (on est à la berge, pas sur une colline au-dessus).
	static const FVector2D Dirs[] = { { 0.f, 0.f }, { 1.f, 0.f }, { -1.f, 0.f }, { 0.f, 1.f }, { 0.f, -1.f },
		{ 0.707f, 0.707f }, { -0.707f, 0.707f }, { 0.707f, -0.707f }, { -0.707f, -0.707f } };
	static const float Rings[] = { 0.33f, 0.66f, 1.f };
	for (const float Ring : Rings)
	{
		for (const FVector2D& Dir : Dirs)
		{
			if (Dir.IsZero() && Ring > 0.4f)
			{
				continue;
			}
			const FVector Flat = Point + FVector(Dir.X, Dir.Y, 0.f) * Radius * (Dir.IsZero() ? 0.f : Ring);
			FVector Ground;
			if (!TraceGround(Flat, Ground))
			{
				continue;
			}
			float Surface = 0.f;
			bool bOpen = false;
			if (!FindWaterAt(Ground, Surface, bOpen) || Surface < Point.Z - 150.f || Surface > Point.Z + 300.f)
			{
				continue;
			}
			if (bOpen && !bAllowSea && !IsChannel(Ground, Surface))
			{
				continue; // mer ouverte : ni berge ni abreuvoir
			}
			if (OutWaterPoint)
			{
				*OutWaterPoint = FVector(Ground.X, Ground.Y, Surface);
			}
			return true;
		}
	}
	return false;
}

void USelvaWildlifeSubsystem::AddTestWater(const FVector& Center, float Radius, float SurfaceZ)
{
	FWaterRegion& Region = TestWater.AddDefaulted_GetRef();
	Region.Center = FVector2D(Center);
	Region.Radius = FMath::Max(Radius, 50.f);
	Region.SurfaceZ = SurfaceZ;
	Region.Area = FBox2D(Region.Center - FVector2D(Region.Radius), Region.Center + FVector2D(Region.Radius));
}

bool USelvaWildlifeSubsystem::TraceGround(const FVector& Point, FVector& OutGround, FVector* OutNormal, AActor** OutActor) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	// Sol seulement (obstacles statiques bloquants) : ni pions, ni animaux, ni volumes (eau, déclencheurs) ;
	// par type d'objet, un grand volume de L_Ile renvoyait le point de départ (60 m en l'air).
	FHitResult Hit;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaWildlifeGround), false);
	if (!World->LineTraceSingleByChannel(Hit, Point + FVector(0.f, 0.f, 6000.f), Point - FVector(0.f, 0.f, 12000.f), ECC_WorldStatic, Params))
	{
		return false;
	}
	OutGround = Hit.ImpactPoint;
	if (OutNormal)
	{
		*OutNormal = Hit.ImpactNormal;
	}
	if (OutActor)
	{
		*OutActor = Hit.GetActor();
	}
	return true;
}

FString USelvaWildlifeSubsystem::GetMapZoneAt(const FVector& Point) const
{
	const FSelvaMapData& Data = FSelvaMapData::Get();
	if (!Data.IsLoaded())
	{
		return FString();
	}
	return Data.GetZoneAt(USelvaMapSettings::GetCalibration(this).WorldToMap(Point));
}

// ---------------------------------------------------------------------------------------
// Bruits, cris, venin
// ---------------------------------------------------------------------------------------

void USelvaWildlifeSubsystem::OnNoise(AActor* Instigator, const FVector& Location, float Loudness, float Range)
{
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client)
	{
		return;
	}
	if (Range <= 0.f)
	{
		Range = 1500.f * FMath::Max(Loudness, 0.1f);
	}
	TArray<ASelvaAnimal*> Hearers;
	for (const TWeakObjectPtr<ASelvaAnimal>& Weak : Animals)
	{
		ASelvaAnimal* Animal = Weak.Get();
		if (Animal && Animal != Instigator && !Animal->IsDead() && FVector::DistSquared(Animal->GetActorLocation(), Location) < FMath::Square(Range))
		{
			Hearers.Add(Animal);
		}
	}
	for (ASelvaAnimal* Animal : Hearers)
	{
		Animal->ServerHearNoise(Instigator, Location, Range, false);
	}
	for (const TWeakObjectPtr<ASelvaFlock>& Weak : Flocks)
	{
		ASelvaFlock* Flock = Weak.Get();
		const float Reach = Flock && Flock->GetKind() == ESelvaFlockKind::Fish ? Range * 0.4f : Range;
		if (Flock && FVector::Dist(Flock->GetCenter(), Location) < Reach)
		{
			Flock->ServerScare(Location);
		}
	}
}

void USelvaWildlifeSubsystem::BroadcastAlarmCall(ASelvaAnimal* Caller, AActor* Source, float Radius)
{
	if (!Caller)
	{
		return;
	}
	const FVector From = Caller->GetActorLocation();
	TArray<ASelvaAnimal*> Hearers;
	for (const TWeakObjectPtr<ASelvaAnimal>& Weak : Animals)
	{
		ASelvaAnimal* Animal = Weak.Get();
		if (Animal && Animal != Caller && !Animal->IsDead() && FVector::Dist(Animal->GetActorLocation(), From) < Radius)
		{
			Hearers.Add(Animal);
		}
	}
	for (ASelvaAnimal* Animal : Hearers)
	{
		Animal->ServerHearNoise(Source, From, Radius, true);
	}
	for (const TWeakObjectPtr<ASelvaFlock>& Weak : Flocks)
	{
		ASelvaFlock* Flock = Weak.Get();
		if (Flock && Flock->GetKind() == ESelvaFlockKind::Birds && FVector::Dist(Flock->GetCenter(), From) < Radius * 0.5f)
		{
			Flock->ServerScare(From);
		}
	}
}

void USelvaWildlifeSubsystem::ApplyVenom(AActor* Victim, AActor* Source, float DamagePerSecond, int32 Seconds)
{
	const UWorld* World = GetWorld();
	if (!Victim || !World || Seconds <= 0 || DamagePerSecond <= 0.f)
	{
		return;
	}
	for (FVenom& Venom : Venoms)
	{
		if (Venom.Victim.Get() == Victim)
		{
			Venom.TicksLeft = FMath::Max(Venom.TicksLeft, Seconds);
			Venom.DamagePerSecond = FMath::Max(Venom.DamagePerSecond, DamagePerSecond);
			return;
		}
	}
	FVenom& Venom = Venoms.AddDefaulted_GetRef();
	Venom.Victim = Victim;
	Venom.Source = Source;
	Venom.DamagePerSecond = DamagePerSecond;
	Venom.TicksLeft = Seconds;
	Venom.NextTick = World->GetTimeSeconds() + 1.0;
	UE_LOG(LogSelva, Log, TEXT("[Faune] %s empoisonné : %.0f par seconde pendant %d s"), *Victim->GetName(), DamagePerSecond, Seconds);
}

bool USelvaWildlifeSubsystem::HasVenom(const AActor* Victim) const
{
	return Venoms.ContainsByPredicate([Victim](const FVenom& Venom) { return Venom.Victim.Get() == Victim && Venom.TicksLeft > 0; });
}

void USelvaWildlifeSubsystem::TickVenom(double Now)
{
	for (int32 i = Venoms.Num() - 1; i >= 0; --i)
	{
		FVenom& Venom = Venoms[i];
		AActor* Victim = Venom.Victim.Get();
		const USelvaSurvivalComponent* Survival = Victim ? Victim->FindComponentByClass<USelvaSurvivalComponent>() : nullptr;
		if (!Victim || Venom.TicksLeft <= 0 || (Survival && Survival->IsDead()))
		{
			Venoms.RemoveAtSwap(i);
			continue;
		}
		if (Now >= Venom.NextTick)
		{
			Venom.NextTick += 1.0;
			--Venom.TicksLeft;
			const APawn* SourcePawn = Cast<APawn>(Venom.Source.Get());
			UGameplayStatics::ApplyDamage(Victim, Venom.DamagePerSecond, SourcePawn ? SourcePawn->GetController() : nullptr, Venom.Source.Get(), UDamageType::StaticClass());
		}
	}
}

// ---------------------------------------------------------------------------------------
// Population
// ---------------------------------------------------------------------------------------

const ASelvaWildlife* USelvaWildlifeSubsystem::GetSettingsActor() const
{
	if (!bSettingsSearched || (!SettingsActor.IsValid() && !SettingsActor.IsExplicitlyNull()))
	{
		bSettingsSearched = true;
		SettingsActor = nullptr;
		if (UWorld* World = GetWorld())
		{
			for (TActorIterator<ASelvaWildlife> It(World); It; ++It)
			{
				SettingsActor = *It;
				break;
			}
		}
	}
	return SettingsActor.Get();
}

bool USelvaWildlifeSubsystem::IsSpawningEnabled() const
{
	const UWorld* World = GetWorld();
	if (!bSpawningEnabled || CVarFaunaActive.GetValueOnGameThread() == 0 || !World)
	{
		return false;
	}
	// Pas de faune dans les grottes.
	if (IsCaveMap(World->GetMapName()))
	{
		return false;
	}
	const ASelvaWildlife* Settings = GetSettingsActor();
	return !Settings || Settings->bEnabled;
}

int32 USelvaWildlifeSubsystem::GetMaxAnimals() const
{
	if (MaxAnimalsOverride > 0)
	{
		return MaxAnimalsOverride;
	}
	int32 Max = CVarFaunaMax.GetValueOnGameThread() > 0 ? CVarFaunaMax.GetValueOnGameThread() : (IsLightProfile() ? 20 : 40);
	if (const ASelvaWildlife* Settings = GetSettingsActor(); Settings && Settings->MaxAnimals > 0)
	{
		Max = FMath::Min(Max, Settings->MaxAnimals);
	}
	return Max;
}

int32 USelvaWildlifeSubsystem::GetMaxFlocks() const
{
	return IsLightProfile() ? 3 : 6;
}

float USelvaWildlifeSubsystem::GetDensity() const
{
	float Density = FMath::Max(CVarFaunaDensity.GetValueOnGameThread(), 0.f);
	if (const ASelvaWildlife* Settings = GetSettingsActor())
	{
		Density *= FMath::Max(Settings->DensityScale, 0.f);
	}
	return Density;
}

int32 USelvaWildlifeSubsystem::GetRingTarget() const
{
	return FMath::Min(GetMaxAnimals(), FMath::RoundToInt((IsLightProfile() ? 9.f : 16.f) * GetDensity()));
}

bool USelvaWildlifeSubsystem::IsSpeciesAllowed(ESelvaAnimalSpecies Species) const
{
	if (const ASelvaWildlife* Settings = GetSettingsActor())
	{
		for (const FSelvaWildlifeRule& Rule : Settings->Rules)
		{
			if (Rule.Species == Species && Rule.Target <= 0)
			{
				return false; // coupée sur cette carte
			}
		}
	}
	return SelvaAnimals::GetSpecies(Species).SpawnWeight > 0.f;
}

bool USelvaWildlifeSubsystem::IsSeenByPlayer(const FVector& Point, float MaxDistance, bool bConeOnly, float Margin) const
{
	const UWorld* World = GetWorld();
	for (const FSelvaSurvivorInfo& S : GetSurvivors())
	{
		if (!S.bPlayer || !S.Pawn.IsValid())
		{
			continue;
		}
		const FVector Eye = S.Location + FVector(0.f, 0.f, 60.f);
		const FVector To = Point + FVector(0.f, 0.f, 60.f) - Eye;
		const float Distance = To.Size();
		// Champ de vue : 60° de part et d'autre du regard (marge sur les 45° de l'écran, pour un coup d'œil).
		// 14 déc. : un groupe déborde de son centre ; le cône est élargi de l'angle sous lequel on voit son rayon.
		const float HalfAngle = FMath::DegreesToRadians(60.f) + (Margin > 0.f ? FMath::Atan2(Margin, FMath::Max(To.Size2D(), 1.f)) : 0.f);
		if (Distance - Margin > MaxDistance || FVector::DotProduct(S.Forward, To.GetSafeNormal2D()) < FMath::Cos(FMath::Min(HalfAngle, PI)))
		{
			continue; // trop loin, ou hors du champ de vue
		}
		if (bConeOnly)
		{
			return true; // dans le champ : vu, même derrière une feuille (on la dépasse d'un pas)
		}
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaWildlifeView), false, S.Pawn.Get());
		if (!World->LineTraceSingleByChannel(Hit, Eye, Eye + To, ECC_Visibility, Params))
		{
			return true;
		}
	}
	return false;
}

bool USelvaWildlifeSubsystem::IsHabitatSpot(ESelvaHabitat Habitat, const FVector& Ground, FVector& OutSpot) const
{
	OutSpot = Ground;
	float Surface = 0.f;
	bool bOpen = false;
	const bool bSubmerged = FindWaterAt(Ground, Surface, bOpen);
	// Plage (sable au bord de la mer) : aucun animal terrestre (13 déc. : 108 groupes posés sur la plage de départ).
	if (!bSubmerged && IsOnBeach(Ground))
	{
		return false;
	}
	switch (Habitat)
	{
	case ESelvaHabitat::Water:
		// Caïman : au bord de l'eau douce, ou dedans en eau peu profonde ; jamais en mer.
		if (bSubmerged)
		{
			return Surface - Ground.Z < 70.f && (!bOpen || IsChannel(Ground, Surface));
		}
		return IsNearWater(Ground, 400.f);
	case ESelvaHabitat::Riverbank:
		return !bSubmerged && IsNearWater(Ground, 1500.f);
	case ESelvaHabitat::Clearing:
	{
		if (bSubmerged)
		{
			return false;
		}
		// Ciel dégagé au-dessus, mais des arbres tout autour : une vraie clairière (le sable nu n'en est pas une).
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaWildlifeSky), false);
		return !GetWorld()->LineTraceSingleByChannel(Hit, Ground + FVector(0.f, 0.f, 200.f), Ground + FVector(0.f, 0.f, 4000.f), ECC_Visibility, Params)
			&& HasTreesAround(Ground);
	}
	case ESelvaHabitat::Canopy:
	{
		// Singes : sous un grand arbre feuillu (pas un palmier ni un bananier).
		FVector Crown;
		return !bSubmerged && ASelvaAnimal::FindTreeCrown(GetWorld(), Ground, 1500.f, Crown, nullptr, nullptr, nullptr, nullptr, 2);
	}
	default:
		return !bSubmerged;
	}
}

int32 USelvaWildlifeSubsystem::TrySpawnSpecies(ESelvaAnimalSpecies Species, const FVector& Around, float MinRadius, float MaxRadius, bool bCheckView, TArray<ASelvaAnimal*>* OutSpawned)
{
	const FSelvaAnimalSpecies& Data = SelvaAnimals::GetSpecies(Species);
	// Lisière (13 déc. : « aucun animal visible entre 40 et 120 m depuis le départ ») : un pécari ou un daguet tiré
	// alors que le joueur est à découvert (plage, sable sous les cocotiers) se pose dans les premiers buissons qui
	// bordent l'étendue nue : on le voit depuis le sable sans qu'il y mette les pattes.
	// Et tant que le joueur est à découvert, aucune bête terrestre n'est posée hors des buissons : le sable sous les
	// cocotiers, à plus de 6 m au-dessus de la mer, échappe à la règle de la plage (13 déc. : 5 pécaris à 60 m).
	const bool bEdgeSpecies = Species == ESelvaAnimalSpecies::Peccary || Species == ESelvaAnimalSpecies::Deer;
	const bool bLand = Data.Habitat != ESelvaHabitat::Water && Data.Habitat != ESelvaHabitat::Canopy;
	FVector AroundGround = Around;
	const bool bOpenAround = bLand && TraceGround(Around, AroundGround) && CountUnderstory(AroundGround, 600.f) == 0
		&& CountUnderstory(AroundGround, 8000.f) >= 30; // une carte sans sous-bois (bac à sable) n'est pas concernée
	for (int32 Attempt = 0; Attempt < 6; ++Attempt)
	{
		const float Angle = FMath::FRandRange(0.f, 2.f * PI);
		const float Radius = FMath::Sqrt(FMath::FRandRange(FMath::Square(MinRadius), FMath::Square(MaxRadius)));
		FVector Ground, Normal;
		AActor* HitActor = nullptr;
		if (!TraceGround(Around + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Radius, Ground, &Normal, &HitActor)
			|| Normal.Z < FMath::Cos(FMath::DegreesToRadians(35.f)) || Cast<ASelvaTree>(HitActor))
		{
			continue;
		}
		bool bEdge = false;
		if (bOpenAround && !bEdgeSpecies && CountUnderstory(Ground, 300.f) < 3)
		{
			continue;
		}
		if (bOpenAround && bEdgeSpecies)
		{
			FVector Edge;
			if (!FindEdgeSpot(Ground, AroundGround, Edge))
			{
				UE_LOG(LogSelva, Verbose, TEXT("[Faune] lisière : pas de bord depuis %.0f m"), FVector::Dist2D(Ground, AroundGround) / 100.f);
				continue;
			}
			// Le bord trouvé reste dans l'anneau demandé (ni trop près du joueur, ni au-delà).
			const float EdgeDistance = FVector::Dist2D(Edge, AroundGround);
			if (EdgeDistance < MinRadius * 0.95f || EdgeDistance > MaxRadius + 100.f)
			{
				continue;
			}
			Ground = Edge;
			bEdge = true;
		}
		FVector Spot;
		if (!IsHabitatSpot(Data.Habitat, Ground, Spot))
		{
			continue;
		}
		float Nearest = TNumericLimits<float>::Max();
		for (const FSelvaSurvivorInfo& S : GetSurvivors())
		{
			if (S.bPlayer)
			{
				Nearest = FMath::Min(Nearest, FVector::Dist2D(S.Location, Spot));
			}
		}
		if (bCheckView && (Nearest < MinRadius * 0.95f || IsSeenByPlayer(Spot, MaxRadius + 2000.f, true, 600.f)))
		{
			continue; // jamais dans le champ de vue d'un joueur (même derrière une feuille), jamais trop près d'un autre ; 6 m de marge : une harde s'étale jusqu'à 5 m de son chef
		}
		const int32 Room = GetMaxAnimals() - CountAlive();
		const int32 Size = FMath::Min(FMath::RandRange(Data.GroupMin, FMath::Max(Data.GroupMin, Data.GroupMax)), FMath::Max(Room, 1));
		TArray<ASelvaAnimal*> Made;
		ASelvaAnimal::SpawnHerd(GetWorld(), Species, Spot, Size, &Made);
		if (bLand)
		{
			// Une harde posée en lisière s'étale autour du point : un membre tombé sur le sable de la plage ou
			// dans l'eau profonde est retiré (13 déc. : un pécari sur la plage au test de l'île).
			for (int32 m = Made.Num() - 1; m >= 0; --m)
			{
				ASelvaAnimal* Member = Made[m];
				const FVector Feet = Member->GetActorLocation() - FVector(0.f, 0.f, Member->GetSimpleCollisionHalfHeight());
				float Surface = 0.f;
				if (IsOnBeach(Feet) || (IsWaterAt(Feet, &Surface) && Surface - Feet.Z >= 40.f))
				{
					Member->Destroy();
					Made.RemoveAt(m);
				}
			}
		}
		const int32 Spawned = Made.Num();
		if (Spawned > 0)
		{
			for (ASelvaAnimal* Animal : Made)
			{
				Animal->bEdgeHome = bEdge;
			}
			if (OutSpawned)
			{
				OutSpawned->Append(Made);
			}
			LastSpawnDistances.Add(Nearest);
			UE_LOG(LogSelva, Log, TEXT("[Faune] %d %s posé(s) à %.0f m du joueur le plus proche%s%s"), Spawned, Data.Name, Nearest / 100.f,
				GetMapZoneAt(Spot).IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" (%s)"), *GetMapZoneAt(Spot)), bEdge ? TEXT(", à la lisière") : TEXT(""));
			return Spawned;
		}
	}
	return 0;
}

int32 USelvaWildlifeSubsystem::SpawnPass()
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client)
	{
		return 0;
	}
	TArray<const FSelvaSurvivorInfo*> Players;
	for (const FSelvaSurvivorInfo& S : GetSurvivors())
	{
		if (S.bPlayer && S.Pawn.IsValid())
		{
			Players.Add(&S);
		}
	}
	if (Players.IsEmpty())
	{
		return 0;
	}
	// Le joueur le moins entouré d'animaux : les joueurs proches partagent les mêmes (pas de double apparition).
	const FSelvaSurvivorInfo* Focus = nullptr;
	int32 FocusCount = TNumericLimits<int32>::Max();
	for (const FSelvaSurvivorInfo* P : Players)
	{
		const int32 Count = CountAliveNear(P->Location, SpawnMaxDistance + 1500.f); // une harde déborde un peu de l'anneau
		if (Count < FocusCount || (Count == FocusCount && FMath::RandBool()))
		{
			Focus = P;
			FocusCount = Count;
		}
	}
	const int32 Alive = CountAlive();
	int32 FlocksNear = 0, FlockTotal = 0, BirdsNear = 0;
	for (const TWeakObjectPtr<ASelvaFlock>& Weak : Flocks)
	{
		if (const ASelvaFlock* Flock = Weak.Get(); Flock && !Flock->IsActorBeingDestroyed())
		{
			++FlockTotal;
			const bool bNear = FVector::Dist2D(Flock->GetCenter(), Focus->Location) < SpawnMaxDistance;
			FlocksNear += bNear ? 1 : 0;
			BirdsNear += bNear && Flock->GetKind() == ESelvaFlockKind::Birds ? 1 : 0;
		}
	}
	const bool bNeedAnimals = Alive < GetMaxAnimals() && FocusCount < GetRingTarget();
	const bool bNeedFlock = FlockTotal < GetMaxFlocks() && FlocksNear < (IsLightProfile() ? 2 : 3) && GetDensity() > 0.f;
	if (!bNeedAnimals && !bNeedFlock)
	{
		return 0;
	}
	const bool bNight = IsNight();

	if (bNeedFlock && (!bNeedAnimals || (!bNight && BirdsNear == 0) || FMath::FRand() < 0.25f))
	{
		// Vol d'oiseaux (clairière, le jour) ou banc de poissons (eau d'au moins 60 cm).
		// Le jour, un vol d'oiseaux d'abord s'il n'y en a aucun près du joueur (13 déc. : « ciel vide »).
		const ESelvaFlockKind Kind = bNight ? ESelvaFlockKind::Fish : (BirdsNear == 0 || FMath::RandBool()) ? ESelvaFlockKind::Birds : ESelvaFlockKind::Fish;
		for (int32 Attempt = 0; Attempt < 6; ++Attempt)
		{
			const float Angle = FMath::FRandRange(0.f, 2.f * PI);
			const float Radius = FMath::Sqrt(FMath::FRandRange(FMath::Square(SpawnMinDistance), FMath::Square(SpawnMaxDistance)));
			FVector Ground;
			if (!TraceGround(Focus->Location + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Radius, Ground) || IsSeenByPlayer(Ground, SpawnMaxDistance + 2000.f, true, 2500.f))
			{
				continue;
			}
			float Surface = 0.f;
			const bool bWater = IsWaterAt(Ground, &Surface);
			if (Kind == ESelvaFlockKind::Fish && bWater && Surface - Ground.Z > 60.f)
			{
				if (ASelvaFlock::SpawnFlock(World, Kind, FVector(Ground.X, Ground.Y, Surface)))
				{
					UE_LOG(LogSelva, Log, TEXT("[Faune] banc de poissons posé à %.0f m"), Radius / 100.f);
					return 1;
				}
			}
			FVector Spot;
			// Clairière de préférence ; aux derniers essais, toute terre sèche (lisière, plage) fait l'affaire.
			if (Kind == ESelvaFlockKind::Birds && !bWater && (Attempt >= 4 || IsHabitatSpot(ESelvaHabitat::Clearing, Ground, Spot)))
			{
				if (ASelvaFlock::SpawnFlock(World, Kind, Ground))
				{
					UE_LOG(LogSelva, Log, TEXT("[Faune] vol d'oiseaux posé à %.0f m"), Radius / 100.f);
					return 1;
				}
			}
		}
		if (!bNeedAnimals)
		{
			return 0;
		}
	}

	// Une espèce tirée selon l'heure, le poids et les limites ; le point est ensuite cherché dans son milieu.
	TArray<TPair<ESelvaAnimalSpecies, float>> Candidates;
	float Total = 0.f;
	const FString Zone = GetMapZoneAt(Focus->Location);
	const bool bWetZone = Zone.Contains(TEXT("Marais")) || Zone.Contains(TEXT("inond")) || Zone.Contains(TEXT("Lagune"));
	for (int32 i = 0; i < SelvaAnimals::NumSpecies(); ++i)
	{
		const ESelvaAnimalSpecies Species = static_cast<ESelvaAnimalSpecies>(i);
		const FSelvaAnimalSpecies& Data = SelvaAnimals::GetSpecies(Species);
		if (!IsSpeciesAllowed(Species) || (Data.Activity == ESelvaActivity::Night && !bNight) || (Data.Activity == ESelvaActivity::Day && bNight)
			|| (Data.MaxAlive > 0 && CountAlive(const_cast<ESelvaAnimalSpecies*>(&Species)) >= Data.MaxAlive)
			|| (Data.MaxGroups > 0 && CountGroups(Species) >= Data.MaxGroups)
			|| Alive + Data.GroupMin > GetMaxAnimals())
		{
			continue;
		}
		float Weight = Data.SpawnWeight;
		if (bWetZone && (Data.Habitat == ESelvaHabitat::Water || Data.Habitat == ESelvaHabitat::Riverbank))
		{
			Weight *= 2.5f; // marais, forêt inondée, lagune
		}
		Candidates.Emplace(Species, Weight);
		Total += Weight;
	}
	if (Candidates.IsEmpty() || Total <= 0.f)
	{
		return 0;
	}
	// Pas de milieu pour l'espèce tirée par ici : on retire une autre espèce au hasard selon les poids (3 essais).
	// Avant le 13 déc., un pécari prenait toujours sa place (174 pécaris sur 363 animaux en 23 min) ; après, rien
	// ne venait près de la plage de départ (2 hardes en 3 min).
	for (int32 Pick = 0; Pick < 3 && !Candidates.IsEmpty() && Total > 0.f; ++Pick)
	{
		float Roll = FMath::FRandRange(0.f, Total);
		int32 Index = 0;
		for (; Index < Candidates.Num() - 1; ++Index)
		{
			Roll -= Candidates[Index].Value;
			if (Roll <= 0.f)
			{
				break;
			}
		}
		if (const int32 Made = TrySpawnSpecies(Candidates[Index].Key, Focus->Location, SpawnMinDistance, SpawnMaxDistance, true))
		{
			return Made;
		}
		Total -= Candidates[Index].Value;
		Candidates.RemoveAt(Index);
	}
	return 0;
}

int32 USelvaWildlifeSubsystem::DespawnPass()
{
	TArray<FVector> PlayerLocations;
	for (const FSelvaSurvivorInfo& S : GetSurvivors())
	{
		if (S.bPlayer && S.Pawn.IsValid())
		{
			PlayerLocations.Add(S.Location);
		}
	}
	if (PlayerLocations.IsEmpty())
	{
		return 0;
	}
	auto NearestPlayer = [&PlayerLocations](const FVector& At)
	{
		float Best = TNumericLimits<float>::Max();
		for (const FVector& P : PlayerLocations)
		{
			Best = FMath::Min(Best, FVector::Dist2D(P, At));
		}
		return Best;
	};
	int32 Removed = 0;
	TArray<AActor*> ToRemove;
	for (const TWeakObjectPtr<ASelvaAnimal>& Weak : Animals)
	{
		ASelvaAnimal* Animal = Weak.Get();
		if (!Animal || Animal->IsActorBeingDestroyed() || Animal->GetAttachParentActor())
		{
			continue;
		}
		const ESelvaAnimalState State = Animal->GetState();
		if (State == ESelvaAnimalState::Attack || State == ESelvaAnimalState::Stalk)
		{
			continue; // jamais en pleine poursuite
		}
		if (NearestPlayer(Animal->GetActorLocation()) > DespawnDistance && !IsSeenByPlayer(Animal->GetActorLocation(), DespawnDistance * 2.f))
		{
			ToRemove.Add(Animal);
		}
	}
	for (const TWeakObjectPtr<ASelvaFlock>& Weak : Flocks)
	{
		ASelvaFlock* Flock = Weak.Get();
		if (Flock && !Flock->IsActorBeingDestroyed() && NearestPlayer(Flock->GetCenter()) > DespawnDistance && !IsSeenByPlayer(Flock->GetCenter(), DespawnDistance * 2.f, true, 2500.f))
		{
			ToRemove.Add(Flock);
		}
	}
	for (AActor* Actor : ToRemove)
	{
		Actor->Destroy();
		++Removed;
	}
	if (Removed > 0)
	{
		UE_LOG(LogSelva, Verbose, TEXT("[Faune] %d animal(aux) ou groupe(s) retiré(s), loin et hors de vue"), Removed);
	}
	return Removed;
}

void USelvaWildlifeSubsystem::UpdateSignificance()
{
	TArray<FVector> PlayerLocations;
	for (const FSelvaSurvivorInfo& S : GetSurvivors())
	{
		if (S.Pawn.IsValid())
		{
			PlayerLocations.Add(S.Location); // compagnons compris : ils croisent aussi les animaux
		}
	}
	auto Level = [&PlayerLocations](const FVector& At)
	{
		float Best = TNumericLimits<float>::Max();
		for (const FVector& P : PlayerLocations)
		{
			Best = FMath::Min(Best, FVector::DistSquared(P, At));
		}
		return Best < FMath::Square(4000.f) ? 0 : (Best < FMath::Square(10000.f) ? 1 : 2);
	};
	for (const TWeakObjectPtr<ASelvaAnimal>& Weak : Animals)
	{
		if (ASelvaAnimal* Animal = Weak.Get())
		{
			Animal->SetSignificance(Animal->IsAggressiveNow() ? 0 : Level(Animal->GetActorLocation()));
		}
	}
	for (const TWeakObjectPtr<ASelvaFlock>& Weak : Flocks)
	{
		if (ASelvaFlock* Flock = Weak.Get())
		{
			Flock->SetSignificance(Level(Flock->GetCenter()));
		}
	}
}

// ---------------------------------------------------------------------------------------
// Commandes
// ---------------------------------------------------------------------------------------

void USelvaWildlifeSubsystem::LogStats(const APawn* Pawn) const
{
	int32 Alive[SelvaAnimals::NumSpecies()] = {};
	int32 Dead = 0;
	int32 Levels[3] = {};
	for (const TWeakObjectPtr<ASelvaAnimal>& Weak : Animals)
	{
		if (const ASelvaAnimal* Animal = Weak.Get())
		{
			if (Animal->IsDead())
			{
				++Dead;
			}
			else
			{
				++Alive[static_cast<int32>(Animal->GetSpecies())];
			}
			++Levels[FMath::Clamp(Animal->GetSignificance(), 0, 2)];
		}
	}
	FString Line;
	for (int32 i = 0; i < SelvaAnimals::NumSpecies(); ++i)
	{
		Line += FString::Printf(TEXT("%s %d  "), SelvaAnimals::GetSpecies(static_cast<ESelvaAnimalSpecies>(i)).Name, Alive[i]);
	}
	UE_LOG(LogSelva, Log, TEXT("[Faune] vivants : %s| carcasses %d"), *Line, Dead);
	int32 FlockAlive = 0;
	for (const TWeakObjectPtr<ASelvaFlock>& Weak : Flocks)
	{
		if (const ASelvaFlock* Flock = Weak.Get())
		{
			UE_LOG(LogSelva, Log, TEXT("[Faune] %s : %d / %d, à %.0f m"), *Flock->GetDisplayName(), Flock->GetNumAlive(), Flock->GetCount(),
				Pawn ? FVector::Dist(Flock->GetCenter(), Pawn->GetActorLocation()) / 100.f : 0.f);
			++FlockAlive;
		}
	}
	UE_LOG(LogSelva, Log, TEXT("[Faune] total %d / %d animaux (autour de chaque joueur : %d), vols et bancs %d / %d, densité %.2f, profil %s, apparitions %s, %s, venin en cours %d, détail près/moyen/loin %d/%d/%d"),
		CountAlive(), GetMaxAnimals(), GetRingTarget(), FlockAlive, GetMaxFlocks(), GetDensity(), IsLightProfile() ? TEXT("PC léger") : TEXT("normal"),
		IsSpawningEnabled() ? TEXT("oui") : TEXT("non"), IsNight() ? TEXT("nuit") : TEXT("jour"), Venoms.Num(), Levels[0], Levels[1], Levels[2]);
	if (Pawn)
	{
		const FString Zone = GetMapZoneAt(Pawn->GetActorLocation());
		UE_LOG(LogSelva, Log, TEXT("[Faune] ici : zone « %s », eau sous les pieds %s, eau à moins de 15 m %s"), Zone.IsEmpty() ? TEXT("aucune") : *Zone,
			IsWaterAt(Pawn->GetActorLocation() - FVector(0.f, 0.f, 90.f)) ? TEXT("oui") : TEXT("non"),
			IsNearWater(Pawn->GetActorLocation() - FVector(0.f, 0.f, 90.f), 1500.f) ? TEXT("oui") : TEXT("non"));
	}
}

bool USelvaWildlifeSubsystem::HandleDebugCommand(APawn* Pawn, const TArray<FString>& Parts)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	if (!Pawn || Parts.IsEmpty())
	{
		return false;
	}
	if (Parts[0] == TEXT("faunetest"))
	{
		RunFaunaTest(Pawn);
		return true;
	}
	if (Parts[0] != TEXT("faune"))
	{
		return false;
	}
	const FString Sub = Parts.Num() > 1 ? Parts[1].ToLower() : FString(TEXT("stats"));
	UWorld* World = GetWorld();
	if (Sub == TEXT("stats"))
	{
		LogStats(Pawn);
	}
	else if (Sub == TEXT("lisiere"))
	{
		// Relevé : 8 directions depuis le joueur, tous les 5 m jusqu'à 80 m : hauteur sur la mer, plage ou non,
		// plantes basses (sous-bois) à moins de 3 m, et les deux modèles les plus nombreux.
		for (int32 Dir = 0; Dir < 8; ++Dir)
		{
			const FVector Step = FRotator(0.f, Dir * 45.f, 0.f).Vector() * 500.f;
			FString Line = FString::Printf(TEXT("[Test] lisière %d° :"), Dir * 45);
			for (int32 k = 1; k <= 16; ++k)
			{
				FVector Ground;
				if (!TraceGround(Pawn->GetActorLocation() + Step * k, Ground))
				{
					Line += TEXT(" -");
					continue;
				}
				TMap<FString, int32> Names;
				int32 Under = CountUnderstory(Ground, 300.f, &Names);
				Names.ValueSort([](int32 A, int32 B) { return A > B; });
				FString Top;
				int32 Shown = 0;
				for (const TPair<FString, int32>& N : Names)
				{
					if (Shown++ < 2)
					{
						Top += FString::Printf(TEXT("%s%s×%d"), Top.IsEmpty() ? TEXT("") : TEXT("+"), *N.Key.Left(14), N.Value);
					}
				}
				Line += FString::Printf(TEXT(" | %dm z%+.0f %s%s %d %s"), k * 5, (Ground.Z - SeaLevel) / 100.f, IsOnBeach(Ground) ? TEXT("P") : TEXT("."),
					IsWaterAt(Ground) ? TEXT("E") : TEXT(""), Under, *Top);
			}
			UE_LOG(LogSelva, Log, TEXT("%s"), *Line);
		}
		// Puis 30 tirages comme une apparition de pécari : bord trouvé, distance, vu ou non, milieu accepté.
		FVector Feet;
		if (TraceGround(Pawn->GetActorLocation(), Feet))
		{
			int32 Found = 0, Seen = 0, Habitat = 0;
			for (int32 i = 0; i < 30; ++i)
			{
				const FVector P = Feet + FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector() * FMath::Sqrt(FMath::FRandRange(FMath::Square(SpawnMinDistance), FMath::Square(SpawnMaxDistance)));
				FVector Ground, Edge, Spot;
				if (!TraceGround(P, Ground) || !FindEdgeSpot(Ground, Feet, Edge))
				{
					continue;
				}
				++Found;
				const bool bSeen = IsSeenByPlayer(Edge, SpawnMaxDistance + 2000.f, true, 600.f);
				const bool bHabitat = IsHabitatSpot(ESelvaHabitat::ForestFloor, Edge, Spot);
				Seen += bSeen ? 1 : 0;
				Habitat += bHabitat ? 1 : 0;
				UE_LOG(LogSelva, Log, TEXT("[Test] lisière : bord à %.0f m (%.0f°), %s, milieu %s"), FVector::Dist2D(Edge, Feet) / 100.f,
					(Edge - Feet).Rotation().Yaw, bSeen ? TEXT("vu") : TEXT("hors vue"), bHabitat ? TEXT("ok") : TEXT("refusé"));
			}
			UE_LOG(LogSelva, Log, TEXT("[Test] lisière : %d bords sur 30 tirages, %d vus, %d milieux ok"), Found, Seen, Habitat);
		}
	}
	else if (Sub == TEXT("bakebranches"))
	{
		UE_LOG(LogSelva, Log, TEXT("[Faune] branches relevées pour %d arbre(s)"), ASelvaAnimal::BakeBranchTable(GetWorld()));
	}
	else if (Sub == TEXT("spawn") && Parts.Num() > 2)
	{
		// faune spawn <espèce|birds|fish> [nombre] : à l'endroit visé (50 m au plus).
		FVector Eye;
		FRotator View;
		Pawn->GetActorEyesViewPoint(Eye, View);
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaFaunaCursor), false, Pawn);
		FVector Spot = World->LineTraceSingleByChannel(Hit, Eye, Eye + View.Vector() * 5000.f, ECC_Visibility, Params) ? FVector(Hit.ImpactPoint) : Eye + View.Vector() * 5000.f;
		if (Parts.Num() > 4)
		{
			// 5e mot : distance imposée en mètres, droit devant à l'horizontale (les plantes arrêtent la visée).
			const FVector Flat = FVector(View.Vector().X, View.Vector().Y, 0.f).GetSafeNormal();
			Spot = Pawn->GetActorLocation() + Flat * FCString::Atof(*Parts[4]) * 100.f;
		}
		FVector Ground;
		if (TraceGround(Spot, Ground))
		{
			Spot = Ground;
		}
		const int32 Count = Parts.Num() > 3 ? FCString::Atoi(*Parts[3]) : 0;
		ESelvaAnimalSpecies Species;
		if (Parts[2].Equals(TEXT("birds"), ESearchCase::IgnoreCase) || Parts[2].Equals(TEXT("oiseaux"), ESearchCase::IgnoreCase)
			|| Parts[2].Equals(TEXT("fish"), ESearchCase::IgnoreCase) || Parts[2].Equals(TEXT("poissons"), ESearchCase::IgnoreCase))
		{
			const bool bFish = Parts[2].StartsWith(TEXT("f")) || Parts[2].StartsWith(TEXT("p"));
			float Surface = Spot.Z;
			IsWaterAt(Spot, &Surface);
			const ASelvaFlock* Flock = ASelvaFlock::SpawnFlock(World, bFish ? ESelvaFlockKind::Fish : ESelvaFlockKind::Birds, bFish ? FVector(Spot.X, Spot.Y, Surface) : Spot, Count);
			UE_LOG(LogSelva, Log, TEXT("[Faune] %s posé(s) à %.0f m"), Flock ? *Flock->GetDisplayName() : TEXT("rien"), FVector::Dist(Spot, Pawn->GetActorLocation()) / 100.f);
		}
		else if (SelvaAnimals::ParseSpecies(Parts[2], Species))
		{
			const int32 Spawned = ASelvaAnimal::SpawnHerd(World, Species, Spot, Count);
			UE_LOG(LogSelva, Log, TEXT("[Faune] %d %s posé(s) à %.0f m"), Spawned, SelvaAnimals::GetSpecies(Species).Name, FVector::Dist(Spot, Pawn->GetActorLocation()) / 100.f);
		}
		else
		{
			UE_LOG(LogSelva, Log, TEXT("[Faune] inconnu : %s (Capybara, Peccary, Deer, Tapir, Caiman, Jaguar, Monkey, Snake, birds, fish)"), *Parts[2]);
		}
	}
	else if (Sub == TEXT("max"))
	{
		MaxAnimalsOverride = Parts.Num() > 2 ? FMath::Max(0, FCString::Atoi(*Parts[2])) : 0;
		UE_LOG(LogSelva, Log, TEXT("[Faune] maximum : %d animaux"), GetMaxAnimals());
	}
	else if (Sub == TEXT("densite") || Sub == TEXT("density"))
	{
		CVarFaunaDensity->Set(Parts.Num() > 2 ? FCString::Atof(*Parts[2]) : 1.f, ECVF_SetByConsole);
		UE_LOG(LogSelva, Log, TEXT("[Faune] densité %.2f (%d animaux autour de chaque joueur)"), GetDensity(), GetRingTarget());
	}
	else if (Sub == TEXT("profil") || Sub == TEXT("profile"))
	{
		const bool bLight = Parts.Num() > 2 && (Parts[2].StartsWith(TEXT("l")) || Parts[2] == TEXT("1"));
		CVarFaunaProfile->Set(bLight ? 1 : 0, ECVF_SetByConsole);
		UE_LOG(LogSelva, Log, TEXT("[Faune] profil %s : %d animaux, %d vols ou bancs"), bLight ? TEXT("PC léger") : TEXT("normal"), GetMaxAnimals(), GetMaxFlocks());
	}
	else if (Sub == TEXT("on") || Sub == TEXT("off"))
	{
		SetSpawningEnabled(Sub == TEXT("on"));
		UE_LOG(LogSelva, Log, TEXT("[Faune] apparitions %s"), IsSpawningEnabled() ? TEXT("actives") : TEXT("coupées"));
	}
	else if (Sub == TEXT("clear"))
	{
		int32 Removed = 0;
		for (TActorIterator<ASelvaAnimal> It(World); It; ++It)
		{
			It->Destroy();
			++Removed;
		}
		for (TActorIterator<ASelvaFlock> It(World); It; ++It)
		{
			It->Destroy();
			++Removed;
		}
		UE_LOG(LogSelva, Log, TEXT("[Faune] %d animal(aux) et groupe(s) retirés"), Removed);
	}
	else if (Sub == TEXT("pass"))
	{
		const int32 Spawned = SpawnPass();
		const int32 Removed = DespawnPass();
		UE_LOG(LogSelva, Log, TEXT("[Faune] passage : %d posé(s), %d retiré(s)"), Spawned, Removed);
	}
	else if (Sub == TEXT("nuit") || Sub == TEXT("jour") || Sub == TEXT("auto"))
	{
		ForcedNight = Sub == TEXT("nuit") ? 1 : (Sub == TEXT("jour") ? 0 : -1);
		UE_LOG(LogSelva, Log, TEXT("[Faune] heure vue par les animaux : %s"), ForcedNight < 0 ? TEXT("horloge") : (ForcedNight ? TEXT("nuit forcée") : TEXT("jour forcé")));
	}
	else if (Sub == TEXT("netsetup"))
	{
		// Test réseau (hôte) : animaux calmes et deux groupes posés autour de ce joueur, positions au journal.
		for (TActorIterator<ASelvaAnimal> It(World); It; ++It)
		{
			It->Destroy();
		}
		for (TActorIterator<ASelvaFlock> It(World); It; ++It)
		{
			It->Destroy();
		}
		SetSpawningEnabled(false);
		const FRotator Yaw(0.f, Pawn->GetActorRotation().Yaw, 0.f);
		struct FSetup { ESelvaAnimalSpecies Species; float Forward; float Side; ESelvaAnimalState State; };
		const FSetup Setups[] = {
			{ ESelvaAnimalSpecies::Capybara, 1500.f, 0.f, ESelvaAnimalState::Rest },
			{ ESelvaAnimalSpecies::Tapir, 1500.f, 600.f, ESelvaAnimalState::Wander },
			{ ESelvaAnimalSpecies::Caiman, 1500.f, -600.f, ESelvaAnimalState::Ambush },
			{ ESelvaAnimalSpecies::Peccary, 2200.f, 300.f, ESelvaAnimalState::Rest },
		};
		for (const FSetup& Setup : Setups)
		{
			FVector Ground;
			const FVector Spot = Pawn->GetActorLocation() + Yaw.RotateVector(FVector(Setup.Forward, Setup.Side, 0.f));
			if (ASelvaAnimal* Animal = ASelvaAnimal::SpawnAnimal(World, Setup.Species, TraceGround(Spot, Ground) ? Ground : Spot, Yaw.Yaw))
			{
				Animal->bTestCalm = true;
				Animal->ForceStateForTest(Setup.State, nullptr);
			}
		}
		FVector Ground;
		ASelvaFlock::SpawnFlock(World, ESelvaFlockKind::Birds, TraceGround(Pawn->GetActorLocation() + Yaw.Vector() * 3000.f, Ground) ? Ground : Pawn->GetActorLocation(), 8);
		ASelvaFlock::SpawnFlock(World, ESelvaFlockKind::Fish, Pawn->GetActorLocation() + Yaw.RotateVector(FVector(2500.f, -1500.f, -50.f)), 10);
		UE_LOG(LogSelva, Log, TEXT("[FauneNet] hôte : 4 animaux calmes et 2 groupes posés autour de %s"), *Pawn->GetName());
	}
	else if (Sub == TEXT("netreport"))
	{
		// Test réseau : ce que l'hôte voit (comparé au journal de l'invité par le script).
		for (TActorIterator<ASelvaAnimal> It(World); It; ++It)
		{
			UE_LOG(LogSelva, Log, TEXT("[FauneNet] hote animal %d %d %.0f %.0f %.0f mort %d"), static_cast<int32>(It->GetSpecies()), static_cast<int32>(It->GetState()),
				It->GetActorLocation().X, It->GetActorLocation().Y, It->GetActorLocation().Z, It->IsDead() ? 1 : 0);
		}
		for (TActorIterator<ASelvaFlock> It(World); It; ++It)
		{
			const FVector M = It->GetMemberLocation(0, 1000.0);
			UE_LOG(LogSelva, Log, TEXT("[FauneNet] hote groupe %d vivants %d membre0 %.0f %.0f %.0f"), static_cast<int32>(It->GetKind()), It->GetNumAlive(), M.X, M.Y, M.Z);
		}
		LogStats(Pawn);
	}
	else if (Sub == TEXT("netkill"))
	{
		// Test réseau : le tapir est abattu par ce joueur, à 2 m devant lui (dépeçage par l'invité).
		for (TActorIterator<ASelvaAnimal> It(World); It; ++It)
		{
			if (It->GetSpecies() == ESelvaAnimalSpecies::Tapir && !It->IsDead())
			{
				It->SetActorLocation(Pawn->GetActorLocation() + FRotator(0.f, Pawn->GetActorRotation().Yaw, 0.f).Vector() * 200.f, false, nullptr, ETeleportType::TeleportPhysics);
				UGameplayStatics::ApplyDamage(*It, 5000.f, Pawn->GetController(), Pawn, UDamageType::StaticClass());
				UE_LOG(LogSelva, Log, TEXT("[FauneNet] hote : tapir abattu par %s (mort %s)"), *Pawn->GetName(), It->IsDead() ? TEXT("oui") : TEXT("non"));
				break;
			}
		}
	}
	else if (Sub == TEXT("netbudget"))
	{
		// Test réseau : les deux joueurs comptent dans le budget, chacun a ses animaux autour de lui.
		InvalidateSurvivors();
		int32 Players = 0;
		for (const FSelvaSurvivorInfo& S : GetSurvivors())
		{
			Players += S.bPlayer ? 1 : 0;
		}
		const float OldMin = SpawnMinDistance, OldMax = SpawnMaxDistance;
		SpawnMinDistance = 2500.f;
		SpawnMaxDistance = 5000.f;
		MaxAnimalsOverride = 30;
		for (int32 i = 0; i < 40; ++i)
		{
			SpawnPass();
		}
		FString Near;
		for (const FSelvaSurvivorInfo& S : GetSurvivors())
		{
			if (S.bPlayer && S.Pawn.IsValid())
			{
				Near += FString::Printf(TEXT(" %s:%d"), *S.Pawn->GetName(), CountAliveNear(S.Location, SpawnMaxDistance + 500.f));
			}
		}
		UE_LOG(LogSelva, Log, TEXT("[FauneNet] hote budget : %d joueurs vus, %d animaux / %d, autour :%s"), Players, CountAlive(), GetMaxAnimals(), *Near);
		SpawnMinDistance = OldMin;
		SpawnMaxDistance = OldMax;
		MaxAnimalsOverride = 0;
	}
	else if (Sub == TEXT("eau"))
	{
		// faune eau [rayon cm] : mare de test aux pieds (0 : retire).
		const float Radius = Parts.Num() > 2 ? FCString::Atof(*Parts[2]) : 600.f;
		if (Radius <= 0.f)
		{
			ClearTestWater();
		}
		else
		{
			FVector Ground;
			const FVector Feet = TraceGround(Pawn->GetActorLocation(), Ground) ? Ground : Pawn->GetActorLocation();
			AddTestWater(Feet, Radius, Feet.Z + 20.f);
		}
		UE_LOG(LogSelva, Log, TEXT("[Faune] mares de test : %d"), TestWater.Num());
	}
	else
	{
		UE_LOG(LogSelva, Log, TEXT("[Faune] faune [stats | spawn <espèce|birds|fish> [n] | max N | densite X | profil normal|leger | on | off | clear | pass | nuit | jour | auto | eau [rayon]] ; faunetest ; faunedebug (local)"));
	}
	return true;
#endif
}

// ---------------------------------------------------------------------------------------
// Test « Selva faunetest » (serveur, synchrone, sans écran)
// ---------------------------------------------------------------------------------------

void USelvaWildlifeSubsystem::RunFaunaTest(APawn* Pawn)
{
#if !UE_BUILD_SHIPPING
	UWorld* World = GetWorld();
	int32 Passed = 0, Failed = 0;
	auto Check = [&Passed, &Failed](bool bOk, const FString& What)
	{
		(bOk ? Passed : Failed)++;
		UE_LOG(LogSelva, Log, TEXT("[Test] %s %s"), bOk ? TEXT("OK    ") : TEXT("ÉCHEC "), *What);
	};
	USelvaInventoryComponent* Inventory = Pawn->FindComponentByClass<USelvaInventoryComponent>();
	USelvaSurvivalComponent* Survival = Pawn->FindComponentByClass<USelvaSurvivalComponent>();
	USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(World);

	// Monde propre : plus d'animaux, pas d'apparitions, seul le joueur testé compte (pas les compagnons).
	for (TActorIterator<ASelvaAnimal> It(World); It; ++It)
	{
		It->Destroy();
	}
	for (TActorIterator<ASelvaFlock> It(World); It; ++It)
	{
		It->Destroy();
	}
	const bool bWasEnabled = bSpawningEnabled;
	const bool bWasEnabledForMap = IsSpawningEnabled();
	bSpawningEnabled = false;
	TestOnlyPawn = Pawn;
	InvalidateSurvivors();
	if (Survival)
	{
		Survival->Heal(100.f);
	}

	const FRotator ViewYaw(0.f, Pawn->GetControlRotation().Yaw, 0.f);
	const FVector Forward = ViewYaw.Vector();
	const FVector Right = FRotationMatrix(ViewYaw).GetUnitAxis(EAxis::Y);
	// Sol proche du joueur : on cherche depuis 3 m au-dessus de ses pieds, pas depuis 60 m (sur L_Ile, le cirque, les falaises
	// et les houppiers renvoyaient le haut de la paroi ou la canopée, et les bêtes du test apparaissaient hors de portée).
	auto GroundNear = [World, Pawn](const FVector& Point, FVector& OutGround)
	{
		FHitResult GroundHit;
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaFaunaTestGround), false, Pawn);
		const float RefZ = Pawn->GetActorLocation().Z;
		// Par canal (comme les bêtes) : seuls les obstacles bloquants comptent, pas les volumes d'eau ou de déclenchement.
		if (World->LineTraceSingleByChannel(GroundHit, FVector(Point.X, Point.Y, RefZ + 300.f), FVector(Point.X, Point.Y, RefZ - 3000.f), ECC_WorldStatic, Params))
		{
			OutGround = GroundHit.ImpactPoint;
			return true;
		}
		return false;
	};
	auto GroundAt = [Pawn, Forward, Right, &GroundNear](float Distance, float Side = 0.f)
	{
		FVector Spot = Pawn->GetActorLocation() + Forward * Distance + Right * Side;
		FVector Ground;
		return GroundNear(Spot, Ground) ? Ground : Spot - FVector(0.f, 0.f, 90.f);
	};
	TArray<AActor*> Made;
	auto Spawn = [&](ESelvaAnimalSpecies Species, float Distance, float Side = 0.f, bool bFacePlayer = false)
	{
		const FVector Spot = GroundAt(Distance, Side);
		const float Yaw = bFacePlayer ? (Pawn->GetActorLocation() - Spot).Rotation().Yaw : ViewYaw.Yaw;
		ASelvaAnimal* Animal = ASelvaAnimal::SpawnAnimal(World, Species, Spot, Yaw);
		if (Animal)
		{
			Made.Add(Animal);
		}
		return Animal;
	};
	auto Hit = [Pawn](AActor* Target, float Damage)
	{
		const FVector Dir = (Target->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal();
		const FHitResult HitResult(Target, nullptr, Target->GetActorLocation(), -Dir);
		UGameplayStatics::ApplyPointDamage(Target, Damage, Dir, HitResult, Pawn->GetController(), Pawn, UDamageType::StaticClass());
	};
	auto ClearMade = [&Made]()
	{
		for (AActor* Actor : Made)
		{
			if (IsValid(Actor))
			{
				Actor->Destroy();
			}
		}
		Made.Reset();
	};
	auto HealPawn = [Survival]()
	{
		if (Survival)
		{
			Survival->Heal(1000.f);
		}
	};

	// 1. Fiches des espèces.
	for (int32 i = 0; i < SelvaAnimals::NumSpecies(); ++i)
	{
		const FSelvaAnimalSpecies& D = SelvaAnimals::GetSpecies(static_cast<ESelvaAnimalSpecies>(i));
		Check(D.MaxHealth > 0.f && D.RunSpeed > D.WalkSpeed && D.SightRange > 0.f && D.HearingRange > 0.f && D.GroupMin >= 1 && D.GroupMax >= D.GroupMin
			&& D.Meat + D.Hides > 0, FString::Printf(TEXT("fiche %s : %.0f PV, %.1f m/s, vue %.0f m, groupe %d-%d"), D.Name, D.MaxHealth, D.RunSpeed / 100.f, D.SightRange / 100.f, D.GroupMin, D.GroupMax));
	}
	{
		using S = ESelvaAnimalSpecies;
		const FSelvaAnimalSpecies& Jag = SelvaAnimals::GetSpecies(S::Jaguar);
		const FSelvaAnimalSpecies& Cai = SelvaAnimals::GetSpecies(S::Caiman);
		const FSelvaAnimalSpecies& Sna = SelvaAnimals::GetSpecies(S::Snake);
		const FSelvaAnimalSpecies& Mon = SelvaAnimals::GetSpecies(S::Monkey);
		const FSelvaAnimalSpecies& Pec = SelvaAnimals::GetSpecies(S::Peccary);
		const FSelvaAnimalSpecies& Cap = SelvaAnimals::GetSpecies(S::Capybara);
		Check(Jag.Temperament == ESelvaTemperament::Stalker && Jag.Activity == ESelvaActivity::Night && Jag.FireFear >= 0.5f
			&& Cai.Temperament == ESelvaTemperament::Ambusher && Cai.StrikeRange > 0.f && Cai.Habitat == ESelvaHabitat::Water
			&& Sna.VenomDamage > 0.f && Sna.VenomSeconds > 0 && Mon.CanopyHeight > 0.f && Mon.AlarmCallRadius > 0.f
			&& Pec.Temperament == ESelvaTemperament::Defensive && Pec.GroupMin >= 2 && Pec.GroupMax <= 5 && Pec.MaxGroups > 0
			&& Cap.Habitat == ESelvaHabitat::Riverbank && Cap.Temperament == ESelvaTemperament::Skittish,
			TEXT("tempéraments, heures, milieux, venin, canopée, hardes conformes"));
	}

	// Dans une grotte, pas de faune : seules les vérifications de la grotte suivent.
	const bool bCaveMap = IsCaveMap(World->GetMapName());
	if (!bCaveMap)
	{
	// 2. Bruits : fuite ou alerte selon la distance ; l'embusqué ne bouge pas ; passage par SelvaAI::ReportNoise.
	{
		ASelvaAnimal* Capy = Spawn(ESelvaAnimalSpecies::Capybara, 1000.f);
		ASelvaAnimal* Deer = Spawn(ESelvaAnimalSpecies::Deer, 2000.f, 600.f);
		ASelvaAnimal* Snake = Spawn(ESelvaAnimalSpecies::Snake, 500.f, -400.f);
		if (Capy && Deer && Snake)
		{
			OnNoise(Pawn, Pawn->GetActorLocation(), 1.f, 2500.f); // un arbre abattu (25 m)
			Check(Capy->GetState() == ESelvaAnimalState::Flee, FString::Printf(TEXT("arbre abattu, capybara à 10 m : fuit (%s)"), SelvaAnimals::GetStateName(Capy->GetState())));
			Check(Deer->GetState() == ESelvaAnimalState::Alert, FString::Printf(TEXT("arbre abattu, daguet à 21 m : en alerte (%s)"), SelvaAnimals::GetStateName(Deer->GetState())));
			Check(Snake->GetState() == ESelvaAnimalState::Ambush, TEXT("serpent : reste embusqué malgré le bruit"));
		}
		ClearMade();
		ASelvaAnimal* FarDeer = Spawn(ESelvaAnimalSpecies::Deer, 3000.f);
		ASelvaAnimal* Capy2 = Spawn(ESelvaAnimalSpecies::Capybara, 1100.f, -500.f);
		if (FarDeer && Capy2)
		{
			OnNoise(Pawn, Pawn->GetActorLocation(), 1.f, 7000.f); // coup de feu (70 m)
			Check(FarDeer->GetState() == ESelvaAnimalState::Flee, TEXT("coup de feu, daguet à 30 m : fuit"));
			ClearMade();
		}
		ASelvaAnimal* Capy3 = Spawn(ESelvaAnimalSpecies::Capybara, 1100.f);
		if (Capy3)
		{
			SelvaAI::ReportNoise(Pawn, Pawn->GetActorLocation(), 1.f, TAG_SelvaNoise_Impact, 2500.f);
			Check(Capy3->GetState() == ESelvaAnimalState::Flee, TEXT("bruit de jeu (SelvaAI::ReportNoise) entendu par la faune"));
		}
		ClearMade();
	}

	// 3. Groupe : chef et suiveurs, l'alerte gagne toute la troupe (même un suiveur écarté de 40 m).
	{
		TArray<ASelvaAnimal*> Herd;
		ASelvaAnimal::SpawnHerd(World, ESelvaAnimalSpecies::Capybara, GroundAt(2500.f), 4, &Herd);
		Made.Append(Herd);
		const bool bHerdOk = Herd.Num() == 4 && Herd[0]->GetHerdId() != 0 && Herd[1]->GetHerdId() == Herd[0]->GetHerdId() && Herd[3]->GetLeader() == Herd[0];
		Check(bHerdOk, FString::Printf(TEXT("troupe de capybaras : %d bêtes, un chef et ses suiveurs"), Herd.Num()));
		if (bHerdOk)
		{
			Herd[3]->SetActorLocation(Herd[0]->GetActorLocation() + Right * 4000.f + FVector(0.f, 0.f, 50.f));
			Herd[0]->ServerAlarm(Pawn, false);
			bool bAll = true;
			for (ASelvaAnimal* A : Herd)
			{
				bAll &= A->GetState() == ESelvaAnimalState::Flee;
			}
			Check(bAll, TEXT("le chef alerté : toute la troupe fuit, suiveur écarté compris"));
		}
		ClearMade();
	}

	// 4. Pécaris : harde calme à 15 m, un blessé et toute la harde charge ; trop près, elle charge aussi.
	{
		TArray<ASelvaAnimal*> Herd;
		ASelvaAnimal::SpawnHerd(World, ESelvaAnimalSpecies::Peccary, GroundAt(1500.f), 5, &Herd);
		Made.Append(Herd);
		if (Herd.Num() == 5)
		{
			InvalidateSurvivors();
			Herd[0]->ServerThinkNow();
			Check(Herd[0]->GetState() == ESelvaAnimalState::Wander, FString::Printf(TEXT("harde de pécaris à 15 m d'un joueur immobile : calme (%s)"), SelvaAnimals::GetStateName(Herd[0]->GetState())));
			Hit(Herd[2], 10.f);
			bool bAll = true;
			for (ASelvaAnimal* A : Herd)
			{
				bAll &= A->GetState() == ESelvaAnimalState::Attack && A->GetThreat() == Pawn;
			}
			Check(bAll, TEXT("un pécari blessé : les 5 chargent le joueur"));
		}
		ClearMade();
		TArray<ASelvaAnimal*> Close;
		ASelvaAnimal::SpawnHerd(World, ESelvaAnimalSpecies::Peccary, GroundAt(330.f), 4, &Close);
		Made.Append(Close);
		if (Close.Num() > 0)
		{
			Close[0]->SetActorLocation(GroundAt(330.f) + FVector(0.f, 0.f, 40.f));
			InvalidateSurvivors();
			Close[0]->ServerThinkNow();
			int32 Charging = 0;
			for (ASelvaAnimal* A : Close)
			{
				Charging += A->GetState() == ESelvaAnimalState::Attack ? 1 : 0;
			}
			Check(Charging == Close.Num(), FString::Printf(TEXT("joueur à 3 m de la harde : %d / %d chargent"), Charging, Close.Num()));
		}
		ClearMade();
		HealPawn();
	}

	// 5. Caïman : embuscade seulement au bord de l'eau, détente, morsure, retour à l'eau.
	{
		const FVector Spot = GroundAt(300.f);
		AddTestWater(Spot + Forward * 250.f, 400.f, Spot.Z + 30.f);
		ASelvaAnimal* Caiman = Spawn(ESelvaAnimalSpecies::Caiman, 300.f, 0.f, true);
		if (Caiman)
		{
			InvalidateSurvivors();
			Check(Caiman->GetState() == ESelvaAnimalState::Ambush && IsNearWater(Spot, 600.f), TEXT("caïman au bord de l'eau : embusqué"));
			Caiman->ServerThinkNow();
			Check(Caiman->GetState() == ESelvaAnimalState::Attack && Caiman->GetThreat() == Pawn, TEXT("joueur à 3 m d'un caïman près de l'eau : détente"));
			const float Before = Survival ? Survival->GetHealth() : 0.f;
			Caiman->SetActorLocation(Pawn->GetActorLocation() + Forward * 120.f);
			Caiman->ServerThinkNow();
			Check(Survival && Survival->GetHealth() < Before && Caiman->GetState() == ESelvaAnimalState::ReturnHome,
				FString::Printf(TEXT("morsure du caïman (vie %.0f -> %.0f), puis retour à l'eau"), Before, Survival ? Survival->GetHealth() : 0.f));
		}
		ClearMade();
		ClearTestWater();
		HealPawn();
		// Un point sec à 3-4 m du joueur (sur l'île, le joueur peut être sur la plage).
		bool bDry = false;
		float DryDistance = 300.f, DrySide = 300.f;
		for (const FVector2D Try : { FVector2D(300.f, 300.f), FVector2D(300.f, -300.f), FVector2D(-300.f, 300.f), FVector2D(-300.f, -300.f), FVector2D(0.f, 400.f), FVector2D(0.f, -400.f) })
		{
			if (!IsNearWater(GroundAt(Try.X, Try.Y), 600.f))
			{
				bDry = true;
				DryDistance = Try.X;
				DrySide = Try.Y;
				break;
			}
		}
		if (!bDry)
		{
			UE_LOG(LogSelva, Log, TEXT("[Test] (caïman loin de l'eau : pas de point sec autour du joueur, vérification sautée)"));
		}
		ASelvaAnimal* DryCaiman = bDry ? Spawn(ESelvaAnimalSpecies::Caiman, DryDistance, DrySide, true) : nullptr;
		if (DryCaiman)
		{
			InvalidateSurvivors();
			DryCaiman->ServerThinkNow();
			Check(DryCaiman->GetState() == ESelvaAnimalState::Ambush, FString::Printf(TEXT("caïman loin de l'eau : pas d'embuscade à 4 m (%s)"), SelvaAnimals::GetStateName(DryCaiman->GetState())));
		}
		ClearMade();
	}

	// 6. Jaguar : rien le jour ; la nuit il suit ; il attaque de dos un joueur seul ; il fuit le feu et les blessures.
	{
		ForcedNight = 0;
		ASelvaAnimal* DayJaguar = Spawn(ESelvaAnimalSpecies::Jaguar, 1000.f, 0.f, true);
		if (DayJaguar)
		{
			InvalidateSurvivors();
			DayJaguar->ServerThinkNow();
			DayJaguar->ServerThinkNow();
			Check(DayJaguar->GetState() != ESelvaAnimalState::Stalk && DayJaguar->GetState() != ESelvaAnimalState::Attack,
				FString::Printf(TEXT("jaguar de jour à 10 m : ne chasse pas (%s)"), SelvaAnimals::GetStateName(DayJaguar->GetState())));
		}
		ClearMade();
		ForcedNight = 1;
		ASelvaAnimal* Jaguar = Spawn(ESelvaAnimalSpecies::Jaguar, 2000.f, 0.f, true);
		if (Jaguar)
		{
			InvalidateSurvivors();
			Jaguar->ServerThinkNow();
			Check(Jaguar->GetState() == ESelvaAnimalState::Stalk && Jaguar->GetThreat() == Pawn, FString::Printf(TEXT("jaguar de nuit à 20 m : suit le joueur (%s)"), SelvaAnimals::GetStateName(Jaguar->GetState())));
			// Le joueur regarde le jaguar : il se fige ; dos tourné : il bondit.
			Jaguar->SetStateTimeForTest(10.f);
			Jaguar->SetActorLocation(GroundAt(1000.f) + FVector(0.f, 0.f, 50.f));
			Jaguar->ServerThinkNow();
			Check(Jaguar->GetState() == ESelvaAnimalState::Stalk, TEXT("jaguar regardé en face à 10 m : n'attaque pas"));
			Jaguar->SetActorLocation(Pawn->GetActorLocation() - Forward * 1000.f);
			Jaguar->SetStateTimeForTest(10.f);
			Jaguar->ServerThinkNow();
			Check(Jaguar->GetState() == ESelvaAnimalState::Attack, FString::Printf(TEXT("jaguar dans le dos d'un joueur seul : attaque (%s)"), SelvaAnimals::GetStateName(Jaguar->GetState())));
			if (Lights)
			{
				Lights->AddTestFire(Pawn->GetActorLocation(), 450.f);
				Jaguar->ServerThinkNow();
				Check(Jaguar->GetState() == ESelvaAnimalState::Flee, FString::Printf(TEXT("feu de camp près du joueur : le jaguar fuit (%s)"), SelvaAnimals::GetStateName(Jaguar->GetState())));
				Lights->ClearTestFires();
			}
		}
		ASelvaAnimal* Hurt = Spawn(ESelvaAnimalSpecies::Jaguar, 1500.f, 800.f, true);
		if (Hurt)
		{
			Hurt->ForceStateForTest(ESelvaAnimalState::Stalk, Pawn);
			Hit(Hurt, Hurt->GetSpeciesData().MaxHealth * 0.7f);
			Check(Hurt->GetState() == ESelvaAnimalState::Flee, FString::Printf(TEXT("jaguar gravement blessé : s'enfuit (%s)"), SelvaAnimals::GetStateName(Hurt->GetState())));
		}
		ASelvaAnimal* Brave = Spawn(ESelvaAnimalSpecies::Jaguar, 1500.f, -800.f, true);
		if (Brave)
		{
			Hit(Brave, 20.f);
			Check(Brave->GetState() == ESelvaAnimalState::Attack, TEXT("jaguar légèrement blessé : se retourne contre l'agresseur"));
		}
		ForcedNight = -1;
		ClearMade();
		HealPawn();
	}

	// 7. Serpent : mord quand on passe tout près (venin), pas à 5 m, pas près d'un feu de camp.
	{
		ASelvaAnimal* Snake = Spawn(ESelvaAnimalSpecies::Snake, 120.f, 0.f, true);
		if (Snake)
		{
			InvalidateSurvivors();
			const float Before = Survival ? Survival->GetHealth() : 0.f;
			Snake->ServerThinkNow();
			Check(Survival && Survival->GetHealth() < Before && HasVenom(Pawn), FString::Printf(TEXT("fer-de-lance à 1,2 m : mord (vie %.0f -> %.0f), venin"), Before, Survival ? Survival->GetHealth() : 0.f));
		}
		ClearVenom();
		ClearMade();
		HealPawn();
		ASelvaAnimal* FarSnake = Spawn(ESelvaAnimalSpecies::Snake, 500.f, 0.f, true);
		if (FarSnake)
		{
			const float Before = Survival ? Survival->GetHealth() : 0.f;
			FarSnake->ServerThinkNow();
			Check(Survival && FMath::IsNearlyEqual(Survival->GetHealth(), Before), TEXT("fer-de-lance à 5 m : ne mord pas"));
		}
		ClearMade();
		if (Lights)
		{
			Lights->AddTestFire(Pawn->GetActorLocation(), 450.f);
			ASelvaAnimal* FireSnake = Spawn(ESelvaAnimalSpecies::Snake, 120.f, 0.f, true);
			if (FireSnake)
			{
				const float Before = Survival ? Survival->GetHealth() : 0.f;
				FireSnake->ServerThinkNow();
				Check(Survival && FMath::IsNearlyEqual(Survival->GetHealth(), Before), TEXT("joueur près d'un feu de camp : le serpent ne mord pas"));
			}
			Lights->ClearTestFires();
			ClearMade();
		}
		HealPawn();
	}

	// 8. Singes : dans la canopée ; leur cri d'alarme met en alerte un capybara voisin.
	{
		ForcedNight = 0;
		TArray<ASelvaAnimal*> Troop;
		ASelvaAnimal::SpawnHerd(World, ESelvaAnimalSpecies::Monkey, GroundAt(3000.f), 5, &Troop);
		Made.Append(Troop);
		ASelvaAnimal* Capy = Spawn(ESelvaAnimalSpecies::Capybara, 3500.f, 1200.f);
		if (Troop.Num() > 0 && Capy)
		{
			ASelvaAnimal* Chief = Troop[0];
			FVector Ground;
			const float Height = GroundNear(Chief->GetActorLocation(), Ground) ? Chief->GetActorLocation().Z - Ground.Z : 0.f;
			// Dans la cime d'un vrai arbre s'il y en a un à 30 m ; sinon au sol (plus de singes flottant dans le vide).
			FVector Crown;
			const bool bTreeNear = ASelvaAnimal::FindTreeCrown(World, GroundAt(3000.f), 3000.f, Crown);
			Check(bTreeNear ? Chief->GetCharacterMovement()->MovementMode == MOVE_Flying && Height > 500.f
					: Chief->GetCharacterMovement()->MovementMode != MOVE_Flying && Height < 300.f,
				FString::Printf(TEXT("singes %s (%.0f m au-dessus du sol)"), bTreeNear ? TEXT("dans un arbre") : TEXT("au sol, pas d'arbre"), Height / 100.f));
			Chief->ResetAttackCooldownForTest();
			Chief->ServerAlarm(Pawn, false);
			bool bAllFlee = true;
			for (ASelvaAnimal* M : Troop)
			{
				bAllFlee &= M->GetState() == ESelvaAnimalState::Flee;
			}
			Check(bAllFlee, TEXT("singe alerté : toute la troupe s'éloigne"));
			Check(Capy->GetState() == ESelvaAnimalState::Alert, FString::Printf(TEXT("cri d'alarme des singes : le capybara voisin se méfie (%s)"), SelvaAnimals::GetStateName(Capy->GetState())));
		}
		ForcedNight = -1;
		ClearMade();
	}

	// 9. Tapir : fuit quand on le blesse ; acculé, il charge.
	{
		ASelvaAnimal* Tapir = Spawn(ESelvaAnimalSpecies::Tapir, 450.f, 0.f, true);
		if (Tapir)
		{
			Hit(Tapir, 20.f);
			Check(Tapir->GetState() == ESelvaAnimalState::Flee, TEXT("tapir blessé : fuit"));
			Tapir->SetActorLocation(Pawn->GetActorLocation() + Forward * 200.f);
			Tapir->SetStateTimeForTest(2.f);
			Tapir->ServerThinkNow();
			Check(Tapir->GetState() == ESelvaAnimalState::Attack, TEXT("tapir blessé et acculé : charge"));
		}
		ClearMade();
		HealPawn();
	}

	// 10. Mort, carcasse endormie pour le réseau, dépeçage et butin.
	if (Inventory)
	{
		const bool bHadKnife = Inventory->CountOf(SelvaItems::Ids::Knife) > 0;
		if (!bHadKnife)
		{
			Inventory->AddItem(SelvaItems::Ids::Knife, 1);
		}
		for (const ESelvaAnimalSpecies Species : { ESelvaAnimalSpecies::Jaguar, ESelvaAnimalSpecies::Snake, ESelvaAnimalSpecies::Tapir })
		{
			ASelvaAnimal* Animal = Spawn(Species, 200.f, 0.f, true);
			if (!Animal)
			{
				continue;
			}
			Hit(Animal, 5000.f);
			const FSelvaAnimalSpecies& D = Animal->GetSpeciesData();
			const int32 Meat = Inventory->CountOf(SelvaItems::Ids::RawMeat), Bones = Inventory->CountOf(SelvaItems::Ids::Bone), Hides = Inventory->CountOf(SelvaItems::Ids::Hide);
			bool bOk = false;
			const FString Message = Animal->ServerSkin(Pawn, bOk);
			Check(Animal->IsDead() && bOk && Inventory->CountOf(SelvaItems::Ids::RawMeat) + 0 >= Meat && Inventory->CountOf(SelvaItems::Ids::Hide) >= Hides
				&& (Inventory->CountOf(SelvaItems::Ids::RawMeat) - Meat) + (Inventory->CountOf(SelvaItems::Ids::Bone) - Bones) + (Inventory->CountOf(SelvaItems::Ids::Hide) - Hides) > 0,
				FString::Printf(TEXT("%s abattu et dépecé : %s (butin %d, %d, %d)"), D.Name, *Message, D.Meat, D.Bones, D.Hides));
		}
		if (!bHadKnife)
		{
			Inventory->RemoveItem(SelvaItems::Ids::Knife, 1);
		}
		ASelvaAnimal* Carcass = Spawn(ESelvaAnimalSpecies::Capybara, 400.f, 300.f);
		if (Carcass)
		{
			Hit(Carcass, 5000.f);
			Carcass->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			Carcass->ServerSettleCarcass();
			const bool bDormant = Carcass->NetDormancy == DORM_DormantAll;
			Carcass->WakeReplication();
			Check(bDormant && Carcass->NetDormancy == DORM_Awake, TEXT("carcasse posée : endormie pour le réseau, réveillée si on la déplace"));
		}
		ClearMade();
	}

	// 11. Réseau : animaux et groupes répliqués, état court, portée et fréquence raisonnables.
	{
		const ASelvaAnimal* Cdo = GetDefault<ASelvaAnimal>();
		const FProperty* StateProp = FindFProperty<FProperty>(ASelvaAnimal::StaticClass(), TEXT("State"));
		const FProperty* SpeciesProp = FindFProperty<FProperty>(ASelvaAnimal::StaticClass(), TEXT("Species"));
		Check(Cdo->GetIsReplicated() && StateProp && StateProp->HasAnyPropertyFlags(CPF_Net) && SpeciesProp && SpeciesProp->HasAnyPropertyFlags(CPF_Net)
			&& Cdo->GetNetCullDistanceSquared() >= FMath::Square(15000.f) && Cdo->GetNetUpdateFrequency() <= 15.f,
			FString::Printf(TEXT("animal répliqué : état et espèce, vu à %.0f m, %.0f mises à jour/s"), FMath::Sqrt(Cdo->GetNetCullDistanceSquared()) / 100.f, Cdo->GetNetUpdateFrequency()));
		const ASelvaFlock* FlockCdo = GetDefault<ASelvaFlock>();
		const FProperty* MaskProp = FindFProperty<FProperty>(ASelvaFlock::StaticClass(), TEXT("AliveMask"));
		Check(FlockCdo->GetIsReplicated() && !FlockCdo->IsReplicatingMovement() && MaskProp && MaskProp->HasAnyPropertyFlags(CPF_Net),
			TEXT("vols et bancs : répliqués sans mouvement (positions calculées de chaque côté)"));
	}

	// 12. Apparitions : budget, distance aux joueurs, hors de vue.
	{
		const float OldMin = SpawnMinDistance, OldMax = SpawnMaxDistance;
		SpawnMinDistance = 2500.f; // anneau resserré pour la carte de test
		SpawnMaxDistance = 5000.f;
		MaxAnimalsOverride = 8;
		LastSpawnDistances.Reset();
		for (int32 i = 0; i < 60; ++i)
		{
			SpawnPass();
		}
		const int32 Alive = CountAlive();
		bool bDistancesOk = !LastSpawnDistances.IsEmpty();
		float MinSeen = 1e9f, MaxSeen = 0.f;
		for (const float D : LastSpawnDistances)
		{
			MinSeen = FMath::Min(MinSeen, D);
			MaxSeen = FMath::Max(MaxSeen, D);
			bDistancesOk &= D >= SpawnMinDistance * 0.95f && D <= SpawnMaxDistance + 100.f;
		}
		int32 FlockCount = 0;
		for (const TWeakObjectPtr<ASelvaFlock>& Weak : Flocks)
		{
			FlockCount += Weak.IsValid() && !Weak->IsActorBeingDestroyed() ? 1 : 0;
		}
		// Joueur sur la plage (départ de L_Ile) : l'anneau de 25-50 m est du sable, où rien ne doit venir. Les
		// apparitions de l'île sont vérifiées plus loin (section « île »).
		bool bBeachStart = false;
		for (const FSelvaSurvivorInfo& S : GetSurvivors())
		{
			FVector Feet;
			bBeachStart |= S.bPlayer && TraceGround(S.Location, Feet) && IsOnBeach(Feet);
		}
		if (bBeachStart)
		{
			bDistancesOk |= LastSpawnDistances.IsEmpty();
		}
		Check((Alive > 0 || bBeachStart) && Alive <= 8, FString::Printf(TEXT("apparitions : %d animaux pour un maximum de 8%s"), Alive,
			bBeachStart ? TEXT(" (joueur sur la plage : aucune bête sur le sable)") : TEXT("")));
		Check(bDistancesOk, FString::Printf(TEXT("apparitions entre %.0f et %.0f m du joueur (%d groupes, de %.0f à %.0f m)"), SpawnMinDistance / 100.f, SpawnMaxDistance / 100.f,
			LastSpawnDistances.Num(), MinSeen / 100.f, MaxSeen / 100.f));
		Check(FlockCount <= GetMaxFlocks(), FString::Printf(TEXT("vols et bancs : %d pour un maximum de %d"), FlockCount, GetMaxFlocks()));

		// 13. Disparition : loin et hors de vue ; un animal proche reste.
		ASelvaAnimal* Far = nullptr;
		ASelvaAnimal* Near = nullptr;
		for (const TWeakObjectPtr<ASelvaAnimal>& Weak : Animals)
		{
			if (ASelvaAnimal* A = Weak.Get(); A && !A->IsDead())
			{
				(Far ? Near : Far) = A;
				if (Near)
				{
					break;
				}
			}
		}
		// Au départ sur la plage, l'anneau de 25-50 m n'offre parfois aucun milieu (plus d'animaux sur le sable) :
		// deux bêtes posées à la main suffisent pour vérifier la disparition.
		if (!Far)
		{
			Far = Spawn(ESelvaAnimalSpecies::Capybara, 2500.f, 600.f);
		}
		if (!Near)
		{
			Near = Spawn(ESelvaAnimalSpecies::Capybara, 2500.f, -600.f);
		}
		if (Far && Near)
		{
			Far->ForceStateForTest(ESelvaAnimalState::Wander, nullptr);
			Near->ForceStateForTest(ESelvaAnimalState::Wander, nullptr);
			Far->SetActorLocation(Pawn->GetActorLocation() - Forward * (DespawnDistance + 5000.f) + FVector(0.f, 0.f, 200.f));
			Near->SetActorLocation(Pawn->GetActorLocation() - Forward * 3000.f + FVector(0.f, 0.f, 100.f));
			InvalidateSurvivors();
			DespawnPass();
			Check(Far->IsActorBeingDestroyed() && !Near->IsActorBeingDestroyed(), TEXT("animal à 250 m, hors de vue : retiré ; animal à 30 m : reste"));
			// 14. Niveau de détail : loin, il réfléchit et bouge moins souvent.
			Near->SetActorLocation(Pawn->GetActorLocation() - Forward * 12000.f + FVector(0.f, 0.f, 100.f));
			UpdateSignificance();
			// Loin, il réfléchit moins souvent mais avance encore au moins 20 fois par seconde (pas de saccades).
			const bool bFar = Near->GetSignificance() == 2 && Near->GetActorTickInterval() <= 0.05f
				&& Near->GetCharacterMovement()->GetComponentTickInterval() <= 0.05f && Near->GetThinkInterval() > 1.f;
			Near->SetActorLocation(Pawn->GetActorLocation() - Forward * 1500.f + FVector(0.f, 0.f, 100.f));
			UpdateSignificance();
			Check(bFar && Near->GetSignificance() == 0 && Near->GetActorTickInterval() == 0.f, TEXT("niveau de détail : loin, pense moins souvent mais avance 20 fois par seconde ; près, à chaque image"));
		}
		else
		{
			Check(false, TEXT("disparition : pas assez d'animaux posés pour tester"));
		}
		SpawnMinDistance = OldMin;
		SpawnMaxDistance = OldMax;
		MaxAnimalsOverride = 0;
		for (TActorIterator<ASelvaAnimal> It(World); It; ++It)
		{
			It->Destroy();
		}
		for (TActorIterator<ASelvaFlock> It(World); It; ++It)
		{
			It->Destroy();
		}
	}

	// 15. Oiseaux et poissons.
	{
		const FVector Ground = GroundAt(500.f);
		ASelvaFlock* Birds = ASelvaFlock::SpawnFlock(World, ESelvaFlockKind::Birds, Ground, 8);
		if (Birds)
		{
			Made.Add(Birds);
			InvalidateSurvivors();
			Birds->ServerThinkNow();
			Check(Birds->IsScared(Birds->GetServerTime()) && FVector::Dist2D(Birds->GetCenter(), Ground) > 3000.f,
				FString::Printf(TEXT("oiseaux à 5 m d'un joueur : s'envolent à %.0f m"), FVector::Dist2D(Birds->GetCenter(), Ground) / 100.f));
		}
		const FVector Pond = GroundAt(800.f, 400.f);
		AddTestWater(Pond, 500.f, Pond.Z + 100.f);
		ASelvaFlock* Fish = ASelvaFlock::SpawnFlock(World, ESelvaFlockKind::Fish, FVector(Pond.X, Pond.Y, Pond.Z + 100.f), 10);
		if (Fish)
		{
			Made.Add(Fish);
			int32 FishPickups = 0;
			for (TActorIterator<ASelvaItemPickup> It(World); It; ++It)
			{
				FishPickups += It->GetItemId() == SelvaItems::Ids::RawFish ? 1 : 0;
			}
			const int32 Before = Fish->GetNumAlive();
			const FVector Member = Fish->GetMemberLocation(0, Fish->GetServerTime());
			FHitResult HitResult(Fish, nullptr, Member, FVector::UpVector);
			HitResult.Item = 0;
			UGameplayStatics::ApplyPointDamage(Fish, 30.f, (Member - Pawn->GetActorLocation()).GetSafeNormal(), HitResult, Pawn->GetController(), Pawn, UDamageType::StaticClass());
			int32 FishPickupsAfter = 0;
			for (TActorIterator<ASelvaItemPickup> It(World); It; ++It)
			{
				FishPickupsAfter += It->GetItemId() == SelvaItems::Ids::RawFish ? 1 : 0;
			}
			Check(Fish->GetNumAlive() == Before - 1 && !Fish->IsMemberAlive(0) && FishPickupsAfter == FishPickups + 1 && Fish->IsScared(Fish->GetServerTime()),
				FString::Printf(TEXT("poisson touché : %d -> %d, un poisson cru à ramasser, le banc se disperse"), Before, Fish->GetNumAlive()));
			for (TActorIterator<ASelvaItemPickup> It(World); It; ++It)
			{
				if (It->GetItemId() == SelvaItems::Ids::RawFish && FVector::Dist(It->GetActorLocation(), Pond) < 1500.f)
				{
					It->Destroy();
				}
			}
		}
		ClearTestWater();
		ClearMade();
	}

	// 16. Profil « PC léger » et horloge.
	{
		const int32 OldProfile = CVarFaunaProfile.GetValueOnGameThread();
		CVarFaunaProfile->Set(1, ECVF_SetByConsole);
		const int32 Light = GetMaxAnimals(), LightFlocks = GetMaxFlocks();
		CVarFaunaProfile->Set(0, ECVF_SetByConsole);
		const int32 Normal = GetMaxAnimals();
		CVarFaunaProfile->Set(OldProfile, ECVF_SetByConsole);
		Check((CVarFaunaMax.GetValueOnGameThread() > 0) || (Light == 20 && LightFlocks == 3 && Normal == 40),
			FString::Printf(TEXT("profil PC léger : %d animaux et %d vols ou bancs (normal : %d)"), Light, LightFlocks, Normal));
		ForcedNight = -1;
		const ASelvaGameState* GameState = World->GetGameState<ASelvaGameState>();
		Check(!GameState || IsNight() == GameState->IsNight(), FString::Printf(TEXT("heure des animaux = horloge jour-nuit (%s)"), IsNight() ? TEXT("nuit") : TEXT("jour")));
	}

	} // fin des vérifications hors grotte

	// 17. Grotte : jamais de faune ; carte de l'île : eau, zones GPS, apparitions réelles.
	{
		Check(IsCaveMap(TEXT("L_Grotte_G1")) && IsCaveMap(TEXT("UEDPIE_0_L_Grotte_G1")) && !IsCaveMap(TEXT("L_Ile")), TEXT("cartes de grotte reconnues (pas de faune)"));
		if (IsCaveMap(World->GetMapName()))
		{
			Check(!bWasEnabledForMap, TEXT("dans la grotte : apparitions coupées"));
			const int32 Before = CountAlive();
			bSpawningEnabled = true;
			if (!IsSpawningEnabled())
			{
				Check(Before == 0, FString::Printf(TEXT("dans la grotte : aucun animal (%d)"), Before));
			}
			bSpawningEnabled = false;
		}
		const FString MapName = UWorld::RemovePIEPrefix(World->GetMapName());
		if (MapName.Contains(TEXT("L_Ile")))
		{
			RunIslandChecks(Pawn, Check);
		}
	}

	// Remise en état.
	ClearMade();
	ClearVenom();
	ClearTestWater();
	if (Lights)
	{
		Lights->ClearTestFires();
	}
	ForcedNight = -1;
	TestOnlyPawn = nullptr;
	InvalidateSurvivors();
	bSpawningEnabled = bWasEnabled;
	HealPawn();
	UE_LOG(LogSelva, Log, TEXT("[Test] faunetest terminé : %d OK, %d échec(s)"), Passed, Failed);
#endif
}

void USelvaWildlifeSubsystem::RunIslandChecks(APawn* Pawn, const TFunctionRef<void(bool, const FString&)>& Check)
{
#if !UE_BUILD_SHIPPING
	UWorld* World = GetWorld();
	WaterRefreshTime = -1000.0;
	RefreshWaterSources();
	Check(WaterRegions.Num() >= 2 || Terrains.Num() > 0, FString::Printf(TEXT("île : %d plan(s) d'eau trouvés (mer, lacs, bassin)"), WaterRegions.Num()));

	// Zones humides de la carte GPS : on les trouve dans le monde, il y a un sol et de l'eau proche.
	const FSelvaMapData& Data = FSelvaMapData::Get();
	const FSelvaMapCalibration Calibration = USelvaMapSettings::GetCalibration(this);
	for (const TCHAR* Wanted : { TEXT("Marais"), TEXT("inond") })
	{
		const FSelvaMapPoly* Zone = Data.Zones.FindByPredicate([Wanted](const FSelvaMapPoly& Z) { return Z.Name.Contains(Wanted); });
		if (!Zone)
		{
			Check(false, FString::Printf(TEXT("île : zone GPS « %s » absente"), Wanted));
			continue;
		}
		const FVector2D XY(Calibration.MapToWorld(Zone->LabelPos));
		FVector Ground;
		const bool bGround = TraceGround(FVector(XY.X, XY.Y, 0.f), Ground);
		const FString Found = bGround ? GetMapZoneAt(Ground) : FString();
		{
			// Ce qu'il y a d'eau autour du point de la zone (réglage des milieux).
			int32 Wet = 0, Shallow = 0, Samples = 0;
			float MinDepth = 1e9f, MaxDepth = -1e9f;
			for (int32 k = 0; k < 64; ++k)
			{
				const float A = k * 2.f * PI / 16.f;
				const float R = 1500.f * (1 + k / 16);
				FVector G;
				if (!TraceGround(Ground + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 0.f), G))
				{
					continue;
				}
				++Samples;
				float S = 0.f;
				bool bO = false;
				if (FindWaterAt(G, S, bO))
				{
					++Wet;
					Shallow += S - G.Z < 70.f ? 1 : 0;
					MinDepth = FMath::Min(MinDepth, S - G.Z);
					MaxDepth = FMath::Max(MaxDepth, S - G.Z);
				}
			}
			UE_LOG(LogSelva, Log, TEXT("[Faune] île, %s : sol %.0f, %d points jusqu'à 60 m, %d dans l'eau (%d peu profonds, profondeur %.0f à %.0f cm)"),
				*Zone->Name, Ground.Z, Samples, Wet, Shallow, MinDepth, MaxDepth);
		}
		// Caïmans et capybaras : un groupe doit pouvoir s'y poser.
		int32 Caimans = 0, Capys = 0;
		TArray<ASelvaAnimal*> Out;
		for (int32 i = 0; i < 30 && Caimans == 0; ++i) // 36 points au hasard par essai, zone presque sèche (2 points sur 64)
		{
			Caimans += TrySpawnSpecies(ESelvaAnimalSpecies::Caiman, Ground, 0.f, 6000.f, false, &Out);
		}
		for (int32 i = 0; i < 30 && Capys == 0; ++i)
		{
			Capys += TrySpawnSpecies(ESelvaAnimalSpecies::Capybara, Ground, 0.f, 6000.f, false, &Out);
		}
		bool bHabitatOk = true;
		for (const ASelvaAnimal* A : Out)
		{
			const FVector Feet = A->GetActorLocation() - FVector(0.f, 0.f, A->GetSimpleCollisionHalfHeight());
			bHabitatOk &= A->GetSpecies() == ESelvaAnimalSpecies::Caiman ? (IsWaterAt(Feet) || IsNearWater(Feet, 800.f)) : IsNearWater(Feet, 1800.f);
		}
		Check(bGround && Found == Zone->Name && Caimans > 0 && Capys > 0 && bHabitatOk,
			FString::Printf(TEXT("île, %s : sol %s, zone lue « %s », eau à 15 m %s, caïman %d, capybaras %d, au bord de l'eau %s"), *Zone->Name,
				bGround ? TEXT("oui") : TEXT("non"), *Found, bGround && IsNearWater(Ground, 1500.f) ? TEXT("oui") : TEXT("non"), Caimans, Capys, bHabitatOk ? TEXT("oui") : TEXT("non")));
		for (ASelvaAnimal* A : Out)
		{
			A->Destroy();
		}
	}

	// Ce que l'anneau d'apparition offre autour du joueur (pour régler les milieux).
	{
		int32 Samples = 0, Hits = 0, Steep = 0, Submerged = 0, Shallow = 0, Bank = 0, Edge = 0, Clearing = 0;
		FRandomStream Stream(1234);
		for (int32 i = 0; i < 240; ++i)
		{
			const float Angle = Stream.FRandRange(0.f, 2.f * PI);
			const float Radius = FMath::Sqrt(Stream.FRandRange(FMath::Square(SpawnMinDistance), FMath::Square(SpawnMaxDistance)));
			FVector Ground, Normal;
			++Samples;
			if (!TraceGround(Pawn->GetActorLocation() + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Radius, Ground, &Normal))
			{
				continue;
			}
			++Hits;
			if (Normal.Z < FMath::Cos(FMath::DegreesToRadians(35.f)))
			{
				++Steep;
				continue;
			}
			float Surface = 0.f;
			if (IsWaterAt(Ground, &Surface))
			{
				++Submerged;
				Shallow += Surface - Ground.Z < 70.f ? 1 : 0;
				continue;
			}
			Edge += IsNearWater(Ground, 400.f) ? 1 : 0;
			Bank += IsNearWater(Ground, 1500.f) ? 1 : 0;
			FVector Spot;
			Clearing += IsHabitatSpot(ESelvaHabitat::Clearing, Ground, Spot) ? 1 : 0;
		}
		UE_LOG(LogSelva, Log, TEXT("[Faune] île, anneau 60-150 m autour du joueur : %d points, sol %d, pente %d, sous l'eau %d (peu profond %d), bord de l'eau %d, berge %d, clairière %d, zone « %s »"),
			Samples, Hits, Steep, Submerged, Shallow, Edge, Bank, Clearing, *GetMapZoneAt(Pawn->GetActorLocation()));
	}

	// Apparitions réelles autour du joueur : 60-150 m, plafond, milieux respectés.
	MaxAnimalsOverride = 0;
	LastSpawnDistances.Reset();
	ForcedNight = 0;
	for (int32 i = 0; i < 80; ++i)
	{
		SpawnPass();
	}
	ForcedNight = 1;
	for (int32 i = 0; i < 30; ++i)
	{
		SpawnPass();
	}
	ForcedNight = -1;
	int32 PerSpecies[SelvaAnimals::NumSpecies()] = {};
	int32 Misplaced = 0;
	FString Wrong;
	for (const TWeakObjectPtr<ASelvaAnimal>& Weak : Animals)
	{
		const ASelvaAnimal* A = Weak.Get();
		if (!A || A->IsDead() || A->IsActorBeingDestroyed())
		{
			continue;
		}
		++PerSpecies[static_cast<int32>(A->GetSpecies())];
		const FVector Feet = A->GetActorLocation() - FVector(0.f, 0.f, A->GetSimpleCollisionHalfHeight());
		const ESelvaHabitat Habitat = A->GetSpeciesData().Habitat;
		bool bOk = true;
		if (Habitat == ESelvaHabitat::Water)
		{
			bOk = IsWaterAt(Feet) || IsNearWater(Feet, 800.f);
		}
		else if (Habitat == ESelvaHabitat::Riverbank)
		{
			bOk = IsNearWater(Feet, 2000.f);
		}
		else if (Habitat != ESelvaHabitat::Canopy)
		{
			float Surface = 0.f;
			bOk = !IsWaterAt(Feet, &Surface) || Surface - Feet.Z < 40.f;
		}
		if (bOk && Habitat != ESelvaHabitat::Water && Habitat != ESelvaHabitat::Canopy && IsOnBeach(Feet))
		{
			bOk = false; // 13 déc. : plus aucun animal terrestre sur la plage
		}
		if (!bOk)
		{
			++Misplaced;
			Wrong += FString::Printf(TEXT(" %s"), A->GetSpeciesData().Name);
		}
	}
	// Hardes raisonnables : pas plus de groupes par espèce que la fiche n'en permet.
	{
		FString TooMany;
		for (int32 i = 0; i < SelvaAnimals::NumSpecies(); ++i)
		{
			const ESelvaAnimalSpecies S = static_cast<ESelvaAnimalSpecies>(i);
			const int32 Max = SelvaAnimals::GetSpecies(S).MaxGroups;
			if (Max > 0 && CountGroups(S) > Max)
			{
				TooMany += FString::Printf(TEXT(" %s %d/%d"), SelvaAnimals::GetSpecies(S).Name, CountGroups(S), Max);
			}
		}
		Check(TooMany.IsEmpty(), FString::Printf(TEXT("île : groupes par espèce sous le plafond%s"), TooMany.IsEmpty() ? TEXT("") : *TooMany));
	}
	FString Histogram;
	for (int32 i = 0; i < SelvaAnimals::NumSpecies(); ++i)
	{
		Histogram += FString::Printf(TEXT("%s %d, "), SelvaAnimals::GetSpecies(static_cast<ESelvaAnimalSpecies>(i)).Name, PerSpecies[i]);
	}
	float MinSeen = 1e9f, MaxSeen = 0.f;
	for (const float D : LastSpawnDistances)
	{
		MinSeen = FMath::Min(MinSeen, D);
		MaxSeen = FMath::Max(MaxSeen, D);
	}
	const int32 Alive = CountAlive();
	int32 FlockCount = 0;
	for (const TWeakObjectPtr<ASelvaFlock>& Weak : Flocks)
	{
		FlockCount += Weak.IsValid() && !Weak->IsActorBeingDestroyed() ? 1 : 0;
	}
	UE_LOG(LogSelva, Log, TEXT("[Faune] île : %s vols et bancs %d"), *Histogram, FlockCount);
	// 14 déc. : 2 singes par arbre (demande de Hugo) : près de la plage de départ, 4 singes au lieu de 8 ; le seuil passe de 8 à 5.
	// 15 déc. : le total dépend surtout du tirage des pécaris (2 à 7 d'une fois à l'autre) : 4, 4, 4 et 5 animaux sur quatre
	// lancers, sans singe près de la plage depuis qu'il ne se pose plus dans une branche. Seuil à 3 : il vérifie que la faune
	// se pose, pas un nombre précis.
	Check(Alive >= 3 && Alive <= GetMaxAnimals(), FString::Printf(TEXT("île : %d animaux posés en 110 passages (plafond %d, autour du joueur %d)"), Alive, GetMaxAnimals(), GetRingTarget()));
	Check(!LastSpawnDistances.IsEmpty() && MinSeen >= SpawnMinDistance * 0.95f && MaxSeen <= SpawnMaxDistance + 100.f,
		FString::Printf(TEXT("île : %d groupes posés entre %.0f et %.0f m du joueur"), LastSpawnDistances.Num(), MinSeen / 100.f, MaxSeen / 100.f));
	Check(Misplaced == 0, FString::Printf(TEXT("île : chaque animal dans son milieu (%d mal placé(s)%s)"), Misplaced, *Wrong));
	Check(CountAliveNear(Pawn->GetActorLocation(), SpawnMaxDistance + 500.f) <= GetRingTarget() + 8,
		FString::Printf(TEXT("île : %d animaux autour du joueur pour un objectif de %d"), CountAliveNear(Pawn->GetActorLocation(), SpawnMaxDistance + 500.f), GetRingTarget()));
	for (TActorIterator<ASelvaAnimal> It(World); It; ++It)
	{
		It->Destroy();
	}
	for (TActorIterator<ASelvaFlock> It(World); It; ++It)
	{
		It->Destroy();
	}
#endif
}
