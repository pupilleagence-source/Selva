// Selva - fiche d'un type d'ennemi.

#include "SelvaEnemyArchetype.h"
#include "SelvaAieule.h"

#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

USelvaEnemyArchetype* USelvaEnemyArchetype::GetDefaultGreffe()
{
	static TStrongObjectPtr<USelvaEnemyArchetype> Greffe;
	if (!Greffe.IsValid())
	{
		USelvaEnemyArchetype* A = NewObject<USelvaEnemyArchetype>(GetTransientPackage(), TEXT("SelvaArchetype_GreffeDefaut"));
		A->DisplayName = NSLOCTEXT("Selva", "Greffe", "Greffé");
		// Valeurs par défaut de la classe : 1,80 m, 60 PV (3 coups de hache), 12 dégâts par coup.
		A->DamageZones.Add(TEXT("head"), 2.f);
		A->DamageZones.Add(TEXT("neck_01"), 1.5f);

		// Racines provisoires : avant-bras (sortent des manches vers la main), col, bouche.
		// Repères du mannequin : l'axe X des os des bras suit le membre vers la main (côté droit : -X).
		auto Root = [A](const TCHAR* Bone, FVector Loc, FRotator Rot, FVector Scale)
		{
			FSelvaRootSpec Spec;
			Spec.Bone = Bone;
			Spec.Location = Loc;
			Spec.Rotation = Rot;
			Spec.Scale = Scale;
			A->Roots.Add(Spec);
		};
		Root(TEXT("lowerarm_l"), FVector(22.f, 2.f, 0.f), FRotator(-80.f, 0.f, 0.f), FVector(0.025f, 0.025f, 0.32f));
		Root(TEXT("lowerarm_l"), FVector(20.f, -3.f, 2.f), FRotator(-100.f, 20.f, 0.f), FVector(0.018f, 0.018f, 0.26f));
		Root(TEXT("lowerarm_r"), FVector(-22.f, -2.f, 0.f), FRotator(80.f, 0.f, 0.f), FVector(0.025f, 0.025f, 0.32f));
		Root(TEXT("lowerarm_r"), FVector(-20.f, 3.f, -2.f), FRotator(100.f, -20.f, 0.f), FVector(0.018f, 0.018f, 0.26f));
		Root(TEXT("neck_01"), FVector(4.f, 6.f, 0.f), FRotator(0.f, 0.f, 35.f), FVector(0.02f, 0.02f, 0.22f));
		Root(TEXT("neck_01"), FVector(4.f, -6.f, 0.f), FRotator(0.f, 0.f, -35.f), FVector(0.02f, 0.02f, 0.2f));
		Root(TEXT("head"), FVector(4.f, 9.f, 0.f), FRotator(0.f, 0.f, 80.f), FVector(0.022f, 0.022f, 0.16f));

		A->BuiltInId = TEXT("greffe");
		Greffe.Reset(A);
	}
	return Greffe.Get();
}

namespace
{
	FSelvaShapeSpec MakeShape(ESelvaShapeKind Kind, FVector Location, FRotator Rotation, FVector Scale, FLinearColor Color, FVector Offset = FVector::ZeroVector)
	{
		FSelvaShapeSpec Spec;
		Spec.Shape = Kind;
		Spec.Bone = NAME_None; // attaché à la capsule : stable, repères connus (X devant, Z haut)
		Spec.Location = Location;
		Spec.Rotation = Rotation;
		Spec.Scale = Scale;
		Spec.Color = Color;
		Spec.Offset = Offset;
		return Spec;
	}

