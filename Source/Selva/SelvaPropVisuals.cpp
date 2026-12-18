// Selva - vrais modèles 3D des objets.

#include "SelvaPropVisuals.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/PointLight.h"
#include "Engine/World.h"
#include "Components/PointLightComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/PackageName.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "Selva.h"

namespace
{
	// Prise de la hache de pompier (voir SelvaCombatComponent.cpp) : la main tient le manche en ce point
	// (axe du manche, X = 0 ; le -8 d'avant mettait tous les objets à côté du poing).
	const FVector HeldGrip(0.f, 0.f, 48.f);

	FString PathOf(const TCHAR* Folder, const TCHAR* Name)
	{
		return FString::Printf(TEXT("%s/%s.%s"), Folder, Name, Name);
	}

	/** Poly Haven (CC0, dans le dépôt) : /Game/Props/PolyHaven/<Nom>/SM_<Nom>. */
	FString PolyHaven(const TCHAR* Name)
	{
		return FString::Printf(TEXT("/Game/Props/PolyHaven/%s/SM_%s.SM_%s"), Name, Name, Name);
	}

	struct FEntry
	{
		FSelvaPropVisual Visual;
		FString Path;
		/** Autres modèles possibles (cailloux, bûches, os...) : chaque objet posé en tire un au hasard. */
		TArray<FString> Variants;
		/** Modèle en main s'il diffère de celui au sol (vide = le même). */
		FString HeldPath;
	};

