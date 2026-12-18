// Selva - lampe torche et torche du joueur (provisoires, lot 2).

#include "SelvaPlayerLightComponent.h"

#include "Camera/CameraComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Net/UnrealNetwork.h"
#include "Selva.h"
#include "SelvaCharacter.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaShapes.h"

USelvaPlayerLightComponent::USelvaPlayerLightComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	bLit = false;
	Kind = ESelvaLightKind::Flashlight;
	bFollowOwnerView = true;
}

void USelvaPlayerLightComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(USelvaPlayerLightComponent, Mode);
	DOREPLIFETIME(USelvaPlayerLightComponent, bHeadlampWorn);
	DOREPLIFETIME(USelvaPlayerLightComponent, HeadlampChargePct);
}

void USelvaPlayerLightComponent::BeginPlay()
{
	Super::BeginPlay();
	BuildVisuals();
	ApplyMode();
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		if (USelvaInventoryComponent* Inventory = GetInventory())
		{
			Inventory->OnItemUsed.AddDynamic(this, &USelvaPlayerLightComponent::HandleItemUsed);
			Inventory->OnInventoryChanged.AddDynamic(this, &USelvaPlayerLightComponent::HandleInventoryChanged);
		}
	}
}

USelvaInventoryComponent* USelvaPlayerLightComponent::GetInventory() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<USelvaInventoryComponent>() : nullptr;
}

void USelvaPlayerLightComponent::TellOwner(const FString& Text) const
{
	if (ASelvaCharacter* Character = Cast<ASelvaCharacter>(GetOwner()))
	{
		Character->Client_ShowNotice(Text);
	}
}

void USelvaPlayerLightComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (APlayerController* PC = InputController.Get())
	{
		if (LightInput)
		{
			PC->PopInputComponent(LightInput);
		}
		if (ULocalPlayer* LP = PC->GetLocalPlayer())
		{
			if (UEnhancedInputLocalPlayerSubsystem* Sub = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
			{
				Sub->RemoveMappingContext(LightContext);
			}
		}
	}
	Super::EndPlay(EndPlayReason);
}