	USelvaEnemyArchetype* MakeVeilleur()
	{
		USelvaEnemyArchetype* A = NewObject<USelvaEnemyArchetype>(GetTransientPackage(), TEXT("SelvaArchetype_Veilleur"));
		A->BuiltInId = TEXT("veilleur");
		A->DisplayName = NSLOCTEXT("Selva", "Veilleur", "Veilleur");
		A->Behavior = ESelvaEnemyBehavior::Watcher;
		A->bImpressive = true;
		A->MaxHealth = 90.f;
		A->Height = 240.f;
		A->BodyWidthScale = 0.6f;
		A->WalkSpeed = 110.f;
		A->RunSpeed = 380.f;
		A->SightRadius = 3200.f;
		A->LoseSightRadius = 3800.f;
		A->PeripheralVisionAngle = 80.f;   // des yeux dans la paume : il voit large
		A->AttackRange = 120.f;
		A->AttackDamage = 18.f;            // sans bras : il se jette de tout son poids
		A->AttackWindup = 0.6f;
		A->AttackCooldown = 2.2f;
		A->LampReaction = ESelvaLightReaction::FreezesInBeam;   // lampe ou frontale braquée sur lui
		A->TorchReaction = ESelvaLightReaction::FreezesInBeam;  // une torche qui le touche le fige aussi
		A->FireReaction = ESelvaLightReaction::Avoids;          // la lueur d'un feu ne le fige pas
		A->bHeadLamp = false;
		A->BodyColor = FLinearColor(0.32f, 0.27f, 0.24f);   // peau grise tendue
		A->RootColor = FLinearColor(0.35f, 0.05f, 0.04f);   // plaies
		A->DamageZones.Add(TEXT("neck_01"), 2.f);           // le poignet sous la main
		A->HiddenBones = { TEXT("head"), TEXT("upperarm_l"), TEXT("upperarm_r") };
		A->WalkPlayRate = 0.65f;

		// Une grande main ouverte à la place de la tête, paume vers l'avant, des yeux dans la paume.
		// Repères de la capsule avant mise à l'échelle (le mannequin fait 180 cm, Z = 0 au milieu).
		const FLinearColor Skin(0.36f, 0.30f, 0.27f);
		const FLinearColor Wound(0.33f, 0.03f, 0.03f);
		const FLinearColor Eye(0.92f, 0.88f, 0.62f);
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Cylinder, FVector(2.f, 0.f, 70.f), FRotator::ZeroRotator, FVector(0.07f, 0.07f, 0.18f), Skin)); // poignet
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Sphere, FVector(4.f, 0.f, 90.f), FRotator::ZeroRotator, FVector(0.08f, 0.26f, 0.28f), Skin)); // paume
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Sphere, FVector(5.f, 4.f, 86.f), FRotator::ZeroRotator, FVector(0.05f, 0.06f, 0.08f), Wound)); // plaie ouverte
		FSelvaShapeSpec EyeA = MakeShape(ESelvaShapeKind::Sphere, FVector(8.f, -5.f, 94.f), FRotator::ZeroRotator, FVector(0.035f), Eye);
		EyeA.bUnlit = true;
		FSelvaShapeSpec EyeB = EyeA;
		EyeB.Location = FVector(8.f, 5.f, 95.f);
		FSelvaShapeSpec EyeC = EyeA;
		EyeC.Location = FVector(8.f, 0.f, 84.f);
		EyeC.Scale = FVector(0.03f);
		A->Shapes.Append({ EyeA, EyeB, EyeC });
		// Doigts : pivot en haut de la paume, ils se referment un par un vers l'avant sous la lumière.
		const float FingerY[] = { -9.f, -3.f, 3.f, 9.f };
		const float FingerLen[] = { 0.20f, 0.25f, 0.24f, 0.18f };
		for (int32 I = 0; I < 4; ++I)
		{
			FSelvaShapeSpec Finger = MakeShape(ESelvaShapeKind::Cylinder, FVector(4.f, FingerY[I], 103.f), FRotator(0.f, 0.f, FingerY[I] * 0.8f),
				FVector(0.035f, 0.035f, FingerLen[I]), Skin, FVector(0.f, 0.f, FingerLen[I] * 50.f));
			Finger.FrozenRotation = FRotator(-115.f, 0.f, 0.f);
			Finger.FrozenDelay = 0.12f * I;
			A->Shapes.Add(Finger);
		}
		FSelvaShapeSpec Thumb = MakeShape(ESelvaShapeKind::Cylinder, FVector(4.f, 13.f, 86.f), FRotator(0.f, 0.f, 55.f), FVector(0.04f, 0.04f, 0.16f), Skin, FVector(0.f, 0.f, 8.f));
		Thumb.FrozenRotation = FRotator(-90.f, 0.f, -40.f);
		Thumb.FrozenDelay = 0.5f;
		A->Shapes.Add(Thumb);
		return A;
	}

	USelvaEnemyArchetype* MakeSouriant()
	{
		USelvaEnemyArchetype* A = NewObject<USelvaEnemyArchetype>(GetTransientPackage(), TEXT("SelvaArchetype_Souriant"));
		A->BuiltInId = TEXT("souriant");
		A->DisplayName = NSLOCTEXT("Selva", "Souriant", "Souriant");
		A->Behavior = ESelvaEnemyBehavior::Smiler;
		A->bImpressive = true;
		A->MaxHealth = 120.f;              // il ne se bat pas : il faut le fuir ou le tenir du regard
		A->Height = 185.f;
		A->WalkSpeed = 0.f;
		A->RunSpeed = 2000.f;
		A->SprintSpeed = 2000.f;
		A->MaxAcceleration = 20000.f;      // plein sprint presque d'un coup
		A->WanderRadius = 0.f;             // il ne rôde pas : il attend qu'on le voie
		A->AttackRange = 70.f;
		A->ContactDamage = 35.f;
		A->bFaceOnKill = true;           // on ne le tue qu'en le regardant, de face
		A->LampReaction = ESelvaLightReaction::Indifferent; // la lumière ne compte pas, seul le regard
		A->TorchReaction = ESelvaLightReaction::Indifferent;
		A->FireReaction = ESelvaLightReaction::Indifferent;
		A->bHeadLamp = false;
		A->BodyColor = FLinearColor(0.55f, 0.50f, 0.46f);   // pâle, propre : trop humain
		A->WalkPlayRate = 1.f;
		// Un sourire trop large, trop blanc, et deux yeux noirs.
		const FLinearColor Teeth(0.95f, 0.94f, 0.88f);
		const FLinearColor Gum(0.45f, 0.06f, 0.07f);
		const FLinearColor Dark(0.01f, 0.01f, 0.01f);
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Cube, FVector(13.f, 0.f, 70.f), FRotator(0.f, 0.f, 0.f), FVector(0.02f, 0.13f, 0.035f), Gum));
		FSelvaShapeSpec Smile = MakeShape(ESelvaShapeKind::Cube, FVector(14.f, 0.f, 70.5f), FRotator::ZeroRotator, FVector(0.02f, 0.12f, 0.02f), Teeth);
		Smile.bUnlit = true; // se voit même dans le noir
		A->Shapes.Add(Smile);
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Sphere, FVector(12.f, -3.5f, 78.f), FRotator::ZeroRotator, FVector(0.025f), Dark));
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Sphere, FVector(12.f, 3.5f, 78.f), FRotator::ZeroRotator, FVector(0.025f), Dark));
		return A;
	}
	/** Membre : cylindre qui part du pivot dans la direction (roulis, lacet), longueur en mètres de forme. */
	FSelvaShapeSpec MakeLimb(const FVector& From, float Roll, float Yaw, float Length, float Thickness, const FLinearColor& Color, FName Part = NAME_None)
	{
		FSelvaShapeSpec Spec = MakeShape(ESelvaShapeKind::Cylinder, From, FRotator(0.f, Yaw, Roll), FVector(Thickness, Thickness, Length), Color, FVector(0.f, 0.f, Length * 50.f));
		Spec.Part = Part;
		return Spec;
	}

	USelvaEnemyArchetype* MakeEntrelacs()
	{
		USelvaEnemyArchetype* A = NewObject<USelvaEnemyArchetype>(GetTransientPackage(), TEXT("SelvaArchetype_Entrelacs"));
		A->BuiltInId = TEXT("entrelacs");
		A->DisplayName = NSLOCTEXT("Selva", "Entrelacs", "Entrelacs");
		A->Behavior = ESelvaEnemyBehavior::Crawler;
		A->MaxHealth = 70.f;
		A->Height = 150.f;
		A->WalkSpeed = 120.f;
		A->RunSpeed = 520.f;
		A->BurstSpeed = 950.f;              // bonds très rapides, arrêts nets
		A->MaxAcceleration = 9000.f;
		A->AttackRange = 110.f;
		A->AttackDamage = 14.f;
		A->AttackWindup = 0.3f;
		A->AttackCooldown = 1.3f;
		A->LampReaction = ESelvaLightReaction::Flees;   // fuit une lumière vive braquée sur lui
		A->TorchReaction = ESelvaLightReaction::BacksAway;
		A->FireReaction = ESelvaLightReaction::Avoids;
		A->bSporesOnHit = true;
		A->bClimbs = true;                  // murs et plafonds, tombe sur sa proie
		A->bHideMannequin = true;
		A->bHeadLamp = false;
		A->MinSurfaceTier = 3;              // une créature des grottes
		A->BodyColor = FLinearColor(0.36f, 0.29f, 0.26f);
		// Un torse humain couché, la tête pendante, six bras et trois jambes tressés de racines,
		// des champignons en console sur le dos. Repères de la capsule avant mise à l'échelle (sol à -90).
		const FLinearColor Flesh(0.38f, 0.31f, 0.28f);
		const FLinearColor Root(0.18f, 0.10f, 0.05f);
		const FLinearColor Fungus(0.62f, 0.42f, 0.18f);
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Cylinder, FVector(0.f, 0.f, -45.f), FRotator(90.f, 0.f, 0.f), FVector(0.26f, 0.32f, 0.95f), Flesh)); // torse
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Sphere, FVector(54.f, 0.f, -42.f), FRotator::ZeroRotator, FVector(0.2f, 0.18f, 0.22f), Flesh));      // tête pendante
		const float ArmX[] = { 30.f, 8.f, -14.f };
		const float ArmYaw[] = { -30.f, 0.f, 22.f };
		for (int32 I = 0; I < 3; ++I)
		{
			A->Shapes.Add(MakeLimb(FVector(ArmX[I], 13.f, -40.f), -110.f, ArmYaw[I], 1.25f, 0.06f, Flesh));
			A->Shapes.Add(MakeLimb(FVector(ArmX[I], -13.f, -40.f), 110.f, -ArmYaw[I], 1.25f, 0.06f, Flesh));
			A->Shapes.Add(MakeLimb(FVector(ArmX[I], 13.f, -42.f), -112.f, ArmYaw[I] + 4.f, 1.2f, 0.025f, Root)); // racine tressée
			A->Shapes.Add(MakeLimb(FVector(ArmX[I], -13.f, -42.f), 112.f, -ArmYaw[I] - 4.f, 1.2f, 0.025f, Root));
		}
		A->Shapes.Add(MakeLimb(FVector(-45.f, 10.f, -42.f), -110.f, 60.f, 1.1f, 0.07f, Root));   // jambes
		A->Shapes.Add(MakeLimb(FVector(-45.f, -10.f, -42.f), 110.f, -60.f, 1.1f, 0.07f, Root));
		A->Shapes.Add(MakeLimb(FVector(-48.f, 0.f, -42.f), -110.f, 90.f, 1.0f, 0.07f, Root));
		const FVector FungusAt[] = { FVector(12.f, -8.f, -31.f), FVector(-14.f, 7.f, -31.f), FVector(-32.f, -5.f, -32.f) };
		for (const FVector& At : FungusAt)
		{
			FSelvaShapeSpec F = MakeShape(ESelvaShapeKind::Sphere, At, FRotator(0.f, At.X * 3.f, 8.f), FVector(0.17f, 0.12f, 0.05f), Fungus);
			F.Part = TEXT("fungus");
			A->Shapes.Add(F);
		}
		return A;
	}

	USelvaEnemyArchetype* MakeSouche()
	{
		USelvaEnemyArchetype* A = NewObject<USelvaEnemyArchetype>(GetTransientPackage(), TEXT("SelvaArchetype_Souche"));
		A->BuiltInId = TEXT("souche");
		A->DisplayName = NSLOCTEXT("Selva", "Souche", "Souche");
		A->Behavior = ESelvaEnemyBehavior::Stump;
		A->bImpressive = true;
		A->MaxHealth = 400.f;
		A->Height = 320.f;
		A->WalkSpeed = 50.f;
		A->RunSpeed = 85.f;                 // marche lente
		A->WanderRadius = 600.f;
		A->AttackRange = 340.f;             // ses bras attrapent tout à 4 m (bord de la capsule + 3,4 m)
		A->AttackDamage = 15.f;
		A->AttackWindup = 0.7f;
		A->AttackRecovery = 0.6f;
		A->AttackCooldown = 2.4f;
		A->StaggerDuration = 0.15f;
		A->ArmCount = 10;
		A->ArmRegrowTime = 20.f;
		A->GrabPull = 650.f;                // le joueur saisi est tiré vers le tronc
		A->RootMargin = 150.f;
		A->RootWallCooldown = 30.f;        // un mur de racines coupe la galerie derrière sa proie
		A->BarricadeDamage = 40.f;
		A->LampReaction = ESelvaLightReaction::Flees;
		A->TorchReaction = ESelvaLightReaction::BacksAway;
		A->FireReaction = ESelvaLightReaction::Avoids;
		A->bSporesOnHit = true;
		A->SporeRadius = 450.f;
		A->SporeWakeRadius = 2500.f;        // ses spores réveillent les Greffés proches
		A->bHideMannequin = true;
		A->bHeadLamp = false;
		A->MinSurfaceTier = 3;
		A->BodyColor = FLinearColor(0.2f, 0.14f, 0.09f);
		// Un tronc de chair et d'écorce, une dizaine de bras humains, quatre jambes, des visages.
		const FLinearColor BarkTint(0.2f, 0.14f, 0.09f);
		const FLinearColor Flesh(0.42f, 0.30f, 0.26f);
		const FLinearColor Face(0.58f, 0.48f, 0.43f);
		const FLinearColor Dark(0.02f, 0.01f, 0.01f);
		const FLinearColor Fungus(0.62f, 0.42f, 0.18f);
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Cylinder, FVector(0.f, 0.f, -5.f), FRotator::ZeroRotator, FVector(0.55f, 0.55f, 1.7f), BarkTint)); // tronc
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Sphere, FVector(14.f, -12.f, 5.f), FRotator::ZeroRotator, FVector(0.3f, 0.3f, 0.5f), Flesh));  // chair à vif
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Sphere, FVector(-12.f, 14.f, 35.f), FRotator::ZeroRotator, FVector(0.3f, 0.3f, 0.4f), Flesh));
		for (int32 I = 0; I < 4; ++I)
		{
			A->Shapes.Add(MakeLimb(FVector(0.f, 0.f, -62.f), -125.f, 45.f + 90.f * I - 90.f, 0.55f, 0.14f, BarkTint)); // jambes
		}
		for (int32 I = 0; I < 10; ++I)
		{
			const float Angle = 36.f * I + (I % 2) * 14.f;
			const float Rad = FMath::DegreesToRadians(Angle);
			const float Z = (I % 2) ? 22.f : 48.f;
			A->Shapes.Add(MakeLimb(FVector(FMath::Cos(Rad) * 24.f, FMath::Sin(Rad) * 24.f, Z), -100.f - (I % 3) * 8.f, Angle - 90.f, 1.0f, 0.07f, Flesh, TEXT("arm")));
		}
		const FVector FaceAt[] = { FVector(27.f, -9.f, 58.f), FVector(27.f, 10.f, 46.f), FVector(26.f, -2.f, 28.f) };
		for (const FVector& At : FaceAt)
		{
			A->Shapes.Add(MakeShape(ESelvaShapeKind::Sphere, At, FRotator::ZeroRotator, FVector(0.08f, 0.11f, 0.13f), Face));
			A->Shapes.Add(MakeShape(ESelvaShapeKind::Sphere, At + FVector(4.f, 0.f, -3.f), FRotator::ZeroRotator, FVector(0.02f, 0.05f, 0.025f), Dark)); // bouche
		}
		const float FungusAngle[] = { 120.f, 200.f, 260.f, 330.f };
		const float FungusZ[] = { 62.f, 30.f, 70.f, 8.f };
		for (int32 I = 0; I < 4; ++I)
		{
			const float Rad = FMath::DegreesToRadians(FungusAngle[I]);
			FSelvaShapeSpec F = MakeShape(ESelvaShapeKind::Sphere, FVector(FMath::Cos(Rad) * 27.f, FMath::Sin(Rad) * 27.f, FungusZ[I]), FRotator(0.f, FungusAngle[I], 0.f), FVector(0.22f, 0.2f, 0.05f), Fungus);
			F.Part = TEXT("fungus");
			A->Shapes.Add(F);
		}
		return A;
	}
}

