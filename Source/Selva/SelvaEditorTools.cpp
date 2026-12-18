#include "SelvaEditorTools.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Landscape.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Selva.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/CollisionProfile.h"
#include "SelvaSwimArms.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"

#if WITH_EDITOR
#include "LandscapeComponent.h"
#include "LandscapeHeightfieldCollisionComponent.h"
#include "LandscapeInfo.h"
#include "LandscapeSubsystem.h"
#include "LandscapeEditTypes.h"
#include "LandscapeProxy.h"
#include "RenderingThread.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "PhysicsEngine/BodySetup.h"
#include "UObject/Package.h"
#include "Builders/CubeBuilder.h"
#include "BSPOps.h"
#include "Components/BrushComponent.h"
#include "Engine/Polys.h"
#include "EngineUtils.h"
#include "FoliageType.h"
#include "FoliageType_InstancedStaticMesh.h"
#include "InstancedFoliage.h"
#include "InstancedFoliageActor.h"
#include "ProceduralFoliageComponent.h"
#include "ProceduralFoliageSpawner.h"
#include "ProceduralFoliageVolume.h"
#include "Animation/AnimData/IAnimationDataController.h"
#endif

ALandscape* USelvaEditorTools::CreateLandscapeFromRaw16(UObject* WorldContextObject, const FString& RawFile, int32 SizeX, int32 SizeY,
	int32 QuadsPerSection, int32 SectionsPerComponent, FVector Location, FVector Scale, UMaterialInterface* Material, const FString& Label)
{
#if WITH_EDITOR
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World)
	{
		UE_LOG(LogSelva, Error, TEXT("[Landscape] pas de monde"));
		return nullptr;
	}
	const int32 QuadsPerComponent = QuadsPerSection * SectionsPerComponent;
	if (SizeX < 2 || SizeY < 2 || QuadsPerComponent <= 0 || (SizeX - 1) % QuadsPerComponent != 0 || (SizeY - 1) % QuadsPerComponent != 0)
	{
		UE_LOG(LogSelva, Error, TEXT("[Landscape] taille %dx%d incompatible avec %d quads par composant"), SizeX, SizeY, QuadsPerComponent);
		return nullptr;
	}
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *RawFile))
	{
		UE_LOG(LogSelva, Error, TEXT("[Landscape] lecture impossible : %s"), *RawFile);
		return nullptr;
	}
	const int64 Count = int64(SizeX) * int64(SizeY);
	if (Bytes.Num() != Count * 2)
	{
		UE_LOG(LogSelva, Error, TEXT("[Landscape] %s : %d octets, %lld attendus"), *RawFile, Bytes.Num(), Count * 2);
		return nullptr;
	}
	TArray<uint16> Heights;
	Heights.SetNumUninitialized(Count);
	FMemory::Memcpy(Heights.GetData(), Bytes.GetData(), Count * 2);

	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transactional;
	ALandscape* Landscape = World->SpawnActor<ALandscape>(ALandscape::StaticClass(), Location, FRotator::ZeroRotator, Params);
	if (!Landscape)
	{
		UE_LOG(LogSelva, Error, TEXT("[Landscape] création de l'acteur impossible"));
		return nullptr;
	}
	Landscape->SetActorRelativeScale3D(Scale);
	if (Material)
	{
		Landscape->LandscapeMaterial = Material;
	}
	// Même réglage que l'outil « New Landscape » de l'éditeur (éclairage statique sans risque sur une grande surface)
	Landscape->StaticLightingLOD = FMath::DivideAndRoundUp(FMath::CeilLogTwo((SizeX * SizeY) / (2048 * 2048) + 1), (uint32)2);

	TMap<FGuid, TArray<uint16>> HeightData;
	HeightData.Add(FGuid(), MoveTemp(Heights));
	TMap<FGuid, TArray<FLandscapeImportLayerInfo>> LayerData;
	LayerData.Add(FGuid(), TArray<FLandscapeImportLayerInfo>());
	Landscape->Import(FGuid::NewGuid(), 0, 0, SizeX - 1, SizeY - 1, SectionsPerComponent, QuadsPerSection, HeightData, nullptr, LayerData,
		ELandscapeImportAlphamapType::Additive, TArrayView<const FLandscapeLayer>());

	if (ULandscapeInfo* Info = Landscape->GetLandscapeInfo())
	{
		Info->UpdateLayerInfoMap(Landscape);
	}
	if (!Label.IsEmpty())
	{
		Landscape->SetActorLabel(Label);
	}
	UE_LOG(LogSelva, Log, TEXT("[Landscape] %s : %dx%d sommets, %d composants, échelle %s"), *Landscape->GetActorLabel(), SizeX, SizeY,
		Landscape->LandscapeComponents.Num(), *Scale.ToString());
	UpdateLandscapeNow(Landscape);
	return Landscape;
