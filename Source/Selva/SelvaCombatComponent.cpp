// Selva - objets en main et combat (voir l'en-tête).

#include "SelvaCombatComponent.h"
#include "SelvaAudio.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/DamageEvents.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/UnrealNetwork.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "Selva.h"
#include "SelvaAnimal.h"
#include "SelvaArrow.h"
#include "SelvaAITypes.h"
#include "SelvaCharacter.h"
#include "SelvaCraftingComponent.h"
#include "SelvaEnemyAIController.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaEquipmentComponent.h"
#include "SelvaFireDamageType.h"
#include "SelvaItemPickup.h"
#include "SelvaMeleeDamageType.h"
#include "SelvaPoiseComponent.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaPropVisuals.h"
#include "SelvaShapes.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaSkillsComponent.h"
#include "SelvaTrainingDummy.h"

namespace
{
	// Prise de la hache de pompier dans le repère de son maillage (cm) : manche le long de +Z, du
	// pied (Z = 0) au fer (Z = 81), la main vers Z = 48. Les formes des autres armes s'y calent.
	const FVector HeldGrip(0.f, 0.f, 48.f);

	const FLinearColor HeldWood(0.42f, 0.29f, 0.16f);
	const FLinearColor HeldStone(0.38f, 0.37f, 0.36f);
	const FLinearColor HeldBone(0.82f, 0.78f, 0.66f);
	const FLinearColor HeldVine(0.22f, 0.32f, 0.12f);

	UStaticMeshComponent* AddShape(USceneComponent* Root, const TCHAR* Shape, const FVector& Location, const FRotator& Rotation,
		const FVector& SizeCm, const FLinearColor& Color, bool bFirstPerson)
	{
		AActor* Owner = Root->GetOwner();
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(Owner);
		Part->SetupAttachment(Root);
		Part->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, Shape));
		Part->SetRelativeLocationAndRotation(Location, Rotation);
		Part->SetRelativeScale3D(SizeCm / 100.f); // formes du moteur : 100 cm
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCastShadow(!bFirstPerson);
		Part->SetOnlyOwnerSee(bFirstPerson);
		Part->SetOwnerNoSee(!bFirstPerson);
		Part->BoundsScale = bFirstPerson ? 4.f : 1.f;
		Part->RegisterComponent();
		SelvaShapes::ApplyColor(Part, Color);
		return Part;
	}

	void DestroyChildren(USceneComponent* Root)
	{
		TArray<USceneComponent*> Children;
		Root->GetChildrenComponents(false, Children);
		for (USceneComponent* Child : Children)
		{
			Child->DestroyComponent();
		}
	}
}

USelvaCombatComponent::USelvaCombatComponent()
{
	SetIsReplicatedByDefault(true);
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;

	// Sons provisoires du moteur (à remplacer par de vrais impacts).
	static ConstructorHelpers::FObjectFinder<USoundBase> Hit(TEXT("/Engine/VREditor/Sounds/UI/Click_on_Button.Click_on_Button"));
	static ConstructorHelpers::FObjectFinder<USoundBase> Shoot(TEXT("/Engine/VREditor/Sounds/UI/Object_PickUp.Object_PickUp"));
	HitSound = Hit.Object;
	ShootSound = Shoot.Object;
}

void USelvaCombatComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(USelvaCombatComponent, EquippedItemId);
	DOREPLIFETIME(USelvaCombatComponent, bLighterOn);
	DOREPLIFETIME(USelvaCombatComponent, bBlocking);
	DOREPLIFETIME_CONDITION(USelvaCombatComponent, WeaponWear, COND_OwnerOnly);
	DOREPLIFETIME(USelvaCombatComponent, bCarriesSword);
}

void USelvaCombatComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner()->HasAuthority())
	{
		if (USelvaInventoryComponent* Inventory = GetInventory())
		{
			Inventory->OnItemUsed.AddDynamic(this, &USelvaCombatComponent::HandleItemUsed);
			Inventory->OnInventoryChanged.AddDynamic(this, &USelvaCombatComponent::HandleInventoryChanged);
		}
	}
}

void USelvaCombatComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (USceneComponent* Root : { FirstHeldRoot.Get(), BodyHeldRoot.Get() })
	{
		if (Root)
		{
			DestroyChildren(Root);
			Root->DestroyComponent();
		}
	}
	for (UStaticMeshComponent* Stick : { FirstTorchStick.Get(), BodyTorchStick.Get() })
	{
		if (Stick)
		{
			Stick->DestroyComponent();
		}
	}
	if (LighterRoot)
	{
		DestroyChildren(LighterRoot);
		LighterRoot->DestroyComponent();
	}
	LighterRoot = nullptr;
	LighterLight = nullptr;
	LighterFlame = nullptr;
	FirstHeldRoot = nullptr;
	BodyHeldRoot = nullptr;
	FirstTorchStick = nullptr;
	BodyTorchStick = nullptr;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DebugReleaseTimer);
		World->GetTimerManager().ClearTimer(DebugHeavyTimer);
	}
	Super::EndPlay(EndPlayReason);
}

USelvaInventoryComponent* USelvaCombatComponent::GetInventory() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<USelvaInventoryComponent>() : nullptr;
}

bool USelvaCombatComponent::IsOwnerAlive() const
{
	const USelvaSurvivalComponent* Survival = GetOwner()->FindComponentByClass<USelvaSurvivalComponent>();
	return !Survival || !Survival->IsDead();
}

void USelvaCombatComponent::GetEye(FVector& OutLocation, FVector& OutDirection) const
{
	const APawn* Pawn = CastChecked<APawn>(GetOwner());
	if (const UCameraComponent* Camera = Pawn->FindComponentByClass<UCameraComponent>())
	{
		OutLocation = Camera->GetComponentLocation();
	}
	else
	{
		OutLocation = Pawn->GetPawnViewLocation();
	}
	// Joueur local : sa visée ; serveur pour un invité : la rotation de visée répliquée.
	OutDirection = (Pawn->IsLocallyControlled() ? Pawn->GetControlRotation() : Pawn->GetBaseAimRotation()).Vector();
}

// ---------------------------------------------------------------------------------------
// Arme en main
// ---------------------------------------------------------------------------------------

const USelvaItemDefinition* USelvaCombatComponent::GetWeapon() const
{
	if (!EquippedItemId.IsNone())
	{
		if (const USelvaItemDefinition* Def = SelvaItems::Find(EquippedItemId))
		{
			return Def;
		}
	}
	return SelvaItems::Find(SelvaItems::Ids::Axe);
}

bool USelvaCombatComponent::IsBowEquipped() const
{
	const USelvaItemDefinition* Weapon = GetWeapon();
	return Weapon && Weapon->WeaponKind == ESelvaWeaponKind::Bow;
}

float USelvaCombatComponent::GetAttackInterval() const
{
	const USelvaItemDefinition* Weapon = GetWeapon();
	const float Base = Weapon ? FMath::Max(Weapon->AttackInterval, 0.2f) : 0.6f;
	// Coup chargé : plus lent.
	return bPendingHeavy && Weapon ? Base * FMath::Max(Weapon->HeavySpeedMult, 1.f) : Base;
}

float USelvaCombatComponent::GetChopFactor() const
{
	const USelvaItemDefinition* Weapon = GetWeapon();
	return Weapon ? Weapon->ChopFactor : 1.f;
}

void USelvaCombatComponent::ServerEquip(FName ItemId)
{
	if (!GetOwner()->HasAuthority())
	{
		return;
	}
	const USelvaInventoryComponent* Inventory = GetInventory();
	if (!ItemId.IsNone())
	{
		const USelvaItemDefinition* Def = SelvaItems::Find(ItemId);
		if (!Def || Def->WeaponKind == ESelvaWeaponKind::None || !Inventory || Inventory->CountOf(ItemId) <= 0 || IsBroken(ItemId))
		{
			return;
		}
	}
	if (EquippedItemId == ItemId)
	{
		return;
	}
	EquippedItemId = ItemId;
	ServerDrawStart = -1.f;
	ServerChargeStart = -1.f;
	bBlocking = false;
	GetOwner()->ForceNetUpdate();
	OnRep_Equipped();
}

bool USelvaCombatComponent::ServerDouseLighter()
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !bLighterOn)
	{
		return false;
	}
	bLighterOn = false;
	GetOwner()->ForceNetUpdate();
	return true;
}

void USelvaCombatComponent::HandleItemUsed(const USelvaItemDefinition* Item, AActor* User)
{
	if (Item && User == GetOwner() && Item->ItemId == SelvaItems::Ids::Lighter)
	{
		// Briquet : allumer / éteindre dans la main gauche.
		const USelvaCraftingComponent* Crafting = GetOwner()->FindComponentByClass<USelvaCraftingComponent>();
		if (!bLighterOn && Crafting && Crafting->IsTorchLit())
		{
			Client_Message(TEXT("Ta torche éclaire déjà"));
			return;
		}
		bLighterOn = !bLighterOn;
		GetOwner()->ForceNetUpdate();
		Client_Message(bLighterOn ? TEXT("Briquet allumé") : TEXT("Briquet éteint"));
		return;
	}
	if (!Item || User != GetOwner() || Item->WeaponKind == ESelvaWeaponKind::None)
	{
		return;
	}
	// Q sur une arme cassée : la réparer (recette provisoire de la fiche).
	if (IsBroken(Item->ItemId))
	{
		bool bRepaired = false;
		Client_Message(ServerRepair(Item->ItemId, bRepaired));
		return;
	}
	// Q sur l'arme tenue : la range (retour à la hache). Sinon : la prend en main.
	if (EquippedItemId == Item->ItemId)
	{
		ServerEquip(NAME_None);
		Client_Message(FString::Printf(TEXT("%s : rangé"), *Item->DisplayName.ToString()));
		return;
	}
	ServerEquip(Item->ItemId);
	FString Text = FString::Printf(TEXT("En main : %s"), *Item->DisplayName.ToString());
	if (Item->WeaponKind == ESelvaWeaponKind::Bow)
	{
		Text += GetArrowCount() > 0 ? TEXT("  (clic gauche maintenu : bander)") : TEXT("  (aucune flèche)");
	}
	else if (Item->WeaponKind == ESelvaWeaponKind::Grapple)
	{
		Text += TEXT("  (clic gauche : premier ancrage, puis le second)");
	}
	else if (Item->WeaponKind == ESelvaWeaponKind::Flamethrower)
	{
		Text += TEXT("  (clic gauche maintenu : flamme)");
	}
	else if (Item->WeaponKind == ESelvaWeaponKind::Firearm && Item->ScopeFov > 0.f)
	{
		Text += TEXT("  (clic droit : lunette)");
	}
	Client_Message(Text);
}

void USelvaCombatComponent::HandleInventoryChanged()
{
	// Objet tenu lâché, consommé ou perdu (mort) : retour à la hache.
	const USelvaInventoryComponent* Inventory = GetInventory();
	if (!EquippedItemId.IsNone() && Inventory && Inventory->CountOf(EquippedItemId) <= 0)
	{
		ServerEquip(NAME_None);
	}
	// Plus aucune arme de ce type : on oublie son usure.
	if (Inventory)
	{
		const int32 Removed = WeaponWear.RemoveAll([Inventory](const FSelvaWeaponWear& Wear) { return Inventory->CountOf(Wear.ItemId) <= 0; });
		if (Removed > 0)
		{
			GetOwner()->ForceNetUpdate();
		}
	}
}

void USelvaCombatComponent::OnRep_Equipped()
{
	bDrawing = false;
	RefreshHeldVisual();
	// Arme à feu prise en main : on l'arme (son de rechargement, chez son porteur seulement).
	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	if (const USelvaItemDefinition* Weapon = GetWeapon(); Weapon && Weapon->WeaponKind == ESelvaWeaponKind::Firearm && SelvaSound::IsLocal(OwnerPawn))
	{
		SelvaSound::PlayAt(this, TEXT("Arme.Recharge"), OwnerPawn->GetActorLocation());
	}
}

// ---------------------------------------------------------------------------------------
// Corps à corps
// ---------------------------------------------------------------------------------------

bool USelvaCombatComponent::LocalMeleeImpact()
{
	const USelvaItemDefinition* Weapon = GetWeapon();
	if (!Weapon || Weapon->WeaponKind != ESelvaWeaponKind::Melee || !IsOwnerAlive())
	{
		return false;
	}
	UWorld* World = GetWorld();
	FVector Start, Direction;
	GetEye(Start, Direction);
	const float Range = Weapon->MeleeRange;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaMelee), false, GetOwner());

	// Un mur ou un tronc entre le joueur et la cible arrête le coup.
	float MaxDistance = Range;
	FHitResult Wall;
	if (World->LineTraceSingleByChannel(Wall, Start, Start + Direction * Range, ECC_Visibility, Params)
		&& !ASelvaArrow::IsCombatTarget(Wall.GetActor(), GetOwner(), bFriendlyFire))
	{
		MaxDistance = Wall.Distance + MeleeRadius;
	}

	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_Pawn);
	Objects.AddObjectTypesToQuery(ECC_PhysicsBody);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	TArray<FHitResult> Hits;
	World->SweepMultiByObjectType(Hits, Start, Start + Direction * MaxDistance, FQuat::Identity, Objects, FCollisionShape::MakeSphere(MeleeRadius), Params);
	for (const FHitResult& Hit : Hits)
	{
		AActor* Target = Hit.GetActor();
		if (ASelvaArrow::IsCombatTarget(Target, GetOwner(), bFriendlyFire))
		{
			const FVector Point = Hit.bStartPenetrating ? Target->GetActorLocation() : FVector(Hit.ImpactPoint);
			Server_MeleeHit(Target, Point, Hit.BoneName, Hit.GetComponent(), bPendingHeavy);
			return true;
		}
	}
	return false;
}

void USelvaCombatComponent::Server_MeleeHit_Implementation(AActor* Target, FVector_NetQuantize ImpactPoint, FName BoneName, UPrimitiveComponent* HitComponent, bool bHeavy)
{
	if (ASelvaCharacter* Me = Cast<ASelvaCharacter>(GetOwner()))
	{
		Me->PlayBodyGesture(ESelvaBodyGesture::Swing); // le coup vu par les autres (provisoire)
	}
	ServerMelee(Target, ImpactPoint, BoneName, HitComponent, bHeavy);
}

float USelvaCombatComponent::ServerAIMelee(AActor* Target)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	AController* Controller = Pawn ? Pawn->GetController() : nullptr;
	if (!Pawn || !Pawn->HasAuthority() || !Controller || Controller->IsA<APlayerController>() || !IsValid(Target))
	{
		return 0.f;
	}
	// Point visé : la surface de la cible la plus proche des yeux, un peu vers son centre ; le
	// regard du compagnon s'y pose, puis le coup suit le même chemin que celui d'un joueur.
	FVector Eye, Aim;
	GetEye(Eye, Aim);
	const FBox Bounds = Target->GetComponentsBoundingBox(false, true);
	const FVector Center = Bounds.IsValid ? Bounds.GetCenter() : Target->GetActorLocation();
	const FVector Surface = Bounds.IsValid ? Bounds.GetClosestPointTo(Eye) : Center;
	const FVector ImpactPoint = FMath::Lerp(Surface, Center, 0.15f);
	Controller->SetControlRotation((ImpactPoint - Eye).Rotation());
	if (ASelvaCharacter* Me = Cast<ASelvaCharacter>(Pawn))
	{
		Me->PlayBodyGesture(ESelvaBodyGesture::Swing);
	}
	return ServerMelee(Target, ImpactPoint, NAME_None, nullptr, false);
}

