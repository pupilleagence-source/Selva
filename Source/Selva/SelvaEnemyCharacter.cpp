// Selva - personnage ennemi de base, répliqué.

#include "SelvaEnemyCharacter.h"
#include "SelvaSkillsComponent.h"

#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/BlendSpace.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Perception/AISense_Damage.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaEnemyAIController.h"
#include "SelvaEnemyArchetype.h"
#include "SelvaEnemyDirector.h"
#include "SelvaForestMemory.h"
#include "SelvaFireDamageType.h"
#include "SelvaHealthComponent.h"
#include "SelvaPoiseComponent.h"
#include "SelvaLightSubsystem.h"
#include "SelvaSporeCloud.h"
#include "SelvaShapes.h"
#include "UObject/ConstructorHelpers.h"

ASelvaEnemyCharacter::ASelvaEnemyCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetReplicateMovement(true);
	// Mouvement fluide chez les clients : 30 envois/s quand ça bouge, 10 au repos (lissage CMC entre deux).
	SetNetUpdateFrequency(30.f);
	SetMinNetUpdateFrequency(10.f);

	AIControllerClass = ASelvaEnemyAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	bUseControllerRotationYaw = false;

	UCapsuleComponent* Capsule = GetCapsuleComponent();
	Capsule->InitCapsuleSize(34.f, 90.f);
	// La visée des joueurs (canal Visibility) doit toucher l'ennemi pour le frapper.
	Capsule->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);

	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->bOrientRotationToMovement = true;
	Move->RotationRate = FRotator(0.f, 300.f, 0.f);
	Move->MaxWalkSpeed = 140.f;
	Move->bUseRVOAvoidance = true;
	Move->AvoidanceConsiderationRadius = 350.f;
	Move->NavAgentProps.bCanCrouch = false;
	Move->GetNavAgentPropertiesRef().AgentRadius = 34.f;

	Health = CreateDefaultSubobject<USelvaHealthComponent>(TEXT("Health"));
	// Équilibre : un coup chargé ou des coups répétés le font vaciller (voir USelvaPoiseComponent).
	CreateDefaultSubobject<USelvaPoiseComponent>(TEXT("Poise"))->MaxPoise = 40.f;

	// Mannequin d'Epic livré avec le moteur (plugin MoverExamples), comme le joueur.
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> Manny(TEXT("/MoverExamples/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
	static ConstructorHelpers::FObjectFinder<UBlendSpace> WalkRun(TEXT("/MoverExamples/Characters/Mannequins/Animations/Manny/BS_MM_WalkRun.BS_MM_WalkRun"));
	static ConstructorHelpers::FObjectFinder<UAnimSequenceBase> Attack(TEXT("/MoverExamples/Characters/Mannequins/Animations/Manny/MM_Dash_Forward.MM_Dash_Forward"));
	static ConstructorHelpers::FObjectFinder<UAnimSequenceBase> Death(TEXT("/MoverExamples/Characters/Mannequins/Animations/Manny/MM_Death_Front_03_ExtractedRM.MM_Death_Front_03_ExtractedRM"));
	LocomotionBlendSpace = WalkRun.Object;
	AttackAnim = Attack.Object;
	DeathAnim = Death.Object;

	USkeletalMeshComponent* Body = GetMesh();
	if (Manny.Succeeded())
	{
		Body->SetSkeletalMesh(Manny.Object);
	}
	Body->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -90.f), FRotator(0.f, -90.f, 0.f));
	Body->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// Lampe frontale : attachée au corps (pas à l'os de la tête) pour rester stable ; elle suit
	// la rotation de l'ennemi, qui se tourne lentement vers sa cible.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(SelvaShapes::SpherePath);
	HeadLampHousing = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HeadLampHousing"));
	HeadLampHousing->SetupAttachment(GetCapsuleComponent());
	HeadLampHousing->SetStaticMesh(Sphere.Object);
	HeadLampHousing->SetRelativeLocation(FVector(14.f, 0.f, 76.f));
	HeadLampHousing->SetRelativeScale3D(FVector(0.06f, 0.07f, 0.05f));
	HeadLampHousing->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HeadLampHousing->SetCastShadow(false);

	HeadLamp = CreateDefaultSubobject<USpotLightComponent>(TEXT("HeadLamp"));
	HeadLamp->SetupAttachment(GetCapsuleComponent());
	HeadLamp->SetRelativeLocationAndRotation(FVector(18.f, 0.f, 76.f), FRotator(-12.f, 0.f, 0.f));
	HeadLamp->SetIntensityUnits(ELightUnits::Lumens);
	HeadLamp->SetIntensity(90.f); // voir USelvaEnemyArchetype::HeadLampIntensity
	HeadLamp->SetVolumetricScatteringIntensity(HeadLampScattering); // sinon le faisceau blanchit tout le brouillard
	HeadLamp->SetLightColor(FLinearColor(1.f, 0.93f, 0.78f));
	HeadLamp->SetInnerConeAngle(10.f);
	HeadLamp->SetOuterConeAngle(24.f);
	HeadLamp->SetAttenuationRadius(1800.f);
	HeadLamp->SetCastShadows(false); // budget : 6 à 8 ennemis actifs, aucune ombre de lampe
}