#else
	return nullptr;
#endif
}

bool USelvaEditorTools::UpdateLandscapeNow(ALandscape* Landscape)
{
#if WITH_EDITOR
	if (!Landscape)
	{
		return false;
	}
	if (!FApp::CanEverRender())
	{
		UE_LOG(LogSelva, Warning, TEXT("[Landscape] pas de rendu : calques non fusionnés (relancer avec -AllowCommandletRendering)"));
		return false;
	}
	Landscape->ForceLayersFullUpdate();
	for (int32 Pass = 0; Pass < 4 && !Landscape->IsUpToDate(); ++Pass)
	{
		Landscape->ForceUpdateLayersContent();
		FlushRenderingCommands();
	}
	int32 Collisions = 0;
	for (ULandscapeComponent* Component : Landscape->LandscapeComponents)
	{
		if (Component && Component->GetCollisionComponent())
		{
			++Collisions;
		}
	}
	const FBox Bounds = Landscape->GetComponentsBoundingBox(true);
	UE_LOG(LogSelva, Log, TEXT("[Landscape] %s : à jour %d, %d collision(s) sur %d composant(s), altitudes %.1f à %.1f m"), *Landscape->GetActorLabel(),
		Landscape->IsUpToDate() ? 1 : 0, Collisions, Landscape->LandscapeComponents.Num(), Bounds.Min.Z / 100.0, Bounds.Max.Z / 100.0);
	return Landscape->IsUpToDate();
#else
	return false;
#endif
}

AActor* USelvaEditorTools::SpawnInstancedMeshActor(UObject* WorldContextObject, UStaticMesh* Mesh, const TArray<FTransform>& Transforms,
	const FString& Label, const FName Folder, float CullStart, float CullEnd, bool bCastShadow, bool bCollision)
{
#if WITH_EDITOR
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World || !Mesh || Transforms.Num() == 0)
	{
		UE_LOG(LogSelva, Error, TEXT("[Instances] %s : monde, maillage ou instances manquants"), *Label);
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transactional;
	AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(), Transforms[0].GetLocation(), FRotator::ZeroRotator, Params);
	if (!Actor)
	{
		return nullptr;
	}
	UHierarchicalInstancedStaticMeshComponent* Component = NewObject<UHierarchicalInstancedStaticMeshComponent>(Actor, TEXT("Instances"), RF_Transactional);
	Component->SetMobility(EComponentMobility::Static);
	Component->SetWorldLocation(Transforms[0].GetLocation());
	Actor->SetRootComponent(Component);
	Actor->AddInstanceComponent(Component);
	Component->SetStaticMesh(Mesh);
	Component->SetCastShadow(bCastShadow);
	Component->bAffectDistanceFieldLighting = bCastShadow;
	Component->SetCollisionProfileName(bCollision ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
	Component->SetCanEverAffectNavigation(bCollision);
	Component->InstanceStartCullDistance = FMath::RoundToInt(CullStart);
	Component->InstanceEndCullDistance = FMath::RoundToInt(CullEnd);
	Component->RegisterComponent();
	Component->AddInstances(Transforms, /*bShouldReturnIndices*/ false, /*bWorldSpace*/ true);
	if (!Label.IsEmpty())
	{
		Actor->SetActorLabel(Label);
	}
	if (!Folder.IsNone())
	{
		Actor->SetFolderPath(Folder);
	}
	UE_LOG(LogSelva, Log, TEXT("[Instances] %s : %d x %s"), *Actor->GetActorLabel(), Component->GetInstanceCount(), *Mesh->GetName());
	return Actor;
#else
	return nullptr;
#endif
}