float USelvaCombatComponent::ServerMelee(AActor* Target, const FVector& ImpactPoint, FName BoneName, UPrimitiveComponent* HitComponent, bool bHeavy)
{
	const USelvaItemDefinition* Weapon = GetWeapon();
	APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Weapon || Weapon->WeaponKind != ESelvaWeaponKind::Melee || !Pawn || !IsOwnerAlive()
		|| !ASelvaArrow::IsCombatTarget(Target, Pawn, bFriendlyFire))
	{
		return 0.f;
	}
	if (USelvaEquipmentComponent::IsUnderwater(Pawn))
	{
		return 0.f; // sous l'eau, seul le fusil-harpon sert
	}
	if (!EquippedItemId.IsNone() && IsBroken(EquippedItemId))
	{
		Client_Message(FString::Printf(TEXT("%s est cassé"), *Weapon->DisplayName.ToString()));
		return 0.f;
	}
	// Déséquilibré ou en garde : pas de coup.
	if (const USelvaPoiseComponent* Poise = GetPoise(); Poise && Poise->IsStaggered())
	{
		UE_LOG(LogSelva, Verbose, TEXT("[Combat] Coup refusé : déséquilibré"));
		return 0.f;
	}
	if (bBlocking)
	{
		return 0.f;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	// Coup chargé : le serveur a chronométré la charge lui-même (marge pour la latence).
	if (bHeavy && (ServerChargeStart < 0.f || Now - ServerChargeStart < HeavyChargeTime * 0.6f))
	{
		UE_LOG(LogSelva, Log, TEXT("[Combat] Coup chargé ramené à un coup léger : charge trop courte"));
		bHeavy = false;
	}
	ServerChargeStart = -1.f;
	// Cadence : un coup par AttackInterval (marge pour la gigue du réseau).
	if (Now - LastMeleeServerTime < Weapon->AttackInterval * 0.7f)
	{
		UE_LOG(LogSelva, Verbose, TEXT("[Combat] Coup refusé : trop rapide"));
		return 0.f;
	}
	// Portée : le point touché est à l'allonge des yeux (marge de latence) et sur la cible.
	FVector Eye, Aim;
	GetEye(Eye, Aim);
	const FBox Bounds = Target->GetComponentsBoundingBox(false, true);
	if (FVector::Dist(Eye, ImpactPoint) > Weapon->MeleeRange + 150.f
		|| (Bounds.IsValid && Bounds.ComputeSquaredDistanceToPoint(ImpactPoint) > FMath::Square(60.f)))
	{
		UE_LOG(LogSelva, Log, TEXT("[Combat] Coup refusé : %s hors de portée (%.0f cm)"), *Target->GetName(), FVector::Dist(Eye, ImpactPoint));
		return 0.f;
	}
	// Balayage revérifié : dans l'axe de la visée, sans mur entre les deux.
	if (!ServerValidateSweep(Target, Eye, Aim, ImpactPoint))
	{
		UE_LOG(LogSelva, Log, TEXT("[Combat] Coup refusé : %s hors de l'axe ou derrière un obstacle"), *Target->GetName());
		return 0.f;
	}
	const float StaminaCost = Weapon->StaminaCost * (bHeavy ? Weapon->HeavyStaminaMult : 1.f);
	if (USelvaSurvivalComponent* Survival = GetSurvival())
	{
		if (!Survival->ConsumeStamina(StaminaCost))
		{
			Client_Message(TEXT("Trop épuisé pour frapper"));
			return 0.f;
		}
	}
	// Combo : des coups légers enchaînés vite montent en puissance (1, 2, 3, puis on recommence).
	const bool bChain = !bHeavy && !bLastMeleeHeavy && Now - LastMeleeServerTime <= Weapon->AttackInterval * ComboWindow;
	ComboIndex = bChain ? (ComboIndex + 1) % FMath::Max(ComboDamage.Num(), 1) : 0;
	const float Mult = bHeavy ? Weapon->HeavyDamageMult : (ComboDamage.IsValidIndex(ComboIndex) ? ComboDamage[ComboIndex] : 1.f);
	LastMeleeServerTime = Now;
	bLastMeleeHeavy = bHeavy;

	const FVector Direction = (ImpactPoint - Eye).GetSafeNormal();
	FHitResult Hit(Target, HitComponent, ImpactPoint, -Direction);
	Hit.BoneName = BoneName;
	Hit.TraceStart = Eye;
	Hit.TraceEnd = ImpactPoint;
	// Compétence Force.
	const USelvaSkillsComponent* Skills = USelvaSkillsComponent::Get(Pawn);
	const float Damage = Weapon->MeleeDamage * Mult * (Skills ? Skills->GetMeleeFactor() : 1.f);
	const TSubclassOf<UDamageType> DamageType = bHeavy ? USelvaHeavyDamageType::StaticClass() : UDamageType::StaticClass();
	const float Applied = UGameplayStatics::ApplyPointDamage(Target, Damage, Direction, Hit, Pawn->GetController(), Pawn, DamageType);
	if (bHeavy)
	{
		USelvaPoiseComponent::ApplyKnockback(Target, Direction, Weapon->HeavyKnockback);
	}
	UE_LOG(LogSelva, Log, TEXT("[Combat] %s frappe %s avec %s : %s, %.0f dégâts (os %s)"), *Pawn->GetName(), *Target->GetName(),
		*Weapon->DisplayName.ToString(), bHeavy ? TEXT("coup chargé") : *FString::Printf(TEXT("coup %d du combo"), ComboIndex + 1), Damage, *BoneName.ToString());
	ServerWear(EquippedItemId, bHeavy ? 2 : 1);
	PlaySoundForAll(SelvaSound::ImpactKeyFor(Target, HitComponent), ImpactPoint);
	// Un coup porté s'entend (15 m) : les Greffés viennent voir.
	SelvaAI::ReportNoise(Pawn, ImpactPoint, 1.f, TAG_SelvaNoise_Impact, 1500.f);
	NotifyHit(Target, bHeavy);
	return Applied;
}

bool USelvaCombatComponent::ServerValidateSweep(const AActor* Target, const FVector& Eye, const FVector& Aim, const FVector& ImpactPoint) const
{
	const FVector ToPoint = ImpactPoint - Eye;
	const float Distance = ToPoint.Size();
	if (Distance > 1.f && !Aim.IsNearlyZero())
	{
		const float Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(ToPoint / Distance, Aim.GetSafeNormal()), -1.f, 1.f)));
		if (Angle > MaxHitAngle)
		{
			return false;
		}
	}
	// Vue dégagée : rien de solide entre les yeux et le point touché (25 cm de tolérance au bout).
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaMeleeCheck), false, GetOwner());
	Params.AddIgnoredActor(Target);
	TArray<FHitResult> Blocks;
	GetWorld()->LineTraceMultiByChannel(Blocks, Eye, ImpactPoint, ECC_Visibility, Params);
	for (const FHitResult& Block : Blocks)
	{
		const AActor* Actor = Block.GetActor();
		if (Actor && (Actor->IsA<ASelvaArrow>() || Actor->IsA<ASelvaItemPickup>() || Actor->GetAttachParentActor() == Target))
		{
			continue;
		}
		if (Block.bBlockingHit && Block.Distance < Distance - 25.f)
		{
			return false;
		}
	}
	return true;
}

void USelvaCombatComponent::NotifyHit(AActor* Target, bool bHeavy)
{
	Client_HitConfirm(ASelvaArrow::IsTargetDown(Target), bHeavy);
}

void USelvaCombatComponent::RequestSkin(ASelvaAnimal* Animal)
{
	if (Animal && Animal->IsDead() && !Animal->IsSkinned())
	{
		Server_Skin(Animal);
	}
}

void USelvaCombatComponent::Server_Skin_Implementation(ASelvaAnimal* Animal)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	const USelvaSurvivalComponent* Survival = Pawn ? Pawn->FindComponentByClass<USelvaSurvivalComponent>() : nullptr;
	if (!IsValid(Animal) || !Pawn || (Survival && Survival->IsDead()))
	{
		return;
	}
	// E maintenu : le serveur chronomètre lui-même le dépeçage (marge pour la latence).
	const float Now = GetWorld()->GetTimeSeconds();
	if (ServerSkinTarget.Get() != Animal || ServerSkinStart < 0.f || Now - ServerSkinStart < SkinHoldTime - 0.4f)
	{
		UE_LOG(LogSelva, Log, TEXT("[Chasse] %s : dépeçage refusé (E pas maintenu assez longtemps)"), *Pawn->GetName());
		Client_Message(TEXT("Maintiens E pour dépecer"));
		return;
	}
	ServerSkinTarget = nullptr;
	ServerSkinStart = -1.f;
	bool bOk = false;
	const FString Text = Animal->ServerSkin(Pawn, bOk);
	if (ASelvaCharacter* Me = Cast<ASelvaCharacter>(Pawn); Me && bOk)
	{
		Me->PlayBodyGesture(ESelvaBodyGesture::Gather);
	}
	UE_LOG(LogSelva, Log, TEXT("[Chasse] %s demande à dépecer %s : %s"), *Pawn->GetName(), *Animal->GetName(), Text.IsEmpty() ? TEXT("rien") : *Text);
	if (!Text.IsEmpty())
	{
		Client_Message(Text);
	}
}

void USelvaCombatComponent::Client_HitConfirm_Implementation(bool bKilled, bool bHeavy)
{
	LastHitTime = GetWorld()->GetTimeSeconds();
	bLastHitKill = bKilled;
	// Arrêt sur image (provisoire) : le geste du coup marque un temps à l'impact.
	HitStopUntil = LastHitTime + HitStopDuration * (bHeavy ? 2.f : 1.f);
}

void USelvaCombatComponent::PlaySoundForAll(FName Key, const FVector& Location, bool bPredictedByOwner)
{
	SelvaSound::PlayAtAll(this, Key, Location, bPredictedByOwner ? Cast<APawn>(GetOwner()) : nullptr);
}

void USelvaCombatComponent::ModifySwing(FVector& WindUpLocation, FRotator& WindUpRotation, FVector& StrikeLocation, FRotator& StrikeRotation) const
{
	if (EquippedItemId == SelvaItems::Ids::Spear)
	{
		// Estoc : la main recule puis pousse droit devant, sans tourner le poignet.
		WindUpLocation = ThrustWindUpLocation;
		StrikeLocation = ThrustStrikeLocation;
		WindUpRotation = FRotator::ZeroRotator;
		StrikeRotation = FRotator::ZeroRotator;
	}
}

bool USelvaCombatComponent::GetLeftHandOverride(FVector& OutLocation) const
{
	const USelvaCraftingComponent* Crafting = GetOwner()->FindComponentByClass<USelvaCraftingComponent>();
	if (Crafting && Crafting->IsTorchLit())
	{
		OutLocation = TorchHandLocation;
		return true;
	}
	if (IsLighterOn())
	{
		OutLocation = LighterHandLocation;
		return true;
	}
	return false;
}

void USelvaCombatComponent::SetLighterOn(bool bOn)
{
	if (GetOwner()->HasAuthority() && bLighterOn != bOn)
	{
		bLighterOn = bOn;
		GetOwner()->ForceNetUpdate();
	}
}

bool USelvaCombatComponent::IsLighterOn() const
{
	const USelvaCraftingComponent* Crafting = GetOwner()->FindComponentByClass<USelvaCraftingComponent>();
	return bLighterOn && !(Crafting && Crafting->IsTorchLit());
}

float USelvaCombatComponent::GetBowPose(FVector& OutLocation) const
{
	OutLocation = BowDrawLocation;
	return bDrawing ? FMath::SmoothStep(0.f, 1.f, GetDrawPct()) : 0.f;
}

// ---------------------------------------------------------------------------------------
// Arc
// ---------------------------------------------------------------------------------------

FName USelvaCombatComponent::GetNextArrowId() const
{
	// Flèches ordinaires d'abord : on garde les flèches en os, plus fortes.
	const USelvaInventoryComponent* Inventory = GetInventory();
	if (!Inventory)
	{
		return NAME_None;
	}
	if (Inventory->CountOf(SelvaItems::Ids::Arrow) > 0)
	{
		return SelvaItems::Ids::Arrow;
	}
	return Inventory->CountOf(SelvaItems::Ids::BoneArrow) > 0 ? SelvaItems::Ids::BoneArrow : NAME_None;
}

int32 USelvaCombatComponent::GetArrowCount() const
{
	const USelvaInventoryComponent* Inventory = GetInventory();
	return Inventory ? Inventory->CountOf(SelvaItems::Ids::Arrow) + Inventory->CountOf(SelvaItems::Ids::BoneArrow) : 0;
}

float USelvaCombatComponent::GetDrawPct() const
{
	return bDrawing ? FMath::Clamp((GetWorld()->GetTimeSeconds() - DrawStartLocal) / FMath::Max(FullDrawTime, 0.1f), 0.f, 1.f) : 0.f;
}

bool USelvaCombatComponent::HandlePrimaryPressed()
{
	if (!IsBowEquipped())
	{
		// Corps à corps : on charge tant que le clic est maintenu ; le coup part au relâchement.
		const USelvaItemDefinition* Weapon = GetWeapon();
		if (!Weapon || Weapon->WeaponKind != ESelvaWeaponKind::Melee)
		{
			return false;
		}
		if (!IsOwnerAlive() || bBlocking)
		{
			return true;
		}
		if (!EquippedItemId.IsNone() && IsBroken(EquippedItemId))
		{
			ShowMessage(FString::Printf(TEXT("%s est cassé : Q pour le réparer"), *Weapon->DisplayName.ToString()));
			return true;
		}
		bCharging = true;
		ChargeStartLocal = GetWorld()->GetTimeSeconds();
		Server_BeginCharge();
		return true;
	}
	if (!IsOwnerAlive())
	{
		return true;
	}
	if (GetArrowCount() <= 0)
	{
		ShowMessage(TEXT("Plus de flèches"));
		return true;
	}
	bDrawing = true;
	DrawStartLocal = GetWorld()->GetTimeSeconds();
	SelvaSound::PlayAt(this, TEXT("Arc.Bande"), GetOwner()->GetActorLocation());
	Server_BeginDraw();
	return true;
}

void USelvaCombatComponent::HandlePrimaryReleased()
{
	if (bCharging)
	{
		// Relâché tôt : coup léger ; après HeavyChargeTime : coup chargé.
		const bool bHeavy = GetChargePct() >= 1.f;
		bCharging = false;
		bPendingHeavy = bHeavy;
		if (ASelvaCharacter* Character = Cast<ASelvaCharacter>(GetOwner()))
		{
			Character->StartMeleeSwing();
		}
		return;
	}
	if (!bDrawing)
	{
		return;
	}
	const float Pct = GetDrawPct();
	bDrawing = false;
	if (Pct < 0.15f)
	{
		return; // à peine bandé : on relâche la corde sans tirer
	}
	FVector Eye, Direction;
	GetEye(Eye, Direction);
	SelvaSound::PlayAt(this, TEXT("Arc.Relache"), Eye); // tout de suite chez le tireur ; les autres l'entendent par le serveur
	Server_FireArrow(Eye + Direction * 40.f, Direction);
}

void USelvaCombatComponent::Server_BeginDraw_Implementation()
{
	if (IsBowEquipped() && IsOwnerAlive())
	{
		ServerDrawStart = GetWorld()->GetTimeSeconds();
	}
}

void USelvaCombatComponent::Server_FireArrow_Implementation(FVector_NetQuantize Origin, FVector_NetQuantizeNormal Direction)
{
	const FString Error = ServerFire(Origin, Direction);
	if (!Error.IsEmpty())
	{
		Client_Message(Error);
	}
}