void ASelvaEnemyCharacter::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	Health->OnDeath.AddDynamic(this, &ASelvaEnemyCharacter::HandleDeath);
	Health->OnDamaged.AddDynamic(this, &ASelvaEnemyCharacter::HandleDamaged);
}

void ASelvaEnemyCharacter::BeginPlay()
{
	Super::BeginPlay();
	HomeLocation = GetActorLocation();
	ApplyArchetype();
	if (HasAuthority() && !StateTag.IsValid())
	{
		SetStateTag(TAG_SelvaAI_State_Wander);
	}
}

void ASelvaEnemyCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaEnemyCharacter, ArchetypeAsset);
	DOREPLIFETIME(ASelvaEnemyCharacter, ArchetypeId);
	DOREPLIFETIME(ASelvaEnemyCharacter, StateTag);
	DOREPLIFETIME(ASelvaEnemyCharacter, AttackSerial);
	DOREPLIFETIME(ASelvaEnemyCharacter, ArmsLeft);
	DOREPLIFETIME(ASelvaEnemyCharacter, bFungusBurnt);
}

USelvaEnemyArchetype* ASelvaEnemyCharacter::GetArchetype() const
{
	if (ArchetypeAsset)
	{
		return ArchetypeAsset.Get();
	}
	USelvaEnemyArchetype* BuiltIn = USelvaEnemyArchetype::GetBuiltIn(ArchetypeId);
	return BuiltIn ? BuiltIn : USelvaEnemyArchetype::GetDefaultGreffe();
}

bool ASelvaEnemyCharacter::IsGazeSensitive() const
{
	return GetArchetype()->Behavior == ESelvaEnemyBehavior::Smiler || GetArchetype()->bMimic;
}

void ASelvaEnemyCharacter::SetArchetype(USelvaEnemyArchetype* InArchetype)
{
	if (!HasAuthority())
	{
		return;
	}
	// Un asset est répliqué tel quel ; une fiche en code l'est par son nom.
	ArchetypeAsset = (InArchetype && InArchetype->IsAsset()) ? InArchetype : nullptr;
	ArchetypeId = (InArchetype && !InArchetype->IsAsset()) ? InArchetype->BuiltInId : NAME_None;
	if (HasActorBegunPlay())
	{
		bVisualsBuilt = false;
		ApplyArchetype();
	}
}

bool ASelvaEnemyCharacter::IsDead() const
{
	return Health && Health->IsDead();
}

bool ASelvaEnemyCharacter::IsImpressive() const
{
	return GetArchetype()->bImpressive;
}

void ASelvaEnemyCharacter::OnRep_Archetype()
{
	if (HasActorBegunPlay())
	{
		bVisualsBuilt = false;
		ApplyArchetype();
	}
}

void ASelvaEnemyCharacter::ApplyArchetype()
{
	const USelvaEnemyArchetype* A = GetArchetype();
	if (HasAuthority())
	{
		Health->InitHealth(A->MaxHealth);
		Health->DamageZones = A->DamageZones;
		ArmsLeft = uint8(FMath::Clamp(A->ArmCount, 0, 255));
		bFungusBurnt = false;
	}
	GetCharacterMovement()->MaxWalkSpeed = A->WalkSpeed;
	GetCharacterMovement()->MaxAcceleration = A->MaxAcceleration;
	const float Scale = A->Height / 180.f;
	SetActorScale3D(FVector(Scale));
	// Minceur : seul le corps visible s'affine (la capsule garde sa forme, sinon elle rétrécirait en hauteur).
	GetMesh()->SetRelativeScale3D(FVector(A->BodyWidthScale, A->BodyWidthScale, 1.f));
	// Entrelacs, Souche : le corps n'est fait que des formes (le mannequin reste pour le squelette).
	GetMesh()->SetVisibility(!A->bHideMannequin, false);
	BuildVisuals();
}

