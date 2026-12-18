// Selva - animaux sauvages et chasse (voir l'en-tête).

#include "SelvaAnimal.h"
#include "SelvaAudio.h"
#include "SelvaSkillsComponent.h"

#include "AIController.h"
#include "Camera/CameraActor.h"
#include "Animation/AnimationAsset.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/DamageEvents.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaArrow.h"
#include "SelvaCharacter.h"
#include "SelvaCombatComponent.h"
#include "SelvaFlock.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "GameFramework/GameStateBase.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaLightSubsystem.h"
#include "SelvaPoiseComponent.h"
#include "SelvaShapes.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaWildlifeSubsystem.h"
#include "SelvaTripoAnimInstance.h"
#include "SelvaClimbAnimInstance.h"
#include "Animation/AnimSequence.h"
#include "TimerManager.h"
#include "UObject/UObjectIterator.h"

// 15 déc. (Hugo : « il traverse une branche horizontale de l'arbre ») : la place du corps du singe, devant l'écorce,
// doit être libre. Les grosses branches basses du pack n'ont pas de collision, et en jeu la forme du modèle n'est plus
// lisible (elle est partie sur la carte graphique). On la relève donc une fois, hors jeu (« faune bakebranches », sans
// écran), dans Config/SelvaSingeBranches.txt : par arbre, une grille de cases de 16 cm, pleine là où il y a du bois ou
// des feuilles, entre 15 et 40 % de la hauteur (là où les singes s'accrochent).
struct FSelvaBranchGrid
{
	FVector3f Min = FVector3f::ZeroVector;
	float Cell = 16.f;
	FIntVector N = FIntVector::ZeroValue;
	TBitArray<> Bits;
	bool Full(const FVector& Local) const
	{
		const int32 X = FMath::FloorToInt32((Local.X - Min.X) / Cell);
		const int32 Y = FMath::FloorToInt32((Local.Y - Min.Y) / Cell);
		const int32 Z = FMath::FloorToInt32((Local.Z - Min.Z) / Cell);
		return X >= 0 && Y >= 0 && Z >= 0 && X < N.X && Y < N.Y && Z < N.Z && Bits[(Z * N.Y + Y) * N.X + X];
	}
};

static FString BranchTablePath()
{
	return FPaths::ProjectConfigDir() / TEXT("SelvaSingeBranches.txt");
}

static const TMap<FName, FSelvaBranchGrid>& BranchTable(bool bReload = false)
{
	static TMap<FName, FSelvaBranchGrid> Table;
	static bool bLoaded = false;
	if (!bLoaded || bReload)
	{
		bLoaded = true;
		Table.Reset();
		TArray<FString> Lines;
		FFileHelper::LoadFileToStringArray(Lines, *BranchTablePath());
		for (const FString& Line : Lines)
		{
			TArray<FString> P;
			Line.ParseIntoArrayWS(P);
			if (P.Num() != 9)
			{
				continue;
			}
			FSelvaBranchGrid G;
			G.Min = FVector3f(FCString::Atof(*P[1]), FCString::Atof(*P[2]), FCString::Atof(*P[3]));
			G.Cell = FCString::Atof(*P[4]);
			G.N = FIntVector(FCString::Atoi(*P[5]), FCString::Atoi(*P[6]), FCString::Atoi(*P[7]));
			const int32 Count = G.N.X * G.N.Y * G.N.Z;
			if (G.Cell <= 0.f || Count <= 0 || P[8].Len() * 4 < Count)
			{
				continue;
			}
			G.Bits.Init(false, Count);
			for (int32 I = 0; I < Count; ++I)
			{
				if ((FParse::HexDigit(P[8][I / 4]) >> (I % 4)) & 1)
				{
					G.Bits[I] = true;
				}
			}
			Table.Add(FName(*P[0]), MoveTemp(G));
		}
		UE_LOG(LogSelva, Log, TEXT("[Faune] branches des arbres à singes : %d arbre(s) relevé(s)"), Table.Num());
	}
	return Table;
}

static bool IsMonkeyTree(const FString& Name)
{
	const bool bTree = Name.Contains(TEXT("Ceiba")) || Name.Contains(TEXT("Ebony")) || Name.Contains(TEXT("Mahogany"))
		|| Name.Contains(TEXT("RainForestTree")) || Name.Contains(TEXT("ForestTreeCanopy")) || Name.Contains(TEXT("Mangifera"))
		|| Name.Contains(TEXT("RosewoodTree_L")) || Name.Contains(TEXT("RosewoodTree_M"));
	return bTree && !Name.Contains(TEXT("Dead")) && !Name.Contains(TEXT("Small")) && !Name.Contains(TEXT("Stump")) && !Name.Contains(TEXT("Debris"));
}

int32 ASelvaAnimal::BakeBranchTable(const UWorld* World)
{
	TSet<const UStaticMesh*> Done;
	TArray<FString> Lines;
	for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
	{
		const UStaticMesh* Mesh = IsValid(*It) && It->GetWorld() == World ? It->GetStaticMesh().Get() : nullptr;
		if (!Mesh || Done.Contains(Mesh) || !IsMonkeyTree(Mesh->GetName()))
		{
			continue;
		}
		Done.Add(Mesh);
		const FStaticMeshRenderData* Render = Mesh->GetRenderData();
		if (!Render || Render->LODResources.Num() == 0)
		{
			continue;
		}
		const FStaticMeshLODResources& Lod = Render->LODResources[0];
		const FPositionVertexBuffer& Positions = Lod.VertexBuffers.PositionVertexBuffer;
		if (!Positions.GetVertexData())
		{
			UE_LOG(LogSelva, Warning, TEXT("[Faune] branches : %s illisible (à lancer sans écran, -nullrhi)"), *Mesh->GetName());
			continue;
		}
		const float Top = Mesh->GetBoundingBox().Max.Z;
		FSelvaBranchGrid G;
		G.Cell = 16.f;
		G.Min = FVector3f(-400.f, -400.f, Top * 0.15f);
		G.N = FIntVector(50, 50, FMath::Max(1, FMath::CeilToInt32(Top * 0.25f / G.Cell)));
		const int32 Count = G.N.X * G.N.Y * G.N.Z;
		G.Bits.Init(false, Count);
		const FVector3f Max = G.Min + FVector3f(G.N) * G.Cell;
		auto Mark = [&G](const FVector3f& P)
		{
			const int32 X = FMath::FloorToInt32((P.X - G.Min.X) / G.Cell);
			const int32 Y = FMath::FloorToInt32((P.Y - G.Min.Y) / G.Cell);
			const int32 Z = FMath::FloorToInt32((P.Z - G.Min.Z) / G.Cell);
			if (X >= 0 && Y >= 0 && Z >= 0 && X < G.N.X && Y < G.N.Y && Z < G.N.Z)
			{
				G.Bits[(Z * G.N.Y + Y) * G.N.X + X] = true;
			}
		};
		const FIndexArrayView Indices = Lod.IndexBuffer.GetArrayView();
		for (int32 I = 0; I + 2 < Indices.Num(); I += 3)
		{
			const FVector3f A = Positions.VertexPosition(Indices[I]);
			const FVector3f B = Positions.VertexPosition(Indices[I + 1]);
			const FVector3f C = Positions.VertexPosition(Indices[I + 2]);
			if (FMath::Min3(A.X, B.X, C.X) > Max.X || FMath::Max3(A.X, B.X, C.X) < G.Min.X
				|| FMath::Min3(A.Y, B.Y, C.Y) > Max.Y || FMath::Max3(A.Y, B.Y, C.Y) < G.Min.Y
				|| FMath::Min3(A.Z, B.Z, C.Z) > Max.Z || FMath::Max3(A.Z, B.Z, C.Z) < G.Min.Z)
			{
				continue;
			}
			// Des points tous les 7 cm au plus sur le triangle.
			const float Edge = FMath::Max3(FVector3f::Dist(A, B), FVector3f::Dist(B, C), FVector3f::Dist(A, C));
			const int32 Steps = FMath::Clamp(FMath::CeilToInt32(Edge / 7.f), 1, 400);
			for (int32 U = 0; U <= Steps; ++U)
			{
				for (int32 V = 0; U + V <= Steps; ++V)
				{
					const float Fu = static_cast<float>(U) / Steps, Fv = static_cast<float>(V) / Steps;
					Mark(A + (B - A) * Fu + (C - A) * Fv);
				}
			}
		}
		FString Hex;
		Hex.Reserve(Count / 4 + 1);
		int32 Filled = 0;
		for (int32 I = 0; I < Count; I += 4)
		{
			int32 Nibble = 0;
			for (int32 K = 0; K < 4 && I + K < Count; ++K)
			{
				if (G.Bits[I + K]) { Nibble |= 1 << K; ++Filled; }
			}
			Hex.AppendChar(TEXT("0123456789ABCDEF")[Nibble]);
		}
		Lines.Add(FString::Printf(TEXT("%s %.1f %.1f %.1f %.1f %d %d %d %s"), *Mesh->GetName(), G.Min.X, G.Min.Y, G.Min.Z, G.Cell, G.N.X, G.N.Y, G.N.Z, *Hex));
		UE_LOG(LogSelva, Log, TEXT("[Faune] branches : %s, %d triangles, %d cases pleines sur %d"), *Mesh->GetName(), Indices.Num() / 3, Filled, Count);
	}
	if (Lines.Num() > 0)
	{
		Lines.Sort();
		FFileHelper::SaveStringArrayToFile(Lines, *BranchTablePath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		BranchTable(true);
	}
	return Lines.Num();
}

static bool PerchIsClear(const UWorld* World, const FVector& BarkPoint, const FVector& Out, const FCollisionQueryParams& Params,
	const UInstancedStaticMeshComponent* Ism, const FTransform& Instance)
{
	// La place du corps : de 24 à 68 cm de l'écorce, 54 cm de large, 1,4 m de haut. Aucune case pleine dedans.
	if (const FSelvaBranchGrid* Grid = Ism && Ism->GetStaticMesh() ? BranchTable().Find(Ism->GetStaticMesh()->GetFName()) : nullptr)
	{
		const FVector SideAxis = FVector::CrossProduct(Out, FVector::UpVector).GetSafeNormal();
		for (float D = 24.f; D <= 68.f; D += 11.f)
		{
			for (float S = -27.f; S <= 27.f; S += 9.f)
			{
				for (float Z = -70.f; Z <= 70.f; Z += 10.f)
				{
					if (Grid->Full(Instance.InverseTransformPosition(BarkPoint + Out * D + SideAxis * S + FVector(0.f, 0.f, Z))))
					{
						return false;
					}
				}
			}
		}
	}
	const FVector Side = FVector::CrossProduct(Out, FVector::UpVector).GetSafeNormal();
	for (const float D : { 30.f, 58.f })
	{
		for (const float S : { -28.f, 0.f, 28.f })
		{
			const FVector P = BarkPoint + Out * D + Side * S;
			FHitResult Hit;
			if (World->LineTraceSingleByChannel(Hit, P + FVector(0.f, 0.f, 80.f), P - FVector(0.f, 0.f, 80.f), ECC_Visibility, Params))
			{
				return false;
			}
		}
	}
	return true;
}
static TAutoConsoleVariable<int32> CVarSingeDeuxMains(TEXT("Selva.Singe.DeuxMains"), 1, TEXT("Singe accroché : 0 = une main, 1 = bras droit recopié en miroir sur le gauche, 2 = l'inverse"));
static TAutoConsoleVariable<float> CVarSingeSombre(TEXT("Selva.Singe.Sombre"), 0.7f, TEXT("Singe : facteur de la teinte de peau et de poil (14 déc. : beige ocre en plein soleil à 1)"));
static TAutoConsoleVariable<float> CVarSingeRayonMin(TEXT("Selva.Singe.RayonMin"), 20.f, TEXT("Singe accroché : rayon minimal du tronc (cm), écarte les troncs minces et les palmiers"));

bool ASelvaAnimal::bDebugDraw = false;

// ---------------------------------------------------------------------------------------
// Espèces (une seule table : tout réglage d'espèce se fait ici)
// ---------------------------------------------------------------------------------------

const FSelvaAnimalSpecies& SelvaAnimals::GetSpecies(ESelvaAnimalSpecies Species)
{
	static const FSelvaAnimalSpecies Table[] = {
		[]()
		{
			// Capybara : 50 kg, placide, en groupe près de l'eau ; part au trot vers l'eau quand on s'approche.
			FSelvaAnimalSpecies S;
			S.Name = TEXT("Capybara");
			S.Temperament = ESelvaTemperament::Skittish;
			S.Activity = ESelvaActivity::Both;
			S.Habitat = ESelvaHabitat::Riverbank;
			S.MaxHealth = 60.f;
			S.WalkSpeed = 140.f;
			S.RunSpeed = 520.f;
			S.FleeRadius = 900.f;
			S.SightRange = 2200.f;
			S.HearingRange = 1500.f;
			S.FireFear = 0.8f;
			S.CapsuleRadius = 38.f;
			S.CapsuleHalfHeight = 36.f;
			S.LegLength = 20.f;
			S.BodySize = FVector(100.f, 55.f, 50.f);
			S.HeadSize = FVector(36.f, 26.f, 28.f);
			S.Color = FLinearColor(0.42f, 0.29f, 0.17f);
			S.Meat = 3;
			S.Bones = 2;
			S.Hides = 1;
			S.GroupMin = 2;
			S.GroupMax = 5;
			S.SpawnWeight = 1.2f;
			S.MaxGroups = 3;
			return S;
		}(),
		[]()
		{
			// Pécari à lèvres blanches : en harde, charge et mord quand on s'approche ou qu'on blesse l'un d'eux.
			FSelvaAnimalSpecies S;
			S.Name = TEXT("Pécari");
			S.Temperament = ESelvaTemperament::Defensive;
			S.Activity = ESelvaActivity::Both;
			S.Habitat = ESelvaHabitat::ForestFloor;
			S.MaxHealth = 50.f;
			S.WalkSpeed = 180.f;
			S.RunSpeed = 600.f;
			S.FleeRadius = 700.f;
			S.AggroRadius = 400.f;
			S.SightRange = 1200.f;
			S.HearingRange = 1800.f;
			S.FireFear = 0.7f;
			S.BiteDamage = 8.f;
			S.AttackCooldown = 1.2f;
			S.CapsuleRadius = 38.f;
			S.CapsuleHalfHeight = 42.f;
			S.LegLength = 30.f;
			S.BodySize = FVector(105.f, 46.f, 54.f);
			S.HeadSize = FVector(36.f, 20.f, 22.f);
			S.Color = FLinearColor(0.2f, 0.18f, 0.16f);
			S.Meat = 2;
			S.Bones = 2;
			S.Hides = 1;
			S.GroupMin = 2;
			S.GroupMax = 5;
			S.SpawnWeight = 1.f;
			S.MaxGroups = 2; // 13 déc. : hardes de 4 à 8 jugées abusives
			return S;
		}(),
		[]()
		{
			// Daguet rouge : petit cerf farouche des clairières, fuit de loin et vite.
			FSelvaAnimalSpecies S;
			S.Name = TEXT("Daguet rouge");
			S.Temperament = ESelvaTemperament::Skittish;
			S.Activity = ESelvaActivity::Both;
			S.Habitat = ESelvaHabitat::Clearing;
			S.MaxHealth = 40.f;
			S.WalkSpeed = 160.f;
			S.RunSpeed = 750.f;
			S.FleeRadius = 1500.f;
			S.SightRange = 2800.f;
			S.HearingRange = 2400.f;
			S.FireFear = 0.9f;
			S.CapsuleRadius = 30.f;
			S.CapsuleHalfHeight = 52.f;
			S.LegLength = 55.f;
			S.BodySize = FVector(90.f, 34.f, 42.f);
			S.HeadSize = FVector(30.f, 16.f, 18.f);
			S.Color = FLinearColor(0.55f, 0.29f, 0.14f);
			S.Meat = 2;
			S.Bones = 3;
			S.Hides = 1;
			S.GroupMin = 1;
			S.GroupMax = 2;
			S.SpawnWeight = 0.8f;
			return S;
		}(),
		[]()
		{
			// Tapir : 250 kg, solitaire, surtout au crépuscule ; fuit, mais charge s'il est blessé et acculé.
			FSelvaAnimalSpecies S;
			S.Name = TEXT("Tapir");
			S.Temperament = ESelvaTemperament::Skittish;
			S.Activity = ESelvaActivity::Both;
			S.Habitat = ESelvaHabitat::Riverbank;
			S.MaxHealth = 150.f;
			S.WalkSpeed = 120.f;
			S.RunSpeed = 480.f;
			S.FleeRadius = 1000.f;
			S.SightRange = 1500.f;
			S.HearingRange = 2200.f;
			S.FireFear = 0.6f;
			S.BiteDamage = 15.f;
			S.BiteRange = 160.f;
			S.AttackCooldown = 1.5f;
			S.CapsuleRadius = 48.f;
			S.CapsuleHalfHeight = 55.f;
			S.LegLength = 35.f;
			S.BodySize = FVector(190.f, 80.f, 85.f);
			S.HeadSize = FVector(50.f, 34.f, 40.f);
			S.Color = FLinearColor(0.16f, 0.15f, 0.15f);
			S.Meat = 6;
			S.Bones = 4;
			S.Hides = 2;
			S.GroupMin = 1;
			S.GroupMax = 1;
			S.SpawnWeight = 0.35f;
			S.MaxAlive = 4;
			return S;
		}(),
		[]()
		{
			// Caïman : embusqué au bord de l'eau, détente courte et rapide, puis retour à l'eau.
			FSelvaAnimalSpecies S;
			S.Name = TEXT("Caïman");
			S.Temperament = ESelvaTemperament::Ambusher;
			S.Activity = ESelvaActivity::Both;
			S.Habitat = ESelvaHabitat::Water;
			S.MaxHealth = 120.f;
			S.WalkSpeed = 90.f;
			S.RunSpeed = 700.f;
			S.FleeRadius = 250.f;
			S.SightRange = 1500.f;
			S.HearingRange = 900.f;
			S.FireFear = 0.5f;
			S.BiteDamage = 25.f;
			S.BiteRange = 150.f;
			S.AttackCooldown = 3.f;
			S.StrikeRange = 450.f;
			S.CapsuleRadius = 40.f;
			S.CapsuleHalfHeight = 40.f;
			S.LegLength = 10.f;
			S.BodySize = FVector(230.f, 55.f, 30.f);
			S.HeadSize = FVector(60.f, 26.f, 18.f);
			S.Color = FLinearColor(0.16f, 0.2f, 0.12f);
			S.Meat = 4;
			S.Bones = 2;
			S.Hides = 1;
			S.GroupMin = 1;
			S.GroupMax = 1;
			S.SpawnWeight = 0.6f;
			S.MaxAlive = 6;
			return S;
		}(),
		[]()
		{
			// Jaguar : rôdeur de nuit. Suit à distance, attaque de dos ou un joueur seul ou blessé.
			FSelvaAnimalSpecies S;
			S.Name = TEXT("Jaguar");
			S.Temperament = ESelvaTemperament::Stalker;
			S.Activity = ESelvaActivity::Night;
			S.Habitat = ESelvaHabitat::ForestFloor;
			S.MaxHealth = 140.f;
			S.WalkSpeed = 220.f;
			S.RunSpeed = 820.f;
			S.FleeRadius = 1200.f;
			S.SightRange = 4000.f;
			S.SightHalfAngle = 80.f;
			S.bNightVision = true;
			S.HearingRange = 3000.f;
			S.FireFear = 1.f;
			S.BiteDamage = 30.f;
			S.BiteRange = 170.f;
			S.AttackCooldown = 1.6f;
			S.CapsuleRadius = 38.f;
			S.CapsuleHalfHeight = 45.f;
			S.LegLength = 40.f;
			S.BodySize = FVector(150.f, 42.f, 52.f);
			S.HeadSize = FVector(32.f, 26.f, 24.f);
			S.Color = FLinearColor(0.75f, 0.52f, 0.2f);
			S.Meat = 4;
			S.Bones = 3;
			S.Hides = 1;
			S.GroupMin = 1;
			S.GroupMax = 1;
			S.SpawnWeight = 0.25f;
			S.MaxAlive = 2;
			return S;
		}(),
		[]()
		{
			// Singe hurleur : troupe dans la canopée, crie l'alarme et s'éloigne de branche en branche.
			FSelvaAnimalSpecies S;
			S.Name = TEXT("Singe hurleur");
			S.Temperament = ESelvaTemperament::Skittish;
			S.Activity = ESelvaActivity::Day;
			S.Habitat = ESelvaHabitat::Canopy;
			S.MaxHealth = 25.f;
			S.WalkSpeed = 220.f;
			S.RunSpeed = 520.f;
			S.FleeRadius = 1200.f;
			S.SightRange = 3500.f;
			S.HearingRange = 2000.f;
			S.FireFear = 0.6f;
			S.CanopyHeight = 1400.f;
			S.AlarmCallRadius = 3000.f;
			S.CapsuleRadius = 22.f;
			S.CapsuleHalfHeight = 26.f;
			S.LegLength = 18.f;
			S.BodySize = FVector(45.f, 28.f, 32.f);
			S.HeadSize = FVector(18.f, 16.f, 17.f);
			S.Color = FLinearColor(0.35f, 0.16f, 0.08f);
			S.Meat = 1;
			S.Bones = 1;
			S.Hides = 0;
			S.GroupMin = 3;
			S.GroupMax = 6;
			S.SpawnWeight = 0.8f;
			S.MaxGroups = 2;
			return S;
		}(),
		[]()
		{
			// Fer-de-lance : serpent venimeux immobile dans les feuilles, mord quand on passe à côté.
			FSelvaAnimalSpecies S;
			S.Name = TEXT("Fer-de-lance");
			S.Temperament = ESelvaTemperament::Ambusher;
			S.Activity = ESelvaActivity::Both;
			S.Habitat = ESelvaHabitat::ForestFloor;
			S.MaxHealth = 15.f;
			S.WalkSpeed = 60.f;
			S.RunSpeed = 160.f;
			S.FleeRadius = 150.f;
			S.SightRange = 600.f;
			S.HearingRange = 500.f;
			S.FireFear = 0.3f;
			S.BiteDamage = 10.f;
			S.BiteRange = 190.f;
			S.AttackCooldown = 2.5f;
			S.StrikeRange = 180.f;
			S.VenomDamage = 3.f;
			S.VenomSeconds = 8;
			S.CapsuleRadius = 16.f;
			S.CapsuleHalfHeight = 16.f;
			S.LegLength = 0.f;
			S.BodySize = FVector(140.f, 12.f, 10.f);
			S.HeadSize = FVector(12.f, 9.f, 7.f);
			S.Color = FLinearColor(0.38f, 0.3f, 0.18f);
			S.Meat = 1;
			S.Bones = 0;
			S.Hides = 1;
			S.GroupMin = 1;
			S.GroupMax = 1;
			S.SpawnWeight = 0.5f;
			S.MaxAlive = 6;
			return S;
		}(),
	};
	static_assert(UE_ARRAY_COUNT(Table) == static_cast<int32>(ESelvaAnimalSpecies::Count), "une fiche par espèce");
	const int32 Index = FMath::Clamp(static_cast<int32>(Species), 0, static_cast<int32>(UE_ARRAY_COUNT(Table)) - 1);
	return Table[Index];
}

bool SelvaAnimals::ParseSpecies(const FString& Text, ESelvaAnimalSpecies& Out)
{
	static const struct { const TCHAR* A; const TCHAR* B; ESelvaAnimalSpecies S; } Names[] = {
		{ TEXT("Capybara"), TEXT("Capy"), ESelvaAnimalSpecies::Capybara },
		{ TEXT("Peccary"), TEXT("Pecari"), ESelvaAnimalSpecies::Peccary },
		{ TEXT("Deer"), TEXT("Daguet"), ESelvaAnimalSpecies::Deer },
		{ TEXT("Tapir"), TEXT("Tapir"), ESelvaAnimalSpecies::Tapir },
		{ TEXT("Caiman"), TEXT("Caïman"), ESelvaAnimalSpecies::Caiman },
		{ TEXT("Jaguar"), TEXT("Jaguar"), ESelvaAnimalSpecies::Jaguar },
		{ TEXT("Monkey"), TEXT("Singe"), ESelvaAnimalSpecies::Monkey },
		{ TEXT("Snake"), TEXT("Serpent"), ESelvaAnimalSpecies::Snake },
	};
	for (const auto& N : Names)
	{
		if (Text.Equals(N.A, ESearchCase::IgnoreCase) || Text.Equals(N.B, ESearchCase::IgnoreCase))
		{
			Out = N.S;
			return true;
		}
	}
	return false;
}

const TCHAR* SelvaAnimals::GetStateName(ESelvaAnimalState State)
{
	switch (State)
	{
	case ESelvaAnimalState::Wander: return TEXT("erre");
	case ESelvaAnimalState::Flee: return TEXT("fuit");
	case ESelvaAnimalState::Attack: return TEXT("attaque");
	case ESelvaAnimalState::Dead: return TEXT("mort");
	case ESelvaAnimalState::Alert: return TEXT("alerte");
	case ESelvaAnimalState::Ambush: return TEXT("embusqué");
	case ESelvaAnimalState::Stalk: return TEXT("rôde");
	case ESelvaAnimalState::ReturnHome: return TEXT("rentre");
	case ESelvaAnimalState::Rest: return TEXT("repos");
	default: return TEXT("?");
	}
}

// ---------------------------------------------------------------------------------------
// Acteur
// ---------------------------------------------------------------------------------------

ASelvaAnimal::ASelvaAnimal()
{
	bReplicates = true;
	PrimaryActorTick.bCanEverTick = true;
	AIControllerClass = AAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	bUseControllerRotationYaw = false;
	SetCanBeDamaged(true);
	// Réseau : vu jusqu'à 200 m (anneau d'apparition 60-150 m), mis à jour 2 à 10 fois par seconde.
	SetNetCullDistanceSquared(FMath::Square(20000.f));
	SetNetUpdateFrequency(10.f);
	SetMinNetUpdateFrequency(2.f);

	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->bOrientRotationToMovement = true;
	Move->RotationRate = FRotator(0.f, 320.f, 0.f);
	Move->MaxWalkSpeed = 150.f;
	Move->bRunPhysicsWithNoController = true;
	Move->BrakingDecelerationFlying = 1200.f;

	// La capsule arrête les traces de visée (coups, flèches, E pour dépecer).
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	GetMesh()->SetVisibility(false);
	GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// Boîte du corps entier (caïman, jaguar : le corps dépasse la capsule) : visée, coups, flèches ;
	// jamais de collision avec les joueurs ni la caméra.
	HitBox = CreateDefaultSubobject<UBoxComponent>(TEXT("HitBox"));
	HitBox->SetupAttachment(GetCapsuleComponent());
	HitBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	HitBox->SetCollisionObjectType(ECC_WorldDynamic);
	HitBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	HitBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	HitBox->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	HitBox->SetGenerateOverlapEvents(false);
	HitBox->SetCanEverAffectNavigation(false);

	// Équilibre : un coup chargé le fait vaciller (il ne fuit ni ne mord pendant ce temps).
	CreateDefaultSubobject<USelvaPoiseComponent>(TEXT("Poise"))->MaxPoise = 25.f;
}

void ASelvaAnimal::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaAnimal, Species);
	DOREPLIFETIME(ASelvaAnimal, State);
	DOREPLIFETIME(ASelvaAnimal, bSkinned);
	DOREPLIFETIME(ASelvaAnimal, HitCount);
	DOREPLIFETIME(ASelvaAnimal, ArborMode);
}

