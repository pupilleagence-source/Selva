// Selva - végétation et rochers dispersés sur le terrain.

#include "SelvaScatter.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Selva.h"
#include "SelvaTerrain.h"
#include "SelvaTree.h"

ASelvaScatter::ASelvaScatter()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Static);
	SetRootComponent(Root);
}

void ASelvaScatter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	// Génération dans l'éditeur uniquement, et seulement sur demande (compteur Rebuild) : le
	// résultat est sauvegardé avec la carte, comme le maillage du terrain.
	const UWorld* World = GetWorld();
	if (!World || World->IsGameWorld() || Rebuild == GeneratedRebuild)
	{
		return;
	}
	Generate();
	GeneratedRebuild = Rebuild;
}

void ASelvaScatter::Generate()
{
	for (UHierarchicalInstancedStaticMeshComponent* Component : Generated)
	{
		if (Component)
		{
			RemoveInstanceComponent(Component);
			Component->DestroyComponent();
		}
	}
	Generated.Reset();
	InstanceCount = 0;

	UWorld* World = GetWorld();
	const ASelvaTerrain* Terrain = nullptr;
	for (TActorIterator<ASelvaTerrain> It(World); It; ++It)
	{
		Terrain = *It;
		break;
	}
	if (!Terrain)
	{
		UE_LOG(LogSelva, Warning, TEXT("SelvaScatter : aucun ASelvaTerrain dans la carte, rien n'est généré."));
		return;
	}
	const FVector TerrainOrigin = Terrain->GetActorLocation();
	const float HalfSize = Terrain->Size * 0.5f - 100.f;
	const bool bWater = Terrain->HasWater();
	const float WaterZ = Terrain->GetWaterLevel() + TerrainOrigin.Z;

	TArray<FVector2D> Trees;
	for (TActorIterator<ASelvaTree> It(World); It; ++It)
	{
		Trees.Add(FVector2D(It->GetActorLocation()));
	}

	auto GroundAt = [&](const FVector2D& P)
	{
		return Terrain->GetMeshHeightAt(P.X - TerrainOrigin.X, P.Y - TerrainOrigin.Y) + TerrainOrigin.Z;
	};

	for (int32 LayerIndex = 0; LayerIndex < ScatterLayers.Num(); ++LayerIndex)
	{
		const FSelvaScatterLayer& Layer = ScatterLayers[LayerIndex];

		// Un composant d'instances par maillage de la couche.
		TArray<UHierarchicalInstancedStaticMeshComponent*> Components;
		for (UStaticMesh* Mesh : Layer.Meshes)
		{
			if (!Mesh)
			{
				continue;
			}
			UHierarchicalInstancedStaticMeshComponent* Component = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, NAME_None, RF_Transactional);
			Component->SetMobility(EComponentMobility::Static);
			Component->SetupAttachment(GetRootComponent());
			Component->SetStaticMesh(Mesh);
			Component->SetCollisionProfileName(Layer.bCollision ? TEXT("BlockAll") : TEXT("NoCollision"));
			Component->SetCastShadow(Layer.bCastShadow);
			if (Layer.CullDistance > 0.f)
			{
				Component->SetCullDistances(FMath::RoundToInt(Layer.CullDistance * 0.85f), FMath::RoundToInt(Layer.CullDistance));
			}
			AddInstanceComponent(Component);
			Component->RegisterComponent();
			Generated.Add(Component);
			Components.Add(Component);
		}
		if (Components.Num() == 0)
		{
			continue;
		}

		FRandomStream Random(Seed * 7919 + LayerIndex * 104729 + 17);
		const FVector2D ClumpOffset(Random.FRandRange(-500.f, 500.f), Random.FRandRange(-500.f, 500.f));
		const bool bAroundTrees = Layer.AroundTreeDistance > 0.f && Trees.Num() > 0;
		const float MinR = FMath::Min(Layer.MinRadius, Layer.MaxRadius);
		const float MaxR = FMath::Max(Layer.MinRadius, Layer.MaxRadius);

		for (int32 Draw = 0; Draw < Layer.Count; ++Draw)
		{
			// Tous les tirages aléatoires d'un essai sont faits d'avance : un rejet ne décale pas la suite.
			const float U = Random.FRand();
			const float Angle = Random.FRandRange(0.f, 2.f * PI);
			const float Yaw = Random.FRandRange(0.f, 360.f);
			const float ScaleAlpha = Random.FRand();
			const float TiltPitch = Random.FRandRange(-1.f, 1.f);
			const float TiltRoll = Random.FRandRange(-1.f, 1.f);
			const float ClumpDraw = Random.FRand();
			const int32 MeshIndex = Random.RandHelper(Components.Num());
			const int32 TreeIndex = Trees.Num() > 0 ? Random.RandHelper(Trees.Num()) : 0;

			FVector2D P;
			FVector2D TowardTree = FVector2D::ZeroVector;
			if (bAroundTrees)
			{
				const FVector2D Dir(FMath::Cos(Angle), FMath::Sin(Angle));
				P = Trees[TreeIndex] + Dir * Layer.AroundTreeDistance * (0.75f + 0.5f * U);
				TowardTree = -Dir;
			}
			else
			{
				// Uniforme en surface dans l'anneau.
				const float R = FMath::Sqrt(FMath::Lerp(MinR * MinR, MaxR * MaxR, U));
				P = FVector2D(TerrainOrigin) + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * R;
			}
			if (FMath::Abs(P.X - TerrainOrigin.X) > HalfSize || FMath::Abs(P.Y - TerrainOrigin.Y) > HalfSize)
			{
				continue;
			}

			if (Layer.Clumping > 0.f)
			{
				const float Noise = FMath::PerlinNoise2D(P * Layer.ClumpScale + ClumpOffset) * 0.5f + 0.5f;
				if (Noise < Layer.Clumping * (0.6f + 0.4f * ClumpDraw))
				{
					continue;
				}
			}

			if (Layer.TreeClearance > 0.f && !bAroundTrees)
			{
				bool bTooClose = false;
				const float ClearanceSq = FMath::Square(Layer.TreeClearance);
				for (const FVector2D& Tree : Trees)
				{
					if (FVector2D::DistSquared(Tree, P) < ClearanceSq)
					{
						bTooClose = true;
						break;
					}
				}
				if (bTooClose)
				{
					continue;
				}
			}

			const float Scale = FMath::Lerp(Layer.MinScale, Layer.MaxScale, ScaleAlpha);
			const float Z = GroundAt(P);

			// Le couloir de la cascade reste dégagé (les gros rochers la cacheraient).
			const float Reach = Components[MeshIndex]->GetStaticMesh()->GetBounds().SphereRadius * Scale;
			if (Terrain->IsNearWaterfall(P.X - TerrainOrigin.X, P.Y - TerrainOrigin.Y, Reach))
			{
				continue;
			}

			if (bWater)
			{
				const float AboveWater = Z - WaterZ;
				if (AboveWater < Layer.MinAboveWater || AboveWater > Layer.MaxAboveWater)
				{
					continue;
				}
			}
			if (Layer.MinSlope > 0.f || Layer.MaxSlope < 89.5f)
			{
				const float Slope = Terrain->GetSlopeDegreesAt(P.X - TerrainOrigin.X, P.Y - TerrainOrigin.Y);
				if (Slope < Layer.MinSlope || Slope > Layer.MaxSlope)
				{
					continue;
				}
			}

			FQuat Rotation = FQuat(FVector::UpVector, FMath::DegreesToRadians(Yaw));
			if (Layer.MaxTilt > 0.f)
			{
				Rotation = Rotation * FQuat(FRotator(TiltPitch * Layer.MaxTilt, 0.f, TiltRoll * Layer.MaxTilt));
			}
			if (bAroundTrees && Layer.MaxTilt > 0.f)
			{
				// Penche vers le tronc (liane appuyée contre l'arbre).
				const FVector Axis = FVector::CrossProduct(FVector::UpVector, FVector(TowardTree, 0.f)).GetSafeNormal();
				Rotation = FQuat(Axis, FMath::DegreesToRadians(Layer.MaxTilt)) * FQuat(FVector::UpVector, FMath::DegreesToRadians(Yaw));
			}
			if (Layer.bAlignToSlope)
			{
				const float E = 60.f;
				const FVector Normal = FVector(
					GroundAt(P - FVector2D(E, 0.f)) - GroundAt(P + FVector2D(E, 0.f)),
					GroundAt(P - FVector2D(0.f, E)) - GroundAt(P + FVector2D(0.f, E)),
					2.f * E).GetSafeNormal();
				Rotation = FQuat::FindBetweenNormals(FVector::UpVector, Normal) * Rotation;
			}

			const FTransform InstanceTransform(Rotation, FVector(P.X, P.Y, Z - Layer.Sink * Scale), FVector(Scale));
			Components[MeshIndex]->AddInstance(InstanceTransform, /*bWorldSpace*/ true);
			++InstanceCount;
		}
	}

	UE_LOG(LogSelva, Log, TEXT("SelvaScatter : %d instances générées (%d couches, %d composants)"), InstanceCount, ScatterLayers.Num(), Generated.Num());
}