void ASelvaEnemyCharacter::BuildVisuals()
{
	if (bVisualsBuilt || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	bVisualsBuilt = true;
	const USelvaEnemyArchetype* A = GetArchetype();

	SelvaShapes::ApplyColor(GetMesh(), A->BodyColor, 0.95f);

	for (UStaticMeshComponent* Old : RootMeshes)
	{
		if (Old)
		{
			Old->DestroyComponent();
		}
	}
	RootMeshes.Reset();
	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, SelvaShapes::CylinderPath);
	for (const FSelvaRootSpec& Spec : A->Roots)
	{
		if (!Cylinder || !GetMesh()->DoesSocketExist(Spec.Bone))
		{
			continue;
		}
		UStaticMeshComponent* RootMesh = NewObject<UStaticMeshComponent>(this);
		RootMesh->SetStaticMesh(Cylinder);
		RootMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		RootMesh->SetCastShadow(false);
		RootMesh->SetupAttachment(GetMesh(), Spec.Bone);
		RootMesh->SetRelativeLocationAndRotation(Spec.Location, Spec.Rotation);
		RootMesh->SetRelativeScale3D(Spec.Scale);
		RootMesh->RegisterComponent();
		SelvaShapes::ApplyColor(RootMesh, A->RootColor, 1.f);
		RootMeshes.Add(RootMesh);
	}

	// Os cachés (le mannequin garde son squelette : seule la peau disparaît).
	for (const FName& Bone : A->HiddenBones)
	{
		if (GetMesh()->GetBoneIndex(Bone) != INDEX_NONE)
		{
			GetMesh()->HideBoneByName(Bone, PBO_None);
		}
	}

	// Formes de la fiche : un pivot (qui tourne pour la pose figée) et la forme décalée au bout.
	for (USceneComponent* Old : ShapePivots)
	{
		if (Old)
		{
			TArray<USceneComponent*> PivotChildren;
			Old->GetChildrenComponents(false, PivotChildren);
			for (USceneComponent* Child : PivotChildren)
			{
				Child->DestroyComponent();
			}
			Old->DestroyComponent();
		}
	}
	ShapePivots.Reset();
	for (const FSelvaShapeSpec& Spec : A->Shapes)
	{
		const TCHAR* Path = Spec.Shape == ESelvaShapeKind::Cylinder ? SelvaShapes::CylinderPath
			: Spec.Shape == ESelvaShapeKind::Cube ? SelvaShapes::CubePath
			: Spec.Shape == ESelvaShapeKind::Cone ? SelvaShapes::ConePath : SelvaShapes::SpherePath;
		UStaticMesh* ShapeMesh = LoadObject<UStaticMesh>(nullptr, Path);
		USceneComponent* Pivot = NewObject<USceneComponent>(this);
		const bool bOnBone = !Spec.Bone.IsNone() && GetMesh()->DoesSocketExist(Spec.Bone);
		if (bOnBone)
		{
			Pivot->SetupAttachment(GetMesh(), Spec.Bone);
		}
		else
		{
			Pivot->SetupAttachment(GetCapsuleComponent());
		}
		Pivot->SetRelativeLocationAndRotation(Spec.Location, Spec.Rotation);
		Pivot->RegisterComponent();
		ShapePivots.Add(Pivot);
		if (!ShapeMesh)
		{
			continue;
		}
		UStaticMeshComponent* ShapeComp = NewObject<UStaticMeshComponent>(this);
		ShapeComp->SetStaticMesh(ShapeMesh);
		ShapeComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ShapeComp->SetCastShadow(!Spec.bUnlit);
		ShapeComp->SetupAttachment(Pivot);
		ShapeComp->SetRelativeLocation(Spec.Offset);
		ShapeComp->SetRelativeScale3D(Spec.Scale);
		ShapeComp->RegisterComponent();
		// « Unlit » (yeux, dents) : provisoire, surface lisse et claire (pas de matériau émissif sans asset).
		SelvaShapes::ApplyColor(ShapeComp, Spec.Color, Spec.bUnlit ? 0.15f : 0.85f);
	}

	HeadLamp->SetVisibility(A->bHeadLamp && !IsDead());
	HeadLamp->SetIntensity(A->HeadLampIntensity);
	HeadLampHousing->SetVisibility(A->bHeadLamp);
	SelvaShapes::ApplyColor(HeadLampHousing, FLinearColor(0.9f, 0.85f, 0.6f), 0.3f);
	UpdatePartVisuals();
}

void ASelvaEnemyCharacter::OnRep_Parts()
{
	UpdatePartVisuals();
}

