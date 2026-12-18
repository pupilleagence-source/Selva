// Selva - niveau de test « bac à sable » (voir SelvaBacGameMode.h).

#include "SelvaBacGameMode.h"

#include "Components/SkyAtmosphereComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NavigationData.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "AI/Navigation/NavigationBounds.h"
#include "TimerManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UObject/UnrealType.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/CollisionProfile.h"

#include "Selva.h"
#include "SelvaBuildCatalog.h"
#include "SelvaBuildSite.h"
#include "SelvaCharacter.h"
#include "SelvaCompanionAIController.h"
#include "SelvaEnemyArchetype.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaForage.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaLog.h"
#include "SelvaSaveSubsystem.h"
#include "SelvaStructureRecipe.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaTrainingDummy.h"
#include "SelvaTree.h"
#include "SelvaWildlifeSubsystem.h"

namespace SelvaBac
{
	const TCHAR* MapPath = TEXT("/Engine/Maps/Entry");
	static const FName ContentTag(TEXT("SelvaBac"));

	FString MakeTravelURL(bool bListen)
	{
		return FString::Printf(TEXT("%s?game=/Script/Selva.SelvaBacGameMode%s"), MapPath, bListen ? TEXT("?listen") : TEXT(""));
	}

	void GetMutantIds(TArray<FName>& Out)
	{
		// Tous les types prévus : ceux qui ne sont pas encore dans ce build (branche des mutants pas
		// fusionnée) sont sautés, et apparaissent d'eux-mêmes une fois fusionnés.
		static const TCHAR* Known[] = {
			TEXT("greffe"), TEXT("veilleur"), TEXT("souriant"), TEXT("entrelacs"), TEXT("souche"),
			TEXT("couronne"), TEXT("pendu"), TEXT("souffleur"), TEXT("blinde"), TEXT("gorge"),
			TEXT("fouisseur"), TEXT("cinquieme"), TEXT("porteuse"), TEXT("echassier"), TEXT("noye") };
		for (const TCHAR* Id : Known)
		{
			if (USelvaEnemyArchetype::GetBuiltIn(FName(Id)))
			{
				Out.Add(FName(Id));
			}
		}
	}

	namespace
	{
		struct FItemGroup
		{
			const TCHAR* Title;
			TArray<ESelvaItemCategory> Categories;
			FColor Color;
		};

		int32 SampleCount(const USelvaItemDefinition* Def)
		{
			if (Def->bUnique)
			{
				return 1;
			}
			int32 Count = 1;
			switch (Def->Category)
			{
			case ESelvaItemCategory::Ammo:     Count = 60; break;
			case ESelvaItemCategory::Battery:  Count = 6; break;
			case ESelvaItemCategory::Food:
			case ESelvaItemCategory::Drink:
			case ESelvaItemCategory::Medicine: Count = 4; break;
			case ESelvaItemCategory::Resource: Count = 10; break;
			default: break;
			}
			return FMath::Clamp(Count, 1, FMath::Max(1, Def->MaxStack));
		}

		FString MutantLabel(FName Id)
		{
			const USelvaEnemyArchetype* Arch = USelvaEnemyArchetype::GetBuiltIn(Id);
			if (Arch && !Arch->DisplayName.IsEmpty())
			{
				return Arch->DisplayName.ToString();
			}
			FString Name = Id.ToString();
			return Name.Left(1).ToUpper() + Name.Mid(1);
		}

		FString SpeciesLabel(ESelvaAnimalSpecies Species)
		{
			return StaticEnum<ESelvaAnimalSpecies>()->GetDisplayNameTextByValue(static_cast<int64>(Species)).ToString();
		}

		void AddPenWalls(FLayout& Out, const FVector& Center, const FVector& Size, const FLinearColor& Color)
		{
			const float T = 30.f;
			const float H = Size.Z;
			Out.Walls.Add({ Center + FVector(Size.X * 0.5f, 0.f, H * 0.5f), FVector(T, Size.Y + T, H), Color });
			Out.Walls.Add({ Center + FVector(-Size.X * 0.5f, 0.f, H * 0.5f), FVector(T, Size.Y + T, H), Color });
			Out.Walls.Add({ Center + FVector(0.f, Size.Y * 0.5f, H * 0.5f), FVector(Size.X + T, T, H), Color });
			Out.Walls.Add({ Center + FVector(0.f, -Size.Y * 0.5f, H * 0.5f), FVector(Size.X + T, T, H), Color });
		}
	}