void ASelvaAnimal::OnRep_HitCount()
{
	PlayHitReaction();
}

void ASelvaAnimal::PlayHitReaction()
{
	if (GetNetMode() == NM_DedicatedServer || IsDead())
	{
		return;
	}
	// 13 déc. (« ils ne bougent pas quand on les tape ») : le corps sursaute, et le cochon et le daguet
	// jouent leur animation de coup.
	FlinchTime = 0.35f;
	FlinchSide = FMath::RandBool() ? 1.f : -1.f;
	USkeletalMeshComponent* Skin = GetMesh();
	const TCHAR* HitPath = Species == ESelvaAnimalSpecies::Peccary ? TEXT("/Game/AnimalVarietyPack/Pig/Animations/ANIM_Pig_GetHit.ANIM_Pig_GetHit")
		: Species == ESelvaAnimalSpecies::Deer ? TEXT("/Game/AnimalVarietyPack/DeerStagAndDoe/Animations/ANIM_DeerDoe_GetHit.ANIM_DeerDoe_GetHit") : nullptr;
	UAnimSequenceBase* Hit = bHasModel && Skin && HitPath ? LoadObject<UAnimSequenceBase>(nullptr, HitPath, nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
	if (Hit)
	{
		Skin->PlayAnimation(Hit, false);
		Skin->SetPlayRate(1.2f);
		CurrentAnim = Hit;
		HitAnimUntil = GetWorld()->GetTimeSeconds() + Hit->GetPlayLength() / 1.2f;
	}
}

bool ASelvaAnimal::FindTreeCrown(const UWorld* World, const FVector& Near, float Radius, FVector& OutCrown, FVector* OutTrunkBase, FVector* OutTrunkTop, FVector* OutTrunkAxis, const AActor* Self, int32 MaxPerTree)
{
	if (!World)
	{
		return false;
	}
	float BestDistSq = TNumericLimits<float>::Max();
	bool bFound = false;
	for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
	{
		const UInstancedStaticMeshComponent* Ism = *It;
		if (!IsValid(Ism) || Ism->GetWorld() != World || !Ism->GetStaticMesh() || Ism->GetInstanceCount() == 0
			|| !Ism->Bounds.GetBox().ExpandBy(Radius).IsInsideOrOn(Near))
		{
			continue;
		}
		const FString Name = Ism->GetStaticMesh()->GetName();
		// 13 déc. : seulement les feuillus à vraies branches (ceiba, acajou, ébène, palissandre...) ; plus de
		// palmiers, cocotiers ni bananiers, où un singe posé dans les palmes semblait flotter.
		// 14 déc. (Hugo : « limiter les singes à certains types d'arbres ») : seulement les grands feuillus à tronc
		// épais et maîtresses branches ; plus les jeunes arbres fins (ThinLeaf, ForestTree_M, Nephelium) où la troupe
		// semblait flotter entre des branches de quelques centimètres.
		const bool bTree = Name.Contains(TEXT("Ceiba")) || Name.Contains(TEXT("Ebony")) || Name.Contains(TEXT("Mahogany"))
			|| Name.Contains(TEXT("RainForestTree")) || Name.Contains(TEXT("ForestTreeCanopy")) || Name.Contains(TEXT("Mangifera"))
			|| Name.Contains(TEXT("RosewoodTree_L")) || Name.Contains(TEXT("RosewoodTree_M"));
		if (!bTree || Name.Contains(TEXT("Dead")) || Name.Contains(TEXT("Small")) || Name.Contains(TEXT("Stump")) || Name.Contains(TEXT("Debris")))
		{
			continue;
		}
		const float MeshTop = Ism->GetStaticMesh()->GetBoundingBox().Max.Z;
		for (const int32 Id : Ism->GetInstancesOverlappingSphere(Near, Radius, true))
		{
			FTransform T;
			if (!Ism->GetInstanceTransform(Id, T, true))
			{
				continue;
			}
			// Arbre coupé (instance écrasée) ou trop petit : pas de cime.
			const float Top = MeshTop * T.GetScale3D().Z;
			if (Top < 800.f)
			{
				continue;
			}
			const float DistSq = FVector::DistSquared2D(T.GetLocation(), Near);
			if (DistSq < BestDistSq)
			{
				// Le long de l'axe de l'arbre (il peut pencher), aux deux tiers : là où le tronc se divise en
				// maîtresses branches. Puis contre l'écorce, du côté du point voulu.
				FVector Axis = T.TransformPosition(FVector(0.f, 0.f, MeshTop * 0.66f));
				FVector Side = Near - Axis;
				Side.Z = 0.f;
				Side = Side.IsNearlyZero() ? FVector(1.f, 0.f, 0.f) : Side.GetSafeNormal();
				if (MaxPerTree > 0)
				{
					// 14 déc. (Hugo : « 2 max par arbre ») : un arbre plein est sauté ; le deuxième singe prend l'autre
					// côté du tronc, un peu plus bas, pour qu'ils ne se chevauchent pas.
					int32 Count = 0;
					FVector Other = FVector::ZeroVector;
					for (TActorIterator<ASelvaAnimal> A(const_cast<UWorld*>(World)); A; ++A)
					{
						if (*A != Self && !A->IsDead() && A->Species == ESelvaAnimalSpecies::Monkey && A->ArborMode == 0
							&& FVector::Dist2D(A->GetActorLocation(), T.GetLocation()) < 450.f && A->GetActorLocation().Z > T.GetLocation().Z + 150.f) // sur ce tronc, à n'importe quelle hauteur
						{
							++Count;
							Other = A->GetActorLocation();
						}
					}
					if (Count >= MaxPerTree)
					{
						continue;
					}
					if (Count > 0)
					{
						const FVector Away = FVector(Axis.X - Other.X, Axis.Y - Other.Y, 0.f);
						Side = Away.IsNearlyZero() ? -Side : Away.GetSafeNormal();
						Axis.Z -= 90.f;
					}
				}
				FVector Perch = Axis + Side * 45.f;
				FHitResult Bark;
				const FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaTreePerch), true);
				if (MaxPerTree > 0)
				{
					// 14 déc. (« il y a toujours un singe qui vole ») : le rayon long touchait parfois une feuille du même
					// arbre à 2 m du tronc, et le singe s'y accrochait dans le vide. Rayons courts, de près, et l'écorce
					// doit être à moins de 70 cm de l'axe ; sinon cet arbre n'a pas de prise de ce côté.
					// Les grands feuillus du pack n'ont de collision que sur le bas du tronc (jusqu'au tiers environ, 8 m sur un
					// acajou de 28 m) : au-dessus, rien ne prouve qu'il y a du bois. Le singe s'accroche au plus haut du tronc plein.
					bool bBark = false;
					const float Drop = (Axis.Z - T.GetLocation().Z) / FMath::Max(MeshTop * 0.66f, 1.f);
					for (const float Frac : { 0.32f, 0.29f, 0.26f, 0.23f, 0.2f })
					{
						const FVector At = T.TransformPosition(FVector(0.f, 0.f, MeshTop * Frac)) - FVector(0.f, 0.f, Axis.Z - T.TransformPosition(FVector(0.f, 0.f, MeshTop * 0.66f)).Z);
						for (const float Turn : { 0.f, 25.f, -25.f })
						{
							const FVector Dir = Side.RotateAngleAxis(Turn, FVector::UpVector);
							for (const float From : { 150.f, 80.f })
							{
								if (!bBark && World->LineTraceSingleByChannel(Bark, At + Dir * From, At, ECC_Visibility, Params) && Bark.GetComponent() == Ism
									&& FVector::Dist2D(Bark.ImpactPoint, At) < FMath::Min(70.f, From - 5.f)
									&& FVector::Dist2D(Bark.ImpactPoint, At) >= CVarSingeRayonMin.GetValueOnGameThread() // 14 déc. : pas de tronc de 15-25 cm ni de palmier
									&& PerchIsClear(World, Bark.ImpactPoint, Dir, Params, Ism, T)) // 15 déc. : pas de branche dans le corps du singe
								{
									Side = Dir;
									Axis = At;
									Perch = Bark.ImpactPoint + Dir * 14.f;
									bBark = true;
								}
							}
						}
						if (bBark)
						{
							break;
						}
					}
					if (!bBark)
					{
						continue;
					}
				}
				else if (World->LineTraceSingleByChannel(Bark, Axis + Side * 500.f, Axis, ECC_Visibility, Params) && Bark.GetComponent() == Ism)
				{
					Perch = Bark.ImpactPoint + Side * 30.f;
				}
				BestDistSq = DistSq;
				OutCrown = Perch;
				bFound = true;
				if (MaxPerTree > 0)
				{
					UE_LOG(LogSelva, Log, TEXT("[Faune] prise possible : %s en %s"), *Name, *Perch.ToCompactString());
				}
				if (OutTrunkAxis)
				{
					// Le pied du tronc, ou (pour un singe qui s'y accroche) l'axe à la hauteur de sa prise.
					*OutTrunkAxis = MaxPerTree > 0 ? FVector(Axis.X, Axis.Y, Perch.Z) : T.GetLocation();
				}
				if (OutTrunkBase || OutTrunkTop)
				{
					// Le tronc lui-même, du même côté : son rayon mesuré à 1,5 m, puis l'axe de l'arbre (qui peut pencher)
					// jusqu'à mi-hauteur, là où il se divise. Le singe y grimpe contre l'écorce (13 déc. : sur la ligne
					// pied-perchoir, il montait dans le vide à côté de l'arbre).
					const float ScaleZ = FMath::Max(FMath::Abs(T.GetScale3D().Z), 0.01f);
					const FVector Axis150 = T.TransformPosition(FVector(0.f, 0.f, 150.f / ScaleZ));
					// Trois mesures autour de ce côté, la plus petite : une liane ou un nœud ne l'écarte pas du tronc.
					float Radius0 = 40.f;
					bool bMeasured = false;
					for (const float Turn : { 0.f, 35.f, -35.f })
					{
						const FVector Dir = Side.RotateAngleAxis(Turn, FVector::UpVector);
						FHitResult Low;
						if (World->LineTraceSingleByChannel(Low, Axis150 + Dir * 500.f, Axis150, ECC_Visibility, Params) && Low.GetComponent() == Ism)
						{
							const float R = FMath::Clamp(FVector::Dist2D(Low.ImpactPoint, Axis150), 8.f, 150.f);
							Radius0 = bMeasured ? FMath::Min(Radius0, R) : R;
							bMeasured = true;
						}
					}
					if (OutTrunkBase)
					{
						*OutTrunkBase = T.GetLocation() + Side * (Radius0 + 16.f);
					}
					if (OutTrunkTop)
					{
						// Le rayon à mi-hauteur, mesuré lui aussi (13 déc. : le pied évasé donnait un haut de tronc trop
						// large, et le singe montait à 30 cm de l'écorce). Rayons courts, de près, pour ne pas toucher
						// les feuilles d'abord ; la plus petite de cinq mesures.
						const FVector AxisMid = T.TransformPosition(FVector(0.f, 0.f, MeshTop * 0.5f));
						float RadiusMid = Radius0 * 0.7f;
						bool bMid = false;
						for (const float Turn : { 0.f, 35.f, -35.f, 70.f, -70.f })
						{
							const FVector Dir = Side.RotateAngleAxis(Turn, FVector::UpVector);
							FHitResult Mid;
							if (World->LineTraceSingleByChannel(Mid, AxisMid + Dir * 120.f, AxisMid, ECC_Visibility, Params) && Mid.GetComponent() == Ism)
							{
								const float R = FMath::Clamp(FVector::Dist2D(Mid.ImpactPoint, AxisMid), 4.f, Radius0);
								RadiusMid = bMid ? FMath::Min(RadiusMid, R) : R;
								bMid = true;
							}
						}
						*OutTrunkTop = AxisMid + Side * (RadiusMid + 16.f);
					}
				}
			}
		}
	}
	return bFound;
}

namespace
{
	// 14 déc. : image figée de ClimbIdle pour le singe accroché à l'arrêt (secondes ; négatif = animation jouée).
	TAutoConsoleVariable<float> CVarSingePrise(TEXT("Selva.Singe.Prise"), 0.5f, TEXT("Singe accroché : instant figé de l'animation de prise (fraction 0-1 de sa durée), négatif = la joue en boucle"));
	TAutoConsoleVariable<FString> CVarSingePriseAnim(TEXT("Selva.Singe.PriseAnim"), TEXT("ClimbIdle"), TEXT("Singe accroché : animation figée (nom après SK_Singe_Anim_)"));
	TAutoConsoleVariable<float> CVarSingePenche(TEXT("Selva.Singe.Penche"), 22.f, TEXT("Singe accroché : bascule du corps vers le tronc (degrés)"));
	TAutoConsoleVariable<float> CVarSingeDecale(TEXT("Selva.Singe.Decale"), 18.f, TEXT("Singe accroché : corps décalé sur le côté pour centrer le tronc entre les deux mains (cm)"));
	TAutoConsoleVariable<float> CVarSingeAvance(TEXT("Selva.Singe.Avance"), 12.f, TEXT("Singe accroché : corps avancé vers le tronc (cm)"));
	bool GSelvaSpawnOnGround = false; // captures : « animal Monkey 500 calm 0 sol »
	// Captures : caméra fixe qui suit du regard une bête (« animalcam Monkey 900 170 60 sol suivi »).
	TWeakObjectPtr<ACameraActor> GSelvaAnimalCam;
	TWeakObjectPtr<ASelvaAnimal> GSelvaCamFollow;
}

ASelvaAnimal* ASelvaAnimal::SpawnAnimal(UWorld* World,ESelvaAnimalSpecies InSpecies, const FVector& GroundPoint, float Yaw)
{
	if (!World)
	{
		return nullptr;
	}
	const FSelvaAnimalSpecies& Data = SelvaAnimals::GetSpecies(InSpecies);
	// Les singes vivent dans la canopée : posés dans la cime du vrai arbre le plus proche. Sans arbre autour
	// (plage, clairière), au sol : avant, ils flottaient à 14 m au-dessus du sol partout.
	FVector Where = GroundPoint + FVector(0.f, 0.f, Data.CapsuleHalfHeight + 4.f);
	FVector Crown;
	FVector PerchAt = FVector::ZeroVector;
	bool bInTree = false;
	if (Data.CanopyHeight > 0.f && !GSelvaSpawnOnGround)
	{
		// 13 déc. (singe debout sur le sable de la plage) : sans feuillu à 30 m, pas de singe du tout.
		// 14 déc. : deux singes par arbre au plus, chacun accroché contre l'écorce (avant : posés à 1-2,5 m du
		// point, dans le vide entre les branches).
		FVector TrunkAt;
		if (!FindTreeCrown(World, GroundPoint, 3000.f, Crown, nullptr, nullptr, &TrunkAt, nullptr, 2))
		{
			return nullptr;
		}
		Where = Crown;
		PerchAt = TrunkAt;
		Yaw = (TrunkAt - Crown).Rotation().Yaw;
		bInTree = true;
	}
	const FTransform Transform(FRotator(0.f, Yaw, 0.f), Where);
	ASelvaAnimal* Animal = World->SpawnActorDeferred<ASelvaAnimal>(ASelvaAnimal::StaticClass(), Transform, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (Animal)
	{
		Animal->bStartInTree = bInTree;
		Animal->bHasPerch = bInTree;
		Animal->PerchTrunk = PerchAt;
		Animal->Species = InSpecies;
		Animal->ApplySpecies();
		Animal->FinishSpawning(Transform);
	}
	return Animal;
}

int32 ASelvaAnimal::SpawnHerd(UWorld* World, ESelvaAnimalSpecies InSpecies, const FVector& GroundPoint, int32 Count, TArray<ASelvaAnimal*>* OutSpawned)
{
	const FSelvaAnimalSpecies& Data = SelvaAnimals::GetSpecies(InSpecies);
	const int32 Size = Count > 0 ? Count : FMath::RandRange(Data.GroupMin, FMath::Max(Data.GroupMin, Data.GroupMax));
	USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(World);
	const float Yaw = FMath::FRandRange(0.f, 360.f);
	ASelvaAnimal* Chief = SpawnAnimal(World, InSpecies, GroundPoint, Yaw);
	if (!Chief)
	{
		return 0;
	}
	const int32 Herd = (Size > 1 && Wildlife) ? Wildlife->NewHerdId() : 0;
	Chief->HerdId = Herd;
	if (OutSpawned)
	{
		OutSpawned->Add(Chief);
	}
	int32 Spawned = 1;
	for (int32 i = 1; i < Size; ++i)
	{
		// Un point autour du chef, sur la terre ferme (sauf le caïman) : la harde ne déborde pas dans l'eau.
		FVector Offset = FVector::ZeroVector;
		FVector Spot = GroundPoint;
		bool bFound = false;
		FVector DryFallback = FVector::ZeroVector;
		FVector DryOffset = FVector::ZeroVector;
		bool bHasDry = false;
		for (int32 Attempt = 0; Attempt < 8 && !bFound; ++Attempt)
		{
			const float Angle = FMath::FRandRange(0.f, 2.f * PI);
			Offset = FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * FMath::FRandRange(150.f, 500.f);
			Spot = GroundPoint + Offset;
			FVector Ground;
			if (Wildlife && Wildlife->TraceGround(Spot, Ground))
			{
				Spot = Ground;
			}
			bFound = !Wildlife || Data.Habitat == ESelvaHabitat::Water || !Wildlife->IsWaterAt(Spot);
			// 13 déc. : une bête de berge (capybara) reste près de l'eau comme son chef, pas seulement lui.
			if (bFound && !bHasDry)
			{
				bHasDry = true;
				DryFallback = Spot;
				DryOffset = Offset;
			}
			bFound &= !Wildlife || Data.Habitat != ESelvaHabitat::Riverbank || Wildlife->IsNearWater(Spot, 1500.f);
		}
		if (!bFound && bHasDry)
		{
			// Pas d'eau assez près autour du chef (posé à la main loin de l'eau) : la troupe reste groupée quand même.
			bFound = true;
			Spot = DryFallback;
			Offset = DryOffset;
		}
		if (!bFound)
		{
			continue;
		}
		ASelvaAnimal* Mate = SpawnAnimal(World, InSpecies, Spot, Yaw + FMath::FRandRange(-40.f, 40.f));
		if (!Mate)
		{
			continue;
		}
		Mate->HerdId = Herd;
		Mate->Leader = Chief;
		Mate->FollowOffset = Chief->GetActorRotation().UnrotateVector(FVector(Offset.X, Offset.Y, 0.f));
		++Spawned;
		if (OutSpawned)
		{
			OutSpawned->Add(Mate);
		}
	}
	return Spawned;
}

FString ASelvaAnimal::GetDisplayName() const
{
	return GetSpeciesData().Name;
}

void ASelvaAnimal::ApplySpecies()
{
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
	GetCapsuleComponent()->SetCapsuleSize(Data.CapsuleRadius, Data.CapsuleHalfHeight);
	GetCharacterMovement()->MaxWalkSpeed = Data.WalkSpeed;
	GetCharacterMovement()->MaxFlySpeed = Data.WalkSpeed;
	if (HitBox)
	{
		HitBox->SetBoxExtent(FVector(FMath::Max(Data.BodySize.X * 0.5f, 10.f), FMath::Max(Data.BodySize.Y * 0.5f, 10.f), FMath::Max(Data.BodySize.Z * 0.5f, 8.f)));
		HitBox->SetRelativeLocation(FVector(0.f, 0.f, -Data.CapsuleHalfHeight + Data.LegLength + Data.BodySize.Z * 0.5f));
	}
	if (HasAuthority() && State != ESelvaAnimalState::Dead)
	{
		Health = Data.MaxHealth;
	}
}

void ASelvaAnimal::BeginPlay()
{
	Super::BeginPlay();
	ApplySpecies();
	Home = GetActorLocation();
	NextWanderTime = GetWorld()->GetTimeSeconds() + FMath::FRandRange(0.5f, 4.f);
	ThinkCooldown = FMath::FRandRange(0.f, 0.25f); // étale les réflexions sur plusieurs images
	if (HasAuthority())
	{
		if (IsArboreal())
		{
			// Dans un arbre (posé haut au-dessus du sol) : se déplace de cime en cime. Sinon, marche au sol.
			// (Le rayon vers le sol toucherait l'arbre lui-même : on retrouve la cime où il a été posé.)
			// Posé dans une cime : y reste (avant, une autre cime trouvée plus près pouvait le faire tomber au sol,
			// d'où un singe marchant sur la plage).
			FVector Crown;
			if (bStartInTree || (FindTreeCrown(GetWorld(), GetActorLocation(), 500.f, Crown) && FMath::Abs(Crown.Z - GetActorLocation().Z) < 400.f))
			{
				GetCharacterMovement()->SetMovementMode(MOVE_Flying);
			}
			else
			{
				ArborMode = 3; // posé au sol (commande de capture) : il cherchera un tronc
				GroundUntil = GetWorld()->GetTimeSeconds() + FMath::FRandRange(20.f, 50.f);
			}
			NextDescentTime = GetWorld()->GetTimeSeconds() + FMath::FRandRange(20.f, 90.f);
		}
		if (GetSpeciesData().Temperament == ESelvaTemperament::Ambusher)
		{
			State = ESelvaAnimalState::Ambush;
		}
		if (USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this))
		{
			Wildlife->RegisterAnimal(this);
		}
	}
	if (GetNetMode() != NM_DedicatedServer)
	{
		BuildVisual();
	}
}

void ASelvaAnimal::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this))
	{
		Wildlife->UnregisterAnimal(this);
	}
	GetWorldTimerManager().ClearTimer(SettleTimer);
	Super::EndPlay(EndPlayReason);
}

void ASelvaAnimal::OnRep_Species()
{
	ApplySpecies();
	if (bVisualBuilt)
	{
		bVisualBuilt = false;
		BuildVisual();
	}
}

void ASelvaAnimal::OnRep_State()
{
	if (State == ESelvaAnimalState::Dead)
	{
		// Les joueurs passent à travers la carcasse ; elle reste visable pour le dépeçage.
		GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	}
}

void ASelvaAnimal::SetState(ESelvaAnimalState NewState)
{
	if (State == NewState)
	{
		return;
	}
	State = NewState;
	StateTime = 0.f;
	bHasMoveTarget = false;
	bRunning = NewState == ESelvaAnimalState::Flee || NewState == ESelvaAnimalState::Attack;
	if (NewState == ESelvaAnimalState::Attack)
	{
		BitesThisAttack = 0;
	}
	ForceNetUpdate();
	OnRep_State();
}

void ASelvaAnimal::SetSignificance(int32 Level)
{
	Level = FMath::Clamp(Level, 0, 2);
	if (Level == Significance)
	{
		return;
	}
	Significance = Level;
	// 13 déc. : à 10 puis 3 pas par seconde, les animaux avançaient par saccades dès 40 m. Le déplacement
	// reste à chaque image jusqu'à 100 m, puis 20 fois par seconde ; seule la réflexion ralentit avec la distance.
	SetActorTickInterval(Level == 2 ? 0.05f : 0.f);
	GetCharacterMovement()->SetComponentTickInterval(Level == 2 ? 0.05f : 0.f);
}

float ASelvaAnimal::GetThinkInterval() const
{
	return Significance == 0 ? 0.25f : (Significance == 1 ? 0.5f : 1.5f);
}

// ---------------------------------------------------------------------------------------
// Mouvement (serveur)
// ---------------------------------------------------------------------------------------