void ASelvaEnemyCharacter::UpdatePartVisuals()
{
	if (!bVisualsBuilt)
	{
		return;
	}
	const USelvaEnemyArchetype* A = GetArchetype();
	int32 ArmIndex = 0;
	for (int32 I = 0; I < A->Shapes.Num() && I < ShapePivots.Num(); ++I)
	{
		const FSelvaShapeSpec& Spec = A->Shapes[I];
		USceneComponent* Pivot = ShapePivots[I];
		if (!Pivot)
		{
			continue;
		}
		if (Spec.Part == TEXT("arm"))
		{
			Pivot->SetVisibility(ArmIndex < ArmsLeft, true); // les bras coupés disparaissent dans l'ordre
			++ArmIndex;
		}
		else if (Spec.Part == TEXT("fungus"))
		{
			if (UPrimitiveComponent* Shape = Cast<UPrimitiveComponent>(Pivot->GetChildComponent(0)))
			{
				SelvaShapes::ApplyColor(Shape, bFungusBurnt ? FLinearColor(0.03f, 0.025f, 0.02f) : Spec.Color, bFungusBurnt ? 1.f : 0.85f);
			}
		}
	}
}

bool ASelvaEnemyCharacter::HasLiveFungus() const
{
	return GetArchetype()->bSporesOnHit && !bFungusBurnt;
}

void ASelvaEnemyCharacter::BurnFungus(const AActor* By)
{
	if (!HasAuthority() || !HasLiveFungus() || IsDead())
	{
		return;
	}
	bFungusBurnt = true;
	OnRep_Parts();
	UE_LOG(LogSelva, Log, TEXT("[Bestiaire] Champignons de %s brûlés par %s : plus de spores"), *GetName(), *GetNameSafe(By));
}

void ASelvaEnemyCharacter::ReleaseSpores(AActor* Aggressor)
{
	const USelvaEnemyArchetype* A = GetArchetype();
	LastSporeTime = GetWorld()->GetTimeSeconds();
	ASelvaSporeCloud::Spawn(GetWorld(), GetActorLocation(), A->SporeRadius, A->SporeDuration, this);
	if (A->SporeWakeRadius <= 0.f || !SelvaAI::IsLivingPlayerPawn(Aggressor))
	{
		return;
	}
	int32 Woken = 0;
	for (TActorIterator<ASelvaEnemyCharacter> It(GetWorld()); It; ++It)
	{
		if (*It == this || It->IsDead() || FVector::Dist(It->GetActorLocation(), GetActorLocation()) > A->SporeWakeRadius)
		{
			continue;
		}
		if (ASelvaEnemyAIController* AI = Cast<ASelvaEnemyAIController>(It->GetController()))
		{
			AI->ReceiveAlert(Aggressor, Aggressor->GetActorLocation());
			++Woken;
		}
	}
	UE_LOG(LogSelva, Log, TEXT("[Spores] Les spores de %s réveillent %d mutant(s) contre %s"), *GetName(), Woken, *Aggressor->GetName());
}

void ASelvaEnemyCharacter::SetStateTag(const FGameplayTag& NewTag)
{
	if (!HasAuthority() || StateTag == NewTag)
	{
		return;
	}
	const FGameplayTag Old = StateTag;
	StateTag = NewTag;
	OnRep_StateTag(Old); // l'hôte voit aussi les effets (sons)
}

void ASelvaEnemyCharacter::OnRep_StateTag(const FGameplayTag& OldTag)
{
	PlayStateSound(StateTag);
}

void ASelvaEnemyCharacter::PlayStateSound(const FGameplayTag& Tag)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const USelvaEnemyArchetype* A = GetArchetype();
	if (Tag == TAG_SelvaAI_State_Alert && A->AlertSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, A->AlertSound, GetActorLocation());
	}
}

void ASelvaEnemyCharacter::PlayAttack()
{
	if (!HasAuthority())
	{
		return;
	}
	++AttackSerial;
	OnRep_AttackSerial();
}

void ASelvaEnemyCharacter::OnRep_AttackSerial()
{
	if (IsDead() || !AttackAnim)
	{
		return;
	}
	const USelvaEnemyArchetype* A = GetArchetype();
	USkeletalMeshComponent* Body = GetMesh();
	Body->PlayAnimation(AttackAnim, false);
	Body->SetPlayRate(A->AttackPlayRate);
	AnimMode = EAnimMode::Attack;
	AttackAnimTimeLeft = AttackAnim->GetPlayLength() / FMath::Max(0.1f, A->AttackPlayRate);
	if (A->AttackSound && GetNetMode() != NM_DedicatedServer)
	{
		UGameplayStatics::PlaySoundAtLocation(this, A->AttackSound, GetActorLocation());
	}
}

void ASelvaEnemyCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (AttackAnimTimeLeft > 0.f)
	{
		AttackAnimTimeLeft -= DeltaSeconds;
	}
	UpdateAnimation();
	UpdateFrozenPose(DeltaSeconds);
	UpdateHeadLampForView();

	// Souche : les bras coupés repoussent un à un.
	const USelvaEnemyArchetype* A = GetArchetype();
	if (HasAuthority() && A->ArmCount > 0 && ArmsLeft < A->ArmCount && !IsDead())
	{
		ArmRegrowLeft -= DeltaSeconds;
		if (ArmRegrowLeft <= 0.f)
		{
			ArmRegrowLeft = A->ArmRegrowTime;
			++ArmsLeft;
			OnRep_Parts();
			UE_LOG(LogSelva, Log, TEXT("[Bestiaire] Un bras de %s repousse (%d)"), *GetName(), ArmsLeft);
		}
	}
}

void ASelvaEnemyCharacter::UpdateHeadLampForView()
{
	// De nuit, à bout portant, la diffusion du faisceau dans le brouillard forme une grosse auréole
	// devant la caméra. Chaque machine atténue la lampe selon la distance à sa propre caméra :
	// diffusion nulle sous 1,5 m, pleine au-delà de 9 m ; intensité ramenée à 40 % tout près.
	if (GetNetMode() == NM_DedicatedServer || !HeadLamp || !HeadLamp->IsVisible())
	{
		return;
	}
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->PlayerCameraManager)
	{
		return;
	}
	const float Dist = FVector::Dist(PC->PlayerCameraManager->GetCameraLocation(), HeadLamp->GetComponentLocation());
	const float Near = FMath::Clamp((Dist - 150.f) / (900.f - 150.f), 0.f, 1.f);
	HeadLamp->SetVolumetricScatteringIntensity(HeadLampScattering * Near * Near);
	HeadLamp->SetIntensity(GetArchetype()->HeadLampIntensity * FMath::Lerp(0.4f, 1.f, Near));
}

void ASelvaEnemyCharacter::UpdateFrozenPose(float DeltaSeconds)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const bool bFrozen = StateTag == TAG_SelvaAI_State_Frozen && !IsDead();
	// Figé : l'animation s'arrête net (le Souriant reste dans la pose où on l'a surpris).
	if (bFrozen != bAnimPaused && GetMesh())
	{
		bAnimPaused = bFrozen;
		GetMesh()->bPauseAnims = bFrozen;
	}
	const USelvaEnemyArchetype* A = GetArchetype();
	if (ShapePivots.Num() != A->Shapes.Num())
	{
		return;
	}
	// Pose figée des formes : chaque forme bouge après son délai (doigts un par un), en 0,25 s.
	const float MaxDelay = 1.f;
	FrozenPoseTime = bFrozen ? FMath::Min(FrozenPoseTime + DeltaSeconds, MaxDelay + 0.25f) : FMath::Max(FrozenPoseTime - DeltaSeconds * 2.f, 0.f);
	for (int32 Index = 0; Index < ShapePivots.Num(); ++Index)
	{
		const FSelvaShapeSpec& Spec = A->Shapes[Index];
		if (Spec.FrozenRotation.IsZero() || !ShapePivots[Index])
		{
			continue;
		}
		const float Alpha = FMath::Clamp((FrozenPoseTime - Spec.FrozenDelay) / 0.25f, 0.f, 1.f);
		const FQuat Open = Spec.Rotation.Quaternion();
		const FQuat Closed = Open * Spec.FrozenRotation.Quaternion();
		ShapePivots[Index]->SetRelativeRotation(FQuat::Slerp(Open, Closed, FMath::SmoothStep(0.f, 1.f, Alpha)));
	}
}

void ASelvaEnemyCharacter::UpdateAnimation()
{
	USkeletalMeshComponent* Body = GetMesh();
	if (!Body || !Body->GetSkeletalMeshAsset() || !LocomotionBlendSpace || AnimMode == EAnimMode::Death)
	{
		return;
	}
	if (AnimMode == EAnimMode::Attack && AttackAnimTimeLeft > 0.f)
	{
		return;
	}
	if (AnimMode != EAnimMode::Locomotion)
	{
		Body->PlayAnimation(LocomotionBlendSpace, true);
		AnimMode = EAnimMode::Locomotion;
	}
	// Au pas, les gestes sont un peu trop lents ; à la course, vitesse normale.
	const float Speed = GetVelocity().Size2D();
	const USelvaEnemyArchetype* A = GetArchetype();
	Body->SetPlayRate(Speed < A->WalkSpeed * 1.3f ? A->WalkPlayRate : 1.f);
	if (UAnimSingleNodeInstance* Single = Body->GetSingleNodeInstance())
	{
		Single->SetBlendSpacePosition(FVector(Speed, 0.f, 0.f));
	}
}