	void BuildLayout(FLayout& Out)
	{
		Out = FLayout();
		// Le joueur part de l'origine en regardant +X. Les panneaux font face au départ.
		const float FaceStart = 180.f;  // panneau devant (+X) : tourné vers -X
		const float FaceFromBack = 0.f; // panneau derrière (-X)
		const float FaceFromRight = -90.f;
		const float FaceFromLeft = 90.f;

		Out.Zones.Add({ TEXT("depart"), FVector(0.f, 0.f, 0.f) });
		Out.Signs.Add({ FVector(500.f, -900.f, 140.f), FaceStart,
			TEXT("BAC A SABLE SELVA\nConsole (touche ²) : Bac aide\nBac dieu  /  Bac vol  /  Bac vague 5 souriant\nBac zone objets | construction | faune | mutants\nBac jour  /  Bac nuit  /  Bac reset  /  Bac kit"),
			24.f, FColor(255, 230, 150) });
		Out.Walls.Add({ FVector(530.f, -900.f, 150.f), FVector(10.f, 760.f, 300.f), FLinearColor(0.02f, 0.02f, 0.025f) }); // tableau derrière l'aide

		// --- Objets, en rangées par catégorie (devant) ---------------------------------------------
		TArray<const USelvaItemDefinition*> Defs;
		SelvaItems::GetAll(Defs);
		Defs.Sort([](const USelvaItemDefinition& A, const USelvaItemDefinition& B) { return A.DisplayName.ToString() < B.DisplayName.ToString(); });
		const TArray<FItemGroup> Groups = {
			{ TEXT("OUTILS"), { ESelvaItemCategory::Tool }, FColor(255, 210, 120) },
			{ TEXT("ARMES"), { ESelvaItemCategory::Weapon }, FColor(255, 120, 100) },
			{ TEXT("MUNITIONS ET PILES"), { ESelvaItemCategory::Ammo, ESelvaItemCategory::Battery }, FColor(255, 170, 80) },
			{ TEXT("SOINS"), { ESelvaItemCategory::Medicine }, FColor(140, 255, 140) },
			{ TEXT("NOURRITURE ET BOISSONS"), { ESelvaItemCategory::Food, ESelvaItemCategory::Drink }, FColor(140, 220, 255) },
			{ TEXT("RESSOURCES"), { ESelvaItemCategory::Resource }, FColor(220, 200, 170) },
			{ TEXT("OBJETS DE COLLECTION"), { ESelvaItemCategory::Collectible }, FColor(230, 160, 255) },
		};
		const int32 PerRow = 14;
		const float ItemStep = 260.f;
		const float RowStep = 520.f;
		float X = 1100.f;
		Out.Zones.Add({ TEXT("objets"), FVector(750.f, 0.f, 0.f) });
		for (const FItemGroup& Group : Groups)
		{
			TArray<const USelvaItemDefinition*> InGroup;
			for (const USelvaItemDefinition* Def : Defs)
			{
				if (Def && !Def->bCarriedInHands && Group.Categories.Contains(Def->Category))
				{
					InGroup.Add(Def);
				}
			}
			if (InGroup.IsEmpty())
			{
				continue;
			}
			for (int32 Start = 0; Start < InGroup.Num(); Start += PerRow)
			{
				const int32 N = FMath::Min(PerRow, InGroup.Num() - Start);
				const float Y0 = -(N - 1) * ItemStep * 0.5f;
				if (Start == 0)
				{
					Out.Signs.Add({ FVector(X, Y0 - 520.f, 60.f), FaceStart, Group.Title, 46.f, Group.Color });
				}
				for (int32 i = 0; i < N; ++i)
				{
					const USelvaItemDefinition* Def = InGroup[Start + i];
					const FVector At(X, Y0 + i * ItemStep, 0.f);
					const int32 Count = SampleCount(Def);
					Out.Items.Add({ Def->ItemId, Count, At + FVector(0.f, 0.f, 30.f) });
					const FString Label = Count > 1 ? FString::Printf(TEXT("%s\nx%d"), *Def->DisplayName.ToString(), Count) : Def->DisplayName.ToString();
					Out.Signs.Add({ At + FVector(-70.f, 0.f, 95.f), FaceStart, Label, 15.f, Group.Color });
				}
				X += RowStep;
			}
		}

		// --- Bûches, arbres, mannequins ----------------------------------------------------------
		X += 200.f;
		Out.Signs.Add({ FVector(X, -2600.f, 60.f), FaceStart, TEXT("BUCHES\n(E : portées à bras, 2 max)"), 34.f, FColor(220, 170, 110) });
		for (int32 i = 0; i < 10; ++i)
		{
			Out.Logs.Add(FVector(X, -2000.f + i * 140.f, 25.f));
		}
		Out.Signs.Add({ FVector(X, 300.f, 60.f), FaceStart, TEXT("ARBRES A ABATTRE"), 34.f, FColor(150, 220, 120) });
		for (int32 i = 0; i < 4; ++i)
		{
			Out.Trees.Add(FVector(X + 150.f, 900.f + i * 750.f, 0.f));
		}
		X += 1100.f;
		Out.Signs.Add({ FVector(X, -1300.f, 60.f), FaceStart, TEXT("MANNEQUINS"), 34.f, FColor(255, 255, 255) });
		for (int32 i = 0; i < 3; ++i)
		{
			Out.Dummies.Add(FVector(X, -500.f + i * 500.f, 0.f));
		}

		// --- Constructions (derrière) : chaque plan terminé, puis quelques plans à remplir --------
		const TArray<USelvaStructureRecipe*>& Recipes = SelvaBuild::GetAll();
		float Spacing = 800.f;
		for (const USelvaStructureRecipe* Recipe : Recipes)
		{
			if (Recipe)
			{
				Spacing = FMath::Max(Spacing, 2.f * FMath::Max(Recipe->FootprintExtent.X, Recipe->FootprintExtent.Y) + 350.f);
			}
		}
		Spacing = FMath::Min(Spacing, 1600.f);
		const int32 SitesPerRow = 6;
		Out.Zones.Add({ TEXT("construction"), FVector(-900.f, 0.f, 0.f) });
		Out.Signs.Add({ FVector(-1050.f, 0.f, 330.f), FaceFromBack, TEXT("CONSTRUCTIONS TERMINEES"), 60.f, FColor(255, 220, 160) });
		float BX = -1050.f - Spacing * 0.6f;
		int32 Index = 0;
		for (USelvaStructureRecipe* Recipe : Recipes)
		{
			if (!Recipe)
			{
				continue;
			}
			const int32 Col = Index % SitesPerRow;
			const int32 Row = Index / SitesPerRow;
			const float Y = (Col - (SitesPerRow - 1) * 0.5f) * Spacing;
			const FVector At(BX - Row * Spacing, Y, 0.f);
			Out.Sites.Add({ Recipe, At, 0.f, -1 });
			Out.Signs.Add({ At + FVector(Spacing * 0.45f, 0.f, 25.f), FaceFromBack, Recipe->DisplayName.ToString(), 30.f, FColor(255, 235, 200) });
			++Index;
		}
		const int32 SiteRows = (Index + SitesPerRow - 1) / SitesPerRow;
		BX -= SiteRows * Spacing + 400.f;
		Out.Zones.Add({ TEXT("plans"), FVector(BX + Spacing * 0.6f, 0.f, 0.f) });
		Out.Signs.Add({ FVector(BX + Spacing * 0.5f, -Spacing * 2.6f, 120.f), FaceFromBack, TEXT("PLANS A REMPLIR"), 50.f, FColor(160, 220, 255) });
		const int32 PlanCount = FMath::Min(4, Recipes.Num());
		for (int32 i = 0; i < PlanCount; ++i)
		{
			USelvaStructureRecipe* Recipe = Recipes[(i * 3) % Recipes.Num()];
			if (!Recipe)
			{
				continue;
			}
			const FVector At(BX, (i - (PlanCount - 1) * 0.5f) * Spacing, 0.f);
			Out.Sites.Add({ Recipe, At, 0.f, i % 2 == 0 ? 0 : 2 });
			Out.Signs.Add({ At + FVector(Spacing * 0.45f, 0.f, 25.f), FaceFromBack, FString::Printf(TEXT("Plan : %s"), *Recipe->DisplayName.ToString()), 30.f, FColor(190, 230, 255) });
		}

		// --- Faune (à droite, +Y) : un enclos par espèce ------------------------------------------
		const int32 SpeciesCount = static_cast<int32>(ESelvaAnimalSpecies::Count);
		const FVector AnimalPen(1400.f, 1400.f, 130.f);
		const float AnimalStep = 1900.f;
		const float AnimalY = 5000.f;
		Out.Zones.Add({ TEXT("faune"), FVector(0.f, AnimalY - AnimalPen.Y * 0.5f - 700.f, 0.f) });
		Out.Signs.Add({ FVector(0.f, AnimalY - AnimalPen.Y * 0.5f - 1100.f, 280.f), FaceFromRight, TEXT("FAUNE SAUVAGE"), 70.f, FColor(170, 255, 170) });
		for (int32 i = 0; i < SpeciesCount; ++i)
		{
			const ESelvaAnimalSpecies Species = static_cast<ESelvaAnimalSpecies>(i);
			const FVector Center((i - (SpeciesCount - 1) * 0.5f) * AnimalStep, AnimalY, 0.f);
			int32 Count = 3;
			if (Species == ESelvaAnimalSpecies::Jaguar || Species == ESelvaAnimalSpecies::Snake)
			{
				Count = 1;
			}
			else if (Species == ESelvaAnimalSpecies::Caiman || Species == ESelvaAnimalSpecies::Monkey || Species == ESelvaAnimalSpecies::Tapir)
			{
				Count = 2;
			}
			FPen Pen;
			Pen.Center = Center;
			Pen.Size = AnimalPen;
			Pen.Species = Species;
			Pen.Count = Count;
			Out.Pens.Add(Pen);
			AddPenWalls(Out, Center, AnimalPen, FLinearColor(0.32f, 0.2f, 0.1f));
			Out.Signs.Add({ Center + FVector(0.f, -AnimalPen.Y * 0.5f - 60.f, 190.f), FaceFromRight, SpeciesLabel(Species), 60.f, FColor(200, 255, 200) });
			if (Species == ESelvaAnimalSpecies::Monkey)
			{
				Out.Trees.Add(Center + FVector(250.f, 250.f, 0.f)); // les singes vivent dans les arbres
				Out.Trees.Add(Center + FVector(-300.f, -200.f, 0.f));
			}
		}

		// --- Mutants (à gauche, -Y) : un enclos fermé par type ------------------------------------
		TArray<FName> Mutants;
		GetMutantIds(Mutants);
		const FVector MutantPen(2000.f, 2000.f, 380.f);
		const float MutantStep = 2500.f;
		const int32 MutantsPerRow = 8;
		const float MutantY = -5600.f;
		Out.Zones.Add({ TEXT("mutants"), FVector(0.f, MutantY + MutantPen.Y * 0.5f + 1000.f, 0.f) });
		Out.Signs.Add({ FVector(0.f, MutantY + MutantPen.Y * 0.5f + 1500.f, 450.f), FaceFromLeft, TEXT("MUTANTS (ENCLOS FERMES)"), 70.f, FColor(255, 130, 120) });
		const int32 FirstRowCount = FMath::Min(MutantsPerRow, Mutants.Num());
		for (int32 i = 0; i < Mutants.Num(); ++i)
		{
			const int32 Col = i % MutantsPerRow;
			const int32 Row = i / MutantsPerRow;
			const int32 RowCount = Row == 0 ? FirstRowCount : FMath::Min(MutantsPerRow, Mutants.Num() - Row * MutantsPerRow);
			const FVector Center((Col - (RowCount - 1) * 0.5f) * MutantStep, MutantY - Row * (MutantPen.Y + 800.f), 0.f);
			FPen Pen;
			Pen.Center = Center;
			Pen.Size = MutantPen;
			Pen.bMutant = true;
			Pen.MutantId = Mutants[i];
			Pen.Count = 1;
			Out.Pens.Add(Pen);
			AddPenWalls(Out, Center, MutantPen, FLinearColor(0.28f, 0.07f, 0.06f));
			Out.Signs.Add({ Center + FVector(0.f, MutantPen.Y * 0.5f + 60.f, MutantPen.Z + 60.f), FaceFromLeft, MutantLabel(Mutants[i]), 70.f, FColor(255, 170, 160) });
		}
	}

