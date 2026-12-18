// Selva - équipement du joueur (voir l'en-tête).

#include "SelvaEquipmentComponent.h"
#include "SelvaAudio.h"
#include "Components/AudioComponent.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "TimerManager.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaAnimal.h"
#include "SelvaArrow.h"
#include "SelvaBuildCatalog.h"
#include "SelvaBuildSite.h"
#include "SelvaCombatComponent.h"
#include "SelvaCraftRecipe.h"
#include "SelvaCraftingComponent.h"
#include "SelvaEnemyArchetype.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaFireDamageType.h"
#include "SelvaHealthComponent.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaLog.h"
#include "SelvaPlayerState.h"
#include "SelvaSaveSubsystem.h"
#include "SelvaShapes.h"
#include "SelvaSled.h"
#include "SelvaStructureFire.h"
#include "SelvaStructureRecipe.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaSkillsComponent.h"
#include "SelvaTrainingDummy.h"
#include "SelvaZipline.h"
#include "SelvaCacheActors.h"

namespace
{
	// Actions envoyées au serveur.
	enum ESledAction : uint8 { SledPull = 0, SledUse = 1 };
	enum EZipAction : uint8 { ZipRide = 0, ZipSendLogs = 1, ZipRemove = 2, ZipLetGo = 3 };

	constexpr float FlameTickSeconds = 0.2f;
	/** Distance d'un bout de tyrolienne pour envoyer des bûches ou la décrocher (cm). */
	constexpr float ZipEndReach = 400.f;
	/** Distance du câble pour s'y accrocher (cm, depuis les yeux). */
	constexpr float ZipGrabReach = 400.f;
	/** On s'arrête à 1,5 m de l'ancrage d'arrivée. */
	constexpr float ZipEndMargin = 150.f;
	/** Tests : la berge est partout (pas d'eau dans la carte de test). */
	bool bTestPretendWater = false;

	UStaticMeshComponent* MakeGearPart(AActor* Owner, USceneComponent* Parent, const TCHAR* Shape)
	{
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(Owner);
		if (Parent)
		{
			Part->SetupAttachment(Parent);
		}
		Part->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, Shape));
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCanEverAffectNavigation(false);
		Part->SetCastShadow(false);
		Part->RegisterComponent();
		return Part;
	}
}

USelvaEquipmentComponent::USelvaEquipmentComponent()
{
	SetIsReplicatedByDefault(true);
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PlateHealth[0] = 0.f;
	PlateHealth[1] = 0.f;
}

void USelvaEquipmentComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(USelvaEquipmentComponent, bVestWorn);
	DOREPLIFETIME_CONDITION(USelvaEquipmentComponent, PlateHealth, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USelvaEquipmentComponent, FuelSeconds, COND_OwnerOnly);
	DOREPLIFETIME(USelvaEquipmentComponent, bFlaming);
	DOREPLIFETIME(USelvaEquipmentComponent, RideLine);
	DOREPLIFETIME(USelvaEquipmentComponent, RideDirection);
	DOREPLIFETIME(USelvaEquipmentComponent, RideStartAlpha);
	DOREPLIFETIME(USelvaEquipmentComponent, RideStartTime);
}

void USelvaEquipmentComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner()->HasAuthority())
	{
		if (USelvaInventoryComponent* Inventory = GetInventory())
		{
			Inventory->OnItemUsed.AddDynamic(this, &USelvaEquipmentComponent::HandleItemUsed);
			Inventory->OnInventoryChanged.AddDynamic(this, &USelvaEquipmentComponent::HandleInventoryChanged);
		}
	}
}

void USelvaEquipmentComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(FlameTimer);
	}
	if (GetOwner()->HasAuthority())
	{
		if (ASelvaSled* Sled = GetPulledSled())
		{
			Sled->ServerRelease(TEXT("son tireur est parti"));
		}
	}
	TArray<UStaticMeshComponent*> Parts = { VestMesh.Get(), Tracer.Get() };
	for (UStaticMeshComponent* Flame : FlameMeshes)
	{
		Parts.Add(Flame);
	}
	for (UStaticMeshComponent* Part : Parts)
	{
		if (Part)
		{
			Part->DestroyComponent();
		}
	}
	for (UPointLightComponent* Light : { FlameLight.Get(), MuzzleLight.Get() })
	{
		if (Light)
		{
			Light->DestroyComponent();
		}
	}
	FlameMeshes.Reset();
	VestMesh = nullptr;
	Tracer = nullptr;
	FlameLight = nullptr;
	MuzzleLight = nullptr;
	Super::EndPlay(EndPlayReason);
}

// ---------------------------------------------------------------------------------------
// Outils
// ---------------------------------------------------------------------------------------

bool USelvaEquipmentComponent::IsUnderwater(const APawn* Pawn)
{
	const ACharacter* Character = Cast<ACharacter>(Pawn);
	const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	return Movement && Movement->MovementMode == MOVE_Swimming;
}

USelvaInventoryComponent* USelvaEquipmentComponent::GetInventory() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<USelvaInventoryComponent>() : nullptr;
}

const USelvaItemDefinition* USelvaEquipmentComponent::GetHeldWeapon() const
{
	const USelvaCombatComponent* Combat = GetOwner() ? GetOwner()->FindComponentByClass<USelvaCombatComponent>() : nullptr;
	return Combat ? Combat->GetWeapon() : nullptr;
}

bool USelvaEquipmentComponent::IsOwnerAlive() const
{
	const USelvaSurvivalComponent* Survival = GetOwner()->FindComponentByClass<USelvaSurvivalComponent>();
	return !Survival || !Survival->IsDead();
}

void USelvaEquipmentComponent::GetEye(FVector& OutLocation, FVector& OutDirection) const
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
	OutDirection = (Pawn->IsLocallyControlled() ? Pawn->GetControlRotation() : Pawn->GetBaseAimRotation()).Vector();
}

float USelvaEquipmentComponent::GetServerTime() const
{
	const AGameStateBase* GameState = GetWorld()->GetGameState();
	return GameState ? GameState->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
}

void USelvaEquipmentComponent::ShowMessage(const FString& Text, bool bPositive)
{
	Message = Text;
	bMessagePositive = bPositive;
	MessageTime = GetWorld()->GetTimeSeconds();
}

void USelvaEquipmentComponent::Tell(const FString& Text, bool bPositive)
{
	if (Text.IsEmpty())
	{
		return;
	}
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (Pawn && Pawn->IsLocallyControlled())
	{
		ShowMessage(Text, bPositive);
	}
	else
	{
		Client_Message(Text, bPositive);
	}
}

void USelvaEquipmentComponent::Client_Message_Implementation(const FString& Text, bool bPositive)
{
	ShowMessage(Text, bPositive);
}

FString USelvaEquipmentComponent::GetMessage() const
{
	return GetWorld()->GetTimeSeconds() - MessageTime < 2.5f ? Message : FString();
}

float USelvaEquipmentComponent::GetTotalFuel() const
{
	const USelvaInventoryComponent* Inventory = GetInventory();
	return FuelSeconds + (Inventory ? Inventory->CountOf(SelvaItems::Ids::FuelCan) * FuelPerCan : 0.f);
}

// ---------------------------------------------------------------------------------------
// Traîneau
// ---------------------------------------------------------------------------------------

ASelvaSled* USelvaEquipmentComponent::GetPulledSled() const
{
	for (TActorIterator<ASelvaSled> It(GetWorld()); It; ++It)
	{
		if (It->GetPuller() == GetOwner())
		{
			return *It;
		}
	}
	return nullptr;
}

float USelvaEquipmentComponent::GetSpeedFactor() const
{
	const ASelvaSled* Sled = GetPulledSled();
	if (!Sled)
	{
		return 1.f;
	}
	float Factor = Sled->IsLoaded() ? Sled->LoadedSpeedFactor : Sled->EmptySpeedFactor;
	// Montée raide (plus de 20°) : le sol penche vers celui qui avance.
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	if (Movement && Movement->CurrentFloor.bBlockingHit)
	{
		const FVector Normal = Movement->CurrentFloor.HitResult.ImpactNormal;
		const FVector Velocity = Movement->Velocity.GetSafeNormal2D();
		if (Normal.Z < 0.94f && !Velocity.IsNearlyZero() && FVector::DotProduct(Normal.GetSafeNormal2D(), Velocity) < -0.3f)
		{
			Factor = FMath::Min(Factor, Sled->UphillSpeedFactor);
		}
	}
	return Factor;
}

FString USelvaEquipmentComponent::ServerSledAction(ASelvaSled* Sled, uint8 Action)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !IsValid(Sled) || !IsOwnerAlive())
	{
		return FString();
	}
	if (FVector::Dist(Pawn->GetActorLocation(), Sled->GetActorLocation()) > Sled->UseRange + 150.f)
	{
		return TEXT("Trop loin du traîneau");
	}
	return Action == SledPull ? Sled->ServerTogglePull(Pawn) : Sled->ServerUse(Pawn);
}

void USelvaEquipmentComponent::Server_SledAction_Implementation(ASelvaSled* Sled, uint8 Action)
{
	const FString Text = ServerSledAction(Sled, Action);
	Tell(Text, !Text.StartsWith(TEXT("Trop")) && !Text.StartsWith(TEXT("Il")) && !Text.StartsWith(TEXT("Le traîneau ne")));
}

// ---------------------------------------------------------------------------------------
// Gilet et plaques
// ---------------------------------------------------------------------------------------

void USelvaEquipmentComponent::HandleItemUsed(const USelvaItemDefinition* Item, AActor* User)
{
	if (!Item || User != GetOwner())
	{
		return;
	}
	USelvaInventoryComponent* Inventory = GetInventory();
	if (Item->ItemId == SelvaItems::Ids::Vest)
	{
		bVestWorn = !bVestWorn;
		GetOwner()->ForceNetUpdate();
		OnRep_Vest();
		int32 Plates = 0;
		for (int32 i = 0; i < PlateSlots; ++i)
		{
			Plates += PlateHealth[i] > 0.f ? 1 : 0;
		}
		Tell(bVestWorn ? FString::Printf(TEXT("Gilet enfilé (%d plaque(s) sur %d)"), Plates, PlateSlots) : FString(TEXT("Gilet ôté")), true);
		return;
	}
	if (Item->ItemId == SelvaItems::Ids::ArmorPlate && Inventory)
	{
		if (Inventory->CountOf(SelvaItems::Ids::Vest) <= 0)
		{
			Tell(TEXT("Il faut un gilet pour y glisser la plaque"));
			return;
		}
		for (int32 i = 0; i < PlateSlots; ++i)
		{
			if (PlateHealth[i] <= 0.f)
			{
				if (!Inventory->RemoveItem(SelvaItems::Ids::ArmorPlate, 1))
				{
					return;
				}
				PlateHealth[i] = PlateMaxHealth;
				Tell(FString::Printf(TEXT("Plaque glissée dans le gilet (emplacement %d)"), i + 1), true);
				return;
			}
		}
		Tell(TEXT("Les deux emplacements du gilet sont pleins"));
	}
}

void USelvaEquipmentComponent::HandleInventoryChanged()
{
	const USelvaInventoryComponent* Inventory = GetInventory();
	if (!Inventory)
	{
		return;
	}
	if (bVestWorn && Inventory->CountOf(SelvaItems::Ids::Vest) <= 0)
	{
		bVestWorn = false;
		OnRep_Vest();
	}
	const USelvaItemDefinition* Weapon = GetHeldWeapon();
	if (bFlaming && (!Weapon || Weapon->WeaponKind != ESelvaWeaponKind::Flamethrower))
	{
		ServerSetFlaming(false);
	}
}

float USelvaEquipmentComponent::ModifyIncomingDamage(float Damage, const FDamageEvent& DamageEvent)
{
	if (!bVestWorn || Damage <= 0.f)
	{
		return Damage;
	}
	// Le gilet n'arrête pas le feu.
	if (DamageEvent.DamageTypeClass && DamageEvent.DamageTypeClass->IsChildOf(USelvaFireDamageType::StaticClass()))
	{
		return Damage;
	}
	float Remaining = Damage * (1.f - VestReduction);
	for (int32 i = 0; i < PlateSlots; ++i)
	{
		if (PlateHealth[i] > 0.f)
		{
			const float Absorbed = FMath::Min(Remaining * PlateAbsorb, PlateHealth[i]);
			PlateHealth[i] -= Absorbed;
			Remaining -= Absorbed;
			if (PlateHealth[i] <= 0.f)
			{
				PlateHealth[i] = 0.f;
				Tell(TEXT("Une plaque du gilet s'est brisée"));
				UE_LOG(LogSelva, Log, TEXT("[Équipement] %s : plaque %d brisée"), *GetOwner()->GetName(), i + 1);
			}
			break; // une plaque prend le coup
		}
	}
	return Remaining;
}

void USelvaEquipmentComponent::OnRep_Vest()
{
	UpdateVestVisual();
}