	const TArray<FEntry>& Table()
	{
		static TArray<FEntry> Entries;
		if (!Entries.IsEmpty())
		{
			return Entries;
		}
		using namespace SelvaItems;
		// Au sol : Ground = rotation de pose. En main : HeldAt = point du maillage tenu dans la main
		// (repère du maillage), HeldRot = rotation qui amène le manche sur +Z et le tranchant (ou la
		// bouche du canon) vers +X. La position de l'origine est déduite : HeldGrip - HeldRot(HeldAt).
		auto Add = [](FName Id, const FString& Path, float Scale, FRotator Ground = FRotator::ZeroRotator) -> FSelvaPropVisual&
		{
			FEntry& E = Entries.AddDefaulted_GetRef();
			E.Visual.ItemId = Id;
			E.Path = Path;
			E.Visual.Scale = Scale;
			E.Visual.GroundRotation = Ground;
			return E.Visual;
		};
		auto Variants = [](FSelvaPropVisual& V, std::initializer_list<FString> Paths)
		{
			for (FEntry& E : Entries)
			{
				if (&E.Visual == &V)
				{
					E.Variants.Append(Paths);
				}
			}
		};
		auto HeldModel = [](FSelvaPropVisual& V, const FString& Path) -> FSelvaPropVisual&
		{
			for (FEntry& E : Entries)
			{
				if (&E.Visual == &V)
				{
					E.HeldPath = Path;
				}
			}
			return V;
		};
		auto Held = [](FSelvaPropVisual& V, FVector HeldAt, FRotator HeldRot, float HeldScale = 1.f)
		{
			V.bHeld = true;
			V.HeldRotation = HeldRot;
			V.HeldScale = HeldScale;
			V.HeldLocation = HeldGrip - HeldRot.RotateVector(HeldAt * HeldScale);
		};
		const FRotator Lying(0.f, 0.f, 90.f);   // couché sur le côté (axe Z du modèle à l'horizontale)
		const FRotator Flat(90.f, 0.f, 0.f);    // couché sur le dos

		const FRotator AlongY(0.f, 0.f, 90.f);  // en main : l'axe -Y du modèle devient le manche (+Z)
		const FString Mega(TEXT("/Game/Fab/Megascans/3D/"));

		// --- Outils et armes blanches ----------------------------------------------------------------
		// En main, la hache de pompier est celle du personnage (ASelvaCharacter) : même modèle au sol.
		Add(Ids::Axe, PathOf(TEXT("/Game/Fab/Fire_Axe"), TEXT("SM_FireAxe")), 100.f, Lying);
		// Machette (powers28) : manche vers +X, tranchant vers -Z ; en main la lame monte et le tranchant part vers +X.
		Held(Add(Ids::Machete, PathOf(TEXT("/Game/Fab/Machete"), TEXT("machete1")), 2.6f, Lying), FVector(1.5f, 0.f, 0.3f), FRotator(-90.f, 0.f, 180.f), 2.6f);
		Held(Add(Ids::Knife, PathOf(TEXT("/Game/Fab/Hunting_Knife"), TEXT("Knife")), 0.45f), FVector(18.f, 0.f, 15.f), FRotator(-90.f, 0.f, 0.f), 0.45f);  // manche (+X) dans le poing, lame en haut
		Add(Ids::Pickaxe, PathOf(TEXT("/Game/BasicPickaxe"), TEXT("SM_BasicPickaxe")), 1.3f, Lying);
		Add(Ids::IceAxe, PathOf(TEXT("/Game/Fab/Climbing_Axe_for_Blender/scene/StaticMeshes"), TEXT("scene")), 1.2f);
		Add(Ids::Lighter, PolyHaven(TEXT("VintageLighter")), 1.f);
		Add(Ids::Gps, PathOf(TEXT("/Game/Props/Tripo/Gps"), TEXT("SM_GpsTripo")), 1.f, FRotator(0.f, 0.f, -90.f));  // Tripo, écran vers +Y : posé sur le dos
		Add(Ids::Rope, Mega + TEXT("Rope_Coil_vcsoddfs/Medium/vcsoddfs_tier_2/StaticMeshes/vcsoddfs_tier_2.vcsoddfs_tier_2"), 1.f);
		Add(Ids::Battery, PathOf(TEXT("/Game/Fab/Realistic_Battery"), TEXT("SM_Battery")), 1.f, Lying);
		// Épée de templier : rangée dans son fourreau au sol et à la ceinture, sortie seule en main (maillages
		// tirés du pack par Tools/Props/sword_split.py). Le pommeau est vers -Y, la main sur la poignée (Y = -82).
		Held(HeldModel(Add(Ids::TemplarSword, PathOf(TEXT("/Game/Fab/Templar_Sword/Split"), TEXT("SM_TemplarSword_Sheathed")), 0.55f),
			PathOf(TEXT("/Game/Fab/Templar_Sword/Split"), TEXT("SM_TemplarSword_Blade"))), FVector(0.f, -82.f, 0.f), FRotator(0.f, 0.f, -90.f), 0.55f);
		// Armes fabriquées : lance et arc en bois (Megascans), flèche.
		Held(Add(Ids::Spear, Mega + TEXT("Historic_Medieval_Weapon_Spear_Wood_01_xiwlcgt/Medium/SM_xiwlcgt_tier_2/StaticMeshes/SM_xiwlcgt_tier_2.SM_xiwlcgt_tier_2"), 1.f),
			FVector(0.f, -45.f, 0.f), AlongY);
		// Arc rudimentaire (Survival Kit - Bow, recentré) : branches sur Z, poignée à mi-hauteur, corde vers +X.
		// En main la corde passe vers -X (vers le joueur), comme les formes provisoires.
		Held(Add(Ids::Bow, PathOf(TEXT("/Game/Fab/Survival_Kit_-_Bow/Clean"), TEXT("SM_SurvivalBow")), 1.f, Lying),
			FVector(-10.f, 0.f, 76.f), FRotator(0.f, 180.f, 0.f));
		// Arc à poulies (fichier fourni par Hugo, logos retirés) : flèche vers +Y, corde tirée vers -Y.
		Held(Add(Ids::CompoundBow, PathOf(TEXT("/Game/Props/Hugo/CompoundBow"), TEXT("SM_CompoundBow")), 1.f, Flat),
			FVector(0.5f, 2.f, 38.f), FRotator(0.f, -90.f, 0.f));
		Add(Ids::Arrow, Mega + TEXT("Historic_Medieval_Weapon_Arrow_Wood_02_xiwlabh/Medium/SM_xiwlabh_tier_2/StaticMeshes/SM_xiwlabh_tier_2.SM_xiwlabh_tier_2"), 1.f);
		// --- Armes à feu et équipement -------------------------------------------------------------
		Held(Add(Ids::SniperRifle, PolyHaven(TEXT("BoltActionRifle762")), 1.f, Lying), FVector(-15.f, 0.f, 3.f), FRotator::ZeroRotator);  // bouche +X, poing sur le col de crosse
		// Pistolet 9 mm et M4 modulaires (Fab) : assemblés dans Blender à partir des pièces du pack
		// (Tools/Props/assemble_fab.py), les accessoires restent à brancher.
		Held(Add(Ids::Pistol, PathOf(TEXT("/Game/Fab/Pistol_9mm_Custom/Assembled"), TEXT("SM_Pistol9")), 1.f, Flat), FVector(0.f, 23.f, 5.f), FRotator(0.f, 90.f, 0.f));  // bouche vers -Y
		Held(Add(Ids::Famas, PathOf(TEXT("/Game/Fab/M4_Modular_Kit/Assembled"), TEXT("SM_M4")), 1.f, Flat), FVector(3.4f, -17.8f, -7.f), FRotator(0.f, -90.f, 0.f));  // bouche vers +Y
		Held(Add(Ids::HarpoonGun, PathOf(TEXT("/Game/Fab/Speargun___with_Arms__"), TEXT("SpearGun")), 0.03f, AlongY), FVector(0.f, 600.f, 300.f), FRotator(0.f, -90.f, 0.f), 0.03f);  // bouche +Y, poing sur la poignée
		Held(Add(Ids::Flamethrower, PathOf(TEXT("/Game/Fab/Apocalyptic_Flamethrower"), TEXT("lanzallamas_cinta_movida")), 1.f, AlongY), FVector(0.f, 5.f, -5.f), FRotator(0.f, -90.f, 0.f));  // buse +Y
		Add(Ids::Vest, PathOf(TEXT("/Game/Fab/Battle_Vest"), TEXT("MMAC")), 1.f, Flat);
		Add(Ids::ArmorPlate, PathOf(TEXT("/Game/Fab/Armor_plates"), TEXT("armorplate_front")), 0.65f, Flat);
		// Grand sac : scan du sac USMC ILBE (choix de Hugo), nettoyé du sol scanné par Tools/Props/ilbe_clean.py.
		Add(Ids::BigBackpack, PathOf(TEXT("/Game/Fab/USMC_ILBE_Backpack__SCAN_/Clean"), TEXT("SM_ILBE")), 1.f);
		Add(Ids::OxygenTank, PathOf(TEXT("/Game/Fab/Oxygen_Tank/scene/StaticMeshes"), TEXT("scene")), 1.f);
		Add(Ids::BigOxygenTank, PathOf(TEXT("/Game/Fab/Oxygen_Tank/scene/StaticMeshes"), TEXT("scene")), 1.4f).Tint = FLinearColor(0.45f, 0.6f, 1.f);
		// --- Munitions, provisions, soins ----------------------------------------------------------
		Add(Ids::Ammo, PathOf(TEXT("/Game/shotgun_cartridge_box/Meshes"), TEXT("SM_shotgun_cartridge_box")), 0.8f);
		Add(Ids::RifleAmmo, PathOf(TEXT("/Game/Fab/7_62mm_ammo_box"), TEXT("bullets-box-7-62")), 0.9f);
		Add(Ids::SniperAmmo, PathOf(TEXT("/Game/Fab/Old_Ammo_Box_Photoscan/Clean"), TEXT("SM_OldAmmoBox")), 1.f);
		Add(Ids::CannedFood, PolyHaven(TEXT("LongLifeFood")), 1.f);
		Add(Ids::Meds, PolyHaven(TEXT("MedicalBox")), 0.5f);
		Add(Ids::FuelCan, PolyHaven(TEXT("MetalJerrycan")), 0.75f);
		Add(Ids::Water, Mega + TEXT("Military_Water_Bottle_udeuehpqx/Medium/udeuehpqx_tier_2/StaticMeshes/udeuehpqx_tier_2.udeuehpqx_tier_2"), 1.2f);
		Add(Ids::Coconut, Mega + TEXT("Coconut_udrlcdmqx/Medium/udrlcdmqx_tier_2/StaticMeshes/udrlcdmqx_tier_2.udrlcdmqx_tier_2"), 0.9f);
		// Viande : le même morceau, cru (tel quel), cuit (foncé, roussi) et brûlé (presque noir).
		{
			const FString Meat = Mega + TEXT("Smoked_Meat_weukfcwaa/Medium/weukfcwaa_tier_2/StaticMeshes/weukfcwaa_tier_2.weukfcwaa_tier_2");
			Add(Ids::RawMeat, Meat, 1.f);
			Add(Ids::Meat, Meat, 0.95f).Tint = FLinearColor(0.42f, 0.24f, 0.13f);
			Add(Ids::BurntMeat, Meat, 0.9f).Tint = FLinearColor(0.12f, 0.1f, 0.09f);
		}
		Add(Ids::CookedFish, Mega + TEXT("Smoked_Fish_weflciqaa/Medium/weflciqaa_tier_2/StaticMeshes/weflciqaa_tier_2.weflciqaa_tier_2"), 1.f).Tint = FLinearColor(0.5f, 0.3f, 0.16f);
		// --- Ressources ----------------------------------------------------------------------------
		{
			auto Rock = [](const TCHAR* V) { return FString::Printf(TEXT("/Game/Props/PolyHaven/NamaqualandRocks01/SM_NamaqualandRock_%s.SM_NamaqualandRock_%s"), V, V); };
			Variants(Add(Ids::Stone, Rock(TEXT("d")), 1.f), { Rock(TEXT("a")), Rock(TEXT("b")), Rock(TEXT("c")) });
		}
		Add(Ids::Stick, Mega + TEXT("Military_Trenches_Equipment_Stick_Wood_S_01_xflicih/Medium/SM_xflicih_tier_2/StaticMeshes/SM_xflicih_tier_2.SM_xflicih_tier_2"), 0.6f);
		Add(Ids::Log, PathOf(TEXT("/Game/Fab/Free_4k_Wood_Log_Scan"), TEXT("log")), 3.f);
		Variants(Add(Ids::Bone, Mega + TEXT("Animal_Leg_Bone_vd5jei1aa/Medium/vd5jei1aa_tier_2/StaticMeshes/vd5jei1aa_tier_2.vd5jei1aa_tier_2"), 1.f), {
			Mega + TEXT("Ram_Leg_Bone_tiiiej1fa/Medium/tiiiej1fa_tier_2/StaticMeshes/tiiiej1fa_tier_2.tiiiej1fa_tier_2"),
			Mega + TEXT("Animal_Bone_whwifez/Medium/whwifez_tier_2/StaticMeshes/whwifez_tier_2.whwifez_tier_2"),
			Mega + TEXT("Animal_Jaw_Bone_viljadhaa/Medium/viljadhaa_tier_2/StaticMeshes/viljadhaa_tier_2.viljadhaa_tier_2") });
		// Pièces anciennes : un même modèle, quatre métaux.
		{
			const FString Coin = Mega + TEXT("Old_Roman_Coin_ueinbaiva/Medium/ueinbaiva_tier_2/StaticMeshes/ueinbaiva_tier_2.ueinbaiva_tier_2");
			Add(Ids::Coin1, Coin, 2.2f);
			Add(Ids::Coin2, Coin, 2.2f).Tint = FLinearColor(0.75f, 0.8f, 0.9f);
			Add(Ids::Coin3, Coin, 2.2f).Tint = FLinearColor(0.9f, 0.55f, 0.4f);
			Add(Ids::Coin4, Coin, 2.2f).Tint = FLinearColor(0.45f, 0.75f, 0.6f);
		}
		return Entries;
	}