	bool IsBacWorld(const UWorld* World)
	{
		if (!World)
		{
			return false;
		}
		for (TActorIterator<ASelvaBacEnvironment> It(const_cast<UWorld*>(World)); It; ++It)
		{
			return true;
		}
		return false;
	}

	void EnsureEnvironment(UWorld* World)
	{
		if (!World || IsBacWorld(World))
		{
			return;
		}
		FLayout Layout;
		BuildLayout(Layout);

		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.ObjectFlags |= RF_Transient;
		ASelvaBacEnvironment* Env = World->SpawnActor<ASelvaBacEnvironment>(ASelvaBacEnvironment::StaticClass(), FTransform::Identity, Params);
		if (Env)
		{
			Env->Build(Layout);
		}

		// Lumières en acteurs : le cycle jour-nuit les trouve et les pilote (soleil, ciel, brouillard).
		if (ADirectionalLight* Sun = World->SpawnActor<ADirectionalLight>(ADirectionalLight::StaticClass(), FTransform(FRotator(-50.f, 35.f, 0.f), FVector(0.f, 0.f, 2000.f)), Params))
		{
			Sun->GetRootComponent()->SetMobility(EComponentMobility::Movable);
			if (UDirectionalLightComponent* Light = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
			{
				Light->SetIntensity(9.f); // même ordre que le soleil des cartes (exposition réglée pour)
				Light->SetAtmosphereSunLight(true);
				Light->SetAtmosphereSunLightIndex(0);
				Light->SetCastShadows(true);
			}
		}
		if (ASkyLight* Sky = World->SpawnActor<ASkyLight>(ASkyLight::StaticClass(), FTransform(FVector(0.f, 0.f, 500.f)), Params))
		{
			if (USkyLightComponent* SkyComp = Sky->GetLightComponent())
			{
				SkyComp->SetMobility(EComponentMobility::Movable);
				SkyComp->SetRealTimeCapture(true);
				SkyComp->SetIntensity(1.f);
				SkyComp->RecaptureSky();
			}
		}
		if (AExponentialHeightFog* Fog = World->SpawnActor<AExponentialHeightFog>(AExponentialHeightFog::StaticClass(), FTransform(FVector(0.f, 0.f, -200.f)), Params))
		{
			if (UExponentialHeightFogComponent* FogComp = Fog->GetComponent())
			{
				FogComp->SetMobility(EComponentMobility::Movable);
				FogComp->SetFogDensity(0.006f);
			}
		}
		UE_LOG(LogSelva, Log, TEXT("[Bac] décor construit : %d panneaux, %d murs (%s)"), Layout.Signs.Num(), Layout.Walls.Num(),
			World->GetNetMode() == NM_Client ? TEXT("invité") : TEXT("hôte"));
	}
}

// ---------------------------------------------------------------------------------------------
// Décor
// ---------------------------------------------------------------------------------------------

ASelvaBacEnvironment::ASelvaBacEnvironment()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));

	Floor = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Floor"));
	Floor->SetupAttachment(RootComponent);
	Floor->SetStaticMesh(Cube.Object);
	Floor->SetRelativeLocation(FVector(0.f, 0.f, -50.f));
	Floor->SetRelativeScale3D(FVector(SelvaBac::HalfExtent * 2.f / 100.f, SelvaBac::HalfExtent * 2.f / 100.f, 1.f));
	Floor->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Floor->SetCanEverAffectNavigation(true);

	Atmosphere = CreateDefaultSubobject<USkyAtmosphereComponent>(TEXT("Atmosphere"));
	Atmosphere->SetupAttachment(RootComponent);
}

