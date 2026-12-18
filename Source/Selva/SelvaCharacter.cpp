// Selva - personnage joueur à la première personne, répliqué.

#include "SelvaCharacter.h"
#include "SelvaAudio.h"

#include "SelvaWaterVolume.h"
#include "SelvaSwimComponent.h"
#include "SelvaSwimMovement.h"
#include "SelvaSwimTests.h"

#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/BlendSpace.h"
#include "Camera/CameraComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "TwoBoneIK.h"
#include "Engine/SkeletalMesh.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "InputTriggers.h"
#include "Kismet/GameplayStatics.h"
#include "EngineUtils.h"
#include "Engine/NetDriver.h"
#include "HAL/IConsoleManager.h"
#include "RenderCore.h"
#include "RHI.h"
#include "Scalability.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "Misc/Paths.h"
#include "Selva.h"
#include "SelvaLog.h"
#include "SelvaRock.h"
#include "SelvaRockTests.h"
#include "SelvaFoliageCut.h"
#include "SelvaFoliageTests.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "SelvaPlayerState.h"
#include "SelvaGameState.h"
#include "SelvaShapes.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemPickup.h"
#include "SelvaItemDefinition.h"
#include "SelvaBuildSite.h"
#include "SelvaStructureState.h"
#include "SelvaConstructionTests.h"
#include "SelvaBuildCatalog.h"
#include "SelvaCarriedLogsComponent.h"
#include "SelvaCampfireComponent.h"
#include "SelvaCraftingComponent.h"
#include "SelvaGpsComponent.h"
#include "SelvaCombatComponent.h"
#include "SelvaEquipmentComponent.h"
#include "SelvaCave.h"
#include "SelvaCaveActors.h"
#include "SelvaGameState.h"
#include "SelvaHUD.h"
#include "SelvaStructureRecipe.h"
#include "SelvaTree.h"
#include "SelvaSaveSubsystem.h"
#include "SelvaCompanionSubsystem.h"
#include "SelvaAITypes.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaPlayerLightComponent.h"
#include "SelvaDownedComponent.h"
#include "SelvaWatchSubsystem.h"
#include "SelvaMutantTests.h"
#include "SelvaVoice.h"
#include "SelvaWater.h"
#include "SelvaAnimal.h"
#include "SelvaArrow.h"
#include "SelvaPoiseComponent.h"
#include "SelvaSkillsComponent.h"
#include "SelvaClimbComponent.h"
#include "SelvaCacheTests.h"
#include "SelvaPropVisuals.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"
#include "Components/ChildActorComponent.h"
#include "Retargeter/IKRetargeter.h"
#include "SelvaElioAnimInstance.h"

ASelvaCharacter::ASelvaCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<USelvaCharacterMovement>(ACharacter::CharacterMovementComponentName))
{
	// Tick utilisé uniquement par le joueur local (visée + aperçu de construction).
	PrimaryActorTick.bCanEverTick = true;

	// Réplication : l'acteur et son mouvement sont répliqués par le serveur.
	bReplicates = true;
	SetReplicateMovement(true);

	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.f);

	// Première personne : le corps suit le lacet (yaw) du contrôleur, la caméra suit aussi le tangage.
	bUseControllerRotationYaw = true;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;

	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->bOrientRotationToMovement = false;
	Movement->MaxWalkSpeed = BaseWalkSpeed; // réduite par la charge (UpdateCarrySpeed)
	Movement->JumpZVelocity = 420.f;
	Movement->AirControl = 0.35f;
	// Accroupi : capsule de 84 cm pour passer les boyaux de grotte (0,9 m), répliqué par le moteur (bIsCrouched).
	Movement->NavAgentProps.bCanCrouch = true;
	Movement->SetCrouchedHalfHeight(42.f);
	Movement->MaxWalkSpeedCrouched = 200.f;
	Movement->bCanWalkOffLedgesWhenCrouching = true;
	// Nage (eau de surface ASelvaWaterVolume, eau des grottes) : on flotte doucement vers la surface,
	// on plonge en regardant vers le bas, Espace fait remonter.
	Movement->MaxSwimSpeed = 330.f;
	Movement->Buoyancy = 1.06f;
	Movement->GetNavAgentPropertiesRef().bCanSwim = true;

	Survival = CreateDefaultSubobject<USelvaSurvivalComponent>(TEXT("Survival"));
	Inventory = CreateDefaultSubobject<USelvaInventoryComponent>(TEXT("Inventory"));
	CarriedLogs = CreateDefaultSubobject<USelvaCarriedLogsComponent>(TEXT("CarriedLogs"));
	Crafting = CreateDefaultSubobject<USelvaCraftingComponent>(TEXT("Crafting"));
	Combat = CreateDefaultSubobject<USelvaCombatComponent>(TEXT("Combat"));
	Equipment = CreateDefaultSubobject<USelvaEquipmentComponent>(TEXT("Equipment"));
	Gps = CreateDefaultSubobject<USelvaGpsComponent>(TEXT("Gps"));
	CreateDefaultSubobject<USelvaPoiseComponent>(TEXT("Poise")); // équilibre et réactions aux coups
	CreateDefaultSubobject<USelvaClimbComponent>(TEXT("Climb")); // escalade au piolet, échelles de corde

	FirstPersonCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FirstPersonCamera"));
	FirstPersonCamera->SetupAttachment(GetCapsuleComponent());
	FirstPersonCamera->SetRelativeLocation(FVector(0.f, 0.f, 64.f)); // hauteur des yeux
	FirstPersonCamera->bUsePawnControlRotation = true;

	// Lot 2 de l'IA : lampe (L) et torche (T) provisoires, accrochées au regard ; rapport à l'hôte
	// des mutants sensibles au regard que ce joueur voit (Souriant).
	USelvaPlayerLightComponent* PlayerLight = CreateDefaultSubobject<USelvaPlayerLightComponent>(TEXT("PlayerLight"));
	PlayerLight->SetupAttachment(FirstPersonCamera);
	CreateDefaultSubobject<USelvaWatchReporterComponent>(TEXT("WatchReporter"));
	CreateDefaultSubobject<USelvaDownedComponent>(TEXT("Downed")); // à terre, ligoté, pendu (lot 4)
	CreateDefaultSubobject<USelvaVoiceActivityComponent>(TEXT("Voice")); // micro : bruit en jeu, voix volées (lot 6)
	CreateDefaultSubobject<USelvaBreathComponent>(TEXT("Breath")); // air sous l'eau (Noyés)
	Swim = CreateDefaultSubobject<USelvaSwimComponent>(TEXT("Swim")); // nage, apnée, effets sous l'eau

	// Corps provisoire : un cylindre du moteur à la taille de la capsule (Ø 84 cm, 192 cm).
	// Caché pour son propriétaire (pour ne pas boucher la vue), visible pour les autres joueurs.
	PlaceholderBody = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlaceholderBody"));
	PlaceholderBody->SetupAttachment(GetCapsuleComponent());
	PlaceholderBody->SetRelativeScale3D(FVector(0.84f, 0.84f, 1.92f));
	PlaceholderBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PlaceholderBody->SetOwnerNoSee(true);
	PlaceholderBody->SetCastShadow(true);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(SelvaShapes::CylinderPath);
	if (CylinderMesh.Succeeded())
	{
		PlaceholderBody->SetStaticMesh(CylinderMesh.Object);
	}

	// Corps animé : mannequin d'Epic livré avec le moteur (plugin MoverExamples, contenu Epic).
	// S'il est absent, le cylindre provisoire reste affiché.
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> Manny(TEXT("/MoverExamples/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
	static ConstructorHelpers::FObjectFinder<UBlendSpace> WalkRun(TEXT("/MoverExamples/Characters/Mannequins/Animations/Manny/BS_MM_WalkRun.BS_MM_WalkRun"));
	static ConstructorHelpers::FObjectFinder<UAnimSequenceBase> Jump(TEXT("/MoverExamples/Characters/Mannequins/Animations/Manny/MM_Jump.MM_Jump"));
	static ConstructorHelpers::FObjectFinder<UAnimSequenceBase> Fall(TEXT("/MoverExamples/Characters/Mannequins/Animations/Manny/MM_Fall_Loop.MM_Fall_Loop"));
	// Accroupi et mort : seulement dans MoverExamples (squelette du mannequin, mêmes os que le
	// Survival Character : le moteur fait la correspondance par nom d'os).
	static ConstructorHelpers::FObjectFinder<UAnimSequenceBase> CrouchIdle(TEXT("/MoverExamples/Characters/Mannequins/Animations/Manny/MM_Unarmed_Crouch_Idle.MM_Unarmed_Crouch_Idle"));
	static ConstructorHelpers::FObjectFinder<UAnimSequenceBase> CrouchWalk(TEXT("/MoverExamples/Characters/Mannequins/Animations/Manny/MM_Unarmed_Crouch_Walk_Fwd.MM_Unarmed_Crouch_Walk_Fwd"));
	static ConstructorHelpers::FObjectFinder<UAnimSequenceBase> Death(TEXT("/MoverExamples/Characters/Mannequins/Animations/Manny/MM_Death_Front_03_ExtractedRM.MM_Death_Front_03_ExtractedRM"));
	CrouchIdleAnim = CrouchIdle.Object;
	// Attente debout : le blend space de marche n'a à vitesse nulle qu'une marche sur place (MM_Walk_InPlace).
	static ConstructorHelpers::FObjectFinder<UAnimSequenceBase> Idle(TEXT("/MoverExamples/Characters/Mannequins/Animations/Manny/MM_Idle.MM_Idle"));
	CrouchWalkAnim = CrouchWalk.Object;
	DeathAnim = Death.Object;
	// Vrai personnage : « Survival Character » (Fab, gratuit), avec ses animations sur son squelette.
	// S'il est absent du projet, on retombe sur le mannequin d'Epic.
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> Survivor(TEXT("/Game/Survival_Character/Meshes/SK_Survival_Character.SK_Survival_Character"));
	static ConstructorHelpers::FObjectFinder<UBlendSpace> SurvivorWalkRun(TEXT("/Game/Survival_Character/Demo/Characters/Mannequins/Animations/Manny/BS_MM_WalkRun.BS_MM_WalkRun"));
	static ConstructorHelpers::FObjectFinder<UAnimSequenceBase> SurvivorJump(TEXT("/Game/Survival_Character/Demo/Characters/Mannequins/Animations/Manny/MM_Jump.MM_Jump"));
	static ConstructorHelpers::FObjectFinder<UAnimSequenceBase> SurvivorFall(TEXT("/Game/Survival_Character/Demo/Characters/Mannequins/Animations/Manny/MM_Fall_Loop.MM_Fall_Loop"));
	const bool bSurvivor = Survivor.Succeeded() && SurvivorWalkRun.Succeeded();
	USkeletalMesh* BodyMesh = bSurvivor ? Survivor.Object : Manny.Object;
	LocomotionBlendSpace = bSurvivor ? SurvivorWalkRun.Object : WalkRun.Object;
	JumpAnim = bSurvivor ? SurvivorJump.Object : Jump.Object;
	FallAnim = bSurvivor ? SurvivorFall.Object : Fall.Object;
	static ConstructorHelpers::FObjectFinder<UAnimSequenceBase> SurvivorIdle(TEXT("/Game/Survival_Character/Demo/Characters/Mannequins/Animations/Manny/MM_Idle.MM_Idle"));
	IdleAnim = bSurvivor && SurvivorIdle.Succeeded() ? SurvivorIdle.Object : Idle.Object;
	if (BodyMesh)
	{
		USkeletalMeshComponent* Body = GetMesh();
		Body->SetSkeletalMesh(BodyMesh);
		Body->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -96.f), FRotator(0.f, -90.f, 0.f));
		Body->SetOwnerNoSee(true); // en vue subjective, on ne voit pas son propre corps
		Body->SetAnimationMode(EAnimationMode::AnimationBlueprint);
		Body->SetAnimInstanceClass(USelvaBodyAnimInstance::StaticClass());
		Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
		PlaceholderBody->SetVisibility(false);
		PlaceholderBody->SetHiddenInGame(true);
	}

	// Vue subjective : les bras du même personnage, attachés à la caméra et vus par leur
	// propriétaire seulement. La pose est calculée en C++ (UpdateFirstPersonArms).
	FirstPersonArms = CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("FirstPersonArms"));
	FirstPersonArms->SetupAttachment(FirstPersonCamera);
	FirstPersonArms->SetRelativeLocationAndRotation(ArmsOffset, FRotator(0.f, -90.f, 0.f));
	FirstPersonArms->SetOnlyOwnerSee(true);
	FirstPersonArms->SetCastShadow(false);
	FirstPersonArms->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FirstPersonArms->BoundsScale = 4.f; // jamais éliminés quand ils touchent le bord de l'écran
	if (BodyMesh)
	{
		FirstPersonArms->SetSkinnedAsset(BodyMesh);
	}

	// Hache de pompier (pack gratuit « Fire Axe », importé comme maillage squelettique à un os) :
	// une en vue subjective, une dans la main du corps pour les autres joueurs.
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> AxeMesh(TEXT("/Game/Fab/Fire_Axe/SM_FireAxe.SM_FireAxe"));
	USkeletalMeshComponent* FirstAxe = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("FirstPersonAxe"));
	FirstAxe->SetupAttachment(FirstPersonArms, TEXT("hand_r"));
	FirstAxe->SetOnlyOwnerSee(true);
	FirstAxe->SetCastShadow(false);
	FirstAxe->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FirstAxe->BoundsScale = 4.f;
	FirstPersonAxe = FirstAxe;
	USkeletalMeshComponent* OtherAxe = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("BodyAxe"));
	OtherAxe->SetupAttachment(GetMesh(), TEXT("hand_r"));
	OtherAxe->SetOwnerNoSee(true);
	OtherAxe->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BodyAxe = OtherAxe;
	if (AxeMesh.Succeeded() && BodyMesh)
	{
		FirstAxe->SetSkeletalMeshAsset(AxeMesh.Object);
		OtherAxe->SetSkeletalMeshAsset(AxeMesh.Object);
	}

	// Sons du moteur (interface VR), provisoires.
	static ConstructorHelpers::FObjectFinder<USoundBase> Pickup(TEXT("/Engine/VREditor/Sounds/UI/Object_PickUp.Object_PickUp"));
	static ConstructorHelpers::FObjectFinder<USoundBase> Build(TEXT("/Engine/VREditor/Sounds/UI/Foliage_Placed.Foliage_Placed"));
	static ConstructorHelpers::FObjectFinder<USoundBase> Denied(TEXT("/Engine/VREditor/Sounds/UI/Invalid_Action.Invalid_Action"));
	PickupSound = Pickup.Object;

	// Structures constructibles par défaut (Data Assets du projet, éditables sans code).
	BuildRecipes.Add(TSoftObjectPtr<USelvaStructureRecipe>(FSoftObjectPath(TEXT("/Game/Construction/DA_Structure_Abri.DA_Structure_Abri"))));
	BuildRecipes.Add(TSoftObjectPtr<USelvaStructureRecipe>(FSoftObjectPath(TEXT("/Game/Construction/DA_Structure_FeuDeCamp.DA_Structure_FeuDeCamp"))));
	BuildSound = Build.Object;
	DeniedSound = Denied.Object;
}

void ASelvaCharacter::BeginPlay()
{
	Super::BeginPlay();
	SetupElioBody();
	// Corps provisoire couleur toile kaki, pour que les autres joueurs le distinguent du décor.
	SelvaShapes::ApplyColor(PlaceholderBody, FLinearColor(0.30f, 0.24f, 0.13f), 0.9f);
	if (BodyAxe)
	{
		BodyAxe->SetRelativeTransform(FTransform(AxeRotation, AxeLocation, FVector(AxeScale)));
	}
#if !UE_BUILD_SHIPPING
	if (const USkeletalMeshComponent* Axe = Cast<USkeletalMeshComponent>(FirstPersonAxe))
	{
		if (const USkeletalMesh* AxeAsset = Axe->GetSkeletalMeshAsset())
		{
			const FBoxSphereBounds MeshBounds = AxeAsset->GetBounds();
			UE_LOG(LogTemp, Display, TEXT("[Selva] Hache : origine %s, demi-etendue %s"), *MeshBounds.Origin.ToString(), *MeshBounds.BoxExtent.ToString());
		}
	}
#endif
}

// ---------------------------------------------------------------------------------------
// Vue subjective : bras et hache
// ---------------------------------------------------------------------------------------

bool ASelvaCharacter::ComputeLeftPalmFrame(const FReferenceSkeleton& Ref, FTransform& Out)
{
	const TArray<FTransform>& RefPose = Ref.GetRefBonePose();
	const int32 HandL = Ref.FindBoneIndex(TEXT("hand_l"));
	const int32 MiddleL = Ref.FindBoneIndex(TEXT("middle_01_l"));
	const int32 IndexL = Ref.FindBoneIndex(TEXT("index_01_l"));
	const int32 PinkyL = Ref.FindBoneIndex(TEXT("pinky_01_l"));
	if (HandL == INDEX_NONE || MiddleL == INDEX_NONE || IndexL == INDEX_NONE || PinkyL == INDEX_NONE)
	{
		return false;
	}
	auto RefCS = [&Ref, &RefPose](int32 Bone)
	{
		FTransform Result = RefPose[Bone];
		for (int32 Parent = Ref.GetParentIndex(Bone); Parent != INDEX_NONE; Parent = Ref.GetParentIndex(Parent))
		{
			Result = Result * RefPose[Parent];
		}
		return Result;
	};
	const FTransform HandCS = RefCS(HandL);
	const FVector Knuckles = HandCS.InverseTransformPosition(RefCS(MiddleL).GetLocation());
	const FVector IndexP = HandCS.InverseTransformPosition(RefCS(IndexL).GetLocation());
	const FVector PinkyP = HandCS.InverseTransformPosition(RefCS(PinkyL).GetLocation());
	const FVector FingerDir = Knuckles.GetSafeNormal();
	const FVector TowardIndex = (IndexP - PinkyP).GetSafeNormal();
	// Main gauche : paume = (côté index) ^ (vers les doigts) (vérifié en jeu : paume vers l'œil, pouce en haut
	// quand les doigts vont vers la droite).
	const FVector PalmOut = FVector::CrossProduct(TowardIndex, FingerDir).GetSafeNormal();
	if (PalmOut.IsNearlyZero() || TowardIndex.IsNearlyZero())
	{
		return false;
	}
	Out = FTransform(FRotationMatrix::MakeFromXZ(PalmOut, TowardIndex).ToQuat(), Knuckles);
	return true;
}