namespace
{
	USelvaEnemyArchetype* MakeCouronne()
	{
		USelvaEnemyArchetype* A = NewObject<USelvaEnemyArchetype>(GetTransientPackage(), TEXT("SelvaArchetype_Couronne"));
		A->BuiltInId = TEXT("couronne");
		A->DisplayName = NSLOCTEXT("Selva", "Couronne", "Couronné");
		A->Behavior = ESelvaEnemyBehavior::Blind;
		A->bImpressive = true;
		A->MaxHealth = 260.f;
		A->Height = 260.f;
		A->BodyWidthScale = 1.25f;
		A->WalkSpeed = 120.f;
		A->RunSpeed = 850.f;               // la charge
		A->MaxAcceleration = 3500.f;
		A->SightRadius = 150.f;            // aveugle : il ne « voit » que ce qu'il touche
		A->LoseSightRadius = 200.f;
		A->PeripheralVisionAngle = 180.f;
		A->HearingRange = 4000.f;          // il entend tout, de loin
		A->TargetMemory = 4.f;
		A->AlertDuration = 0.f;            // pas de cri : il écoute (voir ListenPause)
		A->AttackRange = 160.f;
		A->AttackDamage = 30.f;
		A->AttackWindup = 0.5f;
		A->AttackCooldown = 2.f;
		A->LampReaction = ESelvaLightReaction::Indifferent; // aveugle : la lumière ne lui fait rien
		A->TorchReaction = ESelvaLightReaction::Indifferent;
		A->FireReaction = ESelvaLightReaction::Indifferent;
		A->bHeadLamp = false;
		A->MinSurfaceTier = 2;
		A->BodyColor = FLinearColor(0.24f, 0.21f, 0.18f);
		A->DamageZones.Add(TEXT("head"), 1.5f);
		A->WalkPlayRate = 0.7f;
		// Forme provisoire : pas d'yeux, une couronne d'excroissances osseuses autour du crâne.
		const FLinearColor Bone(0.78f, 0.72f, 0.6f);
		const FLinearColor Skin(0.3f, 0.26f, 0.22f);
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Sphere, FVector(10.f, 0.f, 76.f), FRotator::ZeroRotator, FVector(0.05f, 0.14f, 0.05f), Skin)); // bandeau de peau sur les yeux
		for (int32 I = 0; I < 7; ++I)
		{
			const float Angle = FMath::DegreesToRadians(-90.f + 30.f * I);
			A->Shapes.Add(MakeShape(ESelvaShapeKind::Cone, FVector(FMath::Cos(Angle) * 9.f, FMath::Sin(Angle) * 11.f, 88.f),
				FRotator(FMath::Sin(Angle) * 25.f, 0.f, -FMath::Cos(Angle) * 15.f), FVector(0.04f, 0.04f, 0.16f + 0.04f * (I % 3)), Bone));
		}
		return A;
	}
}