void ASelvaAnimal::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (GSelvaCamFollow.Get() == this && GSelvaAnimalCam.IsValid())
	{
		const FVector Look = (VisualRoot ? VisualRoot->GetComponentLocation() : GetActorLocation()) + FVector(0.f, 0.f, 25.f);
		GSelvaAnimalCam->SetActorRotation((Look - GSelvaAnimalCam->GetActorLocation()).Rotation());
	}
	if (GetNetMode() != NM_DedicatedServer)
	{
		UpdateVisual(DeltaSeconds);
	}
	if (!HasAuthority() || IsDead())
	{
		return;
	}
	// Vacille après un gros coup : pas de décision ni de morsure ; mais un animal qui fuit continue de
	// s'éloigner (13 déc. : un capybara frappé 5 fois en 4 s restait planté sur place).
	const USelvaPoiseComponent* Poise = FindComponentByClass<USelvaPoiseComponent>();
	const bool bStaggered = Poise && Poise->IsStaggered();
	if (bStaggered && State != ESelvaAnimalState::Flee)
	{
		return;
	}
	StateTime += DeltaSeconds;
	ThinkCooldown -= DeltaSeconds;
	if (ThinkCooldown <= 0.f && !bStaggered)
	{
		ThinkCooldown = GetThinkInterval();
		Think();
	}
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->MaxWalkSpeed = bRunning ? Data.RunSpeed : Data.WalkSpeed;
	Move->MaxFlySpeed = Move->MaxWalkSpeed;
	if (ArborMode == 1 || ArborMode == 2)
	{
		TickClimb(DeltaSeconds);
		return;
	}
	if (!bHasMoveTarget || IsDead())
	{
		StuckTime = 0.f;
		if (!IsDead() && bHasPerch && ArborMode == 0 && Move->MovementMode == MOVE_Flying)
		{
			// 14 déc. : arrêté dans l'arbre, il se tourne vers le tronc et s'y tient (pose « accroché »).
			Move->StopMovementImmediately();
			const FVector ToTrunk = FVector(PerchTrunk.X, PerchTrunk.Y, 0.f) - FVector(GetActorLocation().X, GetActorLocation().Y, 0.f);
			if (ToTrunk.SizeSquared() > 1.f)
			{
				const FRotator Want(0.f, ToTrunk.Rotation().Yaw, 0.f);
				SetActorRotation(FMath::RInterpTo(GetActorRotation(), Want, DeltaSeconds, 6.f));
			}
		}
		return;
	}
	FVector To = MoveTarget - GetActorLocation();
	const bool bTree = IsArboreal() && Move->MovementMode == MOVE_Flying;
	if (!bTree)
	{
		To.Z = 0.f;
	}
	if (To.Size2D() < 70.f && (!bTree || FMath::Abs(To.Z) < 150.f))
	{
		bHasMoveTarget = false;
		return;
	}
	FVector Direction = FVector(To.X, To.Y, 0.f).GetSafeNormal();
	if (bTree)
	{
		// De branche en branche : garde sa hauteur dans la canopée.
		Direction = (Direction + FVector(0.f, 0.f, FMath::Clamp(To.Z / 300.f, -1.f, 1.f))).GetSafeNormal();
	}
	else if (!CanEnterWater())
	{
		// Jamais un pas dans l'eau (13 déc. : les pécaris entraient dans la rivière en fuyant ou en suivant
		// leur chef) : le sol 1,5 m devant est vérifié 4 fois par seconde ; de l'eau devant, on s'arrête là.
		WaterCheckCooldown -= DeltaSeconds;
		if (WaterCheckCooldown <= 0.f)
		{
			WaterCheckCooldown = 0.25f;
			const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this);
			bool bFound = false;
			const FVector Ahead = GroundUnder(GetActorLocation() + Direction * (150.f + GetCapsuleComponent()->GetScaledCapsuleRadius()), bFound);
			if (Wildlife && bFound && Wildlife->IsWaterAt(Ahead))
			{
				bHasMoveTarget = false;
				GetCharacterMovement()->StopActiveMovement();
				return;
			}
		}
	}
	AddMovementInput(Direction, 1.f);
	// Coincé contre un tronc ou un rocher : on change de direction.
	StuckTime = GetVelocity().Size() < 25.f ? StuckTime + DeltaSeconds : 0.f;
	if (StuckTime > 1.2f)
	{
		StuckTime = 0.f;
		++StuckCount;
		const FVector Flat = FVector(To.X, To.Y, 0.f).GetSafeNormal();
		const FVector Side = FVector::CrossProduct(Flat, FVector::UpVector) * (FMath::RandBool() ? 1.f : -1.f);
		MoveTarget = GetActorLocation() + Side * 600.f + Flat * 200.f + FVector(0.f, 0.f, bTree ? To.Z : 0.f);
	}
}

FVector ASelvaAnimal::GroundUnder(const FVector& At, bool& bOutFound) const
{
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaAnimalGround), false, this);
	bOutFound = GetWorld()->LineTraceSingleByChannel(Hit, At + FVector(0.f, 0.f, 2000.f), At - FVector(0.f, 0.f, 4000.f), ECC_WorldStatic, Params);
	return bOutFound ? FVector(Hit.ImpactPoint) : At;
}

void ASelvaAnimal::MoveTo(const FVector& Target, bool bRun)
{
	MoveTarget = Target;
	if (IsArboreal() && GetCharacterMovement()->MovementMode == MOVE_Flying)
	{
		// 13 déc. (« les singes volent ») : plus de traversée d'arbre en arbre par les airs. Un singe ne passe
		// qu'à un arbre voisin dont les branches touchent presque les siennes (bond de 6 m au plus) ; sinon il
		// reste sur sa branche (il hurle s'il a peur).
		FVector Crown;
		const FVector Me = GetActorLocation();
		const FVector Toward = Me + (FVector(Target.X, Target.Y, Me.Z) - Me).GetClampedToMaxSize(600.f);
		FVector TrunkAt;
		if (!FindTreeCrown(GetWorld(), Toward, 500.f, Crown, nullptr, nullptr, &TrunkAt, this, 2) || FVector::Dist(Crown, Me) > 650.f || FVector::Dist(Crown, Me) < 120.f)
		{
			bHasMoveTarget = false;
			return;
		}
		// 14 déc. : d'écorce en écorce, deux par arbre au plus (plus de place au hasard dans le houppier, où il flottait).
		MoveTarget = Crown;
		PerchTrunk = TrunkAt;
		bHasPerch = true;
	}
	else if (!CanEnterWater())
	{
		// Le but est dans l'eau : on s'arrête au dernier point sec sur le chemin.
		const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this);
		bool bFound = false;
		FVector Ground = GroundUnder(Target, bFound);
		if (Wildlife && bFound && Wildlife->IsWaterAt(Ground))
		{
			const FVector From = GetActorLocation();
			bool bDry = false;
			for (int32 Step = 1; Step <= 5 && !bDry; ++Step)
			{
				Ground = GroundUnder(FMath::Lerp(Target, From, Step / 6.f), bFound);
				bDry = bFound && !Wildlife->IsWaterAt(Ground);
			}
			if (!bDry)
			{
				bHasMoveTarget = false;
				return;
			}
			MoveTarget = Ground;
		}
	}
	bHasMoveTarget = true;
	bRunning = bRun;
}

void ASelvaAnimal::FleeFrom(const FVector& Danger, float Distance)
{
	FVector Away = GetActorLocation() - Danger;
	Away.Z = 0.f;
	if (Away.IsNearlyZero() || Danger.IsZero())
	{
		Away = FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), 0.f);
	}
	Away = Away.GetSafeNormal();
	// Droit devant soi, sinon en biais (45°, 90°) : la fuite ne finit pas dans la rivière ni contre la mer.
	static const float Turns[] = { 0.f, 45.f, -45.f, 90.f, -90.f };
	for (const float Turn : Turns)
	{
		const FVector Dir = FRotator(0.f, Turn + FMath::FRandRange(-15.f, 15.f), 0.f).RotateVector(Away);
		MoveTo(GetActorLocation() + Dir * Distance, true);
		if (bHasMoveTarget && FVector::Dist2D(MoveTarget, GetActorLocation()) > Distance * 0.5f)
		{
			return;
		}
	}
}

// ---------------------------------------------------------------------------------------
// Singes : au sol et dans les arbres (demande de Hugo, 13 déc. : « les faire aller au sol aussi et grimper aux
// arbres de manière réaliste, notamment pour fuir le joueur »). Un singe calme descend parfois de son arbre, mange
// au pied, puis remonte ; au moindre danger il court au tronc le plus proche et grimpe par tractions.
// ---------------------------------------------------------------------------------------

bool ASelvaAnimal::FindClimbTree(const FVector& Danger, FVector& OutBottom, FVector& OutTop, FVector& OutPerch, float& OutFaceYaw) const
{
	const FVector Me = GetActorLocation();
	const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this);
	FVector Away = Danger.IsZero() ? FVector::ZeroVector : (Me - Danger).GetSafeNormal2D();
	// D'abord un arbre du côté opposé au danger, puis le plus proche ; jamais un pied de tronc dans l'eau.
	const FVector Tries[] = { Me + Away * 700.f, Me };
	for (const FVector& Near : Tries)
	{
		FVector Crown, Base, TrunkTop, TrunkAxis;
		if (!FindTreeCrown(GetWorld(), Near, 2500.f, Crown, &Base, &TrunkTop, &TrunkAxis) || FVector::Dist2D(Base, Me) > 3000.f)
		{
			continue;
		}
		bool bFound = false;
		const FVector Ground = GroundUnder(Base, bFound);
		if (!bFound || (Wildlife && Wildlife->IsWaterAt(Ground)))
		{
			continue;
		}
		// Pas un tronc derrière le danger : le singe ne court pas vers le joueur.
		if (!Danger.IsZero() && FVector::Dist2D(Ground, Danger) < FVector::Dist2D(Me, Danger) * 0.6f && FVector::Dist2D(Ground, Me) > 400.f)
		{
			continue;
		}
		OutBottom = FVector(Base.X, Base.Y, Ground.Z + GetSpeciesData().CapsuleHalfHeight + 4.f);
		OutTop = TrunkTop;
		OutPerch = Crown;
		// Face à l'écorce : vers l'axe du tronc (13 déc. : la mesure par rayons voyait parfois une feuille voisine,
		// et le singe grimpait le dos au tronc).
		OutFaceYaw = FVector(TrunkAxis.X - Base.X, TrunkAxis.Y - Base.Y, 0.f).Rotation().Yaw;
		return OutTop.Z > OutBottom.Z + 300.f;
	}
	return false;
}

void ASelvaAnimal::StartClimb(bool bUp, const FVector& Bottom, const FVector& Top, const FVector& Perch, float Speed)
{
	// Trajet en trois points : pied du tronc, haut du tronc (contre l'écorce), branche maîtresse. En montée du pied à
	// la branche, en descente de la branche (où il est) au pied. Aucun vol libre : il suit l'arbre.
	ClimbBottom = Bottom;
	ClimbTop = Top;
	ClimbPerch = Perch;
	ClimbAlpha = 0.f;
	ClimbPhase = 0.f;
	ClimbSpeed = Speed;
	// Au pied : il se redresse contre le tronc avant la première traction (passage assis -> cramponné).
	ClimbWait = bUp ? 0.4f : 0.f;
	// Face à l'écorce : ClimbYaw, donné par FindClimbTree (vers l'axe du tronc).
	ArborMode = bUp ? 1 : 2;
	bHasMoveTarget = false;
	bHasClimbTree = false;
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->SetMovementMode(MOVE_Flying);
	ForceNetUpdate();
	UE_LOG(LogSelva, Verbose, TEXT("[Faune] %s %s le tronc (%.0f m)"), *GetDisplayName(), bUp ? TEXT("monte") : TEXT("descend"), FVector::Dist(Bottom, Top) / 100.f);
}

void ASelvaAnimal::TickClimb(float DeltaSeconds)
{
	if (ClimbWait > 0.f)
	{
		ClimbWait -= DeltaSeconds;
		SetActorRotation(FRotator(0.f, ClimbYaw, 0.f));
		return;
	}
	const bool bUp = ArborMode == 1;
	const FVector P0 = bUp ? ClimbBottom : ClimbPerch;
	const FVector P2 = bUp ? ClimbPerch : ClimbBottom;
	const float First = FVector::Dist(P0, ClimbTop);
	const float Length = FMath::Max(First + FVector::Dist(ClimbTop, P2), 1.f);
	// Par tractions : le corps monte d'un coup puis marque un temps (cycle de 0,5 s ; en descente, plus régulier).
	ClimbPhase += DeltaSeconds / (bUp ? 0.5f : 0.7f);
	const float Pulse = bUp ? 0.3f + 1.4f * FMath::Square(FMath::Sin(ClimbPhase * PI)) : 0.6f + 0.8f * FMath::Square(FMath::Sin(ClimbPhase * PI));
	ClimbAlpha = FMath::Min(1.f, ClimbAlpha + ClimbSpeed * Pulse * DeltaSeconds / Length);
	const float Along = ClimbAlpha * Length;
	const bool bOnTrunk = bUp ? Along <= First : Along >= First;
	const FVector At = Along <= First ? FMath::Lerp(P0, ClimbTop, First > 1.f ? Along / First : 1.f)
		: FMath::Lerp(ClimbTop, P2, FMath::Clamp((Along - First) / FMath::Max(Length - First, 1.f), 0.f, 1.f));
	// Sur la branche, il regarde où il va ; sur le tronc, face à l'écorce.
	FVector Flat = Along <= First ? ClimbTop - P0 : P2 - ClimbTop;
	Flat.Z = 0.f;
	const float Yaw = bOnTrunk || Flat.Size() < 20.f ? ClimbYaw : Flat.Rotation().Yaw;
	SetActorLocationAndRotation(At, FRotator(0.f, Yaw, 0.f));
	if (ClimbAlpha < 1.f)
	{
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	if (bUp)
	{
		// Sur la branche : il reste dans cet arbre, et hurle s'il a eu peur.
		ArborMode = 0;
		Home = ClimbPerch;
		GetCharacterMovement()->SetMovementMode(MOVE_Flying);
		NextDescentTime = Now + FMath::FRandRange(60.f, 150.f);
		if (State == ESelvaAnimalState::Flee)
		{
			AActor* Source = Threat.Get();
			SetState(ESelvaAnimalState::Alert);
			Threat = Source;
			DoAlarmCall(Source);
		}
	}
	else
	{
		// En bas : il s'assoit (passage cramponné -> assis), puis flâne et mange autour du tronc.
		ArborMode = 3;
		Home = ClimbBottom;
		GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		GroundUntil = Now + FMath::FRandRange(25.f, 70.f);
		NextWanderTime = Now + 1.5f;
	}
	ForceNetUpdate();
}

bool ASelvaAnimal::BeginDescent()
{
	// Le tronc de son arbre (ou du plus proche, à 9 m au plus) : de sa branche au haut du tronc, puis le pied.
	FVector Bottom, Top, Perch;
	float FaceYaw = 0.f;
	if (ArborMode != 0 || !FindClimbTree(FVector::ZeroVector, Bottom, Top, Perch, FaceYaw) || FVector::Dist(Top, GetActorLocation()) > 900.f)
	{
		return false;
	}
	ClimbYaw = FaceYaw;
	StartClimb(false, Bottom, Top, GetActorLocation(), 170.f);
	return true;
}

bool ASelvaAnimal::ThinkArboreal(float Now)
{
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
	float Distance = 0.f;
	bool bClose = false;
	if (ArborMode == 1)
	{
		return true; // il monte : rien ne l'arrête
	}
	if (ArborMode == 2)
	{
		// Il descend : un danger, il remonte aussitôt, plus vite.
		if (APawn* Player = PerceiveThreat(Distance, bClose); Player && Distance < Data.FleeRadius * 2.f)
		{
			ArborMode = 1;
			ClimbAlpha = 1.f - ClimbAlpha;
			ClimbSpeed = 420.f;
			Threat = Player;
			SetState(ESelvaAnimalState::Flee);
			DoAlarmCall(Player);
			ForceNetUpdate();
		}
		return true;
	}
	if (ArborMode == 3)
	{
		APawn* Player = PerceiveThreat(Distance, bClose);
		const bool bScared = State == ESelvaAnimalState::Flee || bWasHurt || !IsActiveNow()
			|| (Player && (bClose || Distance < Data.FleeRadius * 1.3f));
		if (!bScared && Now < GroundUntil)
		{
			// Calme au sol : flâne et mange autour de son tronc.
			if (State != ESelvaAnimalState::Wander)
			{
				SetState(ESelvaAnimalState::Wander);
			}
			bRunning = false;
			if (!bHasMoveTarget && Now >= NextWanderTime)
			{
				PickWanderPoint(200.f, 900.f);
				NextWanderTime = Now + FMath::FRandRange(4.f, 11.f);
			}
			return true;
		}
		const FVector Danger = Player ? Player->GetActorLocation() : (bScared ? DangerPoint : FVector::ZeroVector);
		if (bScared && State != ESelvaAnimalState::Flee)
		{
			Threat = Player;
			if (Player)
			{
				DangerPoint = Player->GetActorLocation();
				AlarmHerd(Player, ESelvaAnimalState::Flee, Player->GetActorLocation());
			}
			SetState(ESelvaAnimalState::Flee);
			DoAlarmCall(Player);
		}
		// Vers un tronc : choisi une fois (à l'opposé du danger), puis on y court.
		if (!bHasClimbTree)
		{
			bHasClimbTree = FindClimbTree(Danger, ClimbBottom, ClimbTop, ClimbPerch, ClimbYaw);
			if (!bHasClimbTree)
			{
				return false; // pas d'arbre à portée : fuite au sol habituelle
			}
		}
		if (FVector::Dist2D(GetActorLocation(), ClimbBottom) < 120.f || (StuckCount > 2 && FVector::Dist2D(GetActorLocation(), ClimbBottom) < 400.f))
		{
			StuckCount = 0;
			StartClimb(true, ClimbBottom, ClimbTop, ClimbPerch, bScared ? 420.f : 230.f);
			return true;
		}
		MoveTo(ClimbBottom, bScared);
		bRunning = bScared;
		return true;
	}
	// Dans l'arbre, calme, de jour : descend parfois manger au pied (pas si quelqu'un est à moins de 25 m : il se
	// laisse voir de plus loin, et remonte si on approche à 15 m).
	if (State == ESelvaAnimalState::Wander && IsActiveNow() && Now >= NextDescentTime && !bTestCalm)
	{
		NextDescentTime = Now + FMath::FRandRange(40.f, 120.f);
		if (FMath::FRand() < 0.55f && CountSurvivorsNear(GetActorLocation(), 2500.f) == 0)
		{
			if (BeginDescent())
			{
				return true;
			}
		}
	}
	return false;
}

bool ASelvaAnimal::PickWanderPoint(float MinRadius, float MaxRadius)
{
	// Un point au hasard autour de son territoire, pas trop pentu, pas dans l'eau (sauf le caïman).
	const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this);
	for (int32 Attempt = 0; Attempt < 4; ++Attempt)
	{
		const float Angle = FMath::FRandRange(0.f, 2.f * PI);
		const FVector Point = Home + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * FMath::FRandRange(MinRadius, MaxRadius);
		bool bFound = false;
		const FVector Ground = GroundUnder(Point, bFound);
		if (!bFound || (!IsArboreal() && FMath::Abs(Ground.Z - GetActorLocation().Z) > 400.f))
		{
			continue;
		}
		if (Wildlife && Species != ESelvaAnimalSpecies::Caiman && Wildlife->IsWaterAt(Ground))
		{
			continue;
		}
		// Jamais flâner sur la plage (13 déc. : un singe debout sur le sable) ; un animal de lisière reste dans les
		// premiers buissons, où on le voit depuis le sable sans qu'il y mette les pattes.
		if (Wildlife && Species != ESelvaAnimalSpecies::Caiman && (Wildlife->IsOnBeach(Ground) || (bEdgeHome && Wildlife->CountUnderstory(Ground, 300.f) < 3)))
		{
			continue;
		}
		MoveTo(Ground, false);
		return true;
	}
	return false;
}

// ---------------------------------------------------------------------------------------
// Perception (serveur)
// ---------------------------------------------------------------------------------------

bool ASelvaAnimal::IsActiveNow() const
{
	const ESelvaActivity Activity = GetSpeciesData().Activity;
	if (Activity == ESelvaActivity::Both)
	{
		return true;
	}
	const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this);
	const bool bNight = Wildlife && Wildlife->IsNight();
	return Activity == ESelvaActivity::Night ? bNight : !bNight;
}

APawn* ASelvaAnimal::PerceiveThreat(float& OutDistance, bool& bOutClose) const
{
	OutDistance = TNumericLimits<float>::Max();
	bOutClose = false;
	const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this);
	if (!Wildlife)
	{
		return nullptr;
	}
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
	const bool bNight = Wildlife->IsNight();
	const FVector Me = GetActorLocation();
	const FVector Eye = Me + FVector(0.f, 0.f, Data.CapsuleHalfHeight * 0.6f);
	const float CosHalf = FMath::Cos(FMath::DegreesToRadians(Data.SightHalfAngle));
	APawn* Best = nullptr;
	for (const FSelvaSurvivorInfo& S : Wildlife->GetSurvivors())
	{
		APawn* Pawn = S.Pawn.Get();
		if (!Pawn)
		{
			continue;
		}
		// Les singes, en hauteur, jugent la distance à plat.
		const float Distance = IsArboreal() ? FVector::Dist2D(S.Location, Me) : FVector::Dist(S.Location, Me);
		if (Distance >= OutDistance)
		{
			continue;
		}
		const bool bClose = Distance < Data.FleeRadius;
		bool bAware = bClose;
		if (!bAware)
		{
			// Ouïe : rien d'un joueur immobile ; peu d'un joueur accroupi ; beaucoup d'un joueur qui court.
			const float Noise = S.Speed < 40.f ? 0.f : (S.bCrouched ? 0.3f : (S.bSprinting ? 1.f : 0.6f));
			bAware = Distance < Data.HearingRange * Noise;
		}
		if (!bAware)
		{
			// Vue : moins loin la nuit (sauf le jaguar), et d'un joueur accroupi ; une torche se voit de loin.
			const float Sight = Data.SightRange * ((bNight && !Data.bNightVision) ? 0.5f : 1.f) * (S.bCrouched ? 0.6f : 1.f) * ((bNight && S.bTorch) ? 2.f : 1.f);
			if (Distance < Sight)
			{
				const FVector Target = S.Location + FVector(0.f, 0.f, 50.f);
				if (FVector::DotProduct(GetActorForwardVector(), (Target - Eye).GetSafeNormal2D()) >= CosHalf)
				{
					FHitResult Hit;
					FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaAnimalSight), false, this);
					Params.AddIgnoredActor(Pawn);
					bAware = !GetWorld()->LineTraceSingleByChannel(Hit, Eye, Target, ECC_Visibility, Params);
				}
			}
		}
		if (bAware)
		{
			Best = Pawn;
			OutDistance = Distance;
			bOutClose = bClose;
		}
	}
	return Best;
}

bool ASelvaAnimal::IsFireNear(const FVector& Point, float Margin, FVector* OutFire) const
{
	if (const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this))
	{
		FVector Fire;
		float Radius = 0.f;
		if (Lights->FindFireRefuge(Point, Margin, Fire, Radius))
		{
			if (OutFire)
			{
				*OutFire = Fire;
			}
			return true;
		}
	}
	if (const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this))
	{
		for (const FSelvaSurvivorInfo& S : Wildlife->GetSurvivors())
		{
			if (S.bTorch && FVector::Dist(S.Location, Point) < FMath::Max(Margin, 300.f))
			{
				if (OutFire)
				{
					*OutFire = S.Location;
				}
				return true;
			}
		}
	}
	return false;
}

int32 ASelvaAnimal::CountSurvivorsNear(const FVector& Point, float Radius) const
{
	int32 Count = 0;
	if (const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this))
	{
		for (const FSelvaSurvivorInfo& S : Wildlife->GetSurvivors())
		{
			Count += (S.Pawn.IsValid() && FVector::Dist(S.Location, Point) < Radius) ? 1 : 0;
		}
	}
	return Count;
}

// ---------------------------------------------------------------------------------------
// IA (serveur)
// ---------------------------------------------------------------------------------------

void ASelvaAnimal::Think()
{
	if (IsDead())
	{
		return;
	}
	if (bTestCalm && (State == ESelvaAnimalState::Wander || State == ESelvaAnimalState::Ambush || State == ESelvaAnimalState::Rest))
	{
		bHasMoveTarget = false;
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	// Peur du feu : un feu de camp ou une torche tout près fait fuir, quoi qu'il fasse.
	if (FearsFire() && State != ESelvaAnimalState::Flee)
	{
		FVector Fire;
		if (IsFireNear(GetActorLocation(), 500.f + 500.f * GetSpeciesData().FireFear, &Fire))
		{
			Threat = nullptr;
			DangerPoint = Fire;
			SetState(ESelvaAnimalState::Flee);
			FleeFrom(Fire, 2500.f);
			if (GetSpeciesData().Temperament == ESelvaTemperament::Stalker)
			{
				StalkCooldownUntil = Now + 30.f;
			}
			UE_LOG(LogSelva, Verbose, TEXT("[Faune] %s fuit le feu"), *GetDisplayName());
			return;
		}
	}
	if (IsArboreal() && (State == ESelvaAnimalState::Wander || State == ESelvaAnimalState::Alert || State == ESelvaAnimalState::Flee
		|| State == ESelvaAnimalState::Rest) && ThinkArboreal(Now))
	{
		return;
	}
	switch (State)
	{
	case ESelvaAnimalState::Wander: ThinkWander(Now); break;
	case ESelvaAnimalState::Alert: ThinkAlert(Now); break;
	case ESelvaAnimalState::Flee: ThinkFlee(Now); break;
	case ESelvaAnimalState::Attack: ThinkAttack(Now); break;
	case ESelvaAnimalState::Ambush: ThinkAmbush(Now); break;
	case ESelvaAnimalState::Stalk: ThinkStalk(Now); break;
	case ESelvaAnimalState::ReturnHome: ThinkReturnHome(Now); break;
	case ESelvaAnimalState::Rest: ThinkRest(Now); break;
	default: break;
	}
}

void ASelvaAnimal::ThinkWander(float Now)
{
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
	if (!IsActiveNow())
	{
		SetState(ESelvaAnimalState::Rest);
		return;
	}
	if (Data.Temperament == ESelvaTemperament::Ambusher)
	{
		SetState(ESelvaAnimalState::Ambush);
		return;
	}
	float Distance = 0.f;
	bool bClose = false;
	if (APawn* Player = PerceiveThreat(Distance, bClose))
	{
		switch (Data.Temperament)
		{
		case ESelvaTemperament::Stalker:
			if (Now >= StalkCooldownUntil)
			{
				Threat = Player;
				SetState(ESelvaAnimalState::Stalk);
				UE_LOG(LogSelva, Log, TEXT("[Faune] %s se met à suivre %s"), *GetDisplayName(), *Player->GetName());
				return;
			}
			if (bClose)
			{
				ServerAlarm(Player, false);
				return;
			}
			break;
		case ESelvaTemperament::Defensive:
		case ESelvaTemperament::Aggressive:
			if ((Data.AggroRadius > 0.f && Distance < Data.AggroRadius) || bClose)
			{
				ServerAlarm(Player, false);
				return;
			}
			AlarmHerd(Player, ESelvaAnimalState::Alert, Player->GetActorLocation());
			return;
		default:
			if (bClose)
			{
				ServerAlarm(Player, false);
				return;
			}
			AlarmHerd(Player, ESelvaAnimalState::Alert, Player->GetActorLocation());
			if (Data.AlarmCallRadius > 0.f)
			{
				DoAlarmCall(Player);
			}
			return;
		}
	}
	bRunning = false;
	// Suiveur : reste près de son chef de groupe (sa place à côté de lui).
	if (ASelvaAnimal* Chief = Leader.Get(); Chief && Chief != this)
	{
		if (Chief->IsDead() || Chief->IsActorBeingDestroyed())
		{
			Leader = nullptr;
			Home = GetActorLocation();
		}
		else if (IsArboreal() && Chief->ArborMode != 0)
		{
			// Le chef descend ou mange au sol : le suiveur descend aussi, par son propre tronc (sinon il volerait
			// jusqu'à lui) ; le chef remonte : le suiveur l'attend dans son arbre.
			if (ArborMode == 0 && Chief->ArborMode >= 2 && IsActiveNow() && CountSurvivorsNear(GetActorLocation(), 2500.f) == 0)
			{
				BeginDescent();
			}
			return;
		}
		else
		{
			const FVector Want = Chief->GetActorLocation() + Chief->GetActorRotation().RotateVector(FollowOffset);
			const float Gap = FVector::Dist2D(Want, GetActorLocation());
			if (Gap > 350.f)
			{
				MoveTo(Want, Gap > 1500.f);
			}
			return;
		}
	}
	if (bNoIdleAnim)
	{
		// Marche seule (Tripo) : à chaque arrivée, une vraie pause debout de 3 à 10 s, puis il repart.
		if (bHasMoveTarget)
		{
			bTripoWasWalking = true;
		}
		else if (bTripoWasWalking)
		{
			bTripoWasWalking = false;
			NextWanderTime = Now + FMath::FRandRange(3.f, 10.f);
		}
	}
	if (!bHasMoveTarget && Now >= NextWanderTime)
	{
		// Brouter un moment, puis marcher un peu plus loin.
		if (bNoIdleAnim || FMath::FRand() < 0.7f)
		{
			PickWanderPoint();
		}
		NextWanderTime = Now + FMath::FRandRange(bNoIdleAnim ? 3.f : 4.f, bNoIdleAnim ? 10.f : 12.f);
	}
}

void ASelvaAnimal::ThinkAlert(float Now)
{
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
	AActor* Source = Threat.Get();
	const FVector Look = Source ? Source->GetActorLocation() : DangerPoint;
	bHasMoveTarget = false;
	bRunning = false;
	if (!Look.IsZero() && !IsArboreal())
	{
		SetActorRotation(FRotator(0.f, (Look - GetActorLocation()).Rotation().Yaw, 0.f));
	}
	if (APawn* Player = Cast<APawn>(Source))
	{
		const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this);
		const FSelvaSurvivorInfo* Info = Wildlife ? Wildlife->FindSurvivor(Player) : nullptr;
		const float Distance = IsArboreal() ? FVector::Dist2D(Look, GetActorLocation()) : FVector::Dist(Look, GetActorLocation());
		if (Distance < Data.FleeRadius * 1.2f || (Data.AggroRadius > 0.f && Distance < Data.AggroRadius)
			|| (Info && Info->bSprinting && Distance < Data.FleeRadius * 2.f))
		{
			ServerAlarm(Player, false);
			return;
		}
		if (Distance > Data.SightRange * 1.3f && StateTime > 3.f)
		{
			SetState(ESelvaAnimalState::Wander);
			return;
		}
	}
	if (Data.AlarmCallRadius > 0.f)
	{
		DoAlarmCall(Source);
	}
	if (StateTime > 8.f)
	{
		SetState(ESelvaAnimalState::Wander);
	}
}

