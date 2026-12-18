// Selva - catalogue des structures constructibles.

#include "SelvaBuildCatalog.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Misc/PackageName.h"
#include "Selva.h"
#include "SelvaShapes.h"
#include "UObject/Package.h"

namespace
{
	// Vrai modèle de bûche (Megascans « Wooden Log », environ 4,8 m de long), étiré à la demande.
	// Bûche : le rondin « Free 4k Wood Log Scan » (GL3D) choisi par Hugo, sinon l'ancien Megascans, sinon un cylindre.
	// Les deux modèles sont hors git (Content/Fab, à copier dans chaque copie de travail).
	const TCHAR* LogModelPaths[] = {
		TEXT("/Game/Fab/Free_4k_Wood_Log_Scan/log.log"),
		TEXT("/Game/Fab/Megascans/3D/Wooden_Log_phyr5/Medium/phyr5_tier_2/StaticMeshes/phyr5_tier_2.phyr5_tier_2"),
	};

	const FLinearColor Bark(0.24f, 0.13f, 0.06f);
	const FLinearColor StickColor(0.36f, 0.24f, 0.13f);
	const FLinearColor LeafColor(0.16f, 0.30f, 0.09f);
	const FLinearColor StoneColor(0.42f, 0.41f, 0.38f);
	const FLinearColor RopeColor(0.5f, 0.42f, 0.24f);
	const FLinearColor PlankColor(0.42f, 0.29f, 0.16f);

	struct FCatalog
	{
		TMap<FName, TObjectPtr<USelvaStructureRecipe>> ById;
		TArray<USelvaStructureRecipe*> Sorted;
		bool bBuilt = false;
	};

	FCatalog& Catalog()
	{
		static FCatalog Instance;
		return Instance;
	}

	UStaticMesh* LoadShape(const TCHAR* Path)
	{
		return LoadObject<UStaticMesh>(nullptr, Path);
	}

	/** Aide à l'écriture des recettes en code. */
	struct FRecipeWriter
	{
		USelvaStructureRecipe* Recipe;

		FRecipeWriter(FName Id, const TCHAR* Name, const TCHAR* Description, ESelvaBuildCategory Category, int32 SortOrder)
		{
			Recipe = NewObject<USelvaStructureRecipe>(GetTransientPackage(), *FString::Printf(TEXT("SelvaRecipe_%s"), *Id.ToString()));
			Recipe->AddToRoot();
			Recipe->RecipeId = Id;
			Recipe->DisplayName = FText::FromString(Name);
			Recipe->Description = FText::FromString(Description);
			Recipe->Category = Category;
			Recipe->SortOrder = SortOrder;
		}

		FSelvaStructurePiece& Piece(const TCHAR* Name, ESelvaResource Resource, int32 Amount = 1)
		{
			FSelvaStructurePiece& Piece = Recipe->Pieces.AddDefaulted_GetRef();
			Piece.Name = Name;
			Piece.Resource = Resource;
			Piece.Amount = Amount;
			return Piece;
		}

		/** Maillage étiré de Start à End (bûche, bâton). */
		static void AddBeam(FSelvaStructurePiece& Piece, UStaticMesh* Mesh, const FVector& Start, const FVector& End, float Diameter, const FLinearColor& Color)
		{
			FSelvaPieceMesh& Def = Piece.Meshes.AddDefaulted_GetRef();
			Def.Mesh = Mesh;
			Def.Transform = SelvaBuild::FitAlong(Mesh, Start, End, Diameter);
			Def.Color = Color;
		}

		static void AddShape(FSelvaStructurePiece& Piece, UStaticMesh* Mesh, const FTransform& Transform, const FLinearColor& Color, float Roughness = 0.9f)
		{
			FSelvaPieceMesh& Def = Piece.Meshes.AddDefaulted_GetRef();
			Def.Mesh = Mesh;
			Def.Transform = Transform;
			Def.Color = Color;
			Def.Roughness = Roughness;
		}

		/** Une pièce = une bûche. */
		void Log(const TCHAR* Name, const FVector& Start, const FVector& End, float Diameter)
		{
			AddBeam(Piece(Name, ESelvaResource::Log), SelvaBuild::GetLogMesh(), Start, End, Diameter, Bark);
		}

		/** Une pièce = un bâton. */
		FSelvaStructurePiece& Stick(const TCHAR* Name, const FVector& Start, const FVector& End, float Diameter = 8.f)
		{
			FSelvaStructurePiece& P = Piece(Name, ESelvaResource::Stick);
			AddBeam(P, LoadShape(SelvaShapes::CylinderPath), Start, End, Diameter, StickColor);
			return P;
		}

		/** Une pièce = une forme (cube, cylindre...) payée en Amount unités de Resource. */
		FSelvaStructurePiece& Block(const TCHAR* Name, ESelvaResource Resource, int32 Amount, const TCHAR* Shape, const FVector& Location,
			const FVector& SizeCm, const FLinearColor& Color, const FRotator& Rotation = FRotator::ZeroRotator)
		{
			FSelvaStructurePiece& P = Piece(Name, Resource, Amount);
			// Formes du moteur : 100 cm de côté, origine au centre (cylindre et cube).
			AddShape(P, LoadShape(Shape), FTransform(Rotation, Location, SizeCm / 100.f), Color);
			return P;
		}

		/** Ligatures : une corde, petit anneau visible. */
		FSelvaStructurePiece& Lashing(const TCHAR* Name, const FVector& Location, int32 Amount = 1)
		{
			return Block(Name, ESelvaResource::Rope, Amount, SelvaShapes::CylinderPath, Location, FVector(16.f, 16.f, 10.f), RopeColor);
		}

		void Footprint(const FVector& Extent, float PlaceDistance, float MaxHeightVariation = 40.f, float MaxSlope = 20.f)
		{
			Recipe->FootprintExtent = Extent;
			Recipe->PlaceDistance = PlaceDistance;
			Recipe->MaxHeightVariation = MaxHeightVariation;
			Recipe->MaxSlopeDegrees = MaxSlope;
		}
	};