void USelvaEquipmentComponent::UpdateVestVisual()
{
	if (GetOwner()->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	if (bVestWorn && !VestMesh)
	{
		// Forme provisoire : un bloc kaki sur le torse, vu par les autres seulement.
		VestMesh = MakeGearPart(GetOwner(), GetOwner()->GetRootComponent(), SelvaShapes::CubePath);
		VestMesh->SetRelativeLocation(FVector(4.f, 0.f, 28.f));
		VestMesh->SetRelativeScale3D(FVector(0.42f, 0.5f, 0.55f));
		VestMesh->SetOwnerNoSee(true);
		SelvaShapes::ApplyColor(VestMesh, FLinearColor(0.2f, 0.22f, 0.14f));
	}
	if (VestMesh)
	{
		VestMesh->SetVisibility(bVestWorn);
	}
}

// ---------------------------------------------------------------------------------------
// Clic gauche
// ---------------------------------------------------------------------------------------

bool USelvaEquipmentComponent::HandlePrimaryPressed()
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const USelvaItemDefinition* Weapon = GetHeldWeapon();
	if (!Pawn || !Weapon)
	{
		return false;
	}
	if (IsRiding())
	{
		return true; // pendu à la corde : les mains sont prises
	}
	const ESelvaWeaponKind Kind = Weapon->WeaponKind;
	if (IsUnderwater(Pawn) && Kind != ESelvaWeaponKind::Harpoon)
	{
		ShowMessage(TEXT("Sous l'eau, seul le fusil-harpon fonctionne"));
		return true;
	}
	if (!IsOwnerAlive())
	{
		return Kind == ESelvaWeaponKind::Harpoon || Kind == ESelvaWeaponKind::Grapple || Kind == ESelvaWeaponKind::Flamethrower || Kind == ESelvaWeaponKind::Firearm;
	}
	const USelvaInventoryComponent* Inventory = GetInventory();
	const float Now = GetWorld()->GetTimeSeconds();
	FVector Eye, Direction;
	GetEye(Eye, Direction);
	switch (Kind)
	{
	case ESelvaWeaponKind::Harpoon:
		if (Now - LastLocalShotTime < Weapon->AttackInterval * 0.95f)
		{
			return true;
		}
		if (!Inventory || Inventory->CountOf(Weapon->AmmoId) <= 0)
		{
			SelvaSound::PlayAt(this, TEXT("Arme.Vide"), Eye);
			ShowMessage(TEXT("Plus de harpon : va ramasser le dernier"));
			return true;
		}
		LastLocalShotTime = Now;
		Server_FireHarpoon(Eye + Direction * 40.f, Direction);
		return true;

	case ESelvaWeaponKind::Grapple:
	{
		if (!Inventory || Inventory->CountOf(SelvaItems::Ids::Rope) <= 0)
		{
			ShowMessage(TEXT("Il faut une corde pour poser une tyrolienne"));
			return true;
		}
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaGrapple), false, Pawn);
		const float Reach = bHasPendingAnchor ? ASelvaZipline::MaxLength + AnchorReach : AnchorReach;
		if (!GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + Direction * Reach, ECC_Visibility, Params) || Hit.GetActor() == nullptr
			|| Hit.GetActor()->IsA<APawn>())
		{
			ShowMessage(TEXT("Rien où accrocher le grappin"));
			return true;
		}
		if (!bHasPendingAnchor)
		{
			bHasPendingAnchor = true;
			PendingAnchor = Hit.ImpactPoint;
			ShowMessage(TEXT("Premier ancrage : vise le second, 60 m au plus (clic droit : annuler)"), true);
			return true;
		}
		const float Length = FVector::Dist(PendingAnchor, Hit.ImpactPoint);
		if (Length > ASelvaZipline::MaxLength)
		{
			ShowMessage(FString::Printf(TEXT("Trop loin : %.0f m, 60 m au plus"), Length / 100.f));
			return true;
		}
		if (Length < ASelvaZipline::MinLength)
		{
			ShowMessage(TEXT("Trop court pour une tyrolienne"));
			return true;
		}
		bHasPendingAnchor = false;
		Server_PlaceZipline(PendingAnchor, Hit.ImpactPoint);
		return true;
	}

	case ESelvaWeaponKind::Flamethrower:
		if (GetTotalFuel() <= 0.f)
		{
			ShowMessage(TEXT("Plus d'essence"));
			return true;
		}
		bTriggerHeld = true;
		Server_SetFlaming(true);
		return true;

	case ESelvaWeaponKind::Firearm:
		bTriggerHeld = Weapon->bAutomatic;
		LocalFireOnce();
		return true;

	default:
		return false;
	}
}

void USelvaEquipmentComponent::HandlePrimaryReleased()
{
	const USelvaItemDefinition* Weapon = GetHeldWeapon();
	if (bTriggerHeld && Weapon && Weapon->WeaponKind == ESelvaWeaponKind::Flamethrower)
	{
		Server_SetFlaming(false);
	}
	bTriggerHeld = false;
}

void USelvaEquipmentComponent::LocalFireOnce()
{
	const USelvaItemDefinition* Weapon = GetHeldWeapon();
	const USelvaInventoryComponent* Inventory = GetInventory();
	if (!Weapon || Weapon->WeaponKind != ESelvaWeaponKind::Firearm || !Inventory)
	{
		bTriggerHeld = false;
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now - LastLocalShotTime < Weapon->AttackInterval * 0.95f)
	{
		return;
	}
	if (Inventory->CountOf(Weapon->AmmoId) <= 0)
	{
		SelvaSound::PlayAt(this, TEXT("Arme.Vide"), GetOwner()->GetActorLocation());
		ShowMessage(TEXT("Plus de munitions"));
		bTriggerHeld = false;
		return;
	}
	LastLocalShotTime = Now;
	FVector Eye, Direction;
	GetEye(Eye, Direction);
	Server_FireShot(Eye, Direction);
}

bool USelvaEquipmentComponent::ToggleScope()
{
	if (bHasPendingAnchor)
	{
		bHasPendingAnchor = false;
		ShowMessage(TEXT("Ancrage annulé"));
		return true;
	}
	const USelvaItemDefinition* Weapon = GetHeldWeapon();
	UCameraComponent* Camera = GetOwner()->FindComponentByClass<UCameraComponent>();
	if (!Camera)
	{
		return false;
	}
	if (!bScoped && (!Weapon || Weapon->ScopeFov <= 0.f))
	{
		return false;
	}
	if (!bScoped)
	{
		UnscopedFov = Camera->FieldOfView;
		Camera->SetFieldOfView(Weapon->ScopeFov);
	}
	else
	{
		Camera->SetFieldOfView(UnscopedFov);
	}
	bScoped = !bScoped;
	return true;
}

// ---------------------------------------------------------------------------------------
// Fusil-harpon
// ---------------------------------------------------------------------------------------

void USelvaEquipmentComponent::Server_FireHarpoon_Implementation(FVector_NetQuantize Origin, FVector_NetQuantizeNormal Direction)
{
	const FString Text = ServerFireHarpoon(Origin, Direction);
	Tell(Text, Text.StartsWith(TEXT("Un poisson")));
}

FString USelvaEquipmentComponent::ServerFireHarpoon(const FVector& Origin, const FVector& Direction, float ForcedFishRoll)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	USelvaInventoryComponent* Inventory = GetInventory();
	const USelvaItemDefinition* Weapon = GetHeldWeapon();
	const float Now = GetWorld()->GetTimeSeconds();
	if (!Pawn || !Inventory || !Weapon || Weapon->WeaponKind != ESelvaWeaponKind::Harpoon || !IsOwnerAlive()
		|| Now - LastHarpoonServerTime < Weapon->AttackInterval * 0.8f)
	{
		return FString();
	}
	FVector Eye, Aim;
	GetEye(Eye, Aim);
	if (FVector::Dist(Origin, Eye) > 250.f)
	{
		return FString();
	}
	if (Inventory->CountOf(Weapon->AmmoId) <= 0)
	{
		return TEXT("Plus de harpon : va ramasser le dernier");
	}
	LastHarpoonServerTime = Now;
	const FVector Dir = Direction.GetSafeNormal();

	// Pêche : tiré vers l'eau depuis la berge, le harpon (attaché) revient, parfois avec un poisson.
	const float PitchDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Dir.Z, -1.f, 1.f)));
	const ACharacter* Character = Cast<ACharacter>(Pawn);
	const FVector Feet = Pawn->GetActorLocation() - FVector(0.f, 0.f, Character ? Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f);
	if (PitchDeg < -FishMinPitch && (bTestPretendWater || USelvaCraftingComponent::IsNearWater(GetWorld(), Feet)))
	{
		const float Roll = ForcedFishRoll >= 0.f ? ForcedFishRoll : FMath::FRand();
		UE_LOG(LogSelva, Log, TEXT("[Équipement] %s pêche au harpon : %s"), *Pawn->GetName(), Roll < FishChance ? TEXT("poisson") : TEXT("raté"));
		if (Roll >= FishChance)
		{
			return TEXT("Raté. Le harpon revient au bout de sa ligne");
		}
		if (Inventory->AddItem(SelvaItems::Ids::RawFish, 1) <= 0)
		{
			ASelvaItemPickup::SpawnPickup(GetWorld(), SelvaItems::Ids::RawFish, 1, Feet + Pawn->GetActorForwardVector() * 60.f, Pawn->GetActorRotation().Yaw);
			return TEXT("Un poisson ! Trop chargé : il est à tes pieds");
		}
		return TEXT("Un poisson !");
	}

	USelvaCombatComponent* WearCombat = Pawn->FindComponentByClass<USelvaCombatComponent>();
	if (WearCombat && WearCombat->IsBroken(Weapon->ItemId))
	{
		return FString::Printf(TEXT("%s est cassé : Q pour le réparer"), *Weapon->DisplayName.ToString());
	}
	const USelvaItemDefinition* AmmoDef = SelvaItems::Find(Weapon->AmmoId);
	if (!AmmoDef || !Inventory->RemoveItem(Weapon->AmmoId, 1))
	{
		return TEXT("Plus de harpon");
	}
	// Compétence Chance : le harpon n'est parfois pas usé.
	if (USelvaSkillsComponent::RollLuckFor(Pawn))
	{
		Inventory->AddItem(Weapon->AmmoId, 1);
	}
	if (WearCombat)
	{
		WearCombat->ServerWear(Weapon->ItemId, 1);
	}
	FActorSpawnParameters Params;
	Params.Owner = Pawn;
	Params.Instigator = Pawn;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASelvaArrow* Harpoon = GetWorld()->SpawnActor<ASelvaArrow>(ASelvaArrow::StaticClass(), Origin, Dir.Rotation(), Params);
	if (!Harpoon)
	{
		Inventory->AddItem(Weapon->AmmoId, 1);
		return FString();
	}
	Harpoon->MakeHarpoon();
	Harpoon->Launch(Dir, HarpoonSpeed, AmmoDef->ProjectileDamage, Weapon->AmmoId, 1.f);
	SelvaSound::PlayAtAll(this, TEXT("Harpon.Tir"), Origin);
	SelvaAI::ReportNoise(Pawn, Origin, 0.4f, TAG_SelvaNoise_Impact, 600.f);
	UE_LOG(LogSelva, Log, TEXT("[Équipement] %s tire un harpon (%.0f dégâts, %d restant(s))"), *Pawn->GetName(), AmmoDef->ProjectileDamage, Inventory->CountOf(Weapon->AmmoId));
	return FString();
}

// ---------------------------------------------------------------------------------------
// Armes à feu
// ---------------------------------------------------------------------------------------

void USelvaEquipmentComponent::Server_FireShot_Implementation(FVector_NetQuantize Origin, FVector_NetQuantizeNormal Direction)
{
	Tell(ServerFireShot(Origin, Direction));
}