namespace
{
	// Bestiaire du lot 7 : formes provisoires (cylindres, sphères, cônes), aucun modèle importé.
	USelvaEnemyArchetype* NewType(const TCHAR* Id, const FText& Name)
	{
		USelvaEnemyArchetype* A = NewObject<USelvaEnemyArchetype>(GetTransientPackage(), *FString::Printf(TEXT("SelvaArchetype_%s"), Id));
		A->BuiltInId = Id;
		A->DisplayName = Name;
		A->bHeadLamp = false;
		return A;
	}

	USelvaEnemyArchetype* MakePendu()
	{
		USelvaEnemyArchetype* A = NewType(TEXT("pendu"), NSLOCTEXT("Selva", "Pendu", "Pendu"));
		A->Behavior = ESelvaEnemyBehavior::Hanging;
		A->MaxHealth = 70.f;
		A->Height = 180.f;
		A->WalkSpeed = 140.f;
		A->RunSpeed = 560.f;               // tombé, il court vite sur ses membres
		A->AttackDamage = 10.f;
		A->AttackCooldown = 0.9f;
		A->LampReaction = ESelvaLightReaction::Indifferent; // les lampes ne lui font rien
		A->TorchReaction = ESelvaLightReaction::BacksAway;
		A->FireReaction = ESelvaLightReaction::Avoids;
		A->bHideMannequin = true;
		A->MinSurfaceTier = 3;
		A->BodyColor = FLinearColor(0.3f, 0.27f, 0.22f);
		// Un corps emmailloté de racines, pendu par une liane : le même dessin que les formes inertes.
		const FLinearColor Wrap(0.26f, 0.2f, 0.14f);
		const FLinearColor Vine(0.12f, 0.16f, 0.06f);
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Cylinder, FVector(0.f, 0.f, -5.f), FRotator::ZeroRotator, FVector(0.32f, 0.28f, 1.6f), Wrap));
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Sphere, FVector(0.f, 0.f, 78.f), FRotator::ZeroRotator, FVector(0.24f), Wrap));
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Cylinder, FVector(0.f, 0.f, 140.f), FRotator::ZeroRotator, FVector(0.04f, 0.04f, 1.0f), Vine));
		return A;
	}

	USelvaEnemyArchetype* MakeSouffleur()
	{
		USelvaEnemyArchetype* A = NewType(TEXT("souffleur"), NSLOCTEXT("Selva", "Souffleur", "Souffleur"));
		A->MaxHealth = 80.f;
		A->Height = 195.f;
		A->BodyWidthScale = 0.8f;
		A->RunSpeed = 470.f;
		A->SightRadius = 1200.f;            // voit mal : il chasse à l'oreille
		A->LoseSightRadius = 1500.f;
		A->HearingRange = 3500.f;
		A->bHearsOnlyVoice = true;          // ignore pas et tirs, vient quand on parle
		A->bFleesOnNeckHit = true;          // un coup à la nuque le fait taire et fuir
		A->DamageZones.Add(TEXT("neck_01"), 2.f);
		A->TorchReaction = ESelvaLightReaction::BacksAway;
		A->FireReaction = ESelvaLightReaction::Flees;     // recule devant le feu
		A->LampReaction = ESelvaLightReaction::Indifferent;
		A->MinSurfaceTier = 2;
		A->BodyColor = FLinearColor(0.2f, 0.19f, 0.2f);
		const FLinearColor Sac(0.5f, 0.32f, 0.33f);
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Sphere, FVector(9.f, 0.f, 62.f), FRotator::ZeroRotator, FVector(0.16f, 0.2f, 0.12f), Sac)); // gorge gonflée
		return A;
	}

	USelvaEnemyArchetype* MakeBlinde()
	{
		USelvaEnemyArchetype* A = NewType(TEXT("blinde"), NSLOCTEXT("Selva", "Blinde", "Blindé"));
		A->bImpressive = true;
		A->MaxHealth = 320.f;
		A->Height = 230.f;
		A->BodyWidthScale = 1.5f;
		A->WalkSpeed = 100.f;
		A->RunSpeed = 700.f;                // courtes charges
		A->MaxAcceleration = 2500.f;
		A->AttackRange = 170.f;
		A->AttackDamage = 28.f;
		A->AttackCooldown = 2.2f;
		A->FrontDamageScale = 0.15f;        // carapace : presque rien de face
		A->BackDamageScale = 2.5f;          // réservoir dans le dos
		A->BarricadeDamage = 100.f;         // enfonce les barricades
		A->TorchReaction = ESelvaLightReaction::Indifferent;
		A->MinSurfaceTier = 2;
		A->BodyColor = FLinearColor(0.16f, 0.15f, 0.13f);
		const FLinearColor Plate(0.42f, 0.38f, 0.3f);
		const FLinearColor Tank(0.55f, 0.42f, 0.12f);
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Cube, FVector(22.f, 0.f, 20.f), FRotator::ZeroRotator, FVector(0.12f, 0.6f, 0.9f), Plate));   // carapace devant
		FSelvaShapeSpec Back = MakeShape(ESelvaShapeKind::Sphere, FVector(-24.f, 0.f, 35.f), FRotator::ZeroRotator, FVector(0.3f, 0.36f, 0.4f), Tank);
		Back.bUnlit = true;                 // le point faible se voit
		A->Shapes.Add(Back);
		return A;
	}

	USelvaEnemyArchetype* MakeGorge()
	{
		USelvaEnemyArchetype* A = NewType(TEXT("gorge"), NSLOCTEXT("Selva", "Gorge", "Gorgé"));
		A->MaxHealth = 90.f;
		A->Height = 175.f;
		A->BodyWidthScale = 1.6f;
		A->RunSpeed = 360.f;
		A->LampReaction = ESelvaLightReaction::Attracted;
		A->LampAttractMultiplier = 2.f;     // les lumières l'attirent de loin
		A->TorchReaction = ESelvaLightReaction::Indifferent;
		A->FireReaction = ESelvaLightReaction::Indifferent; // il vient éteindre les feux
		A->bSpitsOnLights = true;
		A->SapBurstRadius = 900.f;
		A->MinSurfaceTier = 2;
		A->BodyColor = FLinearColor(0.3f, 0.3f, 0.12f);
		const FLinearColor Sap(0.5f, 0.55f, 0.1f);
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Sphere, FVector(5.f, 0.f, 15.f), FRotator::ZeroRotator, FVector(0.55f, 0.6f, 0.6f), Sap)); // ventre de sève
		return A;
	}

	USelvaEnemyArchetype* MakeFouisseur()
	{
		USelvaEnemyArchetype* A = NewType(TEXT("fouisseur"), NSLOCTEXT("Selva", "Fouisseur", "Fouisseur"));
		A->MaxHealth = 70.f;
		A->Height = 150.f;
		A->RunSpeed = 420.f;
		A->bBuried = true;
		A->LampReaction = ESelvaLightReaction::Indifferent;
		A->MinSurfaceTier = 1;
		A->BodyColor = FLinearColor(0.19f, 0.13f, 0.08f);
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Sphere, FVector(0.f, 0.f, -20.f), FRotator::ZeroRotator, FVector(0.5f, 0.5f, 0.3f), FLinearColor(0.14f, 0.1f, 0.06f))); // boue
		return A;
	}

	USelvaEnemyArchetype* MakeCinquieme()
	{
		USelvaEnemyArchetype* A = NewType(TEXT("cinquieme"), NSLOCTEXT("Selva", "Cinquieme", "Cinquième"));
		A->MaxHealth = 80.f;
		A->Height = 180.f;
		A->WalkSpeed = 160.f;
		A->RunSpeed = 520.f;
		A->bMimic = true;
		A->LampReaction = ESelvaLightReaction::Indifferent;
		A->TorchReaction = ESelvaLightReaction::Indifferent;
		A->MinSurfaceTier = 2;
		A->BodyColor = FLinearColor(0.33f, 0.3f, 0.27f); // une silhouette de joueur
		return A;
	}

	USelvaEnemyArchetype* MakePorteuse()
	{
		USelvaEnemyArchetype* A = NewType(TEXT("porteuse"), NSLOCTEXT("Selva", "Porteuse", "Porteuse"));
		A->bImpressive = true;
		A->MaxHealth = 300.f;
		A->Height = 280.f;
		A->BodyWidthScale = 1.3f;
		A->WalkSpeed = 90.f;
		A->RunSpeed = 260.f;
		A->CocoonInterval = 20.f;
		A->MinSurfaceTier = 3;
		A->BodyColor = FLinearColor(0.28f, 0.22f, 0.2f);
		const FLinearColor Cocoon(0.6f, 0.55f, 0.42f);
		for (int32 I = 0; I < 3; ++I)
		{
			A->Shapes.Add(MakeShape(ESelvaShapeKind::Sphere, FVector(-25.f, (I - 1) * 16.f, 30.f + I * 12.f), FRotator::ZeroRotator, FVector(0.2f, 0.2f, 0.3f), Cocoon));
		}
		return A;
	}

	USelvaEnemyArchetype* MakeEchassier()
	{
		USelvaEnemyArchetype* A = NewType(TEXT("echassier"), NSLOCTEXT("Selva", "Echassier", "Échassier"));
		A->bImpressive = true;
		A->MaxHealth = 260.f;
		A->Height = 400.f;
		A->BodyWidthScale = 0.6f;
		A->WalkSpeed = 160.f;
		A->RunSpeed = 520.f;
		A->AttackRange = 320.f;             // saisit d'en haut
		A->AttackDamage = 26.f;
		A->DamageZones.Add(TEXT("calf_l"), 2.f);
		A->DamageZones.Add(TEXT("calf_r"), 2.f);
		A->MinSurfaceTier = 4;
		A->BodyColor = FLinearColor(0.25f, 0.22f, 0.2f);
		return A;
	}

	/** Enraciné : un humain qui vit avec la forêt (clan, acte 1). Pas un mutant : pas de racines, pas de lampe,
	 *  aucune voix. Pour l'instant il ne sert qu'aux silhouettes de la première nuit (USelvaFirstNight), qui
	 *  observent le camp sans attaquer. Corps provisoire : le mannequin en vêtements de terre et de mousse. */
	USelvaEnemyArchetype* MakeEnracine()
	{
		USelvaEnemyArchetype* A = NewType(TEXT("enracine"), NSLOCTEXT("Selva", "Enracine", "Enraciné"));
		A->MaxHealth = 80.f;
		A->Height = 176.f;
		A->BodyWidthScale = 0.95f;
		A->WalkSpeed = 110.f;              // pas posés, sans bruit
		A->RunSpeed = 420.f;
		A->WanderPause = FVector2D(6.f, 14.f); // reste longtemps immobile
		A->WalkPlayRate = 1.f;             // gestes humains, pas ceux d'un mutant
		A->SightRadius = 3500.f;
		A->LoseSightRadius = 4500.f;
		A->LampReaction = ESelvaLightReaction::Indifferent; // une lampe ne l'attire pas
		A->TorchReaction = ESelvaLightReaction::BacksAway;
		A->FireReaction = ESelvaLightReaction::Avoids;      // au bord de la lumière, jamais dedans
		A->FireProwlMargin = 400.f;
		A->bSilent = true;
		A->MinSurfaceTier = 1;             // sans effet : il vit en surface, il ne sort pas des grottes
		A->BodyColor = FLinearColor(0.09f, 0.1f, 0.06f);
		// Capuche de feuilles et de mousse (forme provisoire), légèrement plus large que la tête.
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Sphere, FVector(-3.f, 0.f, 80.f), FRotator::ZeroRotator, FVector(0.27f, 0.25f, 0.3f), FLinearColor(0.07f, 0.09f, 0.05f)));
		return A;
	}

	USelvaEnemyArchetype* MakeNoye()
	{
		USelvaEnemyArchetype* A = NewType(TEXT("noye"), NSLOCTEXT("Selva", "Noye", "Noyé"));
		A->Behavior = ESelvaEnemyBehavior::Drowned;
		A->MaxHealth = 70.f;
		A->Height = 175.f;
		A->BodyWidthScale = 1.2f;           // gonflé d'eau
		A->WalkSpeed = 120.f;
		A->RunSpeed = 300.f;               // lourd hors de l'eau
		A->SwimSpeed = 650.f;              // très vif dans l'eau
		A->LampReaction = ESelvaLightReaction::Indifferent;
		A->MinSurfaceTier = 1;
		A->BodyColor = FLinearColor(0.42f, 0.45f, 0.4f);
		A->Shapes.Add(MakeShape(ESelvaShapeKind::Sphere, FVector(0.f, 0.f, 0.f), FRotator::ZeroRotator, FVector(0.55f, 0.5f, 0.95f), FLinearColor(0.38f, 0.4f, 0.36f))); // un sac gorgé d'eau
		return A;
	}
}