UStaticMeshComponent* ASelvaBacEnvironment::AddBox(const FVector& Center, const FVector& Size, UMaterialInterface* Material, const FLinearColor& Color)
{
	UStaticMeshComponent* Box = NewObject<UStaticMeshComponent>(this);
	Box->SetupAttachment(RootComponent);
	Box->SetStaticMesh(Floor->GetStaticMesh());
	Box->SetRelativeLocation(Center);
	Box->SetRelativeScale3D(Size / 100.f);
	Box->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Box->SetCanEverAffectNavigation(true);
	if (Material)
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Material, Box);
		MID->SetVectorParameterValue(TEXT("Color"), Color);
		Box->SetMaterial(0, MID);
	}
	Box->RegisterComponent();
	Pieces.Add(Box);
	return Box;
}

void ASelvaBacEnvironment::AddSign(const SelvaBac::FSign& Sign)
{
	UTextRenderComponent* Text = NewObject<UTextRenderComponent>(this);
	Text->SetupAttachment(RootComponent);
	Text->SetRelativeLocation(Sign.Location);
	Text->SetRelativeRotation(FRotator(0.f, Sign.Yaw, 0.f));
	Text->SetHorizontalAlignment(EHTA_Center);
	Text->SetVerticalAlignment(EVRTA_TextBottom);
	Text->SetWorldSize(Sign.Size);
	Text->SetTextRenderColor(Sign.Color);
	Text->SetText(FText::FromString(Sign.Text));
	Text->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Text->SetCastShadow(false);
	Text->RegisterComponent();
	Pieces.Add(Text);
}