void USelvaPlayerLightComponent::BuildVisuals()
{
	AActor* Owner = GetOwner();
	if (!Owner || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	// Accroché à la caméra : la lampe suit le regard chez soi ; chez les autres, la caméra du pion
	// suit la visée répliquée.
	USceneComponent* Anchor = Owner->FindComponentByClass<UCameraComponent>();
	if (!Anchor)
	{
		Anchor = Owner->GetRootComponent();
	}

	Beam = NewObject<USpotLightComponent>(Owner, TEXT("SelvaFlashlightBeam"));
	Beam->SetupAttachment(Anchor);
	Beam->SetRelativeLocation(FVector(10.f, 18.f, -14.f));
	Beam->SetIntensityUnits(ELightUnits::Lumens);
	// Échelle d'éclairage des cartes (soleil de midi vers 9 lux, frontale des Greffés à 90 lm).
	Beam->SetIntensity(FlashlightLumens);
	Beam->SetVolumetricScatteringIntensity(0.3f);
	Beam->SetLightColor(FLinearColor(0.95f, 0.97f, 1.f));
	Beam->SetInnerConeAngle(FlashlightHalfAngle * 0.6f);
	Beam->SetOuterConeAngle(FlashlightHalfAngle + 6.f);
	Beam->SetAttenuationRadius(FlashlightRange);
	Beam->SetCastShadows(true);
	Beam->SetVisibility(false);
	Beam->RegisterComponent();

	// Frontale : au front, faisceau large et doux, sans ombre (peu coûteux, même à quatre joueurs).
	HeadBeam = NewObject<USpotLightComponent>(Owner, TEXT("SelvaHeadlampBeam"));
	HeadBeam->SetupAttachment(Anchor);
	HeadBeam->SetRelativeLocation(FVector(6.f, 0.f, 9.f));
	HeadBeam->SetIntensityUnits(ELightUnits::Lumens);
	HeadBeam->SetIntensity(HeadlampLumens);
	HeadBeam->SetVolumetricScatteringIntensity(0.15f);
	HeadBeam->SetLightColor(FLinearColor(1.f, 0.96f, 0.88f));
	HeadBeam->SetInnerConeAngle(HeadlampHalfAngle * 0.45f);
	HeadBeam->SetOuterConeAngle(HeadlampHalfAngle + 8.f);
	HeadBeam->SetAttenuationRadius(HeadlampRange);
	HeadBeam->SetCastShadows(false);
	HeadBeam->MaxDrawDistance = HeadlampDrawDistance;
	HeadBeam->MaxDistanceFadeRange = 1000.f;
	HeadBeam->SetVisibility(false);
	HeadBeam->RegisterComponent();

	// Boîtier sur le front, vu des autres joueurs seulement.
	HeadlampMesh = NewObject<UStaticMeshComponent>(Owner, TEXT("SelvaHeadlampCase"));
	HeadlampMesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, SelvaShapes::CubePath));
	HeadlampMesh->SetupAttachment(Anchor);
	HeadlampMesh->SetRelativeLocation(FVector(4.f, 0.f, 9.f));
	HeadlampMesh->SetRelativeScale3D(FVector(0.035f, 0.07f, 0.045f));
	HeadlampMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HeadlampMesh->SetCastShadow(false);
	HeadlampMesh->SetOwnerNoSee(true);
	HeadlampMesh->SetVisibility(false);
	HeadlampMesh->RegisterComponent();
	SelvaShapes::ApplyColor(HeadlampMesh, FLinearColor(0.05f, 0.05f, 0.06f), 0.6f);

	TorchLight = NewObject<UPointLightComponent>(Owner, TEXT("SelvaTorchLight"));
	TorchLight->SetupAttachment(Anchor);
	TorchLight->SetRelativeLocation(FVector(45.f, 28.f, -5.f));
	TorchLight->SetIntensityUnits(ELightUnits::Lumens);
	TorchLight->SetIntensity(TorchLumens);
	TorchLight->SetVolumetricScatteringIntensity(0.3f);
	TorchLight->SetLightColor(FLinearColor(1.f, 0.55f, 0.2f));
	TorchLight->SetAttenuationRadius(TorchGlowRadius * 2.f);
	TorchLight->SetCastShadows(false);
	TorchLight->SetVisibility(false);
	TorchLight->RegisterComponent();

	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, SelvaShapes::CylinderPath);
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, SelvaShapes::SpherePath);
	TorchStick = NewObject<UStaticMeshComponent>(Owner, TEXT("SelvaTorchStick"));
	TorchStick->SetStaticMesh(Cylinder);
	TorchStick->SetupAttachment(Anchor);
	TorchStick->SetRelativeLocationAndRotation(FVector(40.f, 26.f, -30.f), FRotator(-20.f, 0.f, 10.f));
	TorchStick->SetRelativeScale3D(FVector(0.035f, 0.035f, 0.45f));
	TorchStick->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TorchStick->SetCastShadow(false);
	TorchStick->SetVisibility(false);
	TorchStick->RegisterComponent();
	SelvaShapes::ApplyColor(TorchStick, FLinearColor(0.12f, 0.07f, 0.03f), 0.9f);

	TorchFlame = NewObject<UStaticMeshComponent>(Owner, TEXT("SelvaTorchFlame"));
	TorchFlame->SetStaticMesh(Sphere);
	TorchFlame->SetupAttachment(Anchor);
	TorchFlame->SetRelativeLocation(FVector(46.f, 28.f, -9.f));
	TorchFlame->SetRelativeScale3D(FVector(0.07f, 0.07f, 0.11f));
	TorchFlame->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TorchFlame->SetCastShadow(false);
	TorchFlame->SetVisibility(false);
	TorchFlame->RegisterComponent();
	SelvaShapes::ApplyColor(TorchFlame, FLinearColor(1.f, 0.45f, 0.08f), 1.f);
}

