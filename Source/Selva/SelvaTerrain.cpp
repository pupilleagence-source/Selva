// Selva - terrain procédural.

#include "SelvaTerrain.h"

#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "ProceduralMeshComponent.h"
#include "SelvaDecorShape.h"
#include "SelvaTree.h"

namespace
{
	constexpr int32 TerrainSection = 0;
	constexpr int32 WaterSection = 1;
	constexpr int32 WaterfallSection = 2;

	/** 0 avant A, 1 après B, transition douce entre les deux (A < B). */
	float Smooth(float A, float B, float X)
	{
		if (B <= A)
		{
			return X >= B ? 1.f : 0.f;
		}
		const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

	float Noise2D(const FVector2D& P)
	{
		return FMath::PerlinNoise2D(P);
	}
}

ASelvaTerrain::ASelvaTerrain()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	Mesh->bUseAsyncCooking = true;
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	Mesh->SetCastShadow(true);
	Tags.Add(TEXT("Sol"));
}

float ASelvaTerrain::BaseHeight(float X, float Y) const
{
	const float Distance = FVector2D(X, Y).Size();
	const float Blend = FMath::SmoothStep(0.f, 1.f, FMath::Clamp((Distance - FlatRadius) / FMath::Max(1.f, BlendWidth), 0.f, 1.f));
	if (Blend <= 0.f)
	{
		return 0.f;
	}
	const FVector2D Offset(Seed * 137.13f, Seed * 71.7f);
	const FVector2D P = FVector2D(X, Y) * NoiseScale + Offset;
	float Noise = FMath::PerlinNoise2D(P) * 1.0f
		+ FMath::PerlinNoise2D(P * 2.13f + FVector2D(5.2f, 1.3f)) * 0.45f
		+ FMath::PerlinNoise2D(P * 4.7f + FVector2D(1.7f, 9.2f)) * 0.18f;
	// Remonte doucement vers les bords (cuvette naturelle autour de la clairière).
	const float Rim = FMath::Clamp((Distance - FlatRadius) / (Size * 0.5f), 0.f, 1.f);
	return Blend * (HillHeight * (Noise * 0.8f + Rim * 0.9f));
}

float ASelvaTerrain::GetHeightAt(float X, float Y) const
{
	const float Base = BaseHeight(X, Y);
	return bRelief ? ReliefHeight(X, Y, Base) : Base;
}

float ASelvaTerrain::GetMeshHeightAt(float X, float Y) const
{
	const int32 N = FMath::Clamp(FMath::RoundToInt(Size / CellSize), 2, 400);
	const float Step = Size / N;
	const float Half = Size * 0.5f;
	const float Gx = FMath::Clamp((X + Half) / Step, 0.f, N - 0.001f);
	const float Gy = FMath::Clamp((Y + Half) / Step, 0.f, N - 0.001f);
	const int32 Xi = FMath::FloorToInt(Gx);
	const int32 Yi = FMath::FloorToInt(Gy);
	const float U = Gx - Xi;
	const float V = Gy - Yi;
	const float X0 = -Half + Xi * Step;
	const float Y0 = -Half + Yi * Step;
	// Même découpage en deux triangles que Generate() : (A, C, B) puis (B, C, D).
	const float HeightB = GetHeightAt(X0 + Step, Y0);
	const float HeightC = GetHeightAt(X0, Y0 + Step);
	if (U + V <= 1.f)
	{
		const float HeightA = GetHeightAt(X0, Y0);
		return HeightA + U * (HeightB - HeightA) + V * (HeightC - HeightA);
	}
	const float HeightD = GetHeightAt(X0 + Step, Y0 + Step);
	return HeightD + (1.f - U) * (HeightC - HeightD) + (1.f - V) * (HeightB - HeightD);
}