void ASelvaBacEnvironment::Build(const SelvaBac::FLayout& Layout)
{
	UMaterialInterface* Basic = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	// Sol uni couleur de terre sèche, quadrillé tous les 10 m (repères de distance).
	if (Basic)
	{
		UMaterialInstanceDynamic* Ground = UMaterialInstanceDynamic::Create(Basic, Floor);
		Ground->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.055f, 0.06f, 0.04f));
		Floor->SetMaterial(0, Ground);
	}
	const float H = SelvaBac::HalfExtent;
	for (float Line = -H; Line <= H; Line += 1000.f)
	{
		const FLinearColor LineColor = FMath::IsNearlyZero(Line) ? FLinearColor(0.3f, 0.25f, 0.1f) : FLinearColor(0.03f, 0.032f, 0.022f);
		for (int32 Axis = 0; Axis < 2; ++Axis)
		{
			const FVector Center = Axis == 0 ? FVector(Line, 0.f, 0.5f) : FVector(0.f, Line, 0.5f);
			const FVector Size = Axis == 0 ? FVector(8.f, 2.f * H, 1.f) : FVector(2.f * H, 8.f, 1.f);
			UStaticMeshComponent* Strip = AddBox(Center, Size, Basic, LineColor);
			Strip->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Strip->SetCanEverAffectNavigation(false);
			Strip->SetCastShadow(false);
		}
	}
	for (const SelvaBac::FWall& Wall : Layout.Walls)
	{
		AddBox(Wall.Center, Wall.Size, Basic, Wall.Color);
	}
	for (const SelvaBac::FSign& Sign : Layout.Signs)
	{
		AddSign(Sign);
	}
}

// ---------------------------------------------------------------------------------------------
// GameState
// ---------------------------------------------------------------------------------------------

void ASelvaBacGameState::BeginPlay()
{
	// Avant Super : le cycle jour-nuit (créé par le GameState) cherche le soleil au lancement.
	SelvaBac::EnsureEnvironment(GetWorld());
	Super::BeginPlay();
	if (HasAuthority())
	{
		SkipToHour(12.f);
		SetClockPaused(true); // midi fixe ; « Bac nuit », « Bac jour », « Bac temps » pour changer
	}
}

// ---------------------------------------------------------------------------------------------
// GameMode
// ---------------------------------------------------------------------------------------------

ASelvaBacGameMode::ASelvaBacGameMode()
{
	GameStateClass = ASelvaBacGameState::StaticClass();
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.f;
}

void ASelvaBacGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);
	UWorld* World = GetWorld();
	// Le décor avant l'arrivée de l'hôte (son pion apparaît avant BeginPlay).
	SelvaBac::EnsureEnvironment(World);
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	World->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, 120.f)), Params);
	// Pas de sauvegarde automatique ici : le bac à sable ne doit écraser aucune partie.
	if (USelvaSaveSubsystem* SaveSystem = USelvaSaveSubsystem::Get(this))
	{
		SaveSystem->AutosaveInterval = 0.f;
		SaveSystem->bAutosaveOnQuit = false;
	}
	SelvaBac::BuildLayout(Layout);
	UE_LOG(LogSelva, Log, TEXT("[Bac] bac à sable : %d objets, %d plans, %d enclos"), Layout.Items.Num(), Layout.Sites.Num(), Layout.Pens.Num());
}

void ASelvaBacGameMode::BeginPlay()
{
	UWorld* World = GetWorld();
	// Pas de cueillette éparpillée : tout est rangé. (EnsureInWorld ne crée rien si un ASelvaForage existe.)
	{
		ASelvaForage* Forage = World->SpawnActorDeferred<ASelvaForage>(ASelvaForage::StaticClass(), FTransform::Identity);
		if (Forage)
		{
			Forage->Rules.Reset();
			Forage->FinishSpawning(FTransform::Identity);
		}
	}
	Super::BeginPlay();
	// Pas d'apparitions naturelles de faune : seulement les enclos (et « Bac animal »).
	if (USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this))
	{
		Wildlife->SetSpawningEnabled(false);
	}
	SetupNavigation();
	Populate();