	bool MeshInstalled(const FString& ObjectPath)
	{
		return FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(ObjectPath));
	}
}

const FSelvaPropVisual* SelvaPropVisuals::Find(FName ItemId)
{
	for (const FEntry& E : Table())
	{
		if (E.Visual.ItemId == ItemId)
		{
			return &E.Visual;
		}
	}
	return nullptr;
}

namespace
{
	UObject* LoadPath(const FString& Path, FName ItemId)
	{
		// Mémorise les absents pour ne pas interroger le disque à chaque objet.
		static TSet<FString> Missing;
		if (Missing.Contains(Path))
		{
			return nullptr;
		}
		UObject* Model = MeshInstalled(Path) ? LoadObject<UObject>(nullptr, *Path) : nullptr;
		if (!Cast<UStaticMesh>(Model) && !Cast<USkeletalMesh>(Model))
		{
			Model = nullptr;
			Missing.Add(Path);
			UE_LOG(LogSelva, Verbose, TEXT("[Props] %s absent : forme provisoire pour %s"), *Path, *ItemId.ToString());
		}
		return Model;
	}
}

UObject* SelvaPropVisuals::LoadModel(const FSelvaPropVisual& Visual)
{
	return LoadModelVariant(Visual, 0);
}

UObject* SelvaPropVisuals::LoadModelVariant(const FSelvaPropVisual& Visual, uint32 Seed)
{
	for (const FEntry& E : Table())
	{
		if (&E.Visual == &Visual)
		{
			const int32 Pick = static_cast<int32>(Seed % static_cast<uint32>(E.Variants.Num() + 1));
			UObject* Model = Pick > 0 ? LoadPath(E.Variants[Pick - 1], Visual.ItemId) : nullptr;
			return Model ? Model : LoadPath(E.Path, Visual.ItemId);
		}
	}
	return nullptr;
}