void ASelvaAnimal::ThinkFlee(float Now)
{
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
	AActor* From = Threat.Get();
	FVector FromLocation = From ? From->GetActorLocation() : DangerPoint;
	if (FromLocation.IsZero())
	{
		float Unused = 0.f;
		bool bUnused = false;
		if (APawn* Player = PerceiveThreat(Unused, bUnused))
		{
			From = Player;
			FromLocation = Player->GetActorLocation();
		}
	}
	const float FromDistance = FromLocation.IsZero() ? 1e9f : FVector::Dist(FromLocation, GetActorLocation());
	// Tapir blessé, acculé (son agresseur reste collé à lui malgré la fuite) : il charge.
	if (Species == ESelvaAnimalSpecies::Tapir && bWasHurt && Cast<APawn>(From) && FromDistance < 300.f && (StuckCount > 0 || StateTime > 1.5f))
	{
		StartAttack(From);
		UE_LOG(LogSelva, Log, TEXT("[Faune] %s acculé charge %s"), *GetDisplayName(), *GetNameSafe(From));
		return;
	}
	if (!bHasMoveTarget || FMath::FRand() < 0.15f)
	{
		bool bToWater = false;
		// Capybara, tapir, caïman : se réfugient dans l'eau si elle n'est pas du côté du danger.
		if (Data.Habitat == ESelvaHabitat::Riverbank || Data.Habitat == ESelvaHabitat::Water)
		{
			FVector Water;
			const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this);
			if (Wildlife && Wildlife->IsNearWater(GetActorLocation() - FVector(0.f, 0.f, GetSimpleCollisionHalfHeight()), 2500.f, &Water))
			{
				const FVector ToWater = (Water - GetActorLocation()).GetSafeNormal2D();
				const FVector Away = (GetActorLocation() - FromLocation).GetSafeNormal2D();
				// Seulement une vraie berge à distance, et pas du côté du danger.
				if (FVector::Dist2D(Water, GetActorLocation()) > 400.f && (FromLocation.IsZero() || FVector::DotProduct(ToWater, Away) > 0.2f))
				{
					MoveTo(Water, true);
					bToWater = bHasMoveTarget && FVector::Dist2D(MoveTarget, GetActorLocation()) > 300.f;
				}
			}
		}
		if (!bToWater)
		{
			FleeFrom(FromLocation, 1500.f);
		}
	}
	bRunning = true;
	if (StateTime > 6.f && FromDistance > Data.FleeRadius * 1.8f && !IsFireNear(GetActorLocation(), 800.f))
	{
		Home = GetActorLocation(); // nouveau territoire, loin du danger
		StuckCount = 0;
		if (Data.Temperament == ESelvaTemperament::Stalker)
		{
			StalkCooldownUntil = Now + 30.f;
		}
		SetState(Data.Temperament == ESelvaTemperament::Ambusher ? ESelvaAnimalState::Ambush : ESelvaAnimalState::Wander);
	}
}

void ASelvaAnimal::StartAttack(AActor* Target)
{
	if (!Target)
	{
		return;
	}
	Threat = Target;
	DangerPoint = Target->GetActorLocation();
	SetState(ESelvaAnimalState::Attack);
}

bool ASelvaAnimal::TryBite(AActor* Target)
{
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
	const float Now = GetWorld()->GetTimeSeconds();
	if (!Target || Data.BiteDamage <= 0.f || FVector::Dist(Target->GetActorLocation(), GetActorLocation()) > Data.BiteRange + Data.CapsuleRadius
		|| Now - LastBiteTime < Data.AttackCooldown)
	{
		return false;
	}
	LastBiteTime = Now;
	UGameplayStatics::ApplyDamage(Target, Data.BiteDamage, GetController(), this, UDamageType::StaticClass());
	if (Data.VenomDamage > 0.f && Data.VenomSeconds > 0)
	{
		if (USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this))
		{
			Wildlife->ApplyVenom(Target, this, Data.VenomDamage, Data.VenomSeconds);
		}
	}
	UE_LOG(LogSelva, Log, TEXT("[Chasse] %s mord %s (%.0f)"), *GetDisplayName(), *Target->GetName(), Data.BiteDamage);
	return true;
}

void ASelvaAnimal::ThinkAttack(float Now)
{
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
	APawn* Target = Cast<APawn>(Threat.Get());
	const USelvaSurvivalComponent* Survival = Target ? Target->FindComponentByClass<USelvaSurvivalComponent>() : nullptr;
	const float Distance = Target ? FVector::Dist(Target->GetActorLocation(), GetActorLocation()) : 0.f;
	auto EndAttack = [this, &Data, Target]()
	{
		switch (Data.Temperament)
		{
		case ESelvaTemperament::Ambusher:
			SetState(Species == ESelvaAnimalSpecies::Caiman ? ESelvaAnimalState::ReturnHome : ESelvaAnimalState::Ambush);
			break;
		case ESelvaTemperament::Stalker:
			SetState(Target && IsActiveNow() ? ESelvaAnimalState::Stalk : ESelvaAnimalState::Wander);
			break;
		default:
			// Fin de la charge : la harde s'éloigne au trot.
			SetState(ESelvaAnimalState::Wander);
			Home = GetActorLocation();
			break;
		}
	};
	if (!Target || (Survival && Survival->IsDead()) || Distance > 2500.f || StateTime > 20.f)
	{
		EndAttack();
		return;
	}
	// Personne n'attaque un joueur qui se tient près d'un feu de camp.
	if (const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this))
	{
		FVector Fire;
		float Radius = 0.f;
		if (Lights->FindFireRefuge(Target->GetActorLocation(), 100.f, Fire, Radius))
		{
			if (FearsFire())
			{
				DangerPoint = Fire;
				Threat = nullptr;
				SetState(ESelvaAnimalState::Flee);
				FleeFrom(Fire, 2500.f);
			}
			else
			{
				EndAttack();
			}
			return;
		}
	}
	if (Data.Temperament == ESelvaTemperament::Stalker)
	{
		// Le jaguar renonce : gravement blessé, proie avec une torche, ou trop de monde autour.
		const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this);
		const FSelvaSurvivorInfo* Info = Wildlife ? Wildlife->FindSurvivor(Target) : nullptr;
		if (Health < Data.MaxHealth * 0.4f || (Info && Info->bTorch) || CountSurvivorsNear(Target->GetActorLocation(), 1500.f) >= 3)
		{
			DangerPoint = Target->GetActorLocation();
			SetState(ESelvaAnimalState::Flee);
			FleeFrom(DangerPoint, 2500.f);
			StalkCooldownUntil = Now + 30.f;
			UE_LOG(LogSelva, Log, TEXT("[Faune] %s renonce et s'enfuit"), *GetDisplayName());
			return;
		}
	}
	MoveTo(Target->GetActorLocation(), true);
	if (TryBite(Target))
	{
		++BitesThisAttack;
		switch (Species)
		{
		case ESelvaAnimalSpecies::Caiman:
		{
			// Le caïman tire sa proie vers l'eau, puis y retourne.
			if (ACharacter* Victim = Cast<ACharacter>(Target))
			{
				FVector Water;
				const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this);
				const FVector Pull = (Wildlife && Wildlife->IsNearWater(GetActorLocation() - FVector(0.f, 0.f, GetSimpleCollisionHalfHeight()), 1000.f, &Water) ? Water : GetActorLocation()) - Victim->GetActorLocation();
				Victim->LaunchCharacter(Pull.GetSafeNormal2D() * 450.f + FVector(0.f, 0.f, 120.f), true, false);
			}
			SetState(ESelvaAnimalState::ReturnHome);
			return;
		}
		case ESelvaAnimalSpecies::Snake:
			SetState(ESelvaAnimalState::Ambush);
			return;
		case ESelvaAnimalSpecies::Tapir:
			// Une charge, puis il reprend la fuite.
			Threat = Target;
			SetState(ESelvaAnimalState::Flee);
			return;
		case ESelvaAnimalSpecies::Jaguar:
			if (BitesThisAttack >= 2)
			{
				// Frappe et se retire dans l'ombre avant de revenir.
				SetState(ESelvaAnimalState::Stalk);
			}
			return;
		default:
			return;
		}
	}
	// Détente courte : caïman et serpent ne poursuivent pas.
	if (Data.Temperament == ESelvaTemperament::Ambusher && StateTime > (Species == ESelvaAnimalSpecies::Snake ? 0.8f : 2.5f))
	{
		EndAttack();
	}
}

void ASelvaAnimal::ThinkAmbush(float Now)
{
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
	bHasMoveTarget = false;
	bRunning = false;
	const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this);
	if (!Wildlife)
	{
		return;
	}
	// Le caïman ne tend son embuscade qu'au bord de l'eau ; ailleurs il ne mord que si on le touche presque.
	const bool bWaterOk = Species != ESelvaAnimalSpecies::Caiman || Wildlife->IsNearWater(GetActorLocation() - FVector(0.f, 0.f, GetSimpleCollisionHalfHeight()), 600.f);
	const float Range = bWaterOk ? Data.StrikeRange : (Data.BiteRange + Data.CapsuleRadius) * 0.8f;
	APawn* Best = nullptr;
	float BestDistance = Range;
	for (const FSelvaSurvivorInfo& S : Wildlife->GetSurvivors())
	{
		const float Distance = FVector::Dist(S.Location, GetActorLocation());
		if (S.Pawn.IsValid() && Distance < BestDistance)
		{
			Best = S.Pawn.Get();
			BestDistance = Distance;
		}
	}
	if (!Best || Now - LastBiteTime < Data.AttackCooldown)
	{
		return;
	}
	if (const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this))
	{
		FVector Fire;
		float Radius = 0.f;
		if (Lights->FindFireRefuge(Best->GetActorLocation(), 100.f, Fire, Radius))
		{
			return; // pas près d'un feu de camp
		}
	}
	UE_LOG(LogSelva, Log, TEXT("[Faune] %s jaillit sur %s (%.1f m)"), *GetDisplayName(), *Best->GetName(), BestDistance / 100.f);
	StartAttack(Best);
	ThinkAttack(Now); // la détente part tout de suite
}

void ASelvaAnimal::ThinkStalk(float Now)
{
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
	const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this);
	APawn* Target = Cast<APawn>(Threat.Get());
	const FSelvaSurvivorInfo* Info = Wildlife ? Wildlife->FindSurvivor(Target) : nullptr;
	if (!Info)
	{
		Threat = nullptr;
		SetState(ESelvaAnimalState::Wander);
		return;
	}
	if (!IsActiveNow())
	{
		SetState(ESelvaAnimalState::ReturnHome); // l'aube : il rentre
		return;
	}
	const FVector TargetLocation = Info->Location;
	const float Distance = FVector::Dist(TargetLocation, GetActorLocation());
	if (Distance > 6000.f)
	{
		Threat = nullptr;
		SetState(ESelvaAnimalState::Wander); // proie perdue
		return;
	}
	// Torche, feu de camp, groupe, ou blessé : il renonce.
	const bool bFire = (Info->bTorch && Distance < 1500.f) || IsFireNear(TargetLocation, 300.f);
	if (bFire || CountSurvivorsNear(TargetLocation, 1500.f) >= 3 || Health < Data.MaxHealth * 0.4f)
	{
		DangerPoint = TargetLocation;
		SetState(ESelvaAnimalState::Flee);
		FleeFrom(TargetLocation, 2500.f);
		StalkCooldownUntil = Now + 30.f;
		UE_LOG(LogSelva, Log, TEXT("[Faune] %s cesse de suivre %s (%s)"), *GetDisplayName(), *Target->GetName(), bFire ? TEXT("feu") : TEXT("groupe ou blessure"));
		return;
	}
	const FVector ToMe = (GetActorLocation() - TargetLocation).GetSafeNormal2D();
	const float Facing = FVector::DotProduct(Info->Forward, ToMe); // 1 : la proie regarde vers lui
	const bool bAlone = CountSurvivorsNear(TargetLocation, 1200.f) <= 1;
	const bool bHurt = Info->HealthPct < 0.5f;
	if (StateTime > 5.f && Distance < 1400.f && bAlone && (Facing < 0.2f || bHurt) && Now - LastBiteTime >= Data.AttackCooldown)
	{
		UE_LOG(LogSelva, Log, TEXT("[Faune] %s bondit sur %s (%s)"), *GetDisplayName(), *Target->GetName(), bHurt ? TEXT("blessé") : TEXT("de dos"));
		StartAttack(Target);
		return;
	}
	// Regardé : il se fige (à couvert) ; sinon il reste dans le dos de sa proie et se rapproche peu à peu.
	if (Facing > 0.75f && Distance < 3000.f)
	{
		bHasMoveTarget = false;
		return;
	}
	const float Keep = FMath::Lerp(2200.f, 900.f, FMath::Clamp(StateTime / 20.f, 0.f, 1.f));
	const float Side = (GetUniqueID() % 2 ? 1.f : -1.f) * 400.f;
	const FVector Want = TargetLocation - Info->Forward * Keep + FVector::CrossProduct(Info->Forward, FVector::UpVector) * Side;
	MoveTo(Want, Distance > 3500.f);
}

void ASelvaAnimal::ThinkReturnHome(float Now)
{
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
	const float Distance = FVector::Dist2D(Home, GetActorLocation());
	if (Distance < 200.f || StateTime > 30.f)
	{
		if (StateTime > 30.f)
		{
			Home = GetActorLocation();
		}
		SetState(Data.Temperament == ESelvaTemperament::Ambusher ? ESelvaAnimalState::Ambush
			: (IsActiveNow() ? ESelvaAnimalState::Wander : ESelvaAnimalState::Rest));
		return;
	}
	MoveTo(Home, Species == ESelvaAnimalSpecies::Caiman);
}

void ASelvaAnimal::ThinkRest(float Now)
{
	bHasMoveTarget = false;
	bRunning = false;
	if (IsActiveNow())
	{
		SetState(ESelvaAnimalState::Wander);
		return;
	}
	// Endormi : seul un joueur tout près le dérange.
	float Distance = 0.f;
	bool bClose = false;
	if (APawn* Player = PerceiveThreat(Distance, bClose); Player && bClose)
	{
		ServerAlarm(Player, false);
	}
}

void ASelvaAnimal::AlarmHerd(AActor* Source, ESelvaAnimalState NewState, const FVector& Danger)
{
	// La troupe (même groupe, ou même espèce à moins de 25 m) réagit pareil : une harde de pécaris charge ensemble.
	TArray<ASelvaAnimal*> Mates;
	if (const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this))
	{
		for (const TWeakObjectPtr<ASelvaAnimal>& Weak : Wildlife->GetAnimals())
		{
			if (ASelvaAnimal* Mate = Weak.Get())
			{
				Mates.Add(Mate);
			}
		}
	}
	else
	{
		for (TActorIterator<ASelvaAnimal> It(GetWorld()); It; ++It)
		{
			Mates.Add(*It);
		}
	}
	Mates.AddUnique(this);
	for (ASelvaAnimal* Mate : Mates)
	{
		if (!IsValid(Mate) || Mate->IsDead())
		{
			continue;
		}
		const float Gap = FVector::Dist(Mate->GetActorLocation(), GetActorLocation());
		const bool bGroup = Mate == this || (HerdId != 0 && Mate->HerdId == HerdId && Gap < 6000.f) || (Mate->Species == Species && Gap <= 2500.f);
		if (!bGroup)
		{
			continue;
		}
		const bool bCalm = Mate->State == ESelvaAnimalState::Wander || Mate->State == ESelvaAnimalState::Alert || Mate->State == ESelvaAnimalState::Rest;
		if (Mate == this || bCalm || (NewState == ESelvaAnimalState::Attack && Mate->State != ESelvaAnimalState::Attack))
		{
			if (NewState == ESelvaAnimalState::Alert && Mate->State == ESelvaAnimalState::Alert && Mate != this)
			{
				continue;
			}
			Mate->DangerPoint = Danger;
			if (NewState == ESelvaAnimalState::Attack && Source)
			{
				Mate->StartAttack(Source);
			}
			else
			{
				Mate->Threat = Source;
				Mate->SetState(NewState);
				Mate->bHasMoveTarget = false;
			}
		}
	}
}

void ASelvaAnimal::DoAlarmCall(AActor* Source)
{
	const float Now = GetWorld()->GetTimeSeconds();
	const float Radius = GetSpeciesData().AlarmCallRadius;
	if (Radius <= 0.f || Now - LastAlarmCallTime < 8.f)
	{
		return;
	}
	LastAlarmCallTime = Now;
	UE_LOG(LogSelva, Log, TEXT("[Faune] %s pousse un cri d'alarme (%.0f m)"), *GetDisplayName(), Radius / 100.f);
	if (USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this))
	{
		Wildlife->BroadcastAlarmCall(this, Source, Radius);
	}
}

void ASelvaAnimal::ServerAlarm(AActor* Source, bool bHurt)
{
	if (!HasAuthority() || IsDead())
	{
		return;
	}
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
	const float Now = GetWorld()->GetTimeSeconds();
	bWasHurt |= bHurt;
	APawn* Attacker = Cast<APawn>(Source);
	const float Distance = Source ? FVector::Dist(Source->GetActorLocation(), GetActorLocation()) : 1e9f;
	if (Source)
	{
		DangerPoint = Source->GetActorLocation();
	}
	switch (Data.Temperament)
	{
	case ESelvaTemperament::Ambusher:
	{
		// Touché : mord en retour s'il est encore vaillant et tout près, sinon file (le caïman vers l'eau).
		if (!bHurt)
		{
			return;
		}
		if (Attacker && Health > Data.MaxHealth * 0.5f && Distance < 600.f)
		{
			StartAttack(Attacker);
			return;
		}
		Threat = Source;
		if (Species == ESelvaAnimalSpecies::Caiman)
		{
			SetState(ESelvaAnimalState::ReturnHome);
		}
		else
		{
			SetState(ESelvaAnimalState::Flee);
			FleeFrom(DangerPoint, 800.f);
		}
		return;
	}
	case ESelvaTemperament::Stalker:
	{
		if (!bHurt && Attacker && IsActiveNow() && Now >= StalkCooldownUntil)
		{
			Threat = Attacker;
			SetState(ESelvaAnimalState::Stalk);
			return;
		}
		if (bHurt && Attacker && Health > Data.MaxHealth * 0.4f && !IsFireNear(GetActorLocation(), 600.f))
		{
			StartAttack(Attacker); // blessé mais vaillant : il se retourne contre l'agresseur
			return;
		}
		Threat = Source;
		SetState(ESelvaAnimalState::Flee);
		FleeFrom(DangerPoint, 2500.f);
		StalkCooldownUntil = Now + 30.f;
		return;
	}
	case ESelvaTemperament::Defensive:
	case ESelvaTemperament::Aggressive:
	{
		const bool bCharge = Data.AggroRadius > 0.f && Attacker && (bHurt || Distance < Data.AggroRadius);
		AlarmHerd(Source, bCharge ? ESelvaAnimalState::Attack : ESelvaAnimalState::Flee, DangerPoint);
		if (bCharge)
		{
			UE_LOG(LogSelva, Log, TEXT("[Chasse] %s charge %s"), *GetDisplayName(), *GetNameSafe(Source));
		}
		return;
	}
	default:
		AlarmHerd(Source, ESelvaAnimalState::Flee, DangerPoint);
		if (Data.AlarmCallRadius > 0.f)
		{
			DoAlarmCall(Source);
		}
		return;
	}
}

void ASelvaAnimal::ServerHearNoise(AActor* Source, const FVector& Location, float Range, bool bAlarmCall)
{
	if (!HasAuthority() || IsDead() || bTestCalm)
	{
		return;
	}
	const float Distance = FVector::Dist(Location, GetActorLocation());
	if (Distance > Range)
	{
		return;
	}
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
	const float Now = GetWorld()->GetTimeSeconds();
	APawn* Player = Cast<APawn>(Source);
	if (Player && !SelvaAI::IsLivingPlayerPawn(Player))
	{
		Player = nullptr;
	}
	const bool bCalm = State == ESelvaAnimalState::Wander || State == ESelvaAnimalState::Rest || State == ESelvaAnimalState::Alert;
	switch (Data.Temperament)
	{
	case ESelvaTemperament::Ambusher:
		return; // reste embusqué
	case ESelvaTemperament::Stalker:
		if (!bAlarmCall && Range >= 5000.f)
		{
			// Coup de feu : il s'éloigne.
			DangerPoint = Location;
			Threat = nullptr;
			SetState(ESelvaAnimalState::Flee);
			FleeFrom(Location, 3000.f);
			StalkCooldownUntil = Now + 20.f;
			return;
		}
		if (Player && bCalm && IsActiveNow() && Now >= StalkCooldownUntil)
		{
			Threat = Player;
			SetState(ESelvaAnimalState::Stalk); // va voir d'où vient le bruit
		}
		return;
	case ESelvaTemperament::Defensive:
	case ESelvaTemperament::Aggressive:
		if (bCalm && State != ESelvaAnimalState::Alert)
		{
			Threat = Player;
			DangerPoint = Location;
			SetState(ESelvaAnimalState::Alert);
		}
		return;
	default:
		if (!bCalm)
		{
			return;
		}
		if (!bAlarmCall && Distance < Range * 0.5f)
		{
			AlarmHerd(Player, ESelvaAnimalState::Flee, Location); // bruit tout près : fuite
		}
		else if (State != ESelvaAnimalState::Alert)
		{
			AlarmHerd(Player, ESelvaAnimalState::Alert, Location);
		}
		if (!bAlarmCall && Data.AlarmCallRadius > 0.f)
		{
			DoAlarmCall(Player);
		}
		return;
	}
}

float ASelvaAnimal::TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	const float Amount = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	if (!HasAuthority() || IsDead() || Amount <= 0.f)
	{
		return 0.f;
	}
	// Coup à la tête : 1,5 fois plus mal (le point touché est près de la tête).
	float Applied = Amount;
	if (DamageEvent.IsOfType(FPointDamageEvent::ClassID))
	{
		const FPointDamageEvent& Point = static_cast<const FPointDamageEvent&>(DamageEvent);
		const FSelvaAnimalSpecies& Data = GetSpeciesData();
		const FVector HeadLocal(Data.BodySize.X * 0.5f + Data.HeadSize.X * 0.2f, 0.f, -Data.CapsuleHalfHeight + Data.LegLength + Data.BodySize.Z * 0.75f);
		const FVector Head = GetActorTransform().TransformPosition(HeadLocal);
		if (FVector::Dist(Point.HitInfo.ImpactPoint, Head) < Data.HeadSize.X * 0.6f + 15.f)
		{
			Applied *= 1.5f;
		}
	}
	Health = FMath::Max(0.f, Health - Applied);
	AActor* Attacker = EventInstigator && EventInstigator->GetPawn() ? static_cast<AActor*>(EventInstigator->GetPawn()) : DamageCauser;
	if (const APawn* CauserInstigator = DamageCauser ? DamageCauser->GetInstigator() : nullptr; !EventInstigator && CauserInstigator)
	{
		Attacker = const_cast<APawn*>(CauserInstigator);
	}
	UE_LOG(LogSelva, Log, TEXT("[Chasse] %s : -%.0f, reste %.0f / %.0f"), *GetDisplayName(), Applied, Health, GetSpeciesData().MaxHealth);
	if (Health <= 0.f)
	{
		Die(Attacker);
	}
	else
	{
		++HitCount;
		ForceNetUpdate();
		PlayHitReaction(); // serveur d'écoute : OnRep n'est pas appelé chez lui
		ServerAlarm(Attacker, true);
		SelvaSound::PlayAtAll(this, SelvaSound::AnimalKey(Species, TEXT("Douleur")), GetActorLocation() + FVector(0.f, 0.f, 40.f));
		if (USelvaPoiseComponent* Poise = FindComponentByClass<USelvaPoiseComponent>())
		{
			Poise->ServerApplyFromDamage(Applied, DamageEvent, Attacker);
		}
	}
	return Applied;
}