UStaticMesh* USelvaEditorTools::CreateStaticMeshAsset(const FString& PackagePath, const FString& Name, const TArray<FVector>& Vertices,
	const TArray<int32>& Triangles, const TArray<FVector2D>& UVs, const TArray<FLinearColor>& Colors, const TArray<FVector>& Normals,
	UMaterialInterface* Material, bool bCollision)
{
#if WITH_EDITOR
	const int32 N = Vertices.Num();
	if (N < 3 || Triangles.Num() < 3 || Triangles.Num() % 3 != 0 || UVs.Num() != N || Colors.Num() != N || Normals.Num() != N)
	{
		UE_LOG(LogSelva, Error, TEXT("[Maillage] %s : données incohérentes (%d sommets, %d indices)"), *Name, N, Triangles.Num());
		return nullptr;
	}
	UPackage* Package = CreatePackage(*(PackagePath / Name));
	Package->FullyLoad();
	UStaticMesh* Mesh = FindObject<UStaticMesh>(Package, *Name);
	const bool bNew = Mesh == nullptr;
	if (bNew)
	{
		Mesh = NewObject<UStaticMesh>(Package, *Name, RF_Public | RF_Standalone | RF_Transactional);
	}
	Mesh->PreEditChange(nullptr);
	Mesh->GetStaticMaterials().Reset();
	Mesh->GetStaticMaterials().Add(FStaticMaterial(Material, TEXT("Surface"), TEXT("Surface")));
	if (Mesh->GetNumSourceModels() == 0)
	{
		Mesh->AddSourceModel();
	}
	FStaticMeshSourceModel& Source = Mesh->GetSourceModel(0);
	Source.BuildSettings.bRecomputeNormals = false;
	Source.BuildSettings.bRecomputeTangents = true;
	Source.BuildSettings.bGenerateLightmapUVs = false;
	Source.BuildSettings.bUseMikkTSpace = true;

	FMeshDescription* Description = Mesh->CreateMeshDescription(0);
	FStaticMeshAttributes Attributes(*Description);
	Attributes.Register();
	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> InstanceNormals = Attributes.GetVertexInstanceNormals();
	TVertexInstanceAttributesRef<FVector2f> InstanceUVs = Attributes.GetVertexInstanceUVs();
	TVertexInstanceAttributesRef<FVector4f> InstanceColors = Attributes.GetVertexInstanceColors();
	TPolygonGroupAttributesRef<FName> GroupNames = Attributes.GetPolygonGroupMaterialSlotNames();
	InstanceUVs.SetNumChannels(1);
	const FPolygonGroupID Group = Description->CreatePolygonGroup();
	GroupNames[Group] = TEXT("Surface");
	TArray<FVertexID> VertexIds;
	VertexIds.SetNum(N);
	for (int32 Index = 0; Index < N; ++Index)
	{
		VertexIds[Index] = Description->CreateVertex();
		Positions[VertexIds[Index]] = FVector3f(Vertices[Index]);
	}
	for (int32 T = 0; T < Triangles.Num(); T += 3)
	{
		TArray<FVertexInstanceID, TInlineAllocator<3>> Corners;
		for (int32 K = 0; K < 3; ++K)
		{
			const int32 V = Triangles[T + K];
			if (!VertexIds.IsValidIndex(V))
			{
				UE_LOG(LogSelva, Error, TEXT("[Maillage] %s : indice %d hors limites"), *Name, V);
				return nullptr;
			}
			const FVertexInstanceID Instance = Description->CreateVertexInstance(VertexIds[V]);
			InstanceNormals[Instance] = FVector3f(Normals[V].GetSafeNormal());
			InstanceUVs.Set(Instance, 0, FVector2f(UVs[V]));
			InstanceColors[Instance] = FVector4f(Colors[V].R, Colors[V].G, Colors[V].B, Colors[V].A);
			Corners.Add(Instance);
		}
		Description->CreatePolygon(Group, Corners);
	}
	Mesh->CommitMeshDescription(0);
	Mesh->bAllowCPUAccess = false;
	Mesh->CreateBodySetup();
	if (UBodySetup* Body = Mesh->GetBodySetup())
	{
		Body->CollisionTraceFlag = bCollision ? CTF_UseComplexAsSimple : CTF_UseDefault;
		Body->DefaultInstance.SetCollisionProfileName(bCollision ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
	}
	Mesh->Build(/*bInSilent*/ true);
	Mesh->PostEditChange();
	Mesh->MarkPackageDirty();
	if (bNew)
	{
		FAssetRegistryModule::AssetCreated(Mesh);
	}
	UE_LOG(LogSelva, Log, TEXT("[Maillage] %s : %d sommets, %d triangles"), *Mesh->GetPathName(), N, Triangles.Num() / 3);
	return Mesh;
#else
	return nullptr;
#endif
}

AProceduralFoliageVolume* USelvaEditorTools::SpawnProceduralFoliageVolume(UObject* WorldContextObject, FVector Center, FVector Extent,
	UProceduralFoliageSpawner* Spawner, const FString& Label, const FName Folder)
{
#if WITH_EDITOR
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World)
	{
		return nullptr;
	}
	AProceduralFoliageVolume* Volume = World->SpawnActor<AProceduralFoliageVolume>(Center, FRotator::ZeroRotator);
	if (!Volume)
	{
		return nullptr;
	}
	// Même recette que la fabrique d'acteurs des volumes de l'éditeur (UActorFactory::CreateBrushForVolumeActor) : une boîte.
	UCubeBuilder* Builder = NewObject<UCubeBuilder>();
	Builder->X = FMath::Max(Extent.X * 2.f, 1.f);
	Builder->Y = FMath::Max(Extent.Y * 2.f, 1.f);
	Builder->Z = FMath::Max(Extent.Z * 2.f, 1.f);
	Volume->PreEditChange(nullptr);
	Volume->PolyFlags = 0;
	Volume->Brush = NewObject<UModel>(Volume, NAME_None, RF_Transactional);
	Volume->Brush->Initialize(nullptr, true);
	Volume->Brush->Polys = NewObject<UPolys>(Volume->Brush, NAME_None, RF_Transactional);
	Volume->GetBrushComponent()->Brush = Volume->Brush;
	Volume->BrushBuilder = DuplicateObject<UBrushBuilder>(Builder, Volume);
	Builder->Build(World, Volume);
	FBSPOps::csgPrepMovingBrush(Volume);
	Volume->Brush->bCachedOwnerTransformValid = false;
	Volume->PostEditChange();
	if (UProceduralFoliageComponent* Comp = Volume->ProceduralComponent)
	{
		Comp->FoliageSpawner = Spawner;
		Comp->TileOverlap = 0.f;
		Comp->bAllowLandscape = true;
		Comp->bAllowStaticMesh = true;
		Comp->bAllowBSP = true;
		Comp->bAllowFoliage = false;
		Comp->bAllowTranslucent = false;
	}
	Volume->SetActorLabel(Label);
	Volume->SetFolderPath(Folder);
	return Volume;
#else
	return nullptr;
#endif
}