void USelvaPlayerLightComponent::ApplyMode()
{
	switch (Mode)
	{
	case ESelvaPlayerLightMode::Flashlight:
		Kind = ESelvaLightKind::Flashlight;
		GlowRadius = 120.f;
		BeamRange = FlashlightRange;
		BeamHalfAngle = FlashlightHalfAngle;
		AttractRange = FlashlightAttractRange;
		break;
	case ESelvaPlayerLightMode::Headlamp:
		Kind = ESelvaLightKind::Flashlight;
		GlowRadius = 150.f;
		BeamRange = HeadlampRange;
		BeamHalfAngle = HeadlampHalfAngle;
		AttractRange = HeadlampAttractRange;
		break;
	case ESelvaPlayerLightMode::Torch:
		Kind = ESelvaLightKind::Torch;
		GlowRadius = TorchGlowRadius;
		BeamRange = 0.f;
		AttractRange = TorchAttractRange;
		break;
	default:
		break;
	}
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		bLit = Mode != ESelvaPlayerLightMode::Off;
	}
	if (Beam)
	{
		Beam->SetVisibility(Mode == ESelvaPlayerLightMode::Flashlight);
	}
	if (HeadBeam)
	{
		HeadBeam->SetVisibility(Mode == ESelvaPlayerLightMode::Headlamp);
		HeadlampMesh->SetVisibility(bHeadlampWorn);
	}
	const bool bTorch = Mode == ESelvaPlayerLightMode::Torch;
	if (TorchLight)
	{
		TorchLight->SetVisibility(bTorch);
		TorchStick->SetVisibility(bTorch);
		TorchFlame->SetVisibility(bTorch);
	}
}

void USelvaPlayerLightComponent::OnRep_Mode()
{
	ApplyMode();
	// Trace côté client (tests réseau) : ce que ce client voit de la lampe d'un joueur.
	UE_LOG(LogSelva, Log, TEXT("[Lumière] vu par ce client : %s mode %d, frontale portée %d, faisceau %s, charge %d %%"), *GetNameSafe(GetOwner()), int32(Mode),
		bHeadlampWorn ? 1 : 0, HeadBeam && HeadBeam->IsVisible() ? TEXT("visible") : TEXT("caché"), HeadlampChargePct);
}

void USelvaPlayerLightComponent::RequestMode(ESelvaPlayerLightMode NewMode)
{
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		Server_SetMode_Implementation(NewMode);
	}
	else
	{
		Server_SetMode(NewMode);
	}
}

void USelvaPlayerLightComponent::ToggleMode(ESelvaPlayerLightMode NewMode)
{
	RequestMode(Mode == NewMode ? ESelvaPlayerLightMode::Off : NewMode);
}

void USelvaPlayerLightComponent::Server_SetMode_Implementation(ESelvaPlayerLightMode NewMode)
{
	if (Mode == NewMode)
	{
		return;
	}
	if (NewMode == ESelvaPlayerLightMode::Headlamp)
	{
		if (!bHeadlampWorn)
		{
			TellOwner(GetInventory() && GetInventory()->CountOf(SelvaItems::Ids::Headlamp) > 0
				? TEXT("Mets d'abord la frontale (Q sur l'objet)") : TEXT("Pas de lampe frontale"));
			return;
		}
		if (HeadlampCharge <= 0.f && !ServerLoadBattery())
		{
			TellOwner(TEXT("Frontale : plus de piles"));
			return;
		}
	}
	Mode = NewMode;
	ApplyMode();
	UE_LOG(LogSelva, Log, TEXT("[Lumière] %s : %s"), *GetNameSafe(GetOwner()),
		Mode == ESelvaPlayerLightMode::Flashlight ? TEXT("lampe allumée") : Mode == ESelvaPlayerLightMode::Torch ? TEXT("torche brandie")
		: Mode == ESelvaPlayerLightMode::Headlamp ? TEXT("frontale allumée") : TEXT("éteint"));
}