void ASelvaCharacter::UpdateFirstPersonArms(float DeltaSeconds)
{
	UPoseableMeshComponent* Arms = FirstPersonArms;
	const USkinnedAsset* Asset = Arms ? Arms->GetSkinnedAsset() : nullptr;
	if (!Asset)
	{
		return;
	}
	const FReferenceSkeleton& Ref = Asset->GetRefSkeleton();
	const TArray<FTransform>& RefPose = Ref.GetRefBonePose();
	TArray<FTransform>& Local = Arms->BoneSpaceTransforms;
	if (Local.Num() != RefPose.Num() || RefPose.Num() == 0)
	{
		return;
	}

	if (!bArmBonesCached)
	{
		bArmBonesCached = true;
		static const TCHAR* Fingers[] = { TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") };
		auto Collect = [&Ref](const TCHAR* Finger, const TCHAR* Side, TArray<int32>& Out)
		{
			for (int32 Joint = 1; Joint <= 3; ++Joint)
			{
				const int32 Bone = Ref.FindBoneIndex(FName(*FString::Printf(TEXT("%s_0%d_%s"), Finger, Joint, Side)));
				if (Bone != INDEX_NONE)
				{
					Out.Add(Bone);
				}
			}
		};
		for (const TCHAR* Finger : Fingers)
		{
			Collect(Finger, TEXT("r"), RightFingerBones);
			Collect(Finger, TEXT("l"), LeftFingerBones);
		}
		Collect(TEXT("thumb"), TEXT("r"), RightThumbBones);
		Collect(TEXT("thumb"), TEXT("l"), LeftThumbBones);

		// Repère de la paume gauche (objet plat tenu dans la main : GPS), tiré de la pose de référence.
		bHasLeftPalmFrame = ComputeLeftPalmFrame(Ref, LeftPalmFrame);
	}

	// Réglages suivis en direct (propriétés modifiables pendant le jeu depuis l'éditeur).
	Arms->SetRelativeLocation(ArmsOffset);
	if (FirstPersonAxe)
	{
		FirstPersonAxe->SetRelativeTransform(FTransform(AxeRotation, AxeLocation, FVector(AxeScale)));
	}

	// Progression du coup : armé (0 -> 0,38), frappe (0,38 -> 0,55), retour (0,55 -> 1).
	float Alpha = -1.f;
	if (SwingTime >= 0.f)
	{
		// Arrêt sur image à l'impact (provisoire) : le geste marque un temps.
		if (!(Combat && Combat->IsInHitStop()))
		{
			SwingTime += DeltaSeconds;
		}
		Alpha = SwingTime / FMath::Max(Combat ? Combat->GetAttackInterval() : SwingDuration, 0.05f);
		if (bChopPending && Alpha >= 0.5f)
		{
			bChopPending = false;
			UpdateAim();
			// Une créature à l'allonge de l'arme prend le coup ; sinon l'arbre visé.
			if (Combat && Combat->LocalMeleeImpact())
			{
			}
			else if (ASelvaEnemyCharacter* Enemy = AimedEnemy.Get())
			{
				Server_HitEnemy(Enemy);
			}
			else if (ASelvaTree* Tree = AimedTree.Get())
			{
				Server_ChopTree(Tree);
			}
			else
			{
				CutAimedFoliage();
			}
		}
		if (Alpha >= 1.f)
		{
			SwingTime = -1.f;
			Alpha = -1.f;
		}
	}
	if (DebugSwingAlpha >= 0.f)
	{
		Alpha = FMath::Min(DebugSwingAlpha, 1.f);
	}
	float WindUp = 0.f, Strike = 0.f;
	if (Alpha >= 0.f)
	{
		if (Alpha < 0.38f)
		{
			WindUp = FMath::InterpEaseOut(0.f, 1.f, Alpha / 0.38f, 2.f);
		}
		else if (Alpha < 0.55f)
		{
			Strike = FMath::InterpEaseIn(0.f, 1.f, (Alpha - 0.38f) / 0.17f, 2.f);
			WindUp = 1.f - Strike;
		}
		else
		{
			Strike = 1.f - FMath::SmoothStep(0.f, 1.f, (Alpha - 0.55f) / 0.45f);
		}
	}

	// Balancement : marche, respiration, saut.
	const FVector Velocity = GetVelocity();
	const bool bFalling = GetCharacterMovement() && GetCharacterMovement()->IsFalling();
	const float SpeedRatio = bFalling ? 0.f : FMath::Clamp(Velocity.Size2D() / FMath::Max(BaseWalkSpeed, 1.f), 0.f, 1.f);
	BobAmount = FMath::FInterpTo(BobAmount, SpeedRatio, DeltaSeconds, 8.f);
	BobPhase = FMath::Fmod(BobPhase + DeltaSeconds * (5.f + 5.f * SpeedRatio), 2.f * UE_PI);
	const float Time = GetWorld()->GetTimeSeconds();
	FVector Sway(0.f, FMath::Sin(BobPhase) * 0.9f * BobAmount, FMath::Abs(FMath::Cos(BobPhase)) * -1.1f * BobAmount);
	Sway.Z += FMath::Sin(Time * 1.5f) * 0.25f + FMath::Clamp(-Velocity.Z * 0.006f, -3.f, 3.f);

	// Gestes propres à l'arme tenue (lance : estoc) ; arc bandé : main ramenée devant l'œil.
	FVector WindUpLocation = SwingWindUpLocation, StrikeLocation = SwingStrikeLocation;
	FRotator WindUpRotation = SwingWindUpRotation, StrikeRotation = SwingStrikeRotation;
	FVector RestLocation = RightHandLocation;
	FVector LeftRestLocation = LeftHandLocation;
	bool bLeftHandBusy = false;
	if (Combat)
	{
		Combat->ModifySwing(WindUpLocation, WindUpRotation, StrikeLocation, StrikeRotation);
		FVector BowLocation;
		const float Bow = Combat->GetBowPose(BowLocation);
		RestLocation = FMath::Lerp(RestLocation, BowLocation, Bow);
		bLeftHandBusy = Combat->GetLeftHandOverride(LeftRestLocation); // torche allumée
	}
	// GPS levé : la main gauche le tient (l'appareil est accroché à l'os de la main).
	float GpsGrip = 0.f;
	FTransform GpsDevice;
	if (!bLeftHandBusy && Gps && bHasLeftPalmFrame && Gps->UsesHand() && Gps->GetWantedDeviceInCamera(GpsDevice, GpsGrip) && GpsGrip > 0.f)
	{
		bLeftHandBusy = true;
	}
	else
	{
		GpsGrip = 0.f;
	}
	ArmsSway = Sway;
	const float Idle = FMath::Max(0.f, 1.f - WindUp - Strike);
	FVector RightHand = RestLocation * Idle + WindUpLocation * WindUp + StrikeLocation * Strike + Sway;
	FRotator RightDelta = RightHandRotation + WindUpRotation * WindUp + StrikeRotation * Strike;
	FVector LeftHand = LeftRestLocation + Sway * FVector(1.f, -1.f, 1.f);
	FRotator LeftDelta = LeftHandRotation;

	// Nage : les deux bras font la brasse (mêmes cibles que les animations des bras de nage, qui
	// prennent le relais une fois dans l'eau), mêlée selon l'entrée dans l'eau.
	float SwimArms = 0.f;
	FVector SwimRightElbow = RightElbowHint, SwimLeftElbow = LeftElbowHint;
	if (const USelvaSwimComponent* SwimComp = Swim.Get())
	{
		FVector SwimRight, SwimLeft;
		FRotator SwimRightRot, SwimLeftRot;
		SwimArms = SwimComp->GetArmStroke(SwimRight, SwimLeft, SwimRightRot, SwimLeftRot);
		if (SwimArms > 0.f)
		{
			RightHand = FMath::Lerp(RightHand, SwimRight, SwimArms);
			LeftHand = FMath::Lerp(LeftHand, SwimLeft, SwimArms);
			RightDelta = FMath::Lerp(RightDelta, SwimRightRot, SwimArms);
			LeftDelta = FMath::Lerp(LeftDelta, SwimLeftRot, SwimArms);
			SwimComp->GetArmElbows(SwimRightElbow, SwimLeftElbow);
			SwimRightElbow = FMath::Lerp(RightElbowHint, SwimRightElbow, SwimArms);
			SwimLeftElbow = FMath::Lerp(LeftElbowHint, SwimLeftElbow, SwimArms);
			bLeftHandBusy = false;
		}
	}

	// Prise à deux mains : la main gauche rejoint le manche au début du coup et le lâche à la fin.
	float TwoHand = 0.f;
	if (Alpha >= 0.f)
	{
		TwoHand = FMath::Min(FMath::SmoothStep(0.f, 0.16f, Alpha), 1.f - FMath::SmoothStep(0.74f, 1.f, Alpha));
	}
	if (DebugTwoHand >= 0.f)
	{
		TwoHand = FMath::Min(DebugTwoHand, 1.f);
	}
	if (bLeftHandBusy)
	{
		TwoHand = 0.f; // la main gauche tient la torche
	}
	TwoHand *= 1.f - SwimArms;

	// Les bras ne suivent qu'en partie le tangage de la caméra : au repos les mains sont sous le
	// bord de l'écran, et elles remontent dans l'image quand le joueur regarde vers le bas.
	const float Pitch = FRotator::NormalizeAxis(GetControlRotation().Pitch);
	const float WantedReveal = FMath::Clamp(-Pitch * (1.f - ArmsPitchFollow), -ArmsRevealMaxDown, ArmsRevealMaxUp);
	ArmsReveal = FMath::FInterpTo(ArmsReveal, WantedReveal, DeltaSeconds, 14.f);
	const FRotator RevealRotation(ArmsReveal, 0.f, 0.f);
	auto Reveal = [this, &RevealRotation](const FVector& PointInCamera)
	{
		return ArmsPitchPivot + RevealRotation.RotateVector(PointInCamera - ArmsPitchPivot);
	};

	Local = RefPose;
	const int32 Neck = Ref.FindBoneIndex(TEXT("neck_01"));
	if (Neck != INDEX_NONE)
	{
		Local[Neck].SetScale3D(FVector(0.001f)); // la tête ne doit pas boucher la vue
	}
	auto Curl = [&Local, &RefPose](const TArray<int32>& Bones, const FRotator& Delta)
	{
		const FQuat Quat = Delta.Quaternion();
		for (const int32 Bone : Bones)
		{
			Local[Bone].SetRotation(RefPose[Bone].GetRotation() * Quat);
		}
	};
	// À la nage, les doigts se détendent (mains en palette).
	const float Relax = 1.f - 0.75f * SwimArms;
	Curl(RightFingerBones, RightFingerCurl * Relax);
	Curl(RightThumbBones, RightThumbCurl * Relax);
	// Sur le manche, la main gauche se referme comme la droite ; sur le GPS, autour du bord.
	const FRotator LeftFingers = (LeftFingerCurl + (RightFingerCurl - LeftFingerCurl) * TwoHand) * Relax;
	FRotator LeftThumb = (LeftThumbCurl + (RightThumbCurl - LeftThumbCurl) * TwoHand) * Relax;
	Curl(LeftFingerBones, LeftFingers);
	if (GpsGrip > 0.f)
	{
		// Sur le GPS : 1re phalange le long du dos, les suivantes autour du bord (3 os par doigt).
		for (int32 i = 0; i < LeftFingerBones.Num(); ++i)
		{
			const FRotator Wanted = Gps->GetFingerCurl(i / 3, i % 3); // os rangés index, majeur, annulaire, auriculaire
			const int32 Bone = LeftFingerBones[i];
			Local[Bone].SetRotation(RefPose[Bone].GetRotation() * (LeftFingers + (Wanted - LeftFingers) * GpsGrip).Quaternion());
		}
		for (int32 i = 0; i < LeftThumbBones.Num(); ++i)
		{
			const FRotator Wanted = (i == 0) ? Gps->GetThumbCurl() : Gps->GetThumbCurlTip();
			const int32 Bone = LeftThumbBones[i];
			Local[Bone].SetRotation(RefPose[Bone].GetRotation() * (LeftThumb + (Wanted - LeftThumb) * GpsGrip).Quaternion());
		}
	}
	else
	{
		Curl(LeftThumbBones, LeftThumb);
	}

	auto ComponentSpace = [&Local, &Ref](int32 Bone)
	{
		FTransform Result = Local[Bone];
		for (int32 Parent = Ref.GetParentIndex(Bone); Parent != INDEX_NONE; Parent = Ref.GetParentIndex(Parent))
		{
			Result = Result * Local[Parent];
		}
		return Result;
	};
	const FTransform CameraToArms = Arms->GetRelativeTransform();
	// Cibles en espace du composant. GripRotation (facultatif) impose l'orientation de la main,
	// dosée par GripWeight ; sinon la main garde son orientation par rapport à l'avant-bras.
	auto SolveArm = [&](const TCHAR* Side, const FVector& HandTarget, const FVector& ElbowTarget, const FRotator& HandDelta,
		const FQuat* GripRotation, float GripWeight) -> FTransform
	{
		const int32 Upper = Ref.FindBoneIndex(FName(*FString::Printf(TEXT("upperarm_%s"), Side)));
		const int32 Lower = Ref.FindBoneIndex(FName(*FString::Printf(TEXT("lowerarm_%s"), Side)));
		const int32 Hand = Ref.FindBoneIndex(FName(*FString::Printf(TEXT("hand_%s"), Side)));
		if (Upper == INDEX_NONE || Lower == INDEX_NONE || Hand == INDEX_NONE)
		{
			return FTransform::Identity;
		}
		FTransform UpperCS = ComponentSpace(Upper);
		FTransform LowerCS = ComponentSpace(Lower);
		FTransform HandCS = ComponentSpace(Hand);
		const FTransform HandToLower = HandCS.GetRelativeTransform(LowerCS);
		AnimationCore::SolveTwoBoneIK(UpperCS, LowerCS, HandCS, ElbowTarget, HandTarget, false, 1.0, 1.0);
		HandCS = HandToLower * LowerCS;
		HandCS.SetRotation(HandCS.GetRotation() * HandDelta.Quaternion());
		if (GripRotation && GripWeight > 0.f)
		{
			HandCS.SetRotation(FQuat::Slerp(HandCS.GetRotation(), *GripRotation, GripWeight));
		}
		Local[Upper] = UpperCS.GetRelativeTransform(ComponentSpace(Ref.GetParentIndex(Upper)));
		Local[Lower] = LowerCS.GetRelativeTransform(ComponentSpace(Ref.GetParentIndex(Lower)));
		Local[Hand] = HandCS.GetRelativeTransform(ComponentSpace(Ref.GetParentIndex(Hand)));
		return HandCS;
	};
	auto ToComponent = [&CameraToArms, &Reveal](const FVector& PointInCamera)
	{
		return CameraToArms.InverseTransformPosition(Reveal(PointInCamera));
	};
	const FTransform RightHandCS = SolveArm(TEXT("r"), ToComponent(RightHand), ToComponent(SwimRightElbow), RightDelta, nullptr, 0.f);

	// Main gauche : au repos hors de l'image ; pendant le coup, sur le manche sous la main droite.
	const FVector LeftRest = ToComponent(LeftHand);
	const FVector LeftGrip = RightHandCS.TransformPosition(LeftGripOffset);
	const FQuat LeftGripQuat = RightHandCS.GetRotation() * LeftGripRotation.Quaternion();
	if (GpsGrip > 0.f)
	{
		// La main est placée pour que l'appareil qu'elle tient soit où le GPS le veut (écran vers l'œil) :
		// main = (appareil dans la main)^-1 × appareil voulu.
		FTransform Device = GpsDevice;
		Device.SetLocation(Reveal(Device.GetLocation() + Sway * FVector(1.f, -1.f, 1.f)));
		Device.SetRotation(RevealRotation.Quaternion() * Device.GetRotation());
		const FTransform HandInCamera = Gps->GetDeviceInHand(LeftPalmFrame).Inverse() * Device;
		const FTransform HandInArms = HandInCamera.GetRelativeTransform(CameraToArms);
		const FQuat HandQuat = HandInArms.GetRotation();
		SolveArm(TEXT("l"), FMath::Lerp(LeftRest, HandInArms.GetLocation(), GpsGrip), ToComponent(SwimLeftElbow), LeftDelta, &HandQuat, GpsGrip);
	}
	else
	{
		SolveArm(TEXT("l"), FMath::Lerp(LeftRest, LeftGrip, TwoHand), ToComponent(SwimLeftElbow), LeftDelta, &LeftGripQuat, TwoHand);
	}

	Arms->RefreshBoneTransforms();
}

void ASelvaCharacter::UpdateBodyAnimation()
{
	USkeletalMeshComponent* Body = GetMesh();
	USelvaBodyAnimInstance* Anim = Body ? Cast<USelvaBodyAnimInstance>(Body->GetAnimInstance()) : nullptr;
	if (!Anim)
	{
		return;
	}
	FSelvaBodyAnimSet Set;
	Set.Locomotion = LocomotionBlendSpace;
	Set.Jump = JumpAnim;
	Set.Fall = FallAnim;
	Set.Idle = IdleAnim;
	Set.CrouchIdle = CrouchIdleAnim;
	Set.CrouchWalk = CrouchWalkAnim;
	Set.Death = DeathAnim;
	Set.CrouchWalkSpeed = CrouchWalkAnimSpeed;
	Anim->SetAnims(Set);

	// Tout vient d'états répliqués : vitesse, mouvement, accroupi, mort, à terre, aide en cours.
	FSelvaBodyAnimInput In;
	const FVector Velocity = GetVelocity();
	In.Speed = Velocity.Size2D();
	In.VerticalSpeed = Velocity.Z;
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	In.bFalling = Movement && Movement->IsFalling() && !GetAttachParentActor();
	In.bCrouched = bIsCrouched;
	const USelvaDownedComponent* Downed = FindComponentByClass<USelvaDownedComponent>();
	if (Survival && Survival->IsDead())
	{
		In.Posture = ESelvaBodyPosture::Dead;
	}
	else if (Downed && Downed->GetPlight() == ESelvaPlayerPlight::Downed)
	{
		In.Posture = ESelvaBodyPosture::Downed;
	}
	else if (Downed && Downed->GetPlight() == ESelvaPlayerPlight::Bound)
	{
		In.Posture = ESelvaBodyPosture::Bound;
	}
	else if (Downed && Downed->GetPlight() == ESelvaPlayerPlight::Hanging)
	{
		In.Posture = ESelvaBodyPosture::Hanging;
	}
	else if (Downed && (Downed->GetAction() == ESelvaHelpAction::Revive || Downed->GetAction() == ESelvaHelpAction::PickLock))
	{
		In.Posture = ESelvaBodyPosture::Helping;
	}
#if !UE_BUILD_SHIPPING
	if (DebugBodyPosture != 0 && !(IsLocallyControlled() && IsPlayerControlled()))
	{
		In.bFalling = false;
		In.bCrouched = DebugBodyPosture == 6;
		In.Posture = DebugBodyPosture == 1 ? ESelvaBodyPosture::Dead : DebugBodyPosture == 2 ? ESelvaBodyPosture::Downed
			: DebugBodyPosture == 3 ? ESelvaBodyPosture::Bound : DebugBodyPosture == 4 ? ESelvaBodyPosture::Hanging
			: DebugBodyPosture == 5 ? ESelvaBodyPosture::Helping : ESelvaBodyPosture::Normal;
	}
	if (DebugFrozenGesture != 0 && !(IsLocallyControlled() && IsPlayerControlled()))
	{
		In.FrozenGesture = static_cast<ESelvaBodyGesture>(DebugFrozenGesture);
		In.FrozenGestureT = DebugFrozenGestureT;
	}
#endif
	Anim->SetInput(In);
}

int32 ASelvaCharacter::DebugBodyPosture = 0;
int32 ASelvaCharacter::DebugFrozenGesture = 0;
float ASelvaCharacter::DebugFrozenGestureT = 0.f;

void ASelvaCharacter::PlayBodyGesture(ESelvaBodyGesture Gesture)
{
	if (HasAuthority() && Gesture != ESelvaBodyGesture::None)
	{
		Multicast_BodyGesture(Gesture);
	}
}

void ASelvaCharacter::Multicast_BodyGesture_Implementation(ESelvaBodyGesture Gesture)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	if (USelvaBodyAnimInstance* Anim = GetMesh() ? Cast<USelvaBodyAnimInstance>(GetMesh()->GetAnimInstance()) : nullptr)
	{
		Anim->PlayGesture(Gesture);
	}
	UE_LOG(LogSelva, Log, TEXT("[Corps] %s geste %d"), *GetName(), static_cast<int32>(Gesture));
}

void ASelvaCharacter::NotifyControllerChanged()
{
	Super::NotifyControllerChanged();

	// Ajoute le contexte d'entrée uniquement pour le joueur local qui possède ce personnage.
	if (const APlayerController* PC = Cast<APlayerController>(Controller))
	{
		if (PC->IsLocalController())
		{
			EnsureDefaultInput();
			if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
			{
				Subsystem->AddMappingContext(DefaultMappingContext, /*Priority*/ 0);
			}
		}
	}
}

void ASelvaCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	EnsureDefaultInput();

	if (UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		EIC->BindAction(MoveAction, ETriggerEvent::Triggered, this, &ASelvaCharacter::Move);
		EIC->BindAction(LookAction, ETriggerEvent::Triggered, this, &ASelvaCharacter::Look);
		// Espace : lâcher la paroi ou s'y lancer (escalade au piolet), sinon sauter.
		EIC->BindActionValueLambda(JumpAction, ETriggerEvent::Started, [this](const FInputActionValue&)
		{
			if (USelvaClimbComponent* Climb = USelvaClimbComponent::Get(this); Climb && Climb->HandleJump())
			{
				return;
			}
			if (Swim && Swim->HandleJumpPressed())
			{
				return; // à la nage, Espace fait remonter
			}
			Jump();
		});
		EIC->BindActionValueLambda(JumpAction, ETriggerEvent::Completed, [this](const FInputActionValue&)
		{
			if (Swim)
			{
				Swim->HandleJumpReleased();
			}
			StopJumping();
		});
		EIC->BindAction(PrimaryActionInput, ETriggerEvent::Started, this, &ASelvaCharacter::PrimaryAction);
		EIC->BindAction(PrimaryActionInput, ETriggerEvent::Completed, this, &ASelvaCharacter::PrimaryReleased);
		EIC->BindAction(InteractAction, ETriggerEvent::Started, this, &ASelvaCharacter::Interact);
		EIC->BindAction(InteractAction, ETriggerEvent::Completed, this, &ASelvaCharacter::InteractReleased);
		EIC->BindAction(DodgeAction, ETriggerEvent::Started, this, &ASelvaCharacter::Dodge);
		EIC->BindAction(BuildAction, ETriggerEvent::Started, this, &ASelvaCharacter::ToggleBuildMode);
		EIC->BindAction(ExitBuildAction, ETriggerEvent::Started, this, &ASelvaCharacter::ExitBuildMode);
		EIC->BindAction(ExitBuildAction, ETriggerEvent::Completed, this, &ASelvaCharacter::SecondaryReleased);
		EIC->BindAction(RotateBuildAction, ETriggerEvent::Started, this, &ASelvaCharacter::RotateBuild);
		EIC->BindAction(NextRecipeAction, ETriggerEvent::Started, this, &ASelvaCharacter::NextRecipe);
		EIC->BindAction(CancelSiteAction, ETriggerEvent::Started, this, &ASelvaCharacter::CancelHoldStarted);
		EIC->BindAction(CancelSiteAction, ETriggerEvent::Completed, this, &ASelvaCharacter::CancelHoldReleased);
		EIC->BindAction(DropLogAction, ETriggerEvent::Started, this, &ASelvaCharacter::DropLog);
		EIC->BindAction(DropLogAction, ETriggerEvent::Completed, this, &ASelvaCharacter::DropLogReleased);
		EIC->BindAction(CrouchAction, ETriggerEvent::Started, this, &ASelvaCharacter::CrouchStarted);
		EIC->BindAction(CrouchAction, ETriggerEvent::Completed, this, &ASelvaCharacter::CrouchReleased);
		EIC->BindAction(SprintAction, ETriggerEvent::Started, this, &ASelvaCharacter::SprintStarted);
		EIC->BindAction(SprintAction, ETriggerEvent::Completed, this, &ASelvaCharacter::SprintReleased);
		EIC->BindAction(UseItemAction, ETriggerEvent::Started, this, &ASelvaCharacter::UseItem);
		EIC->BindAction(DropItemAction, ETriggerEvent::Started, this, &ASelvaCharacter::DropItem);
		EIC->BindAction(NextItemAction, ETriggerEvent::Started, this, &ASelvaCharacter::NextItem);
		EIC->BindAction(InspectAction, ETriggerEvent::Started, this, &ASelvaCharacter::InspectItem);
		EIC->BindAction(CraftAction, ETriggerEvent::Started, this, &ASelvaCharacter::ToggleCraftMenu);
	}
}

void ASelvaCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	DestroyGhost();
	Super::EndPlay(EndPlayReason);
}

// ---------------------------------------------------------------------------------------
// Déplacement / regard
// ---------------------------------------------------------------------------------------

void ASelvaCharacter::Move(const FInputActionValue& Value)
{
	// X = droite/gauche, Y = avant/arrière. AddMovementInput est prédit côté client
	// puis validé par le serveur via le CharacterMovementComponent.
	const FVector2D Axis = Value.Get<FVector2D>();
	if (USelvaClimbComponent* Climb = USelvaClimbComponent::Get(this); Climb && Climb->HandleMoveInput(Axis))
	{
		return; // accroché à une paroi : monter, descendre, se décaler
	}
	if (Controller && !bBookOpen && !IsCraftMenuOpen() && !(Survival && Survival->IsDead()))
	{
		const FRotator YawRotation(0.f, Controller->GetControlRotation().Yaw, 0.f);
		const FRotationMatrix YawMatrix(YawRotation);
		// À la nage, l'avant suit le regard : regarder vers le bas en avançant fait plonger.
		const FVector Forward = Swim && Swim->IsSwimming() ? Swim->GetSwimForward(Controller->GetControlRotation()) : YawMatrix.GetUnitAxis(EAxis::X);
		AddMovementInput(Forward, Axis.Y);
		AddMovementInput(YawMatrix.GetUnitAxis(EAxis::Y), Axis.X);
	}
}

void ASelvaCharacter::Look(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>() * LookSensitivity;
	if (bBookOpen || IsCraftMenuOpen())
	{
		return; // livre ou menu de fabrication ouvert : la souris sert de curseur
	}
	// Pendant l'examen d'un objet, la souris le fait tourner au lieu de la caméra.
	if (Inventory && Inventory->IsInspecting())
	{
		Inventory->AddInspectRotation(Axis);
		return;
	}
	AddControllerYawInput(Axis.X);
	AddControllerPitchInput(Axis.Y);
}

// ---------------------------------------------------------------------------------------
// Visée (joueur local uniquement)
// ---------------------------------------------------------------------------------------

void ASelvaCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	MoveHeldItemsToElio();

	if (GetNetMode() != NM_DedicatedServer)
	{
		UpdateBodyAnimation();
	}
	if (HasAuthority() || IsLocallyControlled())
	{
		UpdateCarrySpeed(); // même calcul des deux côtés : pas de correction de mouvement
	}
	// Nage : Espace tenu fait remonter (le saut du moteur ne marche pas dans l'eau).
	if (IsLocallyControlled() && bPressedJump && GetCharacterMovement() && GetCharacterMovement()->IsSwimming())
	{
		AddMovementInput(FVector::UpVector, 1.f);
	}
	if (PerfTimeLeft > 0.f)
	{
		TickPerf(DeltaSeconds);
	}

	// Joueur local seulement : un compagnon IA (contrôleur IA, local sur l'hôte) n'a ni visée, ni bras, ni caméra.
	if (IsLocallyControlled() && Cast<APlayerController>(Controller))
	{
#if WITH_EDITORONLY_DATA
		RunDebugCommand();
#endif
		UpdateAim();
		UpdateBuildGhost();
		if (Swim)
		{
			Swim->ApplyLocalInput(); // Espace / Ctrl à la nage, entrées de test
		}
		UpdateFirstPersonArms(DeltaSeconds);
		// Les yeux descendent quand on s'accroupit (la capsule rétrécit autour de son centre).
		// À la nage, la vue suit doucement la houle.
		const FVector Bob = Swim ? Swim->GetCameraBob() : FVector::ZeroVector;
		const float EyeZ = (bIsCrouched ? CrouchedEyeZ : StandingEyeZ) + Bob.Z;
		FVector Eye = FirstPersonCamera->GetRelativeLocation();
		Eye.X = Bob.X;
		Eye.Y = Bob.Y;
		Eye.Z = FMath::FInterpTo(Eye.Z, EyeZ, DeltaSeconds, 12.f);
		FirstPersonCamera->SetRelativeLocation(Eye);
		if (PathIndex != INDEX_NONE)
		{
			TickPathWalk(DeltaSeconds);
		}

		// Annulation : C maintenu en visant un chantier non terminé.
		if (bCancelHeld)
		{
			if (ASelvaBuildSite* Site = AimedSite.Get())
			{
				CancelHeldTime += DeltaSeconds;
				if (CancelHeldTime >= CancelHoldDuration)
				{
					Server_CancelSite(Site);
					CancelHoldReleased();
				}
			}
			else
			{
				CancelHeldTime = 0.f;
			}
		}
	}
}

#if WITH_EDITORONLY_DATA
void ASelvaCharacter::RunDebugCommand()
{
	if (DebugCommand.IsEmpty())
	{
		return;
	}
	const FString Command = DebugCommand;
	DebugCommand.Reset();
	UE_LOG(LogSelva, Log, TEXT("[Test] %s : %s"), *GetName(), *Command);

	TArray<FString> Parts;
	Command.ParseIntoArrayWS(Parts);
	if (Parts.IsEmpty())
	{
		return;
	}
	if (Parts[0] == TEXT("primary"))
	{
		UpdateAim();
		PrimaryAction();
	}
	else if (Parts[0] == TEXT("interact"))
	{
		UpdateAim();
		Interact();
	}
	else if (Parts[0] == TEXT("build"))
	{
		ToggleBuildMode();
	}
	else if (Parts[0] == TEXT("exitbuild"))
	{
		ExitBuildMode();
	}
	else if (Parts[0] == TEXT("rotate") && Parts.Num() >= 2)
	{
		RotateBuild(FInputActionValue(FCString::Atof(*Parts[1])));
	}
	else if (Parts[0] == TEXT("next"))
	{
		NextRecipe();
	}
	else if (Parts[0] == TEXT("cancel"))
	{
		UpdateAim();
		if (ASelvaBuildSite* Site = AimedSite.Get())
		{
			Server_CancelSite(Site);
		}
	}
	else if (Parts[0] == TEXT("drop"))
	{
		DropLog();
		DropLogReleased();
	}
	else if (Parts[0] == TEXT("throw"))
	{
		// Lancer : comme G maintenu au-delà de ThrowHoldDuration.
		DropLog();
		DropHeldTime -= ThrowHoldDuration + 0.1f;
		DropLogReleased();
	}
	else if (Parts[0] == TEXT("book"))
	{
		ToggleBuildMode();
	}
	else if (Parts[0] == TEXT("bookpick") && Parts.Num() >= 2)
	{
		// « bookpick Mur » : ouvre le livre, choisit la recette, passe en mode pose.
		if (const USelvaStructureRecipe* Recipe = SelvaBuild::Find(FName(*Parts[1])))
		{
			if (!bBookOpen)
			{
				OpenBook();
			}
			TArray<USelvaStructureRecipe*> InCategory;
			SelvaBuild::GetCategory(Recipe->Category, InCategory);
			BookCategory = static_cast<int32>(Recipe->Category);
			BookIndex = FMath::Max(0, InCategory.IndexOfByKey(Recipe));
			BookChoose();
		}
	}
	else
	{
		RunDebugString(Command);
	}
}
#endif

// ---------------------------------------------------------------------------------------
// Débogage / mesure (corps vides en build final)
// ---------------------------------------------------------------------------------------

void ASelvaCharacter::RunDebugString(const FString& Command)
{
#if !UE_BUILD_SHIPPING
	TArray<FString> Parts;
	Command.ParseIntoArrayWS(Parts);
	if (Parts.IsEmpty())
	{
		return;
	}
#if WITH_EDITORONLY_DATA
	// Les commandes du joueur local (clic, livre de plans...) passent par RunDebugCommand au tick suivant,
	// pour qu'on puisse aussi les lancer depuis « Selva after ... ».
	static const TCHAR* LocalCommands[] = { TEXT("primary"), TEXT("interact"), TEXT("build"), TEXT("exitbuild"),
		TEXT("rotate"), TEXT("next"), TEXT("cancel"), TEXT("book"), TEXT("bookpick") };
	for (const TCHAR* Local : LocalCommands)
	{
		if (Parts[0] == Local)
		{
			DebugCommand = Command;
			return;
		}
	}
#endif
	if (Parts[0] == TEXT("perf"))
	{
		PerfDuration = PerfTimeLeft = Parts.Num() > 1 ? FMath::Max(1.f, FCString::Atof(*Parts[1])) : 5.f;
		PerfFrames = 0;
		PerfSumMs = PerfMaxMs = PerfGameMs = PerfRenderMs = PerfGpuMs = 0.0;
	}
	else if (Parts[0] == TEXT("eau"))
	{
		// « eau » : état de nage dans le journal ; « eau lest N » : flottabilité (test d'apnée avec 0).
		UCharacterMovementComponent* Move = GetCharacterMovement();
		if (Parts.Num() >= 3 && Parts[1] == TEXT("lest") && Move)
		{
			Move->Buoyancy = FCString::Atof(*Parts[2]);
		}
		const ASelvaWaterVolume* Water = ASelvaWaterVolume::FindWaterAt(GetWorld(), GetActorLocation());
		float BreathMax = 0.f;
		const float Breath = ASelvaWaterVolume::FindBreathLeft(this, &BreathMax);
		UE_LOG(LogSelva, Log, TEXT("[Eau] etat : nage %d | volume %s | surface %.0f | yeux %.0f | souffle %.1f / %.0f | vie %.0f | flottabilite %.2f"),
			Move && Move->IsSwimming() ? 1 : 0, Water ? *Water->GetName() : TEXT("aucun"), Water ? Water->GetSurfaceZ() : 0.f,
			GetPawnViewLocation().Z, Breath, BreathMax, Survival ? Survival->GetHealth() : -1.f, Move ? Move->Buoyancy : 0.f);
	}
	else if (Parts[0] == TEXT("scal") && Parts.Num() > 1)
	{
		Scalability::FQualityLevels Levels = Scalability::GetQualityLevels();
		Levels.SetFromSingleQualityLevel(FMath::Clamp(FCString::Atoi(*Parts[1]), 0, 4));
		ApplyQualityLevelsSafe(GetWorld(), Levels);
		UE_LOG(LogSelva, Log, TEXT("[Test] qualité réglée sur %d"), Levels.GetSingleQualityLevel());
	}
	else if (Parts[0] == TEXT("lookat") && Parts.Num() >= 4)
	{
		// Tourne la vue vers un point du monde (captures et mesures depuis un endroit précis).
		const FVector Target(FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]), FCString::Atof(*Parts[3]));
		if (AController* C = GetController())
		{
			C->SetControlRotation((Target - FirstPersonCamera->GetComponentLocation()).Rotation());
		}
	}
	else if (Parts[0] == TEXT("lookdir") && Parts.Num() >= 3)
	{
		// Tourne la vue : lookdir <lacet°> <tangage°> (0 = +X ; captures dans les quatre directions).
		if (AController* C = GetController())
		{
			C->SetControlRotation(FRotator(FCString::Atof(*Parts[2]), FCString::Atof(*Parts[1]), 0.f));
		}
	}
	else if (Parts[0] == TEXT("after") && Parts.Num() >= 3)
	{
		// Commande différée : after <secondes> <commande...> (enchaîner des points de vue en jeu autonome).
		FString Rest = Parts[2];
		for (int32 Index = 3; Index < Parts.Num(); ++Index)
		{
			Rest += TEXT(" ") + Parts[Index];
		}
		FTimerHandle Handle;
		TWeakObjectPtr<ASelvaCharacter> WeakThis(this);
		GetWorldTimerManager().SetTimer(Handle, [WeakThis, Rest]()
		{
			if (WeakThis.IsValid())
			{
#if WITH_EDITORONLY_DATA
				WeakThis->DebugCommand = Rest; // repasse par toutes les commandes de test, y compris celles du joueur local
#else
				WeakThis->RunDebugString(Rest); // jeu hors éditeur : pas de crochet DebugCommand
#endif
			}
		}, FMath::Max(FCString::Atof(*Parts[1]), 0.05f), false);
	}
	else if (Parts[0] == TEXT("shotui") && Parts.Num() >= 2)
	{
		// Comme « shot », avec l'interface (HUD, document ouvert).
		const FString File = FPaths::ProjectSavedDir() / TEXT("Screenshots") / (Parts[1] + TEXT(".png"));
		FScreenshotRequest::RequestScreenshot(File, /*bShowUI*/ true, /*bAddFilenameSuffix*/ false);
		UE_LOG(LogSelva, Log, TEXT("[Test] capture avec interface demandée : %s"), *File);
	}
	else if (Parts[0] == TEXT("lire") && Parts.Num() >= 2 && Inventory)
	{
		// lire <ItemId> : choisit l'objet dans le sac et l'ouvre comme la touche Q (document).
		const TArray<FSelvaItemStack>& Slots = Inventory->GetSlots();
		for (int32 i = 0; i < Slots.Num(); ++i)
		{
			if (Slots[i].ItemId == FName(*Parts[1]))
			{
				Inventory->SetSelectedSlot(i);
				Inventory->RequestUseSelected();
				break;
			}
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] lecture de %s : %d"), *Parts[1], Inventory->IsReading() ? 1 : 0);
	}
	else if (Parts[0] == TEXT("shot") && Parts.Num() >= 2)
	{
		// Capture de l'image du jeu dans Saved/Screenshots/<nom>.png.
		const FString File = FPaths::ProjectSavedDir() / TEXT("Screenshots") / (Parts[1] + TEXT(".png"));
		FScreenshotRequest::RequestScreenshot(File, /*bShowUI*/ false, /*bAddFilenameSuffix*/ false);
		UE_LOG(LogSelva, Log, TEXT("[Test] capture demandée : %s"), *File);
	}
	else if (Parts[0] == TEXT("cmd") && Parts.Num() >= 2)
	{
		// cmd <commande console...> : variable ou commande du moteur à un moment précis (mesures A/B, ProfileGPU).
		FString Rest = Parts[1];
		for (int32 Index = 2; Index < Parts.Num(); ++Index)
		{
			Rest += TEXT(" ") + Parts[Index];
		}
		if (APlayerController* PC = Cast<APlayerController>(GetController()))
		{
			PC->ConsoleCommand(Rest);
			UE_LOG(LogSelva, Log, TEXT("[Test] console : %s"), *Rest);
		}
	}
#if WITH_EDITOR
	else if (Parts[0] == TEXT("hide") && Parts.Num() >= 2)
	{
		// hide <mot> : cache les acteurs dont le nom d'éditeur contient <mot> (recherche d'un coupable dans les mesures).
		int32 Hidden = 0;
		for (TActorIterator<AActor> It(GetWorld()); It; ++It)
		{
			if (It->GetActorLabel().Contains(Parts[1]))
			{
				It->SetActorHiddenInGame(true);
				++Hidden;
			}
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] cachés (%s) : %d"), *Parts[1], Hidden);
	}
#endif
	else if (Parts[0] == TEXT("quit"))
	{
		FPlatformMisc::RequestExit(false);
	}
	else if (Parts[0] == TEXT("bodyfreeze"))
	{
		// « bodyfreeze swing|chop|gather|build 0.35 » : geste figé à cet instant chez les autres corps
		// (captures) ; « bodyfreeze off » pour reprendre.
		const FString What = Parts.Num() > 1 ? Parts[1] : TEXT("off");
		DebugFrozenGesture = What == TEXT("swing") ? 1 : What == TEXT("chop") ? 2 : What == TEXT("gather") ? 3 : What == TEXT("build") ? 4 : 0;
		DebugFrozenGestureT = Parts.Num() > 2 ? FMath::Clamp(FCString::Atof(*Parts[2]), 0.f, 1.f) : 0.4f;
		UE_LOG(LogSelva, Log, TEXT("[Corps] geste figé : %s à %.2f"), *What, DebugFrozenGestureT);
	}
	else if (Parts[0] == TEXT("bodyforce"))
	{
		// « bodyforce dead|downed|bound|hanging|helping|crouch|off » : posture imposée aux autres corps,
		// sur cette machine seulement (captures des animations provisoires).
		const FString What = Parts.Num() > 1 ? Parts[1] : TEXT("off");
		DebugBodyPosture = What == TEXT("dead") ? 1 : What == TEXT("downed") ? 2 : What == TEXT("bound") ? 3 : What == TEXT("hanging") ? 4
			: What == TEXT("helping") ? 5 : What == TEXT("crouch") ? 6 : 0;
		UE_LOG(LogSelva, Log, TEXT("[Corps] posture imposée : %s"), *What);
	}
	else if (Parts[0] == TEXT("crouch"))
	{
		// crouch [on|off] : accroupi forcé pour les tests.
		if (Parts.Num() > 1 && Parts[1] == TEXT("off")) { UnCrouch(); } else { Crouch(); }
	}
	else if (Parts[0] == TEXT("lamp"))
	{
		// lamp [lumens] : lampe de test locale fixée à la caméra, en attendant la torche.
		if (TestLamp)
		{
			TestLamp->DestroyComponent();
			TestLamp = nullptr;
		}
		else
		{
			TestLamp = NewObject<USpotLightComponent>(this, TEXT("TestLamp"));
			TestLamp->SetupAttachment(FirstPersonCamera);
			TestLamp->SetMobility(EComponentMobility::Movable);
			TestLamp->SetIntensityUnits(ELightUnits::Lumens);
			TestLamp->SetIntensity(Parts.Num() > 1 ? FCString::Atof(*Parts[1]) : 150.f);
			TestLamp->SetAttenuationRadius(2500.f);
			TestLamp->SetOuterConeAngle(38.f);
			TestLamp->SetInnerConeAngle(18.f);
			TestLamp->SetRelativeLocation(FVector(10.f, 12.f, -8.f));
			TestLamp->RegisterComponent();
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] lampe de test %s"), TestLamp ? TEXT("allumée") : TEXT("éteinte"));
	}
	else if (Parts[0] == TEXT("walkpath"))
	{
		// Marche automatique le long des points taggés : walkpath [walk|sprint|crouch|stop] [tag, « Parcours » par défaut].
		if (Parts.Num() > 1 && Parts[1] == TEXT("stop"))
		{
			StopPathWalk(TEXT("arrêt demandé"));
		}
		else
		{
			const bool bCrouched = Parts.Num() > 1 && Parts[1] == TEXT("crouch");
			StartPathWalk(Parts.Num() > 1 && Parts[1] == TEXT("sprint"), Parts.Num() > 2 ? FName(*Parts[2]) : FName(TEXT("Parcours")), bCrouched);
		}
	}
	else if (Crafting && Crafting->LocalDebugCommand(Parts))
	{
	}
	else if (Combat && Combat->LocalDebugCommand(Parts))
	{
	}
	else if (Equipment && Equipment->LocalDebugCommand(Parts))
	{
	}
	else if (Swim && Swim->LocalDebugCommand(Parts))
	{
	}
	else if (ASelvaAnimal::LocalDebugCommand(this, Parts))
	{
	}
	else if (SelvaConstructionTests::HandleLocalCommand(this, Parts))
	{
	}
	else if (Parts[0] == TEXT("attack"))
	{
		UpdateAim();
		PrimaryAction(); // clic gauche (coup animé, ou arc : bander)
		if (Combat && Combat->IsCharging())
		{
			PrimaryReleased(); // corps à corps : clic bref, coup léger
		}
	}
	else if (Parts[0] == TEXT("release"))
	{
		PrimaryReleased();
	}
	else if (Parts[0] == TEXT("use") && IsLocallyControlled())
	{
		UpdateAim();
		Interact(); // touche E du joueur local (vraie demande réseau)
	}
	else
	{
		Server_DebugCommand(Command);
	}
#endif
}

void ASelvaCharacter::StartPathWalk(bool bSprint, FName Tag, bool bCrouched)
{
#if !UE_BUILD_SHIPPING
	if (bCrouched) { Crouch(); } else { UnCrouch(); }
	TArray<AActor*> Points;
	UGameplayStatics::GetAllActorsWithTag(this, Tag, Points);
	Points.RemoveAll([](const AActor* Point) { return !Point || Point->Tags.Num() < 2; });
	Points.Sort([](const AActor& A, const AActor& B) { return A.Tags[1].ToString() < B.Tags[1].ToString(); });

	PathPoints.Reset();
	for (const AActor* Point : Points)
	{
		FSelvaPathPoint& Added = PathPoints.AddDefaulted_GetRef();
		Added.Location = Point->GetActorLocation();
		Added.Label = Point->Tags.Num() > 2 ? Point->Tags[2].ToString() : FString();
	}
	if (PathPoints.Num() < 2)
	{
		UE_LOG(LogSelva, Warning, TEXT("[Parcours] pas de parcours dans cette carte (acteurs taggés « Parcours » + rang)."));
		PathIndex = INDEX_NONE;
		return;
	}

	const FVector Start = PathPoints[0].Location + FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 5.f);
	Server_DebugCommand(FString::Printf(TEXT("tp %.0f %.0f %.0f"), Start.X, Start.Y, Start.Z));
	PathIndex = 1;
	PathElapsed = PathDistance = PathStuckTime = 0.f;
	PathLastLocation = Start;
	if (Survival)
	{
		Survival->RequestSprint(bSprint);
	}
	UE_LOG(LogSelva, Log, TEXT("[Parcours] départ : %d points, %s"), PathPoints.Num(), bSprint ? TEXT("en courant") : TEXT("en marchant"));
#endif
}

void ASelvaCharacter::StopPathWalk(const TCHAR* Reason)
{
#if !UE_BUILD_SHIPPING
	if (PathIndex == INDEX_NONE)
	{
		return;
	}
	const FVector Location = GetActorLocation();
	UE_LOG(LogSelva, Log, TEXT("[Parcours] %s au point %d/%d en X=%.0f Y=%.0f Z=%.0f : %.0f m en %.0f s (%.1f m/s)"),
		Reason, PathIndex, PathPoints.Num() - 1, Location.X, Location.Y, Location.Z,
		PathDistance / 100.f, PathElapsed, PathElapsed > 0.f ? PathDistance / 100.f / PathElapsed : 0.f);
	PathIndex = INDEX_NONE;
	if (Survival)
	{
		Survival->RequestSprint(false);
	}
#endif
}

void ASelvaCharacter::TickPathWalk(float DeltaSeconds)
{
#if !UE_BUILD_SHIPPING
	if (PathIndex == INDEX_NONE || !PathPoints.IsValidIndex(PathIndex))
	{
		return;
	}
	const FVector Location = GetActorLocation();
	const float Moved = FVector::Dist(Location, PathLastLocation);
	PathLastLocation = Location;
	PathElapsed += DeltaSeconds;
	PathDistance += Moved;

	// Bloqué : presque immobile pendant 4 s (mur, marche trop haute, trou).
	PathStuckTime = Moved < 20.f * DeltaSeconds ? PathStuckTime + DeltaSeconds : 0.f;
	if (PathStuckTime > 4.f)
	{
		StopPathWalk(TEXT("BLOQUÉ"));
		return;
	}

	FVector ToTarget = PathPoints[PathIndex].Location - Location;
	ToTarget.Z = 0.f;
	if (ToTarget.SizeSquared() < FMath::Square(90.f))
	{
		if (!PathPoints[PathIndex].Label.IsEmpty())
		{
			UE_LOG(LogSelva, Log, TEXT("[Parcours] %s : %.0f m, %.0f s"), *PathPoints[PathIndex].Label, PathDistance / 100.f, PathElapsed);
		}
		if (++PathIndex >= PathPoints.Num())
		{
			--PathIndex;
			StopPathWalk(TEXT("ARRIVÉE"));
		}
		return;
	}

	AddMovementInput(ToTarget.GetSafeNormal(), 1.f);
	if (AController* PathController = GetController())
	{
		// Le regard suit la marche, pour que les captures montrent le chemin.
		const FRotator Wanted(-4.f, ToTarget.Rotation().Yaw, 0.f);
		PathController->SetControlRotation(FMath::RInterpTo(PathController->GetControlRotation(), Wanted, DeltaSeconds, 5.f));
	}
#endif
}