bool ASelvaTerrain::IsNearWaterfall(float X, float Y, float Margin) const
{
	if (!bRelief || WaterfallWidth <= 0.f || CliffHeight <= 0.f)
	{
		return false;
	}
	const FVector2D Normal = GetCliffNormal();
	const FVector2D Tangent(-Normal.Y, Normal.X);
	const FVector2D FromFoot = FVector2D(X, Y) - GetCliffFoot();
	const float Across = static_cast<float>(FVector2D::DotProduct(FromFoot, Normal));
	const float Lateral = FMath::Abs(static_cast<float>(FVector2D::DotProduct(FromFoot, Tangent)));
	return Lateral < WaterfallWidth * 0.5f + Margin && Across > -300.f - Margin && Across < CliffWidth + 750.f + Margin;
}

float ASelvaTerrain::GetSlopeDegreesAt(float X, float Y) const
{
	const float E = 60.f;
	const FVector Normal = FVector(GetHeightAt(X - E, Y) - GetHeightAt(X + E, Y), GetHeightAt(X, Y - E) - GetHeightAt(X, Y + E), 2.f * E).GetSafeNormal();
	return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(Normal.Z), 0.f, 1.f)));
}

FVector2D ASelvaTerrain::GetPoolCenter() const
{
	return RiverPoints.Num() > 0 ? RiverPoints[0] : FVector2D(5500., 3500.);
}

FVector2D ASelvaTerrain::GetCliffNormal() const
{
	const float Yaw = FMath::DegreesToRadians(CliffYaw);
	return FVector2D(FMath::Cos(Yaw), FMath::Sin(Yaw));
}

FVector2D ASelvaTerrain::GetCliffFoot() const
{
	return GetPoolCenter() + GetCliffNormal() * (PoolRadius * 0.7f);
}

void ASelvaTerrain::EnsureRiverPath() const
{
	uint32 Hash = GetTypeHash(RiverPoints.Num());
	for (const FVector2D& Point : RiverPoints)
	{
		Hash = HashCombine(Hash, GetTypeHash(Point));
	}
	if (Hash == RiverPathHash)
	{
		return;
	}
	RiverPathHash = Hash;
	RiverPath.Reset();

	const int32 Num = RiverPoints.Num();
	if (Num < 2)
	{
		return; // un seul point = un bassin sans rivière
	}
	// Courbe de Catmull-Rom passant par les points de contrôle.
	constexpr int32 Subdivisions = 10;
	for (int32 Index = 0; Index + 1 < Num; ++Index)
	{
		const FVector2D P0 = RiverPoints[FMath::Max(Index - 1, 0)];
		const FVector2D P1 = RiverPoints[Index];
		const FVector2D P2 = RiverPoints[Index + 1];
		const FVector2D P3 = RiverPoints[FMath::Min(Index + 2, Num - 1)];
		for (int32 Sub = 0; Sub < Subdivisions; ++Sub)
		{
			const double T = double(Sub) / double(Subdivisions);
			const FVector2D Point = 0.5 * ((2.0 * P1) + (P2 - P0) * T
				+ (2.0 * P0 - 5.0 * P1 + 4.0 * P2 - P3) * (T * T)
				+ (3.0 * P1 - P0 - 3.0 * P2 + P3) * (T * T * T));
			RiverPath.Add(Point);
		}
	}
	RiverPath.Add(RiverPoints.Last());
}

float ASelvaTerrain::DistanceToRiver(const FVector2D& P, FVector2D* OutFlow) const
{
	EnsureRiverPath();
	double BestSq = 1.e18;
	FVector2D Flow(1., 0.);
	for (int32 Index = 0; Index + 1 < RiverPath.Num(); ++Index)
	{
		const FVector2D A = RiverPath[Index];
		const FVector2D AB = RiverPath[Index + 1] - A;
		const double LengthSq = FMath::Max(1., AB.SizeSquared());
		const double T = FMath::Clamp(FVector2D::DotProduct(P - A, AB) / LengthSq, 0., 1.);
		const double DistSq = FVector2D::DistSquared(P, A + AB * T);
		if (DistSq < BestSq)
		{
			BestSq = DistSq;
			Flow = AB;
		}
	}
	if (OutFlow)
	{
		*OutFlow = Flow.GetSafeNormal();
	}
	return static_cast<float>(FMath::Sqrt(BestSq));
}