UObject* SelvaPropVisuals::LoadHeldModel(const FSelvaPropVisual& Visual)
{
	for (const FEntry& E : Table())
	{
		if (&E.Visual == &Visual && !E.HeldPath.IsEmpty())
		{
			if (UObject* Model = LoadPath(E.HeldPath, Visual.ItemId))
			{
				return Model;
			}
		}
	}
	return LoadModel(Visual);
}

FBox SelvaPropVisuals::ModelBounds(const UObject* Model)
{
	if (const UStaticMesh* Static = Cast<UStaticMesh>(Model))
	{
		return Static->GetBoundingBox();
	}
	if (const USkeletalMesh* Skeletal = Cast<USkeletalMesh>(Model))
	{
		return Skeletal->GetBounds().GetBox();
	}
	return FBox(FVector(-5.f), FVector(5.f));
}

UMeshComponent* SelvaPropVisuals::CreateModelComponent(USceneComponent* Parent, UObject* Model)
{
	if (!Parent || !Model)
	{
		return nullptr;
	}
	UMeshComponent* Part = nullptr;
	if (UStaticMesh* Static = Cast<UStaticMesh>(Model))
	{
		UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(Parent->GetOwner());
		Comp->SetStaticMesh(Static);
		Part = Comp;
	}
	else if (USkeletalMesh* Skeletal = Cast<USkeletalMesh>(Model))
	{
		// Pose de référence, sans animation ni physique.
		USkeletalMeshComponent* Comp = NewObject<USkeletalMeshComponent>(Parent->GetOwner());
		Comp->SetSkeletalMesh(Skeletal);
		Comp->SetAnimationMode(EAnimationMode::AnimationSingleNode);
		Comp->bNoSkeletonUpdate = true;
		Comp->SetComponentTickEnabled(false);
		Part = Comp;
	}
	if (Part)
	{
		Part->SetupAttachment(Parent);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCanEverAffectNavigation(false);
	}
	return Part;
}