// ---------------------------------------------------------------------------------------------
// Frontale : port, piles
// ---------------------------------------------------------------------------------------------

void USelvaPlayerLightComponent::HandleItemUsed(const USelvaItemDefinition* Item, AActor* User)
{
	if (Item && User == GetOwner() && Item->ItemId == SelvaItems::Ids::Headlamp)
	{
		ServerSetHeadlampWorn(!bHeadlampWorn);
	}
}

void USelvaPlayerLightComponent::HandleInventoryChanged()
{
	// Frontale lâchée ou perdue : elle quitte la tête.
	const USelvaInventoryComponent* Inventory = GetInventory();
	if (bHeadlampWorn && Inventory && Inventory->CountOf(SelvaItems::Ids::Headlamp) <= 0)
	{
		ServerSetHeadlampWorn(false);
	}
}

void USelvaPlayerLightComponent::ServerSetHeadlampWorn(bool bWorn)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || bHeadlampWorn == bWorn)
	{
		return;
	}
	bHeadlampWorn = bWorn;
	if (!bWorn && Mode == ESelvaPlayerLightMode::Headlamp)
	{
		Mode = ESelvaPlayerLightMode::Off;
	}
	ApplyMode();
	GetOwner()->ForceNetUpdate();
	const int32 Batteries = GetInventory() ? GetInventory()->CountOf(SelvaItems::Ids::Battery) : 0;
	TellOwner(bWorn ? FString::Printf(TEXT("Frontale sur la tête : J pour l'allumer (%d pile%s)"), Batteries, Batteries > 1 ? TEXT("s") : TEXT("")) : FString(TEXT("Frontale rangée")));
	UE_LOG(LogSelva, Log, TEXT("[Lumière] %s : frontale %s (charge %.0f s, %d piles)"), *GetNameSafe(GetOwner()), bWorn ? TEXT("mise") : TEXT("enlevée"), HeadlampCharge, Batteries);
}

void USelvaPlayerLightComponent::ServerSetHeadlampCharge(float Seconds)
{
	HeadlampCharge = FMath::Clamp(Seconds, 0.f, HeadlampSecondsPerBattery);
	HeadlampChargePct = uint8(FMath::CeilToInt(100.f * HeadlampCharge / HeadlampSecondsPerBattery));
}

bool USelvaPlayerLightComponent::ServerLoadBattery()
{
	USelvaInventoryComponent* Inventory = GetInventory();
	if (!Inventory || !Inventory->RemoveItem(SelvaItems::Ids::Battery, 1))
	{
		return false;
	}
	ServerSetHeadlampCharge(HeadlampSecondsPerBattery);
	const int32 Left = Inventory->CountOf(SelvaItems::Ids::Battery);
	UE_LOG(LogSelva, Log, TEXT("[Lumière] %s : pile neuve dans la frontale (%d en réserve)"), *GetNameSafe(GetOwner()), Left);
	return true;
}

void USelvaPlayerLightComponent::ServerTickHeadlamp(float DeltaTime)
{
	if (Mode != ESelvaPlayerLightMode::Headlamp)
	{
		return;
	}
	ServerSetHeadlampCharge(HeadlampCharge - DeltaTime);
	if (HeadlampCharge > 0.f)
	{
		return;
	}
	if (ServerLoadBattery())
	{
		const int32 Left = GetInventory() ? GetInventory()->CountOf(SelvaItems::Ids::Battery) : 0;
		TellOwner(FString::Printf(TEXT("Pile changée (%d en réserve)"), Left));
		return;
	}
	Mode = ESelvaPlayerLightMode::Off;
	ApplyMode();
	TellOwner(TEXT("Frontale à plat : plus de piles"));
	UE_LOG(LogSelva, Log, TEXT("[Lumière] %s : frontale à plat, plus de piles"), *GetNameSafe(GetOwner()));
}

void USelvaPlayerLightComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	TrySetupInput();
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		ServerTickHeadlamp(DeltaTime);
	}
	// Pile presque vide : la frontale faiblit et clignote un peu (vu de tous).
	if (HeadBeam && Mode == ESelvaPlayerLightMode::Headlamp)
	{
		FlickerTime += DeltaTime;
		const float Pct = HeadlampChargePct / 100.f;
		const float Weak = Pct < 0.1f ? 0.45f + 0.35f * (Pct / 0.1f) + 0.2f * FMath::Abs(FMath::Sin(FlickerTime * 17.f)) : 1.f;
		HeadBeam->SetIntensity(HeadlampLumens * FMath::Min(1.f, Weak));
	}
	// Flamme vivante : l'intensité vacille.
	if (TorchLight && Mode == ESelvaPlayerLightMode::Torch)
	{
		FlickerTime += DeltaTime;
		const float Flicker = 0.85f + 0.1f * FMath::Sin(FlickerTime * 13.f) + 0.05f * FMath::Sin(FlickerTime * 31.f + 1.3f);
		TorchLight->SetIntensity(TorchLumens * Flicker);
	}
}

void USelvaPlayerLightComponent::TrySetupInput()
{
	if (LightInput)
	{
		return;
	}
	const APawn* Pawn = Cast<APawn>(GetOwner());
	APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!PC || !Pawn->IsLocallyControlled() || !PC->GetLocalPlayer())
	{
		return;
	}
	UEnhancedInputLocalPlayerSubsystem* Sub = PC->GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
	if (!Sub)
	{
		return;
	}
	FlashlightAction = NewObject<UInputAction>(this, TEXT("IA_SelvaFlashlight"));
	FlashlightAction->ValueType = EInputActionValueType::Boolean;
	TorchAction = NewObject<UInputAction>(this, TEXT("IA_SelvaTorch"));
	TorchAction->ValueType = EInputActionValueType::Boolean;
	LightContext = NewObject<UInputMappingContext>(this, TEXT("IMC_SelvaLight"));
	LightContext->MapKey(FlashlightAction, EKeys::L);
	LightContext->MapKey(TorchAction, EKeys::T);
	HeadlampAction = NewObject<UInputAction>(this, TEXT("IA_SelvaHeadlamp"));
	HeadlampAction->ValueType = EInputActionValueType::Boolean;
	LightContext->MapKey(HeadlampAction, EKeys::J);
	Sub->AddMappingContext(LightContext, 1);

	LightInput = NewObject<UEnhancedInputComponent>(PC, TEXT("SelvaLightInput"));
	LightInput->RegisterComponent();
	LightInput->BindAction(FlashlightAction, ETriggerEvent::Started, this, &USelvaPlayerLightComponent::OnToggleFlashlight);
	LightInput->BindAction(TorchAction, ETriggerEvent::Started, this, &USelvaPlayerLightComponent::OnToggleTorch);
	LightInput->BindAction(HeadlampAction, ETriggerEvent::Started, this, &USelvaPlayerLightComponent::OnToggleHeadlamp);
	PC->PushInputComponent(LightInput);
	InputController = PC;
}

void USelvaPlayerLightComponent::OnToggleFlashlight()
{
	ToggleMode(ESelvaPlayerLightMode::Flashlight);
}

void USelvaPlayerLightComponent::OnToggleTorch()
{
	ToggleMode(ESelvaPlayerLightMode::Torch);
}

void USelvaPlayerLightComponent::OnToggleHeadlamp()
{
	ToggleMode(ESelvaPlayerLightMode::Headlamp);
}