float ASelvaTerrain::ReliefHeight(float X, float Y, float Base) const
{
	const FVector2D P(X, Y);
	const FVector2D Offset(Seed * 137.13f, Seed * 71.7f);
	const float Distance = static_cast<float>(P.Size());
	float H = Base;

	// 1. Collines qui montent vers les bords de la carte.
	const float Rim = Smooth(RimStart, Size * 0.5f, Distance);
	const float RimNoise = 0.75f + 0.5f * Noise2D(P * 0.00021 + Offset * 0.37);
	H += RimHeight * Rim * Rim * RimNoise;

	// 2. Plateau bordé d'une falaise : raide autour de la cascade, pente praticable plus loin.
	const FVector2D PoolCenter = GetPoolCenter();
	float CliffStep = 0.f;
	if (CliffHeight > 0.f)
	{
		const FVector2D Normal = GetCliffNormal();
		const FVector2D Tangent(-Normal.Y, Normal.X);
		const FVector2D FromFoot = P - GetCliffFoot();
		const float Lateral = FMath::Abs(static_cast<float>(FVector2D::DotProduct(FromFoot, Tangent)));
		const float Wobble = Noise2D(P * 0.0009 + Offset * 0.11) * 900.f * Smooth(1200.f, 5000.f, Lateral);
		const float Across = static_cast<float>(FVector2D::DotProduct(FromFoot, Normal)) + Wobble;
		const float Width = FMath::Lerp(CliffWidth, CliffSoftWidth, Smooth(CliffSteepLength, CliffSteepLength * 2.6f, Lateral));
		CliffStep = Smooth(0.f, Width, Across);
		H += CliffHeight * CliffStep;
	}

	// 3. Pitons rocheux à flancs raides.
	for (const FSelvaPeak& Peak : Peaks)
	{
		const float ToPeak = static_cast<float>(FVector2D::Distance(P, Peak.Center));
		if (ToPeak < Peak.Radius * 1.3f)
		{
			const float Radius = Peak.Radius * (1.f + 0.18f * Noise2D(P * 0.0016 + Peak.Center * 0.01));
			const float Shape = 1.f - Smooth(Radius * 0.45f, Radius, ToPeak);
			const float Dome = 1.f - 0.25f * FMath::Square(FMath::Min(ToPeak / Radius, 1.f));
			H += Peak.Height * Shape * Dome;
		}
	}

	// 4. L'eau : aucun creux naturel ne descend sous le niveau de l'eau, seuls le lit de la
	// rivière et le bassin le font. La berge remonte doucement depuis la rive.
	const float Natural = FMath::Max(H, WaterLevel + 25.f);
	auto Profile = [this](float D, float HalfWidth, float Depth, float BankSlope)
	{
		if (D <= HalfWidth)
		{
			const float U = D / HalfWidth;
			return WaterLevel - Depth * (1.f - U * U);
		}
		return WaterLevel + BankSlope * (D - HalfWidth);
	};

	float Result = Natural;
	if (RiverPoints.Num() >= 2)
	{
		const float ToRiver = DistanceToRiver(P);
		const float HalfWidth = RiverHalfWidth * (1.f + 0.28f * Noise2D(P * 0.0017 + Offset * 0.23));
		const float RiverMask = (1.f - Smooth(HalfWidth * 1.15f, FMath::Max(HalfWidth * 1.3f, ValleyHalfWidth), ToRiver)) * (1.f - CliffStep);
		Result = FMath::Lerp(Natural, Profile(ToRiver, HalfWidth, RiverDepth, 0.12f), RiverMask);
	}

	const float ToPool = static_cast<float>(FVector2D::Distance(P, PoolCenter)) * (1.f + 0.12f * Noise2D(P * 0.0021 + Offset * 0.51));
	const float PoolMask = (1.f - Smooth(PoolRadius * 1.05f, PoolRadius + 1100.f, ToPool)) * (1.f - Smooth(0.f, 0.22f, CliffStep));
	Result = FMath::Min(Result, FMath::Lerp(Natural, Profile(ToPool, PoolRadius, PoolDepth, 0.14f), PoolMask));
	return Result;
}