void ASelvaAnimal::Die(AActor* Killer)
{
	SetState(ESelvaAnimalState::Dead);
	SetCanBeDamaged(false);
	UCharacterMovementComponent* Move = GetCharacterMovement();
	ArborMode = 0; // tué sur le tronc : il lâche prise
	if (IsArboreal() && Move->MovementMode == MOVE_Flying)
	{
		Move->SetMovementMode(MOVE_Falling); // tombe de la canopée
	}
	else
	{
		Move->StopMovementImmediately();
		Move->DisableMovement();
	}
	SetLifeSpan(CarcassLifetime);
	// Une fois posée, la carcasse ne change plus : on la laisse dormir côté réseau.
	GetWorldTimerManager().SetTimer(SettleTimer, this, &ASelvaAnimal::ServerSettleCarcass, 4.f, false);
	UE_LOG(LogSelva, Log, TEXT("[Chasse] %s abattu par %s"), *GetDisplayName(), *GetNameSafe(Killer));
	USelvaSkillsComponent::GrantXp(Killer, FMath::Clamp(FMath::RoundToInt(GetSpeciesData().MaxHealth * 0.25f), 5, 40), TEXT("chasse"));
}

void ASelvaAnimal::ServerSettleCarcass()
{
	if (!HasAuthority() || !IsDead() || bSkinned || IsActorBeingDestroyed() || GetAttachParentActor())
	{
		return;
	}
	if (GetCharacterMovement()->MovementMode == MOVE_Falling)
	{
		GetWorldTimerManager().SetTimer(SettleTimer, this, &ASelvaAnimal::ServerSettleCarcass, 1.f, false);
		return; // encore en train de tomber
	}
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();
	SetNetDormancy(DORM_DormantAll);
}

void ASelvaAnimal::WakeReplication()
{
	if (!HasAuthority())
	{
		return;
	}
	SetNetDormancy(DORM_Awake);
	FlushNetDormancy();
	if (IsDead() && !bSkinned)
	{
		GetWorldTimerManager().SetTimer(SettleTimer, this, &ASelvaAnimal::ServerSettleCarcass, 5.f, false);
	}
}

bool ASelvaAnimal::HasSkinningTool(const USelvaInventoryComponent* Inventory)
{
	// Le couteau (équipement de départ), la hache ou la hache en pierre.
	return Inventory && (Inventory->CountOf(SelvaItems::Ids::Knife) > 0 || Inventory->CountOf(SelvaItems::Ids::Axe) > 0
		|| Inventory->CountOf(SelvaItems::Ids::StoneAxe) > 0);
}

FString ASelvaAnimal::ServerSkin(APawn* By, bool& bOutOk)
{
	bOutOk = false;
	if (!HasAuthority() || !IsDead() || bSkinned || !By)
	{
		return FString();
	}
	if (FVector::Dist(By->GetActorLocation(), GetActorLocation()) > 450.f)
	{
		return TEXT("Trop loin");
	}
	USelvaInventoryComponent* Inventory = By->FindComponentByClass<USelvaInventoryComponent>();
	if (!Inventory)
	{
		return FString();
	}
	if (!HasSkinningTool(Inventory))
	{
		return TEXT("Il faut un couteau ou une hache pour dépecer");
	}
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
	const struct { FName Id; int32 Count; const TCHAR* Name; } Parts[] = {
		{ SelvaItems::Ids::RawMeat, Data.Meat, TEXT("viande crue") },
		{ SelvaItems::Ids::Bone, Data.Bones, TEXT("os") },
		{ SelvaItems::Ids::Hide, Data.Hides, TEXT("peau") },
	};
	FString Text = TEXT("Dépecé :");
	bool bDropped = false;
	for (const auto& Part : Parts)
	{
		if (Part.Count <= 0)
		{
			continue;
		}
		const int32 Added = Inventory->AddItem(Part.Id, Part.Count);
		if (Added < Part.Count)
		{
			// Trop lourd : le reste tombe à côté de la carcasse.
			ASelvaItemPickup::SpawnPickup(GetWorld(), Part.Id, Part.Count - Added, GetActorLocation() + FVector(FMath::FRandRange(-60.f, 60.f), FMath::FRandRange(-60.f, 60.f), 0.f), FMath::FRandRange(0.f, 360.f));
			bDropped = true;
		}
		Text += FString::Printf(TEXT(" %s ×%d"), Part.Name, Part.Count);
	}
	if (bDropped)
	{
		Text += TEXT(" (trop lourd : le reste est au sol)");
	}
	WakeReplication(); // la carcasse dormait : les clients doivent voir « dépecé »
	// Compétence Chance : un morceau de plus.
	if (USelvaSkillsComponent::RollLuckFor(By))
	{
		const FName Extra = Data.Hides > 0 && FMath::RandBool() ? SelvaItems::Ids::Hide : SelvaItems::Ids::RawMeat;
		if (Inventory->AddItem(Extra, 1) <= 0)
		{
			ASelvaItemPickup::SpawnPickup(GetWorld(), Extra, 1, GetActorLocation() + FVector(40.f, 0.f, 0.f), FMath::FRandRange(0.f, 360.f));
		}
		Text += Extra == SelvaItems::Ids::Hide ? TEXT(" + peau (chance)") : TEXT(" + viande (chance)");
	}
	bSkinned = true;
	bOutOk = true;
	ForceNetUpdate();
	// 13 déc. : la carcasse dépecée reste 3 minutes (aplatie, sombre) au lieu de disparaître sous les yeux.
	SetLifeSpan(180.f);
	SelvaSound::PlayAtAll(this, FName(TEXT("Impact.Chair")), GetActorLocation() + FVector(0.f, 0.f, 20.f));
	UE_LOG(LogSelva, Log, TEXT("[Chasse] %s dépecé par %s"), *GetDisplayName(), *By->GetName());
	return Text;
}

// ---------------------------------------------------------------------------------------
// Vrais modèles animés (choix de Hugo, 12 déc. 2026 : planche planche_animaux.jpg)
//   - Daguet rouge : biche de l'ANIMAL VARIETY PACK (Protofactor, Fab, licence standard)
//   - Pécari       : cochon du même pack
//   - Caïman       : crocodile de l'AFRICAN ANIMALS PACK (Protofactor)
//   - Singe        : Monkey_B1 (Animated3D, Fab, licence personnelle), /Game/Animaux/Singe
//   - Jaguar, capybara, tapir : Tripo à partir de photos validées par Hugo, /Game/Animaux/<Espèce>
// Un modèle absent du projet (packs hors dépôt) : l'espèce garde ses formes simples.
// ---------------------------------------------------------------------------------------

namespace
{
	struct FSelvaAnimalModel
	{
		const TCHAR* Mesh = nullptr;
		const TCHAR* Idle = nullptr;
		const TCHAR* Graze = nullptr;
		const TCHAR* Alert = nullptr;
		const TCHAR* Walk = nullptr;
		const TCHAR* Run = nullptr;
		const TCHAR* Attack = nullptr;
		const TCHAR* Death = nullptr;
		const TCHAR* Rest = nullptr;
		/** Longueur voulue du museau au bout de la queue (cm) : l'échelle s'en déduit. */
		float Length = 100.f;
		/** Lacet du maillage pour qu'il regarde vers +X. */
		float Yaw = -90.f;
		/** Maillage suiveur (langue du serpent), animé par le squelette du corps. */
		const TCHAR* Follower = nullptr;
		/** Échelle fixe (0 = déduite de Length) : pour un serpent enroulé, la boîte ne dit pas sa longueur. */
		float FixedScale = 0.f;
	};

#define SELVA_DEER(N) TEXT("/Game/AnimalVarietyPack/DeerStagAndDoe/Animations/ANIM_DeerDoe_" N ".ANIM_DeerDoe_" N)
#define SELVA_PIG(N) TEXT("/Game/AnimalVarietyPack/Pig/Animations/ANIM_Pig_" N ".ANIM_Pig_" N)
#define SELVA_CROC(N) TEXT("/Game/AfricanAnimalsPack/Crocodile/Animations/ANIM_Crocodile_" N ".ANIM_Crocodile_" N)
#define SELVA_SINGE(N) TEXT("/Game/Animaux/Singe/SK_Singe_Anim_" N ".SK_Singe_Anim_" N)
#define SELVA_MAMBA(N) TEXT("/Game/Animaux/Serpent/Black_Mamba_v4_Rigged_Animated/SkeletalMeshes/Black_Mamba_v4_Rigged_Animated" N ".Black_Mamba_v4_Rigged_Animated" N)
#define SELVA_TRIPO(E, N) TEXT("/Game/Animaux/" E "/SK_" E "_Anim_" N ".SK_" E "_Anim_" N)

	const FSelvaAnimalModel* FindAnimalModel(ESelvaAnimalSpecies Species)
	{
		static const FSelvaAnimalModel Models[] = {
			// Capybara (Tripo)
			{ TEXT("/Game/Animaux/Capybara/SK_Capybara.SK_Capybara"), SELVA_TRIPO("Capybara", "Idle"), nullptr, nullptr,
				SELVA_TRIPO("Capybara", "Walk"), SELVA_TRIPO("Capybara", "Walk"), nullptr, nullptr, nullptr, 120.f, 0.f },
			// Pécari
			{ TEXT("/Game/AnimalVarietyPack/Pig/Meshes/SK_Pig.SK_Pig"), SELVA_PIG("IdleBreathe"), SELVA_PIG("SniffleforFood"), SELVA_PIG("IdleLookAround"),
				SELVA_PIG("Walk"), SELVA_PIG("Run"), SELVA_PIG("attack"), SELVA_PIG("Death"), SELVA_PIG("Rest"), 130.f, -90.f },
			// Daguet rouge
			{ TEXT("/Game/AnimalVarietyPack/DeerStagAndDoe/Meshes/SK_DeerDoe.SK_DeerDoe"), SELVA_DEER("IdleBreathe"), SELVA_DEER("IdleGraze"), SELVA_DEER("IdleLookAround"),
				SELVA_DEER("Walk"), SELVA_DEER("Run"), nullptr, SELVA_DEER("Death"), SELVA_DEER("IdleRest"), 125.f, -90.f },
			// Tapir (Tripo)
			{ TEXT("/Game/Animaux/Tapir/SK_Tapir.SK_Tapir"), SELVA_TRIPO("Tapir", "Idle"), nullptr, nullptr,
				SELVA_TRIPO("Tapir", "Walk"), SELVA_TRIPO("Tapir", "Walk"), nullptr, nullptr, nullptr, 200.f, 0.f },
			// Caïman
			{ TEXT("/Game/AfricanAnimalsPack/Crocodile/Meshes/SK_Crocodile.SK_Crocodile"), SELVA_CROC("Idle"), nullptr, SELVA_CROC("Idle"),
				SELVA_CROC("Walk"), SELVA_CROC("Walk"), SELVA_CROC("BiteForward"), SELVA_CROC("Death"), SELVA_CROC("IdleRest1"), 260.f, -90.f },
			// Jaguar (Tripo)
			{ TEXT("/Game/Animaux/Jaguar/SK_Jaguar.SK_Jaguar"), SELVA_TRIPO("Jaguar", "Idle"), nullptr, nullptr,
				SELVA_TRIPO("Jaguar", "Walk"), SELVA_TRIPO("Jaguar", "Walk"), nullptr, nullptr, nullptr, 200.f, 0.f },
			// Singe hurleur
			{ TEXT("/Game/Animaux/Singe/SK_Singe.SK_Singe"), SELVA_SINGE("Idle"), SELVA_SINGE("Eat"), SELVA_SINGE("Roar"),
				SELVA_SINGE("Run"), SELVA_SINGE("Run"), SELVA_SINGE("Roar2"), SELVA_SINGE("Die"), SELVA_SINGE("SitIdle"), 95.f, -90.f },
			// Fer-de-lance : mamba noir d'Animal Animator (Sketchfab, CC BY : créditer animalanimator.com), 2,5 m -> 1,6 m.
			{ TEXT("/Game/Animaux/Serpent/Black_Mamba_v4_Rigged_Animated/SkeletalMeshes/BlackMamba.BlackMamba"), SELVA_MAMBA("01_Idle"), nullptr, SELVA_MAMBA("01_Idle"),
				SELVA_MAMBA("04_Move_Slow"), SELVA_MAMBA("03_Move_Fast"), SELVA_MAMBA("02_Strike"), SELVA_MAMBA("06_Coiled_Rest"), SELVA_MAMBA("06_Coiled_Rest"), 0.f, 0.f,
				TEXT("/Game/Animaux/Serpent/Black_Mamba_v4_Rigged_Animated/SkeletalMeshes/BlackMamba_Tongue.BlackMamba_Tongue"), 0.65f },
		};
		static_assert(UE_ARRAY_COUNT(Models) == SelvaAnimals::NumSpecies(), "un modèle par espèce");
		const int32 Index = static_cast<int32>(Species);
		return Index >= 0 && Index < UE_ARRAY_COUNT(Models) && Models[Index].Mesh ? &Models[Index] : nullptr;
	}

#undef SELVA_DEER
#undef SELVA_PIG
#undef SELVA_CROC
#undef SELVA_SINGE
#undef SELVA_TRIPO
#undef SELVA_MAMBA

	UAnimationAsset* LoadAnimalAnim(const TCHAR* Path)
	{
		return Path ? LoadObject<UAnimationAsset>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
	}
}