void ASelvaCharacter::TickPerf(float DeltaSeconds)
{
#if !UE_BUILD_SHIPPING
	const double FrameMs = DeltaSeconds * 1000.0;
	++PerfFrames;
	PerfSumMs += FrameMs;
	PerfMaxMs = FMath::Max(PerfMaxMs, FrameMs);
	PerfGameMs += FPlatformTime::ToMilliseconds(GGameThreadTime);
	PerfRenderMs += FPlatformTime::ToMilliseconds(GRenderThreadTime);
	PerfGpuMs += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0));
	PerfTimeLeft -= DeltaSeconds;
	if (PerfTimeLeft > 0.f || PerfFrames == 0)
	{
		return;
	}
	PerfTimeLeft = 0.f;
	const IConsoleVariable* GI = IConsoleManager::Get().FindConsoleVariable(TEXT("r.DynamicGlobalIlluminationMethod"));
	const IConsoleVariable* LumenAllow = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Lumen.DiffuseIndirect.Allow"));
	int32 Sites = 0;
	for (TActorIterator<ASelvaBuildSite> It(GetWorld()); It; ++It)
	{
		Sites += It->IsPreview() ? 0 : 1;
	}
	float OutKBps = 0.f, InKBps = 0.f;
	if (const UNetDriver* Driver = GetWorld()->GetNetDriver())
	{
		OutKBps = Driver->OutBytesPerSecond / 1024.f;
		InKBps = Driver->InBytesPerSecond / 1024.f;
	}
	const double N = PerfFrames;
	UE_LOG(LogSelva, Log, TEXT("[Perf] %s %.0fs : %.1f fps | image moy %.2f ms max %.2f | jeu %.2f rendu %.2f GPU %.2f ms | qualité %d | GI %d lumen %d | chantiers %d | réseau out %.1f in %.1f Ko/s"),
		*GetName(), PerfDuration, 1000.0 / (PerfSumMs / N), PerfSumMs / N, PerfMaxMs, PerfGameMs / N, PerfRenderMs / N, PerfGpuMs / N,
		Scalability::GetQualityLevels().GetSingleQualityLevel(), GI ? GI->GetInt() : -1, LumenAllow ? LumenAllow->GetInt() : -1,
		Sites, OutKBps, InKBps);
#endif
}

void ASelvaCharacter::Server_DebugCommand_Implementation(const FString& Command)
{
#if !UE_BUILD_SHIPPING
	TArray<FString> Parts;
	Command.ParseIntoArrayWS(Parts);
	if (Parts.IsEmpty())
	{
		return;
	}
	if (Parts[0] == TEXT("con") && Parts.Num() > 1)
	{
		// « con <commande console> » : commande console différable par « Selva after » (tests).
		GEngine->Exec(GetWorld(), *Command.RightChop(Command.Find(TEXT("con")) + 4));
		return;
	}
	if (ASelvaGameState* GameState = ASelvaGameState::Get(this); GameState && GameState->HandleDebugCommand(Parts))
	{
		return; // horloge jour-nuit : Selva time ...
	}
	if (Combat && Combat->ServerDebugCommand(Parts))
	{
		return; // combat et objets en main
	}
	if (Equipment && Equipment->ServerDebugCommand(Parts))
	{
		return; // équipement (traîneau, gilet, harpon, grappin, lance-flammes, armes à feu)
	}
	if (ASelvaAnimal::ServerDebugCommand(this, Parts))
	{
		return; // animaux et chasse
	}
	if (Crafting && Crafting->ServerDebugCommand(Parts))
	{
		return; // fabrication et cuisson
	}
	if (SelvaPropVisuals::ServerDebugCommand(this, Parts))
	{
		return; // vrais modèles des objets : propshow
	}
	if (USelvaSaveSubsystem* SaveSystem = USelvaSaveSubsystem::Get(this); SaveSystem && SaveSystem->HandleDebugCommand(this, Parts))
	{
		return; // sauvegarde : Selva save / load / saves / savetest ...
	}
	if (SelvaMutantTests::HandleDebugCommand(this, Parts))
	{
		return; // suite IA des mutants : Selva mutanttest <lot>
	}
	if (USelvaCompanionSubsystem* Companions = USelvaCompanionSubsystem::Get(this); Companions && Companions->HandleDebugCommand(this, Parts))
	{
		return; // compagnons IA : Selva companion ... / companiontest
	}
	if (USelvaSkillsComponent::HandleDebugCommand(this, Parts))
	{
		return; // expérience et compétences : Selva skills / xp N / skill nom / skilltest
	}
	if (SelvaCacheTests::HandleDebugCommand(this, Parts))
	{
		return; // cache de la cascade : Selva climbtest / aieuletest / cachetest
	}
	if (SelvaConstructionTests::HandleDebugCommand(this, Parts))
	{
		return; // construction v2 : Selva construction2test / c2 ...
	}
	if (SelvaFoliageTests::HandleDebugCommand(this, Parts))
	{
		return;
	}
	if (SelvaRockTests::HandleDebugCommand(this, Parts))
	{
		return; // pierres : Selva pierrestest / rock give|spawn|report
	}
	if (SelvaSwimTests::HandleDebugCommand(this, Parts))
	{
		return; // nage : Selva nagetest / nage bassin|tp|etat
	}
	UWorld* World = GetWorld();
	ASelvaPlayerState* PS = GetPlayerState<ASelvaPlayerState>();
	const int32 Arg = Parts.Num() > 1 ? FCString::Atoi(*Parts[1]) : 1;
	LoadRecipes();
	auto GroundAt = [World, this](const FVector& Point) -> FVector
	{
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaDebugGround), false, this);
		if (World->LineTraceSingleByChannel(Hit, Point + FVector(0.f, 0.f, 3000.f), Point - FVector(0.f, 0.f, 3000.f), ECC_WorldStatic, Params))
		{
			return Hit.ImpactPoint;
		}
		return Point;
	};
	auto CountLogs = [World]()
	{
		int32 Count = 0;
		for (TActorIterator<ASelvaLog> It(World); It; ++It)
		{
			Count += IsValid(*It) ? 1 : 0;
		}
		return Count;
	};

	if (Parts[0] == TEXT("giveitem") && Parts.Num() >= 2 && Inventory)
	{
		// « giveitem Stone 5 » : ajoute directement à l'inventaire.
		const int32 Added = Inventory->AddItem(FName(*Parts[1]), Parts.Num() >= 3 ? FMath::Max(1, FCString::Atoi(*Parts[2])) : 1);
		UE_LOG(LogSelva, Log, TEXT("[Test] %s reçoit %d %s"), *GetName(), Added, *Parts[1]);
	}
	else if (Parts[0] == TEXT("spawnitems"))
	{
		// Un exemplaire de chaque objet du catalogue, en cercle autour du joueur.
		TArray<const USelvaItemDefinition*> Defs;
		SelvaItems::GetAll(Defs);
		for (int32 i = 0; i < Defs.Num(); ++i)
		{
			const float Angle = i * 2.f * PI / Defs.Num();
			ASelvaItemPickup::SpawnPickup(World, Defs[i]->ItemId, Defs[i]->bUnique ? 1 : FMath::Min(3, Defs[i]->MaxStack),
				GetActorLocation() + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * 250.f, FMath::RadiansToDegrees(Angle));
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] %d objets posés autour de %s"), Defs.Num(), *GetName());
	}
	else if (Parts[0] == TEXT("givelogs") && PS)
	{
		PS->AddLogs(Arg);
		UE_LOG(LogSelva, Log, TEXT("[Test] %s porte %d bûche(s)"), *GetName(), PS->GetLogCount());
	}
	else if (Parts[0] == TEXT("spawnplans") && LoadedRecipes.Num() > 0)
	{
		// Plans (avancement varié) en grille devant le joueur, dans la limite MaxPlansInProgress.
		const FVector Forward = FRotator(0.f, GetActorRotation().Yaw, 0.f).Vector();
		const FVector Right = FRotator(0.f, GetActorRotation().Yaw + 90.f, 0.f).Vector();
		int32 Spawned = 0;
		for (int32 Index = 0; Index < Arg && ASelvaBuildSite::CountPlansInProgress(World) < MaxPlansInProgress; ++Index)
		{
			const FVector Point = GetActorLocation() + Forward * (900.f + (Index / 8) * 500.f) + Right * ((Index % 8) - 3.5f) * 450.f;
			if (ASelvaBuildSite* Site = ASelvaBuildSite::SpawnSite(World, LoadedRecipes[Index % LoadedRecipes.Num()], GroundAt(Point), GetActorRotation().Yaw, this))
			{
				Site->Tags.Add(TEXT("SelvaDebug"));
				Site->DebugDeposit(Index % 5);
				++Spawned;
			}
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] %d plan(s) créés, %d en cours au total"), Spawned, ASelvaBuildSite::CountPlansInProgress(World));
	}
	else if (Parts[0] == TEXT("portal"))
	{
		// « portal [Nom] » : emprunte tout de suite le passage de ce nom (G1 par défaut).
		ASelvaCavePortal* Portal = ASelvaCavePortal::Find(World, Parts.Num() > 1 ? FName(*Parts[1]) : FName(TEXT("G1")));
		UE_LOG(LogSelva, Log, TEXT("[Test] portal : %s"), *GetNameSafe(Portal));
		if (Portal)
		{
			Portal->Travel();
		}
	}
	else if (Parts[0] == TEXT("sitefill"))
	{
		// Termine d'un coup le chantier le plus proche (test des structures posées à la main).
		ASelvaBuildSite* Best = nullptr;
		float BestDist = 1500.f;
		for (TActorIterator<ASelvaBuildSite> It(World); It; ++It)
		{
			const float Dist = FVector::Dist(It->GetActorLocation(), GetActorLocation());
			if (!It->IsPreview() && !It->IsComplete() && Dist < BestDist)
			{
				BestDist = Dist;
				Best = *It;
			}
		}
		if (Best)
		{
			Best->DebugDeposit(-1);
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] sitefill : %s en %s"), *GetNameSafe(Best), Best ? *Best->GetActorLocation().ToCompactString() : TEXT("-"));
	}
	else if (Parts[0] == TEXT("spawnbuilt") && LoadedRecipes.Num() > 0)
	{
		// Structures terminées en grille, loin de la clairière (mesure de référence).
		for (int32 Index = 0; Index < Arg; ++Index)
		{
			const FVector Point(-4500.f - (Index / 25) * 450.f, -5500.f + (Index % 25) * 450.f, 0.f);
			if (ASelvaBuildSite* Site = ASelvaBuildSite::SpawnSite(World, LoadedRecipes[Index % LoadedRecipes.Num()], GroundAt(Point), 0.f, this))
			{
				Site->Tags.Add(TEXT("SelvaDebug"));
				Site->DebugDeposit(-1);
			}
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] %d structure(s) terminée(s) créée(s)"), Arg);
	}
	else if (Parts[0] == TEXT("clearbuilt"))
	{
		int32 Removed = 0;
		for (TActorIterator<ASelvaBuildSite> It(World); It; ++It)
		{
			if (It->ActorHasTag(TEXT("SelvaDebug")))
			{
				It->Destroy();
				++Removed;
			}
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] %d structure(s) de test supprimée(s)"), Removed);
	}
	else if (Parts[0] == TEXT("buildtest") && PS)
	{
		// Test automatique du système de construction (serveur) : catalogue, toutes les recettes, ressources
		// multiples, râtelier, porte, couchage, démontage, annulation, lancer. Résultats « [BuildTest] » au journal.
		int32 Fails = 0;
		auto Check = [&Fails](bool bOk, const FString& What)
		{
			UE_LOG(LogSelva, Log, TEXT("[BuildTest] %s -> %s"), *What, bOk ? TEXT("OK") : TEXT("ECHEC"));
			Fails += bOk ? 0 : 1;
		};
		auto CountStickPickups = [World]()
		{
			int32 Count = 0;
			for (TActorIterator<ASelvaItemPickup> It(World); It; ++It)
			{
				Count += IsValid(*It) && It->GetItemId() == SelvaItems::Ids::Stick ? It->GetCount() : 0;
			}
			return Count;
		};
		auto GoNear = [this](const ASelvaBuildSite* Site)
		{
			SetActorLocation(Site->GetActorLocation() + FVector(-160.f, -160.f, 110.f), false, nullptr, ETeleportType::TeleportPhysics);
			RpcTokens = 10.f;
		};
		const FVector Origin = GetActorLocation();
		const float Yaw = GetActorRotation().Yaw;
		const FVector Forward = FRotator(0.f, Yaw, 0.f).Vector();
		const FVector Right = FRotator(0.f, Yaw + 90.f, 0.f).Vector();
		auto SpotAt = [&](int32 Slot) { return GroundAt(Origin + Forward * (700.f + 500.f * (Slot / 4)) + Right * ((Slot % 4) - 1.5f) * 500.f); };

		// 1. Catalogue.
		const TArray<USelvaStructureRecipe*>& All = SelvaBuild::GetAll();
		Check(All.Num() >= 7, FString::Printf(TEXT("catalogue : %d recettes (au moins 7)"), All.Num()));
		for (const TCHAR* Id : { TEXT("Abri"), TEXT("FeuDeCamp"), TEXT("Mur"), TEXT("Plancher"), TEXT("Porte"), TEXT("Couchage"), TEXT("RatelierBuches") })
		{
			Check(SelvaBuild::Find(Id) != nullptr, FString::Printf(TEXT("recette %s"), Id));
		}
		for (int32 Cat = 0; Cat < SelvaBuild::NumCategories; ++Cat)
		{
			TArray<USelvaStructureRecipe*> InCat;
			SelvaBuild::GetCategory(static_cast<ESelvaBuildCategory>(Cat), InCat);
			Check(InCat.Num() > 0, FString::Printf(TEXT("onglet %s : %d recette(s)"), *SelvaBuild::GetCategoryName(static_cast<ESelvaBuildCategory>(Cat)), InCat.Num()));
		}

		// 2. Chaque recette se termine, avec sa fonction.
		ASelvaBuildSite* Rack = nullptr;
		ASelvaBuildSite* Door = nullptr;
		ASelvaBuildSite* Bed = nullptr;
		int32 Slot = 0;
		for (USelvaStructureRecipe* Recipe : All)
		{
			ASelvaBuildSite* Site = ASelvaBuildSite::SpawnSite(World, Recipe, SpotAt(Slot++), Yaw + 180.f, this);
			if (!Site)
			{
				Check(false, FString::Printf(TEXT("%s : création du chantier"), *Recipe->GetRecipeId().ToString()));
				continue;
			}
			Site->Tags.Add(TEXT("SelvaDebug"));
			Site->DebugDeposit(-1);
			Check(Site->IsComplete() && Site->GetActiveFunction() == Recipe->Function && SelvaBuild::Find(Site->GetRecipeId()) == Recipe,
				FString::Printf(TEXT("%s terminé (%d pièces, fonction %d)"), *Recipe->GetRecipeId().ToString(), Recipe->Pieces.Num(), static_cast<int32>(Recipe->Function)));
			Rack = Recipe->GetRecipeId() == TEXT("RatelierBuches") ? Site : Rack;
			Door = Recipe->GetRecipeId() == TEXT("Porte") ? Site : Door;
			Bed = Recipe->Function == ESelvaStructureFunction::Bed ? Site : Bed;
		}

		// 3. Râtelier : ranger, reprendre, plein.
		if (Rack)
		{
			GoNear(Rack);
			PS->TrySpendLogs(PS->GetLogCount());
			PS->AddLogs(2);
			Server_UseStructure_Implementation(Rack);
			RpcTokens = 10.f;
			Server_UseStructure_Implementation(Rack);
			Check(Rack->GetStoredUnits() == 2 && PS->GetLogCount() == 0, FString::Printf(TEXT("râtelier : 2 rangées (rangées %d, portées %d)"), Rack->GetStoredUnits(), PS->GetLogCount()));
			Server_UseStructure_Implementation(Rack);
			Check(Rack->GetStoredUnits() == 1 && PS->GetLogCount() == 1, FString::Printf(TEXT("râtelier : 1 reprise (rangées %d, portées %d)"), Rack->GetStoredUnits(), PS->GetLogCount()));
			while (Rack->StoreUnit() == ESelvaActionResult::Ok) {}
			Check(Rack->GetStoredUnits() == Rack->GetStorageCapacity() && Rack->StoreUnit() == ESelvaActionResult::StorageFull,
				FString::Printf(TEXT("râtelier plein à %d"), Rack->GetStorageCapacity()));
		}
		else
		{
			Check(false, TEXT("râtelier introuvable"));
		}

		// 4. Porte : ouvrir, fermer.
		if (Door)
		{
			GoNear(Door);
			Server_UseStructure_Implementation(Door);
			const bool bOpened = Door->IsDoorOpen();
			RpcTokens = 10.f;
			Server_UseStructure_Implementation(Door);
			Check(bOpened && !Door->IsDoorOpen(), TEXT("porte : ouverte puis fermée"));
		}

		// 5. Couchage : repos (endurance, point de repos), puis refus avant une minute.
		if (Bed && Survival)
		{
			GoNear(Bed);
			Survival->ConsumeStamina(40.f);
			PS->LastRestServerTime = -1000.f;
			Server_UseStructure_Implementation(Bed);
			const float RestTime = PS->LastRestServerTime;
			Check(PS->bHasRestPoint && Survival->GetStaminaPct() > 0.99f, FString::Printf(TEXT("couchage : repos (endurance %.0f %%)"), Survival->GetStaminaPct() * 100.f));
			RpcTokens = 10.f;
			Server_UseStructure_Implementation(Bed);
			Check(PS->LastRestServerTime == RestTime, TEXT("couchage : second repos refusé"));
		}

		// 6. Ressources multiples : une porte montée avec bûches portées et bâtons de l'inventaire.
		if (USelvaStructureRecipe* DoorRecipe = SelvaBuild::Find(TEXT("Porte")))
		{
			ASelvaBuildSite* Plan = ASelvaBuildSite::SpawnSite(World, DoorRecipe, SpotAt(Slot++), Yaw, this);
			Plan->Tags.Add(TEXT("SelvaDebug"));
			GoNear(Plan);
			const int32 Sticks = DoorRecipe->GetTotalCost(ESelvaResource::Stick);
			if (Inventory)
			{
				Inventory->RemoveItem(SelvaItems::Ids::Stick, Inventory->CountOf(SelvaItems::Ids::Stick));
				Inventory->AddItem(SelvaItems::Ids::Stick, Sticks);
			}
			for (int32 Step = 0; Step < 40 && !Plan->IsComplete(); ++Step)
			{
				ESelvaResource Needed;
				if (Plan->GetNeededResource(Needed) && Needed == ESelvaResource::Log && PS->GetLogCount() == 0)
				{
					PS->AddLogs(2);
				}
				RpcTokens = 10.f;
				Server_DepositToSite_Implementation(Plan);
			}
			Check(Plan->IsComplete() && Inventory && Inventory->CountOf(SelvaItems::Ids::Stick) == 0,
				FString::Printf(TEXT("porte montée avec %d bûches et %d bâtons (bâtons restants %d)"), DoorRecipe->GetTotalCost(ESelvaResource::Log), Sticks,
					Inventory ? Inventory->CountOf(SelvaItems::Ids::Stick) : -1));

			// 7. Annulation d'un plan à moitié monté : bûches et bâtons apportés retombent.
			ASelvaBuildSite* Half = ASelvaBuildSite::SpawnSite(World, DoorRecipe, SpotAt(Slot++), Yaw, this);
			Half->DebugDeposit(DoorRecipe->GetTotalCost(ESelvaResource::Log) + 2);
			GoNear(Half);
			const int32 LogsBefore = CountLogs();
			const int32 SticksBefore = CountStickPickups();
			Server_CancelSite_Implementation(Half);
			Check(CountLogs() - LogsBefore == DoorRecipe->GetTotalCost(ESelvaResource::Log) && CountStickPickups() - SticksBefore == 2,
				FString::Printf(TEXT("annulation : %d bûches et %d bâtons rendus"), CountLogs() - LogsBefore, CountStickPickups() - SticksBefore));
		}

		// 8. Démontage du râtelier plein : la moitié du coût (arrondie au-dessus) et les bûches rangées retombent.
		if (IsValid(Rack))
		{
			GoNear(Rack);
			const int32 Stored = Rack->GetStoredUnits();
			const int32 LogsBefore = CountLogs();
			const int32 SticksBefore = CountStickPickups();
			const USelvaStructureRecipe* RackRecipe = Rack->GetRecipe();
			Server_CancelSite_Implementation(Rack);
			const int32 ExpectedLogs = FMath::CeilToInt(RackRecipe->GetTotalCost(ESelvaResource::Log) * ASelvaBuildSite::DismantleRefundRatio) + Stored;
			const int32 ExpectedSticks = FMath::CeilToInt(RackRecipe->GetTotalCost(ESelvaResource::Stick) * ASelvaBuildSite::DismantleRefundRatio);
			Check(CountLogs() - LogsBefore == ExpectedLogs && CountStickPickups() - SticksBefore == ExpectedSticks,
				FString::Printf(TEXT("démontage du râtelier : %d bûches (attendu %d), %d bâtons (attendu %d)"), CountLogs() - LogsBefore, ExpectedLogs,
					CountStickPickups() - SticksBefore, ExpectedSticks));
		}

		// 9. Lancer et poser une bûche.
		{
			SetActorLocation(Origin, false, nullptr, ETeleportType::TeleportPhysics);
			PS->TrySpendLogs(PS->GetLogCount());
			PS->AddLogs(2);
			TSet<const ASelvaLog*> Before;
			for (TActorIterator<ASelvaLog> It(World); It; ++It)
			{
				Before.Add(*It);
			}
			RpcTokens = 10.f;
			Server_ThrowLog_Implementation(FVector_NetQuantizeNormal(Forward));
			RpcTokens = 10.f;
			Server_DropLog_Implementation();
			float Farthest = 0.f, Nearest = MAX_flt;
			for (TActorIterator<ASelvaLog> It(World); It; ++It)
			{
				if (!Before.Contains(*It))
				{
					const float Dist = FVector::Dist2D(It->GetActorLocation(), Origin);
					Farthest = FMath::Max(Farthest, Dist);
					Nearest = FMath::Min(Nearest, Dist);
				}
			}
			Check(PS->GetLogCount() == 0 && Farthest >= 300.f && Nearest <= 200.f,
				FString::Printf(TEXT("lancer à %.0f cm, pose à %.0f cm, portées %d"), Farthest, Nearest, PS->GetLogCount()));
		}

		SetActorLocation(Origin, false, nullptr, ETeleportType::TeleportPhysics);
		UE_LOG(LogSelva, Log, TEXT("[BuildTest] terminé : %d échec(s)"), Fails);
	}
	else if (Parts[0] == TEXT("aispawn"))
	{
		// aispawn [N=3] [DistMin=1500] : Greffés groupés autour de ce joueur.
		const float MinDist = Parts.Num() > 2 ? FCString::Atof(*Parts[2]) : 1500.f;
		ASelvaEnemyCharacter::SpawnGroup(World, GetActorLocation(), Parts.Num() > 1 ? FMath::Clamp(Arg, 1, 12) : 3, nullptr, MinDist, MinDist + 1000.f);
	}
	else if (Parts[0] == TEXT("aikill"))
	{
		for (TActorIterator<ASelvaEnemyCharacter> It(World); It; ++It)
		{
			UGameplayStatics::ApplyDamage(*It, 100000.f, GetController(), this, nullptr);
		}
	}
	else if (Parts[0] == TEXT("tp") && Parts.Num() >= 4)
	{
		TeleportTo(FVector(FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]), FCString::Atof(*Parts[3])), GetActorRotation());
	}
	else if (Parts[0] == TEXT("body") && Parts.Num() >= 2)
	{
		// « body swing|chop|gather|build » : tous les autres corps (compagnons, autres joueurs) font ce
		// geste, répliqué comme en jeu (test des animations provisoires).
		const ESelvaBodyGesture Gesture = Parts[1] == TEXT("swing") ? ESelvaBodyGesture::Swing : Parts[1] == TEXT("chop") ? ESelvaBodyGesture::Chop
			: Parts[1] == TEXT("gather") ? ESelvaBodyGesture::Gather : Parts[1] == TEXT("build") ? ESelvaBodyGesture::Build : ESelvaBodyGesture::None;
		int32 Count = 0;
		for (TActorIterator<ASelvaCharacter> It(World); It; ++It)
		{
			if (*It != this)
			{
				It->PlayBodyGesture(Gesture);
				++Count;
			}
		}
		UE_LOG(LogSelva, Log, TEXT("[Corps] geste %s demandé à %d corps"), *Parts[1], Count);
	}
	else if (Parts[0] == TEXT("lookbody"))
	{
		// « lookbody [distance cm] [angle °] » : se place face au corps le plus proche (compagnon), à
		// la distance et sous l'angle donnés par rapport à son regard, et le regarde (captures).
		ASelvaCharacter* Nearest = nullptr;
		for (TActorIterator<ASelvaCharacter> It(World); It; ++It)
		{
			if (*It != this && (!Nearest || FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), GetActorLocation())))
			{
				Nearest = *It;
			}
		}
		if (Nearest)
		{
			const float Dist = Parts.Num() > 1 ? FCString::Atof(*Parts[1]) : 350.f;
			const float Angle = Parts.Num() > 2 ? FCString::Atof(*Parts[2]) : 35.f;
			const FVector Dir = FRotator(0.f, Nearest->GetActorRotation().Yaw + Angle, 0.f).Vector();
			const FVector Spot = Nearest->GetActorLocation() + Dir * Dist;
			TeleportTo(Spot, (-Dir).Rotation());
			if (AController* C = GetController())
			{
				C->SetControlRotation((Nearest->GetActorLocation() - FVector(0.f, 0.f, 20.f) - (Spot + FVector(0.f, 0.f, 64.f))).Rotation());
			}
			UE_LOG(LogSelva, Log, TEXT("[Corps] vue sur %s depuis %s"), *Nearest->GetName(), *Spot.ToCompactString());
		}
	}
	else if (Parts[0] == TEXT("fly"))
	{
		// « fly » / « fly off » : vol libre sans collision pour les vues aériennes de test.
		const bool bOn = !(Parts.Num() > 1 && Parts[1] == TEXT("off"));
		GetCharacterMovement()->SetMovementMode(bOn ? MOVE_Flying : MOVE_Walking);
		SetActorEnableCollision(!bOn);
		UE_LOG(LogSelva, Log, TEXT("[Test] vol libre %s"), bOn ? TEXT("activé") : TEXT("coupé"));
	}
	else if (Parts[0] == TEXT("tp") && Parts.Num() == 3)
	{
		// « tp X Y » : posé debout sur le sol à cet endroit.
		const FVector Ground = GroundAt(FVector(FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]), GetActorLocation().Z));
		TeleportTo(Ground + FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 5.f), GetActorRotation());
	}
	else if (Parts[0] == TEXT("hurt") && Survival)
	{
		// « hurt 30 » : dégâts directs ; sans nombre, coup mortel (tester le sac et la réapparition).
		Survival->ApplyDamage(Parts.Num() > 1 ? FCString::Atof(*Parts[1]) : 100000.f);
		UE_LOG(LogSelva, Log, TEXT("[Test] %s blessé : vie %.0f"), *GetName(), Survival->GetHealth());
	}
	else if (Parts[0] == TEXT("frontale"))
	{
		// frontale [use|on|off|charge S|grab] : tests de la lampe frontale (grotte G1).
		USelvaPlayerLightComponent* Light = FindComponentByClass<USelvaPlayerLightComponent>();
		const FString Sub = Parts.Num() > 1 ? Parts[1] : FString();
		if (Light && Inventory)
		{
			if (Sub == TEXT("use"))
			{
				Inventory->OnItemUsed.Broadcast(SelvaItems::Find(SelvaItems::Ids::Headlamp), this);
			}
			else if (Sub == TEXT("on") || Sub == TEXT("off"))
			{
				Light->RequestMode(Sub == TEXT("on") ? ESelvaPlayerLightMode::Headlamp : ESelvaPlayerLightMode::Off);
			}
			else if (Sub == TEXT("charge") && Parts.Num() > 2)
			{
				Light->ServerSetHeadlampCharge(FCString::Atof(*Parts[2]));
			}
			else if (Sub == TEXT("grab"))
			{
				// Ramasse, comme la touche E, les objets posés à moins de 3 m.
				TArray<ASelvaItemPickup*> Near;
				for (TActorIterator<ASelvaItemPickup> It(World); It; ++It)
				{
					if (FVector::Dist(It->GetActorLocation(), GetActorLocation()) < 300.f)
					{
						Near.Add(*It);
					}
				}
				for (ASelvaItemPickup* Pickup : Near)
				{
					Inventory->DebugPickup(Pickup);
				}
			}
			UE_LOG(LogSelva, Log, TEXT("[Test] frontale : portée %d, mode %d, charge %.1f s (%d %%), piles %d, frontales %d, croquis %d"),
				Light->IsHeadlampWorn() ? 1 : 0, int32(Light->GetMode()), Light->GetHeadlampChargeSeconds(), Light->GetHeadlampChargePct(),
				Inventory->CountOf(SelvaItems::Ids::Battery), Inventory->CountOf(SelvaItems::Ids::Headlamp), Inventory->CountOf(SelvaItems::Ids::BunkerSketch));
		}
	}
	else if (Parts[0] == TEXT("inv") && Inventory)
	{
		// Inventaire, poids porté et sacs présents dans le monde, dans le journal.
		FString List;
		for (const FSelvaItemStack& Stack : Inventory->GetSlots())
		{
			List += FString::Printf(TEXT("%s%s x%d"), List.IsEmpty() ? TEXT("") : TEXT(", "), *Stack.ItemId.ToString(), Stack.Count);
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] %s en %s : %s ; poids %.1f / %.0f kg, vitesse x%.2f, en grotte %d"), *GetName(), *GetActorLocation().ToCompactString(),
			*List, Inventory->GetCurrentWeight(), Inventory->GetMaxWeight(), Inventory->GetSpeedFactor(), PS && PS->IsInCave() ? 1 : 0);
		for (TActorIterator<ASelvaItemBag> It(World); It; ++It)
		{
			UE_LOG(LogSelva, Log, TEXT("[Test] sac « %s » en %s"), *It->GetLabel(), *It->GetActorLocation().ToCompactString());
		}
	}
	else if (Parts[0] == TEXT("takebag") && Inventory)
	{
		// Vide le sac le plus proche dans l'inventaire (comme la touche E).
		ASelvaItemBag* Nearest = nullptr;
		for (TActorIterator<ASelvaItemBag> It(World); It; ++It)
		{
			if (!Nearest || FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), GetActorLocation()))
			{
				Nearest = *It;
			}
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] sac ramassé : %d objet(s) repris"), Nearest ? Nearest->TransferTo(Inventory) : -1);
	}
	else if (Parts[0] == TEXT("daycycle") && Parts.Num() >= 2)
	{
		// Raccourcit le cycle jour-nuit (tester le pourrissement de la viande sans attendre 40 minutes).
		if (ASelvaGameState* GS = World->GetGameState<ASelvaGameState>())
		{
			GS->SetCycleSeconds(FCString::Atof(*Parts[1])); // même horloge que « Selva time len N »
			UE_LOG(LogSelva, Log, TEXT("[Test] cycle jour-nuit réglé sur %.0f s"), GS->DayNightCycleSeconds);
		}
	}
	else if (Parts[0] == TEXT("ailist"))
	{
		// « ailist » : position et distance de chaque ennemi (tests de seuil et de navigation).
		for (TActorIterator<ASelvaEnemyCharacter> It(World); It; ++It)
		{
			UE_LOG(LogSelva, Log, TEXT("[Test] ennemi %s en %s, à %.1f m, vitesse %.0f"), *It->GetName(), *It->GetActorLocation().ToCompactString(),
				FVector::Dist(It->GetActorLocation(), GetActorLocation()) / 100.f, It->GetVelocity().Size());
		}
	}
	else if (Parts[0] == TEXT("gate") || Parts[0] == TEXT("threshold") || Parts[0] == TEXT("barricade"))
	{
		// « gate|threshold|barricade [off] » : ouvre le verrou, lève le seuil ou pose la barricade la plus proche (off : l'inverse).
		const bool bOn = !(Parts.Num() > 1 && Parts[1] == TEXT("off"));
		AActor* Best = nullptr;
		float BestDist = TNumericLimits<float>::Max();
		UClass* Wanted = Parts[0] == TEXT("gate") ? ASelvaGate::StaticClass() : Parts[0] == TEXT("threshold") ? ASelvaCaveThreshold::StaticClass() : ASelvaBarricadeSocket::StaticClass();
		for (TActorIterator<AActor> It(World, Wanted); It; ++It)
		{
			const float Dist = FVector::Dist(It->GetActorLocation(), GetActorLocation());
			if (Dist < BestDist) { BestDist = Dist; Best = *It; }
		}
		if (ASelvaGate* Gate = Cast<ASelvaGate>(Best)) { Gate->SetOpen(bOn); }
		else if (ASelvaCaveThreshold* Threshold = Cast<ASelvaCaveThreshold>(Best)) { Threshold->SetLifted(bOn); }
		else if (ASelvaBarricadeSocket* Socket = Cast<ASelvaBarricadeSocket>(Best)) { Socket->SetBuilt(bOn); }
		UE_LOG(LogSelva, Log, TEXT("[Test] %s %s : %s à %.0f m"), *Parts[0], bOn ? TEXT("on") : TEXT("off"), Best ? *Best->GetName() : TEXT("aucun"), Best ? BestDist / 100.f : 0.f);
	}
	else if (Parts[0] == TEXT("spawncave") && Parts.Num() >= 3)
	{
		// « spawncave X Y » : grotte de test, une zone de 20 m de côté et son point de passage au centre.
		const FVector Center = GroundAt(FVector(FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]), GetActorLocation().Z));
		World->SpawnActor<ASelvaCaveZone>(ASelvaCaveZone::StaticClass(), Center + FVector(0.f, 0.f, 350.f), FRotator::ZeroRotator);
		World->SpawnActor<ASelvaCaveCheckpoint>(ASelvaCaveCheckpoint::StaticClass(), Center + FVector(0.f, 0.f, 100.f), FRotator::ZeroRotator);
		UE_LOG(LogSelva, Log, TEXT("[Test] grotte de test : zone et point de passage en %s"), *Center.ToCompactString());
	}
	else if (Parts[0] == TEXT("race") && PS && LoadedRecipes.Num() > 0)
	{
		// Tests de concurrence : deux requêtes traitées dans la même image serveur.
		const FVector Spot = GroundAt(GetActorLocation() + FRotator(0.f, GetActorRotation().Yaw, 0.f).Vector() * 250.f);
		USelvaStructureRecipe* Shelter = SelvaBuild::Find(TEXT("Abri")) ? SelvaBuild::Find(TEXT("Abri")) : LoadedRecipes[0].Get();
		RpcTokens = 10.f;

		// a) annulation + dépôt dans la même image : le dépôt est refusé, aucune bûche perdue.
		PS->TrySpendLogs(PS->GetLogCount());
		PS->AddLogs(2);
		ASelvaBuildSite* SiteA = ASelvaBuildSite::SpawnSite(World, Shelter, Spot, 0.f, this);
		SiteA->DebugDeposit(1);
		const int32 LogsBeforeA = CountLogs();
		Server_CancelSite_Implementation(SiteA);
		Server_DepositToSite_Implementation(SiteA);
		const bool bA = PS->GetLogCount() == 2 && CountLogs() - LogsBeforeA == 1;
		UE_LOG(LogSelva, Log, TEXT("[Race] a) annulation+dépôt : portées %d (attendu 2), rendues au sol %d (attendu 1) -> %s"),
			PS->GetLogCount(), CountLogs() - LogsBeforeA, bA ? TEXT("OK") : TEXT("ECHEC"));

		// b) double annulation : un seul remboursement.
		ASelvaBuildSite* SiteB = ASelvaBuildSite::SpawnSite(World, Shelter, Spot, 0.f, this);
		SiteB->DebugDeposit(2);
		const int32 LogsBeforeB = CountLogs();
		Server_CancelSite_Implementation(SiteB);
		Server_CancelSite_Implementation(SiteB);
		const bool bB = CountLogs() - LogsBeforeB == 2;
		UE_LOG(LogSelva, Log, TEXT("[Race] b) double annulation : rendues %d (attendu 2) -> %s"), CountLogs() - LogsBeforeB, bB ? TEXT("OK") : TEXT("ECHEC"));

		// c) double dépôt de la dernière unité : une seule consommée.
		USelvaStructureRecipe* Fire = SelvaBuild::Find(TEXT("FeuDeCamp")) ? SelvaBuild::Find(TEXT("FeuDeCamp")) : Shelter;
		ASelvaBuildSite* SiteC = ASelvaBuildSite::SpawnSite(World, Fire, Spot, 0.f, this);
		SiteC->DebugDeposit(Fire->GetTotalCost(ESelvaResource::Log) - 1);
		Server_DepositToSite_Implementation(SiteC);
		Server_DepositToSite_Implementation(SiteC);
		const bool bC = SiteC->IsComplete() && PS->GetLogCount() == 1;
		UE_LOG(LogSelva, Log, TEXT("[Race] c) double dernier dépôt : terminé %d, portées %d (attendu 1) -> %s"),
			SiteC->IsComplete() ? 1 : 0, PS->GetLogCount(), bC ? TEXT("OK") : TEXT("ECHEC"));
		SiteC->Destroy();
	}