FString USelvaEquipmentComponent::ServerFireShot(const FVector& Origin, const FVector& Direction)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	USelvaInventoryComponent* Inventory = GetInventory();
	const USelvaItemDefinition* Weapon = GetHeldWeapon();
	const float Now = GetWorld()->GetTimeSeconds();
	if (!Pawn || !Inventory || !Weapon || Weapon->WeaponKind != ESelvaWeaponKind::Firearm || !IsOwnerAlive()
		|| Now - LastShotServerTime < Weapon->AttackInterval * 0.8f)
	{
		return FString();
	}
	if (IsUnderwater(Pawn))
	{
		return TEXT("Sous l'eau, seul le fusil-harpon fonctionne");
	}
	FVector Eye, Aim;
	GetEye(Eye, Aim);
	if (FVector::Dist(Origin, Eye) > 250.f)
	{
		return FString();
	}
	USelvaCombatComponent* WearCombat = Pawn->FindComponentByClass<USelvaCombatComponent>();
	if (WearCombat && WearCombat->IsBroken(Weapon->ItemId))
	{
		return FString::Printf(TEXT("%s est enrayé : Q pour le réparer"), *Weapon->DisplayName.ToString());
	}
	if (!Inventory->RemoveItem(Weapon->AmmoId, 1))
	{
		return TEXT("Plus de munitions");
	}
	// Compétence Chance : la cartouche n'est parfois pas usée.
	if (USelvaSkillsComponent::RollLuckFor(Pawn))
	{
		Inventory->AddItem(Weapon->AmmoId, 1);
	}
	LastShotServerTime = Now;
	if (WearCombat)
	{
		WearCombat->ServerWear(Weapon->ItemId, 1); // chaque tir use l'arme
	}
	const FVector Dir = FMath::VRandCone(Direction.GetSafeNormal(), FMath::DegreesToRadians(FMath::Max(Weapon->Spread, 0.f)));
	const FVector End = Origin + Dir * Weapon->FireRange;

	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_Pawn);
	Objects.AddObjectTypesToQuery(ECC_PhysicsBody);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaShot), true, Pawn);
	// La balle traverse ce qui n'arrête rien (flèches et harpons en vol, objets au sol, traîneau, corde, flammes).
	TArray<FHitResult> Hits;
	GetWorld()->LineTraceMultiByObjectType(Hits, Origin, End, Objects, Params);
	FHitResult Hit;
	bool bHit = false;
	for (const FHitResult& Candidate : Hits)
	{
		const AActor* Actor = Candidate.GetActor();
		if (Actor && (Actor->IsA<ASelvaArrow>() || Actor->IsA<ASelvaItemPickup>() || Actor->IsA<ASelvaSled>() || Actor->IsA<ASelvaZipline>()
			|| Actor->IsA<ASelvaStructureFire>()))
		{
			continue;
		}
		Hit = Candidate;
		bHit = true;
		break;
	}
	const USelvaCombatComponent* Combat = Pawn->FindComponentByClass<USelvaCombatComponent>();
	AActor* Target = bHit ? Hit.GetActor() : nullptr;
	float Applied = 0.f;
	if (Target && ASelvaArrow::IsCombatTarget(Target, Pawn, Combat && Combat->bFriendlyFire))
	{
		Applied = UGameplayStatics::ApplyPointDamage(Target, Weapon->ProjectileDamage, Dir, Hit, Pawn->GetController(), Pawn, UDamageType::StaticClass());
	}
	// Une arme à feu s'entend de très loin : la forêt vient voir.
	// Le silencieux de la cache (dans le sac) étouffe le pistolet.
	SelvaAI::ReportNoise(Pawn, Origin, 1.f, TAG_SelvaNoise_Impact, SelvaCache::GetShotNoiseRange(Pawn, Weapon->AmmoId, Weapon->ScopeFov > 0.f ? 9000.f : 7000.f));
	Multicast_Shot(Origin + Dir * 60.f - FVector(0.f, 0.f, 12.f), bHit ? Hit.ImpactPoint : End);
	UE_LOG(LogSelva, Log, TEXT("[Équipement] %s tire au %s : %s (%.0f dégâts), %d munition(s)"), *Pawn->GetName(), *Weapon->DisplayName.ToString(),
		Target ? *Target->GetName() : TEXT("rien"), Applied, Inventory->CountOf(Weapon->AmmoId));
	return FString();
}

void USelvaEquipmentComponent::Multicast_Shot_Implementation(FVector_NetQuantize Muzzle, FVector_NetQuantize End)
{
	if (GetOwner()->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	// Coup de feu : détonation proche (60 m) et queue lointaine qui porte dans la jungle.
	if (const USelvaItemDefinition* Gun = GetHeldWeapon())
	{
		SelvaSound::PlayAt(this, Gun->ScopeFov > 0.f ? FName(TEXT("Sniper.Tir")) : (Gun->bAutomatic ? FName(TEXT("M4.Tir")) : FName(TEXT("Pistolet.Tir"))), Muzzle);
	}
	SelvaSound::PlayAt(this, TEXT("Arme.Queue"), Muzzle);
	SelvaSound::PlayAt(this, SelvaSound::ImpactKeyFor(nullptr, nullptr, TEXT("Impact.Pierre")), End, 0.5f);
	// Éclair et traçante provisoires (un dixième de seconde).
	if (!MuzzleLight)
	{
		MuzzleLight = NewObject<UPointLightComponent>(GetOwner());
		MuzzleLight->SetupAttachment(GetOwner()->GetRootComponent());
		MuzzleLight->SetUsingAbsoluteLocation(true);
		MuzzleLight->RegisterComponent();
		MuzzleLight->SetLightColor(FLinearColor(1.f, 0.8f, 0.45f));
		MuzzleLight->SetIntensityUnits(ELightUnits::Candelas);
		MuzzleLight->SetIntensity(600.f);
		MuzzleLight->SetAttenuationRadius(1200.f);
		MuzzleLight->SetCastShadows(false);
	}
	if (!Tracer)
	{
		Tracer = MakeGearPart(GetOwner(), GetOwner()->GetRootComponent(), SelvaShapes::CylinderPath);
		Tracer->SetUsingAbsoluteLocation(true);
		Tracer->SetUsingAbsoluteRotation(true);
		Tracer->SetUsingAbsoluteScale(true);
		SelvaShapes::ApplyGhost(Tracer, FLinearColor(1.f, 0.85f, 0.5f), 0.5f);
	}
	const FVector Span = FVector(End) - FVector(Muzzle);
	MuzzleLight->SetWorldLocation(Muzzle);
	MuzzleLight->SetVisibility(true);
	Tracer->SetWorldLocationAndRotation((FVector(Muzzle) + FVector(End)) * 0.5f, FRotationMatrix::MakeFromZ(Span.GetSafeNormal()).Rotator());
	Tracer->SetWorldScale3D(FVector(0.012f, 0.012f, FMath::Max(Span.Size(), 1.f) / 100.f));
	Tracer->SetVisibility(true);
	MuzzleTime = GetWorld()->GetTimeSeconds();
}

// ---------------------------------------------------------------------------------------
// Lance-flammes
// ---------------------------------------------------------------------------------------

void USelvaEquipmentComponent::Server_SetFlaming_Implementation(bool bOn)
{
	ServerSetFlaming(bOn);
}

void USelvaEquipmentComponent::ServerSetFlaming(bool bOn)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn)
	{
		return;
	}
	if (bOn)
	{
		const USelvaItemDefinition* Weapon = GetHeldWeapon();
		USelvaInventoryComponent* Inventory = GetInventory();
		if (!Weapon || Weapon->WeaponKind != ESelvaWeaponKind::Flamethrower || !IsOwnerAlive() || bFlaming || !Inventory)
		{
			return;
		}
		if (IsUnderwater(Pawn))
		{
			Tell(TEXT("Sous l'eau, seul le fusil-harpon fonctionne"));
			return;
		}
		if (FuelSeconds <= 0.f)
		{
			if (!Inventory->RemoveItem(SelvaItems::Ids::FuelCan, 1))
			{
				Tell(TEXT("Plus d'essence"));
				return;
			}
			FuelSeconds += FuelPerCan;
		}
		bFlaming = true;
		GetWorld()->GetTimerManager().SetTimer(FlameTimer, this, &USelvaEquipmentComponent::ServerFlameTick, FlameTickSeconds, true);
	}
	else
	{
		if (!bFlaming)
		{
			return;
		}
		bFlaming = false;
		GetWorld()->GetTimerManager().ClearTimer(FlameTimer);
	}
	GetOwner()->ForceNetUpdate();
	OnRep_Flaming();
}

void USelvaEquipmentComponent::ServerFlameTick()
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	const USelvaItemDefinition* Weapon = GetHeldWeapon();
	USelvaInventoryComponent* Inventory = GetInventory();
	if (!Pawn || !Inventory || !Weapon || Weapon->WeaponKind != ESelvaWeaponKind::Flamethrower || !IsOwnerAlive() || IsUnderwater(Pawn))
	{
		ServerSetFlaming(false);
		return;
	}
	// Essence : le réservoir se vide vite, un nouveau bidon s'y verse tout seul.
	FuelSeconds -= FlameTickSeconds;
	if (FuelSeconds <= 0.f)
	{
		if (Inventory->RemoveItem(SelvaItems::Ids::FuelCan, 1))
		{
			FuelSeconds += FuelPerCan;
			Tell(TEXT("Nouveau bidon dans le réservoir"), true);
		}
		else
		{
			FuelSeconds = 0.f;
			ServerSetFlaming(false);
			Tell(TEXT("Plus d'essence"));
			return;
		}
	}

	FVector Eye, Dir;
	GetEye(Eye, Dir);
	const USelvaCombatComponent* Combat = Pawn->FindComponentByClass<USelvaCombatComponent>();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaFlame), false, Pawn);

	// Créatures (et mannequin) dans le cône, sans mur entre la flamme et elles.
	TArray<FOverlapResult> Overlaps;
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_Pawn);
	Objects.AddObjectTypesToQuery(ECC_PhysicsBody);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	GetWorld()->OverlapMultiByObjectType(Overlaps, Eye, FQuat::Identity, Objects, FCollisionShape::MakeSphere(FlameRange), Params);
	TSet<AActor*> Burnt;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* Target = Overlap.GetActor();
		if (!Target || Burnt.Contains(Target) || !ASelvaArrow::IsCombatTarget(Target, Pawn, Combat && Combat->bFriendlyFire))
		{
			continue;
		}
		FVector Origin, Extent;
		Target->GetActorBounds(true, Origin, Extent);
		const FVector ToTarget = Origin - Eye;
		const float Along = FVector::DotProduct(ToTarget, Dir);
		if (Along <= 0.f || Along > FlameRange + Extent.Size2D())
		{
			continue;
		}
		// Dans le cône, avec la largeur de la cible.
		const float Off = (ToTarget - Dir * Along).Size();
		if (Off > Along * FMath::Tan(FMath::DegreesToRadians(FlameHalfAngle)) + Extent.Size2D() * 0.6f)
		{
			continue;
		}
		FHitResult Wall;
		FCollisionQueryParams WallParams(SCENE_QUERY_STAT(SelvaFlameWall), false, Pawn);
		WallParams.AddIgnoredActor(Target);
		if (GetWorld()->LineTraceSingleByChannel(Wall, Eye, Origin, ECC_Visibility, WallParams) && Wall.GetActor() && !Wall.GetActor()->IsA<ASelvaBuildSite>())
		{
			continue;
		}
		Burnt.Add(Target);
		UGameplayStatics::ApplyDamage(Target, FlameDamage, Pawn->GetController(), Pawn, USelvaFireDamageType::StaticClass());
	}

	// Constructions en bois touchées : elles prennent feu.
	for (TActorIterator<ASelvaBuildSite> It(GetWorld()); It; ++It)
	{
		ASelvaBuildSite* Site = *It;
		if (!Site->IsFlammable() || ASelvaStructureFire::FindFor(Site))
		{
			continue;
		}
		// Emprise de la structure (pièces visibles, même pour un plan sans collision).
		FVector Origin, Extent;
		Site->GetActorBounds(false, Origin, Extent);
		if (Extent.IsNearlyZero())
		{
			Origin = Site->GetActorLocation() + FVector(0.f, 0.f, 100.f);
			Extent = FVector(150.f, 150.f, 100.f);
		}
		const float Along = FMath::Clamp(FVector::DotProduct(Origin - Eye, Dir), 0.f, FlameRange);
		const FVector Axis = Eye + Dir * Along;
		const FBox Box(Origin - Extent, Origin + Extent);
		const float Reach = 60.f + Along * FMath::Tan(FMath::DegreesToRadians(FlameHalfAngle));
		if (FVector::DotProduct(Origin - Eye, Dir) > -100.f && Box.ComputeSquaredDistanceToPoint(Axis) < Reach * Reach)
		{
			ASelvaStructureFire::Ignite(Site, Pawn);
		}
	}

	const float Now = GetWorld()->GetTimeSeconds();
	if (Now - LastFlameNoiseTime > 1.f)
	{
		LastFlameNoiseTime = Now;
		SelvaAI::ReportNoise(Pawn, Eye, 0.9f, TAG_SelvaNoise_Impact, 3000.f);
	}
}

void USelvaEquipmentComponent::OnRep_Flaming()
{
	UpdateFlameVisual();
}