int32 USelvaEditorTools::ClearAllFoliage(UObject* WorldContextObject)
{
#if WITH_EDITOR
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World)
	{
		return -1;
	}
	int32 Removed = 0;
	for (TActorIterator<AInstancedFoliageActor> It(World); It; ++It)
	{
		It->ForEachFoliageInfo([&Removed](UFoliageType* Type, FFoliageInfo& Info)
		{
			if (Info.Instances.Num() > 0)
			{
				TArray<int32> All;
				All.Reserve(Info.Instances.Num());
				for (int32 i = 0; i < Info.Instances.Num(); ++i)
				{
					All.Add(i);
				}
				Removed += All.Num();
				Info.RemoveInstances(All, true);
			}
			return true;
		});
	}
	return Removed;
#else
	return -1;
#endif
}

bool USelvaEditorTools::BuildGrassMaps(UObject* WorldContextObject)
{
#if WITH_EDITOR
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	ULandscapeSubsystem* Subsystem = World ? World->GetSubsystem<ULandscapeSubsystem>() : nullptr;
	if (!Subsystem)
	{
		UE_LOG(LogSelva, Warning, TEXT("[Terrain] cartes d'herbe : pas de sous-systeme Landscape"));
		return false;
	}
	Subsystem->BuildGrassMaps(UE::Landscape::EBuildFlags::WriteFinalLog); // seulement ce qui a change (ForceRebuild referait tout le terrain de l ile)
	return true;
#else
	return false;
#endif
}