FString USelvaCombatComponent::ServerFire(const FVector& Origin, const FVector& Direction)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	USelvaInventoryComponent* Inventory = GetInventory();
	const float Now = GetWorld()->GetTimeSeconds();
	if (!Pawn || !Inventory || !IsBowEquipped() || !IsOwnerAlive() || ServerDrawStart < 0.f || Now - LastShotServerTime < 0.3f)
	{
		return FString();
	}
	if (USelvaEquipmentComponent::IsUnderwater(Pawn))
	{
		return TEXT("Sous l'eau, seul le fusil-harpon fonctionne");
	}
	if (IsBroken(EquippedItemId))
	{
		return TEXT("Arc cassé : Q pour le réparer");
	}
	// Le départ de la flèche doit être aux yeux du tireur (marge de latence).
	FVector Eye, Aim;
	GetEye(Eye, Aim);
	if (FVector::Dist(Origin, Eye) > 250.f)
	{
		UE_LOG(LogSelva, Log, TEXT("[Combat] Tir refusé : départ trop loin des yeux (%.0f cm)"), FVector::Dist(Origin, Eye));
		return FString();
	}
	const FName ArrowId = GetNextArrowId();
	const USelvaItemDefinition* ArrowDef = SelvaItems::Find(ArrowId);
	if (!ArrowDef)
	{
		return TEXT("Plus de flèches");
	}
	const USelvaItemDefinition* Bow = GetWeapon();
	if (USelvaSurvivalComponent* Survival = Pawn->FindComponentByClass<USelvaSurvivalComponent>())
	{
		if (Bow && !Survival->ConsumeStamina(Bow->StaminaCost))
		{
			return TEXT("Trop épuisé pour bander l'arc");
		}
	}
	if (!Inventory->RemoveItem(ArrowId, 1))
	{
		return TEXT("Plus de flèches");
	}
	// Compétence Chance : la flèche n'est parfois pas usée.
	if (USelvaSkillsComponent::RollLuckFor(Pawn))
	{
		Inventory->AddItem(ArrowId, 1);
	}
	// Tension mesurée par le serveur (+0,1 s pour la latence).
	const float Draw = FMath::Clamp((Now - ServerDrawStart + 0.1f) / FMath::Max(FullDrawTime, 0.1f), 0.15f, 1.f);
	ServerDrawStart = -1.f;
	LastShotServerTime = Now;

	FActorSpawnParameters Params;
	Params.Owner = Pawn;
	Params.Instigator = Pawn;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector Dir = Direction.GetSafeNormal();
	ASelvaArrow* Arrow = GetWorld()->SpawnActor<ASelvaArrow>(ASelvaArrow::StaticClass(), Origin, Dir.Rotation(), Params);
	if (!Arrow)
	{
		Inventory->AddItem(ArrowId, 1);
		return FString();
	}
	// Arc à poulies : flèches plus rapides et plus fortes, presque toujours retrouvées, tir silencieux.
	const float Power = Bow ? FMath::Max(Bow->BowPower, 0.1f) : 1.f;
	const float Speed = FMath::Lerp(MinArrowSpeed, ArrowSpeed, Draw) * Power;
	const float Damage = ArrowDef->ProjectileDamage * FMath::Lerp(0.35f, 1.f, Draw) * Power;
	Arrow->Launch(Dir, Speed, Damage, ArrowId, Bow && Bow->ArrowRecoverChance > 0.f ? Bow->ArrowRecoverChance : ArrowRecoverChance);
	if (Power <= 1.f)
	{
		PlaySoundForAll(TEXT("Arc.Relache"), Origin, /*bPredictedByOwner*/ true);
	}
	ServerWear(EquippedItemId, 1);
	UE_LOG(LogSelva, Log, TEXT("[Combat] %s tire : %s, tension %.0f %%, %.0f cm/s, %.0f dégâts"), *Pawn->GetName(),
		*ArrowDef->DisplayName.ToString(), Draw * 100.f, Speed, Damage);
	return FString();
}

// ---------------------------------------------------------------------------------------
// Combat approfondi : charge, parade, esquive, usure, flèches, dépeçage maintenu
// ---------------------------------------------------------------------------------------

USelvaPoiseComponent* USelvaCombatComponent::GetPoise() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<USelvaPoiseComponent>() : nullptr;
}

USelvaSurvivalComponent* USelvaCombatComponent::GetSurvival() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<USelvaSurvivalComponent>() : nullptr;
}

float USelvaCombatComponent::GetChargePct() const
{
	return bCharging ? FMath::Clamp((GetWorld()->GetTimeSeconds() - ChargeStartLocal) / FMath::Max(HeavyChargeTime, 0.05f), 0.f, 1.f) : 0.f;
}

bool USelvaCombatComponent::IsInHitStop() const
{
	return GetWorld() && GetWorld()->GetTimeSeconds() < HitStopUntil;
}

void USelvaCombatComponent::Server_BeginCharge_Implementation()
{
	const USelvaItemDefinition* Weapon = GetWeapon();
	if (Weapon && Weapon->WeaponKind == ESelvaWeaponKind::Melee && IsOwnerAlive())
	{
		ServerChargeStart = GetWorld()->GetTimeSeconds();
	}
}

// --- Parade ------------------------------------------------------------------------------

bool USelvaCombatComponent::HandleSecondaryPressed()
{
	const USelvaItemDefinition* Weapon = GetWeapon();
	if (!Weapon || Weapon->WeaponKind != ESelvaWeaponKind::Melee || !IsOwnerAlive())
	{
		return false;
	}
	bCharging = false; // la garde annule la charge
	if (GetOwner()->HasAuthority())
	{
		ServerSetBlocking(true);
	}
	else
	{
		Server_SetBlocking(true);
	}
	return true;
}

void USelvaCombatComponent::HandleSecondaryReleased()
{
	if (GetOwner()->HasAuthority())
	{
		ServerSetBlocking(false);
	}
	else
	{
		Server_SetBlocking(false);
	}
}

void USelvaCombatComponent::Server_SetBlocking_Implementation(bool bWants)
{
	ServerSetBlocking(bWants);
}

bool USelvaCombatComponent::ServerSetBlocking(bool bWants)
{
	if (!GetOwner()->HasAuthority())
	{
		return bBlocking;
	}
	const bool bWas = bBlocking;
	if (!bWants)
	{
		bBlocking = false;
	}
	else
	{
		const USelvaItemDefinition* Weapon = GetWeapon();
		const USelvaPoiseComponent* Poise = GetPoise();
		const USelvaSurvivalComponent* Survival = GetSurvival();
		const float Now = GetWorld()->GetTimeSeconds();
		if (!Weapon || Weapon->WeaponKind != ESelvaWeaponKind::Melee || !IsOwnerAlive() || (Poise && Poise->IsStaggered())
			|| (!EquippedItemId.IsNone() && IsBroken(EquippedItemId)))
		{
			bBlocking = false;
		}
		else if (Now < GuardBrokenUntil)
		{
			bBlocking = false;
			Client_Message(TEXT("Garde brisée : impossible de parer"));
		}
		else if (Survival && Survival->GetStamina() <= 1.f)
		{
			bBlocking = false;
			Client_Message(TEXT("Trop épuisé pour parer"));
		}
		else
		{
			bBlocking = true;
		}
	}
	if (bWas != bBlocking)
	{
		GetOwner()->ForceNetUpdate();
	}
	return bBlocking;
}

float USelvaCombatComponent::FriendlyFireDamage(float Damage, const USelvaCombatComponent* AttackerCombat)
{
	if (!AttackerCombat)
	{
		return Damage * 0.35f;
	}
	return AttackerCombat->bFriendlyFire ? Damage * AttackerCombat->FriendlyFireScale : 0.f;
}

bool USelvaCombatComponent::IsInvulnerable() const
{
	return GetWorld() && GetWorld()->GetTimeSeconds() < InvulnerableUntil;
}

float USelvaCombatComponent::ModifyIncomingDamage(float Damage, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser, bool& bOutBlocked)
{
	bOutBlocked = false;
	APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !Pawn->HasAuthority() || Damage <= 0.f)
	{
		return Damage;
	}
	// Esquive : invulnérable pendant le bond.
	if (IsInvulnerable())
	{
		UE_LOG(LogSelva, Log, TEXT("[Combat] %s esquive un coup de %.0f"), *Pawn->GetName(), Damage);
		return 0.f;
	}
	// Tir ami : un autre joueur fait moins mal (ou rien si désactivé chez lui).
	const APawn* Attacker = EventInstigator ? EventInstigator->GetPawn() : nullptr;
	if (!Attacker && DamageCauser)
	{
		Attacker = Cast<APawn>(DamageCauser) ? Cast<APawn>(DamageCauser) : DamageCauser->GetInstigator();
	}
	if (Attacker && Attacker != Pawn && SelvaAI::IsSurvivorPawn(Attacker)) // joueur ou compagnon IA
	{
		Damage = FriendlyFireDamage(Damage, Attacker->FindComponentByClass<USelvaCombatComponent>());
		if (Damage <= 0.f)
		{
			return 0.f;
		}
	}
	// Parade : coup de face, pas le feu.
	const bool bFire = DamageEvent.DamageTypeClass && DamageEvent.DamageTypeClass->IsChildOf(USelvaFireDamageType::StaticClass());
	const AActor* Source = DamageCauser ? DamageCauser : Attacker;
	const USelvaItemDefinition* Weapon = GetWeapon();
	if (!bBlocking || bFire || !Source || !Weapon)
	{
		return Damage;
	}
	const FVector ToSource = (Source->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D();
	const FVector Facing = FRotator(0.f, Pawn->GetBaseAimRotation().Yaw, 0.f).Vector();
	if (FVector::DotProduct(Facing, ToSource) < BlockMinDot)
	{
		return Damage; // dans le dos ou sur le flanc : la garde ne couvre pas
	}
	USelvaSurvivalComponent* Survival = GetSurvival();
	USelvaPoiseComponent* Poise = GetPoise();
	const float Absorbed = Damage * FMath::Clamp(Weapon->BlockReduction, 0.f, 1.f);
	const float Cost = Absorbed * BlockStaminaPerDamage;
	if (!Survival || Survival->ConsumeStamina(Cost))
	{
		bOutBlocked = true;
		if (Poise)
		{
			Poise->ServerPlayReaction(ESelvaHitReaction::Blocked, -ToSource);
		}
		ServerWear(EquippedItemId, 1);
		PlaySoundForAll(TEXT("Melee.Blocage"), Pawn->GetActorLocation() + ToSource * 60.f);
		UE_LOG(LogSelva, Log, TEXT("[Combat] %s pare : %.0f arrêtés sur %.0f (endurance -%.0f)"), *Pawn->GetName(), Absorbed, Damage, Cost);
		return Damage - Absorbed;
	}
	// Plus assez d'endurance : garde brisée, le coup passe en entier et on vacille.
	Survival->ConsumeStamina(Survival->GetStamina());
	bBlocking = false;
	GuardBrokenUntil = GetWorld()->GetTimeSeconds() + GuardBreakLockout;
	if (Poise)
	{
		Poise->ServerPlayReaction(ESelvaHitReaction::GuardBreak, -ToSource, GuardBreakStagger);
	}
	GetOwner()->ForceNetUpdate();
	PlaySoundForAll(TEXT("Melee.GardeBrisee"), Pawn->GetActorLocation() + ToSource * 60.f);
	Client_Message(TEXT("Garde brisée !"));
	UE_LOG(LogSelva, Log, TEXT("[Combat] %s : garde brisée (%.0f dégâts)"), *Pawn->GetName(), Damage);
	bOutBlocked = true; // le vacillement de garde brisée remplace la perte d'équilibre
	return Damage;
}

// --- Esquive -----------------------------------------------------------------------------

void USelvaCombatComponent::RequestDodge(const FVector& WorldDirection)
{
	if (!IsOwnerAlive())
	{
		return;
	}
	const FVector Dir = WorldDirection.GetSafeNormal2D();
	if (GetOwner()->HasAuthority())
	{
		ServerDodge(Dir);
	}
	else
	{
		Server_Dodge(Dir);
	}
}

void USelvaCombatComponent::Server_Dodge_Implementation(FVector_NetQuantizeNormal Direction)
{
	ServerDodge(Direction);
}

bool USelvaCombatComponent::ServerDodge(const FVector& Direction)
{
	ACharacter* Character = Cast<ACharacter>(GetOwner());
	if (!Character || !Character->HasAuthority() || !IsOwnerAlive())
	{
		return false;
	}
	if (const USelvaPoiseComponent* Poise = GetPoise(); Poise && Poise->IsStaggered())
	{
		return false;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	const UCharacterMovementComponent* Move = Character->GetCharacterMovement();
	if (Now - LastDodgeServerTime < DodgeCooldown || !Move || !Move->IsMovingOnGround())
	{
		return false;
	}
	FVector Dir = Direction.GetSafeNormal2D();
	if (Dir.IsNearlyZero())
	{
		Dir = -FRotator(0.f, Character->GetBaseAimRotation().Yaw, 0.f).Vector(); // en arrière
	}
	if (USelvaSurvivalComponent* Survival = GetSurvival())
	{
		if (!Survival->ConsumeStamina(DodgeStaminaCost))
		{
			Client_Message(TEXT("Trop épuisé pour esquiver"));
			return false;
		}
	}
	LastDodgeServerTime = Now;
	InvulnerableUntil = Now + DodgeIFrames;
	bBlocking = false;
	bCharging = false;
	Character->LaunchCharacter(Dir * DodgeSpeed + FVector(0.f, 0.f, 160.f), true, true);
	PlaySoundForAll(TEXT("Esquive"), Character->GetActorLocation());
	GetOwner()->ForceNetUpdate();
	UE_LOG(LogSelva, Log, TEXT("[Combat] %s esquive vers %s"), *Character->GetName(), *Dir.ToCompactString());
	return true;
}

// --- Usure -------------------------------------------------------------------------------

void USelvaCombatComponent::RestoreWeaponWear(const TArray<FSelvaWeaponWear>& Saved)
{
	const USelvaInventoryComponent* Inventory = GetInventory();
	if (!GetOwner()->HasAuthority() || !Inventory)
	{
		return;
	}
	WeaponWear.Reset();
	for (const FSelvaWeaponWear& Wear : Saved)
	{
		const int32 Max = GetMaxDurability(Wear.ItemId);
		if (Max > 0 && Wear.Used > 0 && Inventory->CountOf(Wear.ItemId) > 0 && !FindWear(Wear.ItemId))
		{
			FSelvaWeaponWear& Added = WeaponWear.Add_GetRef(Wear);
			Added.Used = FMath::Min(Max, Wear.Used);
		}
	}
	GetOwner()->ForceNetUpdate();
}

FSelvaWeaponWear* USelvaCombatComponent::FindWear(FName ItemId)
{
	return WeaponWear.FindByPredicate([ItemId](const FSelvaWeaponWear& Wear) { return Wear.ItemId == ItemId; });
}

const FSelvaWeaponWear* USelvaCombatComponent::FindWear(FName ItemId) const
{
	return WeaponWear.FindByPredicate([ItemId](const FSelvaWeaponWear& Wear) { return Wear.ItemId == ItemId; });
}

int32 USelvaCombatComponent::GetMaxDurability(FName ItemId) const
{
	const USelvaItemDefinition* Def = ItemId.IsNone() ? nullptr : SelvaItems::Find(ItemId);
	return Def ? Def->MaxDurability : 0;
}

int32 USelvaCombatComponent::GetDurability(FName ItemId) const
{
	const int32 Max = GetMaxDurability(ItemId);
	if (Max <= 0)
	{
		return -1;
	}
	const FSelvaWeaponWear* Wear = FindWear(ItemId);
	return FMath::Max(0, Max - (Wear ? Wear->Used : 0));
}

bool USelvaCombatComponent::IsBroken(FName ItemId) const
{
	return GetDurability(ItemId) == 0;
}

void USelvaCombatComponent::ServerWear(FName ItemId, int32 Amount)
{
	USelvaInventoryComponent* Inventory = GetInventory();
	const int32 Max = GetMaxDurability(ItemId);
	if (!GetOwner()->HasAuthority() || Max <= 0 || Amount <= 0 || !Inventory || Inventory->CountOf(ItemId) <= 0)
	{
		return;
	}
	FSelvaWeaponWear* Wear = FindWear(ItemId);
	if (!Wear)
	{
		Wear = &WeaponWear.AddDefaulted_GetRef();
		Wear->ItemId = ItemId;
	}
	if (Wear->Used >= Max)
	{
		return;
	}
	Wear->Used = FMath::Min(Max, Wear->Used + Amount);
	GetOwner()->ForceNetUpdate();
	if (Wear->Used < Max)
	{
		return;
	}
	const USelvaItemDefinition* Def = SelvaItems::Find(ItemId);
	const FString Name = Def ? Def->DisplayName.ToString() : ItemId.ToString();
	UE_LOG(LogSelva, Log, TEXT("[Combat] %s : %s cassé"), *GetOwner()->GetName(), *Name);
	if (Inventory->CountOf(ItemId) > 1)
	{
		// Une autre du même type dans le sac : on jette la cassée, on prend la suivante.
		Wear->Used = 0;
		Inventory->RemoveItem(ItemId, 1); // Wear n'est plus sûr après (OnInventoryChanged)
		Client_Message(FString::Printf(TEXT("%s s'est cassé : tu prends le suivant"), *Name));
		return;
	}
	if (EquippedItemId == ItemId)
	{
		ServerEquip(NAME_None);
	}
	const USelvaItemDefinition* Repair = Def ? SelvaItems::Find(Def->RepairItem) : nullptr;
	Client_Message(Repair ? FString::Printf(TEXT("%s est cassé. Q pour le réparer (%d × %s)"), *Name, Def->RepairCount, *Repair->DisplayName.ToString())
		: FString::Printf(TEXT("%s est cassé"), *Name));
}

FString USelvaCombatComponent::ServerRepair(FName ItemId, bool& bOutOk)
{
	bOutOk = false;
	USelvaInventoryComponent* Inventory = GetInventory();
	const USelvaItemDefinition* Def = SelvaItems::Find(ItemId);
	if (!GetOwner()->HasAuthority() || !Inventory || !Def)
	{
		return FString();
	}
	const FString Name = Def->DisplayName.ToString();
	const FSelvaWeaponWear* Wear = FindWear(ItemId);
	if (Def->MaxDurability <= 0 || !Wear || Wear->Used <= 0)
	{
		return FString::Printf(TEXT("%s est en bon état"), *Name);
	}
	const USelvaItemDefinition* Material = SelvaItems::Find(Def->RepairItem);
	if (!Material)
	{
		return FString::Printf(TEXT("%s ne se répare pas"), *Name);
	}
	const int32 Need = FMath::Max(1, Def->RepairCount);
	if (Inventory->CountOf(Def->RepairItem) < Need)
	{
		return FString::Printf(TEXT("Pour réparer %s : %d × %s"), *Name, Need, *Material->DisplayName.ToString());
	}
	Inventory->RemoveItem(Def->RepairItem, Need);
	if (FSelvaWeaponWear* Fresh = FindWear(ItemId)) // retrouvé : le tableau a pu bouger
	{
		Fresh->Used = 0;
	}
	GetOwner()->ForceNetUpdate();
	bOutOk = true;
	UE_LOG(LogSelva, Log, TEXT("[Combat] %s répare %s"), *GetOwner()->GetName(), *Name);
	return FString::Printf(TEXT("%s réparé"), *Name);
}

// --- Flèches plantées et dépeçage maintenu -----------------------------------------------

void USelvaCombatComponent::RequestRecoverArrow(ASelvaArrow* Arrow)
{
	if (Arrow && Arrow->IsRecoverable())
	{
		Server_RecoverArrow(Arrow);
	}
}

void USelvaCombatComponent::Server_RecoverArrow_Implementation(ASelvaArrow* Arrow)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !IsValid(Arrow) || !IsOwnerAlive() || FVector::Dist(Pawn->GetActorLocation(), Arrow->GetActorLocation()) > 450.f)
	{
		return;
	}
	if (!Arrow->ServerRecover(Pawn))
	{
		Client_Message(TEXT("Trop chargé"));
	}
}