void USelvaEquipmentComponent::UpdateFlameVisual()
{
	if (GetOwner()->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	// Son : allumage puis boucle attachée au porteur ; extinction à l'arrêt.
	if (bFlaming && !FlameAudio.IsValid())
	{
		SelvaSound::PlayAt(this, TEXT("LanceFlammes.Allume"), GetOwner()->GetActorLocation());
		FlameAudio = SelvaSound::Attach(GetOwner()->GetRootComponent(), TEXT("LanceFlammes.Boucle"), 1.f, false);
		bFlameAudioOn = true;
	}
	else if (!bFlaming && bFlameAudioOn)
	{
		bFlameAudioOn = false;
		if (UAudioComponent* Loop = FlameAudio.Get())
		{
			Loop->FadeOut(0.3f, 0.f);
		}
		FlameAudio = nullptr;
		SelvaSound::PlayAt(this, TEXT("LanceFlammes.Eteint"), GetOwner()->GetActorLocation());
	}
	if (bFlaming && FlameMeshes.IsEmpty())
	{
		// Forme provisoire : trois cônes orangés translucides et une lumière.
		for (int32 i = 0; i < 3; ++i)
		{
			UStaticMeshComponent* Flame = MakeGearPart(GetOwner(), GetOwner()->GetRootComponent(), SelvaShapes::ConePath);
			Flame->SetUsingAbsoluteLocation(true);
			Flame->SetUsingAbsoluteRotation(true);
			Flame->SetUsingAbsoluteScale(true);
			SelvaShapes::ApplyGhost(Flame, i == 0 ? FLinearColor(1.f, 0.85f, 0.3f) : FLinearColor(1.f, 0.4f, 0.05f), 0.35f);
			FlameMeshes.Add(Flame);
		}
		FlameLight = NewObject<UPointLightComponent>(GetOwner());
		FlameLight->SetupAttachment(GetOwner()->GetRootComponent());
		FlameLight->SetUsingAbsoluteLocation(true);
		FlameLight->RegisterComponent();
		FlameLight->SetLightColor(FLinearColor(1.f, 0.5f, 0.15f));
		FlameLight->SetIntensityUnits(ELightUnits::Candelas);
		FlameLight->SetIntensity(500.f);
		FlameLight->SetAttenuationRadius(1600.f);
		FlameLight->SetCastShadows(false);
	}
	for (UStaticMeshComponent* Flame : FlameMeshes)
	{
		if (Flame)
		{
			Flame->SetVisibility(bFlaming);
		}
	}
	if (FlameLight)
	{
		FlameLight->SetVisibility(bFlaming);
	}
}

// ---------------------------------------------------------------------------------------
// Grappin et tyroliennes
// ---------------------------------------------------------------------------------------

void USelvaEquipmentComponent::Server_PlaceZipline_Implementation(FVector_NetQuantize A, FVector_NetQuantize B)
{
	const FString Text = ServerPlaceZipline(A, B);
	Tell(Text, Text.StartsWith(TEXT("Tyrolienne")));
}

FString USelvaEquipmentComponent::ServerPlaceZipline(const FVector& A, const FVector& B)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	USelvaInventoryComponent* Inventory = GetInventory();
	const USelvaItemDefinition* Weapon = GetHeldWeapon();
	const float Now = GetWorld()->GetTimeSeconds();
	if (!Pawn || !Inventory || !IsOwnerAlive() || Now - LastZiplineServerTime < 0.5f)
	{
		return FString();
	}
	if (!Weapon || Weapon->WeaponKind != ESelvaWeaponKind::Grapple)
	{
		return TEXT("Il faut le grappin en main");
	}
	if (Inventory->CountOf(SelvaItems::Ids::Rope) <= 0)
	{
		return TEXT("Il faut une corde pour poser une tyrolienne");
	}
	FVector Eye, Aim;
	GetEye(Eye, Aim);
	if (FVector::Dist(Eye, A) > AnchorReach + 300.f)
	{
		return TEXT("Le premier ancrage est trop loin de toi");
	}
	const float Length = FVector::Dist(A, B);
	if (Length > ASelvaZipline::MaxLength + 50.f)
	{
		return TEXT("Trop loin : 60 m au plus");
	}
	if (Length < ASelvaZipline::MinLength)
	{
		return TEXT("Trop court pour une tyrolienne");
	}
	// La corde doit passer librement (on ignore le premier et le dernier mètre, contre les troncs).
	const FVector Dir = (B - A).GetSafeNormal();
	FHitResult Block;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaZipLine), false, Pawn);
	if (GetWorld()->LineTraceSingleByChannel(Block, A + Dir * 100.f, B - Dir * 100.f, ECC_Visibility, Params))
	{
		return FString::Printf(TEXT("La corde accroche %s en chemin"), Block.GetActor() ? TEXT("quelque chose") : TEXT("le relief"));
	}
	if (!Inventory->RemoveItem(SelvaItems::Ids::Rope, 1))
	{
		return FString();
	}
	LastZiplineServerTime = Now;
	ASelvaZipline* Line = ASelvaZipline::SpawnZipline(GetWorld(), A, B, Pawn);
	if (!Line)
	{
		Inventory->AddItem(SelvaItems::Ids::Rope, 1);
		return FString();
	}
	return FString::Printf(TEXT("Tyrolienne posée : %.0f m (E : descendre, F près d'un bout : décrocher)"), Length / 100.f);
}

void USelvaEquipmentComponent::Server_ZiplineAction_Implementation(ASelvaZipline* Line, uint8 Action)
{
	const FString Text = ServerZiplineAction(Line, Action);
	Tell(Text, Text.StartsWith(TEXT("Bûche")) || Text.StartsWith(TEXT("Tyrolienne décrochée")));
}

FString USelvaEquipmentComponent::ServerZiplineAction(ASelvaZipline* Line, uint8 Action)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !IsOwnerAlive())
	{
		return FString();
	}
	if (Action == ZipLetGo)
	{
		ServerStopRide();
		return FString();
	}
	if (!IsValid(Line) || IsRiding())
	{
		return FString();
	}
	FVector Eye, Aim;
	GetEye(Eye, Aim);
	float EndDistance = 0.f;
	const int32 NearestEnd = Line->GetNearestEnd(Pawn->GetActorLocation(), EndDistance);
	if (Action == ZipSendLogs)
	{
		ASelvaPlayerState* PS = Pawn->GetPlayerState<ASelvaPlayerState>();
		const int32 Logs = PS ? PS->GetLogCount() : 0;
		if (Logs <= 0)
		{
			return TEXT("Tu ne portes pas de bûche");
		}
		if (EndDistance > ZipEndReach + 150.f)
		{
			return TEXT("Approche-toi d'un bout de la tyrolienne");
		}
		if (!PS->TrySpendLogs(Logs))
		{
			return FString();
		}
		Line->ServerSendLogs(Logs, NearestEnd == 0);
		return FString::Printf(TEXT("Bûche(s) envoyée(s) : %d, à l'autre bout"), Logs);
	}
	if (Action == ZipRemove)
	{
		if (Line->IsFixedRoute())
		{
			return TEXT("Cette tyrolienne est fixée : on ne la décroche pas");
		}
		if (EndDistance > ZipEndReach + 150.f)
		{
			return TEXT("Approche-toi d'un bout pour la décrocher");
		}
		for (TActorIterator<APawn> It(GetWorld()); It; ++It)
		{
			const USelvaEquipmentComponent* Other = It->FindComponentByClass<USelvaEquipmentComponent>();
			if (Other && Other->RideLine == Line)
			{
				return TEXT("Quelqu'un descend : attends qu'il arrive");
			}
		}
		if (USelvaInventoryComponent* Inventory = GetInventory(); !Inventory || Inventory->AddItem(SelvaItems::Ids::Rope, 1) <= 0)
		{
			ASelvaItemPickup::SpawnPickup(GetWorld(), SelvaItems::Ids::Rope, 1, Pawn->GetActorLocation(), 0.f);
		}
		UE_LOG(LogSelva, Log, TEXT("[Équipement] %s décroche %s"), *Pawn->GetName(), *Line->GetName());
		Line->Destroy();
		return TEXT("Tyrolienne décrochée, la corde revient");
	}
	// Descendre.
	if (Line->GetDistanceToCable(Eye) > ZipGrabReach + 150.f)
	{
		return TEXT("Trop loin de la corde");
	}
	const float Length = FMath::Max(Line->GetLength(), 1.f);
	const float Margin = FMath::Min(ZipEndMargin / Length, 0.45f);
	const float Alpha = FMath::Clamp(Line->GetClosestAlpha(Eye), Margin, 1.f - Margin);
	const int32 Direction = Line->GetRideDirection(Alpha);
	if (Direction == 0)
	{
		return TEXT("Elle monte : on ne remonte pas une tyrolienne");
	}
	if ((Direction > 0 && Alpha >= 1.f - Margin - 0.01f) || (Direction < 0 && Alpha <= Margin + 0.01f))
	{
		return TEXT("Tu es déjà en bas de la corde");
	}
	if (ASelvaSled* Sled = GetPulledSled())
	{
		Sled->ServerRelease(TEXT("son tireur prend la tyrolienne"));
	}
	RideLine = Line;
	RideDirection = static_cast<int8>(Direction);
	RideStartAlpha = Alpha;
	RideStartTime = GetServerTime();
	GetOwner()->ForceNetUpdate();
	OnRep_Ride();
	UE_LOG(LogSelva, Log, TEXT("[Équipement] %s descend %s vers %s (départ %.0f %%)"), *Pawn->GetName(), *Line->GetName(), Direction > 0 ? TEXT("B") : TEXT("A"), Alpha * 100.f);
	return FString();
}

void USelvaEquipmentComponent::ServerStopRide(bool bFall)
{
	if (!RideLine)
	{
		return;
	}
	UE_LOG(LogSelva, Log, TEXT("[Équipement] %s quitte la tyrolienne en %s"), *GetOwner()->GetName(), *GetOwner()->GetActorLocation().ToCompactString());
	RideLine = nullptr;
	RideDirection = 0;
	GetOwner()->ForceNetUpdate();
	OnRep_Ride();
}

bool USelvaEquipmentComponent::GetRidePoint(FVector& OutLocation) const
{
	if (!RideLine || RideDirection == 0)
	{
		return false;
	}
	const float Length = FMath::Max(RideLine->GetLength(), 1.f);
	const float Margin = FMath::Min(ZipEndMargin / Length, 0.45f);
	const float Elapsed = FMath::Max(GetServerTime() - RideStartTime, 0.f);
	float Alpha = RideStartAlpha + RideDirection * Elapsed * RideLine->RideSpeed / Length;
	const bool bArrived = RideDirection > 0 ? Alpha >= 1.f - Margin : Alpha <= Margin;
	Alpha = FMath::Clamp(Alpha, Margin, 1.f - Margin);
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	const float HalfHeight = Character ? Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
	const FVector Cable = RideLine->GetPointAt(Alpha);
	OutLocation = Cable - FVector(0.f, 0.f, HalfHeight + 45.f);
	// Près du sol (arrivée basse) : les pieds frôlent le sol, jamais dessous.
	FHitResult Ground;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaRideGround), false, GetOwner());
	Params.AddIgnoredActor(RideLine);
	if (GetWorld()->LineTraceSingleByChannel(Ground, Cable, Cable - FVector(0.f, 0.f, HalfHeight * 2.f + 60.f), ECC_WorldStatic, Params))
	{
		OutLocation.Z = FMath::Max(OutLocation.Z, Ground.ImpactPoint.Z + HalfHeight + 3.f);
	}
	return !bArrived;
}

void USelvaEquipmentComponent::OnRep_Ride()
{
	ApplyRideMovement(RideLine != nullptr);
}

void USelvaEquipmentComponent::ApplyRideMovement(bool bStart)
{
	ACharacter* Character = Cast<ACharacter>(GetOwner());
	UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	if (!Movement || bRideApplied == bStart)
	{
		return;
	}
	bRideApplied = bStart;
	const bool bAuthorityOrOwner = Character->HasAuthority() || Character->IsLocallyControlled();
	if (bAuthorityOrOwner)
	{
		// Pendu à la corde : le mouvement est posé à la main des deux côtés (même calcul, horloge du serveur).
		Movement->StopMovementImmediately();
		Movement->SetMovementMode(bStart ? MOVE_Custom : MOVE_Falling);
	}
	if (Character->HasAuthority())
	{
		Movement->bIgnoreClientMovementErrorChecksAndCorrection = bStart;
		Movement->bServerAcceptClientAuthoritativePosition = bStart;
	}
	if (Character->IsLocallyControlled())
	{
		if (AController* Controller = Character->GetController())
		{
			Controller->SetIgnoreMoveInput(bStart);
		}
	}
}

void USelvaEquipmentComponent::TickRide()
{
	ACharacter* Character = Cast<ACharacter>(GetOwner());
	if (!Character)
	{
		return;
	}
	if (RideLine && !bRideApplied)
	{
		ApplyRideMovement(true);
	}
	if (!RideLine)
	{
		return;
	}
	if (Character->HasAuthority() && (!IsValid(RideLine) || !IsOwnerAlive()))
	{
		ServerStopRide();
		return;
	}
	if (!Character->HasAuthority() && !Character->IsLocallyControlled())
	{
		return; // les autres voient le mouvement répliqué
	}
	FVector Point;
	const bool bGoing = GetRidePoint(Point);
	const FVector Previous = Character->GetActorLocation();
	Character->SetActorLocation(Point, false, nullptr, ETeleportType::None);
	if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
	{
		const float Delta = FMath::Max(GetWorld()->GetDeltaSeconds(), 0.001f);
		Movement->Velocity = (Point - Previous) / Delta;
	}
	if (!bGoing && Character->HasAuthority())
	{
		ServerStopRide();
	}
}