#if !UE_BUILD_SHIPPING
	// Test sans écran : -SelvaBacTest[=Secondes] lance la vérification, -SelvaBacTestQuit quitte après.
	float TestDelay = 0.f;
	if (FParse::Param(FCommandLine::Get(), TEXT("SelvaBacTest")) || FParse::Value(FCommandLine::Get(), TEXT("SelvaBacTest="), TestDelay))
	{
		TestDelay = TestDelay > 0.f ? TestDelay : 25.f;
		FTimerHandle Handle;
		GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			RunSelfTest();
			if (FParse::Param(FCommandLine::Get(), TEXT("SelvaBacTestQuit")))
			{
				FTimerHandle QuitHandle;
				GetWorldTimerManager().SetTimer(QuitHandle, FTimerDelegate::CreateWeakLambda(this, [this]()
				{
					if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
					{
						PC->ConsoleCommand(TEXT("quit"));
					}
				}), 2.f, false);
			}
		}), TestDelay, false);
	}
#endif
}

void ASelvaBacGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);
}

void ASelvaBacGameMode::SetupNavigation()
{
	UWorld* World = GetWorld();
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (!Nav)
	{
		UE_LOG(LogSelva, Warning, TEXT("[Bac] pas de système de navigation : les IA ne pourront pas se déplacer"));
		return;
	}
	FNavigationBounds Bounds;
	Bounds.UniqueID = 0x0BAC5A81;
	Bounds.AreaBox = FBox(FVector(-SelvaBac::HalfExtent, -SelvaBac::HalfExtent, -300.f), FVector(SelvaBac::HalfExtent, SelvaBac::HalfExtent, 1500.f));
	Bounds.Level = World->PersistentLevel;
	// AddNavigationBounds est protégée : on la passe par un pointeur de membre (sans volume ni pinceau à construire).
	struct FNavBoundsAccess : UNavigationSystemV1
	{
		static void Add(UNavigationSystemV1* System, const FNavigationBounds& InBounds)
		{
			void (UNavigationSystemV1::*AddBounds)(const FNavigationBounds&) = &FNavBoundsAccess::AddNavigationBounds;
			(System->*AddBounds)(InBounds);
		}
	};
	FNavBoundsAccess::Add(Nav, Bounds);
	ANavigationData* NavData = Nav->GetDefaultNavDataInstance(FNavigationSystem::Create);
	if (!NavData)
	{
		UE_LOG(LogSelva, Warning, TEXT("[Bac] navmesh non créée"));
		return;
	}
	// Carte vide sans navmesh enregistrée : génération dynamique (les murs et les constructions posés au
	// lancement découpent la navmesh). Seulement sur cette instance, rien n'est changé dans la config.
	if (FEnumProperty* Prop = FindFProperty<FEnumProperty>(ANavigationData::StaticClass(), TEXT("RuntimeGeneration")))
	{
		Prop->GetUnderlyingProperty()->SetIntPropertyValue(Prop->ContainerPtrToValuePtr<void>(NavData), static_cast<int64>(ERuntimeGenerationType::Dynamic));
	}
	NavData->RebuildAll();
	UE_LOG(LogSelva, Log, TEXT("[Bac] navmesh %s : génération %d, reconstruction lancée"), *NavData->GetName(), static_cast<int32>(NavData->GetRuntimeGenerationMode()));
}

void ASelvaBacGameMode::Populate()
{
	UWorld* World = GetWorld();
	auto Tag = [](AActor* Actor) { if (Actor) { Actor->Tags.AddUnique(SelvaBac::ContentTag); } };
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	int32 Items = 0;
	for (const SelvaBac::FItemSlot& Slot : Layout.Items)
	{
		if (ASelvaItemPickup* Pickup = ASelvaItemPickup::SpawnPickup(World, Slot.ItemId, Slot.Count, Slot.Location, 180.f))
		{
			Tag(Pickup);
			++Items;
		}
	}
	for (const FVector& At : Layout.Logs)
	{
		Tag(World->SpawnActor<ASelvaLog>(ASelvaLog::StaticClass(), FTransform(FRotator(0.f, 90.f, 0.f), At), Params));
	}
	for (const FVector& At : Layout.Trees)
	{
		Tag(World->SpawnActor<ASelvaTree>(ASelvaTree::StaticClass(), FTransform(FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f), At), Params));
	}
	for (const FVector& At : Layout.Dummies)
	{
		Tag(World->SpawnActor<ASelvaTrainingDummy>(ASelvaTrainingDummy::StaticClass(), FTransform(FRotator(0.f, 180.f, 0.f), At), Params));
	}
	int32 Sites = 0;
	for (const SelvaBac::FSite& Site : Layout.Sites)
	{
		if (ASelvaBuildSite* Spawned = ASelvaBuildSite::SpawnSite(World, Site.Recipe, Site.Location, Site.Yaw, nullptr))
		{
			Tag(Spawned);
			Spawned->DebugDeposit(Site.Deposit);
			++Sites;
		}
	}
	int32 Animals = 0;
	int32 Mutants = 0;
	for (const SelvaBac::FPen& Pen : Layout.Pens)
	{
		if (Pen.bMutant)
		{
			TArray<ASelvaEnemyCharacter*> Spawned;
			ASelvaEnemyCharacter::SpawnGroup(World, Pen.Center + FVector(0.f, 0.f, 100.f), Pen.Count, USelvaEnemyArchetype::GetBuiltIn(Pen.MutantId), 0.f, 350.f, &Spawned);
			for (ASelvaEnemyCharacter* Enemy : Spawned)
			{
				Tag(Enemy);
				++Mutants;
			}
			continue;
		}
		for (int32 i = 0; i < Pen.Count; ++i)
		{
			const float Angle = i * 2.f * PI / FMath::Max(1, Pen.Count);
			const FVector At = Pen.Center + (Pen.Count > 1 ? FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * 300.f : FVector::ZeroVector);
			if (ASelvaAnimal* Animal = ASelvaAnimal::SpawnAnimal(World, Pen.Species, At, FMath::FRandRange(0.f, 360.f)))
			{
				Tag(Animal);
				++Animals;
			}
		}
	}
	UE_LOG(LogSelva, Log, TEXT("[Bac] posé : %d objets, %d bûches, %d arbres, %d plans, %d animaux, %d mutants"),
		Items, Layout.Logs.Num(), Layout.Trees.Num(), Sites, Animals, Mutants);
}