	// ---------------------------------------------------------------------------------------
	// Recettes par défaut. Repère : X = face avant (vers le joueur qui pose), Z = haut, origine au
	// sol au centre de l'emprise. Les pièces se construisent dans l'ordre : de bas en haut.
	// ---------------------------------------------------------------------------------------

	void AddDefaults(TMap<FName, TObjectPtr<USelvaStructureRecipe>>& Map)
	{
		auto Register = [&Map](FRecipeWriter& W) { Map.Add(W.Recipe->RecipeId, W.Recipe); };

		// Abri en appentis : une faîtière sur deux poteaux, quatre bûches de toit. 7 bûches.
		// (Repli : remplacé par DA_Structure_Abri s'il existe.)
		{
			FRecipeWriter W(TEXT("Abri"), TEXT("Abri"), TEXT("Un toit en appentis pour s'abriter de la pluie."), ESelvaBuildCategory::Shelter, 0);
			W.Log(TEXT("Poteau gauche"), FVector(-70.f, -140.f, -20.f), FVector(-70.f, -140.f, 185.f), 24.f);
			W.Log(TEXT("Poteau droit"), FVector(-70.f, 140.f, -20.f), FVector(-70.f, 140.f, 185.f), 24.f);
			W.Log(TEXT("Faîtière"), FVector(-70.f, -160.f, 180.f), FVector(-70.f, 160.f, 180.f), 26.f);
			for (int32 i = 0; i < 4; ++i)
			{
				const float Y = -105.f + 70.f * i;
				W.Log(*FString::Printf(TEXT("Toit %d"), i + 1), FVector(-85.f, Y, 190.f), FVector(110.f, Y, 5.f), 28.f);
			}
			W.Footprint(FVector(100.f, 155.f, 95.f), 380.f);
			Register(W);
		}

		// Feu de camp : cercle de pierres (gratuit) puis trois bûches en tipi. 3 bûches.
		// (Repli : remplacé par DA_Structure_FeuDeCamp s'il existe.)
		{
			FRecipeWriter W(TEXT("FeuDeCamp"), TEXT("Feu de camp"), TEXT("Éclaire et réchauffe le camp une fois monté."), ESelvaBuildCategory::FireRest, 0);
			W.Recipe->Function = ESelvaStructureFunction::Fire;
			FSelvaStructurePiece& Ring = W.Piece(TEXT("Cercle de pierres"), ESelvaResource::Stone, 0);
			for (int32 i = 0; i < 8; ++i)
			{
				const float A = 2.f * PI * i / 8.f;
				FRecipeWriter::AddShape(Ring, LoadShape(SelvaShapes::SpherePath),
					FTransform(FRotator(0.f, 30.f * i, 0.f), FVector(FMath::Cos(A) * 45.f, FMath::Sin(A) * 45.f, 4.f), FVector(0.22f, 0.18f, 0.14f)), StoneColor, 0.95f);
			}
			for (int32 i = 0; i < 3; ++i)
			{
				const float A = 2.f * PI * i / 3.f;
				W.Log(*FString::Printf(TEXT("Bûche %d"), i + 1), FVector(FMath::Cos(A) * 38.f, FMath::Sin(A) * 38.f, 0.f), FVector(0.f, 0.f, 70.f), 14.f);
			}
			W.Footprint(FVector(60.f, 60.f, 45.f), 250.f);
			Register(W);
		}

		// Mur : six bûches couchées l'une sur l'autre, 3 m de large, 2 m de haut. 6 bûches.
		{
			FRecipeWriter W(TEXT("Mur"), TEXT("Mur en rondins"), TEXT("Six bûches empilées : 3 m de large, 2 m de haut."), ESelvaBuildCategory::WallsFloors, 0);
			for (int32 i = 0; i < 6; ++i)
			{
				const float Z = 17.f + 34.f * i;
				W.Log(*FString::Printf(TEXT("Rondin %d"), i + 1), FVector(0.f, -150.f, Z), FVector(0.f, 150.f, Z), 34.f);
			}
			W.Footprint(FVector(25.f, 150.f, 105.f), 300.f);
			W.Recipe->SnapRole = ESelvaSnapRole::Wall; // sur un bord de fondation, de plancher d'étage, ou sur un mur
			W.Recipe->SnapTopZ = 204.f;
			Register(W);
		}

		// Barricade d'entrée de grotte : dix bûches couchées, 4 m de large, 3,4 m de haut. Ne se pose
		// que sur un emplacement de barricade (ASelvaBarricadeSocket), qui fixe sa place et son angle.
		{
			FRecipeWriter W(TEXT("Barricade"), TEXT("Barricade"), TEXT("Dix bûches en travers d'une entrée de grotte. Se pose sur l'emplacement prévu, à l'entrée."), ESelvaBuildCategory::Defense, 1);
			for (int32 i = 0; i < 10; ++i)
			{
				const float Z = 17.f + 34.f * i;
				W.Log(*FString::Printf(TEXT("Rondin %d"), i + 1), FVector(0.f, -200.f, Z), FVector(0.f, 200.f, Z), 34.f);
			}
			W.Footprint(FVector(25.f, 200.f, 170.f), 450.f);
			W.Recipe->MaxHealth = 400.f; // comme l'usure d'une barricade de grotte
			Register(W);
		}

		// Pieux : une bûche couchée au sol, sept bâtons taillés plantés vers l'avant. Ralentit et
		// canalise les créatures autour d'un camp. 1 bûche, 7 bâtons.
		{
			FRecipeWriter W(TEXT("Pieux"), TEXT("Rangée de pieux"), TEXT("Des bâtons taillés plantés en biais : une haie qui tient les créatures à distance du camp."), ESelvaBuildCategory::Defense, 0);
			W.Log(TEXT("Bûche d'appui"), FVector(-20.f, -170.f, 12.f), FVector(-20.f, 170.f, 12.f), 26.f);
			for (int32 i = 0; i < 7; ++i)
			{
				const float Y = -150.f + 50.f * i;
				W.Stick(*FString::Printf(TEXT("Pieu %d"), i + 1), FVector(-45.f, Y, -15.f), FVector(55.f, Y, 120.f), 9.f);
			}
			W.Footprint(FVector(60.f, 175.f, 70.f), 300.f);
			W.Recipe->Function = ESelvaStructureFunction::Spikes; // blessent les créatures au contact
			Register(W);
		}

		// Plancher : deux lambourdes puis six bûches jointives. 8 bûches.
		{
			FRecipeWriter W(TEXT("Plancher"), TEXT("Plancher"), TEXT("Une plateforme de 2 m sur 3 m, au sec au-dessus de la boue."), ESelvaBuildCategory::WallsFloors, 1);
			W.Log(TEXT("Lambourde gauche"), FVector(-110.f, -120.f, 15.f), FVector(110.f, -120.f, 15.f), 30.f);
			W.Log(TEXT("Lambourde droite"), FVector(-110.f, 120.f, 15.f), FVector(110.f, 120.f, 15.f), 30.f);
			for (int32 i = 0; i < 6; ++i)
			{
				const float X = -80.f + 32.f * i;
				W.Log(*FString::Printf(TEXT("Plancher %d"), i + 1), FVector(X, -150.f, 46.f), FVector(X, 150.f, 46.f), 32.f);
			}
			W.Footprint(FVector(110.f, 150.f, 32.f), 320.f);
			Register(W);
		}

		// Porte : cadre de trois bûches, battant de bâtons qui s'ouvre avec E. 3 bûches, 8 bâtons.
		{
			FRecipeWriter W(TEXT("Porte"), TEXT("Porte"), TEXT("Un cadre en rondins et un battant en bâtons ; E pour ouvrir ou fermer."), ESelvaBuildCategory::WallsFloors, 2);
			W.Recipe->Function = ESelvaStructureFunction::Door;
			W.Recipe->DoorHinge = FVector(0.f, -66.f, 0.f);
			W.Recipe->DoorOpenYaw = -100.f;
			W.Log(TEXT("Montant gauche"), FVector(0.f, -78.f, -10.f), FVector(0.f, -78.f, 245.f), 26.f);
			W.Log(TEXT("Montant droit"), FVector(0.f, 78.f, -10.f), FVector(0.f, 78.f, 245.f), 26.f);
			W.Log(TEXT("Linteau"), FVector(0.f, -100.f, 240.f), FVector(0.f, 100.f, 240.f), 26.f);
			for (int32 i = 0; i < 6; ++i)
			{
				const float Y = -57.f + 22.f * i;
				W.Stick(*FString::Printf(TEXT("Battant %d"), i + 1), FVector(0.f, Y, 8.f), FVector(0.f, Y, 212.f), 10.f).bDoorLeaf = true;
			}
			W.Stick(TEXT("Traverse basse"), FVector(7.f, -64.f, 60.f), FVector(7.f, 58.f, 60.f), 8.f).bDoorLeaf = true;
			W.Stick(TEXT("Traverse haute"), FVector(7.f, -64.f, 165.f), FVector(7.f, 58.f, 165.f), 8.f).bDoorLeaf = true;
			W.Footprint(FVector(22.f, 95.f, 120.f), 300.f);
			W.Recipe->SnapRole = ESelvaSnapRole::Edge;
			Register(W);
		}

		// Couchage : deux longerons, cinq traverses, une litière de branchages. 2 bûches, 7 bâtons.
		{
			FRecipeWriter W(TEXT("Couchage"), TEXT("Couchage"), TEXT("Dormir (E) remplit le sommeil, rend l'endurance et marque un point de repos."), ESelvaBuildCategory::FireRest, 1);
			W.Recipe->Function = ESelvaStructureFunction::Bed;
			W.Log(TEXT("Longeron gauche"), FVector(-105.f, -48.f, 11.f), FVector(105.f, -48.f, 11.f), 22.f);
			W.Log(TEXT("Longeron droit"), FVector(-105.f, 48.f, 11.f), FVector(105.f, 48.f, 11.f), 22.f);
			for (int32 i = 0; i < 5; ++i)
			{
				const float X = -80.f + 40.f * i;
				W.Stick(*FString::Printf(TEXT("Traverse %d"), i + 1), FVector(X, -58.f, 24.f), FVector(X, 58.f, 24.f), 7.f);
			}
			FSelvaStructurePiece& Litter = W.Piece(TEXT("Litière de branchages"), ESelvaResource::Stick, 2);
			FRecipeWriter::AddShape(Litter, LoadShape(SelvaShapes::CubePath), FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, 30.f), FVector(1.9f, 0.86f, 0.08f)), LeafColor);
			W.Footprint(FVector(110.f, 60.f, 25.f), 260.f);
			Register(W);
		}

		// Râtelier à bûches : deux traverses au sol, quatre piquets ; range 12 bûches. 2 bûches, 4 bâtons.
		{
			FRecipeWriter W(TEXT("RatelierBuches"), TEXT("Râtelier à bûches"), TEXT("Range jusqu'à 12 bûches : E pour ranger ou reprendre."), ESelvaBuildCategory::Storage, 0);
			W.Recipe->Function = ESelvaStructureFunction::Storage;
			W.Recipe->StorageResource = ESelvaResource::Log;
			W.Recipe->StorageCapacity = 12;
			W.Recipe->StorageOrigin = FVector(0.f, -32.f, 35.f);
			W.Recipe->StorageStep = FVector(0.f, 32.f, 28.f);
			W.Recipe->StoragePerLayer = 3;
			W.Log(TEXT("Traverse avant"), FVector(45.f, -75.f, 10.f), FVector(45.f, 75.f, 10.f), 20.f);
			W.Log(TEXT("Traverse arrière"), FVector(-45.f, -75.f, 10.f), FVector(-45.f, 75.f, 10.f), 20.f);
			for (int32 i = 0; i < 4; ++i)
			{
				const float X = (i % 2) ? 45.f : -45.f;
				const float Y = (i / 2) ? 64.f : -64.f;
				W.Stick(*FString::Printf(TEXT("Piquet %d"), i + 1), FVector(X, Y, -10.f), FVector(X, Y, 130.f), 9.f);
			}
			W.Footprint(FVector(75.f, 78.f, 65.f), 260.f);
			Register(W);
		}

		// =====================================================================================
		// Construction v2 (specs/construction-v2.md) : modules aimantés, stockages, survie, pièges.
		// =====================================================================================

		// Fondation 3 x 3 m : quatre piliers de pierre, deux sablières, un plancher de planches ligaturé.
		// Pose au sol (tolère 1,2 m de dénivelé) ou contre une autre fondation ; reçoit murs, portails, escalier.
		{
			FRecipeWriter W(TEXT("Fondation"), TEXT("Fondation"), TEXT("Plateforme de 3 x 3 m sur piliers : murs, portails et escaliers s'y accrochent."), ESelvaBuildCategory::WallsFloors, 3);
			for (int32 i = 0; i < 4; ++i)
			{
				const float X = (i % 2) ? 125.f : -125.f;
				const float Y = (i / 2) ? 125.f : -125.f;
				W.Block(*FString::Printf(TEXT("Pilier %d"), i + 1), ESelvaResource::Stone, 2, SelvaShapes::CubePath, FVector(X, Y, 0.f), FVector(45.f, 45.f, 90.f), StoneColor);
			}
			W.Log(TEXT("Sablière gauche"), FVector(-150.f, -125.f, 32.f), FVector(150.f, -125.f, 32.f), 28.f);
			W.Log(TEXT("Sablière droite"), FVector(-150.f, 125.f, 32.f), FVector(150.f, 125.f, 32.f), 28.f);
			for (int32 i = 0; i < 4; ++i)
			{
				W.Block(*FString::Printf(TEXT("Planches %d"), i + 1), ESelvaResource::Stick, 4, SelvaShapes::CubePath,
					FVector(-112.5f + 75.f * i, 0.f, 53.f), FVector(74.f, 300.f, 14.f), PlankColor);
			}
			W.Lashing(TEXT("Ligatures"), FVector(0.f, 0.f, 62.f), 2);
			W.Footprint(FVector(150.f, 150.f, 35.f), 380.f, 120.f, 30.f);
			W.Recipe->SnapRole = ESelvaSnapRole::Foundation;
			W.Recipe->SnapTopZ = 60.f;
			Register(W);
		}

		// Plancher d'étage 3 x 3 m : deux solives et des planches, posé sur le haut des murs.
		{
			FRecipeWriter W(TEXT("PlancherEtage"), TEXT("Plancher d'étage"), TEXT("Se pose sur le haut d'un mur (ou contre un autre plancher) : un étage, ou un toit plat."), ESelvaBuildCategory::WallsFloors, 4);
			W.Log(TEXT("Solive gauche"), FVector(-150.f, -135.f, 12.f), FVector(150.f, -135.f, 12.f), 24.f);
			W.Log(TEXT("Solive droite"), FVector(-150.f, 135.f, 12.f), FVector(150.f, 135.f, 12.f), 24.f);
			for (int32 i = 0; i < 4; ++i)
			{
				W.Block(*FString::Printf(TEXT("Planches %d"), i + 1), ESelvaResource::Stick, 4, SelvaShapes::CubePath,
					FVector(-112.5f + 75.f * i, 0.f, 26.f), FVector(74.f, 300.f, 8.f), PlankColor);
			}
			W.Lashing(TEXT("Ligatures"), FVector(0.f, 0.f, 32.f), 2);
			W.Footprint(FVector(150.f, 150.f, 18.f), 380.f);
			W.Recipe->SnapRole = ESelvaSnapRole::Floor;
			W.Recipe->SnapTopZ = 30.f;
			Register(W);
		}

		// Escalier : sur le dessus d'une fondation, monte de 2,34 m (haut d'un mur + plancher d'étage) en 3 m.
		{
			FRecipeWriter W(TEXT("Escalier"), TEXT("Escalier"), TEXT("Neuf marches sur deux limons, pour monter à l'étage. Se pose sur une fondation, dans le sens voulu."), ESelvaBuildCategory::WallsFloors, 5);
			W.Log(TEXT("Limon gauche"), FVector(-150.f, -62.f, 0.f), FVector(150.f, -62.f, 220.f), 20.f);
			W.Log(TEXT("Limon droit"), FVector(-150.f, 62.f, 0.f), FVector(150.f, 62.f, 220.f), 20.f);
			constexpr int32 Steps = 9;
			for (int32 i = 0; i < Steps; ++i)
			{
				const float Rise = 234.f / Steps;
				const float Depth = 300.f / Steps;
				const float Z = Rise * (i + 1);
				// Marche pleine jusqu'au sol de la fondation : rien ne passe dessous, on ne s'y coince pas.
				W.Block(*FString::Printf(TEXT("Marche %d"), i + 1), ESelvaResource::Stick, 2, SelvaShapes::CubePath,
					FVector(-150.f + Depth * (i + 0.5f), 0.f, Z - 6.f), FVector(Depth, 110.f, 12.f), PlankColor);
			}
			W.Lashing(TEXT("Ligatures"), FVector(0.f, 0.f, 120.f));
			W.Footprint(FVector(150.f, 65.f, 117.f), 380.f);
			W.Recipe->SnapRole = ESelvaSnapRole::Stairs;
			Register(W);
		}

		// Portail : deux montants, un linteau, deux battants de bâtons ligaturés (3 m, la largeur d'un mur).
		{
			FRecipeWriter W(TEXT("Portail"), TEXT("Portail"), TEXT("Grand portail à deux battants, de la largeur d'un mur ; E pour ouvrir ou fermer."), ESelvaBuildCategory::WallsFloors, 6);
			W.Recipe->Function = ESelvaStructureFunction::Door;
			W.Recipe->DoorHinge = FVector(0.f, -138.f, 0.f);
			W.Recipe->DoorOpenYaw = -95.f;
			W.Log(TEXT("Montant gauche"), FVector(0.f, -150.f, -10.f), FVector(0.f, -150.f, 250.f), 28.f);
			W.Log(TEXT("Montant droit"), FVector(0.f, 150.f, -10.f), FVector(0.f, 150.f, 250.f), 28.f);
			W.Log(TEXT("Linteau"), FVector(0.f, -165.f, 245.f), FVector(0.f, 165.f, 245.f), 28.f);
			for (int32 Leaf = 0; Leaf < 2; ++Leaf)
			{
				const float Sign = Leaf == 0 ? -1.f : 1.f;
				for (int32 i = 0; i < 6; ++i)
				{
					const float Y = Sign * (128.f - 22.f * i);
					FSelvaStructurePiece& P = W.Stick(*FString::Printf(TEXT("Battant %s %d"), Leaf == 0 ? TEXT("gauche") : TEXT("droit"), i + 1), FVector(0.f, Y, 6.f), FVector(0.f, Y, 222.f), 11.f);
					P.bDoorLeaf = Leaf == 0;
					P.bDoorLeafRight = Leaf == 1;
				}
			}
			FSelvaStructurePiece& RopeLeft = W.Lashing(TEXT("Ligatures gauche"), FVector(7.f, -75.f, 110.f));
			RopeLeft.bDoorLeaf = true;
			FSelvaStructurePiece& RopeRight = W.Lashing(TEXT("Ligatures droite"), FVector(7.f, 75.f, 110.f));
			RopeRight.bDoorLeafRight = true;
			W.Footprint(FVector(25.f, 150.f, 125.f), 300.f);
			W.Recipe->SnapRole = ESelvaSnapRole::Edge;
			Register(W);
		}

		// Porte-bâtons : un berceau de bâtons ; range 30 bâtons (visibles, couchés en tas).
		{
			FRecipeWriter W(TEXT("PorteBatons"), TEXT("Porte-bâtons"), TEXT("Range jusqu'à 30 bâtons : E pour ranger ou reprendre (5 à la fois)."), ESelvaBuildCategory::Storage, 1);
			W.Recipe->Function = ESelvaStructureFunction::Storage;
			W.Recipe->StorageResource = ESelvaResource::Stick;
			W.Recipe->StorageCapacity = 30;
			W.Recipe->StorageOrigin = FVector(0.f, -36.f, 16.f);
			W.Recipe->StorageStep = FVector(0.f, 8.f, 7.f);
			W.Recipe->StoragePerLayer = 10;
			for (int32 i = 0; i < 4; ++i)
			{
				const float X = (i % 2) ? 40.f : -40.f;
				const float Y = (i / 2) ? 48.f : -48.f;
				W.Stick(*FString::Printf(TEXT("Piquet %d"), i + 1), FVector(X, Y, -10.f), FVector(X, Y, 70.f), 7.f);
			}
			W.Stick(TEXT("Berceau avant"), FVector(40.f, -50.f, 10.f), FVector(40.f, 50.f, 10.f), 7.f);
			W.Stick(TEXT("Berceau arrière"), FVector(-40.f, -50.f, 10.f), FVector(-40.f, 50.f, 10.f), 7.f);
			W.Lashing(TEXT("Ligature"), FVector(40.f, 48.f, 60.f));
			W.Footprint(FVector(55.f, 60.f, 40.f), 260.f);
			Register(W);
		}

		// Porte-pierres : un bac de rondins ; range 30 pierres (visibles, en tas).
		{
			FRecipeWriter W(TEXT("PortePierres"), TEXT("Porte-pierres"), TEXT("Range jusqu'à 30 pierres : E pour ranger ou reprendre (5 à la fois)."), ESelvaBuildCategory::Storage, 2);
			W.Recipe->Function = ESelvaStructureFunction::Storage;
			W.Recipe->StorageResource = ESelvaResource::Stone;
			W.Recipe->StorageCapacity = 30;
			W.Recipe->StorageOrigin = FVector(-30.f, -50.f, 22.f);
			W.Recipe->StorageStep = FVector(12.f, 20.f, 14.f);
			W.Recipe->StoragePerLayer = 6;
			W.Log(TEXT("Rondin avant"), FVector(55.f, -75.f, 12.f), FVector(55.f, 75.f, 12.f), 24.f);
			W.Log(TEXT("Rondin arrière"), FVector(-55.f, -75.f, 12.f), FVector(-55.f, 75.f, 12.f), 24.f);
			W.Stick(TEXT("Côté gauche"), FVector(-55.f, -72.f, 26.f), FVector(55.f, -72.f, 26.f), 8.f);
			W.Stick(TEXT("Côté droit"), FVector(-55.f, 72.f, 26.f), FVector(55.f, 72.f, 26.f), 8.f);
			W.Footprint(FVector(68.f, 78.f, 40.f), 260.f);
			Register(W);
		}

		// Coffre : caisse de bâtons ligaturés sur un rondin ; objets partagés par tous (60 kg).
		{
			FRecipeWriter W(TEXT("Coffre"), TEXT("Coffre"), TEXT("Caisse commune de 60 kg : E range l'objet choisi, Ctrl+E reprend tout. Partagée entre tous les joueurs."), ESelvaBuildCategory::Storage, 3);
			W.Recipe->Function = ESelvaStructureFunction::Chest;
			W.Recipe->ContainerCapacity = 60.f;
			W.Log(TEXT("Socle"), FVector(0.f, -55.f, 10.f), FVector(0.f, 55.f, 10.f), 20.f);
			W.Block(TEXT("Fond et côtés"), ESelvaResource::Stick, 6, SelvaShapes::CubePath, FVector(0.f, 0.f, 45.f), FVector(70.f, 110.f, 50.f), PlankColor);
			W.Block(TEXT("Couvercle"), ESelvaResource::Stick, 4, SelvaShapes::CubePath, FVector(0.f, 0.f, 74.f), FVector(76.f, 116.f, 8.f), StickColor);
			W.Lashing(TEXT("Ligatures"), FVector(38.f, 0.f, 60.f));
			W.Footprint(FVector(40.f, 60.f, 40.f), 240.f);
			Register(W);
		}

		// Séchoir à viande : deux montants, une perche, six morceaux ; séchée, la viande ne pourrit plus.
		{
			FRecipeWriter W(TEXT("Sechoir"), TEXT("Séchoir à viande"), TEXT("Six morceaux de viande ou de poisson crus : séchés, ils ne pourrissent plus jamais."), ESelvaBuildCategory::FireRest, 2);
			W.Recipe->Function = ESelvaStructureFunction::DryingRack;
			W.Recipe->ContainerCapacity = 6.f;
			W.Stick(TEXT("Montant gauche"), FVector(0.f, -100.f, -10.f), FVector(0.f, -100.f, 150.f), 9.f);
			W.Stick(TEXT("Montant droit"), FVector(0.f, 100.f, -10.f), FVector(0.f, 100.f, 150.f), 9.f);
			W.Stick(TEXT("Perche"), FVector(0.f, -110.f, 142.f), FVector(0.f, 110.f, 142.f), 7.f);
			W.Lashing(TEXT("Ligatures"), FVector(0.f, -100.f, 142.f), 2);
			W.Footprint(FVector(30.f, 110.f, 75.f), 260.f);
			Register(W);
		}

		// Récupérateur d'eau de pluie : un bassin de pierres, un entonnoir de feuilles sur quatre pieds.
		{
			FRecipeWriter W(TEXT("Recuperateur"), TEXT("Récupérateur d'eau"), TEXT("Recueille la pluie (lentement par beau temps) : E remplit la gourde, Ctrl+E pour boire."), ESelvaBuildCategory::FireRest, 3);
			W.Recipe->Function = ESelvaStructureFunction::WaterCollector;
			W.Recipe->ContainerCapacity = 6.f;
			W.Block(TEXT("Bassin"), ESelvaResource::Stone, 4, SelvaShapes::CylinderPath, FVector(0.f, 0.f, 8.f), FVector(95.f, 95.f, 16.f), StoneColor);
			for (int32 i = 0; i < 4; ++i)
			{
				const float X = (i % 2) ? 55.f : -55.f;
				const float Y = (i / 2) ? 55.f : -55.f;
				W.Stick(*FString::Printf(TEXT("Pied %d"), i + 1), FVector(X, Y, 0.f), FVector(X, Y, 120.f), 7.f);
			}
			W.Block(TEXT("Entonnoir de feuilles"), ESelvaResource::Stick, 2, SelvaShapes::ConePath, FVector(0.f, 0.f, 105.f), FVector(150.f, 150.f, 40.f), LeafColor, FRotator(180.f, 0.f, 0.f));
			W.Lashing(TEXT("Ligatures"), FVector(55.f, 55.f, 115.f));
			W.Footprint(FVector(75.f, 75.f, 65.f), 260.f);
			Register(W);
		}

		// Muret de roches : deux rangs de roches portées à bras, calés aux cailloux. 6 roches, 10 cailloux.
		// Formes provisoires (sphères grises aplaties) en attendant les vrais rochers.
		{
			FRecipeWriter W(TEXT("MuretRoches"), TEXT("Muret de roches"), TEXT("Deux rangs de roches calés aux cailloux : un muret bas et très solide, que le feu n'attaque pas. Les roches se portent à deux mains, deux par voyage."), ESelvaBuildCategory::Defense, 5);
			for (int32 Row = 0; Row < 2; ++Row)
			{
				for (int32 i = 0; i < 3; ++i)
				{
					const float Y = Row ? -70.f + 70.f * i : -80.f + 80.f * i;
					W.Block(*FString::Printf(TEXT("Roche %d"), Row * 3 + i + 1), ESelvaResource::Rock, 1, SelvaShapes::SpherePath,
						FVector(0.f, Y, Row ? 62.f : 22.f), FVector(70.f, 78.f, Row ? 46.f : 52.f), StoneColor, FRotator(0.f, 20.f * i, 0.f));
				}
				W.Block(*FString::Printf(TEXT("Calage %d"), Row + 1), ESelvaResource::Pebble, Row ? 4 : 6, SelvaShapes::CubePath,
					FVector(0.f, 0.f, Row ? 86.f : 44.f), FVector(50.f, 220.f, 8.f), FLinearColor(0.47f, 0.45f, 0.41f));
			}
			W.Footprint(FVector(45.f, 125.f, 50.f), 300.f);
			Register(W);
		}

		// Foyer de roches : quatre roches en cercle, une bordure de cailloux, trois bûches en tipi.
		// Un feu de camp plus solide (il résiste mieux aux coups), même usage.
		{
			FRecipeWriter W(TEXT("FoyerRoches"), TEXT("Foyer de roches"), TEXT("Un feu entouré de roches et de cailloux : cuit, éclaire et réchauffe comme un feu de camp, mais tient bien mieux sous les coups."), ESelvaBuildCategory::FireRest, 4);
			W.Recipe->Function = ESelvaStructureFunction::Fire;
			for (int32 i = 0; i < 4; ++i)
			{
				const float A = 2.f * PI * i / 4.f + PI / 4.f;
				W.Block(*FString::Printf(TEXT("Roche %d"), i + 1), ESelvaResource::Rock, 1, SelvaShapes::SpherePath,
					FVector(FMath::Cos(A) * 62.f, FMath::Sin(A) * 62.f, 14.f), FVector(48.f, 40.f, 30.f), StoneColor, FRotator(0.f, 45.f + 90.f * i, 0.f));
			}
			FSelvaStructurePiece& Border = W.Piece(TEXT("Bordure de cailloux"), ESelvaResource::Pebble, 8);
			for (int32 i = 0; i < 8; ++i)
			{
				const float A = 2.f * PI * i / 8.f;
				FRecipeWriter::AddShape(Border, LoadShape(SelvaShapes::SpherePath),
					FTransform(FRotator(0.f, 30.f * i, 0.f), FVector(FMath::Cos(A) * 44.f, FMath::Sin(A) * 44.f, 3.f), FVector(0.1f, 0.08f, 0.06f)), FLinearColor(0.47f, 0.45f, 0.41f), 0.95f);
			}
			for (int32 i = 0; i < 3; ++i)
			{
				const float A = 2.f * PI * i / 3.f;
				W.Log(*FString::Printf(TEXT("Bûche %d"), i + 1), FVector(FMath::Cos(A) * 32.f, FMath::Sin(A) * 32.f, 0.f), FVector(0.f, 0.f, 70.f), 14.f);
			}
			W.Footprint(FVector(85.f, 85.f, 45.f), 260.f);
			Register(W);
		}

		// Collet : un arceau de bâtons et un nœud coulant ; prend le petit gibier.
		{
			FRecipeWriter W(TEXT("Collet"), TEXT("Collet"), TEXT("Prend le petit gibier qui passe dessus. Se réarme avec un bâton (E)."), ESelvaBuildCategory::Defense, 2);
			W.Recipe->Function = ESelvaStructureFunction::Trap;
			W.Recipe->TrapKind = ESelvaTrapKind::Snare;
			W.Recipe->bWalkThrough = true;
			W.Stick(TEXT("Arceau gauche"), FVector(0.f, -40.f, -5.f), FVector(0.f, -20.f, 60.f), 5.f);
			W.Stick(TEXT("Arceau droit"), FVector(0.f, 40.f, -5.f), FVector(0.f, 20.f, 60.f), 5.f);
			W.Lashing(TEXT("Nœud coulant"), FVector(0.f, 0.f, 25.f));
			W.Footprint(FVector(50.f, 50.f, 35.f), 240.f);
			Register(W);
		}

		// Pieux à ressort : une bûche, cinq pieux et une corde tendue ; frappe gibier et créatures.
		{
			FRecipeWriter W(TEXT("PiegeRessort"), TEXT("Pieux à ressort"), TEXT("Une rangée de pieux qui se détend sur ce qui passe : gros dégâts. Se réarme avec un bâton (E)."), ESelvaBuildCategory::Defense, 3);
			W.Recipe->Function = ESelvaStructureFunction::Trap;
			W.Recipe->TrapKind = ESelvaTrapKind::SpringSpike;
			W.Recipe->bWalkThrough = true;
			W.Log(TEXT("Bûche"), FVector(-60.f, -80.f, 12.f), FVector(-60.f, 80.f, 12.f), 24.f);
			for (int32 i = 0; i < 5; ++i)
			{
				const float Y = -64.f + 32.f * i;
				W.Stick(*FString::Printf(TEXT("Pieu %d"), i + 1), FVector(-60.f, Y, 20.f), FVector(40.f, Y, 30.f), 6.f);
			}
			W.Lashing(TEXT("Corde tendue"), FVector(-60.f, 0.f, 30.f));
			W.Footprint(FVector(80.f, 85.f, 40.f), 260.f);
			Register(W);
		}

		// Piège à mutant : une cage de rondins sans fond ; la créature qui y entre reste prise 10 s et souffre.
		{
			FRecipeWriter W(TEXT("PiegeMutant"), TEXT("Piège à mutant"), TEXT("Cage de rondins : un Greffé qui y entre est immobilisé et blessé. Se réarme avec une corde (E)."), ESelvaBuildCategory::Defense, 4);
			W.Recipe->Function = ESelvaStructureFunction::Trap;
			W.Recipe->TrapKind = ESelvaTrapKind::MutantCage;
			W.Recipe->bWalkThrough = true;
			for (int32 i = 0; i < 4; ++i)
			{
				const float X = (i % 2) ? 110.f : -110.f;
				const float Y = (i / 2) ? 110.f : -110.f;
				W.Log(*FString::Printf(TEXT("Poteau %d"), i + 1), FVector(X, Y, -10.f), FVector(X, Y, 200.f), 22.f);
			}
			for (int32 i = 0; i < 4; ++i)
			{
				const FVector A = FRotator(0.f, 90.f * i, 0.f).RotateVector(FVector(110.f, -120.f, 195.f));
				const FVector B = FRotator(0.f, 90.f * i, 0.f).RotateVector(FVector(110.f, 120.f, 195.f));
				W.Stick(*FString::Printf(TEXT("Traverse %d"), i + 1), A, B, 9.f);
			}
			W.Lashing(TEXT("Déclencheur"), FVector(0.f, 0.f, 190.f), 3);
			W.Footprint(FVector(120.f, 120.f, 100.f), 320.f);
			Register(W);
		}
	}

	/** Métadonnées des assets existants créés avant le livre (RecipeId vide). */
	void ApplyKnownAssetMeta(USelvaStructureRecipe* Recipe)
	{
		if (!Recipe->RecipeId.IsNone())
		{
			return; // asset déjà renseigné : il fait foi
		}
		const FName Id = Recipe->GetRecipeId();
		if (Id == TEXT("FeuDeCamp"))
		{
			Recipe->Category = ESelvaBuildCategory::FireRest;
			Recipe->Function = ESelvaStructureFunction::Fire;
			Recipe->SortOrder = 0;
			if (Recipe->Description.IsEmpty())
			{
				Recipe->Description = FText::FromString(TEXT("Éclaire et réchauffe le camp une fois monté."));
			}
		}
		else if (Id == TEXT("Abri"))
		{
			Recipe->Category = ESelvaBuildCategory::Shelter;
			if (Recipe->Description.IsEmpty())
			{
				Recipe->Description = FText::FromString(TEXT("Un toit en rondins pour s'abriter de la pluie."));
			}
		}
	}

	void BuildCatalog()
	{
		FCatalog& C = Catalog();
		if (C.bBuilt)
		{
			return;
		}
		C.bBuilt = true;
		AddDefaults(C.ById);

		// Les Data Assets du projet remplacent les recettes en code de même identifiant.
		IAssetRegistry& Registry = FAssetRegistryModule::GetRegistry();
		TArray<FAssetData> Assets;
		Registry.GetAssetsByClass(USelvaStructureRecipe::StaticClass()->GetClassPathName(), Assets, true);
		for (const FAssetData& Asset : Assets)
		{
			if (USelvaStructureRecipe* Loaded = Cast<USelvaStructureRecipe>(Asset.GetAsset()))
			{
				Loaded->AddToRoot();
				ApplyKnownAssetMeta(Loaded);
				C.ById.Add(Loaded->GetRecipeId(), Loaded);
			}
		}

		for (const TPair<FName, TObjectPtr<USelvaStructureRecipe>>& Pair : C.ById)
		{
			if (Pair.Value && Pair.Value->Pieces.Num() > 0)
			{
				C.Sorted.Add(Pair.Value);
			}
		}
		C.Sorted.Sort([](const USelvaStructureRecipe& A, const USelvaStructureRecipe& B)
		{
			if (A.Category != B.Category)
			{
				return A.Category < B.Category;
			}
			if (A.SortOrder != B.SortOrder)
			{
				return A.SortOrder < B.SortOrder;
			}
			return A.GetRecipeId().LexicalLess(B.GetRecipeId());
		});
		FString Names;
		for (const USelvaStructureRecipe* Recipe : C.Sorted)
		{
			Names += FString::Printf(TEXT(" %s%s"), *Recipe->GetRecipeId().ToString(), Recipe->GetOutermost() == GetTransientPackage() ? TEXT("") : TEXT("(asset)"));
		}
		UE_LOG(LogSelva, Log, TEXT("Catalogue de construction : %d recette(s) :%s"), C.Sorted.Num(), *Names);
	}
}