uint32 ASelvaTerrain::ComputeHash() const
{
	uint32 Hash = HashCombine(HashCombine(GetTypeHash(Size), GetTypeHash(CellSize)),
		HashCombine(HashCombine(GetTypeHash(FlatRadius), GetTypeHash(BlendWidth)),
			HashCombine(HashCombine(GetTypeHash(HillHeight), GetTypeHash(NoiseScale)),
				HashCombine(HashCombine(GetTypeHash(Seed), GetTypeHash(Rebuild)), GetTypeHash(UVScale)))));
	if (bRelief)
	{
		for (const float Value : { WaterLevel, RiverHalfWidth, RiverDepth, ValleyHalfWidth, PoolRadius, PoolDepth, CliffYaw,
			CliffHeight, CliffWidth, CliffSoftWidth, CliffSteepLength, RimStart, RimHeight, WaterfallWidth })
		{
			Hash = HashCombine(Hash, GetTypeHash(Value));
		}
		for (const FVector2D& Point : RiverPoints)
		{
			Hash = HashCombine(Hash, GetTypeHash(Point));
		}
		for (const FSelvaPeak& Peak : Peaks)
		{
			Hash = HashCombine(Hash, HashCombine(GetTypeHash(Peak.Center), HashCombine(GetTypeHash(Peak.Radius), GetTypeHash(Peak.Height))));
		}
	}
	return Hash;
}

void ASelvaTerrain::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	const uint32 Hash = ComputeHash();
	if (Hash != GeneratedHash || Mesh->GetNumSections() == 0)
	{
		Generate();
		GeneratedHash = Hash;
	}
	Mesh->SetMaterial(TerrainSection, Material);
	Mesh->SetMaterial(WaterSection, WaterMaterial);
	Mesh->SetMaterial(WaterfallSection, WaterfallMaterial);

	if (bSnapLevelActors)
	{
		SnapLevelActors();
	}
	bSnapLevelActors = false;
}

void ASelvaTerrain::BeginPlay()
{
	Super::BeginPlay();
	if (Mesh->GetNumSections() == 0)
	{
		Generate(); // sécurité (le maillage est normalement sauvegardé avec la carte)
	}
}

void ASelvaTerrain::SnapLevelActors()
{
	UWorld* World = GetWorld();
	if (!World || World->IsGameWorld())
	{
		return;
	}
	int32 Count = 0;
	TArray<AActor*> ToRemove;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		const bool bTree = Actor->IsA<ASelvaTree>();
		const bool bDecor = Actor->IsA<ASelvaDecorShape>();
		const bool bStart = Actor->IsA<APlayerStart>();
		if (!bTree && !bDecor && !bStart)
		{
			continue;
		}
		const FVector Local = GetActorTransform().InverseTransformPosition(Actor->GetActorLocation());
		const float GroundLocal = GetMeshHeightAt(Local.X, Local.Y);
		const bool bFlat = FMath::Abs(GroundLocal) < 1.f; // clairière : rien à corriger
		if (bRelief && !bStart && (GroundLocal < WaterLevel + 20.f || GetSlopeDegreesAt(Local.X, Local.Y) > 38.f))
		{
			ToRemove.Add(Actor); // dans l'eau ou sur une paroi
			continue;
		}
		if (bStart && bFlat)
		{
			continue;
		}
		const float Ground = GroundLocal + GetActorLocation().Z;
		// Tronc légèrement enfoncé dans les pentes ; le point d'apparition reste au-dessus du sol.
		const float Wanted = bTree ? Ground - (bFlat ? 0.f : 15.f) : (bStart ? Ground + 100.f : Ground);
		FVector Location = Actor->GetActorLocation();
		if (!FMath::IsNearlyEqual(static_cast<float>(Location.Z), Wanted, 0.1f))
		{
			Actor->Modify();
			Location.Z = Wanted;
			Actor->SetActorLocation(Location);
			++Count;
		}
	}