void SelvaPropVisuals::ApplyToDefinition(USelvaItemDefinition* Def)
{
	if (!Def)
	{
		return;
	}
	for (const FEntry& E : Table())
	{
		UObject* Model = E.Visual.ItemId == Def->ItemId ? LoadModel(E.Visual) : nullptr;
		if (Model)
		{
			// Les modèles squelettiques (FAMAS, gilet...) ne passent que par les objets au sol et en main :
			// l'inspection et le feu de camp gardent la forme provisoire.
			if (Cast<UStaticMesh>(Model))
			{
				Def->WorldMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(E.Path));
				Def->WorldScale = FVector(E.Visual.Scale);
				Def->WorldRotation = E.Visual.GroundRotation;
			}
			return;
		}
	}
}

void SelvaPropVisuals::ApplyTint(UMeshComponent* Component, FName ItemId)
{
	const FSelvaPropVisual* Visual = Find(ItemId);
	if (!Component || !Visual || Visual->Tint.Equals(FLinearColor::White))
	{
		return;
	}
	for (int32 Index = 0; Index < Component->GetNumMaterials(); ++Index)
	{
		if (UMaterialInstanceDynamic* MID = Component->CreateAndSetMaterialInstanceDynamic(Index))
		{
			MID->SetVectorParameterValue(TEXT("Tint"), Visual->Tint);           // M_SelvaProp (Poly Haven)
			MID->SetVectorParameterValue(TEXT("BaseColor Tint"), Visual->Tint); // matériaux Megascans
		}
	}
}