float ASelvaEnemyCharacter::TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	if (!HasAuthority() || IsDead())
	{
		return 0.f;
	}
	float Amount = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	FVector HitLocation = GetActorLocation();
	if (DamageEvent.IsOfType(FPointDamageEvent::ClassID))
	{
		const FPointDamageEvent& Point = static_cast<const FPointDamageEvent&>(DamageEvent);
		Amount *= Health->GetZoneMultiplier(Point.HitInfo.BoneName);
		HitLocation = Point.HitInfo.ImpactPoint;
	}
	AActor* Aggressor = EventInstigator ? EventInstigator->GetPawn() : DamageCauser;

	// Bestiaire : la torche brûle les champignons ; un coup sur des champignons intacts libère des spores.
	const USelvaEnemyArchetype* A = GetArchetype();
	// Feu (lance-flammes) : les mutants végétaux brûlent (x3), leurs champignons aussi, et la
	// Souche ne pare pas la flamme avec ses bras.
	const bool bFire = DamageEvent.DamageTypeClass && DamageEvent.DamageTypeClass->IsChildOf(USelvaFireDamageType::StaticClass());
	const bool bPlant = A->Behavior == ESelvaEnemyBehavior::Crawler || A->Behavior == ESelvaEnemyBehavior::Stump;
	if (bFire)
	{
		BurnFungus(Aggressor);
		if (bPlant)
		{
			Amount *= USelvaFireDamageType::PlantMultiplier;
		}
	}
	if (const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this))
	{
		if (Aggressor && Lights->IsHoldingTorch(Aggressor))
		{
			BurnFungus(Aggressor);
		}
	}
	if (HasLiveFungus() && GetWorld()->GetTimeSeconds() - LastSporeTime >= A->SporeCooldown)
	{
		ReleaseSpores(Aggressor);
	}
	// Bestiaire du lot 7.
	ASelvaEnemyAIController* BeastAI = Cast<ASelvaEnemyAIController>(GetController());
	if (BeastAI && (BeastAI->IsHanging() || BeastAI->IsHoldingVictim()) && !BeastAI->HandleHangHit(Aggressor, bFire))
	{
		return 0.f; // Pendu : sa proie ne peut pas se dégager seule
	}
	if (BeastAI && BeastAI->IsCrawling())
	{
		BeastAI->DropFromSurface(TEXT("touché"), 1.5f); // Entrelacs : un tir dans les bras le décroche
	}
	if (BeastAI && A->Behavior == ESelvaEnemyBehavior::Drowned)
	{
		BeastAI->HandleDrownedHit(Aggressor); // Noyé : réveillé, ou lâche le plongeur
	}
	if (A->bFaceOnKill && Aggressor)
	{
		// Souriant : seul un coup porté de face, en le regardant, le blesse.
		const FVector ToAggressor = (Aggressor->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
		const APawn* AggressorPawn = Cast<APawn>(Aggressor);
		const FVector View = (AggressorPawn ? AggressorPawn->GetBaseAimRotation().Vector() : Aggressor->GetActorForwardVector()).GetSafeNormal2D();
		const bool bLooking = FVector::DotProduct(View, -ToAggressor) > 0.8f;
		const bool bFaceOn = FVector::DotProduct(GetActorForwardVector(), ToAggressor) > -0.2f;
		if (!bLooking || !bFaceOn)
		{
			UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s ne sent rien : il faut le frapper de face, en le regardant"), *GetName());
			return 0.f;
		}
	}
	if (Aggressor && (A->FrontDamageScale != 1.f || A->BackDamageScale != 1.f))
	{
		// Blindé : carapace devant, réservoir fragile dans le dos.
		const float Facing = FVector::DotProduct(GetActorForwardVector(), (Aggressor->GetActorLocation() - GetActorLocation()).GetSafeNormal2D());
		Amount *= Facing > 0.3f ? A->FrontDamageScale : (Facing < -0.3f ? A->BackDamageScale : 1.f);
	}
	if (A->bFleesOnNeckHit && BeastAI && DamageEvent.IsOfType(FPointDamageEvent::ClassID))
	{
		const FName Bone = static_cast<const FPointDamageEvent&>(DamageEvent).HitInfo.BoneName;
		if (Bone.ToString().Contains(TEXT("neck")) || Bone == TEXT("head"))
		{
			BeastAI->SilenceAndFlee(Aggressor); // Souffleur
		}
	}

	// Souche : un coup de face tombe sur un bras, qui est coupé ; le tronc ne se blesse que de côté
	// ou de dos (en coop, l'un attire les bras, l'autre frappe le tronc).
	if (!bFire && A->ArmCount > 0 && ArmsLeft > 0 && Aggressor)
	{
		const FVector ToAggressor = (Aggressor->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
		if (FVector::DotProduct(GetActorForwardVector(), ToAggressor) > 0.2f)
		{
			if (ArmsLeft == A->ArmCount)
			{
				ArmRegrowLeft = A->ArmRegrowTime;
			}
			--ArmsLeft;
			OnRep_Parts();
			UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s coupe un bras de %s (%d restants)"), *Aggressor->GetName(), *GetName(), ArmsLeft);
			if (ASelvaEnemyAIController* AI = Cast<ASelvaEnemyAIController>(GetController()))
			{
				AI->NotifyDamaged(Aggressor);
			}
			return 0.f;
		}
	}

	const float Applied = Health->ApplyDamage(Amount, DamageCauser);

	// Équilibre : il bronche à chaque coup (NotifyDamaged) ; épuisé, il vacille plus longtemps.
	if (Applied > 0.f && !IsDead())
	{
		if (USelvaPoiseComponent* Poise = FindComponentByClass<USelvaPoiseComponent>())
		{
			if (Poise->ServerApplyFromDamage(Applied, DamageEvent, Aggressor) == ESelvaHitReaction::Stagger)
			{
				if (ASelvaEnemyAIController* AI = Cast<ASelvaEnemyAIController>(GetController()))
				{
					AI->ExtendStagger(Poise->StaggerDuration);
				}
			}
		}
	}

	// Mémoire de la forêt : touché de loin (flèche, balle), le mutant est témoin du tir.
	if (Applied > 0.f && SelvaAI::IsLivingPlayerPawn(Aggressor) && FVector::Dist(Aggressor->GetActorLocation(), GetActorLocation()) > 800.f)
	{
		if (USelvaForestMemory* Memory = USelvaForestMemory::Get(this))
		{
			Memory->RecordWitnessed(ESelvaForestTactic::Ranged, this, Aggressor->GetActorLocation(),
				FString::Printf(TEXT("%s@%d"), *Aggressor->GetName(), FMath::FloorToInt(GetWorld()->GetTimeSeconds() / 60.0)));
		}
	}

	// La perception « dégâts » fait connaître l'agresseur à l'IA (même dans le dos).
	if (Applied > 0.f && Aggressor)
	{
		UAISense_Damage::ReportDamageEvent(this, this, Aggressor, Applied, Aggressor->GetActorLocation(), HitLocation);
	}
	return Applied;
}

void ASelvaEnemyCharacter::HandleDamaged(float Amount, AActor* DamageCauser)
{
	const USelvaEnemyArchetype* A = GetArchetype();
	if (A->HurtSound && GetNetMode() != NM_DedicatedServer && !IsDead())
	{
		UGameplayStatics::PlaySoundAtLocation(this, A->HurtSound, GetActorLocation());
	}
	if (HasAuthority())
	{
		if (ASelvaEnemyAIController* AI = Cast<ASelvaEnemyAIController>(GetController()))
		{
			AI->NotifyDamaged(DamageCauser);
		}
	}
}

void ASelvaEnemyCharacter::HandleDeath(AActor* Killer)
{
	if (bDeathHandled)
	{
		return;
	}
	bDeathHandled = true;

	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->StopMovementImmediately();
	Move->DisableMovement();
	UCapsuleComponent* Capsule = GetCapsuleComponent();
	Capsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Capsule->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	Capsule->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);

	// La lampe s'éteint.
	HeadLamp->SetVisibility(false);

	if (DeathAnim)
	{
		GetMesh()->PlayAnimation(DeathAnim, false);
		GetMesh()->SetPlayRate(1.f);
	}
	AnimMode = EAnimMode::Death;

	const USelvaEnemyArchetype* A = GetArchetype();
	if (HasAuthority() && A->SapBurstRadius > 0.f)
	{
		// Gorgé : il éclate en sève, qui éteint tous les feux autour.
		int32 Out = 0;
		if (USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this))
		{
			while (Out < 16 && Lights->ExtinguishFire(GetActorLocation(), A->SapBurstRadius, this))
			{
				++Out;
			}
		}
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s éclate en sève : %d feu(x) éteint(s)"), *GetName(), Out);
	}
	if (A->DeathSound && GetNetMode() != NM_DedicatedServer)
	{
		UGameplayStatics::PlaySoundAtLocation(this, A->DeathSound, GetActorLocation());
	}

	if (HasAuthority())
	{
		SetStateTag(TAG_SelvaAI_State_Dead);
		if (ASelvaEnemyAIController* AI = Cast<ASelvaEnemyAIController>(GetController()))
		{
			AI->NotifyPawnDied();
		}
		UE_LOG(LogSelva, Log, TEXT("[IA] %s mort (tué par %s)"), *GetName(), *GetNameSafe(Killer));
		USelvaSkillsComponent::GrantXp(Killer, FMath::Clamp(FMath::RoundToInt(GetArchetype()->MaxHealth * 0.5f), 15, 150), TEXT("ennemi tué"));
		// Lot 1 : le corps reste 30 s. La réutilisation des acteurs viendra avec le directeur (lot 3).
		SetLifeSpan(30.f);
	}
}