#if WITH_EDITOR
	for (AActor* Actor : ToRemove)
	{
		World->EditorDestroyActor(Actor, true);
	}
#endif
	UE_LOG(LogTemp, Log, TEXT("SelvaTerrain : %d acteurs posés sur le terrain, %d retirés (eau ou paroi)"), Count, ToRemove.Num());
}

void ASelvaTerrain::Generate()
{
	const int32 N = FMath::Clamp(FMath::RoundToInt(Size / CellSize), 2, 400);
	const float Step = Size / N;
	const float Half = Size * 0.5f;
	const int32 Row = N + 1;

	// Hauteurs calculées une seule fois, avec une maille de marge pour les normales.
	const int32 PaddedRow = Row + 2;
	TArray<float> Padded;
	Padded.SetNumUninitialized(PaddedRow * PaddedRow);
	for (int32 Yi = -1; Yi <= N + 1; ++Yi)
	{
		for (int32 Xi = -1; Xi <= N + 1; ++Xi)
		{
			Padded[(Yi + 1) * PaddedRow + (Xi + 1)] = GetHeightAt(-Half + Xi * Step, -Half + Yi * Step);
		}
	}
	auto HeightAt = [&Padded, PaddedRow](int32 Xi, int32 Yi)
	{
		return Padded[(Yi + 1) * PaddedRow + (Xi + 1)];
	};

	TArray<FVector> Vertices;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	TArray<int32> Triangles;
	TArray<float> Heights;
	Vertices.Reserve(Row * Row);
	Normals.Reserve(Row * Row);
	UVs.Reserve(Row * Row);
	Colors.Reserve(Row * Row);
	Tangents.Reserve(Row * Row);
	Heights.Reserve(Row * Row);

	for (int32 Yi = 0; Yi <= N; ++Yi)
	{
		for (int32 Xi = 0; Xi <= N; ++Xi)
		{
			const float X = -Half + Xi * Step;
			const float Y = -Half + Yi * Step;
			const float Z = HeightAt(Xi, Yi);
			Vertices.Add(FVector(X, Y, Z));
			Heights.Add(Z);

			// Normale par différences finies.
			const FVector Normal = FVector(HeightAt(Xi - 1, Yi) - HeightAt(Xi + 1, Yi), HeightAt(Xi, Yi - 1) - HeightAt(Xi, Yi + 1), 2.f * Step).GetSafeNormal();
			Normals.Add(Normal);
			UVs.Add(FVector2D(X, Y) / UVScale);
			Tangents.Add(FProcMeshTangent(FVector(1.f, 0.f, 0.f), false));

			// Couleur de sommet pour le matériau : R = clairière (terre battue), G = pente (roche),
			// B = variation basse fréquence (taches d'herbe / feuilles mortes), A = sec (1) ou
			// berge et lit de rivière (0).
			const float Distance = FVector2D(X, Y).Size();
			const float Clearing = 1.f - FMath::SmoothStep(FlatRadius * 0.55f, FlatRadius * 1.1f, Distance);
			const float Slope = 1.f - Normal.Z;
			const float Patches = FMath::PerlinNoise2D(FVector2D(X, Y) * 0.0012f + FVector2D(3.1f, 7.7f)) * 0.5f + 0.5f;
			const float Dry = bRelief ? FMath::Clamp((Z - (WaterLevel - 20.f)) / 110.f, 0.f, 1.f) : 1.f;
			Colors.Add(FLinearColor(Clearing, FMath::Clamp(Slope * 4.f, 0.f, 1.f), Patches, Dry));
		}
	}
	Triangles.Reserve(N * N * 6);
	for (int32 Yi = 0; Yi < N; ++Yi)
	{
		for (int32 Xi = 0; Xi < N; ++Xi)
		{
			const int32 A = Yi * Row + Xi;
			const int32 B = A + 1;
			const int32 C = A + Row;
			const int32 D = C + 1;
			Triangles.Append({ A, C, B, B, C, D });
		}
	}
	Mesh->ClearAllMeshSections();
	Mesh->CreateMeshSection_LinearColor(TerrainSection, Vertices, Triangles, Normals, UVs, Colors, Tangents, /*bCreateCollision*/ true);

	if (bRelief)
	{
		GenerateWater(Heights, N, Step);
		GenerateWaterfall();
	}
}