namespace
{
	UMeshComponent* AddModelObject(USceneComponent* Root, FName ItemId, UObject* Model, const FTransform& Pose, bool bFirstPerson)
	{
		UMeshComponent* Part = SelvaPropVisuals::CreateModelComponent(Root, Model);
		if (!Part)
		{
			return nullptr;
		}
		Part->SetRelativeTransform(Pose);
		Part->SetCastShadow(!bFirstPerson);
		Part->SetOnlyOwnerSee(bFirstPerson);
		Part->SetOwnerNoSee(!bFirstPerson);
		Part->BoundsScale = bFirstPerson ? 4.f : 1.f;
		Part->RegisterComponent();
		if (AActor* Owner = Root->GetOwner())
		{
			Owner->AddInstanceComponent(Part); // visible dans le panneau Détails de l'éditeur (atelier des prises)
		}
		SelvaPropVisuals::ApplyTint(Part, ItemId);
		return Part;
	}
}

void SelvaPropVisuals::DebugSetHeld(FName ItemId, const FVector& HeldAt, const FRotator& HeldRot, float HeldScale)
{
	if (FSelvaPropVisual* V = const_cast<FSelvaPropVisual*>(Find(ItemId)))
	{
		V->bHeld = true;
		V->HeldRotation = HeldRot;
		V->HeldScale = HeldScale;
		V->HeldLocation = HeldGrip - HeldRot.RotateVector(HeldAt * HeldScale);
	}
}

void SelvaPropVisuals::DebugSetHeldRaw(FName ItemId, const FVector& Location, const FRotator& Rotation, float Scale)
{
	if (FSelvaPropVisual* V = const_cast<FSelvaPropVisual*>(Find(ItemId)))
	{
		V->bHeld = true;
		V->HeldLocation = Location;
		V->HeldRotation = Rotation;
		V->HeldScale = Scale;
	}
}

void SelvaPropVisuals::LogBounds(const TArray<FString>& Ids)
{
	for (const FString& Id : Ids)
	{
		const FSelvaPropVisual* V = Find(FName(*Id));
		UObject* Model = V ? LoadHeldModel(*V) : nullptr;
		FBox Box(ForceInit);
		if (const UStaticMesh* Static = Cast<UStaticMesh>(Model))
		{
			Box = Static->GetBoundingBox();
		}
		else if (const USkeletalMesh* Skeletal = Cast<USkeletalMesh>(Model))
		{
			Box = Skeletal->GetImportedBounds().GetBox();
		}
		UE_LOG(LogSelva, Log, TEXT("[Props] bornes %s : min %s max %s"), *Id, *Box.Min.ToString(), *Box.Max.ToString());
	}
}

UMeshComponent* SelvaPropVisuals::AddModel(USceneComponent* Root, FName ItemId, const FTransform& Pose, bool bFirstPerson)
{
	const FSelvaPropVisual* Visual = Find(ItemId);
	return Visual ? AddModelObject(Root, ItemId, LoadModel(*Visual), Pose, bFirstPerson) : nullptr;
}

UMeshComponent* SelvaPropVisuals::AddHeldModel(USceneComponent* Root, FName ItemId, bool bFirstPerson)
{
	const FSelvaPropVisual* Visual = Find(ItemId);
	if (!Visual || !Visual->bHeld)
	{
		return nullptr;
	}
	return AddModelObject(Root, ItemId, LoadHeldModel(*Visual), FTransform(Visual->HeldRotation, Visual->HeldLocation, FVector(Visual->HeldScale)), bFirstPerson);
}