#endif
}

void ASelvaCharacter::GetAimPoint(FVector& OutStart, FVector& OutDirection) const
{
	OutStart = FirstPersonCamera->GetComponentLocation();
	OutDirection = GetControlRotation().Vector();
}

void ASelvaCharacter::UpdateAim()
{
	AimedTree = nullptr;
	AimedEnemy = nullptr;
	AimedLog = nullptr;
	AimedRock = nullptr;
	AimedPickup = nullptr;
	AimedSite = nullptr;
	AimedCarcass = nullptr;
	AimedArrow = nullptr;
	AimedFoliage = nullptr;
	AimedFoliageIndex = INDEX_NONE;

	FVector Start, Direction;
	GetAimPoint(Start, Direction);

	// La visée traverse les pièces translucides des plans : on peut frapper un arbre ou ramasser
	// une bûche situés derrière ou dans un plan. Le plan traversé reste visé pour y déposer (E).
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaAim), false, this);
	FHitResult LastHit;
	for (int32 Attempt = 0; Attempt < 6; ++Attempt)
	{
		FHitResult Hit;
		if (!GetWorld()->LineTraceSingleByChannel(Hit, Start, Start + Direction * InteractRange, ECC_Visibility, Params))
		{
			LastHit = FHitResult();
			break;
		}
		LastHit = Hit;
		AActor* HitActor = Hit.GetActor();
		if (ASelvaBuildSite* Site = Cast<ASelvaBuildSite>(HitActor))
		{
			// Chantiers et structures terminées (E : utiliser, C maintenu : démonter).
			if (!Site->IsPreview() && !AimedSite.IsValid())
			{
				AimedSite = Site;
			}
			if (Site->IsPassThroughComponent(Hit.GetComponent()))
			{
				Params.AddIgnoredComponent(Hit.GetComponent());
				continue;
			}
			break; // pièce solide : arrête la visée
		}
		if (ASelvaEnemyCharacter* Enemy = Cast<ASelvaEnemyCharacter>(HitActor))
		{
			if (!Enemy->IsDead())
			{
				AimedEnemy = Enemy;
			}
		}
		else if (ASelvaTree* Tree = Cast<ASelvaTree>(HitActor))
		{
			if (!Tree->IsFelled())
			{
				AimedTree = Tree;
			}
		}
		else if (ASelvaLog* Log = Cast<ASelvaLog>(HitActor))
		{
			AimedLog = Log;
		}
		else if (ASelvaRock* Rock = Cast<ASelvaRock>(HitActor))
		{
			AimedRock = Rock;
		}
		else if (ASelvaItemPickup* Pickup = Cast<ASelvaItemPickup>(HitActor))
		{
			AimedPickup = Pickup;
		}
		else if (ASelvaAnimal* Animal = Cast<ASelvaAnimal>(HitActor))
		{
			if (Animal->IsDead() && !Animal->IsSkinned())
			{
				AimedCarcass = Animal; // E maintenu : dépecer
			}
		}
		else if (ASelvaArrow* Arrow = Cast<ASelvaArrow>(HitActor))
		{
			// Flèche plantée (E : la reprendre) ; la visée continue derrière (arbre où elle est plantée).
			if (Arrow->IsRecoverable() && !AimedArrow.IsValid())
			{
				AimedArrow = Arrow;
			}
			Params.AddIgnoredActor(Arrow);
			continue;
		}
		break;
	}

	// Plante de la carte (fougère, arbuste, palmier, arbre) : touchée par la visée ou tout près de la ligne.
	if (!AimedEnemy.IsValid() && !AimedTree.IsValid())
	{
		if (const USelvaFoliageSubsystem* Foliage = USelvaFoliageSubsystem::Get(this))
		{
			UInstancedStaticMeshComponent* FoliageComponent = nullptr;
			int32 FoliageIndex = INDEX_NONE;
			if (Foliage->FindTarget(Start, Direction, InteractRange, LastHit.bBlockingHit ? &LastHit : nullptr, this, FoliageComponent, FoliageIndex))
			{
				AimedFoliage = FoliageComponent;
				AimedFoliageIndex = FoliageIndex;
			}
		}
	}

	// Rien à ramasser pile sous la visée : l'objet le plus proche de la ligne, dans un cône.
	if (!AimedPickup.IsValid() && !AimedLog.IsValid() && !AimedRock.IsValid() && !AimedArrow.IsValid() && !AimedCarcass.IsValid())
	{
		UpdatePickupAssist(Start, Direction);
	}
}

void ASelvaCharacter::UpdatePickupAssist(const FVector& Start, const FVector& Direction)
{
	UWorld* World = GetWorld();
	const float Now = World->GetTimeSeconds();
	if (Now - LastPickupAssistTime >= 0.1f)
	{
		LastPickupAssistTime = Now;
		PickupAssistActor = nullptr;

		// Un peu plus loin que la visée, dans un cône de 20° (ou à moins de 45 cm de la ligne, pour ce qui est aux pieds).
		const float Reach = InteractRange + 80.f;
		TArray<FOverlapResult> Overlaps;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaPickupAssist), false, this);
		World->OverlapMultiByChannel(Overlaps, Start, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(Reach), Params);
		const float MinCos = FMath::Cos(FMath::DegreesToRadians(20.f));
		struct FCandidate { AActor* Actor; FVector Point; float Score; };
		TArray<FCandidate> Candidates;
		TSet<AActor*> Seen;
		for (const FOverlapResult& Overlap : Overlaps)
		{
			AActor* Actor = Overlap.GetActor();
			const UPrimitiveComponent* Component = Overlap.GetComponent();
			if (!Actor || !Component || Seen.Contains(Actor))
			{
				continue;
			}
			const ASelvaItemPickup* Pickup = Cast<ASelvaItemPickup>(Actor);
			if (!(Pickup && !Pickup->IsEmpty()) && !Actor->IsA<ASelvaLog>() && !Actor->IsA<ASelvaRock>())
			{
				continue;
			}
			Seen.Add(Actor);
			const FVector Point = Component->Bounds.Origin;
			const FVector ToPoint = Point - Start;
			const float Along = FVector::DotProduct(ToPoint, Direction);
			if (Along < 10.f || Along > Reach)
			{
				continue;
			}
			const float Cos = Along / FMath::Max(ToPoint.Size(), 1.f);
			const float Off = FVector::Dist(Point, Start + Direction * Along);
			if (Cos < MinCos && Off > 45.f)
			{
				continue;
			}
			Candidates.Add({ Actor, Point, (1.f - Cos) * 10.f + Along / Reach * 0.2f });
		}
		Candidates.Sort([](const FCandidate& A, const FCandidate& B) { return A.Score < B.Score; });
		for (int32 Tried = 0; Tried < FMath::Min(Candidates.Num(), 4); ++Tried)
		{
			// À vue : rien de solide entre les yeux et l'objet.
			FHitResult Block;
			if (World->LineTraceSingleByChannel(Block, Start, Candidates[Tried].Point, ECC_Visibility, Params)
				&& Block.GetActor() != Candidates[Tried].Actor
				&& !Block.GetActor()->IsA<ASelvaItemPickup>() && !Block.GetActor()->IsA<ASelvaLog>() && !Block.GetActor()->IsA<ASelvaRock>())
			{
				continue;
			}
			PickupAssistActor = Candidates[Tried].Actor;
			break;
		}
	}

	AActor* Actor = PickupAssistActor.Get();
	if (!IsValid(Actor) || Actor->IsActorBeingDestroyed())
	{
		return;
	}
	if (ASelvaItemPickup* Pickup = Cast<ASelvaItemPickup>(Actor))
	{
		AimedPickup = Pickup;
	}
	else if (ASelvaLog* Log = Cast<ASelvaLog>(Actor))
	{
		AimedLog = Log;
	}
	else if (ASelvaRock* Rock = Cast<ASelvaRock>(Actor))
	{
		AimedRock = Rock;
	}
}

bool ASelvaCharacter::CutAimedFoliage()
{
	UInstancedStaticMeshComponent* Component = AimedFoliage.Get();
	FName KeyOwner, KeyName;
	if (!Component || AimedFoliageIndex == INDEX_NONE || !USelvaFoliageSubsystem::MakeKey(Component, KeyOwner, KeyName))
	{
		return false;
	}
	Server_CutFoliage(KeyOwner, KeyName, AimedFoliageIndex);
	return true;
}