void ASelvaBacGameMode::ClearContent()
{
	UWorld* World = GetWorld();
	TArray<AActor*> ToRemove;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (Actor->ActorHasTag(SelvaBac::ContentTag) || Actor->IsA<ASelvaItemPickup>() || Actor->IsA<ASelvaLog>()
			|| Actor->IsA<ASelvaAnimal>() || Actor->IsA<ASelvaEnemyCharacter>() || Actor->IsA<ASelvaBuildSite>())
		{
			ToRemove.Add(Actor);
		}
	}
	for (AActor* Actor : ToRemove)
	{
		Actor->Destroy();
	}
	UE_LOG(LogSelva, Log, TEXT("[Bac] %d acteur(s) retiré(s)"), ToRemove.Num());
}

void ASelvaBacGameMode::SetGodMode(bool bEnable)
{
	bGodMode = bEnable;
	if (!bEnable)
	{
		for (TActorIterator<ASelvaCharacter> It(GetWorld()); It; ++It)
		{
			It->SetCanBeDamaged(true);
		}
	}
	UE_LOG(LogSelva, Log, TEXT("[Bac] mode dieu %s"), bEnable ? TEXT("activé") : TEXT("coupé"));
}

void ASelvaBacGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	GodAccumulator += DeltaSeconds;
	if (!bGodMode || GodAccumulator < 0.25f)
	{
		return;
	}
	GodAccumulator = 0.f;
	// Joueurs et compagnons : aucun dégât, vie, faim, soif, endurance et sommeil pleins.
	for (TActorIterator<ASelvaCharacter> It(GetWorld()); It; ++It)
	{
		It->SetCanBeDamaged(false);
		USelvaSurvivalComponent* Survival = It->GetSurvival();
		if (Survival && !Survival->IsDead())
		{
			Survival->ResetStats();
		}
	}
}

bool ASelvaBacGameMode::FindZone(const FString& Name, FVector& OutLocation) const
{
	for (const TPair<FString, FVector>& Zone : Layout.Zones)
	{
		if (Zone.Key.Equals(Name, ESearchCase::IgnoreCase) || (Name.Len() >= 3 && Zone.Key.StartsWith(Name, ESearchCase::IgnoreCase)))
		{
			OutLocation = Zone.Value;
			return true;
		}
	}
	return false;
}