bool SelvaPropVisuals::ServerDebugCommand(APawn* Pawn, const TArray<FString>& Parts)
{
#if !UE_BUILD_SHIPPING
	if (!Pawn || Parts.IsEmpty() || Parts[0] != TEXT("propshow"))
	{
		return false;
	}
	// Objets du catalogue en rangées devant le joueur, caméra tournée vers eux (captures de contrôle).
	// « propshow » : tous ; « propshow real [page] » : ceux qui ont un vrai modèle, 4 par page.
	// Chaque appel retire les objets du précédent.
	static TArray<TWeakObjectPtr<AActor>> Shown;
	for (const TWeakObjectPtr<AActor>& Old : Shown)
	{
		if (Old.IsValid())
		{
			Old->Destroy();
		}
	}
	Shown.Reset();
	const bool bRealOnly = Parts.Num() > 1 && Parts[1] == TEXT("real");
	const int32 Page = Parts.Num() > 2 ? (Parts[1] == TEXT("ids") ? 0 : FCString::Atoi(*Parts[2])) : -1;
	TArray<const USelvaItemDefinition*> Defs;
	SelvaItems::GetAll(Defs);
	Defs.Sort([](const USelvaItemDefinition& A, const USelvaItemDefinition& B) { return A.ItemId.LexicalLess(B.ItemId); });
	if (Parts.Num() > 2 && Parts[1] == TEXT("ids"))
	{
		// « propshow ids A+B+C » : ces objets-là, dans cet ordre (la virgule sépare les commandes de -ExecCmds).
		TArray<FString> Wanted;
		Parts[2].ParseIntoArray(Wanted, TEXT("+"));
		TArray<const USelvaItemDefinition*> Picked;
		for (const FString& Id : Wanted)
		{
			if (const USelvaItemDefinition* const* Found = Defs.FindByPredicate([&Id](const USelvaItemDefinition* Def) { return Def->ItemId.ToString() == Id; }))
			{
				Picked.Add(*Found);
			}
		}
		Defs = Picked;
	}
	else if (bRealOnly)
	{
		Defs.RemoveAll([](const USelvaItemDefinition* Def)
		{
			const FSelvaPropVisual* V = Find(Def->ItemId);
			return !V || !LoadModel(*V);
		});
	}
	const int32 PerPage = 4;
	if (Page >= 0)
	{
		const int32 First = Page * PerPage;
		Defs = TArray<const USelvaItemDefinition*>(Defs.GetData() + FMath::Min(First, Defs.Num()), FMath::Clamp(Defs.Num() - First, 0, PerPage));
	}
	const FVector Forward = FRotator(0.f, Pawn->GetActorRotation().Yaw, 0.f).Vector();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
	const int32 PerRow = Page >= 0 ? 4 : 8;
	const float Spacing = Page >= 0 ? 55.f : 90.f;
	const float Ahead = Page >= 0 ? 100.f : 130.f;
	int32 Index = 0;
	FVector Sum = FVector::ZeroVector;
	for (const USelvaItemDefinition* Def : Defs)
	{
		const int32 Row = Index / PerRow;
		const int32 Col = Index % PerRow;
		const FVector At = Pawn->GetActorLocation() + Forward * (Ahead + Row * Spacing) + Right * ((Col - (PerRow - 1) * 0.5f) * Spacing);
		if (ASelvaItemPickup* Pickup = ASelvaItemPickup::SpawnPickup(Pawn->GetWorld(), Def->ItemId, 1, At, Pawn->GetActorRotation().Yaw + 90.f))
		{
			Shown.Add(Pickup);
			Sum += Pickup->GetActorLocation();
			UE_LOG(LogSelva, Log, TEXT("[Props] %s rangée %d colonne %d en %s"), *Def->ItemId.ToString(), Row + 1, Col + 1, *Pickup->GetActorLocation().ToCompactString());
		}
		++Index;
	}
	if (Shown.Num() > 0 && !(Parts.Num() > 3 && FCString::Atof(*Parts[3]) <= 0.f))
	{
		// Éclairage de studio : les captures sous la canopée sont trop sombres pour juger les matériaux.
		FActorSpawnParameters LightParams;
		LightParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (APointLight* Light = Pawn->GetWorld()->SpawnActor<APointLight>(Sum / Shown.Num() + FVector(-60.f, 0.f, 140.f), FRotator::ZeroRotator, LightParams))
		{
			Light->PointLightComponent->SetIntensityUnits(ELightUnits::Candelas);
			Light->PointLightComponent->SetIntensity(Parts.Num() > 3 ? FCString::Atof(*Parts[3]) : 150.f);
			Light->PointLightComponent->SetAttenuationRadius(600.f);
			Shown.Add(Light);
		}
	}
	if (AController* Controller = Pawn->GetController(); Controller && Shown.Num() > 0)
	{
		FVector Eye;
		FRotator Unused;
		Pawn->GetActorEyesViewPoint(Eye, Unused);
		Controller->SetControlRotation((Sum / FMath::Max(1, Shown.Num() - 1) - Eye).Rotation());
	}
	UE_LOG(LogSelva, Log, TEXT("[Props] %d objets posés devant %s"), Index, *Pawn->GetName());
	return true;
#else
	return false;
#endif
}