int32 USelvaEditorTools::FilterFoliageByGrid(UObject* WorldContextObject, const FString& GridFile, int32 NX, int32 NY, float OriginXCm, float OriginYCm,
	float CellCm, const TMap<FString, int32>& TypeBits, int32 DefaultBit)
{
#if WITH_EDITOR
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	TArray<uint8> Grid;
	if (!World || NX <= 0 || NY <= 0 || CellCm <= 0.f || !FFileHelper::LoadFileToArray(Grid, *GridFile) || Grid.Num() < NX * NY)
	{
		UE_LOG(LogSelva, Warning, TEXT("[Feuillage] grille illisible : %s"), *GridFile);
		return -1;
	}
	int32 Removed = 0;
	for (TActorIterator<AInstancedFoliageActor> It(World); It; ++It)
	{
		It->ForEachFoliageInfo([&](UFoliageType* Type, FFoliageInfo& Info)
		{
			const int32* Found = Type ? TypeBits.Find(Type->GetName()) : nullptr;
			const int32 Bit = Found ? *Found : DefaultBit;
			if (Bit >= 8)
			{
				return true;
			}
			TArray<int32> Kill;
			for (int32 i = 0; i < Info.Instances.Num(); ++i)
			{
				const FVector& L = Info.Instances[i].Location;
				const int32 CX = FMath::FloorToInt((L.X - OriginXCm) / CellCm);
				const int32 CY = FMath::FloorToInt((L.Y - OriginYCm) / CellCm);
				const bool bOk = Bit >= 0 && CX >= 0 && CY >= 0 && CX < NX && CY < NY && (Grid[CY * NX + CX] & (1 << Bit));
				if (!bOk)
				{
					Kill.Add(i);
				}
			}
			const int32 Before = Info.Instances.Num();
			if (Kill.Num() > 0)
			{
				Info.RemoveInstances(Kill, true);
				Removed += Kill.Num();
			}
			UE_LOG(LogSelva, Log, TEXT("[Feuillage] %s : bit %d, %d gardees, %d retirees"), Type ? *Type->GetName() : TEXT("?"), Bit, Before - Kill.Num(), Kill.Num());
			return true;
		});
	}
	return Removed;
#else
	return -1;
#endif
}

int32 USelvaEditorTools::RemoveFloatingFoliage(UObject* WorldContextObject, const FString& HeightFile, int32 NX, int32 NY, float OriginXCm, float OriginYCm,
	float CellCm, float MaxGapCm)
{
#if WITH_EDITOR
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	TArray<uint8> Raw;
	if (!World || NX <= 0 || NY <= 0 || CellCm <= 0.f || !FFileHelper::LoadFileToArray(Raw, *HeightFile) || Raw.Num() < NX * NY * 2)
	{
		UE_LOG(LogSelva, Warning, TEXT("[Feuillage] hauteurs du sol illisibles : %s"), *HeightFile);
		return -1;
	}
	const int16* Height = reinterpret_cast<const int16*>(Raw.GetData());
	int32 Removed = 0;
	for (TActorIterator<AInstancedFoliageActor> It(World); It; ++It)
	{
		It->ForEachFoliageInfo([&](UFoliageType* Type, FFoliageInfo& Info)
		{
			TArray<int32> Kill;
			float Worst = 0.f;
			for (int32 i = 0; i < Info.Instances.Num(); ++i)
			{
				const FVector& L = Info.Instances[i].Location;
				const int32 CX = FMath::FloorToInt((L.X - OriginXCm) / CellCm);
				const int32 CY = FMath::FloorToInt((L.Y - OriginYCm) / CellCm);
				if (CX < 0 || CY < 0 || CX >= NX || CY >= NY)
				{
					continue;
				}
				const float Gap = float(L.Z) - float(Height[CY * NX + CX]);
				if (Gap > MaxGapCm)
				{
					Kill.Add(i);
					Worst = FMath::Max(Worst, Gap);
				}
			}
			if (Kill.Num() > 0)
			{
				Info.RemoveInstances(Kill, true);
				Removed += Kill.Num();
				UE_LOG(LogSelva, Log, TEXT("[Feuillage] %s : %d instances en l'air retirees (jusqu'a %.0f cm au-dessus du sol)"), Type ? *Type->GetName() : TEXT("?"), Kill.Num(), Worst);
			}
			return true;
		});
	}
	return Removed;
#else
	return -1;
#endif
}

