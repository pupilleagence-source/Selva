// Selva - définitions d'objets et catalogue.

#include "SelvaItemDefinition.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/StaticMesh.h"
#include "SelvaPropVisuals.h"
#include "SelvaShapes.h"

UStaticMesh* USelvaItemDefinition::LoadMesh() const
{
	if (!WorldMesh.IsNull())
	{
		if (UStaticMesh* Mesh = WorldMesh.LoadSynchronous())
		{
			return Mesh;
		}
	}
	return LoadObject<UStaticMesh>(nullptr, FallbackShapePath.IsEmpty() ? SelvaShapes::CubePath : *FallbackShapePath);
}

namespace
{
	TMap<FName, TObjectPtr<USelvaItemDefinition>>& ItemCatalog()
	{
		static TMap<FName, TObjectPtr<USelvaItemDefinition>> Map;
		return Map;
	}

	USelvaItemDefinition* MakeDefault(FName Id, const TCHAR* Name, const TCHAR* Desc, ESelvaItemCategory Category,
		float Weight, const TCHAR* Shape, FVector Scale, FLinearColor Color)
	{
		USelvaItemDefinition* Def = NewObject<USelvaItemDefinition>(GetTransientPackage(), *FString::Printf(TEXT("SelvaItem_%s"), *Id.ToString()));
		Def->AddToRoot();
		Def->ItemId = Id;
		Def->DisplayName = FText::FromString(Name);
		Def->Description = FText::FromString(Desc);
		Def->Category = Category;
		Def->Weight = Weight;
		Def->FallbackShapePath = Shape;
		Def->WorldScale = Scale;
		Def->WorldColor = Color;
		return Def;
	}