int32 ASelvaEnemyCharacter::SpawnGroup(UWorld* World, const FVector& Center, int32 Count, USelvaEnemyArchetype* Archetype,
	float MinDistance, float MaxDistance, TArray<ASelvaEnemyCharacter*>* OutSpawned)
{
	if (!World || World->GetNetMode() == NM_Client || Count <= 0)
	{
		return 0;
	}
	int32 Spawned = 0;
	TArray<ASelvaEnemyCharacter*> Group;
	// Le groupe apparaît groupé (même direction, quelques mètres d'écart), comme une troupe.
	const float GroupYaw = FMath::FRandRange(0.f, 360.f);
	// Sous un plafond (grotte), la recherche du sol part de sous ce plafond, sinon le groupe apparaît sur le toit.
	float TraceTop = 5000.f;
	{
		FHitResult Ceiling;
		if (World->LineTraceSingleByChannel(Ceiling, Center, Center + FVector(0.f, 0.f, TraceTop), ECC_WorldStatic, FCollisionQueryParams(SCENE_QUERY_STAT(SelvaEnemySpawnCeiling), false)))
		{
			TraceTop = FMath::Max(50.f, Ceiling.Distance - 20.f);
		}
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		for (int32 Attempt = 0; Attempt < 8; ++Attempt)
		{
			const float Yaw = GroupYaw + FMath::FRandRange(-25.f, 25.f) + Attempt * 45.f;
			const float Dist = FMath::FRandRange(MinDistance, MaxDistance);
			const FVector Flat = Center + FRotator(0.f, Yaw, 0.f).Vector() * Dist;
			FHitResult Hit;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaEnemySpawn), false);
			// Sol praticable seulement (pas le haut d'un arbre ni d'un rocher).
			if (!World->LineTraceSingleByChannel(Hit, Flat + FVector(0.f, 0.f, TraceTop), Flat - FVector(0.f, 0.f, 5000.f), ECC_WorldStatic, Params)
				|| Hit.ImpactNormal.Z < 0.7f || FMath::Abs(Hit.ImpactPoint.Z - Center.Z) > 1500.f)
			{
				continue;
			}
			const FVector Location = Hit.ImpactPoint + FVector(0.f, 0.f, 95.f);
			const FTransform Transform(FRotator(0.f, Yaw + 180.f, 0.f), Location);
			ASelvaEnemyCharacter* Enemy = World->SpawnActorDeferred<ASelvaEnemyCharacter>(ASelvaEnemyCharacter::StaticClass(), Transform,
				nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButDontSpawnIfColliding);
			if (!Enemy)
			{
				continue;
			}
			Enemy->ArchetypeAsset = (Archetype && Archetype->IsAsset()) ? Archetype : nullptr;
			Enemy->ArchetypeId = (Archetype && !Archetype->IsAsset()) ? Archetype->BuiltInId : NAME_None;
			Enemy->FinishSpawning(Transform);
			if (!IsValid(Enemy))
			{
				continue;
			}
			if (OutSpawned)
			{
				OutSpawned->Add(Enemy);
			}
			Group.Add(Enemy);
			++Spawned;
			break;
		}
	}
	UE_LOG(LogSelva, Log, TEXT("[IA] %d/%d ennemis apparus autour de %s"), Spawned, Count, *Center.ToCompactString());
	// Apparus ensemble : ils forment un groupe (lot 3).
	if (USelvaEnemyDirector* Director = USelvaEnemyDirector::Get(World))
	{
		Director->CreateSquad(Group);
	}
	return Spawned;
}