void ASelvaCharacter::Server_CutFoliage_Implementation(FName FoliageOwner, FName FoliageComponent, int32 Index)
{
	USelvaFoliageSubsystem* Foliage = USelvaFoliageSubsystem::Get(this);
	UInstancedStaticMeshComponent* Target = Foliage ? Foliage->FindComponent(FoliageOwner, FoliageComponent) : nullptr;
	if (!Target || !GetController() || !Target->IsValidInstance(Index) || Foliage->GetInstanceKind(Target, Index) == ESelvaFoliageKind::None)
	{
		return;
	}
	// Portée : distance horizontale au pied de la plante, avec marge pour la latence.
	FTransform Transform;
	Target->GetInstanceTransform(Index, Transform, true);
	if (FVector::Dist2D(GetActorLocation(), Transform.GetLocation()) > InteractRange + 150.f)
	{
		return;
	}
	// Cadence : comme les arbres (0,3 s), via le seau de jetons des RPC.
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now - LastFoliageCutServerTime < 0.3f)
	{
		return;
	}
	LastFoliageCutServerTime = Now;
	const float ChopFactor = Combat ? Combat->GetChopFactor() : 1.f;
	if (ChopFactor <= 0.f)
	{
		return;
	}
	const bool bTree = Foliage->GetInstanceKind(Target, Index) == ESelvaFoliageKind::Tree;
	// Un arbre coûte de l'endurance comme les autres ; une plante, la moitié.
	if (Survival && !Survival->ConsumeStamina(ChopStaminaCost * (bTree ? 1.f : 0.5f)))
	{
		return;
	}
	const USelvaSkillsComponent* ChopSkills = USelvaSkillsComponent::Get(this);
	const float Damage = ChopDamage * ChopFactor * (ChopSkills ? ChopSkills->GetMeleeFactor() : 1.f);
	if (ASelvaTree* Tree = Foliage->ServerHit(Target, Index, Damage, ChopFactor, this))
	{
		if (Combat)
		{
			Combat->ServerWear(Combat->GetEquippedId(), 1);
		}
		SelvaAI::ReportNoise(this, Tree->GetActorLocation(), 1.f, TAG_SelvaNoise_Impact, 2500.f);
	}
	else
	{
		SelvaAI::ReportNoise(this, Transform.GetLocation(), 0.4f, TAG_SelvaNoise_Impact, 1200.f);
	}
}

// ---------------------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------------------

void ASelvaCharacter::PrimaryAction()
{
	if (IsCraftMenuOpen())
	{
		Crafting->MenuClick();
		return;
	}
	if (bBookOpen)
	{
		BookClick();
		return;
	}
	if (bBuildMode)
	{
		// Poser le plan est gratuit : les ressources s'apportent ensuite au chantier.
		if (bGhostValid)
		{
			Server_PlaceStructure(GetSelectedRecipe()->GetRecipeId(), GhostDesired, static_cast<int16>(GhostYaw));
			ExitBuildMode();
		}
		else
		{
			UE_LOG(LogSelva, Log, TEXT("Pose impossible : %s"), *GhostReason);
			SelvaSound::Play2D(this, TEXT("UI.Refus"));
		}
		return;
	}

	// Accroché à une paroi : les deux mains sont prises.
	if (const USelvaClimbComponent* Climb = USelvaClimbComponent::Get(this); Climb && Climb->IsClimbing())
	{
		return;
	}
	// Équipement en main (harpon, grappin, lance-flammes, arme à feu) ; sous l'eau, seul le harpon.
	if (Equipment && Equipment->HandlePrimaryPressed())
	{
		return;
	}

	// Arc en main : le clic bande l'arc (le tir part au relâchement, PrimaryReleased).
	// Arme de corps à corps : le clic charge le coup, qui part au relâchement (StartMeleeSwing).
	if (Combat && Combat->HandlePrimaryPressed())
	{
		return;
	}
	StartMeleeSwing();
}

void ASelvaCharacter::StartMeleeSwing()
{
	// Cadence côté client, selon l'arme tenue (le serveur a ses propres limites).
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now - LastChopClientTime < (Combat ? Combat->GetAttackInterval() * 0.95f : 0.4f))
	{
		return;
	}
	LastChopClientTime = Now;
	// Souffle du coup : tout de suite ici, chez les autres par le serveur.
	{
		const bool bHeavySwing = Combat && Combat->IsHeavySwing();
		SelvaSound::PlayAt(this, bHeavySwing ? FName(TEXT("Melee.SwingLourd")) : FName(TEXT("Melee.Swing")), GetActorLocation() + GetActorForwardVector() * 60.f);
		if (HasAuthority())
		{
			SelvaSound::PlayAtAll(this, bHeavySwing ? FName(TEXT("Melee.SwingLourd")) : FName(TEXT("Melee.Swing")), GetActorLocation() + GetActorForwardVector() * 60.f, this);
		}
		else
		{
			Server_SwingSound(bHeavySwing);
		}
	}

	// Avec les bras à l'écran, le coup part tout de suite et l'arbre est touché à l'impact
	// (UpdateFirstPersonArms). Sans eux, le coup est envoyé immédiatement.
	if (FirstPersonArms && FirstPersonArms->GetSkinnedAsset())
	{
		SwingTime = 0.f;
		bChopPending = true;
	}
	else if (Combat && Combat->LocalMeleeImpact())
	{
	}
	else if (ASelvaEnemyCharacter* Enemy = AimedEnemy.Get())
	{
		Server_HitEnemy(Enemy);
	}
	else if (ASelvaTree* Tree = AimedTree.Get())
	{
		Server_ChopTree(Tree);
	}
	else
	{
		CutAimedFoliage();
	}
}

void ASelvaCharacter::PrimaryReleased()
{
	if (Equipment)
	{
		Equipment->HandlePrimaryReleased();
	}
	if (Combat)
	{
		Combat->HandlePrimaryReleased();
	}
}

void ASelvaCharacter::Interact()
{
	if (IsCraftMenuOpen())
	{
		Crafting->CraftSelected();
		return;
	}
	if (bBookOpen)
	{
		BookChoose();
		return;
	}
	// Traîneau ou tyrolienne visés, ou lâcher la tyrolienne en descente.
	if (Equipment && Equipment->HandleInteract())
	{
		return;
	}
	// Paroi de roche à piolet, échelle de corde, point d'ancrage, hamac de la cache.
	if (USelvaClimbComponent* Climb = USelvaClimbComponent::Get(this); Climb && Climb->HandleInteract())
	{
		return;
	}
	if (ASelvaItemPickup* Pickup = AimedPickup.Get())
	{
		if (Inventory)
		{
			Inventory->RequestPickup(Pickup);
		}
	}
	else if (ASelvaArrow* Arrow = AimedArrow.Get())
	{
		if (Combat)
		{
			Combat->RequestRecoverArrow(Arrow);
		}
	}
	else if (ASelvaAnimal* Carcass = AimedCarcass.Get())
	{
		if (Combat)
		{
			Combat->BeginSkinHold(Carcass); // E maintenu : le dépeçage se termine tout seul
		}
	}
	else if (ASelvaLog* Log = AimedLog.Get())
	{
		const ISelvaResourceHolder* Holder = Cast<ISelvaResourceHolder>(GetPlayerState());
		if (Holder && Holder->GetResourceCount(ESelvaResource::Log) >= Holder->GetResourceCapacity(ESelvaResource::Log))
		{
			ShowLocalMessage(ESelvaActionResult::HandsFull);
			return;
		}
		Server_PickupLog(Log);
	}
	else if (ASelvaRock* Rock = AimedRock.Get())
	{
		const ISelvaResourceHolder* Holder = Cast<ISelvaResourceHolder>(GetPlayerState());
		if (Holder && Holder->GetResourceCount(ESelvaResource::Rock) >= Holder->GetResourceCapacity(ESelvaResource::Rock))
		{
			ShowLocalMessage(ESelvaActionResult::HandsFull);
			return;
		}
		Server_PickupRock(Rock);
	}
	else if (ASelvaBuildSite* Site = AimedSite.Get())
	{
		const ISelvaResourceHolder* Holder = Cast<ISelvaResourceHolder>(GetPlayerState());
		if (Site->IsComplete())
		{
			const ESelvaStructureFunction Function = Site->GetActiveFunction();
			// Abîmée : E répare d'abord, si l'on porte de quoi (ressource principale de la recette).
			const USelvaStructureStateComponent* StructState = Site->GetState();
			if (StructState && StructState->IsDamaged() && Holder && Site->GetRecipe()
				&& Holder->GetResourceCount(Site->GetRecipe()->GetRepairResource()) > 0)
			{
				Server_RepairStructure(Site);
				return;
			}
			if (Function == ESelvaStructureFunction::Chest || Function == ESelvaStructureFunction::DryingRack
				|| Function == ESelvaStructureFunction::WaterCollector || Function == ESelvaStructureFunction::Trap)
			{
				const FSelvaItemStack* Selected = Inventory ? Inventory->GetSelectedStack() : nullptr;
				Server_UseStructureEx(Site, Selected ? Selected->ItemId : NAME_None, bIsCrouched);
				return;
			}
			if (Function == ESelvaStructureFunction::Storage && Holder && Site->GetRecipe())
			{
				// Même règle que le serveur : ranger si on porte la ressource et qu'il reste de la place,
				// sinon reprendre si on peut encore porter.
				const ESelvaResource Res = Site->GetRecipe()->StorageResource;
				const int32 Have = Holder->GetResourceCount(Res);
				const bool bCanStore = Have > 0 && Site->GetStoredUnits() < Site->GetStorageCapacity();
				const bool bCanTake = Site->GetStoredUnits() > 0 && Have < Holder->GetResourceCapacity(Res);
				if (bCanStore || bCanTake)
				{
					Server_UseStructure(Site);
				}
				else
				{
					ShowLocalMessage(Have > 0 ? ESelvaActionResult::StorageFull : ESelvaActionResult::StorageEmpty);
				}
			}
			else if (Function == ESelvaStructureFunction::Door || Function == ESelvaStructureFunction::Bed)
			{
				Server_UseStructure(Site);
			}
			else if (Function == ESelvaStructureFunction::Fire && Crafting)
			{
				Crafting->RequestUseFire(Site); // allumer, bois, cuisson
			}
			return;
		}
		ESelvaResource Needed;
		if (Holder && Site->GetNeededResource(Needed) && Holder->GetResourceCount(Needed) > 0)
		{
			Server_DepositToSite(Site);
		}
		else if (Site->GetNeededResource(Needed))
		{
			// La pièce suivante demande une ressource précise : on la nomme.
			ShowLocalText(FString::Printf(TEXT("Il faut : %s"), *SelvaResources::GetDisplayName(Needed, false)));
		}
		else
		{
			ShowLocalMessage(ESelvaActionResult::NoResource);
		}
	}
}

void ASelvaCharacter::ToggleBuildMode()
{
	if (IsCraftMenuOpen())
	{
		Crafting->CloseMenu();
	}
	// B : ouvre le livre ; B dans le livre ou en pose : ferme.
	if (bBookOpen)
	{
		CloseBook();
		return;
	}
	if (bBuildMode)
	{
		ExitBuildMode();
		return;
	}
	LoadRecipes();
	if (LoadedRecipes.IsEmpty())
	{
		UE_LOG(LogSelva, Warning, TEXT("Aucune recette de structure : livre de construction vide"));
		return;
	}
	OpenBook();
}

void ASelvaCharacter::ExitBuildMode()
{
	// Clic droit hors menus : parade (arme de corps à corps), lunette, ou annuler l'ancrage du grappin.
	if (!IsCraftMenuOpen() && !bBookOpen && !bBuildMode)
	{
		if (Combat && Combat->HandleSecondaryPressed())
		{
			return;
		}
		if (Equipment)
		{
			Equipment->ToggleScope();
		}
		return;
	}
	if (IsCraftMenuOpen())
	{
		Crafting->CloseMenu();
		return;
	}
	if (bBookOpen)
	{
		CloseBook();
	}
	bBuildMode = false;
	DestroyGhost();
}

void ASelvaCharacter::RotateBuild(const FInputActionValue& Value)
{
	const float Steps = Value.Get<float>();
	if (IsCraftMenuOpen() && !FMath::IsNearlyZero(Steps))
	{
		Crafting->MenuMove(Steps > 0.f ? -1 : 1); // molette vers le haut : ligne précédente
		return;
	}
	if (bBookOpen && !FMath::IsNearlyZero(Steps))
	{
		BookMove(Steps > 0.f ? -1 : 1); // molette vers le haut : ligne précédente
		return;
	}
	if (bBuildMode && !FMath::IsNearlyZero(Steps))
	{
		const USelvaStructureRecipe* Recipe = GetSelectedRecipe();
		BuildYawOffset = FRotator::NormalizeAxis(BuildYawOffset + Steps * (Recipe ? Recipe->RotationStep : 15.f));
	}
}

void ASelvaCharacter::NextRecipe()
{
	if (bBookOpen)
	{
		BookNextCategory();
		return;
	}
	if (bBuildMode && LoadedRecipes.Num() > 1)
	{
		SelectedRecipe = (SelectedRecipe + 1) % LoadedRecipes.Num();
		DestroyGhost(); // l'aperçu sera recréé avec la nouvelle recette
		return;
	}
	// Hors construction : tirer ou lâcher le traîneau, décrocher une tyrolienne.
	if (!bBuildMode && Equipment)
	{
		Equipment->HandleSecondary();
	}
}

void ASelvaCharacter::CancelHoldStarted()
{
	if (Swim && Swim->HandleDivePressed())
	{
		return; // à la nage, C fait plonger
	}
	bCancelHeld = true;
	CancelHeldTime = 0.f;
}

void ASelvaCharacter::CancelHoldReleased()
{
	if (Swim)
	{
		Swim->HandleDiveReleased();
	}
	bCancelHeld = false;
	CancelHeldTime = 0.f;
}

void ASelvaCharacter::DropLog()
{
	// G enfoncé : on attend le relâchement pour savoir s'il faut poser ou lancer.
	const ISelvaResourceHolder* Holder = Cast<ISelvaResourceHolder>(GetPlayerState());
	bDropHeld = Holder && (Holder->GetResourceCount(ESelvaResource::Log) > 0 || Holder->GetResourceCount(ESelvaResource::Rock) > 0);
	DropHeldTime = GetWorld()->GetTimeSeconds();
}

void ASelvaCharacter::DropLogReleased()
{
	if (!bDropHeld)
	{
		return;
	}
	bDropHeld = false;
	if (GetWorld()->GetTimeSeconds() - DropHeldTime >= ThrowHoldDuration)
	{
		FVector Start, Direction;
		GetAimPoint(Start, Direction);
		Server_ThrowLog(Direction);
	}
	else
	{
		Server_DropLog();
	}
}

float ASelvaCharacter::GetThrowCharge() const
{
	return bDropHeld && ThrowHoldDuration > 0.f ? FMath::Clamp((GetWorld()->GetTimeSeconds() - DropHeldTime) / ThrowHoldDuration, 0.f, 1.f) : 0.f;
}

FString ASelvaCharacter::GetActionMessage() const
{
	const UWorld* World = GetWorld();
	return World && World->GetTimeSeconds() - ActionMessageTime < 2.5f ? ActionMessage : FString();
}

void ASelvaCharacter::ShowLocalMessage(ESelvaActionResult Result)
{
	if (Result == ESelvaActionResult::Ok)
	{
		return;
	}
	ShowLocalText(SelvaResources::GetResultText(Result), Result != ESelvaActionResult::Rested);
}

void ASelvaCharacter::ShowLocalText(const FString& Text, bool bDenied)
{
	ActionMessage = Text;
	ActionMessageTime = GetWorld()->GetTimeSeconds();
	if (bDenied)
	{
		SelvaSound::Play2D(this, TEXT("UI.Refus"));
	}
}

void ASelvaCharacter::Client_ActionResult_Implementation(ESelvaActionResult Result)
{
	ShowLocalMessage(Result);
}

void ASelvaCharacter::Client_ShowNotice_Implementation(const FString& Text)
{
	ShowLocalText(Text, /*bDenied*/ false);
}

void ASelvaCharacter::UpdateCarrySpeed()
{
	const ASelvaPlayerState* PS = GetPlayerState<ASelvaPlayerState>();
	const int32 Carried = PS ? PS->GetLogCount() : 0;
	const int32 Rocks = PS ? PS->GetRockCount() : 0;
	const float Factor = (CarrySpeedFactors.Num() > 0 ? CarrySpeedFactors[FMath::Clamp(Carried, 0, CarrySpeedFactors.Num() - 1)] : 1.f)
		* (RockCarrySpeedFactors.Num() > 0 ? RockCarrySpeedFactors[FMath::Clamp(Rocks, 0, RockCarrySpeedFactors.Num() - 1)] : 1.f);
	const float Sprint = Survival ? Survival->GetSpeedFactor() : 1.f;
	// Charge de l'inventaire (répliquée au propriétaire : même calcul client et serveur).
	const float Load = Inventory ? Inventory->GetSpeedFactor() : 1.f;
	// À terre il rampe, ligoté ou pendu il ne bouge pas (répliqué : même calcul des deux côtés).
	const USelvaDownedComponent* Downed = FindComponentByClass<USelvaDownedComponent>();
	const float Plight = Downed ? Downed->GetSpeedFactor() : 1.f;
	// Compétence Vitesse (PlayerState répliqué : même calcul des deux côtés).
	const USelvaSkillsComponent* Skills = PS ? PS->GetSkills() : nullptr;
	const float Skill = Skills ? Skills->GetSpeedFactor() : 1.f;
	// Traîneau tiré (vide, chargé, en montée).
	const float Gear = Equipment ? Equipment->GetSpeedFactor() : 1.f;
	GetCharacterMovement()->MaxWalkSpeed = BaseWalkSpeed * Factor * Sprint * Load * Plight * Gear * Skill;
	// Nage : plus lente qu'à pied ; le sprint (endurance) et la compétence comptent, pas le traîneau.
	GetCharacterMovement()->MaxSwimSpeed = BaseSwimSpeed * Sprint * Load * Plight * Skill;
}

float ASelvaCharacter::TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	if (!HasAuthority())
	{
		return Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	}
	// Esquive, tir ami, parade (USelvaCombatComponent), puis gilet et plaques.
	bool bBlocked = false;
	if (Combat)
	{
		DamageAmount = Combat->ModifyIncomingDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser, bBlocked);
		if (DamageAmount <= 0.f)
		{
			return 0.f;
		}
	}
	if (Equipment)
	{
		DamageAmount = Equipment->ModifyIncomingDamage(DamageAmount, DamageEvent);
	}
	// Compétence Robustesse : moins de dégâts, après le gilet.
	if (const USelvaSkillsComponent* Skills = USelvaSkillsComponent::Get(this))
	{
		DamageAmount *= Skills->GetDamageTakenFactor();
	}
	const float Applied = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	// Réaction au coup : il bronche, ou vacille si son équilibre est épuisé.
	if (!bBlocked && Survival && !Survival->IsDead())
	{
		if (USelvaPoiseComponent* Poise = FindComponentByClass<USelvaPoiseComponent>())
		{
			Poise->ServerApplyFromDamage(Applied, DamageEvent, DamageCauser);
		}
	}
	return Applied;
}

void ASelvaCharacter::SecondaryReleased()
{
	if (Combat)
	{
		Combat->HandleSecondaryReleased();
	}
}

void ASelvaCharacter::InteractReleased()
{
	if (Combat)
	{
		Combat->CancelSkinHold();
	}
}

void ASelvaCharacter::Dodge()
{
	if (Combat && !IsCraftMenuOpen() && !bBookOpen)
	{
		// Direction de marche (touches tenues), en arrière sinon.
		Combat->RequestDodge(GetLastMovementInputVector());
	}
}

void ASelvaCharacter::UseItem()
{
	if (Inventory && !bBuildMode)
	{
		Inventory->RequestUseSelected();
	}
}

void ASelvaCharacter::DropItem()
{
	if (Inventory)
	{
		Inventory->RequestDropSelected();
	}
}

void ASelvaCharacter::NextItem()
{
	if (Inventory)
	{
		Inventory->SelectNext();
	}
}

bool ASelvaCharacter::IsCraftMenuOpen() const
{
	return Crafting && Crafting->IsMenuOpen();
}

void ASelvaCharacter::ToggleCraftMenu()
{
	if (!Crafting)
	{
		return;
	}
	// Un seul panneau à la fois : le livre de construction et la pose se ferment.
	if (!Crafting->IsMenuOpen())
	{
		if (bBookOpen)
		{
			CloseBook();
		}
		if (bBuildMode)
		{
			ExitBuildMode();
		}
	}
	Crafting->ToggleMenu();
}

void ASelvaCharacter::InspectItem()
{
	if (Inventory)
	{
		Inventory->ToggleInspect();
	}
}

void ASelvaCharacter::CrouchStarted()
{
	if (Swim && Swim->HandleDivePressed())
	{
		return; // à la nage, Ctrl fait plonger
	}
	if (Survival)
	{
		Survival->RequestSprint(false);
	}
	Crouch();
}

void ASelvaCharacter::CrouchReleased()
{
	if (Swim)
	{
		Swim->HandleDiveReleased();
	}
	UnCrouch(); // le moteur garde le joueur accroupi tant que le plafond est trop bas
}

void ASelvaCharacter::SprintStarted()
{
	if (Survival)
	{
		Survival->RequestSprint(true);
	}
}

void ASelvaCharacter::SprintReleased()
{
	if (Survival)
	{
		Survival->RequestSprint(false);
	}
}

void ASelvaCharacter::LoadRecipes()
{
	if (LoadedRecipes.Num() > 0)
	{
		return;
	}
	// Tout le catalogue (ordre du livre), plus d'éventuelles recettes listées à part.
	for (USelvaStructureRecipe* Recipe : SelvaBuild::GetAll())
	{
		LoadedRecipes.Add(Recipe);
	}
	for (const TSoftObjectPtr<USelvaStructureRecipe>& Soft : BuildRecipes)
	{
		USelvaStructureRecipe* Recipe = Soft.LoadSynchronous();
		if (Recipe && !LoadedRecipes.ContainsByPredicate([Recipe](const USelvaStructureRecipe* R) { return R->GetRecipeId() == Recipe->GetRecipeId(); }))
		{
			LoadedRecipes.Add(Recipe);
		}
	}
	SelectedRecipe = LoadedRecipes.Num() > 0 ? SelectedRecipe % LoadedRecipes.Num() : 0;
}

USelvaStructureRecipe* ASelvaCharacter::GetSelectedRecipe() const
{
	return LoadedRecipes.IsValidIndex(SelectedRecipe) ? LoadedRecipes[SelectedRecipe].Get() : nullptr;
}