// ---------------------------------------------------------------------------------------
// E et F
// ---------------------------------------------------------------------------------------

void USelvaEquipmentComponent::UpdateAimedGear()
{
	AimedGear = nullptr;
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !Pawn->IsLocallyControlled())
	{
		return;
	}
	FVector Eye, Dir;
	GetEye(Eye, Dir);
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaGearAim), false, Pawn);
	if (GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + Dir * ZipGrabReach, ECC_Visibility, Params))
	{
		AActor* Actor = Hit.GetActor();
		if (Actor && (Actor->IsA<ASelvaSled>() || Actor->IsA<ASelvaZipline>()))
		{
			AimedGear = Actor;
		}
	}
}

FString USelvaEquipmentComponent::GetAimText() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (IsRiding())
	{
		return TEXT("Tyrolienne   E : lâcher");
	}
	if (const ASelvaSled* Sled = Cast<ASelvaSled>(AimedGear.Get()))
	{
		return Sled->GetAimText(Pawn);
	}
	if (const ASelvaZipline* Line = Cast<ASelvaZipline>(AimedGear.Get()))
	{
		return Line->GetAimText(Pawn);
	}
	if (bHasPendingAnchor)
	{
		return FString::Printf(TEXT("Grappin : second ancrage (%.0f m du premier)   clic droit : annuler"),
			FVector::Dist(PendingAnchor, Pawn->GetActorLocation()) / 100.f);
	}
	return FString();
}

bool USelvaEquipmentComponent::HandleInteract()
{
	if (IsRiding())
	{
		Server_ZiplineAction(RideLine, ZipLetGo);
		return true;
	}
	if (ASelvaSled* Sled = Cast<ASelvaSled>(AimedGear.Get()))
	{
		Server_SledAction(Sled, SledUse);
		return true;
	}
	if (ASelvaZipline* Line = Cast<ASelvaZipline>(AimedGear.Get()))
	{
		const APawn* Pawn = Cast<APawn>(GetOwner());
		const ASelvaPlayerState* PS = Pawn ? Pawn->GetPlayerState<ASelvaPlayerState>() : nullptr;
		float EndDistance = 0.f;
		Line->GetNearestEnd(Pawn->GetActorLocation(), EndDistance);
		Server_ZiplineAction(Line, PS && PS->GetLogCount() > 0 && EndDistance < ZipEndReach ? ZipSendLogs : ZipRide);
		return true;
	}
	return false;
}

bool USelvaEquipmentComponent::HandleSecondary()
{
	if (ASelvaSled* Sled = Cast<ASelvaSled>(AimedGear.Get()))
	{
		Server_SledAction(Sled, SledPull);
		return true;
	}
	if (ASelvaZipline* Line = Cast<ASelvaZipline>(AimedGear.Get()))
	{
		Server_ZiplineAction(Line, ZipRemove);
		return true;
	}
	// F sans rien viser : lâcher le traîneau qu'on tire (il est derrière soi).
	if (ASelvaSled* Pulled = GetPulledSled())
	{
		Server_SledAction(Pulled, SledPull);
		return true;
	}
	return false;
}

// ---------------------------------------------------------------------------------------
// Tick
// ---------------------------------------------------------------------------------------

void USelvaEquipmentComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	TickRide();
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn)
	{
		return;
	}
	if (Pawn->IsLocallyControlled())
	{
		UpdateAimedGear();
		const USelvaItemDefinition* Weapon = GetHeldWeapon();
		// Tir automatique : clic maintenu.
		if (bTriggerHeld && Weapon && Weapon->WeaponKind == ESelvaWeaponKind::Firearm && Weapon->bAutomatic)
		{
			LocalFireOnce();
		}
		// Arme changée : plus de lunette, plus d'ancrage en attente, plus de flamme.
		if (bScoped && (!Weapon || Weapon->ScopeFov <= 0.f))
		{
			ToggleScope();
		}
		if (bHasPendingAnchor && (!Weapon || Weapon->WeaponKind != ESelvaWeaponKind::Grapple))
		{
			bHasPendingAnchor = false;
		}
		if (bTriggerHeld && Weapon && Weapon->WeaponKind == ESelvaWeaponKind::Flamethrower && !bFlaming && GetTotalFuel() <= 0.f)
		{
			bTriggerHeld = false;
		}
	}
	if (GetOwner()->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	// Flamme : suit la visée (vue subjective pour le porteur, visée répliquée pour les autres).
	if (bFlaming && FlameMeshes.Num() > 0)
	{
		FVector Eye, Dir;
		GetEye(Eye, Dir);
		const FVector Right = FVector::CrossProduct(Dir, FVector::UpVector).GetSafeNormal();
		const FVector Nozzle = Eye + Dir * 70.f + Right * 18.f - FVector(0.f, 0.f, 22.f);
		const float T = GetWorld()->GetTimeSeconds();
		for (int32 i = 0; i < FlameMeshes.Num(); ++i)
		{
			if (UStaticMeshComponent* Flame = FlameMeshes[i])
			{
				const float Len = FlameRange * (0.55f + 0.2f * i) * (0.9f + 0.1f * FMath::Sin(T * 23.f + i * 2.f));
				const float Width = Len * 2.f * FMath::Tan(FMath::DegreesToRadians(FlameHalfAngle)) * (i == 0 ? 0.5f : 1.f);
				// Cône du moteur : pointe en +Z ; la pointe va à la buse.
				Flame->SetWorldLocationAndRotation(Nozzle + Dir * Len * 0.5f, FRotationMatrix::MakeFromZ(-Dir).Rotator());
				Flame->SetWorldScale3D(FVector(Width / 100.f, Width / 100.f, Len / 100.f));
			}
		}
		if (FlameLight)
		{
			FlameLight->SetWorldLocation(Nozzle + Dir * 200.f);
		}
	}
	if (MuzzleLight && MuzzleLight->IsVisible() && GetWorld()->GetTimeSeconds() - MuzzleTime > 0.06f)
	{
		MuzzleLight->SetVisibility(false);
	}
	if (Tracer && Tracer->IsVisible() && GetWorld()->GetTimeSeconds() - MuzzleTime > 0.08f)
	{
		Tracer->SetVisibility(false);
	}
}

void USelvaEquipmentComponent::GetStatusLines(TArray<FString>& OutLines) const
{
	if (bVestWorn)
	{
		FString Line = TEXT("Gilet :");
		for (int32 i = 0; i < PlateSlots; ++i)
		{
			Line += PlateHealth[i] > 0.f ? FString::Printf(TEXT("  plaque %d %.0f %%"), i + 1, PlateHealth[i] / PlateMaxHealth * 100.f) : FString::Printf(TEXT("  emplacement %d vide"), i + 1);
		}
		OutLines.Add(Line);
	}
	const USelvaItemDefinition* Weapon = GetHeldWeapon();
	const USelvaInventoryComponent* Inventory = GetInventory();
	if (!Weapon || !Inventory)
	{
		return;
	}
	switch (Weapon->WeaponKind)
	{
	case ESelvaWeaponKind::Flamethrower:
		OutLines.Add(FString::Printf(TEXT("Essence : %.0f s dans le réservoir, %d bidon(s)"), FuelSeconds, Inventory->CountOf(SelvaItems::Ids::FuelCan)));
		break;
	case ESelvaWeaponKind::Harpoon:
		OutLines.Add(FString::Printf(TEXT("Harpons : %d"), Inventory->CountOf(Weapon->AmmoId)));
		break;
	case ESelvaWeaponKind::Grapple:
		OutLines.Add(FString::Printf(TEXT("Cordes : %d"), Inventory->CountOf(SelvaItems::Ids::Rope)));
		break;
	case ESelvaWeaponKind::Firearm:
		OutLines.Add(FString::Printf(TEXT("Munitions : %d"), Inventory->CountOf(Weapon->AmmoId)));
		break;
	default:
		break;
	}
}

// ---------------------------------------------------------------------------------------
// Sauvegarde
// ---------------------------------------------------------------------------------------

void USelvaEquipmentComponent::SerializeForSave(FArchive& Ar)
{
	int32 Version = 1;
	Ar << Version;
	Ar << bVestWorn;
	Ar << PlateHealth[0];
	Ar << PlateHealth[1];
	Ar << FuelSeconds;
	if (Ar.IsLoading())
	{
		OnRep_Vest();
		GetOwner()->ForceNetUpdate();
	}
}

// ---------------------------------------------------------------------------------------
// Commandes de test
// ---------------------------------------------------------------------------------------

bool USelvaEquipmentComponent::LocalDebugCommand(const TArray<FString>& Parts)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	if (Parts.IsEmpty())
	{
		return false;
	}
	APawn* Pawn = Cast<APawn>(GetOwner());
	const FString& Cmd = Parts[0];
	auto Nearest = [this, Pawn](UClass* Class) -> AActor*
	{
		AActor* Best = nullptr;
		float BestDist = 1500.f;
		for (TActorIterator<AActor> It(GetWorld(), Class); It; ++It)
		{
			const float Dist = FVector::Dist(It->GetActorLocation(), Pawn->GetActorLocation());
			if (Dist < BestDist)
			{
				Best = *It;
				BestDist = Dist;
			}
		}
		return Best;
	};
	if (Cmd == TEXT("sledpull") || Cmd == TEXT("sleduse"))
	{
		ASelvaSled* Sled = Cast<ASelvaSled>(Nearest(ASelvaSled::StaticClass()));
		UE_LOG(LogSelva, Log, TEXT("[Test] %s sur %s"), *Cmd, *GetNameSafe(Sled));
		if (Sled)
		{
			Server_SledAction(Sled, Cmd == TEXT("sledpull") ? SledPull : SledUse);
		}
		return true;
	}
	if (Cmd == TEXT("ride") || Cmd == TEXT("ziplogs") || Cmd == TEXT("zipdown"))
	{
		ASelvaZipline* Line = nullptr;
		float Best = 1e9f;
		for (TActorIterator<ASelvaZipline> It(GetWorld()); It; ++It)
		{
			const float Dist = It->GetDistanceToCable(Pawn->GetActorLocation());
			if (Dist < Best)
			{
				Best = Dist;
				Line = *It;
			}
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] %s sur %s (%.0f cm de la corde)"), *Cmd, *GetNameSafe(Line), Best);
		if (Line)
		{
			Server_ZiplineAction(Line, Cmd == TEXT("ride") ? (IsRiding() ? ZipLetGo : ZipRide) : Cmd == TEXT("ziplogs") ? ZipSendLogs : ZipRemove);
		}
		return true;
	}
	if (Cmd == TEXT("harpoon") || Cmd == TEXT("shots") || Cmd == TEXT("flame") || Cmd == TEXT("anchor"))
	{
		// Visée optionnelle : « harpoon -30 » tire 30° vers le bas.
		if (Cmd == TEXT("harpoon") && Parts.Num() > 1)
		{
			if (AController* Controller = Pawn->GetController())
			{
				FRotator Rotation = Controller->GetControlRotation();
				Rotation.Pitch = FCString::Atof(*Parts[1]);
				Controller->SetControlRotation(Rotation);
			}
		}
		const bool bTaken = HandlePrimaryPressed();
		UE_LOG(LogSelva, Log, TEXT("[Test] %s : %s"), *Cmd, bTaken ? TEXT("pris par l'équipement") : TEXT("refusé (arme ?)"));
		if (Cmd == TEXT("flame") || Cmd == TEXT("shots"))
		{
			const float Hold = Parts.Num() > 1 ? FCString::Atof(*Parts[1]) : 1.f;
			FTimerHandle Handle;
			GetWorld()->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this]() { HandlePrimaryReleased(); }), FMath::Max(Hold, 0.05f), false);
		}
		return true;
	}
	if (Cmd == TEXT("scope"))
	{
		ToggleScope();
		const UCameraComponent* Camera = Pawn->FindComponentByClass<UCameraComponent>();
		UE_LOG(LogSelva, Log, TEXT("[Test] lunette %s (champ %.0f°)"), bScoped ? TEXT("mise") : TEXT("ôtée"), Camera ? Camera->FieldOfView : 0.f);
		return true;
	}
	if (Cmd == TEXT("equipstate"))
	{
		const ACharacter* Character = Cast<ACharacter>(Pawn);
		const USelvaInventoryComponent* Inventory = GetInventory();
		const ASelvaPlayerState* PS = Pawn->GetPlayerState<ASelvaPlayerState>();
		const ASelvaSled* Sled = GetPulledSled();
		UE_LOG(LogSelva, Log, TEXT("[Test] (%s) %s en %s, mode %d, vitesse max %.0f, traîneau %s (%d bûches), tyrolienne %s, gilet %d (%.0f / %.0f), essence %.1f s + %d bidon(s), %d bûche(s) portée(s), %d corde(s), %d harpon(s), %d poisson(s), poids max %.0f kg"),
			Pawn->HasAuthority() ? TEXT("serveur") : TEXT("client"), *Pawn->GetName(), *Pawn->GetActorLocation().ToCompactString(),
			Character ? static_cast<int32>(Character->GetCharacterMovement()->MovementMode.GetValue()) : -1,
			Character ? Character->GetCharacterMovement()->MaxWalkSpeed : 0.f, *GetNameSafe(Sled), Sled ? Sled->GetLogCount() : 0,
			*GetNameSafe(RideLine), bVestWorn ? 1 : 0, PlateHealth[0], PlateHealth[1], FuelSeconds,
			Inventory ? Inventory->CountOf(SelvaItems::Ids::FuelCan) : 0, PS ? PS->GetLogCount() : 0,
			Inventory ? Inventory->CountOf(SelvaItems::Ids::Rope) : 0, Inventory ? Inventory->CountOf(SelvaItems::Ids::Harpoon) : 0,
			Inventory ? Inventory->CountOf(SelvaItems::Ids::RawFish) : 0, Inventory ? Inventory->GetMaxWeight() : 0.f);
		int32 Ziplines = 0, Logs = 0;
		for (TActorIterator<ASelvaZipline> It(GetWorld()); It; ++It)
		{
			++Ziplines;
		}
		for (TActorIterator<ASelvaLog> It(GetWorld()); It; ++It)
		{
			++Logs;
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] (%s) monde : %d tyrolienne(s), %d bûche(s) au sol, %d feu(x) de construction"),
			Pawn->HasAuthority() ? TEXT("serveur") : TEXT("client"), Ziplines, Logs, [this]() { int32 N = 0; for (TActorIterator<ASelvaStructureFire> It(GetWorld()); It; ++It) { ++N; } return N; }());
		return true;
	}
	return false;