int32 ASelvaBacGameMode::RunSelfTest()
{
	UWorld* World = GetWorld();
	int32 Fails = 0;
	auto Check = [&Fails](bool bOk, const FString& What)
	{
		UE_LOG(LogSelva, Log, TEXT("[Bac] %s : %s"), bOk ? TEXT("OK") : TEXT("ÉCHEC"), *What);
		Fails += bOk ? 0 : 1;
	};

	// Objets : un exemplaire de chaque objet du catalogue (hors bûches portées à bras).
	TArray<const USelvaItemDefinition*> Defs;
	SelvaItems::GetAll(Defs);
	TSet<FName> Laid;
	for (TActorIterator<ASelvaItemPickup> It(World); It; ++It)
	{
		if (It->ActorHasTag(SelvaBac::ContentTag))
		{
			Laid.Add(It->GetItemId());
		}
	}
	int32 Expected = 0;
	FString Missing;
	for (const USelvaItemDefinition* Def : Defs)
	{
		if (Def && !Def->bCarriedInHands)
		{
			++Expected;
			if (!Laid.Contains(Def->ItemId))
			{
				Missing += Def->ItemId.ToString() + TEXT(" ");
			}
		}
	}
	Check(Missing.IsEmpty() && Expected > 0, FString::Printf(TEXT("objets posés %d / %d %s"), Laid.Num(), Expected, *Missing));

	int32 Logs = 0;
	for (TActorIterator<ASelvaLog> It(World); It; ++It) { ++Logs; }
	Check(Logs >= Layout.Logs.Num(), FString::Printf(TEXT("bûches %d"), Logs));

	int32 Sites = 0;
	int32 Complete = 0;
	for (TActorIterator<ASelvaBuildSite> It(World); It; ++It)
	{
		if (It->ActorHasTag(SelvaBac::ContentTag))
		{
			++Sites;
			Complete += It->IsComplete() ? 1 : 0;
		}
	}
	Check(Sites == Layout.Sites.Num() && Complete >= SelvaBuild::GetAll().Num(), FString::Printf(TEXT("plans %d (terminés %d) pour %d recettes"), Sites, Complete, SelvaBuild::GetAll().Num()));

	// Enclos : chaque espèce et chaque mutant présents, et toujours dans leur enclos.
	for (const SelvaBac::FPen& Pen : Layout.Pens)
	{
		int32 Inside = 0;
		const FBox Box(Pen.Center - FVector(Pen.Size.X * 0.5f, Pen.Size.Y * 0.5f, 500.f), Pen.Center + FVector(Pen.Size.X * 0.5f, Pen.Size.Y * 0.5f, 3000.f));
		if (Pen.bMutant)
		{
			for (TActorIterator<ASelvaEnemyCharacter> It(World); It; ++It)
			{
				const USelvaEnemyArchetype* Arch = It->GetArchetype();
				if (Arch && Arch->BuiltInId == Pen.MutantId && Box.IsInside(It->GetActorLocation()))
				{
					++Inside;
				}
			}
			Check(Inside >= 1, FString::Printf(TEXT("enclos du mutant %s : %d dedans"), *Pen.MutantId.ToString(), Inside));
		}
		else
		{
			for (TActorIterator<ASelvaAnimal> It(World); It; ++It)
			{
				if (It->GetSpecies() == Pen.Species && Box.IsInside(It->GetActorLocation()))
				{
					++Inside;
				}
			}
			Check(Inside >= 1, FString::Printf(TEXT("enclos %s : %d / %d dedans"), *StaticEnum<ESelvaAnimalSpecies>()->GetNameStringByValue(static_cast<int64>(Pen.Species)), Inside, Pen.Count));
		}
	}

	// Navigation : un chemin du départ jusqu'à l'avant de l'enclos de faune et jusqu'au fond de la zone des objets.
	{
		UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
		FVector Faune;
		FindZone(TEXT("faune"), Faune);
		UNavigationPath* Path = Nav ? Nav->FindPathToLocationSynchronously(World, FVector(0.f, 0.f, 100.f), Faune + FVector(0.f, 0.f, 100.f)) : nullptr;
		Check(Path && Path->IsValid() && !Path->IsPartial(), FString::Printf(TEXT("navigation départ -> faune (%d points)"), Path ? Path->PathPoints.Num() : -1));
		// Dans un enclos fermé : le chemin vers l'extérieur doit être partiel (les murs coupent la navmesh).
		const SelvaBac::FPen* MutantPen = Layout.Pens.FindByPredicate([](const SelvaBac::FPen& P) { return P.bMutant; });
		if (MutantPen)
		{
			UNavigationPath* Out = Nav ? Nav->FindPathToLocationSynchronously(World, MutantPen->Center + FVector(0.f, 0.f, 100.f), FVector(0.f, 0.f, 100.f)) : nullptr;
			Check(!Out || !Out->IsValid() || Out->IsPartial(), TEXT("enclos de mutant fermé pour la navigation"));
		}
	}

	// Compagnons (remplissage automatique : coupé quand le lancement a des -ExecCmds).
	int32 Companions = 0;
	for (TActorIterator<ASelvaCompanionAIController> It(World); It; ++It) { ++Companions; }
	UE_LOG(LogSelva, Log, TEXT("[Bac] compagnons présents : %d"), Companions);

	// Mode dieu : un coup de 80 ne retire rien.
	if (APlayerController* PC = World->GetFirstPlayerController())
	{
		if (ASelvaCharacter* Pawn = Cast<ASelvaCharacter>(PC->GetPawn()))
		{
			const bool bWasGod = bGodMode;
			SetGodMode(true);
			Tick(0.3f);
			const float Before = Pawn->GetSurvival()->GetHealth();
			UGameplayStatics::ApplyDamage(Pawn, 80.f, nullptr, nullptr, nullptr);
			Check(FMath::IsNearlyEqual(Pawn->GetSurvival()->GetHealth(), Before), FString::Printf(TEXT("mode dieu : vie %.0f -> %.0f"), Before, Pawn->GetSurvival()->GetHealth()));
			SetGodMode(false);
			UGameplayStatics::ApplyDamage(Pawn, 10.f, nullptr, nullptr, nullptr);
			Check(Pawn->GetSurvival()->GetHealth() < Before, FString::Printf(TEXT("mode dieu coupé : vie %.0f"), Pawn->GetSurvival()->GetHealth()));
			SetGodMode(bWasGod);
		}
	}
	UE_LOG(LogSelva, Log, TEXT("[Bac] test terminé : %d échec(s)"), Fails);
	return Fails;
}