void ASelvaCharacter::UpdateBuildGhost()
{
	if (bBookOpen)
	{
		UpdateBookHover();
	}
	if (!bBuildMode)
	{
		return;
	}
	USelvaStructureRecipe* Recipe = GetSelectedRecipe();
	if (!Recipe)
	{
		return;
	}

	// Point visé par la caméra ; au-delà de la distance maximale, il est ramené à cette distance
	// le long de l'axe de la caméra. Face avant de la structure tournée vers le joueur.
	FVector Start, Direction;
	GetAimPoint(Start, Direction);
	const float Yaw = GetControlRotation().Yaw;
	const float MaxDistance = Recipe->MaxPlaceDistance;
	float Distance = MaxDistance;
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaBuildAim), false, this);
	if (Ghost)
	{
		Params.AddIgnoredActor(Ghost);
	}
	if (GetWorld()->LineTraceSingleByChannel(Hit, Start, Start + Direction * MaxDistance, ECC_Visibility, Params))
	{
		Distance = Hit.Distance;
	}
	FVector Desired = Start + Direction * Distance;
	Desired.Z = FMath::Min(Desired.Z, GetActorLocation().Z + 200.f); // regard vers le ciel : on reste au sol
	const FVector Flat = FVector(Desired.X - GetActorLocation().X, Desired.Y - GetActorLocation().Y, 0.f);
	const float MinDistance = FMath::Min(Recipe->PlaceDistance, MaxDistance) * 0.6f; // pas sous les pieds
	if (Flat.Size() < MinDistance)
	{
		const FVector Ahead = FRotator(0.f, Yaw, 0.f).Vector() * MinDistance;
		Desired = FVector(GetActorLocation().X + Ahead.X, GetActorLocation().Y + Ahead.Y, Desired.Z);
	}
	GhostDesired = ASelvaBuildSite::QuantizePoint(Desired);
	GhostYaw = FMath::RoundToInt(FRotator::NormalizeAxis(Yaw + 180.f + BuildYawOffset));

	if (!Ghost || Ghost->GetRecipe() != Recipe)
	{
		DestroyGhost();
		Ghost = ASelvaBuildSite::SpawnPreview(GetWorld(), Recipe, FTransform(FRotator(0.f, GhostYaw, 0.f), GhostDesired));
	}

	TArray<const AActor*> Ignored;
	Ignored.Add(Ghost);
	const FSelvaPlacementResult Result = ASelvaBuildSite::EvaluatePlacement(GetWorld(), Recipe, GhostDesired, GhostYaw, GetActorLocation(), Ignored);
	bGhostValid = Result.bValid;
	GhostReason = Result.Reason;
	GhostLocation = Result.Location;
	if (Ghost)
	{
		Ghost->SetActorLocationAndRotation(GhostLocation, FRotator(0.f, static_cast<float>(Result.bSnapped ? Result.SnapYaw : GhostYaw), 0.f));
		Ghost->SetPreviewValid(bGhostValid);
	}
}

void ASelvaCharacter::DestroyGhost()
{
	if (Ghost)
	{
		Ghost->Destroy();
		Ghost = nullptr;
	}
	bGhostValid = false;
}

// ---------------------------------------------------------------------------------------
// RPC serveur : validation et application (l'hôte a l'autorité)
// ---------------------------------------------------------------------------------------

bool ASelvaCharacter::ServerCheckAction()
{
	// Pion valide et en jeu (pas de santé pour l'instant : « vivant » = possédé et non détruit).
	if (!IsValid(this) || IsPendingKillPending() || !GetController() || !GetPlayerState())
	{
		return false;
	}
	// Cadence : seau de 10 jetons, rempli à 10 par seconde.
	const float Now = GetWorld()->GetTimeSeconds();
	RpcTokens = FMath::Min(10.f, RpcTokens + (Now - RpcTokensTime) * 10.f);
	RpcTokensTime = Now;
	if (RpcTokens < 1.f)
	{
		Client_ActionResult(ESelvaActionResult::TooFast);
		return false;
	}
	RpcTokens -= 1.f;
	return true;
}

namespace
{
	/** Serveur : pose une bûche au sol près d'un point. */
	void SpawnLogOnGround(UWorld* World, const FVector& Point, float Yaw, const AActor* Ignore)
	{
		FVector Spot = Point;
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaDropLog), false, Ignore);
		if (World->LineTraceSingleByChannel(Hit, Point + FVector(0.f, 0.f, 150.f), Point - FVector(0.f, 0.f, 600.f), ECC_WorldStatic, Params))
		{
			Spot = Hit.ImpactPoint;
		}
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		World->SpawnActor<ASelvaLog>(ASelvaLog::StaticClass(), Spot + FVector(0.f, 0.f, 16.f), FRotator(0.f, Yaw, 0.f), SpawnParams);
	}
}

void ASelvaCharacter::Server_ChopTree_Implementation(ASelvaTree* Tree)
{
	if (!IsValid(Tree) || Tree->IsFelled() || !GetController())
	{
		return;
	}
	// Portée : distance horizontale au pied de l'arbre, avec marge pour la latence.
	const float Distance = FVector::Dist2D(GetActorLocation(), Tree->GetActorLocation());
	if (Distance > InteractRange + 150.f)
	{
		UE_LOG(LogSelva, Verbose, TEXT("Coup refusé : %s trop loin (%.0f cm)"), *Tree->GetName(), Distance);
		return;
	}
	// Endurance : un coup coûte ChopStaminaCost ; sans endurance, le coup ne porte pas.
	if (Survival && !Survival->ConsumeStamina(ChopStaminaCost))
	{
		return;
	}
	// Efficacité de l'arme tenue sur le bois (hache 1, lance 0,15, arc 0).
	const float ChopFactor = Combat ? Combat->GetChopFactor() : 1.f;
	if (ChopFactor <= 0.f)
	{
		return;
	}
	// Force : coupe plus profonde ; un arbre abattu rapporte de l'expérience.
	const USelvaSkillsComponent* ChopSkills = USelvaSkillsComponent::Get(this);
	const bool bWasFelled = Tree->IsFelled();
	Tree->ApplyChop(ChopDamage * ChopFactor * (ChopSkills ? ChopSkills->GetMeleeFactor() : 1.f), GetActorLocation());
	PlayBodyGesture(ESelvaBodyGesture::Chop);
	if (!bWasFelled && Tree->IsFelled())
	{
		USelvaSkillsComponent::GrantXp(this, 6, TEXT("arbre abattu"));
	}
	if (Combat)
	{
		Combat->ServerWear(Combat->GetEquippedId(), 1); // couper du bois use l'outil
	}
	// Couper du bois s'entend de loin (25 m) : les mutants viennent voir.
	SelvaAI::ReportNoise(this, Tree->GetActorLocation(), 1.f, TAG_SelvaNoise_Impact, 2500.f);
}

void ASelvaCharacter::Server_HitEnemy_Implementation(ASelvaEnemyCharacter* Enemy)
{
	if (!IsValid(Enemy) || Enemy->IsDead() || !GetController() || (Survival && Survival->IsDead()))
	{
		return;
	}
	// Portée et cadence revalidées par le serveur (même marge que pour les arbres).
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now - LastEnemyHitServerTime < 0.35f
		|| FVector::Dist(GetActorLocation(), Enemy->GetActorLocation()) > InteractRange + 150.f)
	{
		return;
	}
	if (Survival && !Survival->ConsumeStamina(ChopStaminaCost))
	{
		return;
	}
	LastEnemyHitServerTime = Now;
	PlayBodyGesture(ESelvaBodyGesture::Swing);
	UGameplayStatics::ApplyDamage(Enemy, EnemyHitDamage, GetController(), this, nullptr);
	SelvaAI::ReportNoise(this, Enemy->GetActorLocation(), 1.f, TAG_SelvaNoise_Impact, 1500.f);
}

void ASelvaCharacter::Server_PickupLog_Implementation(ASelvaLog* Log)
{
	ASelvaPlayerState* PS = GetPlayerState<ASelvaPlayerState>();
	if (!ServerCheckAction() || !PS)
	{
		return;
	}
	if (!IsValid(Log))
	{
		Client_ActionResult(ESelvaActionResult::Invalid);
		return;
	}
	if (FVector::Dist(GetActorLocation(), Log->GetActorLocation()) > InteractRange + 150.f)
	{
		Client_ActionResult(ESelvaActionResult::OutOfReach);
		return;
	}
	if (PS->GetLogCount() >= PS->GetResourceCapacity(ESelvaResource::Log))
	{
		Client_ActionResult(ESelvaActionResult::HandsFull);
		return;
	}
	const FVector Where = Log->GetActorLocation();
	if (Log->TryConsume())
	{
		PS->GiveResource(ESelvaResource::Log, 1);
		SelvaSound::PlayAtAll(this, TEXT("Buche.Ramasse"), Where);
		PlayBodyGesture(ESelvaBodyGesture::Gather);
	}
}

void ASelvaCharacter::Server_PickupRock_Implementation(ASelvaRock* Rock)
{
	ASelvaPlayerState* PS = GetPlayerState<ASelvaPlayerState>();
	if (!ServerCheckAction() || !PS)
	{
		return;
	}
	if (!IsValid(Rock))
	{
		Client_ActionResult(ESelvaActionResult::Invalid);
		return;
	}
	if (FVector::Dist(GetActorLocation(), Rock->GetActorLocation()) > InteractRange + 150.f)
	{
		Client_ActionResult(ESelvaActionResult::OutOfReach);
		return;
	}
	if (PS->GetRockCount() >= PS->GetResourceCapacity(ESelvaResource::Rock))
	{
		Client_ActionResult(ESelvaActionResult::HandsFull);
		return;
	}
	const FVector Where = Rock->GetActorLocation();
	const FSelvaHeldRock Look = Rock->MakeHeld();
	if (Rock->TryConsume() && PS->AddRock(Look))
	{
		Multicast_PlaySound(PickupSound, Where);
	}
}

void ASelvaCharacter::Server_DropLog_Implementation()
{
	ASelvaPlayerState* PS = GetPlayerState<ASelvaPlayerState>();
	if (!ServerCheckAction() || !PS)
	{
		return;
	}
	// Roches en main : on pose la dernière prise.
	FSelvaHeldRock HeldRock;
	if (PS->PopRock(HeldRock))
	{
		const float RockYaw = GetActorRotation().Yaw;
		ASelvaRock::SpawnRock(GetWorld(), GetActorLocation() + FRotator(0.f, RockYaw, 0.f).Vector() * 85.f, RockYaw, HeldRock, this);
		Multicast_PlaySound(BuildSound, GetActorLocation());
		return;
	}
	if (!PS->TrySpendLogs(1))
	{
		Client_ActionResult(ESelvaActionResult::NoResource);
		return;
	}
	const float Yaw = GetActorRotation().Yaw;
	SpawnLogOnGround(GetWorld(), GetActorLocation() + FRotator(0.f, Yaw, 0.f).Vector() * 90.f, Yaw + 90.f, this);
}

void ASelvaCharacter::DropLogsOnGround(int32 Count)
{
	if (!HasAuthority())
	{
		return;
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const float Angle = 360.f * Index / FMath::Max(1, Count) + 45.f;
		SpawnLogOnGround(GetWorld(), GetActorLocation() + FRotator(0.f, Angle, 0.f).Vector() * 90.f, Angle + 90.f, this);
	}
}

void ASelvaCharacter::DropAllCarriedLogs()
{
	// Déconnexion : l'inventaire tombe aussi au sol.
	if (HasAuthority() && Inventory)
	{
		Inventory->DropAll();
	}
	DropCarriedLoads();
}

void ASelvaCharacter::DropCarriedLoads()
{
	ASelvaPlayerState* PS = GetPlayerState<ASelvaPlayerState>();
	if (!HasAuthority() || !PS)
	{
		return;
	}
	FSelvaHeldRock HeldRock;
	for (int32 Index = 0; PS->PopRock(HeldRock); ++Index)
	{
		const float Angle = 120.f * Index + 200.f;
		ASelvaRock::SpawnRock(GetWorld(), GetActorLocation() + FRotator(0.f, Angle, 0.f).Vector() * 75.f, Angle, HeldRock, this);
	}
	const int32 Count = PS->GetLogCount();
	if (Count <= 0 || !PS->TrySpendLogs(Count))
	{
		return;
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const float Angle = 360.f * Index / Count;
		SpawnLogOnGround(GetWorld(), GetActorLocation() + FRotator(0.f, Angle, 0.f).Vector() * 70.f, Angle + 90.f, this);
	}
	UE_LOG(LogSelva, Log, TEXT("%s : %d bûche(s) lâchée(s) au sol"), *GetName(), Count);
}

void ASelvaCharacter::Server_PlaceStructure_Implementation(FName RecipeId, FVector_NetQuantize DesiredPoint, int16 YawDegrees)
{
	if (!ServerCheckAction())
	{
		return;
	}
	// Seules les recettes du catalogue du jeu sont acceptées.
	LoadRecipes();
	USelvaStructureRecipe* Recipe = SelvaBuild::Find(RecipeId);
	if (!Recipe || !LoadedRecipes.Contains(Recipe))
	{
		Client_ActionResult(ESelvaActionResult::Invalid);
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now - LastPlaceServerTime < MinPlaceInterval)
	{
		Client_ActionResult(ESelvaActionResult::TooFast);
		return;
	}
	if (ASelvaBuildSite::CountPlansInProgress(GetWorld()) >= MaxPlansInProgress)
	{
		Client_ActionResult(ESelvaActionResult::TooManyPlans);
		return;
	}
	// Même fonction et mêmes entrées (point arrondi au cm, degrés entiers) que l'aperçu du client ;
	// seule la distance au constructeur a une marge (latence).
	TArray<const AActor*> Ignored;
	const FSelvaPlacementResult Result = ASelvaBuildSite::EvaluatePlacement(GetWorld(), Recipe, DesiredPoint, YawDegrees, GetActorLocation(), Ignored, 150.f);
	if (!Result.bValid)
	{
		UE_LOG(LogSelva, Log, TEXT("Pose refusée par le serveur : %s"), *Result.Reason);
		Client_ActionResult(Result.Code);
		return;
	}
	if (ASelvaBuildSite* Site = ASelvaBuildSite::SpawnSite(GetWorld(), Recipe, Result.Location, Result.bSnapped ? Result.SnapYaw : YawDegrees, this))
	{
		LastPlaceServerTime = Now;
		PlayBodyGesture(ESelvaBodyGesture::Build);
		UE_LOG(LogSelva, Log, TEXT("Plan %s posé par %s (%s)"), *Recipe->GetName(), *GetNameSafe(GetPlayerState()), *Site->GetName());
	}
}

void ASelvaCharacter::Server_DepositToSite_Implementation(ASelvaBuildSite* Site)
{
	ISelvaResourceHolder* Holder = Cast<ISelvaResourceHolder>(GetPlayerState());
	if (!ServerCheckAction() || !Holder)
	{
		return;
	}
	if (!IsValid(Site) || Site->IsPreview() || Site->IsRemoved() || Site->IsComplete())
	{
		Client_ActionResult(ESelvaActionResult::Invalid);
		return;
	}
	// Portée : distance horizontale au centre du chantier, avec marge (les chantiers sont grands).
	if (FVector::Dist2D(GetActorLocation(), Site->GetActorLocation()) > InteractRange + 300.f)
	{
		Client_ActionResult(ESelvaActionResult::OutOfReach);
		return;
	}
	ESelvaResource Needed;
	if (!Site->GetNeededResource(Needed) || !Holder->TryConsumeResource(Needed, 1))
	{
		Client_ActionResult(ESelvaActionResult::NoResource);
		return;
	}
	const ESelvaActionResult Result = Site->DepositResource(Needed);
	if (Result != ESelvaActionResult::Ok)
	{
		Holder->GiveResource(Needed, 1); // non utilisée : rendue
		Client_ActionResult(Result);
	}
	else
	{
		PlayBodyGesture(ESelvaBodyGesture::Build);
		// Construire rapporte un peu d'expérience, et un bonus à la dernière pièce.
		USelvaSkillsComponent::GrantXp(this, Site->IsComplete() ? 11 : 1, Site->IsComplete() ? TEXT("construction terminée") : TEXT("construction"));
	}
}

void ASelvaCharacter::Server_CancelSite_Implementation(ASelvaBuildSite* Site)
{
	if (!ServerCheckAction())
	{
		return;
	}
	if (!IsValid(Site) || Site->IsPreview() || Site->IsRemoved())
	{
		Client_ActionResult(ESelvaActionResult::Invalid);
		return;
	}
	if (FVector::Dist2D(GetActorLocation(), Site->GetActorLocation()) > InteractRange + 300.f)
	{
		Client_ActionResult(ESelvaActionResult::OutOfReach);
		return;
	}
	const FVector Where = Site->GetActorLocation();
	// Plan en cours : annulé (ce qui a été apporté retombe) ; structure terminée : démontée (la moitié retombe, et son contenu).
	if ((Site->IsComplete() ? Site->Dismantle() : Site->CancelAndRefund()) == ESelvaActionResult::Ok)
	{
		SelvaSound::PlayAtAll(this, TEXT("Constr.Annule"), Where);
	}
}

void ASelvaCharacter::Server_SwingSound_Implementation(bool bHeavy)
{
	// Cadence bornée : pas plus d'un souffle tous les 0,25 s par joueur.
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now - LastSwingSoundServerTime < 0.25f)
	{
		return;
	}
	LastSwingSoundServerTime = Now;
	SelvaSound::PlayAtAll(this, bHeavy ? FName(TEXT("Melee.SwingLourd")) : FName(TEXT("Melee.Swing")), GetActorLocation() + GetActorForwardVector() * 60.f, this);
}

void ASelvaCharacter::Multicast_PlaySound_Implementation(USoundBase* Sound, FVector_NetQuantize Location)
{
	if (Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Sound, Location);
	}
}

// ---------------------------------------------------------------------------------------
// Entrées par défaut (sans asset)
// ---------------------------------------------------------------------------------------

void ASelvaCharacter::EnsureDefaultInput()
{
	auto MakeAction = [this](const TCHAR* Name, EInputActionValueType Type)
	{
		UInputAction* Action = NewObject<UInputAction>(this, Name);
		Action->ValueType = Type;
		return Action;
	};

	if (!MoveAction)
	{
		MoveAction = MakeAction(TEXT("IA_Move_Default"), EInputActionValueType::Axis2D);
	}
	if (!LookAction)
	{
		LookAction = MakeAction(TEXT("IA_Look_Default"), EInputActionValueType::Axis2D);
	}
	if (!JumpAction)
	{
		JumpAction = MakeAction(TEXT("IA_Jump_Default"), EInputActionValueType::Boolean);
	}
	if (!PrimaryActionInput)
	{
		PrimaryActionInput = MakeAction(TEXT("IA_Primary_Default"), EInputActionValueType::Boolean);
	}
	if (!InteractAction)
	{
		InteractAction = MakeAction(TEXT("IA_Interact_Default"), EInputActionValueType::Boolean);
	}
	if (!BuildAction)
	{
		BuildAction = MakeAction(TEXT("IA_Build_Default"), EInputActionValueType::Boolean);
	}
	if (!ExitBuildAction)
	{
		ExitBuildAction = MakeAction(TEXT("IA_ExitBuild_Default"), EInputActionValueType::Boolean);
	}
	if (!RotateBuildAction)
	{
		RotateBuildAction = MakeAction(TEXT("IA_RotateBuild_Default"), EInputActionValueType::Axis1D);
	}
	if (!NextRecipeAction)
	{
		NextRecipeAction = MakeAction(TEXT("IA_NextRecipe_Default"), EInputActionValueType::Boolean);
	}
	if (!CancelSiteAction)
	{
		CancelSiteAction = MakeAction(TEXT("IA_CancelSite_Default"), EInputActionValueType::Boolean);
	}
	if (!DropLogAction)
	{
		DropLogAction = MakeAction(TEXT("IA_DropLog_Default"), EInputActionValueType::Boolean);
	}
	if (!CrouchAction)
	{
		CrouchAction = MakeAction(TEXT("IA_Crouch_Default"), EInputActionValueType::Boolean);
	}
	if (!SprintAction)
	{
		SprintAction = MakeAction(TEXT("IA_Sprint_Default"), EInputActionValueType::Boolean);
	}
	if (!UseItemAction)
	{
		UseItemAction = MakeAction(TEXT("IA_UseItem_Default"), EInputActionValueType::Boolean);
	}
	if (!DodgeAction)
	{
		DodgeAction = MakeAction(TEXT("IA_Dodge_Default"), EInputActionValueType::Boolean);
	}
	if (!DropItemAction)
	{
		DropItemAction = MakeAction(TEXT("IA_DropItem_Default"), EInputActionValueType::Boolean);
	}
	if (!NextItemAction)
	{
		NextItemAction = MakeAction(TEXT("IA_NextItem_Default"), EInputActionValueType::Boolean);
	}
	if (!InspectAction)
	{
		InspectAction = MakeAction(TEXT("IA_Inspect_Default"), EInputActionValueType::Boolean);
	}
	if (!CraftAction)
	{
		CraftAction = MakeAction(TEXT("IA_Craft_Default"), EInputActionValueType::Boolean);
	}

	if (DefaultMappingContext)
	{
		return;
	}

	UInputMappingContext* IMC = NewObject<UInputMappingContext>(this, TEXT("IMC_Default"));

	// Une touche simple donne une valeur sur X ; les modificateurs la redirigent vers le bon axe.
	auto Map = [IMC](const UInputAction* Action, const FKey& Key, bool bSwizzleToY, bool bNegate)
	{
		FEnhancedActionKeyMapping& Mapping = IMC->MapKey(Action, Key);
		if (bSwizzleToY)
		{
			Mapping.Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(IMC)); // YXZ par défaut : X -> Y
		}
		if (bNegate)
		{
			Mapping.Modifiers.Add(NewObject<UInputModifierNegate>(IMC));
		}
	};

	// Déplacement clavier : Z/W = avant, S = arrière, Q/A = gauche, D = droite.
	// (Les touches sont physiques : W et A correspondent à Z et Q sur un clavier AZERTY.)
	Map(MoveAction, EKeys::W, /*SwizzleToY*/ true, /*Negate*/ false);
	Map(MoveAction, EKeys::S, true, true);
	Map(MoveAction, EKeys::A, false, true);
	Map(MoveAction, EKeys::D, false, false);
	IMC->MapKey(MoveAction, EKeys::Gamepad_Left2D);

	// Regard : souris et stick droit. Y inversé pour que « souris vers le haut » regarde en haut.
	{
		FEnhancedActionKeyMapping& Mouse = IMC->MapKey(LookAction, EKeys::Mouse2D);
		UInputModifierNegate* NegateY = NewObject<UInputModifierNegate>(IMC);
		NegateY->bX = false;
		NegateY->bY = true;
		NegateY->bZ = false;
		Mouse.Modifiers.Add(NegateY);

		FEnhancedActionKeyMapping& Stick = IMC->MapKey(LookAction, EKeys::Gamepad_Right2D);
		UInputModifierNegate* StickNegateY = NewObject<UInputModifierNegate>(IMC);
		StickNegateY->bX = false;
		StickNegateY->bY = true;
		StickNegateY->bZ = false;
		Stick.Modifiers.Add(StickNegateY);
	}

	IMC->MapKey(JumpAction, EKeys::SpaceBar);
	IMC->MapKey(JumpAction, EKeys::Gamepad_FaceButton_Bottom);

	// Actions du prototype S0.
	IMC->MapKey(PrimaryActionInput, EKeys::LeftMouseButton);
	IMC->MapKey(PrimaryActionInput, EKeys::Gamepad_RightTrigger);
	IMC->MapKey(InteractAction, EKeys::E);
	IMC->MapKey(InteractAction, EKeys::Gamepad_FaceButton_Left);
	IMC->MapKey(BuildAction, EKeys::B);
	IMC->MapKey(BuildAction, EKeys::Gamepad_FaceButton_Top);

	// Construction (S1).
	IMC->MapKey(ExitBuildAction, EKeys::RightMouseButton);
	IMC->MapKey(ExitBuildAction, EKeys::Gamepad_FaceButton_Right);
	IMC->MapKey(RotateBuildAction, EKeys::MouseWheelAxis); // 1 cran = RotationStep de la recette
	{
		FEnhancedActionKeyMapping& R = IMC->MapKey(RotateBuildAction, EKeys::R);
		UInputModifierScalar* ThreeSteps = NewObject<UInputModifierScalar>(IMC);
		ThreeSteps->Scalar = FVector(3.0);
		R.Modifiers.Add(ThreeSteps); // R = 3 crans (45° pour l'abri)
	}
	IMC->MapKey(RotateBuildAction, EKeys::Gamepad_RightShoulder);
	IMC->MapKey(RotateBuildAction, EKeys::Gamepad_LeftShoulder).Modifiers.Add(NewObject<UInputModifierNegate>(IMC));
	IMC->MapKey(NextRecipeAction, EKeys::F);
	IMC->MapKey(NextRecipeAction, EKeys::Gamepad_DPad_Right);
	IMC->MapKey(CancelSiteAction, EKeys::C);
	IMC->MapKey(CancelSiteAction, EKeys::Gamepad_RightThumbstick);
	IMC->MapKey(DropLogAction, EKeys::G);
	IMC->MapKey(DropLogAction, EKeys::Gamepad_DPad_Down);
	IMC->MapKey(CrouchAction, EKeys::LeftControl);
	IMC->MapKey(SprintAction, EKeys::LeftShift);
	IMC->MapKey(SprintAction, EKeys::Gamepad_LeftThumbstick);
	IMC->MapKey(UseItemAction, EKeys::Q);
	IMC->MapKey(UseItemAction, EKeys::Gamepad_FaceButton_Left);
	IMC->MapKey(DropItemAction, EKeys::X);
	IMC->MapKey(DodgeAction, EKeys::LeftAlt);
	IMC->MapKey(NextItemAction, EKeys::Tab);
	IMC->MapKey(NextItemAction, EKeys::Gamepad_DPad_Up);
	IMC->MapKey(InspectAction, EKeys::I);
	IMC->MapKey(CraftAction, EKeys::V);
	IMC->MapKey(CraftAction, EKeys::Gamepad_Special_Left);

	DefaultMappingContext = IMC;
}