void ASelvaTerrain::GenerateWater(const TArray<float>& Heights, int32 N, float Step)
{
	const int32 Row = N + 1;
	const float Half = Size * 0.5f;
	const float Shore = WaterLevel + 25.f; // la surface passe sous la berge, le terrain cache le bord
	const FVector2D PoolCenter = GetPoolCenter();
	// Point où la cascade touche le bassin : l'écume part de là.
	const FVector2D FoamCenter = GetCliffFoot() - GetCliffNormal() * 60.f;
	const bool bFoam = WaterfallWidth > 0.f && CliffHeight > 0.f;

	TArray<FVector> Vertices;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	TArray<int32> Triangles;
	TArray<int32> VertexOf;
	VertexOf.Init(INDEX_NONE, Row * Row);

	// Couleur de sommet : R = profondeur (0 à la rive), G et B = sens du courant, A = eau calme (bassin).
	// UV : X = écume au pied de la cascade (1 au point de chute, 0 au large), Y libre.
	auto VertexAt = [&](int32 Xi, int32 Yi)
	{
		int32& Slot = VertexOf[Yi * Row + Xi];
		if (Slot == INDEX_NONE)
		{
			const float X = -Half + Xi * Step;
			const float Y = -Half + Yi * Step;
			const float Depth = FMath::Clamp((WaterLevel - Heights[Yi * Row + Xi]) / 80.f, 0.f, 1.f);
			FVector2D Flow(1., 0.);
			DistanceToRiver(FVector2D(X, Y), &Flow);
			const float Still = 1.f - Smooth(PoolRadius * 0.7f, PoolRadius * 1.2f, static_cast<float>(FVector2D::Distance(FVector2D(X, Y), PoolCenter)));
			const float Foam = bFoam ? 1.f - Smooth(WaterfallWidth * 0.35f, WaterfallWidth * 1.7f, static_cast<float>(FVector2D::Distance(FVector2D(X, Y), FoamCenter))) : 0.f;
			Slot = Vertices.Add(FVector(X, Y, WaterLevel));
			Normals.Add(FVector::UpVector);
			UVs.Add(FVector2D(Foam, 0.f));
			Tangents.Add(FProcMeshTangent(FVector(1.f, 0.f, 0.f), false));
			Colors.Add(FLinearColor(Depth, static_cast<float>(Flow.X) * 0.5f + 0.5f, static_cast<float>(Flow.Y) * 0.5f + 0.5f, Still));
		}
		return Slot;
	};

	for (int32 Yi = 0; Yi < N; ++Yi)
	{
		for (int32 Xi = 0; Xi < N; ++Xi)
		{
			const float Lowest = FMath::Min(FMath::Min(Heights[Yi * Row + Xi], Heights[Yi * Row + Xi + 1]),
				FMath::Min(Heights[(Yi + 1) * Row + Xi], Heights[(Yi + 1) * Row + Xi + 1]));
			if (Lowest >= Shore)
			{
				continue;
			}
			const int32 A = VertexAt(Xi, Yi);
			const int32 B = VertexAt(Xi + 1, Yi);
			const int32 C = VertexAt(Xi, Yi + 1);
			const int32 D = VertexAt(Xi + 1, Yi + 1);
			Triangles.Append({ A, C, B, B, C, D });
		}
	}
	if (Triangles.Num() > 0)
	{
		Mesh->CreateMeshSection_LinearColor(WaterSection, Vertices, Triangles, Normals, UVs, Colors, Tangents, /*bCreateCollision*/ false);
	}
}