namespace SelvaBuild
{
	USelvaStructureRecipe* Find(FName RecipeId)
	{
		BuildCatalog();
		const TObjectPtr<USelvaStructureRecipe>* Found = Catalog().ById.Find(RecipeId);
		return Found ? Found->Get() : nullptr;
	}

	const TArray<USelvaStructureRecipe*>& GetAll()
	{
		BuildCatalog();
		return Catalog().Sorted;
	}

	void GetCategory(ESelvaBuildCategory Category, TArray<USelvaStructureRecipe*>& Out)
	{
		for (USelvaStructureRecipe* Recipe : GetAll())
		{
			if (Recipe->Category == Category)
			{
				Out.Add(Recipe);
			}
		}
	}

	FString GetCategoryName(ESelvaBuildCategory Category)
	{
		switch (Category)
		{
		case ESelvaBuildCategory::Shelter: return TEXT("Abris");
		case ESelvaBuildCategory::WallsFloors: return TEXT("Murs et sols");
		case ESelvaBuildCategory::FireRest: return TEXT("Feu et repos");
		case ESelvaBuildCategory::Storage: return TEXT("Stockage");
		case ESelvaBuildCategory::Defense: return TEXT("Défenses");
		default: return TEXT("?");
		}
	}

	UStaticMesh* GetLogMesh()
	{
		static TWeakObjectPtr<UStaticMesh> Cached;
		static bool bSearched = false;
		if (!bSearched || !Cached.IsValid())
		{
			bSearched = true;
			UStaticMesh* Mesh = nullptr;
			for (const TCHAR* Path : LogModelPaths)
			{
				if (!Mesh && FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(FString(Path))))
				{
					Mesh = LoadObject<UStaticMesh>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
				}
			}
			Cached = Mesh ? Mesh : LoadShape(SelvaShapes::CylinderPath);
		}
		return Cached.Get();
	}

	FTransform FitAlong(const UStaticMesh* Mesh, const FVector& Start, const FVector& End, float Diameter)
	{
		const FVector Segment = End - Start;
		const float Length = FMath::Max(1.f, Segment.Size());
		const FVector Direction = Segment.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
		const FBox Box = Mesh ? Mesh->GetBoundingBox() : FBox(FVector(-50.f), FVector(50.f));
		const FVector Size = Box.GetSize().ComponentMax(FVector(0.01f));

		// Axe long du maillage (Z si égalité, comme le cylindre du moteur).
		int32 Long = 2;
		if (Size.X > Size[Long] * 1.05f) { Long = 0; }
		if (Size.Y > Size[Long] * 1.05f) { Long = 1; }
		FVector Scale;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			Scale[Axis] = (Axis == Long ? Length : Diameter) / Size[Axis];
		}
		FVector LongAxis = FVector::ZeroVector;
		LongAxis[Long] = 1.f;
		const FQuat Rotation = FQuat::FindBetweenNormals(LongAxis, Direction);
		const FVector Center = (Start + End) * 0.5f;
		const FVector Location = Center - Rotation.RotateVector(Box.GetCenter() * Scale);
		return FTransform(Rotation, Location, Scale);
	}

	bool IsBasicShape(const UStaticMesh* Mesh)
	{
		return !Mesh || Mesh->GetPathName().StartsWith(TEXT("/Engine/BasicShapes/"));
	}

	void ApplyLook(UPrimitiveComponent* Component, const UStaticMesh* Mesh, const FLinearColor& Color, float Roughness)
	{
		if (!Component)
		{
			return;
		}
		if (IsBasicShape(Mesh))
		{
			SelvaShapes::ApplyColor(Component, Color, Roughness);
		}
		else if (UStaticMeshComponent* MeshComponent = Cast<UStaticMeshComponent>(Component))
		{
			MeshComponent->EmptyOverrideMaterials();
		}
	}
}