#endif
}

bool USelvaEquipmentComponent::ServerDebugCommand(const TArray<FString>& Parts)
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
	USelvaCombatComponent* Combat = Pawn ? Pawn->FindComponentByClass<USelvaCombatComponent>() : nullptr;
	ASelvaPlayerState* PS = Pawn ? Pawn->GetPlayerState<ASelvaPlayerState>() : nullptr;
	UWorld* World = GetWorld();
	if (!Pawn || !Inventory || !Combat || !PS)
	{
		return false;
	}
	using namespace SelvaItems;
	const FRotator Yaw(0.f, Pawn->GetControlRotation().Yaw, 0.f);
	const FVector Forward = Yaw.Vector();
	auto GroundAt = [World, Pawn](const FVector& Point) -> FVector
	{
		FHitResult Ground;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaEquipGround), false, Pawn);
		if (World->LineTraceSingleByChannel(Ground, Point + FVector(0.f, 0.f, 500.f), Point - FVector(0.f, 0.f, 3000.f), ECC_WorldStatic, Params))
		{
			return Ground.ImpactPoint;
		}
		return Point;
	};
	auto SpawnSled = [World, Pawn, &GroundAt, &Forward](int32 Logs) -> ASelvaSled*
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ASelvaSled* Sled = World->SpawnActor<ASelvaSled>(ASelvaSled::StaticClass(), GroundAt(Pawn->GetActorLocation() + Forward * 250.f) + FVector(0.f, 0.f, 15.f),
			FRotator(0.f, Forward.Rotation().Yaw, 0.f), Params);
		if (Sled && Logs > 0)
		{
			Sled->ServerSetLogs(Logs);
		}
		return Sled;
	};
	// Tyrolienne de test : départ 1,5 m devant, à 2,5 m de haut, arrivée Length plus loin et Drop plus bas.
	// Tyrolienne de test : départ 1,5 m devant à 3,4 m du sol, arrivée Length plus loin, 1,5 m au-dessus du sol
	// (et au moins Drop plus bas que le départ).
	auto SpawnTestZipline = [World, Pawn, &Forward, &GroundAt](float Length, float Drop) -> ASelvaZipline*
	{
		const FVector A = Pawn->GetActorLocation() + Forward * 150.f + FVector(0.f, 0.f, 250.f);
		FVector B = A + Forward * Length;
		B.Z = FMath::Min(GroundAt(B).Z + 150.f, A.Z - Drop);
		B.Z = FMath::Max(B.Z, GroundAt(B).Z + 100.f);
		return ASelvaZipline::SpawnZipline(World, A, B, Pawn);
	};

	if (Parts[0] == TEXT("gear"))
	{
		const TPair<FName, int32> Gear[] = { { Ids::BigBackpack, 1 }, { Ids::Vest, 1 }, { Ids::ArmorPlate, 2 }, { Ids::HarpoonGun, 1 }, { Ids::Harpoon, 3 },
			{ Ids::Grapple, 1 }, { Ids::Rope, 3 }, { Ids::Flamethrower, 1 }, { Ids::FuelCan, 2 }, { Ids::CompoundBow, 1 }, { Ids::Arrow, 10 },
			{ Ids::TemplarSword, 1 }, { Ids::Famas, 1 }, { Ids::RifleAmmo, 60 }, { Ids::SniperRifle, 1 }, { Ids::SniperAmmo, 10 } };
		for (const TPair<FName, int32>& Entry : Gear)
		{
			Inventory->AddItem(Entry.Key, Entry.Value);
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] équipement donné à %s (poids %.1f / %.0f kg)"), *Pawn->GetName(), Inventory->GetCurrentWeight(), Inventory->GetMaxWeight());
		return true;
	}
	if (Parts[0] == TEXT("sled"))
	{
		const ASelvaSled* Sled = SpawnSled(Parts.Num() > 1 ? FCString::Atoi(*Parts[1]) : 0);
		UE_LOG(LogSelva, Log, TEXT("[Test] traîneau posé : %s en %s"), *GetNameSafe(Sled), Sled ? *Sled->GetActorLocation().ToCompactString() : TEXT("-"));
		return true;
	}
	if (Parts[0] == TEXT("zipline"))
	{
		const ASelvaZipline* Line = SpawnTestZipline(Parts.Num() > 1 ? FCString::Atof(*Parts[1]) : 2000.f, Parts.Num() > 2 ? FCString::Atof(*Parts[2]) : 500.f);
		UE_LOG(LogSelva, Log, TEXT("[Test] tyrolienne posée : %s de %s à %s"), *GetNameSafe(Line), Line ? *Line->GetPointA().ToCompactString() : TEXT("-"),
			Line ? *Line->GetPointB().ToCompactString() : TEXT("-"));
		return true;
	}
	if (Parts[0] == TEXT("gearuse") && Parts.Num() > 1)
	{
		// Comme Q sur l'objet (gilet, plaque) : l'ajoute s'il manque.
		const FName Id(*Parts[1]);
		if (Inventory->CountOf(Id) <= 0)
		{
			Inventory->AddItem(Id, 1);
		}
		HandleItemUsed(Find(Id), Pawn);
		UE_LOG(LogSelva, Log, TEXT("[Test] gearuse %s : gilet %d, plaques %.0f / %.0f"), *Id.ToString(), bVestWorn ? 1 : 0, PlateHealth[0], PlateHealth[1]);
		return true;
	}
	if (Parts[0] == TEXT("logs"))
	{
		PS->AddLogs(Parts.Num() > 1 ? FCString::Atoi(*Parts[1]) : 2);
		return true;
	}
	if (Parts[0] == TEXT("swim"))
	{
		// Tests : passe en nage (pas d'eau profonde dans les cartes pour l'instant).
		if (ACharacter* Character = Cast<ACharacter>(Pawn))
		{
			Character->GetCharacterMovement()->SetMovementMode(Parts.Num() > 1 && Parts[1] == TEXT("0") ? MOVE_Walking : MOVE_Swimming);
		}
		return true;
	}
	if (Parts[0] != TEXT("equiptest"))
	{
		return false;
	}

	// --- Test complet côté serveur ---------------------------------------------------------------
	int32 Passed = 0, Failed = 0;
	auto Check = [&Passed, &Failed](bool bOk, const FString& What)
	{
		(bOk ? Passed : Failed)++;
		UE_LOG(LogSelva, Log, TEXT("[Test] %s %s"), bOk ? TEXT("OK    ") : TEXT("ÉCHEC "), *What);
	};
	auto Rest = [this, Pawn]()
	{
		LastHarpoonServerTime = LastShotServerTime = LastZiplineServerTime = -100.f;
		if (USelvaSurvivalComponent* Survival = Pawn->FindComponentByClass<USelvaSurvivalComponent>())
		{
			Survival->RestoreStamina(1000.f);
		}
	};
	FVector Eye, Aim;
	GetEye(Eye, Aim);

	// 1. Catalogue : objets gardés à la mort, munitions et essence perdues avec le sac.
	const FName GearIds[] = { Ids::BigBackpack, Ids::Vest, Ids::HarpoonGun, Ids::Grapple, Ids::Flamethrower, Ids::CompoundBow, Ids::TemplarSword, Ids::Famas, Ids::SniperRifle };
	for (const FName Id : GearIds)
	{
		const USelvaItemDefinition* Def = Find(Id);
		Check(Def && Def->bKeptOnDeath, FString::Printf(TEXT("%s : au catalogue, gardé à la mort"), *Id.ToString()));
	}
	const FName AmmoIds[] = { Ids::Harpoon, Ids::FuelCan, Ids::RifleAmmo, Ids::SniperAmmo, Ids::ArmorPlate };
	for (const FName Id : AmmoIds)
	{
		const USelvaItemDefinition* Def = Find(Id);
		Check(Def && !Def->bKeptOnDeath, FString::Printf(TEXT("%s : perdu avec le sac"), *Id.ToString()));
	}
	Check(Find(Ids::CompoundBow)->BowPower > 1.f && Find(Ids::CompoundBow)->WeaponKind == ESelvaWeaponKind::Bow, TEXT("arc à poulies plus puissant que l'arc"));
	Check(Find(Ids::TemplarSword)->MeleeDamage > Find(Ids::Axe)->MeleeDamage, TEXT("épée templière plus forte que la hache"));
	Check(Find(Ids::RawFish) && Find(Ids::RawFish)->CookedVersion == Ids::CookedFish, TEXT("poisson cru : se cuit"));

	// 2. Grand sac : +50 % de charge.
	Inventory->RemoveItem(Ids::BigBackpack, Inventory->CountOf(Ids::BigBackpack));
	const float BaseMax = Inventory->GetMaxWeight();
	Inventory->AddItem(Ids::BigBackpack, 1);
	Check(FMath::IsNearlyEqual(Inventory->GetMaxWeight(), BaseMax * 1.5f, 0.1f), FString::Printf(TEXT("grand sac : %.0f kg au lieu de %.0f"), Inventory->GetMaxWeight(), BaseMax));

	// 3. Traîneau : recette (4 bûches portées ou posées, une corde), fabriqué au sol devant soi.
	const USelvaCraftRecipe* SledRecipe = SelvaCrafting::Find(TEXT("Sled"));
	Check(SledRecipe && SledRecipe->LogCost == 4 && SledRecipe->PlacedActorClass == ASelvaSled::StaticClass(), TEXT("recette du traîneau : 4 bûches, posé au sol"));
	USelvaCraftingComponent* Crafting = Pawn->FindComponentByClass<USelvaCraftingComponent>();
	if (SledRecipe && Crafting)
	{
		PS->TrySpendLogs(PS->GetLogCount());
		Inventory->AddItem(Ids::Rope, 1);
		const int32 RopesBefore = Inventory->CountOf(Ids::Rope);
		FString Refused = Crafting->ServerCraft(SledRecipe);
		Check(!Refused.IsEmpty() && Inventory->CountOf(Ids::Rope) == RopesBefore, FString::Printf(TEXT("sans bûche : refusé (« %s »), corde rendue"), *Refused));
		PS->AddLogs(2);
		FActorSpawnParameters LogParams;
		LogParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		for (int32 i = 0; i < 2; ++i)
		{
			World->SpawnActor<ASelvaLog>(ASelvaLog::StaticClass(), GroundAt(Pawn->GetActorLocation() - Forward * 120.f + FVector(0.f, 60.f * i, 0.f)) + FVector(0.f, 0.f, 20.f), FRotator::ZeroRotator, LogParams);
		}
		int32 SledsBefore = 0;
		for (TActorIterator<ASelvaSled> It(World); It; ++It)
		{
			++SledsBefore;
		}
		const FString Made = Crafting->ServerCraft(SledRecipe);
		int32 SledsAfter = 0;
		for (TActorIterator<ASelvaSled> It(World); It; ++It)
		{
			++SledsAfter;
		}
		Check(SledsAfter == SledsBefore + 1 && PS->GetLogCount() == 0 && Inventory->CountOf(Ids::Rope) == RopesBefore - 1,
			FString::Printf(TEXT("2 bûches portées + 2 au sol : traîneau fabriqué (« %s »)"), *Made));
	}
	ASelvaSled* Sled = SpawnSled(0);
	Check(Sled != nullptr, TEXT("traîneau posé devant"));
	if (Sled)
	{
		Check(ServerSledAction(Sled, SledPull).StartsWith(TEXT("Tu tires")) && Sled->GetPuller() == Pawn && GetPulledSled() == Sled, TEXT("F : on tire le traîneau"));
		Check(FMath::IsNearlyEqual(GetSpeedFactor(), Sled->EmptySpeedFactor), TEXT("traîneau vide : x0,85"));
		PS->AddLogs(1);
		ServerSledAction(Sled, SledUse);
		Check(Sled->GetLogCount() == 1 && PS->GetLogCount() == 0, TEXT("E : une bûche portée chargée"));
		Check(FMath::IsNearlyEqual(GetSpeedFactor(), Sled->LoadedSpeedFactor), TEXT("traîneau chargé : x0,75"));
		Sled->ServerSetLogs(ASelvaSled::MaxLogs);
		PS->AddLogs(1);
		ServerSledAction(Sled, SledUse);
		Check(Sled->GetLogCount() == ASelvaSled::MaxLogs && PS->GetLogCount() == 1, TEXT("8 bûches au plus"));
		PS->TrySpendLogs(PS->GetLogCount());
		ServerSledAction(Sled, SledUse);
		Check(Sled->GetLogCount() == ASelvaSled::MaxLogs - 1 && PS->GetLogCount() == 1, TEXT("E mains libres : on reprend une bûche"));
		PS->TrySpendLogs(PS->GetLogCount());
		ServerSledAction(Sled, SledPull);
		Check(Sled->GetPuller() == nullptr && FMath::IsNearlyEqual(GetSpeedFactor(), 1.f), TEXT("F de nouveau : lâché, vitesse normale"));
		Sled->Destroy();
	}

	// 4. Gilet et plaques.
	Inventory->RemoveItem(Ids::Vest, Inventory->CountOf(Ids::Vest));
	bVestWorn = false;
	PlateHealth[0] = PlateHealth[1] = 0.f;
	Inventory->AddItem(Ids::ArmorPlate, 3);
	HandleItemUsed(Find(Ids::ArmorPlate), Pawn);
	Check(PlateHealth[0] == 0.f && Inventory->CountOf(Ids::ArmorPlate) == 3, TEXT("plaque sans gilet : refusée"));
	Inventory->AddItem(Ids::Vest, 1);
	HandleItemUsed(Find(Ids::Vest), Pawn);
	Check(bVestWorn, TEXT("Q sur le gilet : enfilé"));
	HandleItemUsed(Find(Ids::ArmorPlate), Pawn);
	HandleItemUsed(Find(Ids::ArmorPlate), Pawn);
	HandleItemUsed(Find(Ids::ArmorPlate), Pawn);
	Check(PlateHealth[0] == PlateMaxHealth && PlateHealth[1] == PlateMaxHealth && Inventory->CountOf(Ids::ArmorPlate) == 1, TEXT("deux plaques glissées, la troisième refusée"));
	FDamageEvent Hit(UDamageType::StaticClass());
	const float Through = ModifyIncomingDamage(50.f, Hit);
	Check(FMath::IsNearlyEqual(Through, 13.5f, 0.1f) && FMath::IsNearlyEqual(PlateHealth[0], 68.5f, 0.1f),
		FString::Printf(TEXT("coup de 50 : %.1f passe, la plaque garde %.1f"), Through, PlateHealth[0]));
	const float Through2 = ModifyIncomingDamage(200.f, Hit);
	Check(PlateHealth[0] == 0.f && PlateHealth[1] == PlateMaxHealth && FMath::IsNearlyEqual(Through2, 111.5f, 0.1f),
		FString::Printf(TEXT("coup de 200 : la plaque 1 se brise, %.1f passe"), Through2));
	FDamageEvent Fire(USelvaFireDamageType::StaticClass());
	Check(FMath::IsNearlyEqual(ModifyIncomingDamage(20.f, Fire), 20.f) && PlateHealth[1] == PlateMaxHealth, TEXT("le gilet n'arrête pas le feu"));
	if (USelvaSurvivalComponent* Survival = Pawn->FindComponentByClass<USelvaSurvivalComponent>())
	{
		const float Before = Survival->GetHealth();
		UGameplayStatics::ApplyDamage(Pawn, 10.f, nullptr, nullptr, UDamageType::StaticClass());
		const float Lost = Before - Survival->GetHealth();
		Check(FMath::IsNearlyEqual(Lost, 2.7f, 0.2f), FString::Printf(TEXT("dégâts réels au joueur : %.1f au lieu de 10 (gilet + plaque)"), Lost));
		Survival->Heal(100.f);
	}
	HandleItemUsed(Find(Ids::ArmorPlate), Pawn);
	Check(PlateHealth[0] == PlateMaxHealth && Inventory->CountOf(Ids::ArmorPlate) == 0, TEXT("plaque brisée remplacée"));
	HandleItemUsed(Find(Ids::Vest), Pawn);
	Check(!bVestWorn && FMath::IsNearlyEqual(ModifyIncomingDamage(10.f, Hit), 10.f), TEXT("gilet ôté : plus de protection"));
	{
		TArray<uint8> Bytes;
		FMemoryWriter Writer(Bytes);
		bVestWorn = true;
		const float Saved0 = PlateHealth[0], Saved1 = PlateHealth[1];
		SerializeForSave(Writer);
		bVestWorn = false;
		PlateHealth[0] = PlateHealth[1] = 1.f;
		FMemoryReader Reader(Bytes);
		SerializeForSave(Reader);
		Check(bVestWorn && PlateHealth[0] == Saved0 && PlateHealth[1] == Saved1, TEXT("sauvegarde : gilet et plaques retrouvés"));
		bVestWorn = false;
		OnRep_Vest();
	}

	// 5. Fusil-harpon : tir, cadence, munition, pêche, seule arme sous l'eau.
	Inventory->AddItem(Ids::HarpoonGun, 1);
	Inventory->RemoveItem(Ids::Harpoon, Inventory->CountOf(Ids::Harpoon));
	Inventory->AddItem(Ids::Harpoon, 2);
	Combat->ServerEquip(Ids::HarpoonGun);
	Rest();
	GetEye(Eye, Aim);
	Check(ServerFireHarpoon(Eye, Forward).IsEmpty() && Inventory->CountOf(Ids::Harpoon) == 1, TEXT("harpon tiré, un de moins"));
	int32 Harpoons = 0;
	for (TActorIterator<ASelvaArrow> It(World); It; ++It)
	{
		Harpoons += It->GetItemId() == Ids::Harpoon ? 1 : 0;
	}
	Check(Harpoons >= 1, TEXT("le harpon vole (à ramasser où il tombe)"));
	ServerFireHarpoon(Eye, Forward);
	Check(Inventory->CountOf(Ids::Harpoon) == 1, TEXT("cadence : un harpon à la fois (1,5 s)"));
	Rest();
	bTestPretendWater = true;
	const FVector Down = (Forward - FVector(0.f, 0.f, 1.f)).GetSafeNormal();
	const int32 Fish = Inventory->CountOf(Ids::RawFish);
	const FString Caught = ServerFireHarpoon(Eye, Down, 0.f);
	Check(Inventory->CountOf(Ids::RawFish) == Fish + 1 && Inventory->CountOf(Ids::Harpoon) == 1, FString::Printf(TEXT("pêche vers l'eau : « %s », le harpon revient"), *Caught));
	Rest();
	const FString Missed = ServerFireHarpoon(Eye, Down, 0.99f);
	Check(Inventory->CountOf(Ids::RawFish) == Fish + 1 && Inventory->CountOf(Ids::Harpoon) == 1, FString::Printf(TEXT("pêche ratée : « %s »"), *Missed));
	bTestPretendWater = false;
	Rest();
	Inventory->RemoveItem(Ids::Harpoon, Inventory->CountOf(Ids::Harpoon));
	Check(ServerFireHarpoon(Eye, Forward).StartsWith(TEXT("Plus de harpon")), TEXT("sans harpon : refusé"));
	ACharacter* Character = Cast<ACharacter>(Pawn);
	Character->GetCharacterMovement()->SetMovementMode(MOVE_Swimming);
	Check(IsUnderwater(Pawn), TEXT("en nage : sous l'eau"));
	Inventory->AddItem(Ids::Harpoon, 1);
	Rest();
	Check(ServerFireHarpoon(Eye, Forward).IsEmpty() && Inventory->CountOf(Ids::Harpoon) == 0, TEXT("sous l'eau : le harpon part"));
	Inventory->AddItem(Ids::Famas, 1);
	Inventory->AddItem(Ids::RifleAmmo, 5);
	Combat->ServerEquip(Ids::Famas);
	Rest();
	Check(ServerFireShot(Eye, Forward).StartsWith(TEXT("Sous l'eau")) && Inventory->CountOf(Ids::RifleAmmo) == 5, TEXT("sous l'eau : le FAMAS refuse"));
	Character->GetCharacterMovement()->SetMovementMode(MOVE_Walking);

	// 6. Armes à feu : tir instantané sur un mannequin à 6 m, cadence, munitions, dégâts.
	ASelvaTrainingDummy* Dummy = nullptr;
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Dummy = World->SpawnActor<ASelvaTrainingDummy>(ASelvaTrainingDummy::StaticClass(), GroundAt(Pawn->GetActorLocation() + Forward * 600.f), Yaw + FRotator(0.f, 180.f, 0.f), Params);
	}
	Check(Dummy != nullptr, TEXT("mannequin posé à 6 m"));
	if (Dummy)
	{
		Dummy->MaxHealth = 10000.f;
		Dummy->ResetDummy();
		GetEye(Eye, Aim);
		const FVector Chest = Dummy->GetActorLocation() + FVector(0.f, 0.f, 110.f);
		const FVector ToChest = (Chest - Eye).GetSafeNormal();
		Rest();
		ServerFireShot(Eye, ToChest);
		Check(FMath::IsNearlyEqual(Dummy->GetTotalDamage(), Find(Ids::Famas)->ProjectileDamage, 0.5f) && Inventory->CountOf(Ids::RifleAmmo) == 4,
			FString::Printf(TEXT("FAMAS : %.0f dégâts, une cartouche de moins"), Dummy->GetTotalDamage()));
		ServerFireShot(Eye, ToChest);
		Check(Inventory->CountOf(Ids::RifleAmmo) == 4, TEXT("cadence du FAMAS respectée"));
		Inventory->RemoveItem(Ids::RifleAmmo, 4);
		Rest();
		Check(ServerFireShot(Eye, ToChest).StartsWith(TEXT("Plus de munitions")), TEXT("sans munition : refusé"));
		Inventory->AddItem(Ids::SniperRifle, 1);
		Inventory->AddItem(Ids::SniperAmmo, 2);
		Combat->ServerEquip(Ids::SniperRifle);
		Rest();
		const float BeforeSniper = Dummy->GetTotalDamage();
		ServerFireShot(Eye, ToChest);
		Check(FMath::IsNearlyEqual(Dummy->GetTotalDamage() - BeforeSniper, Find(Ids::SniperRifle)->ProjectileDamage, 0.5f),
			FString::Printf(TEXT("fusil de précision : %.0f dégâts"), Dummy->GetTotalDamage() - BeforeSniper));
		Check(Find(Ids::SniperRifle)->ScopeFov > 0.f && Find(Ids::Famas)->bAutomatic, TEXT("lunette du fusil de précision, FAMAS automatique"));
	}

	// 7. Lance-flammes : essence, dégâts de feu, mutants végétaux x3, constructions en feu.
	Inventory->AddItem(Ids::Flamethrower, 1);
	Inventory->RemoveItem(Ids::FuelCan, Inventory->CountOf(Ids::FuelCan));
	FuelSeconds = 0.f;
	Combat->ServerEquip(Ids::Flamethrower);
	ServerSetFlaming(true);
	Check(!bFlaming, TEXT("sans essence : pas de flamme"));
	Inventory->AddItem(Ids::FuelCan, 1);
	ServerSetFlaming(true);
	Check(bFlaming && FMath::IsNearlyEqual(FuelSeconds, FuelPerCan) && Inventory->CountOf(Ids::FuelCan) == 0, TEXT("un bidon versé : 20 s d'essence"));
	if (Dummy)
	{
		// Le joueur regarde le mannequin (rotation de visée du serveur).
		if (AController* Controller = Pawn->GetController())
		{
			Controller->SetControlRotation(Yaw);
		}
		Dummy->SetActorLocation(GroundAt(Pawn->GetActorLocation() + Forward * 350.f));
		Dummy->ResetDummy();
		for (int32 i = 0; i < 5; ++i)
		{
			ServerFlameTick();
		}
		Check(FMath::IsNearlyEqual(FuelSeconds, FuelPerCan - 1.f, 0.05f), FString::Printf(TEXT("1 s de flamme : %.1f s d'essence restante"), FuelSeconds));
		Check(Dummy->GetTotalDamage() >= FlameDamage * 4.f, FString::Printf(TEXT("mannequin à 3,5 m dans la flamme : %.0f dégâts"), Dummy->GetTotalDamage()));
	}
	// Feu contre un Entrelacs (végétal) et un Greffé : x3 pour le premier.
	{
		TArray<ASelvaEnemyCharacter*> Plants, Grafted;
		ASelvaEnemyCharacter::SpawnGroup(World, Pawn->GetActorLocation(), 1, USelvaEnemyArchetype::GetBuiltIn(TEXT("entrelacs")), 1200.f, 1500.f, &Plants);
		ASelvaEnemyCharacter::SpawnGroup(World, Pawn->GetActorLocation(), 1, USelvaEnemyArchetype::GetBuiltIn(TEXT("greffe")), 1200.f, 1500.f, &Grafted);
		if (Plants.Num() > 0 && Grafted.Num() > 0)
		{
			const float PlantBefore = Plants[0]->GetHealth()->GetHealth();
			const float GraftBefore = Grafted[0]->GetHealth()->GetHealth();
			UGameplayStatics::ApplyDamage(Plants[0], 5.f, Pawn->GetController(), Pawn, USelvaFireDamageType::StaticClass());
			UGameplayStatics::ApplyDamage(Grafted[0], 5.f, Pawn->GetController(), Pawn, USelvaFireDamageType::StaticClass());
			const float PlantLost = PlantBefore - Plants[0]->GetHealth()->GetHealth();
			const float GraftLost = GraftBefore - Grafted[0]->GetHealth()->GetHealth();
			Check(PlantLost > 0.f && FMath::IsNearlyEqual(PlantLost, GraftLost * USelvaFireDamageType::PlantMultiplier, 0.6f),
				FString::Printf(TEXT("feu : Entrelacs -%.0f, Greffé -%.0f (x3 sur le végétal)"), PlantLost, GraftLost));
			Check(!Plants[0]->HasLiveFungus(), TEXT("feu : champignons de l'Entrelacs brûlés"));
			Plants[0]->Destroy();
			Grafted[0]->Destroy();
		}
		else
		{
			Check(false, TEXT("Entrelacs et Greffé de test apparus"));
		}
	}
	// Construction en bois dans la flamme : elle prend feu.
	{
		USelvaStructureRecipe* Wooden = nullptr;
		for (USelvaStructureRecipe* Recipe : SelvaBuild::GetAll())
		{
			if (Recipe && Recipe->Function == ESelvaStructureFunction::None && Recipe->GetTotalCost(ESelvaResource::Log) > 0)
			{
				Wooden = Recipe;
				break;
			}
		}
		ASelvaBuildSite* Site = Wooden ? ASelvaBuildSite::SpawnSite(World, Wooden, GroundAt(Pawn->GetActorLocation() + Forward * 400.f), Yaw.Yaw, Pawn) : nullptr;
		Check(Site && Site->IsFlammable(), FString::Printf(TEXT("chantier en bois posé (%s)"), Wooden ? *Wooden->DisplayName.ToString() : TEXT("aucune recette")));
		if (Site)
		{
			if (Dummy)
			{
				Dummy->SetActorLocation(GroundAt(Pawn->GetActorLocation() - Forward * 600.f));
			}
			ServerFlameTick();
			ASelvaStructureFire* Burning = ASelvaStructureFire::FindFor(Site);
			Check(Burning != nullptr, TEXT("la flamme met le feu au chantier"));
			const FString SiteName = Site->GetName();
			Site->BurnDown();
			Check(Site->IsRemoved(), FString::Printf(TEXT("%s brûlé : détruit, rien rendu"), *SiteName));
		}
	}
	ServerSetFlaming(false);
	Check(!bFlaming, TEXT("clic relâché : flamme éteinte"));
	if (Dummy)
	{
		Dummy->Destroy();
	}

	// 8. Sauvegarde : traîneau chargé, tyrolienne et gilet retrouvés.
	if (USelvaSaveSubsystem* Saves = USelvaSaveSubsystem::Get(Pawn))
	{
		for (TActorIterator<ASelvaSled> It(World); It; ++It)
		{
			It->Destroy();
		}
		ASelvaSled* SavedSled = SpawnSled(5);
		ASelvaZipline* SavedLine = SpawnTestZipline(1500.f, 200.f);
		const FVector SavedA = SavedLine ? FVector(SavedLine->GetPointA()) : FVector::ZeroVector;
		bVestWorn = true;
		PlateHealth[0] = 42.f;
		USelvaSaveGame* Save = Saves->Capture();
		const FSelvaSavedPlayer Record = Saves->CapturePlayer(Pawn->GetController());
		int32 SavedSleds = 0, SavedLines = 0;
		for (const FSelvaSavedGear& Gear : Save ? Save->Gear : TArray<FSelvaSavedGear>())
		{
			SavedSleds += Gear.Kind == TEXT("Sled") && Gear.Logs == 5 ? 1 : 0;
			SavedLines += Gear.Kind == TEXT("Zipline") && Gear.A.Equals(SavedA, 2.f) ? 1 : 0;
		}
		Check(SavedSleds == 1 && SavedLines == 1 && Record.Equipment.Num() > 0, TEXT("sauvegarde : traîneau chargé, tyrolienne et gilet capturés"));
		if (SavedSled)
		{
			SavedSled->Destroy();
		}
		if (SavedLine)
		{
			SavedLine->Destroy();
		}
		bVestWorn = false;
		PlateHealth[0] = 0.f;
		if (Save)
		{
			Saves->ApplyWorld(Save);
			Saves->ApplyPlayer(Pawn->GetController(), Record);
		}
		int32 Sleds = 0, Lines = 0;
		for (TActorIterator<ASelvaSled> It(World); It; ++It)
		{
			Sleds += IsValid(*It) && !It->IsActorBeingDestroyed() && It->GetLogCount() == 5 ? 1 : 0;
		}
		for (TActorIterator<ASelvaZipline> It(World); It; ++It)
		{
			Lines += IsValid(*It) && !It->IsActorBeingDestroyed() && FVector(It->GetPointA()).Equals(SavedA, 2.f) ? 1 : 0;
		}
		Check(Sleds == 1 && Lines == 1 && bVestWorn && FMath::IsNearlyEqual(PlateHealth[0], 42.f),
			FString::Printf(TEXT("chargement : %d traîneau(x) à 5 bûches, %d tyrolienne(s), gilet %d, plaque %.0f"), Sleds, Lines, bVestWorn ? 1 : 0, PlateHealth[0]));
		for (TActorIterator<ASelvaZipline> It(World); It; ++It)
		{
			It->Destroy();
		}
		bVestWorn = false;
		OnRep_Vest();
	}

	// 9. Grappin et tyroliennes : pose, contrôles, bûches envoyées, descente, décrochage.
	Inventory->AddItem(Ids::Grapple, 1);
	Combat->ServerEquip(Ids::Grapple);
	Inventory->RemoveItem(Ids::Rope, Inventory->CountOf(Ids::Rope));
	GetEye(Eye, Aim);
	const FVector A = Pawn->GetActorLocation() + Forward * 150.f + FVector(0.f, 0.f, 250.f);
	FVector B = A + Forward * 1900.f;
	B.Z = FMath::Max(GroundAt(B).Z + 150.f, A.Z - 500.f);
	Rest();
	Check(ServerPlaceZipline(A, B).StartsWith(TEXT("Il faut une corde")), TEXT("sans corde : refusé"));
	Inventory->AddItem(Ids::Rope, 2);
	Rest();
	Check(ServerPlaceZipline(A, A + Forward * 7000.f).StartsWith(TEXT("Trop loin")), TEXT("plus de 60 m : refusé"));
	Rest();
	Check(ServerPlaceZipline(A, A + Forward * 200.f).StartsWith(TEXT("Trop court")), TEXT("trop court : refusé"));
	Rest();
	Check(ServerPlaceZipline(A + Forward * 3000.f, B + Forward * 3000.f).StartsWith(TEXT("Le premier ancrage")), TEXT("premier ancrage loin du joueur : refusé"));
	Rest();
	const FString Placed = ServerPlaceZipline(A, B);
	ASelvaZipline* Line = nullptr;
	for (TActorIterator<ASelvaZipline> It(World); It; ++It)
	{
		if (FVector(It->GetPointA()).Equals(A, 2.f))
		{
			Line = *It;
		}
	}
	Check(Line && Inventory->CountOf(Ids::Rope) == 1, FString::Printf(TEXT("tyrolienne posée : « %s », une corde de moins"), *Placed));
	if (Line)
	{
		Check(Line->GetRideDirection(0.1f) == 1 && Line->GetPointAt(0.5f).Z < (A.Z + B.Z) * 0.5f, TEXT("on descend vers le bas, la corde fait un ventre"));
		PS->TrySpendLogs(PS->GetLogCount());
		PS->AddLogs(2);
		int32 LogsBefore = 0;
		for (TActorIterator<ASelvaLog> It(World); It; ++It)
		{
			++LogsBefore;
		}
		const FString Sent = ServerZiplineAction(Line, ZipSendLogs);
		Check(PS->GetLogCount() == 0 && Sent.StartsWith(TEXT("Bûche")), FString::Printf(TEXT("E bûches en main : « %s »"), *Sent));
		// Arrivée des bûches et descente : vérifiées après le trajet.
		const float Travel = Line->GetLength() / Line->RideSpeed;
		const FVector FarEnd = Line->GetPointB();
		TWeakObjectPtr<ASelvaZipline> WeakLine(Line);
		FTimerHandle LogsHandle;
		World->GetTimerManager().SetTimer(LogsHandle, FTimerDelegate::CreateWeakLambda(this, [this, World, LogsBefore, FarEnd]()
		{
			int32 Near = 0, Total = 0;
			for (TActorIterator<ASelvaLog> It(World); It; ++It)
			{
				++Total;
				Near += FVector::Dist2D(It->GetActorLocation(), FarEnd) < 600.f ? 1 : 0;
			}
			UE_LOG(LogSelva, Log, TEXT("[Test] %s bûches arrivées au bout : %d près de l'arrivée, %d au sol (avant : %d)"),
				Near >= 2 && Total == LogsBefore + 2 ? TEXT("OK    ") : TEXT("ÉCHEC "), Near, Total, LogsBefore);
		}), Travel + 0.6f, false);

		// Pied sous le départ : descente.
		const FString Ride = ServerZiplineAction(Line, ZipRide);
		Check(Ride.IsEmpty() && IsRiding() && Character->GetCharacterMovement()->MovementMode == MOVE_Custom, FString::Printf(TEXT("E sous la corde : descente (%s)"), Ride.IsEmpty() ? TEXT("partie") : *Ride));
		Check(!ServerZiplineAction(Line, ZipRemove).StartsWith(TEXT("Tyrolienne décrochée")), TEXT("on ne décroche pas une tyrolienne occupée"));
		FTimerHandle RideHandle;
		World->GetTimerManager().SetTimer(RideHandle, FTimerDelegate::CreateWeakLambda(this, [this, FarEnd, Pawn]()
		{
			const float Dist = FVector::Dist2D(Pawn->GetActorLocation(), FarEnd);
			UE_LOG(LogSelva, Log, TEXT("[Test] %s descente finie : %s, à %.0f cm de l'arrivée"),
				!IsRiding() && Dist < 400.f ? TEXT("OK    ") : TEXT("ÉCHEC "), IsRiding() ? TEXT("toujours sur la corde") : TEXT("lâché"), Dist);
			// Décrocher depuis l'arrivée : la corde revient.
			for (TActorIterator<ASelvaZipline> It(GetWorld()); It; ++It)
			{
				if (FVector(It->GetPointB()).Equals(FarEnd, 2.f))
				{
					USelvaInventoryComponent* Inv = GetInventory();
					const int32 Ropes = Inv ? Inv->CountOf(SelvaItems::Ids::Rope) : 0;
					const FString Removed = ServerZiplineAction(*It, ZipRemove);
					UE_LOG(LogSelva, Log, TEXT("[Test] %s F au bout : « %s », %d corde(s) au lieu de %d"),
						Removed.StartsWith(TEXT("Tyrolienne décrochée")) && Inv && Inv->CountOf(SelvaItems::Ids::Rope) == Ropes + 1 ? TEXT("OK    ") : TEXT("ÉCHEC "),
						*Removed, Inv ? Inv->CountOf(SelvaItems::Ids::Rope) : 0, Ropes);
					break;
				}
			}
		}), Travel + 1.2f, false);
	}
	Combat->ServerEquip(NAME_None);
	UE_LOG(LogSelva, Log, TEXT("[Test] equiptest terminé : %d OK, %d échec(s) (3 vérifications différées suivent)"), Passed, Failed);
	return true;
#endif
}