void USelvaCombatComponent::BeginSkinHold(ASelvaAnimal* Animal)
{
	if (!Animal || !Animal->IsDead() || Animal->IsSkinned() || !IsOwnerAlive())
	{
		return;
	}
	SkinTarget = Animal;
	SkinStartLocal = GetWorld()->GetTimeSeconds();
	Server_BeginSkin(Animal);
}

void USelvaCombatComponent::CancelSkinHold()
{
	SkinTarget = nullptr;
}

float USelvaCombatComponent::GetSkinProgress() const
{
	return SkinTarget.IsValid() ? FMath::Clamp((GetWorld()->GetTimeSeconds() - SkinStartLocal) / FMath::Max(SkinHoldTime, 0.1f), 0.f, 1.f) : 0.f;
}

void USelvaCombatComponent::Server_BeginSkin_Implementation(ASelvaAnimal* Animal)
{
	if (IsValid(Animal) && Animal->IsDead() && !Animal->IsSkinned())
	{
		ServerSkinTarget = Animal;
		ServerSkinStart = GetWorld()->GetTimeSeconds();
	}
}

// ---------------------------------------------------------------------------------------
// Messages
// ---------------------------------------------------------------------------------------

void USelvaCombatComponent::Client_Message_Implementation(const FString& Text)
{
	ShowMessage(Text);
}

void USelvaCombatComponent::ShowMessage(const FString& Text)
{
	Message = Text;
	MessageTime = GetWorld()->GetTimeSeconds();
}

FString USelvaCombatComponent::GetMessage() const
{
	return GetWorld()->GetTimeSeconds() - MessageTime < 2.5f ? Message : FString();
}

// ---------------------------------------------------------------------------------------
// Objet visible en main
// ---------------------------------------------------------------------------------------

void USelvaCombatComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	// Serveur : la garde tient tant qu'on a une arme de corps à corps et qu'on n'est pas déséquilibré ;
	// l'endurance ne remonte pas pendant ce temps.
	if (bBlocking && GetOwner()->HasAuthority())
	{
		const USelvaItemDefinition* Weapon = GetWeapon();
		const USelvaPoiseComponent* Poise = GetPoise();
		if (!IsOwnerAlive() || !Weapon || Weapon->WeaponKind != ESelvaWeaponKind::Melee || (Poise && Poise->IsStaggered()))
		{
			bBlocking = false;
			GetOwner()->ForceNetUpdate();
		}
		else if (USelvaSurvivalComponent* Survival = GetSurvival())
		{
			Survival->DelayStaminaRegen();
		}
	}
	// Joueur local : E maintenu sur une carcasse.
	if (!SkinTarget.IsExplicitlyNull())
	{
		ASelvaAnimal* Animal = SkinTarget.Get();
		if (!Animal || !Animal->IsDead() || Animal->IsSkinned() || !IsOwnerAlive()
			|| FVector::Dist(Animal->GetActorLocation(), GetOwner()->GetActorLocation()) > 500.f)
		{
			CancelSkinHold();
		}
		else if (GetSkinProgress() >= 1.f)
		{
			SkinTarget = nullptr;
			RequestSkin(Animal);
		}
	}
	if (GetOwner()->GetNetMode() == NM_DedicatedServer)
	{
		return; // rien à montrer
	}
	if (BuiltHeldId != EquippedItemId)
	{
		RefreshHeldVisual();
	}
	// Les racines suivent le réglage de la hache (modifiable en direct dans l'éditeur).
	if (FirstHeldRoot || BodyHeldRoot)
	{
		TArray<UMeshComponent*> Meshes;
		GetOwner()->GetComponents(Meshes);
		for (const UMeshComponent* Mesh : Meshes)
		{
			USceneComponent* Root = Mesh->GetFName() == TEXT("FirstPersonAxe") ? FirstHeldRoot.Get()
				: Mesh->GetFName() == TEXT("BodyAxe") ? BodyHeldRoot.Get() : nullptr;
			if (Root)
			{
				FTransform Transform = Mesh->GetRelativeTransform();
				Transform.SetScale3D(FVector::OneVector);
				Root->SetRelativeTransform(Transform);
			}
		}
	}
	UpdateTorchVisual();
	UpdateLighterVisual();
	UpdateSheathedSword();
}

// Bassin du personnage : l'épée pend sur la hanche gauche, poignée en avant, pointe vers l'arrière et le bas.
// Position = celle de la poignée (point HeldAt du modèle), réglable en jeu (commande « sheath »).
FTransform USelvaCombatComponent::SheathPose(FRotator(-28.f, 0.f, 0.f), FVector(6.f, -22.f, 8.f), FVector::OneVector);

void USelvaCombatComponent::UpdateSheathedSword()
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}
	if (Owner->HasAuthority())
	{
		const USelvaInventoryComponent* Inventory = GetInventory();
		bCarriesSword = Inventory && Inventory->CountOf(SelvaItems::Ids::TemplarSword) > 0;
	}
	const bool bWant = bCarriesSword && EquippedItemId != SelvaItems::Ids::TemplarSword && Owner->GetNetMode() != NM_DedicatedServer;
	if (!bWant)
	{
		if (SheathedSword)
		{
			if (USceneComponent* Hip = SheathedSword->GetAttachParent())
			{
				Hip->DestroyComponent();
			}
			SheathedSword->DestroyComponent();
			SheathedSword = nullptr;
		}
		return;
	}
	const FSelvaPropVisual* Visual = SelvaPropVisuals::Find(SelvaItems::Ids::TemplarSword);
	if (!Visual)
	{
		return;
	}
	// Maillage de l'épée au fourreau : lame le long de +Y (pommeau vers -Y), fourreau centré en X = 28,1,
	// attache de ceinture vers Y = -55. On met cette attache à l'origine, la pointe vers le bas (-Z) et le
	// plat contre la cuisse, puis SheathPose place l'ensemble dans le repère du personnage
	// (X devant, Y à droite, Z en haut).
	const FVector Attach(28.1f, -55.f, 0.f);
	const FTransform Pose = FTransform(-Attach) * FTransform(FRotator(0.f, 0.f, 90.f), FVector::ZeroVector, FVector(Visual->Scale))
		* FTransform(SheathPose.GetRotation(), SheathPose.GetLocation());
	if (SheathedSword)
	{
		SheathedSword->SetRelativeTransform(Pose);
		return;
	}
	const ACharacter* Character = Cast<ACharacter>(Owner);
	USceneComponent* Body = Character ? Character->GetMesh() : nullptr;
	if (!Body)
	{
		return;
	}
	USceneComponent* Hip = NewObject<USceneComponent>(Owner);
	Hip->SetupAttachment(Body, TEXT("pelvis"));
	Hip->RegisterComponent();
	// Le repère du bassin est tourné : on aligne Hip sur les axes du personnage au moment de l'accrocher.
	Hip->SetWorldRotation(Owner->GetActorRotation());
	SheathedSword = SelvaPropVisuals::AddModel(Hip, SelvaItems::Ids::TemplarSword, Pose, false);
	if (!SheathedSword)
	{
		Hip->DestroyComponent();
	}
}

void USelvaCombatComponent::UpdateLighterVisual()
{
	AActor* Owner = GetOwner();
	const bool bWant = IsLighterOn();
	if (bWant && !LighterRoot)
	{
		// Dans la main gauche : devant la caméra pour son porteur, à hauteur de hanche pour les autres.
		const APawn* Pawn = Cast<APawn>(Owner);
		const bool bFirstPerson = Pawn && Pawn->IsLocallyControlled();
		USceneComponent* Parent = Owner->GetRootComponent();
		FVector Base(40.f, -30.f, 35.f);
		if (bFirstPerson)
		{
			if (UCameraComponent* Camera = Owner->FindComponentByClass<UCameraComponent>())
			{
				Parent = Camera;
				Base = LighterHandLocation + FVector(2.f, 0.f, 6.f);
			}
		}
		LighterRoot = NewObject<USceneComponent>(Owner);
		LighterRoot->SetupAttachment(Parent);
		LighterRoot->SetRelativeLocation(Base);
		LighterRoot->RegisterComponent();
		// Vrai briquet (modèle tourné face au joueur, flamme au-dessus de la cheminée), sinon une forme.
		if (!SelvaPropVisuals::AddModel(LighterRoot, SelvaItems::Ids::Lighter, FTransform(FRotator(0.f, 90.f, 0.f), FVector(0.f, 0.f, -3.5f)), bFirstPerson))
		{
			AddShape(LighterRoot, SelvaShapes::CubePath, FVector::ZeroVector, FRotator::ZeroRotator, FVector(1.5f, 3.f, 5.5f), FLinearColor(0.8f, 0.2f, 0.1f), bFirstPerson);
		}
		LighterFlame = AddShape(LighterRoot, SelvaShapes::ConePath, FVector(0.f, 0.f, 4.5f), FRotator::ZeroRotator, FVector(1.2f, 1.2f, 3.f), FLinearColor(1.f, 0.6f, 0.15f), bFirstPerson);
		SelvaShapes::ApplyGhost(LighterFlame, FLinearColor(1.f, 0.6f, 0.15f), 0.8f);
		// La lumière, elle, se voit par tous (le porteur aussi : c'est elle qui éclaire).
		LighterLight = NewObject<UPointLightComponent>(Owner);
		LighterLight->SetupAttachment(LighterRoot);
		LighterLight->SetRelativeLocation(FVector(0.f, 0.f, 8.f));
		LighterLight->SetLightColor(FLinearColor(1.f, 0.62f, 0.3f));
		LighterLight->SetIntensityUnits(ELightUnits::Candelas);
		LighterLight->SetIntensity(LighterIntensity);
		LighterLight->SetAttenuationRadius(LighterRadius);
		LighterLight->SetCastShadows(false);
		LighterLight->RegisterComponent();
	}
	else if (!bWant && LighterRoot)
	{
		DestroyChildren(LighterRoot);
		LighterRoot->DestroyComponent();
		LighterRoot = nullptr;
		LighterLight = nullptr;
		LighterFlame = nullptr;
	}
	if (LighterLight)
	{
		// Petite flamme qui tremble.
		const float T = GetWorld()->GetTimeSeconds();
		LighterLight->SetIntensity(LighterIntensity * (0.88f + 0.08f * FMath::Sin(T * 21.f) + 0.04f * FMath::Sin(T * 47.f)));
		if (LighterFlame)
		{
			LighterFlame->SetRelativeScale3D(FVector(0.012f, 0.012f, 0.03f * (0.85f + 0.15f * FMath::Sin(T * 25.f))));
		}
	}
}