bool ASelvaAnimal::BuildModelVisual()
{
	bHasModel = false;
	CurrentAnim = nullptr;
	const FSelvaAnimalModel* Model = FindAnimalModel(Species);
	USkeletalMesh* ModelMesh = Model ? LoadObject<USkeletalMesh>(nullptr, Model->Mesh, nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
	USkeletalMeshComponent* Skin = GetMesh();
	if (!ModelMesh || !Skin)
	{
		if (Skin)
		{
			Skin->SetVisibility(false);
		}
		return false;
	}
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
	Skin->SetSkeletalMesh(ModelMesh);
	Skin->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Skin->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Skin->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
	Skin->bEnableUpdateRateOptimizations = true;
	Skin->SetCachedMaxDrawDistance(25000.f); // 13 déc. : à 160 m les animaux surgissaient à l'écran
	Skin->SetCastShadow(true);
	// Images sautées de loin : la pose est interpolée entre deux mises à jour (sinon le pas saccade).
	if (Skin->AnimUpdateRateParams)
	{
		Skin->AnimUpdateRateParams->bInterpolateSkippedFrames = true;
	}
	// Échelle d'après la longueur voulue ; pieds au bas de la capsule, corps centré sur elle.
	const FBoxSphereBounds Bounds = ModelMesh->GetBounds();
	const FRotator Yaw(0.f, Model->Yaw, 0.f);
	const FVector Ext = Yaw.RotateVector(Bounds.BoxExtent).GetAbs();
	const float Scale = Model->FixedScale > 0.f ? Model->FixedScale : Model->Length / FMath::Max(2.f * Ext.X, 1.f);
	const FVector Center = Yaw.RotateVector(Bounds.Origin) * Scale;
	const float Bottom = (Bounds.Origin.Z - Bounds.BoxExtent.Z) * Scale;
	Skin->SetRelativeScale3D(FVector(Scale));
	ModelScale = Scale;
	Skin->SetRelativeLocationAndRotation(FVector(-Center.X, -Center.Y, -Data.CapsuleHalfHeight - Bottom), Yaw);
	Skin->SetVisibility(true);
	if (Species == ESelvaAnimalSpecies::Peccary)
	{
		// Le cochon du pack est rose : peau sale du même pack, foncée vers le gris-brun du pécari à collier.
		UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_SelvaPropMaps.M_SelvaPropMaps"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		UTexture* Color = LoadObject<UTexture>(nullptr, TEXT("/Game/AnimalVarietyPack/Pig/Textures/T_PigDirty_BaseColor.T_PigDirty_BaseColor"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		UTexture* Normal = LoadObject<UTexture>(nullptr, TEXT("/Game/AnimalVarietyPack/Pig/Textures/T_PigDirty_Nml.T_PigDirty_Nml"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (Parent && Color)
		{
			UMaterialInstanceDynamic* Mat = UMaterialInstanceDynamic::Create(Parent, this);
			Mat->SetTextureParameterValue(TEXT("BaseColor"), Color);
			if (Normal)
			{
				Mat->SetTextureParameterValue(TEXT("Normal"), Normal);
			}
			Mat->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.34f, 0.3f, 0.26f)); // 13 déc. : 0.2 le rendait noir à l'ombre des palmiers
			Mat->SetScalarParameterValue(TEXT("RoughnessScale"), 0.9f);
			// 13 déc. (« ils n'ont pas de poils ») : les cartes de poils du pack gardent leur matériau à trous
			// (poils sales), foncé si possible ; seule la peau prend le gris-brun.
			// Le matériau d'origine des poils (M_PigHair) est le seul marqué pour maillage squelettique et n'a
			// aucun paramètre : on le laisse tel quel (M_PigHairDirty donnait un damier gris en jeu).
			for (int32 Slot = 0; Slot < Skin->GetNumMaterials(); ++Slot)
			{
				const UMaterialInterface* Original = Skin->GetMaterial(Slot);
				if (Original && Original->GetName().Contains(TEXT("Hair")))
				{
					continue;
				}
				else
				{
					Skin->SetMaterial(Slot, Mat);
				}
			}
		}
	}
	else if (Species == ESelvaAnimalSpecies::Snake)
	{
		// Mamba gris-olive réchauffé vers le brun du fer-de-lance.
		for (int32 Slot = 0; Slot < Skin->GetNumMaterials(); ++Slot)
		{
			if (UMaterialInstanceDynamic* Mat = Skin->CreateDynamicMaterialInstance(Slot))
			{
				Mat->SetVectorParameterValue(TEXT("BaseColorFactor"), FLinearColor(1.1f, 0.92f, 0.7f));
			}
		}
	}
	else if (Species == ESelvaAnimalSpecies::Monkey)
	{
		// 13 déc. : orange vif uniforme qui ressortait trop dans les feuillages ; même matériau avec une teinte,
		// rabattu vers le roux sombre du hurleur.
		if (UMaterialInterface* Tinted = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_SingeTeinte.M_SingeTeinte"), nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			for (int32 Slot = 0; Slot < Skin->GetNumMaterials(); ++Slot)
			{
				const UMaterialInterface* Original = Skin->GetMaterial(Slot);
				if (Original && Original->GetName().StartsWith(TEXT("Body")))
				{
					UMaterialInstanceDynamic* Mat = UMaterialInstanceDynamic::Create(Tinted, this);
					Mat->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.3f, 0.18f, 0.15f) * CVarSingeSombre.GetValueOnGameThread());
					Skin->SetMaterial(Slot, Mat);
				}
			}
		}
	}
	// Fourrure en coquilles : couches du même maillage, gonflées le long de la normale, percées en poils.
	{
		float FurLength = 0.f;
		float FurDensity = 300.f;
		UTexture* FurColor = nullptr;
		FLinearColor FurTint(1.f, 1.f, 1.f);
		if (Species == ESelvaAnimalSpecies::Peccary)
		{
			// Pécari : soies raides et longues, visibles de loin.
			FurLength = 3.f; FurDensity = 220.f; FurTint = FLinearColor(0.14f, 0.18f, 0.19f); // 13 déc. : texture rose, poils plus gris et plus courts (boule floue rosée de près)
			FurColor = LoadObject<UTexture>(nullptr, TEXT("/Game/AnimalVarietyPack/Pig/Textures/T_PigDirty_BaseColor.T_PigDirty_BaseColor"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		}
		else if (Species == ESelvaAnimalSpecies::Monkey)
		{
			// 14 déc. (« lisse, orangé clair ») : vrai pelage en coquilles, même teinte roux brun que la peau.
			FurLength = 1.4f; FurDensity = 320.f; FurTint = FLinearColor(0.3f, 0.18f, 0.15f) * CVarSingeSombre.GetValueOnGameThread();
			FurColor = LoadObject<UTexture>(nullptr, TEXT("/Game/Animaux/Singe/Body_B1_Diffuse.Body_B1_Diffuse"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		}
		else if (Species == ESelvaAnimalSpecies::Jaguar || Species == ESelvaAnimalSpecies::Capybara)
		{
			FurLength = Species == ESelvaAnimalSpecies::Jaguar ? 0.9f : 1.6f;
			FurDensity = Species == ESelvaAnimalSpecies::Jaguar ? 420.f : 300.f;
			if (UMaterialInterface* Base = Skin->GetMaterial(0))
			{
				Base->GetTextureParameterValue(FName(TEXT("DiffuseColorMap")), FurColor);
			}
		}
		UMaterialInterface* FurParent = FurLength > 0.f && FurColor
			? LoadObject<UMaterialInterface>(nullptr, Species == ESelvaAnimalSpecies::Monkey ? TEXT("/Game/Materials/M_SingePoil.M_SingePoil") : TEXT("/Game/Animaux/Materiaux/M_SelvaFurShell.M_SelvaFurShell"), nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr; // singe : poil mat (14 déc. : beige pêche au soleil)
		if (FurParent)
		{
			constexpr int32 NumShells = 8;
			for (int32 i = 1; i <= NumShells; ++i)
			{
				USkeletalMeshComponent* Shell = NewObject<USkeletalMeshComponent>(this);
				Shell->SetupAttachment(Skin);
				Shell->SetSkeletalMesh(Skin->GetSkeletalMeshAsset());
				Shell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Shell->SetCastShadow(false);
				Shell->SetCachedMaxDrawDistance(Species == ESelvaAnimalSpecies::Peccary ? 5000.f : 4000.f);
				UMaterialInstanceDynamic* Mat = UMaterialInstanceDynamic::Create(FurParent, this);
				Mat->SetTextureParameterValue(TEXT("BaseColor"), FurColor);
				Mat->SetVectorParameterValue(TEXT("Tint"), FurTint);
				Mat->SetScalarParameterValue(TEXT("Layer"), float(i) / NumShells);
				Mat->SetScalarParameterValue(TEXT("Length"), FurLength);
				Mat->SetScalarParameterValue(TEXT("Density"), FurDensity);
				for (int32 Slot = 0; Slot < Shell->GetNumMaterials(); ++Slot)
				{
					Shell->SetMaterial(Slot, Mat);
				}
				Shell->RegisterComponent();
				Shell->SetLeaderPoseComponent(Skin);
			}
		}
	}
	if (Model->Follower)
	{
		if (USkeletalMesh* FollowerMesh = LoadObject<USkeletalMesh>(nullptr, Model->Follower, nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			USkeletalMeshComponent* Extra = NewObject<USkeletalMeshComponent>(this);
			Extra->SetupAttachment(Skin);
			Extra->SetSkeletalMesh(FollowerMesh);
			Extra->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Extra->SetCastShadow(false);
			Extra->SetCachedMaxDrawDistance(4000.f);
			Extra->RegisterComponent();
			Extra->SetLeaderPoseComponent(Skin);
		}
	}
	bHasModel = true;
	bNoIdleAnim = LoadAnimalAnim(Model->Idle) == nullptr;
	if (bNoIdleAnim)
	{
		// Marche seule : animation faite par le code (pose debout prise dans la marche, tête, respiration).
		if (UAnimSequence* WalkSeq = Cast<UAnimSequence>(LoadAnimalAnim(Model->Walk)))
		{
			Skin->SetAnimInstanceClass(USelvaTripoAnimInstance::StaticClass());
			if (USelvaTripoAnimInstance* Tripo = Cast<USelvaTripoAnimInstance>(Skin->GetAnimInstance()))
			{
				Tripo->Walk = WalkSeq;
				Tripo->Prepare(Skin);
				CurrentAnim = WalkSeq;
				TripoWalkTime = FMath::FRandRange(0.f, WalkSeq->GetPlayLength());
				TripoStand = 1.f;
			}
		}
	}
	ModelBase = Skin->GetRelativeTransform();
	bModelHasDeath = LoadAnimalAnim(Model->Death) != nullptr;
	UpdateModelAnimation(0.f, 0.f);
	return true;
}

void ASelvaAnimal::UpdateModelAnimation(float Speed, float DeltaSeconds)
{
	const FSelvaAnimalModel* Model = FindAnimalModel(Species);
	USkeletalMeshComponent* Skin = GetMesh();
	if (!Model || !Skin)
	{
		return;
	}
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
	if (USelvaTripoAnimInstance* Tripo = bNoIdleAnim ? Cast<USelvaTripoAnimInstance>(Skin->GetAnimInstance()) : nullptr)
	{
		// Le temps propre de l'animal (13 déc. : avec le temps de l'image, la marche se figeait par à-coups
		// dès que l'animal pensait moins souvent).
		const float Dt = DeltaSeconds;
		const float Len = Tripo->Walk ? FMath::Max(Tripo->Walk->GetPlayLength(), 0.1f) : 1.f;
		const bool bMoving = Speed > 15.f && !IsDead();
		if (bMoving)
		{
			TripoWalkRate = FMath::Clamp(Speed / FMath::Max(Data.WalkSpeed, 1.f), 0.5f, 1.6f);
			TripoStand = FMath::FInterpConstantTo(TripoStand, 0.f, Dt, 1.f / 0.25f);
		}
		else
		{
			// Les pas ralentissent pendant que le corps rejoint la pose debout (fondu de 0,6 s).
			TripoWalkRate = FMath::FInterpConstantTo(TripoWalkRate, 0.f, Dt, 1.f / 0.35f);
			TripoStand = FMath::FInterpConstantTo(TripoStand, 1.f, Dt, 1.f / 0.6f);
		}
		TripoWalkTime = FMath::Fmod(TripoWalkTime + Dt * TripoWalkRate, Len);
		const float Stand = FMath::SmoothStep(0.f, 1.f, TripoStand);
		Tripo->WalkTime = TripoWalkTime;
		Tripo->StandAlpha = Stand;
		// Debout : la tête bouge un peu (regarde à droite, à gauche, se baisse), différemment pour chaque animal.
		const float T = GetWorld()->GetTimeSeconds() + (GetUniqueID() % 89) * 0.53f;
		const float Look = IsDead() ? 0.f : Stand;
		Tripo->HeadOffset = FRotator(
			(4.f * FMath::Sin(T * 2.f * PI * 0.07f) + 2.f * FMath::Sin(T * 2.f * PI * 0.19f)) * Look,
			(12.f * FMath::Sin(T * 2.f * PI * 0.045f) + 4.f * FMath::Sin(T * 2.f * PI * 0.13f)) * Look,
			0.f);
		const float Breath = IsDead() ? 0.f : FMath::Sin((GetWorld()->GetTimeSeconds() + (GetUniqueID() % 53) * 0.21f) * 2.f * PI * 0.3f) * 0.015f * Stand;
		if (!IsDead())
		{
			Skin->SetRelativeScale3D(FVector(ModelScale, ModelScale * (1.f + Breath), ModelScale * (1.f + Breath * 0.6f)));
		}
		return;
	}
	if (ForcedAnim && !IsDead())
	{
		if (CurrentAnim != ForcedAnim)
		{
			CurrentAnim = ForcedAnim;
			Skin->PlayAnimation(ForcedAnim, true);
		}
		Skin->SetPlayRate(1.f);
		return;
	}
	if (IsArboreal() && !IsDead() && GetWorld()->GetTimeSeconds() >= HitAnimUntil)
	{
		// Singe : cramponné au tronc pendant qu'il monte ou descend ; passages assis -> tronc et tronc -> assis.
		const float Now = GetWorld()->GetTimeSeconds();
		if (ArborMode != LastArborMode)
		{
			if (LastArborMode == 2 && ArborMode == 3)
			{
				ClimbSitUntil = Now + 1.3f;
			}
			if (LastArborMode == 3 && ArborMode == 1)
			{
				SitClimbUntil = Now + 0.5f;
			}
			LastArborMode = ArborMode;
		}
		const TCHAR* ArborPath = nullptr;
		bool bPerchHold = false;
		bool bArborLoop = true;
		float ArborRate = 1.f;
		if (ArborMode == 1 || ArborMode == 2)
		{
			if (Now < SitClimbUntil)
			{
				ArborPath = TEXT("/Game/Animaux/Singe/SK_Singe_Anim_SitClimb.SK_Singe_Anim_SitClimb");
				bArborLoop = false;
			}
			else
			{
				ArborPath = TEXT("/Game/Animaux/Singe/SK_Singe_Anim_ClimbIdle.SK_Singe_Anim_ClimbIdle");
				ArborRate = ArborMode == 1 ? 1.8f : 1.2f;
			}
		}
		else if (ArborMode == 3 && Now < ClimbSitUntil)
		{
			ArborPath = TEXT("/Game/Animaux/Singe/SK_Singe_Anim_ClimbSit.SK_Singe_Anim_ClimbSit");
			bArborLoop = false;
		}
		else if (ArborMode == 0 && bHasPerch && GetCharacterMovement()->MovementMode == MOVE_Flying && GetVelocity().Size() < 40.f)
		{
			// 14 déc. (« ils flottent dans le vide ») : arrêté dans l'arbre, accroché au tronc, pas debout sur rien.
			static FString HoldPath;
			const FString HoldName = CVarSingePriseAnim.GetValueOnGameThread();
			HoldPath = FString::Printf(TEXT("/Game/Animaux/Singe/SK_Singe_Anim_%s.SK_Singe_Anim_%s"), *HoldName, *HoldName);
			ArborPath = *HoldPath;
			ArborRate = 0.6f;
			bPerchHold = CVarSingePrise.GetValueOnGameThread() >= 0.f;
		}
		{
			// 14 déc. (« à 2 m, le corps pend à 30-50 cm de l'écorce ») : accroché, le corps bascule vers le tronc
			// autour des pieds, et avance un peu.
			if (!bPerchSkinSaved)
			{
				PerchSkinBase = Skin->GetRelativeTransform();
				bPerchSkinSaved = true;
			}
			const float Want = bPerchHold ? 1.f : 0.f;
			const float Prev = PerchLeanNow;
			PerchLeanNow = FMath::FInterpConstantTo(PerchLeanNow, Want, GetWorld()->GetDeltaSeconds(), 2.f);
			if (PerchLeanNow > 0.f || Prev > 0.f)
			{
				const FQuat Lean(FRotator(-CVarSingePenche.GetValueOnGameThread() * PerchLeanNow, 0.f, 0.f));
				const FVector Base = PerchSkinBase.GetLocation();
				Skin->SetRelativeLocationAndRotation(Base + FVector(CVarSingeAvance.GetValueOnGameThread() - PerchFit, CVarSingeDecale.GetValueOnGameThread(), 0.f) * PerchLeanNow, Lean * PerchSkinBase.GetRotation());
				if (PerchLeanNow >= 1.f && !bPerchFitDone)
				{
					FitPerchToBark();
				}
				else if (PerchLeanNow <= 0.f)
				{
					bPerchFitDone = false;
					PerchFit = 0.f;
				}
			}
		}		if (UAnimationAsset* ArborAnim = ArborPath ? LoadAnimalAnim(ArborPath) : nullptr)
		{
			const int32 TwoHands = CVarSingeDeuxMains.GetValueOnGameThread();
			if (bPerchHold && TwoHands != 0 && Cast<UAnimSequence>(ArborAnim))
			{
				// 14 déc. (« une vraie prise à 2 mains ») : la pose figée, et le bras qui tient recopié sur l'autre.
				USelvaClimbAnimInstance* Climb = Cast<USelvaClimbAnimInstance>(Skin->GetAnimInstance());
				if (!Climb || Skin->GetAnimationMode() != EAnimationMode::AnimationBlueprint)
				{
					Skin->SetAnimInstanceClass(USelvaClimbAnimInstance::StaticClass());
					Climb = Cast<USelvaClimbAnimInstance>(Skin->GetAnimInstance());
				}
				if (Climb)
				{
					UAnimSequence* Seq = Cast<UAnimSequence>(ArborAnim);
					Climb->Pose = Seq;
					Climb->PoseTime = FMath::Clamp(CVarSingePrise.GetValueOnGameThread(), 0.f, 1.f) * Seq->GetPlayLength();
					Climb->MirrorMode = FMath::Clamp(TwoHands, 0, 2);
					if (!bPerchFitDone)
					{
						for (bool& bIK : Climb->bLimbIK) { bIK = false; }
					}
					CurrentAnim = nullptr; // à la sortie de la pose, l'animation suivante est relancée en mode simple
					return;
				}
			}			if (ArborAnim != CurrentAnim)
			{
				CurrentAnim = ArborAnim;
				Skin->PlayAnimation(ArborAnim, bArborLoop);
			}
			Skin->SetPlayRate(bPerchHold ? 0.f : ArborRate);
			if (bPerchHold)
			{
				// Les deux mains serrées sur l'écorce : une seule image de l'escalade, figée (plus de main levée dans le vide).
				const float Len = CurrentAnim ? CurrentAnim->GetPlayLength() : 1.f;
				Skin->SetPosition(FMath::Clamp(CVarSingePrise.GetValueOnGameThread(), 0.f, 1.f) * Len, false); // fraction de la durée
			}
			return;
		}
	}
	const TCHAR* Path = Model->Idle;
	bool bLoop = true;
	float Rate = 1.f;
	const float RunFrom = (Data.WalkSpeed + Data.RunSpeed) * 0.5f;
	if (!IsDead() && GetWorld()->GetTimeSeconds() < HitAnimUntil)
	{
		return; // l'animation du coup se termine
	}
	if (IsDead())
	{
		Path = Model->Death;
		bLoop = false;
	}
	else if (State == ESelvaAnimalState::Attack && Model->Attack && Speed < Data.WalkSpeed)
	{
		Path = Model->Attack;
	}
	else if (Speed > RunFrom && Model->Run)
	{
		Path = Model->Run;
		Rate = FMath::Clamp(Speed / FMath::Max(Data.RunSpeed, 1.f), 0.6f, 1.6f);
	}
	else if (Speed > 15.f && (Model->Walk || Model->Run))
	{
		Path = Model->Walk ? Model->Walk : Model->Run;
		const float Ref = Model->Walk && Model->Walk != Model->Run ? Data.WalkSpeed : Data.RunSpeed;
		Rate = FMath::Clamp(Speed / FMath::Max(Ref, 1.f), 0.5f, 1.6f);
	}
	else if ((State == ESelvaAnimalState::Rest || State == ESelvaAnimalState::Ambush) && Model->Rest)
	{
		Path = Model->Rest;
	}
	else if ((State == ESelvaAnimalState::Alert || State == ESelvaAnimalState::Stalk || State == ESelvaAnimalState::Flee) && Model->Alert)
	{
		Path = Model->Alert;
	}
	else if (State == ESelvaAnimalState::Wander && Model->Graze)
	{
		// Broute par moments : 8 s sur 14, décalé d'un animal à l'autre.
		const float T = GetWorld()->GetTimeSeconds() + (GetUniqueID() % 97) * 0.37f;
		if (FMath::Fmod(T, 14.f) < 8.f)
		{
			Path = Model->Graze;
		}
	}
	UAnimationAsset* Anim = LoadAnimalAnim(Path);
	if (!Anim)
	{
		Anim = LoadAnimalAnim(Model->Idle);
		bLoop = true;
	}
	if (!Anim)
	{
		// Pas d'animation d'attente (modèles Tripo) : la marche figée au premier pas, pieds au sol.
		Anim = LoadAnimalAnim(Model->Walk);
		Rate = 0.f;
	}
	if (Anim && Anim != CurrentAnim)
	{
		CurrentAnim = Anim;
		Skin->PlayAnimation(Anim, bLoop);
	}
	if (Rate == 0.f && Skin->GetPlayRate() != 0.f)
	{
		Skin->SetPosition(0.f, false);
	}
	Skin->SetPlayRate(Rate);
	// À l'arrêt sans animation d'attente : le flanc se soulève doucement (respiration), pour ne pas faire statue.
	const float Breath = Rate == 0.f && !IsDead()
		? FMath::Sin((GetWorld()->GetTimeSeconds() + (GetUniqueID() % 53) * 0.21f) * 2.f * PI * 0.3f) * 0.015f : 0.f;
	if (!IsDead())
	{
		Skin->SetRelativeScale3D(FVector(ModelScale, ModelScale * (1.f + Breath), ModelScale * (1.f + Breath * 0.6f)));
	}
}

// ---------------------------------------------------------------------------------------
// Visuel (formes du moteur, PROVISOIRES en attendant les modèles validés)
// ---------------------------------------------------------------------------------------

namespace
{
	UStaticMeshComponent* AddAnimalPart(USceneComponent* Root, const TCHAR* Shape, const FVector& Location, const FRotator& Rotation, const FVector& SizeCm, const FLinearColor& Color)
	{
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(Root->GetOwner());
		Part->SetupAttachment(Root);
		Part->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, Shape));
		Part->SetRelativeLocationAndRotation(Location, Rotation);
		Part->SetRelativeScale3D(SizeCm / 100.f);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCastShadow(SizeCm.GetMax() > 20.f);
		Part->SetCachedMaxDrawDistance(16000.f); // plus rien au-delà de 160 m
		Part->RegisterComponent();
		SelvaShapes::ApplyColor(Part, Color);
		return Part;
	}
}

void ASelvaAnimal::BuildVisual()
{
	if (bVisualBuilt)
	{
		return;
	}
	bVisualBuilt = true;
	if (VisualRoot)
	{
		TArray<USceneComponent*> OldParts;
		VisualRoot->GetChildrenComponents(true, OldParts);
		for (USceneComponent* Child : OldParts)
		{
			Child->DestroyComponent();
		}
		VisualRoot->DestroyComponent();
	}
	Legs.Reset();
	Segments.Reset();
	HeadPart = nullptr;
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
	if (BuildModelVisual())
	{
		// Racine vide au centre du corps : visée des tests et commandes (aimanimal).
		VisualRoot = NewObject<USceneComponent>(this);
		VisualRoot->SetupAttachment(GetCapsuleComponent());
		VisualRoot->SetRelativeLocation(FVector(0.f, 0.f, -Data.CapsuleHalfHeight + Data.LegLength + Data.BodySize.Z * 0.5f));
		VisualRoot->RegisterComponent();
		return;
	}
	const FVector Body = Data.BodySize;
	const float H = Data.CapsuleHalfHeight;
	const float L = Data.LegLength;
	// La racine est au centre du corps : l'animal mort bascule autour de ce point.
	VisualRoot = NewObject<USceneComponent>(this);
	VisualRoot->SetupAttachment(GetCapsuleComponent());
	VisualRoot->SetRelativeLocation(FVector(0.f, 0.f, -H + L + Body.Z * 0.5f));
	VisualRoot->RegisterComponent();

	const FLinearColor Dark = Data.Color * 0.6f;
	const FLinearColor Black(0.03f, 0.03f, 0.03f);
	USceneComponent* Root = VisualRoot;
	FVector HeadAt(Body.X * 0.5f + Data.HeadSize.X * 0.2f, 0.f, Body.Z * 0.25f);

	if (Species == ESelvaAnimalSpecies::Snake)
	{
		// Corps en S : une chaîne de boules qui ondule en avançant.
		const int32 N = 8;
		for (int32 i = 0; i < N; ++i)
		{
			const float X = Body.X * 0.5f - (Body.X / (N - 1)) * i;
			const float W = Body.Y * (1.f - 0.45f * FMath::Abs(i - 2.f) / N);
			Segments.Add(AddAnimalPart(Root, SelvaShapes::SpherePath, FVector(X, 0.f, 0.f), FRotator::ZeroRotator, FVector(Body.X / (N - 1) * 1.5f, W, Body.Z), i % 2 ? Data.Color : Dark));
		}
		HeadAt = FVector(Body.X * 0.5f + Data.HeadSize.X * 0.5f, 0.f, 4.f);
		HeadBase = HeadAt;
		HeadPart = AddAnimalPart(Root, SelvaShapes::SpherePath, HeadAt, FRotator::ZeroRotator, Data.HeadSize, Dark);
		return;
	}

	if (Species == ESelvaAnimalSpecies::Caiman)
	{
		// Corps plat et long, gueule en pointe, queue épaisse, pattes écartées.
		AddAnimalPart(Root, SelvaShapes::CubePath, FVector(10.f, 0.f, 0.f), FRotator::ZeroRotator, FVector(Body.X * 0.55f, Body.Y, Body.Z), Data.Color);
		AddAnimalPart(Root, SelvaShapes::CylinderPath, FVector(-Body.X * 0.38f, 0.f, -2.f), FRotator(90.f, 0.f, 0.f), FVector(Body.Z * 0.9f, Body.Y * 0.6f, Body.X * 0.45f), Dark);
		HeadAt = FVector(Body.X * 0.27f + Data.HeadSize.X * 0.5f, 0.f, 0.f);
		AddAnimalPart(Root, SelvaShapes::SpherePath, HeadAt + FVector(-12.f, 7.f, Data.HeadSize.Z * 0.5f), FRotator::ZeroRotator, FVector(6.f, 6.f, 6.f), FLinearColor(0.7f, 0.6f, 0.1f));
		AddAnimalPart(Root, SelvaShapes::SpherePath, HeadAt + FVector(-12.f, -7.f, Data.HeadSize.Z * 0.5f), FRotator::ZeroRotator, FVector(6.f, 6.f, 6.f), FLinearColor(0.7f, 0.6f, 0.1f));
		HeadBase = HeadAt;
		HeadPart = AddAnimalPart(Root, SelvaShapes::CubePath, HeadAt, FRotator::ZeroRotator, Data.HeadSize, Data.Color);
		for (int32 i = 0; i < 4; ++i)
		{
			const float X = (i < 2 ? 1.f : -1.f) * Body.X * 0.18f;
			const float Y = (i % 2 == 0 ? 1.f : -1.f) * (Body.Y * 0.5f + 6.f);
			Legs.Add(AddAnimalPart(Root, SelvaShapes::CylinderPath, FVector(X, Y, -Body.Z * 0.4f), FRotator(0.f, 0.f, i % 2 == 0 ? 35.f : -35.f), FVector(8.f, 8.f, 22.f), Dark));
		}
		return;
	}

	AddAnimalPart(Root, SelvaShapes::SpherePath, FVector::ZeroVector, FRotator::ZeroRotator, Body, Data.Color);
	float LegDiameter = 9.f;
	switch (Species)
	{
	case ESelvaAnimalSpecies::Deer: LegDiameter = 5.f; break;
	case ESelvaAnimalSpecies::Peccary: LegDiameter = 6.f; break;
	case ESelvaAnimalSpecies::Tapir: LegDiameter = 13.f; break;
	case ESelvaAnimalSpecies::Jaguar: LegDiameter = 10.f; break;
	case ESelvaAnimalSpecies::Monkey: LegDiameter = 5.f; break;
	default: break;
	}
	const float LegSpread = Species == ESelvaAnimalSpecies::Monkey ? 0.4f : 0.3f;
	for (int32 i = 0; i < 4; ++i)
	{
		const float X = (i < 2 ? 1.f : -1.f) * Body.X * LegSpread;
		const float Y = (i % 2 == 0 ? 1.f : -1.f) * Body.Y * 0.28f;
		Legs.Add(AddAnimalPart(Root, SelvaShapes::CylinderPath, FVector(X, Y, -Body.Z * 0.35f - L * 0.5f + 4.f), FRotator::ZeroRotator,
			FVector(LegDiameter, LegDiameter, L + 10.f), Dark));
	}
	switch (Species)
	{
	case ESelvaAnimalSpecies::Deer:
		// Cou dressé, petits bois du daguet, queue blanche.
		AddAnimalPart(Root, SelvaShapes::CylinderPath, FVector(Body.X * 0.42f, 0.f, Body.Z * 0.5f), FRotator(-35.f, 0.f, 0.f), FVector(12.f, 12.f, 40.f), Data.Color);
		HeadAt = FVector(Body.X * 0.55f, 0.f, Body.Z * 0.95f);
		AddAnimalPart(Root, SelvaShapes::CylinderPath, HeadAt + FVector(-4.f, 4.f, 14.f), FRotator(-15.f, 0.f, 0.f), FVector(1.5f, 1.5f, 12.f), FLinearColor(0.3f, 0.25f, 0.2f));
		AddAnimalPart(Root, SelvaShapes::CylinderPath, HeadAt + FVector(-4.f, -4.f, 14.f), FRotator(-15.f, 0.f, 0.f), FVector(1.5f, 1.5f, 12.f), FLinearColor(0.3f, 0.25f, 0.2f));
		AddAnimalPart(Root, SelvaShapes::SpherePath, FVector(-Body.X * 0.5f, 0.f, Body.Z * 0.2f), FRotator::ZeroRotator, FVector(10.f, 8.f, 12.f), FLinearColor(0.92f, 0.9f, 0.85f));
		break;
	case ESelvaAnimalSpecies::Jaguar:
		// Longue queue, taches sombres.
		AddAnimalPart(Root, SelvaShapes::CylinderPath, FVector(-Body.X * 0.62f, 0.f, -Body.Z * 0.05f), FRotator(115.f, 0.f, 0.f), FVector(7.f, 7.f, 75.f), Data.Color);
		for (int32 i = 0; i < 7; ++i)
		{
			const float X = Body.X * (-0.32f + 0.11f * i);
			const float Y = (i % 2 ? 1.f : -1.f) * Body.Y * 0.38f;
			AddAnimalPart(Root, SelvaShapes::SpherePath, FVector(X, Y, Body.Z * 0.22f), FRotator::ZeroRotator, FVector(13.f, 6.f, 10.f), Black);
		}
		break;
	case ESelvaAnimalSpecies::Monkey:
		// Queue enroulée vers le haut, visage sombre.
		AddAnimalPart(Root, SelvaShapes::CylinderPath, FVector(-Body.X * 0.65f, 0.f, Body.Z * 0.4f), FRotator(-35.f, 0.f, 0.f), FVector(4.f, 4.f, 60.f), Dark);
		HeadAt = FVector(Body.X * 0.45f, 0.f, Body.Z * 0.55f);
		AddAnimalPart(Root, SelvaShapes::SpherePath, HeadAt + FVector(Data.HeadSize.X * 0.4f, 0.f, -2.f), FRotator::ZeroRotator, FVector(6.f, 10.f, 9.f), Black);
		break;
	default:
		break;
	}
	HeadBase = HeadAt;
	HeadPart = AddAnimalPart(Root, SelvaShapes::SpherePath, HeadAt, FRotator::ZeroRotator, Data.HeadSize, Data.Color);
	switch (Species)
	{
	case ESelvaAnimalSpecies::Peccary:
		// Groin et lèvres blanches.
		AddAnimalPart(Root, SelvaShapes::CylinderPath, HeadAt + FVector(Data.HeadSize.X * 0.5f, 0.f, -3.f), FRotator(-90.f, 0.f, 0.f), FVector(10.f, 10.f, 8.f), FLinearColor(0.85f, 0.83f, 0.78f));
		break;
	case ESelvaAnimalSpecies::Capybara:
		// Museau carré et petites oreilles.
		AddAnimalPart(Root, SelvaShapes::CubePath, HeadAt + FVector(Data.HeadSize.X * 0.45f, 0.f, -2.f), FRotator::ZeroRotator, FVector(10.f, 18.f, 16.f), Dark);
		AddAnimalPart(Root, SelvaShapes::SpherePath, HeadAt + FVector(-6.f, 9.f, 13.f), FRotator::ZeroRotator, FVector(6.f, 4.f, 6.f), Dark);
		AddAnimalPart(Root, SelvaShapes::SpherePath, HeadAt + FVector(-6.f, -9.f, 13.f), FRotator::ZeroRotator, FVector(6.f, 4.f, 6.f), Dark);
		break;
	case ESelvaAnimalSpecies::Tapir:
		// Courte trompe tombante, oreilles rondes.
		AddAnimalPart(Root, SelvaShapes::CylinderPath, HeadAt + FVector(Data.HeadSize.X * 0.55f, 0.f, -8.f), FRotator(-115.f, 0.f, 0.f), FVector(11.f, 11.f, 24.f), Dark);
		AddAnimalPart(Root, SelvaShapes::SpherePath, HeadAt + FVector(-10.f, 14.f, 18.f), FRotator::ZeroRotator, FVector(8.f, 4.f, 10.f), Dark);
		AddAnimalPart(Root, SelvaShapes::SpherePath, HeadAt + FVector(-10.f, -14.f, 18.f), FRotator::ZeroRotator, FVector(8.f, 4.f, 10.f), Dark);
		break;
	case ESelvaAnimalSpecies::Jaguar:
		// Oreilles rondes.
		AddAnimalPart(Root, SelvaShapes::SpherePath, HeadAt + FVector(-6.f, 9.f, 12.f), FRotator::ZeroRotator, FVector(6.f, 3.f, 6.f), Dark);
		AddAnimalPart(Root, SelvaShapes::SpherePath, HeadAt + FVector(-6.f, -9.f, 12.f), FRotator::ZeroRotator, FVector(6.f, 3.f, 6.f), Dark);
		break;
	default:
		break;
	}
}

void ASelvaAnimal::UpdateVisual(float DeltaSeconds)
{
	if (!VisualRoot)
	{
		return;
	}
	const FSelvaAnimalSpecies& Data = GetSpeciesData();
#if ENABLE_DRAW_DEBUG
	if (bDebugDraw)
	{
		const FString Text = HasAuthority()
			? FString::Printf(TEXT("%s : %s (%.0f PV)%s"), *GetDisplayName(), SelvaAnimals::GetStateName(State), Health, HerdId ? *FString::Printf(TEXT(" #%d"), HerdId) : TEXT(""))
			: FString::Printf(TEXT("%s : %s"), *GetDisplayName(), SelvaAnimals::GetStateName(State));
		const FColor Color = IsAggressiveNow() ? FColor::Red : (State == ESelvaAnimalState::Flee ? FColor::Yellow : FColor::White);
		DrawDebugString(GetWorld(), GetActorLocation() + FVector(0.f, 0.f, Data.CapsuleHalfHeight + 50.f), Text, nullptr, Color, -1.f, true, 1.f);
	}
#endif
	if (bHasModel)
	{
		// 13 déc. : plus de coupure à 90 m (les animaux lointains glissaient figés) ; on saute seulement ceux
		// qui ne sont pas à l'écran.
		USkeletalMeshComponent* Skin = GetMesh();
		if (IsDead() || !Skin || Skin->WasRecentlyRendered(0.5f))
		{
			UpdateModelAnimation(IsDead() ? 0.f : GetVelocity().Size2D(), DeltaSeconds);
		}
		if (!Skin)
		{
			return;
		}
		// Modèles sans animation de mort (Tripo) : basculent sur le flanc autour du centre du corps.
		const bool bRoll = IsDead() && !bModelHasDeath;
		if (bSkinned && !bSkinVisualDone)
		{
			// Dépecé : il reste une carcasse aplatie et sombre quelques minutes (13 déc. : elle disparaissait aussitôt).
			bSkinVisualDone = true;
			ModelBase.SetScale3D(ModelBase.GetScale3D() * FVector(1.f, 1.f, 0.55f));
			bFlinchApplied = true;
			TArray<USkeletalMeshComponent*> Skins;
			GetComponents(Skins);
			for (USkeletalMeshComponent* Part : Skins)
			{
				if (Part != Skin)
				{
					Part->SetVisibility(false); // poils
				}
			}
			for (int32 Slot = 0; Slot < Skin->GetNumMaterials(); ++Slot)
			{
				if (UMaterialInstanceDynamic* Mat = Skin->CreateDynamicMaterialInstance(Slot))
				{
					for (const TCHAR* Param : { TEXT("Tint"), TEXT("BaseColorFactor"), TEXT("Color") })
					{
						Mat->SetVectorParameterValue(Param, FLinearColor(0.32f, 0.07f, 0.05f));
					}
				}
			}
		}
		const float WantTilt = bRoll ? 82.f : 0.f;
		FlinchTime = FMath::Max(0.f, FlinchTime - DeltaSeconds);
		if (!FMath::IsNearlyEqual(DeathTilt, WantTilt) || FlinchTime > 0.f || bFlinchApplied)
		{
			DeathTilt = FMath::FInterpTo(DeathTilt, WantTilt, DeltaSeconds, 3.f);
			const float Alpha = DeathTilt / 82.f;
			const FVector PivotStand(0.f, 0.f, -Data.CapsuleHalfHeight + Data.LegLength + Data.BodySize.Z * 0.5f);
			const FVector PivotLie(0.f, 0.f, -Data.CapsuleHalfHeight + Data.BodySize.Y * 0.5f);
			const FVector Pivot = FMath::Lerp(PivotStand, PivotLie, Alpha);
			// Sursaut : le corps recule et se tasse d'un coup, puis revient (0,35 s).
			const float Flinch = FlinchTime > 0.f ? FMath::Sin(FlinchTime / 0.35f * PI) : 0.f;
			const FQuat Turn = FQuat(FVector::ForwardVector, FMath::DegreesToRadians(DeathTilt * FlinchSide + Flinch * 6.f * FlinchSide))
				* FQuat(FVector::RightVector, FMath::DegreesToRadians(-Flinch * 7.f));
			const FVector Offset = Turn.RotateVector(ModelBase.GetLocation() - PivotStand) + FVector(-Flinch * 8.f, 0.f, -Flinch * 4.f);
			Skin->SetRelativeTransform(FTransform(Turn * ModelBase.GetRotation(), Pivot + Offset, ModelBase.GetScale3D()));
			bFlinchApplied = FlinchTime > 0.f;
		}
		return;
	}
	// Mort : bascule sur le flanc et se pose au sol.
	const float WantTilt = IsDead() ? 85.f : 0.f;
	if (!FMath::IsNearlyEqual(DeathTilt, WantTilt))
	{
		DeathTilt = FMath::FInterpTo(DeathTilt, WantTilt, DeltaSeconds, 4.f);
		const float Alpha = DeathTilt / 85.f;
		const float StandZ = -Data.CapsuleHalfHeight + Data.LegLength + Data.BodySize.Z * 0.5f;
		const float LieZ = -Data.CapsuleHalfHeight + Data.BodySize.Y * 0.5f;
		VisualRoot->SetRelativeLocationAndRotation(FVector(0.f, 0.f, FMath::Lerp(StandZ, LieZ, Alpha)), FRotator(0.f, 0.f, DeathTilt));
	}
	// Loin de la caméra locale : pas d'animation des pattes.
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController(); PC && PC->PlayerCameraManager
		&& FVector::DistSquared(PC->PlayerCameraManager->GetCameraLocation(), GetActorLocation()) > FMath::Square(9000.f))
	{
		return;
	}
	// Pattes : balancement selon la vitesse, diagonales opposées.
	const float Speed = IsDead() ? 0.f : GetVelocity().Size();
	WalkPhase = FMath::Fmod(WalkPhase + DeltaSeconds * (4.f + Speed * 0.025f), 2.f * PI);
	const float Swing = FMath::Min(Speed / 250.f, 1.f) * 28.f;
	for (int32 i = 0; i < Legs.Num(); ++i)
	{
		if (Legs[i] && Species != ESelvaAnimalSpecies::Caiman)
		{
			const float Sign = (i == 0 || i == 3) ? 1.f : -1.f;
			Legs[i]->SetRelativeRotation(FRotator(Sign * Swing * FMath::Sin(WalkPhase), 0.f, 0.f));
		}
	}
	// Serpent : ondulation (plus forte en mouvement), tête relevée quand il est prêt à mordre.
	for (int32 i = 0; i < Segments.Num(); ++i)
	{
		if (Segments[i])
		{
			const FVector Base = Segments[i]->GetRelativeLocation();
			const float Wave = (IsDead() ? 0.f : (Speed > 10.f ? 14.f : 6.f)) * FMath::Sin(WalkPhase * 1.5f + i * 0.9f);
			Segments[i]->SetRelativeLocation(FVector(Base.X, Wave, Base.Z));
		}
	}
	if (HeadPart && !IsDead())
	{
		if (Species == ESelvaAnimalSpecies::Snake)
		{
			const bool bCoiled = State == ESelvaAnimalState::Ambush || State == ESelvaAnimalState::Attack;
			HeadPart->SetRelativeLocation(HeadBase + FVector(0.f, 0.f, bCoiled ? 14.f : 0.f));
		}
		else if (Data.LegLength > 0.f)
		{
			// Tête basse en broutant, haute en alerte ou en fuite.
			const bool bGrazing = Speed < 20.f && State == ESelvaAnimalState::Wander;
			const float Graze = bGrazing ? 0.5f + 0.5f * FMath::Sin(GetWorld()->GetTimeSeconds() * 0.7f + WalkPhase) : 0.f;
			HeadPart->SetRelativeLocation(HeadBase + FVector(4.f, 0.f, -0.45f * Data.BodySize.Z) * Graze);
		}
	}
}

// ---------------------------------------------------------------------------------------
// Commandes de test
// ---------------------------------------------------------------------------------------

bool ASelvaAnimal::ServerDebugCommand(APawn* Pawn, const TArray<FString>& Parts)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	if (!Pawn || Parts.IsEmpty())
	{
		return false;
	}
	UWorld* World = Pawn->GetWorld();
	if (Parts[0] == TEXT("faune") || Parts[0] == TEXT("faunetest"))
	{
		USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(World);
		return Wildlife && Wildlife->HandleDebugCommand(Pawn, Parts);
	}
	auto GroundAhead = [Pawn, World](float Distance, float SideOffset = 0.f)
	{
		const FRotator Yaw(0.f, Pawn->GetControlRotation().Yaw, 0.f);
		FVector Spot = Pawn->GetActorLocation() + Yaw.Vector() * Distance + FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y) * SideOffset;
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaAnimalTest), false, Pawn);
		if (World->LineTraceSingleByChannel(Hit, Spot + FVector(0.f, 0.f, 500.f), Spot - FVector(0.f, 0.f, 2000.f), ECC_WorldStatic, Params))
		{
			Spot = Hit.ImpactPoint;
		}
		return Spot;
	};

	if (Parts[0] == TEXT("animal"))
	{
		ESelvaAnimalSpecies Species = ESelvaAnimalSpecies::Capybara;
		if (Parts.Num() > 1 && !SelvaAnimals::ParseSpecies(Parts[1], Species))
		{
			UE_LOG(LogSelva, Log, TEXT("[Test] espèce inconnue : %s (Capybara, Peccary, Deer, Tapir, Caiman, Jaguar, Monkey, Snake)"), *Parts[1]);
			return true;
		}
		// « animal <espèce> [cm] [calm] [PV] » : calm = ne bouge pas tant qu'il n'est pas blessé.
		const float Distance = Parts.Num() > 2 ? FCString::Atof(*Parts[2]) : 1200.f;
		GSelvaSpawnOnGround = Parts.Contains(TEXT("sol"));
		ASelvaAnimal* Animal = SpawnAnimal(World, Species, GroundAhead(Distance), Pawn->GetControlRotation().Yaw + 180.f);
		GSelvaSpawnOnGround = false;
		if (Animal && Parts.Num() > 3 && Parts[3] == TEXT("calm"))
		{
			Animal->bTestCalm = true;
		}
		if (Animal && Parts.Num() > 4 && Parts[4] != TEXT("sol") && FCString::Atof(*Parts[4]) > 0.f)
		{
			Animal->Health = FMath::Max(1.f, FCString::Atof(*Parts[4]));
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] animal posé : %s (%.0f PV%s)"), Animal ? *Animal->GetDisplayName() : TEXT("échec"),
			Animal ? Animal->Health : 0.f, Animal && Animal->bTestCalm ? TEXT(", calme") : TEXT(""));
		return true;
	}
	if (Parts[0] == TEXT("animalanim") && Parts.Num() > 1)
	{
		// Captures : « animalanim <nom> » fait jouer en boucle /Game/Animaux/Singe/SK_Singe_Anim_<nom> (ou un chemin
		// complet) à l'animal le plus proche ; « animalanim off » rend la main.
		ASelvaAnimal* Best = nullptr;
		float BestDist = TNumericLimits<float>::Max();
		for (TActorIterator<ASelvaAnimal> It(World); It; ++It)
		{
			const float D = FVector::DistSquared(It->GetActorLocation(), Pawn->GetActorLocation());
			if (D < BestDist && !It->IsDead())
			{
				BestDist = D;
				Best = *It;
			}
		}
		if (Best)
		{
			const FString Path = Parts[1].StartsWith(TEXT("/")) ? Parts[1]
				: FString::Printf(TEXT("/Game/Animaux/Singe/SK_Singe_Anim_%s.SK_Singe_Anim_%s"), *Parts[1], *Parts[1]);
			Best->ForcedAnim = Parts[1] == TEXT("off") ? nullptr : LoadAnimalAnim(*Path);
			Best->CurrentAnim = nullptr;
			UE_LOG(LogSelva, Log, TEXT("[Test] animalanim %s : %s (%.2f s)"), *Parts[1], *GetNameSafe(Best->ForcedAnim),
				Best->ForcedAnim ? Best->ForcedAnim->GetPlayLength() : 0.f);
		}
		return true;
	}
	if (Parts[0] == TEXT("lookanimal"))
	{
		// Vise l'animal le plus proche (captures en gros plan).
		ASelvaAnimal* Best = nullptr;
		float BestDist = TNumericLimits<float>::Max();
		for (TActorIterator<ASelvaAnimal> It(World); It; ++It)
		{
			const float D = FVector::DistSquared(It->GetActorLocation(), Pawn->GetActorLocation());
			if (D < BestDist)
			{
				BestDist = D;
				Best = *It;
			}
		}
		if (Best && Pawn->GetController())
		{
			FVector Eye; FRotator Unused;
			Pawn->GetActorEyesViewPoint(Eye, Unused);
			Pawn->GetController()->SetControlRotation((Best->GetActorLocation() - Eye).Rotation());
		}
		return true;
	}
	if (Parts[0] == TEXT("hitanimal") || Parts[0] == TEXT("skinanimal"))
	{
		// Captures : « hitanimal [dégâts] » frappe l'animal vivant le plus proche ; « skinanimal » dépèce la carcasse la plus proche.
		const bool bSkin = Parts[0] == TEXT("skinanimal");
		ASelvaAnimal* Best = nullptr;
		float BestDist = TNumericLimits<float>::Max();
		for (TActorIterator<ASelvaAnimal> It(World); It; ++It)
		{
			const float D = FVector::DistSquared(It->GetActorLocation(), Pawn->GetActorLocation());
			if (D < BestDist && (bSkin ? It->IsDead() && !It->IsSkinned() : !It->IsDead()))
			{
				BestDist = D;
				Best = *It;
			}
		}
		if (Best && bSkin)
		{
			bool bOk = false;
			const bool bHadKnife = Pawn->FindComponentByClass<USelvaInventoryComponent>() && HasSkinningTool(Pawn->FindComponentByClass<USelvaInventoryComponent>());
			if (!bHadKnife && Pawn->FindComponentByClass<USelvaInventoryComponent>())
			{
				Pawn->FindComponentByClass<USelvaInventoryComponent>()->AddItem(SelvaItems::Ids::Knife, 1);
			}
			Best->SetActorLocation(Pawn->GetActorLocation() + (Best->GetActorLocation() - Pawn->GetActorLocation()).GetClampedToMaxSize(300.f));
			UE_LOG(LogSelva, Log, TEXT("[Test] %s"), *Best->ServerSkin(Pawn, bOk));
		}
		else if (Best)
		{
			const FVector Dir = (Best->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal();
			FHitResult HitResult(Best, nullptr, Best->GetActorLocation(), -Dir);
			UGameplayStatics::ApplyPointDamage(Best, Parts.Num() > 1 ? FCString::Atof(*Parts[1]) : 10.f, Dir, HitResult, Pawn->GetController(), Pawn, UDamageType::StaticClass());
		}
		return true;
	}
	if (Parts[0] == TEXT("animals"))
	{
		int32 Count = 0;
		for (TActorIterator<ASelvaAnimal> It(World); It; ++It)
		{
			++Count;
			UE_LOG(LogSelva, Log, TEXT("[Test] %s %s : %s, %.0f PV, à %.0f m"), *It->GetDisplayName(), *It->GetName(), SelvaAnimals::GetStateName(It->GetState()),
				It->GetHealth(), FVector::Dist(It->GetActorLocation(), Pawn->GetActorLocation()) / 100.f);
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] %d animaux"), Count);
		return true;
	}
	if (Parts[0] != TEXT("animaltest"))
	{
		return false;
	}

	int32 Passed = 0, Failed = 0;
	auto Check = [&Passed, &Failed](bool bOk, const FString& What)
	{
		(bOk ? Passed : Failed)++;
		UE_LOG(LogSelva, Log, TEXT("[Test] %s %s"), bOk ? TEXT("OK    ") : TEXT("ÉCHEC "), *What);
	};
	USelvaInventoryComponent* Inventory = Pawn->FindComponentByClass<USelvaInventoryComponent>();
	USelvaSurvivalComponent* Survival = Pawn->FindComponentByClass<USelvaSurvivalComponent>();
	TArray<ASelvaAnimal*> Spawned;
	auto Spawn = [&](ESelvaAnimalSpecies Species, float Distance, float Side = 0.f)
	{
		ASelvaAnimal* Animal = SpawnAnimal(World, Species, GroundAhead(Distance, Side), 0.f);
		if (Animal)
		{
			Spawned.Add(Animal);
		}
		return Animal;
	};
	auto Hit = [Pawn](ASelvaAnimal* Animal, float Damage)
	{
		const FVector Dir = (Animal->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal();
		FHitResult HitResult(Animal, nullptr, Animal->GetActorLocation(), -Dir);
		UGameplayStatics::ApplyPointDamage(Animal, Damage, Dir, HitResult, Pawn->GetController(), Pawn, UDamageType::StaticClass());
	};
	if (USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(World))
	{
		Wildlife->InvalidateSurvivors();
	}

	// 1. Espèces.
	for (const ESelvaAnimalSpecies Species : { ESelvaAnimalSpecies::Capybara, ESelvaAnimalSpecies::Peccary, ESelvaAnimalSpecies::Deer })
	{
		const FSelvaAnimalSpecies& Data = SelvaAnimals::GetSpecies(Species);
		Check(Data.MaxHealth > 0.f && Data.RunSpeed > Data.WalkSpeed && Data.Meat > 0 && Data.Hides > 0, FString::Printf(TEXT("espèce %s"), Data.Name));
	}

	// 2. Fuite : un capybara à 4 m fuit, un daguet à 30 m ne bouge pas (assez loin).
	ASelvaAnimal* Capy = Spawn(ESelvaAnimalSpecies::Capybara, 400.f);
	ASelvaAnimal* Deer = Spawn(ESelvaAnimalSpecies::Deer, 3000.f);
	Check(Capy && Deer, TEXT("animaux posés"));
	if (!Capy || !Deer)
	{
		UE_LOG(LogSelva, Log, TEXT("[Test] animaltest terminé : %d OK, %d échec(s)"), Passed, Failed);
		return true;
	}
	Capy->ServerThinkNow();
	Deer->ServerThinkNow();
	Check(Capy->GetState() == ESelvaAnimalState::Flee && Capy->GetThreat() == Pawn, TEXT("capybara à 4 m : fuit le joueur"));
	Check(Deer->GetState() == ESelvaAnimalState::Wander, TEXT("daguet à 30 m : ne fuit pas encore"));
	Check(ASelvaArrow::IsCombatTarget(Capy, Pawn, false), TEXT("animal vivant : cible des armes"));

	// 3. Blessé puis abattu.
	Hit(Capy, 30.f);
	Check(FMath::IsNearlyEqual(Capy->GetHealth(), 30.f) && Capy->GetState() == ESelvaAnimalState::Flee, TEXT("capybara blessé : 30 PV, fuit"));
	Hit(Capy, 40.f);
	Check(Capy->IsDead() && !ASelvaArrow::IsCombatTarget(Capy, Pawn, false), TEXT("capybara abattu, n'est plus une cible"));

	// 4. Dépeçage : viande crue, os, peau ; une seule fois ; couteau requis.
	if (Inventory)
	{
		const FSelvaAnimalSpecies& Data = Capy->GetSpeciesData();
		const int32 Meat = Inventory->CountOf(SelvaItems::Ids::RawMeat), Bones = Inventory->CountOf(SelvaItems::Ids::Bone), Hides = Inventory->CountOf(SelvaItems::Ids::Hide);
		bool bOk = false;
		Capy->SetActorLocation(Pawn->GetActorLocation() + Pawn->GetActorForwardVector() * 200.f);
		const FString Message = Capy->ServerSkin(Pawn, bOk);
		Check(bOk && Inventory->CountOf(SelvaItems::Ids::RawMeat) == Meat + Data.Meat && Inventory->CountOf(SelvaItems::Ids::Bone) == Bones + Data.Bones
			&& Inventory->CountOf(SelvaItems::Ids::Hide) == Hides + Data.Hides, FString::Printf(TEXT("dépeçage : %s"), *Message));
		Capy->ServerSkin(Pawn, bOk);
		Check(!bOk, TEXT("une carcasse ne se dépèce qu'une fois"));
		ASelvaAnimal* Other = Spawn(ESelvaAnimalSpecies::Deer, 200.f, 150.f);
		if (Other)
		{
			Hit(Other, 1000.f);
			// Sans aucun outil tranchant : refusé ; avec la hache seule : dépecé.
			const FName Tools[] = { SelvaItems::Ids::Knife, SelvaItems::Ids::Axe, SelvaItems::Ids::StoneAxe };
			int32 Had[3];
			for (int32 i = 0; i < 3; ++i)
			{
				Had[i] = Inventory->CountOf(Tools[i]);
				if (Had[i] > 0)
				{
					Inventory->RemoveItem(Tools[i], Had[i]);
				}
			}
			Other->ServerSkin(Pawn, bOk);
			Check(!bOk && !HasSkinningTool(Inventory), TEXT("sans couteau ni hache : pas de dépeçage"));
			Inventory->AddItem(SelvaItems::Ids::Axe, 1);
			Other->ServerSkin(Pawn, bOk);
			Check(bOk, TEXT("avec la hache : dépecé"));
			Inventory->RemoveItem(SelvaItems::Ids::Axe, 1);
			for (int32 i = 0; i < 3; ++i)
			{
				if (Had[i] > 0)
				{
					Inventory->AddItem(Tools[i], Had[i]);
				}
			}
			Check(Inventory->CountOf(SelvaItems::Ids::Knife) == Had[0], TEXT("couteau rendu après le test"));
		}
	}

	// 5. Pécaris : blesser l'un fait charger toute la harde.
	ASelvaAnimal* P1 = Spawn(ESelvaAnimalSpecies::Peccary, 1500.f, 0.f);
	ASelvaAnimal* P2 = Spawn(ESelvaAnimalSpecies::Peccary, 1500.f, 200.f);
	ASelvaAnimal* P3 = Spawn(ESelvaAnimalSpecies::Peccary, 1500.f, -200.f);
	if (P1 && P2 && P3)
	{
		P1->ServerThinkNow();
		Check(P1->GetState() == ESelvaAnimalState::Wander, TEXT("pécari à 15 m : tranquille"));
		Hit(P1, 10.f);
		Check(P1->GetState() == ESelvaAnimalState::Attack && P2->GetState() == ESelvaAnimalState::Attack && P3->GetState() == ESelvaAnimalState::Attack
			&& P2->GetThreat() == Pawn, TEXT("pécari blessé : toute la harde charge le joueur"));
		// Morsure : un pécari collé au joueur mord.
		const float HealthBefore = Survival ? Survival->GetHealth() : 0.f;
		P2->SetActorLocation(Pawn->GetActorLocation() + Pawn->GetActorForwardVector() * 90.f);
		P2->ServerThinkNow();
		Check(Survival && Survival->GetHealth() < HealthBefore, FString::Printf(TEXT("morsure : vie %.0f -> %.0f"), HealthBefore, Survival ? Survival->GetHealth() : 0.f));
		for (ASelvaAnimal* P : { P1, P2, P3 })
		{
			Hit(P, 1000.f);
		}
		Check(P1->IsDead() && P2->IsDead() && P3->IsDead(), TEXT("harde abattue"));
		if (Survival)
		{
			Survival->Heal(100.f);
		}
	}
	// 6. Un pécari approché de trop près charge sans avoir été blessé.
	ASelvaAnimal* P4 = Spawn(ESelvaAnimalSpecies::Peccary, 300.f);
	if (P4)
	{
		P4->ServerThinkNow();
		Check(P4->GetState() == ESelvaAnimalState::Attack, TEXT("pécari à 3 m : charge"));
	}

	for (ASelvaAnimal* Animal : Spawned)
	{
		if (IsValid(Animal))
		{
			Animal->Destroy();
		}
	}
	UE_LOG(LogSelva, Log, TEXT("[Test] animaltest terminé : %d OK, %d échec(s)"), Passed, Failed);
	return true;
#endif
}

bool ASelvaAnimal::LocalDebugCommand(APawn* Pawn, const TArray<FString>& Parts)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	if (!Pawn || Parts.IsEmpty())
	{
		return false;
	}
	if (Parts[0] == TEXT("faunedebug"))
	{
		// État affiché au-dessus des animaux, sur cette machine.
		bDebugDraw = Parts.Num() > 1 ? Parts[1] != TEXT("0") : !bDebugDraw;
		UE_LOG(LogSelva, Log, TEXT("[Test] affichage de l'état des animaux : %s"), bDebugDraw ? TEXT("oui") : TEXT("non"));
		return true;
	}
	if (Parts[0] == TEXT("faunenet"))
	{
		// Test réseau (invité) : ce que cette machine voit des animaux répliqués ; dépeçage par le serveur.
		static int32 MeatBefore = -1;
		static TWeakObjectPtr<ASelvaAnimal> SkinnedTarget;
		UWorld* World = Pawn->GetWorld();
		const FString Step = Parts.Num() > 1 ? Parts[1] : FString(TEXT("check"));
		USelvaInventoryComponent* Inventory = Pawn->FindComponentByClass<USelvaInventoryComponent>();
		if (Step == TEXT("check"))
		{
			int32 Count = 0, Simulated = 0;
			for (TActorIterator<ASelvaAnimal> It(World); It; ++It)
			{
				++Count;
				Simulated += It->GetLocalRole() == ROLE_SimulatedProxy ? 1 : 0;
				UE_LOG(LogSelva, Log, TEXT("[FauneNet] invite animal %d %d %.0f %.0f %.0f mort %d"), static_cast<int32>(It->GetSpecies()), static_cast<int32>(It->GetState()),
					It->GetActorLocation().X, It->GetActorLocation().Y, It->GetActorLocation().Z, It->IsDead() ? 1 : 0);
			}
			int32 Groups = 0;
			for (TActorIterator<ASelvaFlock> It(World); It; ++It)
			{
				++Groups;
				const FVector M = It->GetMemberLocation(0, 1000.0);
				UE_LOG(LogSelva, Log, TEXT("[FauneNet] invite groupe %d vivants %d membre0 %.0f %.0f %.0f instances %d"), static_cast<int32>(It->GetKind()), It->GetNumAlive(), M.X, M.Y, M.Z,
					It->FindComponentByClass<UInstancedStaticMeshComponent>() ? It->FindComponentByClass<UInstancedStaticMeshComponent>()->GetInstanceCount() : -1);
			}
			const AGameStateBase* GameState = World->GetGameState();
			UE_LOG(LogSelva, Log, TEXT("[FauneNet] invite voit %d animaux (%d simulés par le serveur), %d groupes, temps serveur %.1f (local %.1f)"), Count, Simulated, Groups,
				GameState ? GameState->GetServerWorldTimeSeconds() : -1.0, World->GetTimeSeconds());
			return true;
		}
		if (Step == TEXT("skin"))
		{
			ASelvaAnimal* Best = nullptr;
			for (TActorIterator<ASelvaAnimal> It(World); It; ++It)
			{
				if (It->IsDead() && !It->IsSkinned() && (!Best || FVector::Dist(It->GetActorLocation(), Pawn->GetActorLocation()) < FVector::Dist(Best->GetActorLocation(), Pawn->GetActorLocation())))
				{
					Best = *It;
				}
			}
			MeatBefore = Inventory ? Inventory->CountOf(SelvaItems::Ids::RawMeat) : -1;
			SkinnedTarget = Best;
			USelvaCombatComponent* Combat = Pawn->FindComponentByClass<USelvaCombatComponent>();
			if (Best && Combat)
			{
				Combat->BeginSkinHold(Best);
			}
			UE_LOG(LogSelva, Log, TEXT("[FauneNet] invite : dépeçage de %s à %.1f m (viande avant : %d)"), Best ? *Best->GetDisplayName() : TEXT("rien"),
				Best ? FVector::Dist(Best->GetActorLocation(), Pawn->GetActorLocation()) / 100.f : 0.f, MeatBefore);
			return true;
		}
		if (Step == TEXT("loot"))
		{
			const int32 MeatNow = Inventory ? Inventory->CountOf(SelvaItems::Ids::RawMeat) : -1;
			const bool bGone = !SkinnedTarget.IsValid() || SkinnedTarget->IsSkinned();
			UE_LOG(LogSelva, Log, TEXT("[FauneNet] invite : viande %d -> %d, carcasse dépecée ou retirée %s"), MeatBefore, MeatNow, bGone ? TEXT("oui") : TEXT("non"));
			UE_LOG(LogSelva, Log, TEXT("[Test] %s dépeçage par l'invité via le serveur (viande %d -> %d)"), MeatNow > MeatBefore && bGone ? TEXT("OK    ") : TEXT("ÉCHEC "), MeatBefore, MeatNow);
			return true;
		}
		return true;
	}
	if (Parts[0] == TEXT("avance") && Parts.Num() >= 3)
	{
		// Captures : « avance 40 225 » pose le joueur 40 m plus loin, cap 225°, debout sur le sol (comme s'il y avait
		// marché), et garde son regard dans ce cap.
		const float Yaw = FCString::Atof(*Parts[2]);
		const FVector Flat = FRotator(0.f, Yaw, 0.f).Vector();
		const FVector To = Pawn->GetActorLocation() + Flat * FCString::Atof(*Parts[1]) * 100.f;
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaAvance), false, Pawn);
		if (Pawn->GetWorld()->LineTraceSingleByChannel(Hit, To + FVector(0.f, 0.f, 5000.f), To - FVector(0.f, 0.f, 8000.f), ECC_WorldStatic, Params))
		{
			Pawn->TeleportTo(Hit.ImpactPoint + FVector(0.f, 0.f, 100.f), FRotator(0.f, Yaw, 0.f));
			if (Pawn->GetController())
			{
				Pawn->GetController()->SetControlRotation(FRotator(-3.f, Yaw, 0.f));
			}
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] avance : joueur en %s"), *Pawn->GetActorLocation().ToCompactString());
		return true;
	}
	if (Parts[0] == TEXT("rejoindre") && Parts.Num() >= 3)
	{
		// Captures : « rejoindre Peccary 20 » pose le joueur à 20 m de la bête de cette espèce la plus proche, sur la
		// ligne qui l'en séparait (comme s'il avait marché vers elle), le regard sur elle.
		ASelvaAnimal* Best = nullptr;
		float BestDistance = TNumericLimits<float>::Max();
		for (TActorIterator<ASelvaAnimal> It(Pawn->GetWorld()); It; ++It)
		{
			const FString Name = StaticEnum<ESelvaAnimalSpecies>()->GetNameStringByValue(static_cast<int64>(It->GetSpecies()));
			const float Distance = FVector::Dist(It->GetActorLocation(), Pawn->GetActorLocation());
			const bool bTreeOnly = Parts.Num() > 3 && Parts[3] == TEXT("arbre");
			if (!It->IsDead() && Name == Parts[1] && Distance < BestDistance && (!bTreeOnly || It->ArborMode == 0))
			{
				Best = *It;
				BestDistance = Distance;
			}
		}
		if (Best)
		{
			const FVector Away = FVector(Pawn->GetActorLocation() - Best->GetActorLocation()).GetSafeNormal2D();
			const FVector To = Best->GetActorLocation() + Away * FCString::Atof(*Parts[2]) * 100.f;
			FHitResult Hit;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaRejoindre), false, Pawn);
			Params.AddIgnoredActor(Best);
			if (Pawn->GetWorld()->LineTraceSingleByChannel(Hit, To + FVector(0.f, 0.f, 5000.f), To - FVector(0.f, 0.f, 8000.f), ECC_WorldStatic, Params))
			{
				const FVector Feet = Hit.ImpactPoint + FVector(0.f, 0.f, 100.f);
				const FRotator Look = (Best->GetActorLocation() - (Feet + FVector(0.f, 0.f, 60.f))).Rotation();
				Pawn->TeleportTo(Feet, FRotator(0.f, Look.Yaw, 0.f));
				if (Pawn->GetController())
				{
					Pawn->GetController()->SetControlRotation(FRotator(Look.Pitch, Look.Yaw, 0.f));
				}
			}
			UE_LOG(LogSelva, Log, TEXT("[Test] rejoindre : %s était à %.1f m, joueur posé à %s m"), *Parts[1], BestDistance / 100.f, *Parts[2]);
		}
		return true;
	}
	if (Parts[0] == TEXT("aimanimal") && Parts.Num() > 1 && Parts[1] == TEXT("birds"))
	{
		// Tourne la vue vers le vol d'oiseaux le plus proche (leur centre, posés ou en vol).
		FVector Best = FVector::ZeroVector;
		float BestDistance = TNumericLimits<float>::Max();
		for (TActorIterator<ASelvaFlock> It(Pawn->GetWorld()); It; ++It)
		{
			FVector Birds;
			if (It->GetBirdsCenter(Birds) && FVector::Dist(Birds, Pawn->GetActorLocation()) < BestDistance)
			{
				BestDistance = FVector::Dist(Birds, Pawn->GetActorLocation());
				Best = Birds;
			}
		}
		if (BestDistance < TNumericLimits<float>::Max() && Pawn->GetController())
		{
			FVector Eye;
			FRotator Unused;
			Pawn->GetActorEyesViewPoint(Eye, Unused);
			Pawn->GetController()->SetControlRotation((Best - Eye).Rotation());
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] aimanimal : oiseaux à %.1f m"), BestDistance < TNumericLimits<float>::Max() ? BestDistance / 100.f : 0.f);
		return true;
	}
	if (Parts[0] == TEXT("aimanimal"))
	{
		// Tourne la vue vers le centre de l'animal le plus proche (de l'espèce donnée), tel que vu ici.
		ESelvaAnimalSpecies Species = ESelvaAnimalSpecies::Capybara;
		const bool bFilter = Parts.Num() > 1 && SelvaAnimals::ParseSpecies(Parts[1], Species);
		const ASelvaAnimal* Best = nullptr;
		float BestDistance = TNumericLimits<float>::Max();
		for (TActorIterator<ASelvaAnimal> It(Pawn->GetWorld()); It; ++It)
		{
			const float Distance = FVector::Dist(It->GetActorLocation(), Pawn->GetActorLocation());
			if ((!bFilter || It->GetSpecies() == Species) && !It->IsSkinned() && Distance < BestDistance)
			{
				BestDistance = Distance;
				Best = *It;
			}
		}
		if (Best && Pawn->GetController())
		{
			FVector Eye;
			FRotator Unused;
			Pawn->GetActorEyesViewPoint(Eye, Unused);
			const FVector Target = Best->VisualRoot ? Best->VisualRoot->GetComponentLocation() : Best->GetActorLocation();
			Pawn->GetController()->SetControlRotation((Target - Eye).Rotation());
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] aimanimal : %s à %.1f m"), Best ? *Best->GetDisplayName() : TEXT("aucun"), Best ? BestDistance / 100.f : 0.f);
		return true;
	}
	if (Parts[0] == TEXT("animalcam"))
	{
		// Captures : « animalcam [espèce|birds|any] [distance cm] [hauteur cm] [angle] » pose une caméra fixe près
		// de la cible et la regarde ; « animalcam off » revient à la vue du joueur.
		APlayerController* PC = Cast<APlayerController>(Pawn->GetController());
		if (!PC)
		{
			return true;
		}
		if (Parts.Num() > 1 && Parts[1] == TEXT("off"))
		{
			GSelvaCamFollow = nullptr;
			PC->SetViewTarget(Pawn);
			return true;
		}
		FVector Target = FVector::ZeroVector;
		bool bFound = false;
		float BestDistance = TNumericLimits<float>::Max();
		ASelvaAnimal* FollowTarget = nullptr;
		if (Parts.Num() > 1 && Parts[1] == TEXT("birds"))
		{
			for (TActorIterator<ASelvaFlock> It(Pawn->GetWorld()); It; ++It)
			{
				FVector Birds;
				const float Distance = FVector::Dist(It->GetActorLocation(), Pawn->GetActorLocation());
				if (Distance < BestDistance && It->GetBirdsCenter(Birds))
				{
					BestDistance = Distance;
					Target = Birds;
					bFound = true;
					UE_LOG(LogSelva, Log, TEXT("[Test] animalcam : oiseaux à %s (groupe à %s)"), *Birds.ToString(), *It->GetActorLocation().ToString());
				}
			}
		}
		else
		{
			ESelvaAnimalSpecies Species = ESelvaAnimalSpecies::Capybara;
			const bool bFilter = Parts.Num() > 1 && SelvaAnimals::ParseSpecies(Parts[1], Species);
			// « grimpe » : un singe qui monte, descend ou est au sol passe avant ceux restés dans leur arbre.
			const bool bPreferClimb = Parts.Contains(TEXT("grimpe"));
			// « vers:X:Y » : le plus proche de ce point de la carte (au lieu du joueur), pour viser un animal précis.
			FVector From = Pawn->GetActorLocation();
			bool bFrom2D = false;
			for (const FString& Part : Parts)
			{
				TArray<FString> XY;
				if (Part.StartsWith(TEXT("vers:")) && Part.ParseIntoArray(XY, TEXT(":")) == 3)
				{
					From = FVector(FCString::Atof(*XY[1]), FCString::Atof(*XY[2]), 0.f);
					bFrom2D = true;
				}
			}
			for (TActorIterator<ASelvaAnimal> It(Pawn->GetWorld()); It; ++It)
			{
				const float Distance = (bFrom2D ? FVector::Dist2D(It->GetActorLocation(), From) : FVector::Dist(It->GetActorLocation(), From)) + (bPreferClimb && It->GetArborMode() == 0 ? 100000.f : 0.f);
				if ((!bFilter || It->GetSpecies() == Species) && Distance < BestDistance)
				{
					BestDistance = Distance;
					FollowTarget = *It;
					Target = It->VisualRoot ? It->VisualRoot->GetComponentLocation() : It->GetActorLocation();
					bFound = true;
				}
			}
		}
		if (!bFound)
		{
			UE_LOG(LogSelva, Log, TEXT("[Test] animalcam : rien à regarder"));
			return true;
		}
		const float Dist = Parts.Num() > 2 ? FCString::Atof(*Parts[2]) : 350.f;
		const float Height = Parts.Num() > 3 ? FCString::Atof(*Parts[3]) : 120.f;
		const float Angle = Parts.Num() > 4 ? FCString::Atof(*Parts[4]) : 35.f;
		FVector Back = Pawn->GetActorLocation() - Target;
		Back.Z = 0.f;
		Back = FRotator(0.f, Angle, 0.f).RotateVector(Back.GetSafeNormal());
		UWorld* CamWorld = Pawn->GetWorld();
		FCollisionQueryParams CamParams(SCENE_QUERY_STAT(SelvaAnimalCam), false, Pawn);
		if (FollowTarget)
		{
			CamParams.AddIgnoredActor(FollowTarget);
		}
		const bool bFromGround = Parts.Contains(TEXT("sol"));
		auto PlaceAt = [&](const FVector& Dir, float D) -> FVector
		{
			FVector P = Target + Dir * D + FVector(0.f, 0.f, Height);
			if (bFromGround)
			{
				// Hauteur comptée depuis le sol sous la caméra (un joueur debout regarde le singe dans son arbre).
				FHitResult Floor;
				if (CamWorld->LineTraceSingleByChannel(Floor, FVector(P.X, P.Y, Target.Z + 3000.f), FVector(P.X, P.Y, Target.Z - 5000.f), ECC_WorldStatic, CamParams))
				{
					P.Z = Floor.ImpactPoint.Z + Height;
				}
			}
			return P;
		};
		FVector At = PlaceAt(Back, Dist);
		if (Parts.Contains(TEXT("libre")))
		{
			// Captures : la place la plus dégagée autour de la bête (12 directions, 3 distances). Les fougères et
			// feuillages n'ont pas de collision : on compte les plantes (sphères englobantes réduites) traversées par
			// les vues vers la bête, son pied et le milieu des deux ; un tronc ou un rocher touché élimine la place.
			bool bGround = false;
			FVector Foot = Target;
			{
				FHitResult Floor;
				if (CamWorld->LineTraceSingleByChannel(Floor, Target + FVector(0.f, 0.f, 50.f), Target - FVector(0.f, 0.f, 5000.f), ECC_WorldStatic, CamParams))
				{
					Foot = Floor.ImpactPoint + FVector(0.f, 0.f, 40.f);
					bGround = true;
				}
			}
			const FVector Aims[] = { Target, bGround ? (Target + Foot) * 0.5f : Target, Foot };
			const float Reach = Dist * 1.4f + 600.f;
			TArray<FSphere> Plants;
			for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
			{
				if (It->GetWorld() != CamWorld || !It->IsVisible() || !It->GetStaticMesh() || !It->Bounds.GetSphere().Intersects(FSphere(Target, Reach)))
				{
					continue;
				}
				const FBoxSphereBounds MeshBounds = It->GetStaticMesh()->GetBounds();
				for (const int32 Index : It->GetInstancesOverlappingSphere(Target, Reach, true))
				{
					FTransform T;
					if (!It->GetInstanceTransform(Index, T, true))
					{
						continue;
					}
					const float Radius = MeshBounds.SphereRadius * T.GetScale3D().GetAbsMax() * 0.6f;
					if (Radius > 30.f && Radius < 500.f)
					{
						Plants.Add(FSphere(T.TransformPosition(MeshBounds.Origin), Radius));
					}
				}
			}
			float BestScore = TNumericLimits<float>::Max();
			for (const float Scale : { 1.f, 0.7f, 1.4f })
			{
				for (int32 Step = 0; Step < 12; ++Step)
				{
					const FVector Dir = FRotator(0.f, Step * 30.f, 0.f).RotateVector(Back);
					const FVector P = PlaceAt(Dir, Dist * Scale);
					float Score = Step == 0 ? 0.f : 0.5f; // à égalité, la direction demandée
					for (const FVector& Aim : Aims)
					{
						FHitResult Block;
						if (CamWorld->LineTraceSingleByChannel(Block, P, Aim, ECC_Visibility, CamParams))
						{
							Score += 25.f;
						}
						const float Length = FVector::Dist(P, Aim);
						for (const FSphere& Plant : Plants)
						{
							const FVector Closest = FMath::ClosestPointOnSegment(Plant.Center, P, Aim);
							if (FVector::DistSquared(P, Plant.Center) < FMath::Square(Plant.W))
							{
								Score += 4.f; // la caméra est dans la plante : des feuilles plein l'image
							}
							else if (FVector::DistSquared(Closest, Plant.Center) < FMath::Square(Plant.W) && FVector::Dist(Closest, Aim) > 80.f)
							{
								Score += 1.f;
							}
						}
						Score += Length / 2000.f;
					}
					if (Score < BestScore)
					{
						BestScore = Score;
						At = P;
					}
				}
			}
			UE_LOG(LogSelva, Log, TEXT("[Test] animalcam libre : %d plantes autour, meilleure place %.1f m (gêne %.1f)"), Plants.Num(), FVector::Dist(At, Target) / 100.f, BestScore);
		}
		TWeakObjectPtr<ACameraActor>& Cam = GSelvaAnimalCam;
		if (!Cam.IsValid() || Cam->GetWorld() != Pawn->GetWorld())
		{
			Cam = Pawn->GetWorld()->SpawnActor<ACameraActor>(At, FRotator::ZeroRotator);
		}
		GSelvaCamFollow = Parts.Contains(TEXT("suivi")) ? FollowTarget : nullptr;
		if (Cam.IsValid())
		{
			Cam->SetActorLocationAndRotation(At, (Target - At).Rotation());
			PC->SetViewTarget(Cam.Get());
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] animalcam : cible à %.1f m du joueur"), BestDistance / 100.f);
		return true;
	}
	if (Parts[0] == TEXT("singes") && Parts.Num() > 1)
	{
		// Captures : « singes descendre » (tous ceux perchés descendent leur tronc), « singes approche » (le joueur se
		// place à 10 m du singe au sol le plus proche, face à lui).
		ASelvaAnimal* Nearest = nullptr;
		float Best = TNumericLimits<float>::Max();
		for (TActorIterator<ASelvaAnimal> It(Pawn->GetWorld()); It; ++It)
		{
			if (!It->IsArboreal() || It->IsDead())
			{
				continue;
			}
			if (Parts[1] == TEXT("descendre") && It->ArborMode == 0)
			{
				It->bTestCalm = false;
				It->BeginDescent();
			}
			const float D = FVector::DistSquared(It->GetActorLocation(), Pawn->GetActorLocation());
			if (It->ArborMode == 3 && D < Best)
			{
				Best = D;
				Nearest = *It;
			}
		}
		if (Parts[1] == TEXT("approche") && Nearest)
		{
			const FVector M = Nearest->GetActorLocation();
			FVector Dir = (Pawn->GetActorLocation() - M).GetSafeNormal2D();
			Dir = Dir.IsNearlyZero() ? FVector(1.f, 0.f, 0.f) : Dir;
			bool bFound = false;
			const FVector Ground = Nearest->GroundUnder(M + Dir * 1000.f, bFound);
			Pawn->SetActorLocation(Ground + FVector(0.f, 0.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
			if (Pawn->GetController())
			{
				Pawn->GetController()->SetControlRotation((M - Pawn->GetActorLocation()).Rotation());
			}
			UE_LOG(LogSelva, Log, TEXT("[Test] singes approche : à %.1f m de %s"), FVector::Dist(Pawn->GetActorLocation(), M) / 100.f, *Nearest->GetName());
		}
		return true;
	}
	if (Parts[0] == TEXT("singes"))
	{
		// Contrôle : chaque singe vivant, perché (vol) ou au sol, et sa hauteur au-dessus du sol.
		int32 Perched = 0, Ground = 0;
		for (TActorIterator<ASelvaAnimal> It(Pawn->GetWorld()); It; ++It)
		{
			if (!It->IsArboreal() || It->IsDead())
			{
				continue;
			}
			FHitResult Hit;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaMonkeyAudit), false, *It);
			const FVector L = It->GetActorLocation();
			const bool bHit = Pawn->GetWorld()->LineTraceSingleByObjectType(Hit, L, L - FVector(0.f, 0.f, 5000.f), FCollisionObjectQueryParams(ECC_WorldStatic), Params);
			const bool bFly = It->GetCharacterMovement()->MovementMode == MOVE_Flying;
			(bFly ? Perched : Ground)++;
			static const TCHAR* Modes[] = { TEXT("dans l'arbre"), TEXT("monte le tronc"), TEXT("descend le tronc"), TEXT("au sol"), TEXT("va au tronc") };
			UE_LOG(LogSelva, Log, TEXT("[Test] singe %s : %s (%s, %s), %.1f m au-dessus de %s"), *It->GetName(), Modes[FMath::Min<int32>(It->GetArborMode(), 4)],
				bFly ? TEXT("vol") : TEXT("marche"), SelvaAnimals::GetStateName(It->GetState()),
				bHit ? (L.Z - Hit.ImpactPoint.Z) / 100.f : -1.f, bHit ? *GetNameSafe(Hit.GetActor()) : TEXT("rien"));
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] singes : %d dans les arbres, %d au sol"), Perched, Ground);
		return true;
	}
	if (Parts[0] == TEXT("animalstate"))
	{
		for (TActorIterator<ASelvaAnimal> It(Pawn->GetWorld()); It; ++It)
		{
			const float Distance = FVector::Dist(It->GetActorLocation(), Pawn->GetActorLocation());
			if (Distance < 4000.f)
			{
				UE_LOG(LogSelva, Log, TEXT("[Test] (%s) %s %s : %s%s, à %.1f m, %d pièce(s) visibles"), Pawn->HasAuthority() ? TEXT("serveur") : TEXT("client"),
					*It->GetDisplayName(), *It->GetName(), SelvaAnimals::GetStateName(It->GetState()),
					It->IsSkinned() ? TEXT(" (dépecé)") : TEXT(""), Distance / 100.f, It->VisualRoot ? It->VisualRoot->GetNumChildrenComponents() : 0);
			}
		}
		if (const USelvaInventoryComponent* Inventory = Pawn->FindComponentByClass<USelvaInventoryComponent>())
		{
			UE_LOG(LogSelva, Log, TEXT("[Test] sac : viande crue %d, os %d, peau %d"), Inventory->CountOf(SelvaItems::Ids::RawMeat),
				Inventory->CountOf(SelvaItems::Ids::Bone), Inventory->CountOf(SelvaItems::Ids::Hide));
		}
		if (const USelvaSurvivalComponent* Survival = Pawn->FindComponentByClass<USelvaSurvivalComponent>())
		{
			UE_LOG(LogSelva, Log, TEXT("[Test] vie %.0f"), Survival->GetHealth());
		}
		if (const ASelvaCharacter* Character = Cast<ASelvaCharacter>(Pawn))
		{
			UE_LOG(LogSelva, Log, TEXT("[Test] carcasse visée : %s"), *GetNameSafe(Character->GetAimedCarcass()));
		}
		return true;
	}
	return false;