void ASelvaTerrain::GenerateWaterfall()
{
	if (WaterfallWidth <= 0.f || CliffHeight <= 0.f)
	{
		return;
	}
	// Ruban qui sort du sol sur le plateau, suit la paroi et s'étale sur le bassin.
	const FVector2D Normal2D = GetCliffNormal();
	const FVector Across(-Normal2D.Y, Normal2D.X, 0.);
	const FVector2D Foot = GetCliffFoot();
	const float Start = CliffWidth + 700.f;
	const float End = -260.f;
	const float StepLength = 40.f;

	TArray<FVector> Vertices;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	TArray<int32> Triangles;

	float Along = 0.f;
	FVector Previous = FVector::ZeroVector;
	int32 Rows = 0;
	for (float S = Start; S >= End; S -= StepLength)
	{
		const FVector2D P = Foot + Normal2D * S;
		const float X = static_cast<float>(P.X);
		const float Y = static_cast<float>(P.Y);
		const float Emergence = 1.f - Smooth(CliffWidth + 150.f, Start, S);
		// Le ruban s'élargit en arrivant sur le bassin (écume).
		const float Spread = 1.f + 0.6f * (1.f - Smooth(-100.f, 250.f, S));
		const float HalfWidth = WaterfallWidth * 0.5f * Spread;
		// Enveloppe : l'eau tombe devant le point le plus haut de la paroi sur toute la largeur du
		// ruban, mesuré un peu en amont, pour qu'aucun triangle du sol ne la traverse.
		float Envelope = -BIG_NUMBER;
		for (const float Lateral : { -1.f, -0.5f, 0.f, 0.5f, 1.f })
		{
			for (const float Ahead : { 0.f, 45.f, 90.f })
			{
				const FVector2D Q = P + FVector2D(Across.X, Across.Y) * (Lateral * HalfWidth) + Normal2D * Ahead;
				Envelope = FMath::Max(Envelope, GetMeshHeightAt(static_cast<float>(Q.X), static_cast<float>(Q.Y)));
			}
		}
		const float Buried = GetMeshHeightAt(X, Y) - 40.f;
		const float Z = FMath::Max(FMath::Lerp(Buried, Envelope + 12.f, Emergence), WaterLevel + 4.f);
		const FVector Center(X, Y, Z);
		if (Rows > 0)
		{
			Along += static_cast<float>(FVector::Dist(Center, Previous));
		}
		Previous = Center;

		const float E = 60.f;
		const FVector SurfaceNormal = FVector(GetHeightAt(X - E, Y) - GetHeightAt(X + E, Y), GetHeightAt(X, Y - E) - GetHeightAt(X, Y + E), 2.f * E).GetSafeNormal();
		for (const float Side : { -1.f, 1.f })
		{
			Vertices.Add(Center + Across * (Side * HalfWidth));
			Normals.Add(SurfaceNormal);
			UVs.Add(FVector2D(Side * 0.5f + 0.5f, Along / 400.f));
			// A = 1 sur la paroi, 0 là où le ruban sort du sol ou s'étale sur le bassin.
			Colors.Add(FLinearColor(1.f, 1.f, 1.f, Emergence * Smooth(End, End + 200.f, S)));
			Tangents.Add(FProcMeshTangent(Across, false));
		}
		++Rows;
	}
	for (int32 Index = 0; Index + 1 < Rows; ++Index)
	{
		const int32 A = Index * 2;
		const int32 B = A + 1;
		const int32 C = A + 2;
		const int32 D = A + 3;
		Triangles.Append({ A, B, C, B, D, C });
	}
	if (Triangles.Num() > 0)
	{
		Mesh->CreateMeshSection_LinearColor(WaterfallSection, Vertices, Triangles, Normals, UVs, Colors, Tangents, /*bCreateCollision*/ false);
	}
}