void USelvaCombatComponent::RefreshHeldVisual()
{
	AActor* Owner = GetOwner();
	BuiltHeldId = EquippedItemId;
	if (!Owner || Owner->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	// La hache de pompier n'est visible que quand rien d'autre n'est tenu.
	const bool bAxe = EquippedItemId.IsNone() || EquippedItemId == SelvaItems::Ids::Axe || bDebugAxeGhost;
	TArray<UMeshComponent*> Meshes;
	Owner->GetComponents(Meshes);
	USceneComponent* FirstParent = nullptr;
	USceneComponent* BodyParent = nullptr;
	for (UMeshComponent* Mesh : Meshes)
	{
		if (Mesh->GetFName() == TEXT("FirstPersonAxe"))
		{
			Mesh->SetVisibility(bAxe);
			FirstParent = Mesh->GetAttachParent();
		}
		else if (Mesh->GetFName() == TEXT("BodyAxe"))
		{
			Mesh->SetVisibility(bAxe);
			BodyParent = Mesh->GetAttachParent();
		}
	}
	if (!FirstParent)
	{
		FirstParent = Owner->FindComponentByClass<UPoseableMeshComponent>();
	}
	if (!BodyParent)
	{
		if (const ACharacter* Character = Cast<ACharacter>(Owner))
		{
			BodyParent = Character->GetMesh();
		}
	}

	auto Rebuild = [this, Owner](TObjectPtr<USceneComponent>& Root, USceneComponent* Parent, bool bFirstPerson)
	{
		if (Root)
		{
			DestroyChildren(Root);
		}
		else if (Parent)
		{
			Root = NewObject<USceneComponent>(Owner);
			Root->SetupAttachment(Parent, TEXT("hand_r"));
			Root->RegisterComponent();
		}
		if (Root)
		{
			BuildHeldShapes(Root, EquippedItemId, bFirstPerson);
		}
	};
	const APawn* Pawn = Cast<APawn>(Owner);
	if (Pawn && Pawn->IsLocallyControlled())
	{
		Rebuild(FirstHeldRoot, FirstParent, true);
	}
	Rebuild(BodyHeldRoot, BodyParent, false);
	if (bDebugAtelier)
	{
		ApplyAtelier();
	}
}

void USelvaCombatComponent::ApplyAtelier()
{
	// Atelier des prises : la vue subjective (bras et objet tenu) devient visible depuis la caméra
	// détachée de l'éditeur (F8), le corps est caché pour ne pas gêner.
	TArray<UPrimitiveComponent*> Prims;
	GetOwner()->GetComponents(Prims);
	for (UPrimitiveComponent* Prim : Prims)
	{
		if (Prim->bOnlyOwnerSee)
		{
			Prim->SetOnlyOwnerSee(false);
		}
		else if (Prim->bOwnerNoSee)
		{
			Prim->SetVisibility(false);
		}
	}
}

void USelvaCombatComponent::BuildHeldShapes(USceneComponent* Root, FName ItemId, bool bFirstPerson)
{
	using namespace SelvaItems;
	const TCHAR* Cyl = SelvaShapes::CylinderPath;
	const TCHAR* Cube = SelvaShapes::CubePath;
	const TCHAR* Sphere = SelvaShapes::SpherePath;
	const TCHAR* Cone = SelvaShapes::ConePath;
	const FRotator Up = FRotator::ZeroRotator;
	// Vrai modèle 3D s'il existe (SelvaPropVisuals), sinon les formes provisoires ci-dessous.
	if (SelvaPropVisuals::AddHeldModel(Root, ItemId, bFirstPerson))
	{
		return;
	}
	if (ItemId == Ids::Spear)
	{
		// Hampe de 2 m tenue au premier tiers, pointe de pierre liée par une liane.
		AddShape(Root, Cyl, HeldGrip + FVector(0.f, 0.f, 45.f), Up, FVector(3.5f, 3.5f, 200.f), HeldWood, bFirstPerson);
		AddShape(Root, Cone, HeldGrip + FVector(0.f, 0.f, 154.f), Up, FVector(6.f, 6.f, 18.f), HeldStone, bFirstPerson);
		AddShape(Root, Cyl, HeldGrip + FVector(0.f, 0.f, 143.f), Up, FVector(4.5f, 4.5f, 6.f), HeldVine, bFirstPerson);
	}
	else if (ItemId == Ids::Club)
	{
		AddShape(Root, Cyl, HeldGrip + FVector(0.f, 0.f, 14.f), Up, FVector(4.f, 4.f, 70.f), HeldWood, bFirstPerson);
		AddShape(Root, Sphere, HeldGrip + FVector(0.f, 0.f, 52.f), Up, FVector(12.f, 12.f, 16.f), HeldBone, bFirstPerson);
		AddShape(Root, Cyl, HeldGrip + FVector(4.f, 0.f, 50.f), FRotator(0.f, 0.f, 70.f), FVector(3.f, 3.f, 18.f), HeldBone, bFirstPerson);
		AddShape(Root, Cyl, HeldGrip + FVector(-4.f, 0.f, 56.f), FRotator(0.f, 0.f, -65.f), FVector(3.f, 3.f, 16.f), HeldBone, bFirstPerson);
	}
	else if (ItemId == Ids::StoneAxe)
	{
		AddShape(Root, Cyl, HeldGrip + FVector(0.f, 0.f, 8.f), Up, FVector(4.f, 4.f, 65.f), HeldWood, bFirstPerson);
		AddShape(Root, Cube, HeldGrip + FVector(7.f, 0.f, 34.f), Up, FVector(14.f, 4.f, 10.f), HeldStone, bFirstPerson);
		AddShape(Root, Cyl, HeldGrip + FVector(0.f, 0.f, 34.f), Up, FVector(5.f, 5.f, 7.f), HeldVine, bFirstPerson);
	}
	else if (ItemId == Ids::Knife)
	{
		AddShape(Root, Cyl, HeldGrip + FVector(0.f, 0.f, 2.f), Up, FVector(3.f, 3.f, 12.f), FLinearColor(0.1f, 0.1f, 0.1f), bFirstPerson);
		AddShape(Root, Cube, HeldGrip + FVector(1.f, 0.f, 17.f), Up, FVector(3.2f, 0.6f, 18.f), FLinearColor(0.7f, 0.72f, 0.75f), bFirstPerson);
	}
	else if (ItemId == Ids::Bow)
	{
		// Deux branches légèrement cintrées et la corde.
		AddShape(Root, Cyl, HeldGrip + FVector(-4.f, 0.f, 32.f), FRotator(10.f, 0.f, 0.f), FVector(3.f, 3.f, 66.f), HeldWood, bFirstPerson);
		AddShape(Root, Cyl, HeldGrip + FVector(-4.f, 0.f, -32.f), FRotator(-10.f, 0.f, 0.f), FVector(3.f, 3.f, 66.f), HeldWood, bFirstPerson);
		AddShape(Root, Cyl, HeldGrip + FVector(-14.f, 0.f, 0.f), Up, FVector(0.6f, 0.6f, 126.f), FLinearColor(0.85f, 0.8f, 0.65f), bFirstPerson);
		AddShape(Root, Cyl, HeldGrip, Up, FVector(4.5f, 4.5f, 10.f), HeldVine, bFirstPerson);
	}
	// --- Équipement (formes provisoires, USelvaEquipmentComponent) -----------------------------------
	// Repère de la main : +Z vers l'avant de l'outil (la tête de la hache), le long de l'avant-bras.
	const FLinearColor Metal(0.22f, 0.23f, 0.25f);
	const FLinearColor Black(0.08f, 0.08f, 0.08f);
	if (ItemId == Ids::CompoundBow)
	{
		// Branches courtes et noires, poulies aux bouts, câbles.
		AddShape(Root, Cyl, HeldGrip + FVector(-3.f, 0.f, 26.f), FRotator(14.f, 0.f, 0.f), FVector(3.f, 4.f, 52.f), Black, bFirstPerson);
		AddShape(Root, Cyl, HeldGrip + FVector(-3.f, 0.f, -26.f), FRotator(-14.f, 0.f, 0.f), FVector(3.f, 4.f, 52.f), Black, bFirstPerson);
		AddShape(Root, Cyl, HeldGrip + FVector(-9.f, 0.f, 50.f), FRotator(0.f, 0.f, 90.f), FVector(7.f, 7.f, 2.f), Metal, bFirstPerson);
		AddShape(Root, Cyl, HeldGrip + FVector(-9.f, 0.f, -50.f), FRotator(0.f, 0.f, 90.f), FVector(7.f, 7.f, 2.f), Metal, bFirstPerson);
		AddShape(Root, Cyl, HeldGrip + FVector(-14.f, 0.f, 0.f), Up, FVector(0.5f, 0.5f, 100.f), FLinearColor(0.85f, 0.8f, 0.65f), bFirstPerson);
	}
	else if (ItemId == Ids::TemplarSword)
	{
		// Poignée, garde en croix, longue lame droite.
		AddShape(Root, Cyl, HeldGrip + FVector(0.f, 0.f, -4.f), Up, FVector(3.f, 3.f, 18.f), FLinearColor(0.3f, 0.18f, 0.1f), bFirstPerson);
		AddShape(Root, Sphere, HeldGrip + FVector(0.f, 0.f, -14.f), Up, FVector(5.f, 5.f, 5.f), FLinearColor(0.7f, 0.6f, 0.3f), bFirstPerson);
		AddShape(Root, Cube, HeldGrip + FVector(0.f, 0.f, 7.f), Up, FVector(3.f, 22.f, 3.f), FLinearColor(0.7f, 0.6f, 0.3f), bFirstPerson);
		AddShape(Root, Cube, HeldGrip + FVector(0.f, 0.f, 52.f), Up, FVector(1.f, 5.f, 86.f), FLinearColor(0.78f, 0.79f, 0.82f), bFirstPerson);
	}
	else if (ItemId == Ids::HarpoonGun)
	{
		// Fût, crosse, harpon chargé le long du canon.
		AddShape(Root, Cyl, HeldGrip + FVector(0.f, 0.f, 30.f), Up, FVector(5.f, 5.f, 80.f), Metal, bFirstPerson);
		AddShape(Root, Cube, HeldGrip + FVector(-6.f, 0.f, -6.f), Up, FVector(10.f, 4.f, 14.f), Black, bFirstPerson);
		AddShape(Root, Cyl, HeldGrip + FVector(4.f, 0.f, 50.f), Up, FVector(1.f, 1.f, 100.f), FLinearColor(0.6f, 0.62f, 0.65f), bFirstPerson);
		AddShape(Root, Cone, HeldGrip + FVector(4.f, 0.f, 102.f), Up, FVector(2.5f, 2.5f, 6.f), FLinearColor(0.6f, 0.62f, 0.65f), bFirstPerson);
	}
	else if (ItemId == Ids::Flamethrower)
	{
		// Bidon en réservoir, tube, buse.
		AddShape(Root, Cyl, HeldGrip + FVector(-12.f, 0.f, 10.f), Up, FVector(12.f, 12.f, 30.f), FLinearColor(0.6f, 0.12f, 0.08f), bFirstPerson);
		AddShape(Root, Cyl, HeldGrip + FVector(0.f, 0.f, 40.f), Up, FVector(4.f, 4.f, 70.f), Metal, bFirstPerson);
		AddShape(Root, Cyl, HeldGrip + FVector(0.f, 0.f, 78.f), Up, FVector(6.f, 6.f, 8.f), Black, bFirstPerson);
	}
	else if (ItemId == Ids::Grapple)
	{
		// Rouleau de corde et crochet à trois branches.
		AddShape(Root, Cyl, HeldGrip, FRotator(0.f, 0.f, 90.f), FVector(14.f, 14.f, 8.f), FLinearColor(0.5f, 0.42f, 0.25f), bFirstPerson);
		AddShape(Root, Cyl, HeldGrip + FVector(0.f, 0.f, 20.f), Up, FVector(2.f, 2.f, 26.f), Metal, bFirstPerson);
		for (int32 Prong = 0; Prong < 3; ++Prong)
		{
			AddShape(Root, Cyl, HeldGrip + FVector(0.f, 0.f, 33.f), FRotator(35.f, Prong * 120.f, 0.f), FVector(1.5f, 1.5f, 12.f), Metal, bFirstPerson);
		}
	}
	else if (ItemId == Ids::Famas || ItemId == Ids::SniperRifle)
	{
		// Corps, canon, crosse (et lunette pour le fusil de précision).
		const bool bSniper = ItemId == Ids::SniperRifle;
		const float Length = bSniper ? 110.f : 75.f;
		AddShape(Root, Cube, HeldGrip + FVector(0.f, 0.f, Length * 0.25f), Up, FVector(5.f, 4.f, Length * 0.55f), bSniper ? FLinearColor(0.25f, 0.2f, 0.14f) : Black, bFirstPerson);
		AddShape(Root, Cyl, HeldGrip + FVector(2.f, 0.f, Length * 0.65f), Up, FVector(2.f, 2.f, Length * 0.5f), Metal, bFirstPerson);
		AddShape(Root, Cube, HeldGrip + FVector(-4.f, 0.f, -10.f), Up, FVector(7.f, 4.f, 22.f), Black, bFirstPerson);
		AddShape(Root, bSniper ? Cyl : Cube, HeldGrip + FVector(8.f, 0.f, Length * 0.28f), Up, FVector(bSniper ? 4.f : 3.f, bSniper ? 4.f : 3.f, 30.f), Black, bFirstPerson);
	}
}

void USelvaCombatComponent::UpdateTorchVisual()
{
	// Le manche de la torche, sous la flamme et la lumière de USelvaCraftingComponent.
	AActor* Owner = GetOwner();
	const USelvaCraftingComponent* Crafting = Owner->FindComponentByClass<USelvaCraftingComponent>();
	const bool bWant = Crafting && Crafting->IsTorchLit();
	if (bWant && !BodyTorchStick)
	{
		const APawn* Pawn = Cast<APawn>(Owner);
		if (Pawn && Pawn->IsLocallyControlled())
		{
			if (UCameraComponent* Camera = Owner->FindComponentByClass<UCameraComponent>())
			{
				FirstTorchStick = AddShape(Camera, SelvaShapes::CylinderPath, FVector(55.f, -32.f, -42.f), FRotator(0.f, 0.f, -8.f),
					FVector(3.5f, 3.5f, 48.f), HeldWood, true);
			}
		}
		BodyTorchStick = AddShape(Owner->GetRootComponent(), SelvaShapes::CylinderPath, FVector(45.f, -35.f, 31.f), FRotator::ZeroRotator,
			FVector(3.5f, 3.5f, 48.f), HeldWood, false);
	}
	else if (!bWant && BodyTorchStick)
	{
		BodyTorchStick->DestroyComponent();
		BodyTorchStick = nullptr;
		if (FirstTorchStick)
		{
			FirstTorchStick->DestroyComponent();
			FirstTorchStick = nullptr;
		}
	}
}

// ---------------------------------------------------------------------------------------
// Commandes de test
// ---------------------------------------------------------------------------------------

bool USelvaCombatComponent::LocalDebugCommand(const TArray<FString>& Parts)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	if (Parts.IsEmpty())
	{
		return false;
	}
	if (Parts[0] == TEXT("melee"))
	{
		const bool bHit = LocalMeleeImpact();
		UE_LOG(LogSelva, Log, TEXT("[Test] melee (%s) : %s"), *GetNameSafe(GetWeapon()), bHit ? TEXT("créature visée, coup envoyé") : TEXT("rien devant"));
		return true;
	}
	if (Parts[0] == TEXT("shoot"))
	{
		// « shoot [s] » : bande l'arc puis tire après s secondes (vraie demande réseau).
		const float Hold = Parts.Num() > 1 ? FCString::Atof(*Parts[1]) : 1.f;
		HandlePrimaryPressed();
		UE_LOG(LogSelva, Log, TEXT("[Test] shoot : %s, %d flèche(s)"), bDrawing ? TEXT("arc bandé") : TEXT("refusé"), GetArrowCount());
		if (bDrawing)
		{
			GetWorld()->GetTimerManager().SetTimer(DebugReleaseTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { HandlePrimaryReleased(); }),
				FMath::Max(Hold, 0.05f), false);
		}
		return true;
	}
	if (Parts[0] == TEXT("heavy"))
	{
		// « heavy » : clic maintenu jusqu'au coup chargé, puis relâché (vraie demande réseau).
		if (HandlePrimaryPressed() && bCharging)
		{
			GetWorld()->GetTimerManager().SetTimer(DebugHeavyTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { HandlePrimaryReleased(); }),
				HeavyChargeTime + 0.15f, false);
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] heavy : %s"), bCharging ? TEXT("charge") : TEXT("refusé"));
		return true;
	}
	if (Parts[0] == TEXT("block") || Parts[0] == TEXT("unblock"))
	{
		if (Parts[0] == TEXT("block"))
		{
			HandleSecondaryPressed();
		}
		else
		{
			HandleSecondaryReleased();
		}
		return true;
	}
	if (Parts[0] == TEXT("dodge"))
	{
		// « dodge [f|b|l|r] » (en arrière par défaut).
		const APawn* Pawn = CastChecked<APawn>(GetOwner());
		const FRotator Yaw(0.f, Pawn->GetControlRotation().Yaw, 0.f);
		const FString Way = Parts.Num() > 1 ? Parts[1] : TEXT("b");
		const FVector Dir = Way == TEXT("f") ? Yaw.Vector() : Way == TEXT("l") ? -FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y)
			: Way == TEXT("r") ? FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y) : -Yaw.Vector();
		RequestDodge(Dir);
		return true;
	}
	if (Parts[0] == TEXT("combatstate"))
	{
		FString Text = FString::Printf(TEXT("[Test] (%s) %s tient %s, %d flèche(s)"), GetOwner()->HasAuthority() ? TEXT("serveur") : TEXT("client"),
			*GetOwner()->GetName(), EquippedItemId.IsNone() ? TEXT("la hache de pompier") : *EquippedItemId.ToString(), GetArrowCount());
		int32 HeldParts = 0;
		for (const USceneComponent* Root : { FirstHeldRoot.Get(), BodyHeldRoot.Get() })
		{
			HeldParts += Root ? Root->GetNumChildrenComponents() : 0;
		}
		Text += FString::Printf(TEXT(", %d forme(s) en main, briquet %s (lumière %s)"), HeldParts, IsLighterOn() ? TEXT("allumé") : TEXT("éteint"),
			LighterLight ? TEXT("visible") : TEXT("absente"));
		const USelvaSurvivalComponent* Survival = GetSurvival();
		const USelvaPoiseComponent* Poise = GetPoise();
		Text += FString::Printf(TEXT(", garde %s, usure %d/%d, endurance %.0f, vie %.0f, équilibre %.0f%s"), bBlocking ? TEXT("levée") : TEXT("baissée"),
			GetDurability(EquippedItemId), GetMaxDurability(EquippedItemId), Survival ? Survival->GetStamina() : -1.f, Survival ? Survival->GetHealth() : -1.f,
			Poise ? Poise->GetPoise() : -1.f, Poise && Poise->IsStaggered() ? TEXT(" (vacille)") : TEXT(""));
		for (TActorIterator<ASelvaAnimal> It(GetWorld()); It; ++It)
		{
			Text += FString::Printf(TEXT(", %s %.0f PV%s"), *It->GetDisplayName(), It->GetHealth(), It->IsDead() ? TEXT(" (mort)") : TEXT(""));
		}
		for (TActorIterator<ASelvaTrainingDummy> It(GetWorld()); It; ++It)
		{
			Text += FString::Printf(TEXT(", %s %.0f PV (%d coups, %.0f dégâts)"), *It->GetName(), It->GetHealth(), It->GetHits(), It->GetTotalDamage());
		}
		for (TActorIterator<ASelvaArrow> It(GetWorld()); It; ++It)
		{
			Text += FString::Printf(TEXT(", flèche en %s"), *It->GetActorLocation().ToCompactString());
		}
		UE_LOG(LogSelva, Log, TEXT("%s"), *Text);
		return true;
	}
	return false;