#endif
}

// 15 déc. (Hugo : « il ne tient pas vraiment le tronc, ses jambes ne touchent pas le tronc et ses mains non plus ») :
// deuxième méthode. Le recul global ne suffisait pas (dès qu'une partie touchait, les autres restaient en l'air).
//  1. Le tronc est mesuré à la hauteur de chaque os (il s'amincit) ; le buste et la tête reculent juste assez pour
//     ne pas être dans le bois.
//  2. Chaque main et chaque pied est ensuite posé sur l'écorce, un par un (épaule-coude-poignet, cuisse-genou-cheville),
//     par USelvaClimbAnimInstance.
void ASelvaAnimal::FitPerchToBark()
{
	USkeletalMeshComponent* Skin = GetMesh();
	UWorld* World = GetWorld();
	USelvaClimbAnimInstance* Climb = Skin ? Cast<USelvaClimbAnimInstance>(Skin->GetAnimInstance()) : nullptr;
	// Les os ne sont à jour que si le singe est vu (pose calculée seulement à l'affichage) : on attend qu'il le soit.
	if (!Climb || !World || !bHasPerch || !Skin->WasRecentlyRendered(0.3f) || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	bPerchFitDone = true;
	struct FProbe { const TCHAR* Bone; float Skin; };
	static const FProbe Body[] = {
		{ TEXT("macaque_pelvis_bone"), 11.f }, { TEXT("macaque_spine1_bone"), 11.f }, { TEXT("macaque_spine2_bone"), 11.f },
		{ TEXT("macaque_spine3_bone"), 10.f }, { TEXT("macaque_neck_bone"), 7.f }, { TEXT("macaque_head_bone"), 8.f },
		{ TEXT("macaque_snout_bone"), 3.f },
		{ TEXT("macaque_l_humerus_bone"), 5.f }, { TEXT("macaque_r_humerus_bone"), 5.f },
		{ TEXT("macaque_l_thigh_bone"), 7.f }, { TEXT("macaque_r_thigh_bone"), 7.f },
	};
	static const FProbe Limbs[4] = { // même ordre que USelvaClimbAnimInstance::LimbTarget
		{ TEXT("macaque_l_hand_bone"), 3.5f }, { TEXT("macaque_r_hand_bone"), 3.5f },
		{ TEXT("macaque_l_ankle_bone"), 4.5f }, { TEXT("macaque_r_ankle_bone"), 4.5f },
	};
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaPerchFit), true, this);
	const FVector Axis = PerchTrunk;
	auto RadiusAt = [&](const FVector& P, FVector& OutDir) // rayon du tronc à la hauteur de P, vers P ; -1 si rien
	{
		OutDir = FVector(P.X - Axis.X, P.Y - Axis.Y, 0.f);
		if (!OutDir.Normalize())
		{
			OutDir = -GetActorForwardVector();
		}
		const FVector Center(Axis.X, Axis.Y, P.Z);
		FHitResult Hit;
		return World->LineTraceSingleByChannel(Hit, Center + OutDir * 200.f, Center, ECC_Visibility, Params) ? static_cast<float>(FVector::Dist2D(Hit.ImpactPoint, Center)) : -1.f;
	};
	TArray<float> Radius;
	TArray<float> Sorted;
	for (const FProbe& B : Body)
	{
		FVector Dir;
		const FVector P = Skin->GetBoneLocation(B.Bone);
		const float R = P.IsZero() ? -1.f : RadiusAt(P, Dir);
		Radius.Add(R);
		if (R >= 0.f) { Sorted.Add(R); }
	}
	if (Sorted.Num() < 4)
	{
		return;
	}
	// Une branche touchée donne un rayon trop grand : on ne garde que les mesures proches de la médiane.
	Sorted.Sort();
	const float Median = Sorted[Sorted.Num() / 2];
	for (float& R : Radius)
	{
		if (R >= 0.f && FMath::Abs(R - Median) > 12.f) { R = Median; }
	}
	auto Clearance = [&]()
	{
		float Min = TNumericLimits<float>::Max();
		for (int32 I = 0; I < UE_ARRAY_COUNT(Body); ++I)
		{
			if (Radius[I] >= 0.f)
			{
				Min = FMath::Min(Min, static_cast<float>(FVector::Dist2D(Skin->GetBoneLocation(Body[I].Bone), Axis)) - Radius[I] - Body[I].Skin);
			}
		}
		return Min;
	};
	const FTransform Rel = Skin->GetRelativeTransform();
	auto Place = [&](float Fit) { Skin->SetRelativeLocation(Rel.GetLocation() - FVector(Fit - PerchFit, 0.f, 0.f)); };
	float Lo = PerchFit - 30.f, Hi = PerchFit + 35.f;
	Place(Hi);
	if (Clearance() >= 0.f)
	{
		for (int32 K = 0; K < 10; ++K)
		{
			const float Mid = 0.5f * (Lo + Hi);
			Place(Mid);
			if (Clearance() >= 0.f) { Hi = Mid; } else { Lo = Mid; }
		}
	}
	else
	{
		Hi = PerchFit; // tronc non mesurable : on garde la pose
	}
	Place(Hi);
	const float Moved = Hi - PerchFit;
	PerchFit = Hi;
	// Mains et pieds : la cible est le point de l'écorce en face du poignet ou de la cheville, à l'épaisseur de la peau.
	const FTransform ToModel = Skin->GetComponentTransform();
	int32 Set = 0;
	for (int32 L = 0; L < 4; ++L)
	{
		const FVector P = Skin->GetBoneLocation(Limbs[L].Bone);
		FVector Dir;
		float R = P.IsZero() ? -1.f : RadiusAt(P, Dir);
		if (P.IsZero())
		{
			continue;
		}
		if (R < 0.f || FMath::Abs(R - Median) > 12.f) { R = Median; }
		const FVector Target = FVector(Axis.X, Axis.Y, P.Z) + Dir * (R + Limbs[L].Skin);
		Climb->LimbTarget[L] = ToModel.InverseTransformPosition(Target);
		Climb->bLimbIK[L] = true;
		++Set;
	}
	UE_LOG(LogSelva, Log, TEXT("[Faune] %s : buste à %.0f cm (tronc de %.0f cm de rayon), %d mains et pieds posés sur l'écorce, en %s"), *GetName(), Moved, Median, Set, *GetActorLocation().ToCompactString());
}