	void BuildItemCatalog()
	{
		TMap<FName, TObjectPtr<USelvaItemDefinition>>& Map = ItemCatalog();
		if (Map.Num() > 0)
		{
			return;
		}
		using namespace SelvaItems;
		auto Add = [&Map](USelvaItemDefinition* Def) { Map.Add(Def->ItemId, Def); return Def; };
		const FLinearColor Wood(0.35f, 0.22f, 0.12f);

		Add(MakeDefault(Ids::Log, TEXT("Bûche"), TEXT("Portée à bras, deux au maximum."), ESelvaItemCategory::Resource, 0.f,
			SelvaShapes::CylinderPath, FVector(0.25f, 0.25f, 1.f), Wood))->bCarriedInHands = true;
		// Pierre et caillou : rochers du Rain Forest Pack s'il est installé (hors git), sinon sphère grise.
		USelvaItemDefinition* StoneDef = Add(MakeDefault(Ids::Stone, TEXT("Pierre"), TEXT("Pour construire et fabriquer."), ESelvaItemCategory::Resource, 1.f,
			SelvaShapes::SpherePath, FVector(0.18f, 0.15f, 0.12f), FLinearColor(0.4f, 0.4f, 0.42f)));
		StoneDef->WorldMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/RainforestPack/Meshes/Rocks/SM_Stone01_Moss.SM_Stone01_Moss")));
		StoneDef->WorldMeshFitSize = 20.f;
		USelvaItemDefinition* PebbleDef = Add(MakeDefault(Ids::Pebble, TEXT("Caillou"), TEXT("Petit et léger : pour caler un muret, border un foyer, tailler des pointes."), ESelvaItemCategory::Resource, 0.15f,
			SelvaShapes::SpherePath, FVector(0.08f, 0.07f, 0.05f), FLinearColor(0.47f, 0.45f, 0.41f)));
		PebbleDef->WorldMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/RainforestPack/Meshes/Rocks/SM_Stone01_Moss.SM_Stone01_Moss")));
		PebbleDef->WorldMeshFitSize = 8.f;
		Add(MakeDefault(Ids::Stick, TEXT("Bâton"), TEXT("Pour construire et fabriquer."), ESelvaItemCategory::Resource, 0.3f,
			SelvaShapes::CylinderPath, FVector(0.04f, 0.04f, 0.8f), Wood));

		USelvaItemDefinition* Def = Add(MakeDefault(Ids::Berries, TEXT("Baies"), TEXT("Calment un peu la faim et la soif."), ESelvaItemCategory::Food, 0.05f,
			SelvaShapes::SpherePath, FVector(0.08f), FLinearColor(0.5f, 0.05f, 0.25f)));
		Def->FoodValue = 8.f; Def->WaterValue = 3.f; Def->bConsumedOnUse = true;
		Def = Add(MakeDefault(Ids::Meat, TEXT("Viande cuite"), TEXT("Nourrissante."), ESelvaItemCategory::Food, 0.4f,
			SelvaShapes::CubePath, FVector(0.15f, 0.1f, 0.05f), FLinearColor(0.45f, 0.2f, 0.1f)));
		Def->FoodValue = 35.f; Def->bConsumedOnUse = true; // cuite : ne pourrit plus
		Def = Add(MakeDefault(Ids::RawMeat, TEXT("Viande crue"), TEXT("À cuire au feu. Pourrit après un jour et une nuit."), ESelvaItemCategory::Food, 0.4f,
			SelvaShapes::CubePath, FVector(0.15f, 0.1f, 0.05f), FLinearColor(0.7f, 0.15f, 0.15f)));
		Def->bSpoils = true; Def->SpoilsInto = Ids::SpoiledMeat; Def->CookedVersion = Ids::Meat; Def->BurntVersion = Ids::BurntMeat;
		Def->CookSeconds = 40.f; Def->BurnSeconds = 30.f;
		Def = Add(MakeDefault(Ids::BurntMeat, TEXT("Viande brûlée"), TEXT("Carbonisée, mais ça cale un peu."), ESelvaItemCategory::Food, 0.3f,
			SelvaShapes::CubePath, FVector(0.14f, 0.09f, 0.045f), FLinearColor(0.06f, 0.05f, 0.04f)));
		Def->FoodValue = 10.f; Def->bConsumedOnUse = true;
		// Séchée au séchoir (construction v2) : légère, ne pourrit jamais.
		Def = Add(MakeDefault(Ids::DriedMeat, TEXT("Viande séchée"), TEXT("Séchée au séchoir : ne pourrit jamais."), ESelvaItemCategory::Food, 0.2f,
			SelvaShapes::CubePath, FVector(0.14f, 0.08f, 0.03f), FLinearColor(0.35f, 0.14f, 0.08f)));
		Def->FoodValue = 28.f; Def->bConsumedOnUse = true;
		Add(MakeDefault(Ids::SpoiledMeat, TEXT("Viande avariée"), TEXT("Immangeable."), ESelvaItemCategory::Resource, 0.4f,
			SelvaShapes::CubePath, FVector(0.15f, 0.1f, 0.05f), FLinearColor(0.3f, 0.35f, 0.15f)));
		Def = Add(MakeDefault(Ids::Water, TEXT("Bouteille d'eau"), TEXT("Désaltère."), ESelvaItemCategory::Drink, 1.f,
			SelvaShapes::CylinderPath, FVector(0.07f, 0.07f, 0.22f), FLinearColor(0.3f, 0.6f, 0.95f)));
		Def->WaterValue = 40.f; Def->bConsumedOnUse = true;
		Def = Add(MakeDefault(Ids::Meds, TEXT("Médicaments"), TEXT("Soignent les blessures."), ESelvaItemCategory::Medicine, 0.2f,
			SelvaShapes::CubePath, FVector(0.1f, 0.06f, 0.04f), FLinearColor(0.9f, 0.9f, 0.9f)));
		Def->HealValue = 40.f; Def->bConsumedOnUse = true;

		Add(MakeDefault(Ids::Ammo, TEXT("Munitions de pistolet"), TEXT("Pour le pistolet."), ESelvaItemCategory::Ammo, 0.02f,
			SelvaShapes::CubePath, FVector(0.08f, 0.05f, 0.05f), FLinearColor(0.7f, 0.6f, 0.2f)));
		Add(MakeDefault(Ids::Arrow, TEXT("Flèche"), TEXT("Pour l'arc."), ESelvaItemCategory::Ammo, 0.03f,
			SelvaShapes::CylinderPath, FVector(0.01f, 0.01f, 0.7f), Wood));
		Add(MakeDefault(Ids::Battery, TEXT("Pile"), TEXT("Alimente la lampe et les appareils."), ESelvaItemCategory::Battery, 0.1f,
			SelvaShapes::CylinderPath, FVector(0.03f, 0.03f, 0.08f), FLinearColor(0.15f, 0.15f, 0.15f)));
		Add(MakeDefault(Ids::Axe, TEXT("Hache"), TEXT("Arme et outil."), ESelvaItemCategory::Weapon, 2.f,
			SelvaShapes::CubePath, FVector(0.05f, 0.2f, 0.6f), FLinearColor(0.5f, 0.5f, 0.55f)));

		// Équipement de départ : sans poids, gardé à la mort.
		const struct { FName Id; const TCHAR* Name; const TCHAR* Desc; ESelvaItemCategory Cat; FVector Scale; FLinearColor Color; } Starter[] = {
			{ Ids::Lighter, TEXT("Briquet"), TEXT("Allume les feux."), ESelvaItemCategory::Resource, FVector(0.03f, 0.015f, 0.06f), FLinearColor(0.8f, 0.2f, 0.1f) },
			{ Ids::Knife, TEXT("Couteau"), TEXT("Arme et outil de base."), ESelvaItemCategory::Weapon, FVector(0.02f, 0.04f, 0.25f), FLinearColor(0.6f, 0.6f, 0.65f) },
			{ Ids::Gps, TEXT("GPS"), TEXT("Affiche le cap et la distance du couchage."), ESelvaItemCategory::Resource, FVector(0.06f, 0.02f, 0.1f), FLinearColor(0.9f, 0.8f, 0.1f) },
		};
		for (const auto& S : Starter)
		{
			Def = Add(MakeDefault(S.Id, S.Name, S.Desc, S.Cat, 0.f, SelvaShapes::CubePath, S.Scale, S.Color));
			Def->bStarterGear = true;
			Def->bUnique = true;
		}
		// GPS : M (ou Q dans le sac) le lève dans la main gauche ; on marche en le regardant.
		Map[Ids::Gps]->bActivatable = true;
		Map[Ids::Gps]->Description = FText::FromString(TEXT("Carte de l'île autour de toi, coéquipiers et marqueurs. M : le lever dans la main gauche ; M maintenue : carte détaillée."));
		// Briquet : Q le tient allumé dans la main gauche, petite lumière pour la nuit.
		Map[Ids::Lighter]->bActivatable = true;
		Map[Ids::Lighter]->Description = FText::FromString(TEXT("Allume les feux et la torche. Q : le tenir allumé, une petite flamme pour y voir la nuit."));

		// Quatre pièces uniques, à examiner (le motif de chaque face reste à dessiner).
		const FName Coins[] = { Ids::Coin1, Ids::Coin2, Ids::Coin3, Ids::Coin4 };
		const FLinearColor CoinColors[] = { FLinearColor(0.85f, 0.65f, 0.2f), FLinearColor(0.75f, 0.75f, 0.78f),
			FLinearColor(0.7f, 0.4f, 0.2f), FLinearColor(0.2f, 0.45f, 0.35f) };
		for (int32 i = 0; i < 4; ++i)
		{
			Def = Add(MakeDefault(Coins[i], *FString::Printf(TEXT("Pièce ancienne %d/4"), i + 1),
				TEXT("Une pièce gravée de symboles inconnus. I pour l'examiner."), ESelvaItemCategory::Collectible, 0.01f,
				SelvaShapes::CylinderPath, FVector(0.04f, 0.04f, 0.004f), CoinColors[i]));
			Def->bUnique = true;
			Def->bInspectable = true;
		}

		// --- Matériaux de fabrication (USelvaCraftingComponent, recettes SelvaCrafting) ---------------
		const FLinearColor Green(0.2f, 0.35f, 0.12f);
		Add(MakeDefault(Ids::Vine, TEXT("Liane"), TEXT("Souple et solide : sert à lier."), ESelvaItemCategory::Resource, 0.2f,
			SelvaShapes::CylinderPath, FVector(0.02f, 0.02f, 0.9f), Green));
		// Feuilles : laissées par les fougères, grandes plantes et arbustes coupés (couvrir un abri, un couchage).
		Add(MakeDefault(Ids::Leaf, TEXT("Feuilles"), TEXT("De larges feuilles de la forêt : pour couvrir un abri ou un couchage."), ESelvaItemCategory::Resource, 0.05f,
			SelvaShapes::CubePath, FVector(0.3f, 0.18f, 0.01f), FLinearColor(0.12f, 0.3f, 0.08f)));
		Add(MakeDefault(Ids::Bone, TEXT("Os"), TEXT("Dur et tranchant une fois brisé."), ESelvaItemCategory::Resource, 0.3f,
			SelvaShapes::CylinderPath, FVector(0.04f, 0.04f, 0.3f), FLinearColor(0.85f, 0.82f, 0.7f)));
		// --- Outils de grotte : ouvrent les verrous (ASelvaGate). Trouvables, uniques, gardés dans le sac. ---
		{
			const FLinearColor Steel(0.45f, 0.46f, 0.5f);
			const struct { FName Id; const TCHAR* Name; const TCHAR* Desc; float Weight; const TCHAR* Shape; FVector Scale; FLinearColor Color; } CaveTools[] = {
				{ Ids::Pickaxe, TEXT("Pioche"), TEXT("Abat les murs fragiles des grottes et dégage les éboulis."), 3.f, SelvaShapes::CubePath, FVector(0.5f, 0.05f, 0.8f), Steel },
				{ Ids::IceAxe, TEXT("Piolet"), TEXT("Pour grimper les parois de calcite des puits."), 0.8f, SelvaShapes::CubePath, FVector(0.25f, 0.03f, 0.5f), FLinearColor(0.8f, 0.3f, 0.1f) },
				{ Ids::OxygenTank, TEXT("Bouteille d'oxygène et tuba"), TEXT("Trois minutes sous l'eau : de quoi passer un siphon noyé."), 4.f, SelvaShapes::CylinderPath, FVector(0.14f, 0.14f, 0.45f), FLinearColor(0.85f, 0.75f, 0.1f) },
				{ Ids::BigOxygenTank, TEXT("Grande bouteille d'oxygène"), TEXT("Pour les longues galeries noyées."), 9.f, SelvaShapes::CylinderPath, FVector(0.18f, 0.18f, 0.65f), FLinearColor(0.15f, 0.35f, 0.75f) },
			};
			for (const auto& T : CaveTools)
			{
				Def = Add(MakeDefault(T.Id, T.Name, T.Desc, ESelvaItemCategory::Tool, T.Weight, T.Shape, T.Scale, T.Color));
				Def->bUnique = true;
			}
		}
		Add(MakeDefault(Ids::Hide, TEXT("Peau"), TEXT("Peau d'animal, prise au dépeçage. Pour de futurs vêtements, sacs et abris."), ESelvaItemCategory::Resource, 0.6f,
			SelvaShapes::CubePath, FVector(0.3f, 0.25f, 0.02f), FLinearColor(0.45f, 0.32f, 0.2f)));
		Add(MakeDefault(Ids::Cloth, TEXT("Tissu"), TEXT("Lambeau de toile : bandages, torches."), ESelvaItemCategory::Resource, 0.1f,
			SelvaShapes::CubePath, FVector(0.25f, 0.2f, 0.01f), FLinearColor(0.6f, 0.55f, 0.45f)));
		Def = Add(MakeDefault(Ids::Coconut, TEXT("Noix de coco"), TEXT("Se boit et se mange. Vide, elle fait une gourde."), ESelvaItemCategory::Food, 0.8f,
			SelvaShapes::SpherePath, FVector(0.15f), FLinearColor(0.35f, 0.22f, 0.1f)));
		Def->FoodValue = 6.f; Def->WaterValue = 12.f; Def->bConsumedOnUse = true;
		Add(MakeDefault(Ids::Rope, TEXT("Corde"), TEXT("Lianes tressées."), ESelvaItemCategory::Resource, 0.3f,
			SelvaShapes::CylinderPath, FVector(0.12f, 0.12f, 0.06f), FLinearColor(0.45f, 0.38f, 0.2f)));

		// --- Objets fabriqués -------------------------------------------------------------------
		Add(MakeDefault(Ids::Spear, TEXT("Lance"), TEXT("Pointe de pierre. Pour chasser, pêcher et se défendre."), ESelvaItemCategory::Weapon, 1.5f,
			SelvaShapes::CylinderPath, FVector(0.03f, 0.03f, 1.8f), Wood));
		Add(MakeDefault(Ids::Bow, TEXT("Arc artisanal"), TEXT("Tire des flèches."), ESelvaItemCategory::Weapon, 1.f,
			SelvaShapes::CylinderPath, FVector(0.03f, 0.03f, 1.3f), Wood));
		Add(MakeDefault(Ids::BoneArrow, TEXT("Flèche en os"), TEXT("Pointe en os : plus de dégâts."), ESelvaItemCategory::Ammo, 0.04f,
			SelvaShapes::CylinderPath, FVector(0.01f, 0.01f, 0.7f), FLinearColor(0.75f, 0.7f, 0.6f)));
		Add(MakeDefault(Ids::Club, TEXT("Massue en os"), TEXT("Lourde et brutale."), ESelvaItemCategory::Weapon, 2.f,
			SelvaShapes::CylinderPath, FVector(0.06f, 0.06f, 0.8f), FLinearColor(0.7f, 0.65f, 0.55f)));
		Add(MakeDefault(Ids::StoneAxe, TEXT("Hache en pierre"), TEXT("Outil de secours : coupe le bois."), ESelvaItemCategory::Tool, 1.8f,
			SelvaShapes::CubePath, FVector(0.05f, 0.18f, 0.55f), FLinearColor(0.45f, 0.42f, 0.4f)));
		Def = Add(MakeDefault(Ids::Torch, TEXT("Torche"), TEXT("Q : l'allumer (3 minutes de lumière)."), ESelvaItemCategory::Tool, 0.5f,
			SelvaShapes::CylinderPath, FVector(0.04f, 0.04f, 0.6f), Wood));
		Def->bActivatable = true;
		Def = Add(MakeDefault(Ids::Canteen, TEXT("Gourde vide"), TEXT("Q les pieds dans l'eau : la remplir."), ESelvaItemCategory::Tool, 0.5f,
			SelvaShapes::SpherePath, FVector(0.14f), FLinearColor(0.4f, 0.27f, 0.12f)));
		Def->bActivatable = true;
		Def = Add(MakeDefault(Ids::CanteenFull, TEXT("Gourde pleine"), TEXT("Q : boire. Se remplit à la rivière."), ESelvaItemCategory::Drink, 1.5f,
			SelvaShapes::SpherePath, FVector(0.14f), FLinearColor(0.3f, 0.32f, 0.35f)));
		Def->WaterValue = 35.f; Def->bConsumedOnUse = true; Def->UseLeaves = Ids::Canteen;
		Def = Add(MakeDefault(Ids::Bandage, TEXT("Bandage"), TEXT("Soigne un peu."), ESelvaItemCategory::Medicine, 0.05f,
			SelvaShapes::CubePath, FVector(0.08f, 0.05f, 0.03f), FLinearColor(0.92f, 0.9f, 0.85f)));
		Def->HealValue = 20.f; Def->bConsumedOnUse = true;

		// --- Armes et outils en main (Q : équiper, voir USelvaCombatComponent) ------------------
		// Dégâts, allonge (cm), durée d'un coup (s), endurance, efficacité sur les arbres.
		// Repère : un Greffé a 60 PV. La hache de pompier est en main quand rien n'est équipé.
		auto Weapon = [&Map](FName Id, ESelvaWeaponKind Kind, float Damage, float Range, float Interval, float Stamina, float Chop)
		{
			if (const TObjectPtr<USelvaItemDefinition>* Found = Map.Find(Id))
			{
				USelvaItemDefinition* W = Found->Get();
				W->WeaponKind = Kind;
				W->MeleeDamage = Damage;
				W->MeleeRange = Range;
				W->AttackInterval = Interval;
				W->StaminaCost = Stamina;
				W->ChopFactor = Chop;
			}
		};
		Weapon(Ids::Axe, ESelvaWeaponKind::Melee, 20.f, 230.f, 0.6f, 8.f, 1.f);       // polyvalente
		Weapon(Ids::Knife, ESelvaWeaponKind::Melee, 12.f, 180.f, 0.4f, 4.f, 0.25f);    // rapide, courte
		Weapon(Ids::Spear, ESelvaWeaponKind::Melee, 26.f, 310.f, 0.75f, 9.f, 0.15f);   // allonge : on frappe d'estoc
		Weapon(Ids::Club, ESelvaWeaponKind::Melee, 38.f, 210.f, 1.f, 14.f, 0.4f);      // lente et lourde
		Weapon(Ids::StoneAxe, ESelvaWeaponKind::Melee, 16.f, 220.f, 0.7f, 9.f, 0.75f); // outil de secours
		Weapon(Ids::Bow, ESelvaWeaponKind::Bow, 0.f, 0.f, 0.4f, 4.f, 0.f);             // maintenir pour bander
		Map[Ids::Arrow]->ProjectileDamage = 30.f;
		Map[Ids::BoneArrow]->ProjectileDamage = 42.f;

		// --- Équipement (USelvaEquipmentComponent, specs/equipement-objets.md) -------------------
		// Formes provisoires du moteur. Les outils et armes clés trouvés restent sur le joueur à sa mort
		// (bKeptOnDeath) ; munitions, plaques et essence partent dans le sac.
		{
			const FLinearColor Steel(0.3f, 0.31f, 0.33f);
			const FLinearColor Olive(0.28f, 0.3f, 0.18f);
			auto Gear = [&Add](FName Id, const TCHAR* Name, const TCHAR* Desc, ESelvaItemCategory Cat, float Weight, const TCHAR* Shape, FVector Scale, FLinearColor Color)
			{
				USelvaItemDefinition* G = Add(MakeDefault(Id, Name, Desc, Cat, Weight, Shape, Scale, Color));
				G->bUnique = true;
				G->bKeptOnDeath = true;
				return G;
			};
			// Traîneau : fabriqué (V), posé au sol, jamais dans le sac (voir ASelvaSled).
			Def = Add(MakeDefault(Ids::Sled, TEXT("Traîneau"), TEXT("Quatre bûches et une corde. Se tire avec F : porte 8 bûches ou un gros gibier. Lent en montée, inutilisable en grotte."),
				ESelvaItemCategory::Tool, 0.f, SelvaShapes::CubePath, FVector(1.6f, 0.7f, 0.15f), Wood));
			Def->bCarriedInHands = true; // jamais dans l'inventaire
			Gear(Ids::BigBackpack, TEXT("Grand sac à dos"), TEXT("Un sac de randonnée militaire : +50 % de charge portée."),
				ESelvaItemCategory::Tool, 0.f, SelvaShapes::CubePath, FVector(0.35f, 0.25f, 0.6f), Olive);
			Def = Gear(Ids::Vest, TEXT("Gilet pare-balles"), TEXT("Q : l'enfiler ou l'ôter. Deux emplacements de plaque ; sans plaque il amortit à peine."),
				ESelvaItemCategory::Tool, 3.f, SelvaShapes::CubePath, FVector(0.4f, 0.12f, 0.5f), FLinearColor(0.15f, 0.17f, 0.14f));
			Def->bActivatable = true;
			Def = Add(MakeDefault(Ids::ArmorPlate, TEXT("Plaque de protection"), TEXT("Q, gilet sur le dos : la glisser dedans. Encaisse des coups puis se brise."),
				ESelvaItemCategory::Resource, 2.f, SelvaShapes::CubePath, FVector(0.25f, 0.03f, 0.3f), Steel));
			Def->bActivatable = true;
			Def = Gear(Ids::HarpoonGun, TEXT("Fusil-harpon"), TEXT("Seule arme utilisable sous l'eau. Un harpon à la fois, à récupérer. Tiré vers l'eau, il pêche."),
				ESelvaItemCategory::Weapon, 3.f, SelvaShapes::CylinderPath, FVector(0.06f, 0.06f, 1.1f), FLinearColor(0.2f, 0.22f, 0.25f));
			Def->WeaponKind = ESelvaWeaponKind::Harpoon; Def->AmmoId = Ids::Harpoon; Def->AttackInterval = 1.5f; Def->StaminaCost = 2.f;
			Def = Add(MakeDefault(Ids::Harpoon, TEXT("Harpon"), TEXT("Pour le fusil-harpon. Se récupère après le tir."),
				ESelvaItemCategory::Ammo, 0.8f, SelvaShapes::CylinderPath, FVector(0.015f, 0.015f, 0.9f), Steel));
			Def->ProjectileDamage = 55.f;
			Def = Add(MakeDefault(Ids::RawFish, TEXT("Poisson cru"), TEXT("À cuire au feu. Pourrit après un jour et une nuit."),
				ESelvaItemCategory::Food, 0.5f, SelvaShapes::SpherePath, FVector(0.25f, 0.08f, 0.06f), FLinearColor(0.55f, 0.6f, 0.65f)));
			Def->bSpoils = true; Def->SpoilsInto = Ids::SpoiledMeat; Def->CookedVersion = Ids::CookedFish; Def->BurntVersion = Ids::BurntMeat;
			Def->CookSeconds = 30.f; Def->BurnSeconds = 30.f;
			Def = Add(MakeDefault(Ids::CookedFish, TEXT("Poisson grillé"), TEXT("Nourrissant."), ESelvaItemCategory::Food, 0.4f,
				SelvaShapes::SpherePath, FVector(0.24f, 0.08f, 0.06f), FLinearColor(0.6f, 0.42f, 0.2f)));
			Def->FoodValue = 28.f; Def->bConsumedOnUse = true;
			Def = Gear(Ids::Grapple, TEXT("Grappin et corde"), TEXT("Clic gauche sur un premier ancrage près de toi, puis sur un second à 60 m au plus : tyrolienne. Chaque tyrolienne prend une corde."),
				ESelvaItemCategory::Tool, 2.f, SelvaShapes::CylinderPath, FVector(0.1f, 0.1f, 0.4f), FLinearColor(0.5f, 0.45f, 0.3f));
			Def->WeaponKind = ESelvaWeaponKind::Grapple; Def->AmmoId = Ids::Rope; Def->AttackInterval = 0.5f; Def->StaminaCost = 0.f;
			Def = Gear(Ids::Flamethrower, TEXT("Lance-flammes artisanal"), TEXT("Maintenir le clic : flamme. Un bidon tient 20 s. Terrible contre les mutants végétaux ; met le feu aux constructions en bois."),
				ESelvaItemCategory::Weapon, 6.f, SelvaShapes::CylinderPath, FVector(0.12f, 0.12f, 0.9f), FLinearColor(0.45f, 0.2f, 0.12f));
			Def->WeaponKind = ESelvaWeaponKind::Flamethrower; Def->AmmoId = Ids::FuelCan; Def->AttackInterval = 0.15f; Def->StaminaCost = 0.f;
			Add(MakeDefault(Ids::FuelCan, TEXT("Bidon d'essence"), TEXT("20 secondes de flamme. Rare."), ESelvaItemCategory::Ammo, 2.5f,
				SelvaShapes::CubePath, FVector(0.2f, 0.12f, 0.3f), FLinearColor(0.7f, 0.1f, 0.08f)));
			Def = Gear(Ids::CompoundBow, TEXT("Arc de chasse à poulies"), TEXT("Silencieux et puissant. Les flèches se retrouvent presque toujours."),
				ESelvaItemCategory::Weapon, 1.8f, SelvaShapes::CylinderPath, FVector(0.04f, 0.04f, 1.2f), FLinearColor(0.12f, 0.12f, 0.12f));
			Def->WeaponKind = ESelvaWeaponKind::Bow; Def->AttackInterval = 0.4f; Def->StaminaCost = 3.f; Def->BowPower = 1.4f; Def->ArrowRecoverChance = 0.95f;
			Gear(Ids::TemplarSword, TEXT("Épée de templier"), TEXT("Lame ancienne, lourde et juste. La meilleure arme de corps à corps."),
				ESelvaItemCategory::Weapon, 2.5f, SelvaShapes::CubePath, FVector(0.06f, 0.02f, 1.f), FLinearColor(0.7f, 0.7f, 0.72f));
			Def = Gear(Ids::Famas, TEXT("M4"), TEXT("Fusil d'assaut, tir automatique. Munitions rares, et le bruit attire."),
				ESelvaItemCategory::Weapon, 3.6f, SelvaShapes::CubePath, FVector(0.75f, 0.06f, 0.2f), FLinearColor(0.12f, 0.13f, 0.12f));
			Def->WeaponKind = ESelvaWeaponKind::Firearm; Def->AmmoId = Ids::RifleAmmo; Def->ProjectileDamage = 24.f; Def->AttackInterval = 0.1f;
			Def->FireRange = 9000.f; Def->Spread = 1.6f; Def->bAutomatic = true; Def->StaminaCost = 0.f;
			Add(MakeDefault(Ids::RifleAmmo, TEXT("Cartouches 5,56"), TEXT("Pour le M4."), ESelvaItemCategory::Ammo, 0.012f,
				SelvaShapes::CubePath, FVector(0.08f, 0.04f, 0.04f), FLinearColor(0.7f, 0.6f, 0.2f)));
			Def = Gear(Ids::SniperRifle, TEXT("Fusil de précision"), TEXT("Un coup, un mort. Clic droit : lunette."),
				ESelvaItemCategory::Weapon, 6.f, SelvaShapes::CubePath, FVector(1.1f, 0.06f, 0.18f), FLinearColor(0.2f, 0.18f, 0.14f));
			Def->WeaponKind = ESelvaWeaponKind::Firearm; Def->AmmoId = Ids::SniperAmmo; Def->ProjectileDamage = 140.f; Def->AttackInterval = 1.4f;
			Def->FireRange = 20000.f; Def->Spread = 0.05f; Def->ScopeFov = 18.f; Def->StaminaCost = 0.f;
			Add(MakeDefault(Ids::SniperAmmo, TEXT("Cartouches de précision"), TEXT("Pour le fusil de précision."), ESelvaItemCategory::Ammo, 0.03f,
				SelvaShapes::CubePath, FVector(0.08f, 0.04f, 0.04f), FLinearColor(0.75f, 0.55f, 0.2f)));
			// Outils de grotte : trouvés, ils appartiennent au groupe (gardés à la mort).
			for (const FName Id : { Ids::Pickaxe, Ids::IceAxe, Ids::OxygenTank, Ids::BigOxygenTank })
			{
				Map[Id]->bKeptOnDeath = true;
			}
		}
		Weapon(Ids::TemplarSword, ESelvaWeaponKind::Melee, 55.f, 250.f, 0.75f, 10.f, 0.3f);  // la meilleure

		// --- Cache de la cascade (specs/cache-cascade-piolet.md) ---------------------------------
		// Piolet : se tient en main (Q) pour grimper la roche à piolet ; mêlée faible.
		Weapon(Ids::IceAxe, ESelvaWeaponKind::Melee, 10.f, 190.f, 0.6f, 6.f, 0.1f);
		Map[Ids::IceAxe]->Description = FText::FromString(TEXT("Q : le prendre en main. Face à une paroi de roche ocre veinée : E ou Espace pour grimper. Accroche aussi les échelles de corde aux points d'ancrage."));
		Def = Add(MakeDefault(Ids::MedKit, TEXT("Trousse de soins"), TEXT("Une trousse complète : soigne beaucoup."), ESelvaItemCategory::Medicine, 0.6f,
			SelvaShapes::CubePath, FVector(0.2f, 0.12f, 0.08f), FLinearColor(0.75f, 0.12f, 0.1f)));
		Def->HealValue = 70.f; Def->bConsumedOnUse = true;
		Def = Add(MakeDefault(Ids::Silencer, TEXT("Silencieux de pistolet"), TEXT("Dans le sac, il se visse sur le pistolet : le tir ne s'entend plus au-delà de 15 m."),
			ESelvaItemCategory::Tool, 0.3f, SelvaShapes::CylinderPath, FVector(0.04f, 0.04f, 0.16f), FLinearColor(0.08f, 0.08f, 0.09f)));
		Def->bUnique = true; Def->bKeptOnDeath = true;
		// --- Grotte G1 : frontale et croquis du bunker 1 (caisse A de la salle du code) -----------
		// Frontale : Q la met sur la tête ou l'enlève, J l'allume (USelvaPlayerLightComponent). Elle use les piles.
		Def = Add(MakeDefault(Ids::Headlamp, TEXT("Lampe frontale"), TEXT("Q : la mettre ou l'enlever. J : l'allumer. Une pile dure 8 minutes ; les mains restent libres."),
			ESelvaItemCategory::Tool, 0.2f, SelvaShapes::CylinderPath, FVector(0.07f, 0.07f, 0.05f), FLinearColor(0.08f, 0.08f, 0.09f)));
		Def->bActivatable = true; Def->bUnique = true; Def->bKeptOnDeath = true;
		Def = Add(MakeDefault(Ids::BunkerSketch, TEXT("Croquis du bunker"), TEXT("Une feuille pliée en quatre, dessinée au crayon. Q : la lire."),
			ESelvaItemCategory::Tool, 0.01f, SelvaShapes::CubePath, FVector(0.21f, 0.15f, 0.005f), FLinearColor(0.82f, 0.77f, 0.62f)));
		Def->bUnique = true; Def->bKeptOnDeath = true;
		Def->ReadImage = TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/Grottes/G1/Materiaux/T_G1_Croquis.T_G1_Croquis")));

		// --- Combat approfondi : coups chargés, parade, usure et réparation (provisoire) ----------
		// Usure : nombre de coups ou de tirs ; la hache de pompier et le couteau (départ) ne cassent pas.
		auto Wear = [&Map](FName Id, int32 Durability, FName Repair, int32 RepairCount)
		{
			if (const TObjectPtr<USelvaItemDefinition>* Found = Map.Find(Id))
			{
				(*Found)->MaxDurability = Durability;
				(*Found)->RepairItem = Repair;
				(*Found)->RepairCount = RepairCount;
			}
		};
		Wear(Ids::Spear, 60, Ids::Stick, 1);
		Wear(Ids::Club, 80, Ids::Bone, 1);
		Wear(Ids::StoneAxe, 70, Ids::Stone, 1);
		Wear(Ids::Bow, 120, Ids::Vine, 1);
		Wear(Ids::CompoundBow, 300, Ids::Rope, 1);
		Wear(Ids::TemplarSword, 250, Ids::Stone, 2);
		Wear(Ids::Famas, 600, Ids::Cloth, 1);
		Wear(Ids::SniperRifle, 200, Ids::Cloth, 1);
		Wear(Ids::HarpoonGun, 200, Ids::Rope, 1);
		// Coups chargés : le couteau perce, la massue assomme, la lance transperce.
		if (USelvaItemDefinition* K = Map[Ids::Knife]) { K->HeavyDamageMult = 1.5f; K->HeavyStaminaMult = 2.f; K->HeavySpeedMult = 1.3f; K->HeavyKnockback = 150.f; K->BlockReduction = 0.35f; }
		if (USelvaItemDefinition* C = Map[Ids::Club]) { C->HeavyDamageMult = 2.2f; C->HeavyStaminaMult = 2.f; C->HeavySpeedMult = 1.5f; C->HeavyKnockback = 800.f; C->BlockReduction = 0.7f; }
		if (USelvaItemDefinition* S = Map[Ids::Spear]) { S->HeavyDamageMult = 2.f; S->HeavyKnockback = 350.f; S->BlockReduction = 0.5f; }
		if (USelvaItemDefinition* T = Map[Ids::TemplarSword]) { T->HeavyDamageMult = 1.9f; T->BlockReduction = 0.8f; }
		// --- Butin ajouté avec les vrais modèles ------------------------------------------------------
		{
			Def = Add(MakeDefault(Ids::Machete, TEXT("Machette"), TEXT("Rouillée mais tranchante : taille la végétation, coupe un peu le bois."),
				ESelvaItemCategory::Weapon, 0.9f, SelvaShapes::CubePath, FVector(0.04f, 0.08f, 0.75f), FLinearColor(0.5f, 0.45f, 0.4f)));
			Def->bUnique = true; Def->bKeptOnDeath = true;
			Weapon(Ids::Machete, ESelvaWeaponKind::Melee, 18.f, 210.f, 0.5f, 6.f, 0.5f);
			Def = Add(MakeDefault(Ids::Pistol, TEXT("Pistolet"), TEXT("Pistolet de service. Précis à courte distance, munitions rares."),
				ESelvaItemCategory::Weapon, 1.f, SelvaShapes::CubePath, FVector(0.2f, 0.03f, 0.14f), FLinearColor(0.12f, 0.12f, 0.12f)));
			Def->bUnique = true; Def->bKeptOnDeath = true;
			Def->WeaponKind = ESelvaWeaponKind::Firearm; Def->AmmoId = Ids::Ammo; Def->ProjectileDamage = 30.f; Def->AttackInterval = 0.3f;
			Def->FireRange = 5000.f; Def->Spread = 1.2f; Def->StaminaCost = 0.f;
			Def = Add(MakeDefault(Ids::CannedFood, TEXT("Conserve"), TEXT("Une boîte de viande en conserve. Nourrit bien, ne pourrit pas."),
				ESelvaItemCategory::Food, 0.4f, SelvaShapes::CylinderPath, FVector(0.08f, 0.08f, 0.1f), FLinearColor(0.55f, 0.5f, 0.4f)));
			Def->FoodValue = 30.f; Def->WaterValue = 5.f; Def->bConsumedOnUse = true;
		}

		// Vrais modèles 3D quand ils sont installés (sinon les formes provisoires ci-dessus restent).
		for (TPair<FName, TObjectPtr<USelvaItemDefinition>>& Pair : Map)
		{
			SelvaPropVisuals::ApplyToDefinition(Pair.Value);
		}

		// Les Data Assets du projet remplacent les définitions en code de même ItemId.
		IAssetRegistry& Registry = FAssetRegistryModule::GetRegistry();
		TArray<FAssetData> Assets;
		Registry.GetAssetsByClass(USelvaItemDefinition::StaticClass()->GetClassPathName(), Assets, true);
		for (const FAssetData& Asset : Assets)
		{
			if (USelvaItemDefinition* Loaded = Cast<USelvaItemDefinition>(Asset.GetAsset()))
			{
				if (!Loaded->ItemId.IsNone())
				{
					Loaded->AddToRoot();
					Map.Add(Loaded->ItemId, Loaded);
				}
			}
		}
	}
}

const USelvaItemDefinition* SelvaItems::Find(FName ItemId)
{
	BuildItemCatalog();
	const TObjectPtr<USelvaItemDefinition>* Found = ItemCatalog().Find(ItemId);
	return Found ? Found->Get() : nullptr;
}

void SelvaItems::GetAll(TArray<const USelvaItemDefinition*>& Out)
{
	BuildItemCatalog();
	for (const TPair<FName, TObjectPtr<USelvaItemDefinition>>& Pair : ItemCatalog())
	{
		Out.Add(Pair.Value);
	}
}