#endif
}

bool USelvaCombatComponent::ServerDebugCommand(const TArray<FString>& Parts)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	if (Parts.IsEmpty())
	{
		return false;
	}
	APawn* Pawn = Cast<APawn>(GetOwner());
	USelvaInventoryComponent* Inventory = GetInventory();
	UWorld* World = GetWorld();
	if (!Pawn || !Inventory)
	{
		return false;
	}
	using namespace SelvaItems;

	// Pose un mannequin à Distance devant le joueur, au sol, tourné vers lui.
	auto SpawnDummy = [Pawn, World](float Distance) -> ASelvaTrainingDummy*
	{
		const FRotator Yaw(0.f, Pawn->GetControlRotation().Yaw, 0.f);
		FVector Spot = Pawn->GetActorLocation() + Yaw.Vector() * Distance;
		FHitResult Ground;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaDummy), false, Pawn);
		if (World->LineTraceSingleByChannel(Ground, Spot + FVector(0.f, 0.f, 300.f), Spot - FVector(0.f, 0.f, 1000.f), ECC_WorldStatic, Params))
		{
			Spot = Ground.ImpactPoint;
		}
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return World->SpawnActor<ASelvaTrainingDummy>(ASelvaTrainingDummy::StaticClass(), Spot, Yaw + FRotator(0.f, 180.f, 0.f), SpawnParams);
	};

	if (Parts[0] == TEXT("equip") && Parts.Num() > 1)
	{
		const FName Id(*Parts[1]);
		if (Inventory->CountOf(Id) <= 0)
		{
			Inventory->AddItem(Id, 1);
		}
		ServerEquip(Id);
		UE_LOG(LogSelva, Log, TEXT("[Test] equip %s -> %s"), *Id.ToString(), *EquippedItemId.ToString());
		return true;
	}
	if (Parts[0] == TEXT("axeghost"))
	{
		// Réglage des prises : laisse la hache visible en même temps que l'objet tenu (référence de la main).
		bDebugAxeGhost = Parts.Num() < 2 || Parts[1] != TEXT("0");
		BuiltHeldId = TEXT("<rien>");
		return true;
	}
	if (Parts[0] == TEXT("heldpose") && Parts.Num() >= 7)
	{
		// heldpose <x> <y> <z> <tangage> <lacet> <roulis> [échelle] : point tenu du modèle et rotation (objet en main).
		const float Scale = Parts.Num() > 7 ? FCString::Atof(*Parts[7]) : 1.f;
		SelvaPropVisuals::DebugSetHeld(EquippedItemId, FVector(FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]), FCString::Atof(*Parts[3])),
			FRotator(FCString::Atof(*Parts[4]), FCString::Atof(*Parts[5]), FCString::Atof(*Parts[6])), Scale);
		BuiltHeldId = TEXT("<rien>");
		return true;
	}
	if (Parts[0] == TEXT("atelier"))
	{
		bDebugAtelier = Parts.Num() < 2 || Parts[1] != TEXT("0");
		BuiltHeldId = TEXT("<rien>");
		UE_LOG(LogSelva, Log, TEXT("[Atelier] %s : F8 pour détacher la caméra, cliquer l'objet, le placer, puis « Selva heldsave »"), bDebugAtelier ? TEXT("ouvert") : TEXT("fermé"));
		return true;
	}
	if (Parts[0] == TEXT("heldsave"))
	{
		// Relève la pose de l'objet tenu (vue subjective), telle que réglée à la souris, et l'écrit dans Saved/Prises.txt.
		TArray<USceneComponent*> Children;
		if (FirstHeldRoot)
		{
			FirstHeldRoot->GetChildrenComponents(false, Children);
		}
		const UMeshComponent* Model = Children.Num() > 0 ? Cast<UMeshComponent>(Children[0]) : nullptr;
		if (!Model)
		{
			UE_LOG(LogSelva, Warning, TEXT("[Atelier] rien en main"));
			return true;
		}
		const FVector L = Model->GetRelativeLocation();
		const FRotator R = Model->GetRelativeRotation();
		const float S = Model->GetRelativeScale3D().X;
		SelvaPropVisuals::DebugSetHeldRaw(EquippedItemId, L, R, S);
		const FString Line = FString::Printf(TEXT("%s | %.2f %.2f %.2f | %.2f %.2f %.2f | %.4f%s"), *EquippedItemId.ToString(), L.X, L.Y, L.Z, R.Pitch, R.Yaw, R.Roll, S, LINE_TERMINATOR);
		FFileHelper::SaveStringToFile(Line, *(FPaths::ProjectSavedDir() / TEXT("Prises.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
		UE_LOG(LogSelva, Log, TEXT("[Atelier] prise enregistrée : %s"), *Line.TrimEnd());
		return true;
	}
	if (Parts[0] == TEXT("heldinfo") && Parts.Num() > 1)
	{
		TArray<FString> Ids;
		Parts[1].ParseIntoArray(Ids, TEXT("+"));
		SelvaPropVisuals::LogBounds(Ids);
		return true;
	}
	if (Parts[0] == TEXT("lighter"))
	{
		HandleItemUsed(Find(Ids::Lighter), Pawn); // comme Q sur le briquet
		return true;
	}
	if (Parts[0] == TEXT("wear") && Parts.Num() > 1)
	{
		// « wear <Id> [N] » : use l'arme de N coups (tests).
		ServerWear(FName(*Parts[1]), Parts.Num() > 2 ? FCString::Atoi(*Parts[2]) : 1);
		UE_LOG(LogSelva, Log, TEXT("[Test] wear %s -> %d/%d"), *Parts[1], GetDurability(FName(*Parts[1])), GetMaxDurability(FName(*Parts[1])));
		return true;
	}
	if (Parts[0] == TEXT("repair") && Parts.Num() > 1)
	{
		bool bOk = false;
		UE_LOG(LogSelva, Log, TEXT("[Test] repair %s : %s"), *Parts[1], *ServerRepair(FName(*Parts[1]), bOk));
		return true;
	}
	if (Parts[0] == TEXT("sheath") && Parts.Num() >= 7)
	{
		// Réglage de l'épée au fourreau : sheath <tangage> <lacet> <roulis> <x> <y> <z> (repère du bassin).
		SheathPose = FTransform(FRotator(FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]), FCString::Atof(*Parts[3])),
			FVector(FCString::Atof(*Parts[4]), FCString::Atof(*Parts[5]), FCString::Atof(*Parts[6])));
		return true;
	}
	if (Parts[0] == TEXT("bodyview"))
	{
		// Capture : montre son propre corps vu de derrière (captures du fourreau, du gilet...).
		const float Back = Parts.Num() > 1 ? FCString::Atof(*Parts[1]) : 220.f;
		TArray<UPrimitiveComponent*> Prims;
		Pawn->GetComponents(Prims);
		for (UPrimitiveComponent* Prim : Prims)
		{
			if (Prim->bOwnerNoSee) { Prim->SetOwnerNoSee(false); }
			else if (Prim->bOnlyOwnerSee) { Prim->SetVisibility(false, true); }
		}
		if (Parts.Num() > 1 && Parts[1] == TEXT("hide"))
		{
			return true; // « bodyview hide » : recache la vue subjective (objet pris après) sans bouger la caméra
		}
		// bodyview <recul> [côté] : caméra en arrière, ou sur le côté (tournée vers le personnage).
		const float Side = Parts.Num() > 2 ? FCString::Atof(*Parts[2]) : 0.f;
		if (UCameraComponent* Camera = Pawn->FindComponentByClass<UCameraComponent>())
		{
			Camera->SetUsingAbsoluteRotation(Side != 0.f);
			Camera->bUsePawnControlRotation = Side == 0.f && Camera->bUsePawnControlRotation;
			Camera->SetRelativeLocation(Camera->GetRelativeLocation() + FVector(-Back, Side, 20.f));
			if (Side != 0.f)
			{
				Camera->SetWorldRotation((Pawn->GetActorLocation() - Camera->GetComponentLocation()).Rotation());
			}
		}
		return true;
	}
	if (Parts[0] == TEXT("unequip"))
	{
		ServerEquip(NAME_None);
		return true;
	}
	if (Parts[0] == TEXT("arrows"))
	{
		Inventory->AddItem(Ids::Arrow, Parts.Num() > 1 ? FMath::Max(1, FCString::Atoi(*Parts[1])) : 10);
		return true;
	}
	if (Parts[0] == TEXT("dummy"))
	{
		const ASelvaTrainingDummy* Dummy = SpawnDummy(Parts.Num() > 1 ? FCString::Atof(*Parts[1]) : 200.f);
		UE_LOG(LogSelva, Log, TEXT("[Test] mannequin posé : %s en %s"), *GetNameSafe(Dummy), Dummy ? *Dummy->GetActorLocation().ToCompactString() : TEXT("-"));
		return true;
	}
	if (Parts[0] != TEXT("combattest"))
	{
		return false;
	}
	// Le test simule des charges, tensions d'arc et dépeçages commencés « il y a 1 ou 2 s » ; le
	// serveur lit un instant négatif comme « rien de commencé ». Lancé dès le chargement de la carte
	// (-ExecCmds), l'horloge du monde est encore sous 2 s : on attend qu'elle passe 5 s.
	if (const float Clock = GetWorld()->GetTimeSeconds(); Clock < 5.f)
	{
		UE_LOG(LogSelva, Log, TEXT("[Test] combattest : départ dans %.1f s (horloge du monde à %.1f s)"), 5.f - Clock, Clock);
		FTimerHandle WaitHandle;
		GetWorld()->GetTimerManager().SetTimer(WaitHandle, FTimerDelegate::CreateWeakLambda(this, [this, Parts]()
		{
			ServerDebugCommand(Parts);
		}), 5.f - Clock, false);
		return true;
	}

	// --- Test complet côté serveur ---------------------------------------------------------------
	int32 Passed = 0, Failed = 0;
	auto Check = [&Passed, &Failed](bool bOk, const FString& What)
	{
		(bOk ? Passed : Failed)++;
		UE_LOG(LogSelva, Log, TEXT("[Test] %s %s"), bOk ? TEXT("OK    ") : TEXT("ÉCHEC "), *What);
	};
	USelvaSurvivalComponent* Survival = Pawn->FindComponentByClass<USelvaSurvivalComponent>();
	auto Rest = [this, Survival]()
	{
		LastMeleeServerTime = -100.f;
		LastShotServerTime = -100.f;
		if (Survival)
		{
			Survival->RestoreStamina(1000.f);
		}
	};

	// 1. Catalogue.
	const FName MeleeIds[] = { Ids::Axe, Ids::Knife, Ids::Spear, Ids::Club, Ids::StoneAxe };
	for (const FName Id : MeleeIds)
	{
		const USelvaItemDefinition* Def = Find(Id);
		Check(Def && Def->WeaponKind == ESelvaWeaponKind::Melee && Def->MeleeDamage > 0.f && Def->IsUsable(),
			FString::Printf(TEXT("%s : arme de corps à corps"), *Id.ToString()));
	}
	Check(Find(Ids::Bow) && Find(Ids::Bow)->WeaponKind == ESelvaWeaponKind::Bow, TEXT("arc"));
	Check(Find(Ids::Arrow) && Find(Ids::BoneArrow) && Find(Ids::Arrow)->ProjectileDamage > 0.f
		&& Find(Ids::BoneArrow)->ProjectileDamage > Find(Ids::Arrow)->ProjectileDamage, TEXT("flèches : la flèche en os fait plus mal"));

	// 2. Équiper avec Q (OnItemUsed), ranger avec Q, perdre l'objet le range.
	ServerEquip(NAME_None);
	Inventory->AddItem(Ids::Spear, 1);
	const int32 Spears = Inventory->CountOf(Ids::Spear);
	HandleItemUsed(Find(Ids::Spear), Pawn);
	Check(EquippedItemId == Ids::Spear, TEXT("Q sur la lance : en main"));
	Check(Inventory->CountOf(Ids::Spear) == Spears, TEXT("équiper ne consomme pas la lance"));
	HandleItemUsed(Find(Ids::Spear), Pawn);
	Check(EquippedItemId.IsNone(), TEXT("Q de nouveau : rangée"));
	ServerEquip(Ids::Spear);
	Inventory->RemoveItem(Ids::Spear, Inventory->CountOf(Ids::Spear));
	Check(EquippedItemId.IsNone(), TEXT("lance lâchée : retour à la hache"));
	Inventory->RemoveItem(Ids::Bow, Inventory->CountOf(Ids::Bow));
	ServerEquip(Ids::Bow);
	Check(EquippedItemId.IsNone(), TEXT("impossible d'équiper un arc qu'on n'a pas"));
	Check(FMath::IsNearlyEqual(GetChopFactor(), 1.f), TEXT("hache de pompier : coupe le bois"));

	// Briquet : Q l'allume dans la main, Q l'éteint.
	if (Inventory->CountOf(Ids::Lighter) <= 0)
	{
		Inventory->AddItem(Ids::Lighter, 1);
	}
	Check(Find(Ids::Lighter)->IsUsable(), TEXT("briquet utilisable (Q)"));
	bLighterOn = false;
	HandleItemUsed(Find(Ids::Lighter), Pawn);
	FVector LeftHand;
	Check(IsLighterOn() && GetLeftHandOverride(LeftHand), TEXT("briquet allumé, tenu dans la main gauche"));
	HandleItemUsed(Find(Ids::Lighter), Pawn);
	Check(!IsLighterOn(), TEXT("briquet éteint"));

	// 3. Corps à corps sur un mannequin à 1,5 m : chaque arme fait ses dégâts.
	ASelvaTrainingDummy* Dummy = SpawnDummy(150.f);
	Check(Dummy != nullptr, TEXT("mannequin posé"));
	if (!Dummy)
	{
		UE_LOG(LogSelva, Log, TEXT("[Test] combattest terminé : %d OK, %d échec(s)"), Passed, Failed);
		return true;
	}
	Dummy->MaxHealth = 10000.f;
	Dummy->ResetDummy();
	const FVector BodyPoint = Dummy->GetActorLocation() + FVector(0.f, 0.f, 105.f);
	for (const FName Id : MeleeIds)
	{
		Inventory->AddItem(Id, 1);
		ServerEquip(Id == Ids::Axe ? NAME_None : Id);
		Rest();
		const float Before = Dummy->GetTotalDamage();
		ServerMelee(Dummy, BodyPoint, NAME_None, nullptr);
		const float Expected = Find(Id)->MeleeDamage;
		Check(FMath::IsNearlyEqual(Dummy->GetTotalDamage() - Before, Expected, 0.5f),
			FString::Printf(TEXT("%s : %.0f dégâts (attendu %.0f)"), *Id.ToString(), Dummy->GetTotalDamage() - Before, Expected));
	}
	// Cadence : deux coups d'affilée, le second est refusé.
	ServerEquip(Ids::Club);
	Rest();
	ServerMelee(Dummy, BodyPoint, NAME_None, nullptr);
	const int32 HitsAfterFirst = Dummy->GetHits();
	ServerMelee(Dummy, BodyPoint, NAME_None, nullptr);
	Check(Dummy->GetHits() == HitsAfterFirst, TEXT("cadence : coup trop rapide refusé"));
	// Endurance : sans endurance, pas de coup.
	if (Survival)
	{
		LastMeleeServerTime = -100.f;
		Survival->ConsumeStamina(Survival->GetStamina());
		ServerMelee(Dummy, BodyPoint, NAME_None, nullptr);
		Check(Dummy->GetHits() == HitsAfterFirst, TEXT("endurance vide : coup refusé"));
	}
	// Portée : un point loin des yeux est refusé.
	Rest();
	ServerMelee(Dummy, BodyPoint + Pawn->GetActorForwardVector() * 1000.f, NAME_None, nullptr);
	Check(Dummy->GetHits() == HitsAfterFirst, TEXT("portée : coup trop loin refusé"));
	// Cibles : pas soi-même ni un autre joueur ; le mannequin oui.
	Check(!ASelvaArrow::IsCombatTarget(Pawn, Pawn, false) && ASelvaArrow::IsCombatTarget(Dummy, Pawn, false), TEXT("cibles : mannequin oui, joueur non"));
	// Tête : dégâts doublés sur le mannequin.
	Rest();
	ServerEquip(NAME_None);
	const float BeforeHead = Dummy->GetTotalDamage();
	ServerMelee(Dummy, Dummy->GetActorLocation() + FVector(0.f, 0.f, 157.f), NAME_None, Cast<UPrimitiveComponent>(Dummy->GetDefaultSubobjectByName(TEXT("Head"))));
	Check(FMath::IsNearlyEqual(Dummy->GetTotalDamage() - BeforeHead, Find(Ids::Axe)->MeleeDamage * 2.f, 0.5f), TEXT("coup à la tête : dégâts doublés"));

	// 3 bis. Combat approfondi : coups léger et chargé, combo, balayage, parade, garde brisée,
	// réactions aux coups, usure, tir ami, flèches plantées, chasse.
	USelvaPoiseComponent* MyPoise = GetPoise();
	auto Reset = [this, Survival, MyPoise, &Rest]()
	{
		Rest();
		bBlocking = false;
		GuardBrokenUntil = -100.f;
		InvulnerableUntil = -100.f;
		ServerChargeStart = -1.f;
		ComboIndex = 0;
		bLastMeleeHeavy = false;
		if (MyPoise)
		{
			MyPoise->ServerReset();
		}
		if (Survival)
		{
			Survival->Heal(1000.f);
			Survival->RestoreStamina(1000.f);
		}
	};
	auto Near = [](float A, float B, float Tolerance = 0.5f) { return FMath::IsNearlyEqual(A, B, Tolerance); };
	Check(MyPoise != nullptr, TEXT("joueur : a un équilibre (poise)"));
	{
		// Coup léger, coup chargé (massue x2,2, endurance x2), charge trop courte.
		Inventory->AddItem(Ids::Club, 1);
		ServerEquip(Ids::Club);
		const USelvaItemDefinition* ClubDef = Find(Ids::Club);
		Reset();
		float Before = Dummy->GetTotalDamage();
		ServerMelee(Dummy, BodyPoint, NAME_None, nullptr, false);
		Check(Near(Dummy->GetTotalDamage() - Before, ClubDef->MeleeDamage), FString::Printf(TEXT("coup léger : %.0f dégâts"), Dummy->GetTotalDamage() - Before));
		Reset();
		const float StaminaBefore = Survival ? Survival->GetStamina() : 0.f;
		ServerChargeStart = World->GetTimeSeconds() - 1.f;
		Before = Dummy->GetTotalDamage();
		ServerMelee(Dummy, BodyPoint, NAME_None, nullptr, true);
		Check(Near(Dummy->GetTotalDamage() - Before, ClubDef->MeleeDamage * ClubDef->HeavyDamageMult),
			FString::Printf(TEXT("coup chargé : %.0f dégâts (attendu %.0f)"), Dummy->GetTotalDamage() - Before, ClubDef->MeleeDamage * ClubDef->HeavyDamageMult));
		if (Survival)
		{
			Check(Near(StaminaBefore - Survival->GetStamina(), ClubDef->StaminaCost * ClubDef->HeavyStaminaMult),
				FString::Printf(TEXT("coup chargé : %.0f d'endurance (léger %.0f)"), StaminaBefore - Survival->GetStamina(), ClubDef->StaminaCost));
		}
		Reset();
		ServerChargeStart = World->GetTimeSeconds(); // charge à peine commencée
		Before = Dummy->GetTotalDamage();
		ServerMelee(Dummy, BodyPoint, NAME_None, nullptr, true);
		Check(Near(Dummy->GetTotalDamage() - Before, ClubDef->MeleeDamage), TEXT("charge trop courte (serveur) : coup léger"));

		// Combo au couteau : x1, x1,15, x1,4 puis on recommence.
		const USelvaItemDefinition* KnifeDef = Find(Ids::Knife);
		if (Inventory->CountOf(Ids::Knife) <= 0)
		{
			Inventory->AddItem(Ids::Knife, 1);
		}
		ServerEquip(Ids::Knife);
		Reset();
		const float Expected[] = { 1.f, 1.15f, 1.4f, 1.f };
		bool bComboOk = true;
		FString ComboText;
		for (int32 Index = 0; Index < 4; ++Index)
		{
			if (Index > 0)
			{
				LastMeleeServerTime = World->GetTimeSeconds() - KnifeDef->AttackInterval * 1.2f; // dans la fenêtre
			}
			if (Survival)
			{
				Survival->RestoreStamina(1000.f);
			}
			Before = Dummy->GetTotalDamage();
			ServerMelee(Dummy, BodyPoint, NAME_None, nullptr, false);
			const float Got = Dummy->GetTotalDamage() - Before;
			ComboText += FString::Printf(TEXT(" %.1f"), Got);
			bComboOk &= Near(Got, KnifeDef->MeleeDamage * Expected[Index], 0.2f);
		}
		Check(bComboOk, TEXT("combo de coups légers (x1, x1,15, x1,4, puis x1) :") + ComboText);
		Reset();
		LastMeleeServerTime = World->GetTimeSeconds() - KnifeDef->AttackInterval * ComboWindow - 0.5f;
		ComboIndex = 1;
		Before = Dummy->GetTotalDamage();
		ServerMelee(Dummy, BodyPoint, NAME_None, nullptr, false);
		Check(Near(Dummy->GetTotalDamage() - Before, KnifeDef->MeleeDamage, 0.2f), TEXT("combo : trop lent, on recommence au premier coup"));

		// Balayage revérifié par le serveur : axe de visée et vue dégagée.
		FVector Eye0, Aim0;
		GetEye(Eye0, Aim0);
		Check(ServerValidateSweep(Dummy, Eye0, (BodyPoint - Eye0).GetSafeNormal(), BodyPoint), TEXT("balayage serveur : cible dans l'axe, acceptée"));
		Check(!ServerValidateSweep(Dummy, Eye0, -(BodyPoint - Eye0).GetSafeNormal(), BodyPoint), TEXT("balayage serveur : cible dans le dos, refusée"));
		if (ASelvaTrainingDummy* Wall = SpawnDummy(75.f))
		{
			const FVector WallBody = Wall->GetActorLocation() + FVector(0.f, 0.f, 105.f);
			const FVector Beyond = Eye0 + (WallBody - Eye0) * 2.f;
			Check(!ServerValidateSweep(Dummy, Eye0, (Beyond - Eye0).GetSafeNormal(), Beyond), TEXT("balayage serveur : obstacle entre les deux, refusé"));
			Wall->Destroy();
		}
	}

	// Parade (massue : 70 % arrêtés), coup dans le dos, réactions du joueur, garde brisée.
	ASelvaTrainingDummy* Behind = SpawnDummy(-200.f);
	auto HitPlayer = [Pawn](float Amount, AActor* From, TSubclassOf<UDamageType> Type)
	{
		FHitResult Hit(Pawn, nullptr, Pawn->GetActorLocation(), FVector::UpVector);
		UGameplayStatics::ApplyPointDamage(Pawn, Amount, (Pawn->GetActorLocation() - From->GetActorLocation()).GetSafeNormal(), Hit, nullptr, From, Type);
	};
	if (Survival && MyPoise && Behind)
	{
		ServerEquip(Ids::Club);
		const USelvaItemDefinition* ClubDef = Find(Ids::Club);
		Reset();
		Check(ServerSetBlocking(true) && IsBlocking(), TEXT("parade : en garde (clic droit)"));
		float Health0 = Survival->GetHealth();
		float Stamina0 = Survival->GetStamina();
		HitPlayer(20.f, Dummy, UDamageType::StaticClass());
		const float Absorbed = 20.f * ClubDef->BlockReduction;
		Check(Near(Health0 - Survival->GetHealth(), 20.f - Absorbed), FString::Printf(TEXT("parade de face : %.0f dégâts sur 20"), Health0 - Survival->GetHealth()));
		Check(Near(Stamina0 - Survival->GetStamina(), Absorbed * BlockStaminaPerDamage), FString::Printf(TEXT("parade : %.0f d'endurance"), Stamina0 - Survival->GetStamina()));
		Check(MyPoise->GetLastReaction() == ESelvaHitReaction::Blocked && !MyPoise->IsStaggered(), TEXT("parade : réaction « paré », pas de perte d'équilibre"));
		Health0 = Survival->GetHealth();
		HitPlayer(20.f, Behind, UDamageType::StaticClass());
		Check(Near(Health0 - Survival->GetHealth(), 20.f), TEXT("coup dans le dos : la garde ne couvre pas"));
		Check(MyPoise->GetLastReaction() == ESelvaHitReaction::Flinch && !MyPoise->IsStaggered(), TEXT("joueur touché : il bronche"));
		HitPlayer(15.f, Behind, UDamageType::StaticClass());
		Check(MyPoise->IsStaggered() && MyPoise->GetLastReaction() == ESelvaHitReaction::Stagger, TEXT("joueur : équilibre épuisé, il vacille"));
		Survival->RestoreStamina(1000.f);
		Check(ServerMelee(Dummy, BodyPoint, NAME_None, nullptr, false) <= 0.f && !ServerSetBlocking(true), TEXT("joueur qui vacille : ni coup ni parade"));

		// Garde brisée : pas assez d'endurance pour arrêter le coup.
		Reset();
		ServerSetBlocking(true);
		Survival->ConsumeStamina(Survival->GetStamina() - 5.f);
		Health0 = Survival->GetHealth();
		HitPlayer(20.f, Dummy, UDamageType::StaticClass());
		Check(!IsBlocking() && Near(Health0 - Survival->GetHealth(), 20.f) && MyPoise->IsStaggered() && MyPoise->GetLastReaction() == ESelvaHitReaction::GuardBreak,
			TEXT("garde brisée sans endurance : coup entier, il vacille"));
		Check(Survival->GetStamina() <= 0.01f, TEXT("garde brisée : endurance vidée"));
		MyPoise->ServerReset();
		Survival->RestoreStamina(1000.f);
		Check(!ServerSetBlocking(true), TEXT("garde brisée : pas de parade pendant un moment"));
		// Le feu passe la garde.
		Reset();
		ServerSetBlocking(true);
		Health0 = Survival->GetHealth();
		HitPlayer(10.f, Dummy, USelvaFireDamageType::StaticClass());
		Check(Near(Health0 - Survival->GetHealth(), 10.f), TEXT("la garde n'arrête pas le feu"));
		Reset();
	}
	if (Behind)
	{
		Behind->Destroy();
	}

	// Tir ami : actif par défaut, réduit ; désactivable.
	Check(bFriendlyFire && Near(FriendlyFireDamage(20.f, this), 20.f * FriendlyFireScale, 0.01f) && FriendlyFireScale < 1.f,
		FString::Printf(TEXT("tir ami : actif, dégâts x%.2f"), FriendlyFireScale));
	bFriendlyFire = false;
	Check(FriendlyFireDamage(20.f, this) == 0.f, TEXT("tir ami désactivé : aucun dégât"));
	bFriendlyFire = true;

	// Usure : la lance casse au dernier coup, ne s'équipe plus, Q la répare avec un bâton.
	{
		Inventory->RemoveItem(Ids::Spear, Inventory->CountOf(Ids::Spear));
		Inventory->AddItem(Ids::Spear, 1);
		WeaponWear.Reset();
		ServerEquip(Ids::Spear);
		Reset();
		const int32 SpearMax = GetMaxDurability(Ids::Spear);
		Check(SpearMax > 0 && GetDurability(Ids::Axe) < 0 && GetDurability(Ids::Knife) < 0, TEXT("usure : lance usable ; hache de pompier et couteau inusables"));
		ServerWear(Ids::Spear, SpearMax - 1);
		Check(GetDurability(Ids::Spear) == 1, TEXT("usure : un coup restant"));
		ServerMelee(Dummy, BodyPoint, NAME_None, nullptr, false);
		Check(IsBroken(Ids::Spear) && EquippedItemId.IsNone() && Inventory->CountOf(Ids::Spear) == 1, TEXT("usure : la lance casse au dernier coup et se range"));
		ServerEquip(Ids::Spear);
		Check(EquippedItemId.IsNone(), TEXT("lance cassée : impossible de la reprendre en main"));
		Inventory->RemoveItem(Ids::Stick, Inventory->CountOf(Ids::Stick));
		HandleItemUsed(Find(Ids::Spear), Pawn);
		Check(IsBroken(Ids::Spear), TEXT("réparation sans bâton : refusée"));
		Inventory->AddItem(Ids::Stick, 1);
		HandleItemUsed(Find(Ids::Spear), Pawn);
		Check(!IsBroken(Ids::Spear) && GetDurability(Ids::Spear) == SpearMax && Inventory->CountOf(Ids::Stick) == 0, TEXT("Q sur la lance cassée : réparée avec un bâton"));
		Inventory->AddItem(Ids::Spear, 1);
		ServerEquip(Ids::Spear);
		ServerWear(Ids::Spear, SpearMax);
		Check(Inventory->CountOf(Ids::Spear) == 1 && !IsBroken(Ids::Spear) && EquippedItemId == Ids::Spear, TEXT("deux lances : la cassée part, la suivante en main"));
		const int32 BowBefore = GetDurability(Ids::Bow);
		Check(GetMaxDurability(Ids::Bow) > 0 && GetMaxDurability(Ids::Famas) > 0 && BowBefore == GetMaxDurability(Ids::Bow), TEXT("usure : arcs et armes à feu s'usent aussi"));
		ServerEquip(NAME_None);
	}

	// Flèches : plantée dans le décor elle se reprend (E), cassée elle disparaît.
	auto MakeArrow = [World, Pawn](const FVector& At, float Recover) -> ASelvaArrow*
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.Owner = Pawn;
		SpawnParams.Instigator = Pawn;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ASelvaArrow* Arrow = World->SpawnActor<ASelvaArrow>(ASelvaArrow::StaticClass(), At, FRotator(-30.f, 0.f, 0.f), SpawnParams);
		if (Arrow)
		{
			Arrow->Launch(FVector(1.f, 0.f, -0.5f), 100.f, 10.f, Ids::Arrow, Recover);
		}
		return Arrow;
	};
	auto CountArrowPickups = [World]()
	{
		int32 Count = 0;
		for (TActorIterator<ASelvaItemPickup> It(World); It; ++It)
		{
			Count += (!It->IsActorBeingDestroyed() && It->GetItemId() == Ids::Arrow) ? It->GetCount() : 0;
		}
		return Count;
	};
	{
		const FVector Ground = Pawn->GetActorLocation() + Pawn->GetActorRightVector() * 120.f - FVector(0.f, 0.f, 80.f);
		FHitResult WorldHit;
		WorldHit.bBlockingHit = true;
		WorldHit.ImpactPoint = Ground;
		WorldHit.Location = Ground;
		WorldHit.ImpactNormal = FVector::UpVector;
		WorldHit.Normal = FVector::UpVector;
		ASelvaArrow* Stuck = MakeArrow(Ground + FVector(0.f, 0.f, 20.f), 1.f);
		if (Stuck)
		{
			Stuck->ServerStopForTest(WorldHit);
		}
		Check(IsValid(Stuck) && !Stuck->IsActorBeingDestroyed() && Stuck->IsRecoverable(), TEXT("flèche dans le décor : reste plantée, à reprendre"));
		const int32 ArrowsHeld = Inventory->CountOf(Ids::Arrow);
		Check(Stuck && Stuck->ServerRecover(Pawn) && Inventory->CountOf(Ids::Arrow) == ArrowsHeld + 1 && Stuck->IsActorBeingDestroyed(),
			TEXT("E sur la flèche plantée : reprise dans le sac"));
		const int32 PickupsBefore = CountArrowPickups();
		ASelvaArrow* Snapped = MakeArrow(Ground + FVector(0.f, 0.f, 20.f), 0.f);
		if (Snapped)
		{
			Snapped->ServerStopForTest(WorldHit);
		}
		Check(Snapped && Snapped->IsActorBeingDestroyed() && CountArrowPickups() == PickupsBefore, TEXT("flèche cassée à l'impact : perdue"));
	}

	// Chasse : réactions d'un animal, flèche plantée qui tombe à sa mort, dépeçage maintenu (E).
	{
		const FRotator Yaw(0.f, Pawn->GetControlRotation().Yaw + 90.f, 0.f);
		FVector Spot = Pawn->GetActorLocation() + Yaw.Vector() * 300.f;
		FHitResult Ground;
		FCollisionQueryParams GroundParams(SCENE_QUERY_STAT(SelvaCombatTestGround), false, Pawn);
		if (World->LineTraceSingleByChannel(Ground, Spot + FVector(0.f, 0.f, 300.f), Spot - FVector(0.f, 0.f, 1000.f), ECC_WorldStatic, GroundParams))
		{
			Spot = Ground.ImpactPoint;
		}
		ASelvaAnimal* Capy = ASelvaAnimal::SpawnAnimal(World, ESelvaAnimalSpecies::Capybara, Spot, 0.f);
		USelvaPoiseComponent* CapyPoise = Capy ? Capy->FindComponentByClass<USelvaPoiseComponent>() : nullptr;
		Check(Capy && CapyPoise, TEXT("animal (capybara) avec équilibre"));
		if (Capy && CapyPoise)
		{
			const FVector Dir = (Capy->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal();
			const FHitResult CapyHit(Capy, Capy->GetCapsuleComponent(), Capy->GetActorLocation(), -Dir);
			UGameplayStatics::ApplyPointDamage(Capy, 5.f, Dir, CapyHit, Pawn->GetController(), Pawn, UDamageType::StaticClass());
			Check(CapyPoise->GetLastReaction() == ESelvaHitReaction::Flinch && !CapyPoise->IsStaggered(), TEXT("animal touché : il bronche"));
			UGameplayStatics::ApplyPointDamage(Capy, 12.f, Dir, CapyHit, Pawn->GetController(), Pawn, USelvaHeavyDamageType::StaticClass());
			Check(CapyPoise->IsStaggered(), TEXT("animal : coup chargé, il vacille (ne fuit ni ne mord)"));
			ASelvaArrow* InCapy = MakeArrow(Capy->GetActorLocation() - Dir * 80.f, 1.f);
			if (InCapy)
			{
				InCapy->ServerStopForTest(CapyHit);
			}
			Check(InCapy && InCapy->GetAttachParentActor() == Capy, TEXT("flèche plantée dans l'animal"));
			UGameplayStatics::ApplyPointDamage(Capy, 500.f, Dir, CapyHit, Pawn->GetController(), Pawn, UDamageType::StaticClass());
			Check(Capy->IsDead(), TEXT("animal abattu"));
			const int32 PickupsBefore = CountArrowPickups();
			if (InCapy)
			{
				InCapy->ServerCheckHost();
			}
			Check(InCapy && InCapy->IsActorBeingDestroyed() && CountArrowPickups() == PickupsBefore + 1, TEXT("animal mort : la flèche plantée tombe, à ramasser"));
			// Dépeçage : E maintenu (le serveur chronomètre).
			if (Inventory->CountOf(Ids::Knife) <= 0)
			{
				Inventory->AddItem(Ids::Knife, 1);
			}
			Inventory->RemoveItem(Ids::Club, Inventory->CountOf(Ids::Club));
			Inventory->RemoveItem(Ids::Spear, Inventory->CountOf(Ids::Spear));
			const int32 Meat0 = Inventory->CountOf(Ids::RawMeat), Bone0 = Inventory->CountOf(Ids::Bone), Hide0 = Inventory->CountOf(Ids::Hide);
			ServerSkinTarget = nullptr;
			Server_Skin_Implementation(Capy);
			Check(!Capy->IsSkinned(), TEXT("dépeçage : E relâché trop tôt, refusé"));
			Server_BeginSkin_Implementation(Capy);
			ServerSkinStart = World->GetTimeSeconds() - SkinHoldTime;
			Server_Skin_Implementation(Capy);
			const FSelvaAnimalSpecies& Data = Capy->GetSpeciesData();
			Check(Capy->IsSkinned() && Inventory->CountOf(Ids::RawMeat) == Meat0 + Data.Meat && Inventory->CountOf(Ids::Bone) == Bone0 + Data.Bones
				&& Inventory->CountOf(Ids::Hide) == Hide0 + Data.Hides,
				FString::Printf(TEXT("dépeçage maintenu au couteau : viande crue ×%d, os ×%d, peau ×%d"), Data.Meat, Data.Bones, Data.Hides));
			Check(Find(Ids::RawMeat)->bSpoils && !Find(Ids::Meat)->bSpoils, TEXT("viande crue : pourrit après un cycle ; cuite : non"));
		}
	}

	// Mutant : coup chargé, il vacille plus longtemps que le simple sursaut.
	{
		TArray<ASelvaEnemyCharacter*> Spawned;
		ASelvaEnemyCharacter::SpawnGroup(World, Pawn->GetActorLocation(), 1, nullptr, 600.f, 900.f, &Spawned);
		ASelvaEnemyCharacter* Enemy = Spawned.IsEmpty() ? nullptr : Spawned[0];
		USelvaPoiseComponent* EnemyPoise = Enemy ? Enemy->FindComponentByClass<USelvaPoiseComponent>() : nullptr;
		Check(Enemy && EnemyPoise, TEXT("mutant avec équilibre"));
		if (Enemy && EnemyPoise)
		{
			const FVector Dir = (Enemy->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal();
			const FHitResult EnemyHit(Enemy, Enemy->GetCapsuleComponent(), Enemy->GetActorLocation(), -Dir);
			UGameplayStatics::ApplyPointDamage(Enemy, 30.f, Dir, EnemyHit, Pawn->GetController(), Pawn, USelvaHeavyDamageType::StaticClass());
			const ASelvaEnemyAIController* AI = Cast<ASelvaEnemyAIController>(Enemy->GetController());
			Check(EnemyPoise->IsStaggered() && (!AI || AI->GetStaggerTimeLeft() > 0.5f), TEXT("mutant : coup chargé, il vacille"));
			Enemy->Destroy();
		}
	}
	Reset();

	// 4. Arc : sans flèche refusé, arc non bandé refusé, puis un tir à fond retire une flèche et part.
	Inventory->RemoveItem(Ids::Arrow, Inventory->CountOf(Ids::Arrow));
	Inventory->RemoveItem(Ids::BoneArrow, Inventory->CountOf(Ids::BoneArrow));
	Inventory->AddItem(Ids::Bow, 1);
	ServerEquip(Ids::Bow);
	Check(IsBowEquipped() && FMath::IsNearlyZero(GetChopFactor()), TEXT("arc en main, ne coupe pas le bois"));
	FVector Eye, Aim;
	GetEye(Eye, Aim);
	const FVector ToDummy = (BodyPoint - Eye).GetSafeNormal();
	Rest();
	ServerDrawStart = World->GetTimeSeconds() - 2.f;
	Check(ServerFire(Eye + ToDummy * 40.f, ToDummy) == TEXT("Plus de flèches"), TEXT("arc sans flèche : refusé"));
	Inventory->AddItem(Ids::Arrow, 2);
	Inventory->AddItem(Ids::BoneArrow, 1);
	Check(GetNextArrowId() == Ids::Arrow, TEXT("flèches ordinaires tirées d'abord"));
	Rest();
	ServerDrawStart = -1.f;
	ServerFire(Eye + ToDummy * 40.f, ToDummy);
	Check(Inventory->CountOf(Ids::Arrow) == 2, TEXT("arc non bandé : pas de tir"));
	Rest();
	ServerDrawStart = World->GetTimeSeconds() - 2.f;
	ServerFire(Eye + FVector(0.f, 0.f, 2000.f), ToDummy);
	Check(Inventory->CountOf(Ids::Arrow) == 2, TEXT("départ loin des yeux : tir refusé"));
	int32 ArrowsBefore = 0;
	for (TActorIterator<ASelvaArrow> It(World); It; ++It)
	{
		++ArrowsBefore;
	}
	Rest();
	ServerDrawStart = World->GetTimeSeconds() - 2.f;
	Check(ServerFire(Eye + ToDummy * 40.f, ToDummy).IsEmpty() && Inventory->CountOf(Ids::Arrow) == 1, TEXT("tir : une flèche retirée"));
	int32 ArrowsAfter = 0;
	for (TActorIterator<ASelvaArrow> It(World); It; ++It)
	{
		++ArrowsAfter;
	}
	Check(ArrowsAfter == ArrowsBefore + 1, TEXT("tir : la flèche vole"));

	// Esquive : bond, invulnérable un instant, délai entre deux esquives.
	if (Survival)
	{
		Reset();
		ServerEquip(NAME_None);
		const float Stamina0 = Survival->GetStamina();
		const bool bDodged = ServerDodge(FVector::ZeroVector);
		Check(bDodged && IsInvulnerable() && Near(Stamina0 - Survival->GetStamina(), DodgeStaminaCost),
			FString::Printf(TEXT("esquive : bond, invulnérable, -%.0f d'endurance"), Stamina0 - Survival->GetStamina()));
		float Health0 = Survival->GetHealth();
		HitPlayer(30.f, Dummy, UDamageType::StaticClass());
		Check(Near(Health0, Survival->GetHealth()), TEXT("esquive : coup ignoré pendant le bond (i-frames)"));
		Check(!ServerDodge(FVector::ZeroVector), TEXT("esquive : délai entre deux esquives"));
		InvulnerableUntil = -100.f;
		Health0 = Survival->GetHealth();
		HitPlayer(10.f, Dummy, UDamageType::StaticClass());
		Check(Near(Health0 - Survival->GetHealth(), 10.f), TEXT("après le bond : de nouveau touché"));
		if (MyPoise)
		{
			MyPoise->ServerReset();
		}
		Survival->Heal(1000.f);
		// Endurance : vidée, elle attend un peu puis remonte (vérifié plus bas).
		Survival->ConsumeStamina(Survival->GetStamina());
		Check(Survival->GetStamina() <= 0.01f, TEXT("endurance vidée"));
	}

	// La flèche arrive au mannequin quelques images plus tard ; l'endurance remonte : bilans différés.
	struct FTally
	{
		int32 Passed = 0;
		int32 Failed = 0;
	};
	TSharedRef<FTally> Tally = MakeShared<FTally>();
	Tally->Passed = Passed;
	Tally->Failed = Failed;
	auto Later = [Tally](bool bOk, const FString& What)
	{
		(bOk ? Tally->Passed : Tally->Failed)++;
		UE_LOG(LogSelva, Log, TEXT("[Test] %s %s"), bOk ? TEXT("OK    ") : TEXT("ÉCHEC "), *What);
	};
	TWeakObjectPtr<USelvaSurvivalComponent> WeakSurvival = Survival;
	FTimerHandle EarlyHandle;
	World->GetTimerManager().SetTimer(EarlyHandle, FTimerDelegate::CreateWeakLambda(this, [WeakSurvival, Later]()
	{
		if (WeakSurvival.IsValid())
		{
			Later(WeakSurvival->GetStamina() < 1.f, FString::Printf(TEXT("endurance : rien ne remonte pendant le délai (%.1f à 0,6 s)"), WeakSurvival->GetStamina()));
		}
	}), 0.6f, false);
	const float DamageBeforeArrow = Dummy->GetTotalDamage();
	TWeakObjectPtr<ASelvaTrainingDummy> WeakDummy = Dummy;
	FTimerHandle Handle;
	World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [WeakDummy, WeakSurvival, DamageBeforeArrow, Tally, Later]()
	{
		const float Damage = WeakDummy.IsValid() ? WeakDummy->GetTotalDamage() - DamageBeforeArrow : 0.f;
		Later(Damage > 0.f, FString::Printf(TEXT("flèche arrivée sur le mannequin (%.0f dégâts)"), Damage));
		if (WeakSurvival.IsValid())
		{
			Later(WeakSurvival->GetStamina() > 10.f, FString::Printf(TEXT("endurance : remonte après le délai (%.0f à 2 s)"), WeakSurvival->GetStamina()));
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] combattest terminé : %d OK, %d échec(s)"), Tally->Passed, Tally->Failed);
		if (WeakDummy.IsValid())
		{
			WeakDummy->MaxHealth = 150.f;
			WeakDummy->ResetDummy();
		}
	}), 2.f, false);
	ServerEquip(NAME_None);
	return true;
#endif
}