namespace
{
	/** Pente du sol en degrés par cellule de 1 m (depart_slope.bin de gen_pfs_grid.py). */
	struct FSelvaSlopeGrid
	{
		TArray<uint8> Data;
		int32 NX = 0, NY = 0;
		float OX = 0.f, OY = 0.f, Cell = 100.f;

		bool Load(const FString& File, int32 InNX, int32 InNY, float InOX, float InOY, float InCell)
		{
			NX = InNX; NY = InNY; OX = InOX; OY = InOY; Cell = InCell;
			return NX > 0 && NY > 0 && Cell > 0.f && FFileHelper::LoadFileToArray(Data, *File) && Data.Num() >= NX * NY;
		}

		float SlopeDeg(const FVector& L) const
		{
			const int32 CX = FMath::FloorToInt((L.X - OX) / Cell);
			const int32 CY = FMath::FloorToInt((L.Y - OY) / Cell);
			return (CX >= 0 && CY >= 0 && CX < NX && CY < NY) ? float(Data[CY * NX + CX]) : 0.f;
		}
	};

	/** Rayon des racines (cm) d'un type de feuillage d'après le nom de son maillage ; 0 si aucune clé ne s'y trouve. */
	float SelvaRootRadius(const UFoliageType* Type, const TMap<FString, float>& RootRadiusCm)
	{
		const UFoliageType_InstancedStaticMesh* ISM = Cast<UFoliageType_InstancedStaticMesh>(Type);
		const UStaticMesh* Mesh = ISM ? ISM->GetStaticMesh() : nullptr;
		const FString Name = Mesh ? Mesh->GetName() : (Type ? Type->GetName() : FString());
		float Best = 0.f;
		for (const TPair<FString, float>& Pair : RootRadiusCm)
		{
			if (Name.Contains(Pair.Key))
			{
				Best = FMath::Max(Best, Pair.Value);
			}
		}
		return Best;
	}
}

int32 USelvaEditorTools::SinkFoliageBySlope(UObject* WorldContextObject, const FString& SlopeFile, int32 NX, int32 NY, float OriginXCm, float OriginYCm,
	float CellCm, const TMap<FString, float>& RootRadiusCm, float MarginCm, float MaxSinkCm)
{
#if WITH_EDITOR
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	FSelvaSlopeGrid Grid;
	if (!World || !Grid.Load(SlopeFile, NX, NY, OriginXCm, OriginYCm, CellCm))
	{
		UE_LOG(LogSelva, Warning, TEXT("[Racines] pente illisible : %s"), *SlopeFile);
		return -1;
	}
	int32 Moved = 0;
	for (TActorIterator<AInstancedFoliageActor> It(World); It; ++It)
	{
		It->ForEachFoliageInfo([&](UFoliageType* Type, FFoliageInfo& Info)
		{
			const float Radius = SelvaRootRadius(Type, RootRadiusCm);
			if (Radius <= 0.f || Info.Instances.Num() == 0)
			{
				return true;
			}
			TArray<int32> Idx;
			Idx.Reserve(Info.Instances.Num());
			for (int32 i = 0; i < Info.Instances.Num(); ++i)
			{
				Idx.Add(i);
			}
			Info.PreMoveInstances(Idx);
			double Sum = 0.0;
			float Max = 0.f;
			for (const int32 i : Idx)
			{
				FFoliageInstance& Inst = Info.Instances[i];
				const float Slope = Grid.SlopeDeg(Inst.Location);
				const float Dz = FMath::Min(MaxSinkCm, Radius * FMath::Tan(FMath::DegreesToRadians(Slope)) + MarginCm);
				Inst.Location.Z -= Dz;
				Sum += Dz;
				Max = FMath::Max(Max, Dz);
			}
			Info.PostMoveInstances(Idx, true);
			Moved += Idx.Num();
			UE_LOG(LogSelva, Log, TEXT("[Racines] %s : %d arbres, rayon %.0f cm, enfoncement moyen %.0f cm, max %.0f cm"),
				Type ? *Type->GetName() : TEXT("?"), Idx.Num(), Radius, Sum / Idx.Num(), Max);
			return true;
		});
	}
	return Moved;
#else
	return -1;
#endif
}