// ---------------------------------------------------------------------------------------
// Structures terminées, lancer de bûche (serveur)
// ---------------------------------------------------------------------------------------

void ASelvaCharacter::Server_UseStructure_Implementation(ASelvaBuildSite* Site)
{
	ASelvaPlayerState* PS = GetPlayerState<ASelvaPlayerState>();
	if (!ServerCheckAction() || !PS)
	{
		return;
	}
	if (!IsValid(Site) || Site->IsPreview() || Site->IsRemoved() || !Site->IsComplete() || !Site->GetRecipe())
	{
		Client_ActionResult(ESelvaActionResult::Invalid);
		return;
	}
	if (FVector::Dist2D(GetActorLocation(), Site->GetActorLocation()) > InteractRange + 300.f)
	{
		Client_ActionResult(ESelvaActionResult::OutOfReach);
		return;
	}
	const FVector Where = Site->GetActorLocation() + FVector(0.f, 0.f, 60.f);
	switch (Site->GetActiveFunction())
	{
	case ESelvaStructureFunction::Storage:
	{
		// Ranger si on porte la ressource et qu'il reste de la place ; sinon reprendre si on peut porter.
		const ESelvaResource Res = Site->GetRecipe()->StorageResource;
		const int32 Have = PS->GetResourceCount(Res);
		// Bûches une à une (portées à bras) ; bâtons et pierres par cinq.
		const int32 Batch = Res == ESelvaResource::Log ? 1 : 5;
		if (Have > 0 && Site->GetStoredUnits() < Site->GetStorageCapacity())
		{
			for (int32 Unit = 0; Unit < Batch && PS->GetResourceCount(Res) > 0 && Site->GetStoredUnits() < Site->GetStorageCapacity(); ++Unit)
			{
				if (!PS->TryConsumeResource(Res, 1))
				{
					break;
				}
				const ESelvaActionResult Result = Site->StoreUnit();
				if (Result != ESelvaActionResult::Ok)
				{
					PS->GiveResource(Res, 1);
					break;
				}
			}
			SelvaSound::PlayAtAll(this, TEXT("Buche.Pose"), Where);
		}
		else if (Site->GetStoredUnits() > 0 && Have < PS->GetResourceCapacity(Res))
		{
			for (int32 Unit = 0; Unit < Batch && Site->GetStoredUnits() > 0 && PS->GetResourceCount(Res) < PS->GetResourceCapacity(Res); ++Unit)
			{
				if (Site->TakeUnit() != ESelvaActionResult::Ok)
				{
					break;
				}
				PS->GiveResource(Res, 1);
			}
			SelvaSound::PlayAtAll(this, TEXT("Buche.Ramasse"), Where);
		}
		else
		{
			Client_ActionResult(Have > 0 ? ESelvaActionResult::StorageFull : ESelvaActionResult::StorageEmpty);
		}
		break;
	}
	case ESelvaStructureFunction::Door:
		if (Site->ToggleDoor() == ESelvaActionResult::Ok)
		{
			SelvaSound::PlayAtAll(this, TEXT("Impact.Bois"), Where, nullptr, 0.5f);
		}
		break;
	case ESelvaStructureFunction::Bed:
	{
		const float Now = GetWorld()->GetTimeSeconds();
		if (Now - PS->LastRestServerTime < RestInterval)
		{
			Client_ActionResult(ESelvaActionResult::NotReady);
			return;
		}
		PS->LastRestServerTime = Now;
		PS->RestPoint = Site->GetActorLocation() + FVector(0.f, 0.f, 100.f);
		PS->bHasRestPoint = true;
		if (Survival)
		{
			Survival->RestoreStamina(RestStamina);
			Survival->Sleep(); // dormir remplit le sommeil
		}
		UE_LOG(LogSelva, Log, TEXT("%s se repose sur %s"), *GetNameSafe(PS), *Site->GetName());
		Client_ActionResult(ESelvaActionResult::Rested);
		if (USelvaSaveSubsystem* SaveSystem = USelvaSaveSubsystem::Get(this))
		{
			SaveSystem->OnPlayerRested(GetController()); // dormir à l'abri sauvegarde la partie
		}
		break;
	}
	default:
		Client_ActionResult(ESelvaActionResult::Invalid);
		break;
	}
}

void ASelvaCharacter::Server_UseStructureEx_Implementation(ASelvaBuildSite* Site, FName ItemId, bool bAlt)
{
	if (!ServerCheckAction())
	{
		return;
	}
	if (!IsValid(Site) || Site->IsPreview() || Site->IsRemoved() || !Site->IsComplete() || !Site->GetState())
	{
		Client_ActionResult(ESelvaActionResult::Invalid);
		return;
	}
	if (FVector::Dist2D(GetActorLocation(), Site->GetActorLocation()) > InteractRange + 300.f)
	{
		Client_ActionResult(ESelvaActionResult::OutOfReach);
		return;
	}
	const ESelvaActionResult Result = Site->GetState()->ServerUse(this, ItemId, bAlt);
	if (Result == ESelvaActionResult::Ok)
	{
		SelvaSound::PlayAtAll(this, TEXT("Objet.Ramasse"), Site->GetActorLocation() + FVector(0.f, 0.f, 60.f));
	}
	else
	{
		Client_ActionResult(Result);
	}
}

void ASelvaCharacter::Server_RepairStructure_Implementation(ASelvaBuildSite* Site)
{
	if (!ServerCheckAction())
	{
		return;
	}
	if (!IsValid(Site) || Site->IsPreview() || Site->IsRemoved() || !Site->IsComplete() || !Site->GetState())
	{
		Client_ActionResult(ESelvaActionResult::Invalid);
		return;
	}
	if (FVector::Dist2D(GetActorLocation(), Site->GetActorLocation()) > InteractRange + 300.f)
	{
		Client_ActionResult(ESelvaActionResult::OutOfReach);
		return;
	}
	const ESelvaActionResult Result = Site->GetState()->Repair(Cast<ISelvaResourceHolder>(GetPlayerState()));
	if (Result == ESelvaActionResult::Repaired)
	{
		SelvaSound::PlayAtAll(this, TEXT("Constr.Piece"), Site->GetActorLocation() + FVector(0.f, 0.f, 60.f));
		USelvaSkillsComponent::GrantXp(this, 1, TEXT("réparation"));
	}
	Client_ActionResult(Result);
}

void ASelvaCharacter::Server_ThrowLog_Implementation(FVector_NetQuantizeNormal Direction)
{
	ASelvaPlayerState* PS = GetPlayerState<ASelvaPlayerState>();
	if (!ServerCheckAction() || !PS)
	{
		return;
	}
	FVector Dir = FVector(Direction).GetSafeNormal();
	if (Dir.IsNearlyZero())
	{
		Dir = GetActorForwardVector();
	}
	FSelvaHeldRock HeldRock;
	const bool bRock = PS->PopRock(HeldRock);
	if (!bRock && !PS->TrySpendLogs(1))
	{
		Client_ActionResult(ESelvaActionResult::NoResource);
		return;
	}
	// Point de chute : le long du regard (un regard vers le haut porte plus loin, vers le bas plus près),
	// arrêté par le premier obstacle, au moins 1,5 m devant soi.
	const FVector Start = GetPawnViewLocation();
	const float Lift = FMath::Clamp(Dir.Z, -0.6f, 0.7f);
	const FVector Flat = FVector(Dir.X, Dir.Y, 0.f).GetSafeNormal(UE_SMALL_NUMBER, GetActorForwardVector());
	const float MaxRange = bRock ? ThrowRange * RockThrowRangeFactor : ThrowRange;
	const float Range = FMath::Clamp(MaxRange * (0.75f + 0.5f * Lift), 150.f, MaxRange);
	FVector Landing = Start + Flat * Range;
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaThrowLog), false, this);
	if (GetWorld()->LineTraceSingleByChannel(Hit, Start, Landing, ECC_Visibility, Params))
	{
		Landing = Hit.ImpactPoint - Flat * 40.f;
	}
	if (FVector::Dist2D(Landing, GetActorLocation()) < 150.f)
	{
		Landing = GetActorLocation() + Flat * 150.f;
	}
	const float Yaw = Flat.Rotation().Yaw;
	if (bRock)
	{
		ASelvaRock::SpawnRock(GetWorld(), Landing, Yaw + FMath::FRandRange(-40.f, 40.f), HeldRock, this);
		// Une roche qui tombe s'entend (moins loin qu'un arbre qu'on abat).
		SelvaAI::ReportNoise(this, Landing, 0.6f, TAG_SelvaNoise_Impact, 1500.f);
	}
	else
	{
		SpawnLogOnGround(GetWorld(), Landing, Yaw + 90.f + FMath::FRandRange(-25.f, 25.f), this);
	}
	SelvaSound::PlayAtAll(this, TEXT("Buche.Pose"), Landing);
	UE_LOG(LogSelva, Log, TEXT("%s lance une %s à %.0f cm"), *GetNameSafe(PS), bRock ? TEXT("roche") : TEXT("bûche"), FVector::Dist2D(Landing, GetActorLocation()));
}

// ---------------------------------------------------------------------------------------
// Livre de construction (joueur local)
// ---------------------------------------------------------------------------------------

void ASelvaCharacter::OpenBook()
{
	LoadRecipes();
	bBookOpen = true;
	bBuildMode = false;
	DestroyGhost();
	// Ouvre sur l'onglet de la dernière structure choisie.
	if (const USelvaStructureRecipe* Recipe = GetSelectedRecipe())
	{
		TArray<USelvaStructureRecipe*> InCategory;
		SelvaBuild::GetCategory(Recipe->Category, InCategory);
		BookCategory = static_cast<int32>(Recipe->Category);
		BookIndex = FMath::Max(0, InCategory.IndexOfByKey(Recipe));
	}
	if (APlayerController* PC = Cast<APlayerController>(Controller); PC && PC->IsLocalController())
	{
		PC->SetShowMouseCursor(true);
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::LockAlways);
		PC->SetInputMode(Mode);
		int32 SizeX = 0, SizeY = 0;
		PC->GetViewportSize(SizeX, SizeY);
		PC->SetMouseLocation(SizeX / 2, SizeY / 2);
	}
	LastBookMouse = FVector2D(-1.f, -1.f);
}

void ASelvaCharacter::CloseBook()
{
	bBookOpen = false;
	if (APlayerController* PC = Cast<APlayerController>(Controller); PC && PC->IsLocalController())
	{
		PC->SetShowMouseCursor(false);
		PC->SetInputMode(FInputModeGameOnly());
	}
}

void ASelvaCharacter::BookMove(int32 Delta)
{
	TArray<USelvaStructureRecipe*> InCategory;
	SelvaBuild::GetCategory(static_cast<ESelvaBuildCategory>(BookCategory), InCategory);
	if (InCategory.Num() > 0)
	{
		BookIndex = ((BookIndex + Delta) % InCategory.Num() + InCategory.Num()) % InCategory.Num();
	}
}

void ASelvaCharacter::BookNextCategory()
{
	// Onglet suivant non vide.
	for (int32 Step = 1; Step <= SelvaBuild::NumCategories; ++Step)
	{
		const int32 Candidate = (BookCategory + Step) % SelvaBuild::NumCategories;
		TArray<USelvaStructureRecipe*> InCategory;
		SelvaBuild::GetCategory(static_cast<ESelvaBuildCategory>(Candidate), InCategory);
		if (InCategory.Num() > 0)
		{
			BookCategory = Candidate;
			BookIndex = 0;
			return;
		}
	}
}

void ASelvaCharacter::BookChoose()
{
	TArray<USelvaStructureRecipe*> InCategory;
	SelvaBuild::GetCategory(static_cast<ESelvaBuildCategory>(BookCategory), InCategory);
	if (!InCategory.IsValidIndex(BookIndex))
	{
		return;
	}
	SetSelectedRecipe(InCategory[BookIndex]);
	CloseBook();
	BuildYawOffset = 0.f;
	bBuildMode = true;
}

void ASelvaCharacter::SetSelectedRecipe(const USelvaStructureRecipe* Recipe)
{
	LoadRecipes();
	const int32 Index = LoadedRecipes.IndexOfByKey(Recipe);
	if (Index != INDEX_NONE)
	{
		SelectedRecipe = Index;
	}
	DestroyGhost();
}

void ASelvaCharacter::BookClick()
{
	APlayerController* PC = Cast<APlayerController>(Controller);
	const ASelvaHUD* HUD = PC ? PC->GetHUD<ASelvaHUD>() : nullptr;
	float MouseX = 0.f, MouseY = 0.f;
	if (!HUD || !PC->GetMousePosition(MouseX, MouseY))
	{
		return;
	}
	int32 Tab = INDEX_NONE, Row = INDEX_NONE;
	HUD->HitTestBook(FVector2D(MouseX, MouseY), Tab, Row);
	if (Tab != INDEX_NONE)
	{
		BookCategory = Tab;
		BookIndex = 0;
	}
	else if (Row != INDEX_NONE)
	{
		BookIndex = Row;
		BookChoose();
	}
}

void ASelvaCharacter::UpdateBookHover()
{
	APlayerController* PC = Cast<APlayerController>(Controller);
	const ASelvaHUD* HUD = PC ? PC->GetHUD<ASelvaHUD>() : nullptr;
	float MouseX = 0.f, MouseY = 0.f;
	if (!HUD || !PC->GetMousePosition(MouseX, MouseY))
	{
		return;
	}
	// Seulement quand la souris bouge : la molette reste maîtresse sinon.
	const FVector2D Mouse(MouseX, MouseY);
	if (Mouse.Equals(LastBookMouse, 0.5f))
	{
		return;
	}
	LastBookMouse = Mouse;
	int32 Tab = INDEX_NONE, Row = INDEX_NONE;
	HUD->HitTestBook(Mouse, Tab, Row);
	if (Row != INDEX_NONE)
	{
		BookIndex = Row;
	}
}

void ASelvaCharacter::ApplyQualityLevelsSafe(UWorld* World, const Scalability::FQualityLevels& Levels)
{
	// Plantage GPU (DEVICE_HUNG, défaut de page dans le tri des grappes Nanite des ombres virtuelles) quelques images
	// après un saut direct de Bas ou Moyen vers Épique, avec beaucoup de feuillage masqué (Rain Forest Pack).
	// En passant d'abord par Élevé, puis Épique une seconde plus tard, aucun plantage. À utiliser pour tout
	// changement de qualité (commande scal, menu de qualité graphique).
	const Scalability::FQualityLevels Current = Scalability::GetQualityLevels();
	const bool bJump = Levels.ShadowQuality >= 3 && Current.ShadowQuality <= 1;
	if (!bJump || !World)
	{
		Scalability::SetQualityLevels(Levels);
		return;
	}
	Scalability::FQualityLevels Step = Levels;
	Step.SetFromSingleQualityLevel(2);
	Scalability::SetQualityLevels(Step);
	static FTimerHandle Suite;
	World->GetTimerManager().SetTimer(Suite, FTimerDelegate::CreateLambda([Levels]()
	{
		Scalability::SetQualityLevels(Levels);
	}), 1.0f, false);
}

static TAutoConsoleVariable<int32> CVarSelvaCorpsElio(
	TEXT("Selva.Corps.Elio"), 1,
	TEXT("1 = joueur et compagnons vus avec le corps d'Elio (MetaHuman), 0 = Survival Character d'origine. Pris en compte à l'apparition."));

void ASelvaCharacter::SetupElioBody()
{
	USkeletalMeshComponent* Source = GetMesh();
	if (CVarSelvaCorpsElio.GetValueOnGameThread() == 0 || ElioBody || !Source || !Source->GetSkeletalMeshAsset() || IsRunningDedicatedServer())
	{
		return;
	}
	UClass* ElioClass = LoadClass<AActor>(nullptr, TEXT("/Game/Personnages/MetaHumans/Assembles/Elio/BP_Elio.BP_Elio_C"));
	UIKRetargeter* Retargeter = LoadObject<UIKRetargeter>(nullptr, TEXT("/Game/Personnages/MetaHumans/Assembles/Elio/Anims/_Reglages/RTG_Survie_vers_Elio.RTG_Survie_vers_Elio"));
	if (!ElioClass || !Retargeter)
	{
		UE_LOG(LogSelva, Warning, TEXT("[Elio] BP_Elio ou RTG_Survie_vers_Elio absent : le Survival Character reste affiché"));
		return;
	}
	ElioBody = NewObject<UChildActorComponent>(this, TEXT("ElioBody"));
	ElioBody->SetChildActorClass(ElioClass);
	ElioBody->SetupAttachment(Source);
	ElioBody->RegisterComponent();
	AActor* Elio = ElioBody->GetChildActor();
	USkeletalMeshComponent* ElioMesh = nullptr;
	if (Elio)
	{
		Elio->SetOwner(this); // « pas vu par son propriétaire » remonte la chaîne des propriétaires
		TArray<UPrimitiveComponent*> Parts;
		Elio->GetComponents(Parts);
		for (UPrimitiveComponent* Part : Parts)
		{
			Part->SetOwnerNoSee(true); // comme le corps d'origine : pas de corps vu de ses propres yeux
			Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			if (Part->GetName() == TEXT("Body"))
			{
				ElioMesh = Cast<USkeletalMeshComponent>(Part);
			}
		}
	}
	if (!ElioMesh)
	{
		UE_LOG(LogSelva, Warning, TEXT("[Elio] composant Body introuvable dans BP_Elio"));
		ElioBody->DestroyComponent();
		ElioBody = nullptr;
		return;
	}
	ElioMesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
	ElioMesh->SetAnimInstanceClass(USelvaElioAnimInstance::StaticClass());
	if (USelvaElioAnimInstance* Anim = Cast<USelvaElioAnimInstance>(ElioMesh->GetAnimInstance()))
	{
		Anim->Configure(Source, Retargeter);
	}
	ElioMesh->AddTickPrerequisiteComponent(Source);
	ElioBodyMesh = ElioMesh;
	ElioMesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
	// Le corps d'origine reste animé (il porte les objets tenus et sert de source), mais invisible.
	Source->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Source->SetVisibility(false, false);
	// La tête (visage, yeux, cheveux, barbe) passe à travers « pas vu par son propriétaire » (mèches et yeux
	// rendus à part) : pour le joueur qui l'incarne, elle est cachée tant qu'il le contrôle.
	TWeakObjectPtr<ASelvaCharacter> WeakThis(this);
	TWeakObjectPtr<AActor> WeakElio(Elio);
	auto HideOwnHead = [WeakThis, WeakElio]()
	{
		if (!WeakThis.IsValid() || !WeakElio.IsValid()) { return; }
		const bool bOwn = WeakThis->IsLocallyControlled() && WeakThis->IsPlayerControlled();
		TArray<UPrimitiveComponent*> Parts;
		WeakElio->GetComponents(Parts);
		for (UPrimitiveComponent* Part : Parts)
		{
			Part->SetOwnerNoSee(true);
			if (Part->GetName() != TEXT("Body") && !Part->GetName().StartsWith(TEXT("Tenue")) && Part->GetName() != TEXT("Gants") && Part->bHiddenInGame != bOwn)
			{
				Part->SetHiddenInGame(bOwn);
			}
		}
	};
	HideOwnHead();
	FTimerHandle Handle;
	GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, HideOwnHead), 1.f, true);
	UE_LOG(LogSelva, Log, TEXT("[Elio] corps d'Elio en place sur %s"), *GetName());
}

void ASelvaCharacter::MoveHeldItemsToElio()
{
	// Objets tenus (hache, armes, GPS) : posés dans les mains du corps d'origine, ils passent dans celles
	// d'Elio, dont les bras n'ont pas tout à fait la même longueur (mêmes noms d'os, même orientation).
	if (!ElioBody || !ElioBodyMesh.IsValid())
	{
		return;
	}
	USkeletalMeshComponent* Source = GetMesh();
	const TArray<TObjectPtr<USceneComponent>> Attached = Source->GetAttachChildren();
	for (USceneComponent* Child : Attached)
	{
		if (Child && Child != ElioBody && Child->GetAttachSocketName() != NAME_None && ElioBodyMesh->DoesSocketExist(Child->GetAttachSocketName()))
		{
			Child->AttachToComponent(ElioBodyMesh.Get(), FAttachmentTransformRules::KeepRelativeTransform, Child->GetAttachSocketName());
		}
	}
}