USelvaEnemyArchetype* USelvaEnemyArchetype::GetBuiltIn(FName Id)
{
	if (Id.IsNone() || Id == TEXT("greffe"))
	{
		return GetDefaultGreffe();
	}
	static TStrongObjectPtr<USelvaEnemyArchetype> Veilleur;
	static TStrongObjectPtr<USelvaEnemyArchetype> Souriant;
	if (Id == TEXT("veilleur"))
	{
		if (!Veilleur.IsValid())
		{
			Veilleur.Reset(MakeVeilleur());
		}
		return Veilleur.Get();
	}
	if (Id == TEXT("souriant"))
	{
		if (!Souriant.IsValid())
		{
			Souriant.Reset(MakeSouriant());
		}
		return Souriant.Get();
	}
	static TStrongObjectPtr<USelvaEnemyArchetype> Entrelacs;
	static TStrongObjectPtr<USelvaEnemyArchetype> Souche;
	if (Id == TEXT("entrelacs"))
	{
		if (!Entrelacs.IsValid())
		{
			Entrelacs.Reset(MakeEntrelacs());
		}
		return Entrelacs.Get();
	}
	if (Id == TEXT("souche"))
	{
		if (!Souche.IsValid())
		{
			Souche.Reset(MakeSouche());
		}
		return Souche.Get();
	}
	// Bestiaire suivant (lots 6 et 7) : fabriqué à la demande, gardé ensuite.
	static TMap<FName, TStrongObjectPtr<USelvaEnemyArchetype>> More;
	if (TStrongObjectPtr<USelvaEnemyArchetype>* Found = More.Find(Id))
	{
		return Found->Get();
	}
	USelvaEnemyArchetype* Made = nullptr;
	if (Id == TEXT("couronne"))
	{
		Made = MakeCouronne();
	}
	else if (Id == TEXT("pendu"))
	{
		Made = MakePendu();
	}
	else if (Id == TEXT("souffleur"))
	{
		Made = MakeSouffleur();
	}
	else if (Id == TEXT("blinde"))
	{
		Made = MakeBlinde();
	}
	else if (Id == TEXT("gorge"))
	{
		Made = MakeGorge();
	}
	else if (Id == TEXT("fouisseur"))
	{
		Made = MakeFouisseur();
	}
	else if (Id == TEXT("cinquieme"))
	{
		Made = MakeCinquieme();
	}
	else if (Id == TEXT("porteuse"))
	{
		Made = MakePorteuse();
	}
	else if (Id == TEXT("echassier"))
	{
		Made = MakeEchassier();
	}
	else if (Id == TEXT("noye"))
	{
		Made = MakeNoye();
	}
	else if (Id == TEXT("enracine"))
	{
		Made = MakeEnracine();
	}
	if (Made)
	{
		More.Add(Id, TStrongObjectPtr<USelvaEnemyArchetype>(Made));
		return Made;
	}
	if (Id == TEXT("aieule"))
	{
		return SelvaAieule::GetArchetype(); // mini-boss de la cache de la cascade
	}
	return nullptr;
}