TArray<FVector> USelvaEditorTools::SampleSlopedFoliage(UObject* WorldContextObject, const FString& SlopeFile, int32 NX, int32 NY, float OriginXCm,
	float OriginYCm, float CellCm, const TMap<FString, float>& RootRadiusCm, int32 Count)
{
	TArray<FVector> Out;
#if WITH_EDITOR
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	FSelvaSlopeGrid Grid;
	if (!World || !Grid.Load(SlopeFile, NX, NY, OriginXCm, OriginYCm, CellCm))
	{
		return Out;
	}
	TArray<TPair<float, FVector>> All;
	for (TActorIterator<AInstancedFoliageActor> It(World); It; ++It)
	{
		It->ForEachFoliageInfo([&](UFoliageType* Type, FFoliageInfo& Info)
		{
			if (SelvaRootRadius(Type, RootRadiusCm) <= 0.f)
			{
				return true;
			}
			for (const FFoliageInstance& Inst : Info.Instances)
			{
				All.Emplace(Grid.SlopeDeg(Inst.Location), Inst.Location);
			}
			return true;
		});
	}
	All.Sort([](const TPair<float, FVector>& A, const TPair<float, FVector>& B) { return A.Key > B.Key; });
	for (const TPair<float, FVector>& P : All)
	{
		if (Out.Num() >= Count)
		{
			break;
		}
		bool bFar = true;
		for (const FVector& V : Out)
		{
			if (FVector::Dist2D(V, P.Value) < 4000.0)
			{
				bFar = false;
				break;
			}
		}
		if (bFar)
		{
			Out.Add(P.Value);
		}
	}
#endif
	return Out;
}

TArray<UAnimSequence*> USelvaEditorTools::BakeSwimArmAnims(const FString& Folder, const FString& Mesh)
{
	TArray<UAnimSequence*> Result;
#if WITH_EDITOR
	USkeletalMesh* SkelMesh = LoadObject<USkeletalMesh>(nullptr, *Mesh);
	USkeleton* Skeleton = SkelMesh ? SkelMesh->GetSkeleton() : nullptr;
	if (!Skeleton)
	{
		UE_LOG(LogSelva, Error, TEXT("[BrasNage] maillage ou squelette introuvable : %s"), *Mesh);
		return Result;
	}
	const FReferenceSkeleton& Ref = SkelMesh->GetRefSkeleton();
	const int32 NumBones = Ref.GetNum();
	const FTransform CameraToMesh = SelvaSwimArms::DefaultCameraToMesh();
	for (int32 S = 0; S < SelvaSwimArms::NumStrokes; ++S)
	{
		const SelvaSwimArms::EStroke Stroke = static_cast<SelvaSwimArms::EStroke>(S);
		const FString Name = SelvaSwimArms::GetAnimName(Stroke);
		const FString PackageName = Folder / Name;
		UPackage* Package = CreatePackage(*PackageName);
		Package->FullyLoad();
		UAnimSequence* Seq = FindObject<UAnimSequence>(Package, *Name);
		if (!Seq)
		{
			Seq = NewObject<UAnimSequence>(Package, *Name, RF_Public | RF_Standalone);
		}
		Seq->SetSkeleton(Skeleton);
		Seq->SetPreviewMesh(SkelMesh);

		// Poses des images (la dernière égale la première : boucle sans couture).
		const int32 Frames = SelvaSwimArms::LoopFrames;
		TArray<TArray<FTransform>> Poses;
		Poses.SetNum(Frames + 1);
		float MaxStretch = 0.f;
		for (int32 F = 0; F <= Frames; ++F)
		{
			const float Phase = static_cast<float>(F % Frames) / Frames;
			SelvaSwimArms::BuildPose(Ref, CameraToMesh, SelvaSwimArms::Evaluate(Stroke, Phase), Poses[F]);
			for (int32 B = 0; B < NumBones; ++B)
			{
				MaxStretch = FMath::Max(MaxStretch, static_cast<float>((Poses[F][B].GetTranslation() - Ref.GetRefBonePose()[B].GetTranslation()).Size()));
			}
		}

		// Contrôle de la brasse de surface : place des poignets et du bout des doigts dans l'image
		// (champ de 90°, 1280 x 720, horizon au centre) et profondeur sous l'eau (yeux à 9 cm de l'eau).
		if (Stroke == SelvaSwimArms::EStroke::Surface || Stroke == SelvaSwimArms::EStroke::SurfaceSprint)
		{
			auto CamPos = [&](const TArray<FTransform>& Local, const TCHAR* BoneName)
			{
				const int32 Bone = Ref.FindBoneIndex(FName(BoneName));
				if (Bone == INDEX_NONE)
				{
					return FVector::ZeroVector;
				}
				FTransform T = Local[Bone];
				for (int32 P = Ref.GetParentIndex(Bone); P != INDEX_NONE; P = Ref.GetParentIndex(P))
				{
					T = T * Local[P];
				}
				return CameraToMesh.TransformPosition(T.GetLocation());
			};
			auto Px = [](const FVector& C)
			{
				return FVector2D(640.f + 640.f * C.Y / FMath::Max(C.X, 1.f), 360.f - 640.f * C.Z / FMath::Max(C.X, 1.f));
			};
			for (int32 F = 0; F < Frames; F += 2)
			{
				const FVector HR = CamPos(Poses[F], TEXT("hand_r")), HL = CamPos(Poses[F], TEXT("hand_l"));
				const FVector TR = CamPos(Poses[F], TEXT("middle_03_r")), TL = CamPos(Poses[F], TEXT("middle_03_l"));
				const FVector ER = CamPos(Poses[F], TEXT("lowerarm_r")), SR = CamPos(Poses[F], TEXT("upperarm_r"));
				const FVector2D PHR = Px(HR), PHL = Px(HL), PTR = Px(TR), PTL = Px(TL);
				UE_LOG(LogSelva, Display, TEXT("[BrasNage] %s %.2f  poignetD (%.0f,%.0f,%.1f) px(%.0f,%.0f) sous l'eau %.1f | doigtD px(%.0f,%.0f) sous l'eau %.1f | poignetG px(%.0f,%.0f) doigtG px(%.0f,%.0f) | miroir %.2f cm | coude (%.0f,%.0f,%.1f) épaule (%.0f,%.0f,%.1f)"),
					*Name, static_cast<float>(F) / Frames, HR.X, HR.Y, HR.Z, PHR.X, PHR.Y, -9.f - HR.Z, PTR.X, PTR.Y, -9.f - TR.Z,
					PHL.X, PHL.Y, PTL.X, PTL.Y, (HL - FVector(HR.X, -HR.Y, HR.Z)).Size(), ER.X, ER.Y, ER.Z, SR.X, SR.Y, SR.Z);
			}
		}

		IAnimationDataController& Controller = Seq->GetController();
		Controller.InitializeModel();
		Controller.OpenBracket(FText::FromString(TEXT("Bras de nage")), false);
		Controller.ResetModel(false);
		Controller.SetFrameRate(FFrameRate(FMath::RoundToInt(Frames / SelvaSwimArms::LoopSeconds), 1), false);
		Controller.SetNumberOfFrames(FFrameNumber(Frames), false);
		for (int32 B = 0; B < NumBones; ++B)
		{
			const FName Bone = Ref.GetBoneName(B);
			TArray<FVector3f> Pos;
			TArray<FQuat4f> Rot;
			TArray<FVector3f> Scale;
			for (int32 F = 0; F <= Frames; ++F)
			{
				const FTransform& T = Poses[F][B];
				Pos.Add(FVector3f(T.GetTranslation()));
				// Même hémisphère d'une image à l'autre : pas de tour complet à l'interpolation.
				FQuat4f Q(T.GetRotation());
				if (Rot.Num() > 0 && (Rot.Last() | Q) < 0.f)
				{
					Q = -Q;
				}
				Rot.Add(Q);
				Scale.Add(FVector3f(T.GetScale3D()));
			}
			Controller.AddBoneCurve(Bone, false);
			Controller.SetBoneTrackKeys(Bone, Pos, Rot, Scale, false);
		}
		Controller.NotifyPopulated();
		Controller.CloseBracket(false);
		Seq->MarkPackageDirty();
		UE_LOG(LogSelva, Log, TEXT("[BrasNage] %s : %d images, %d os, écart de longueur d'os max %.4f cm"), *PackageName, Frames + 1, NumBones, MaxStretch);
		Result.Add(Seq);
	}
#endif
	return Result;
}
