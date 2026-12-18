// Selva - joueur à terre, ligoté ou pendu. Voir SelvaDownedComponent.h.

#include "SelvaDownedComponent.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Net/UnrealNetwork.h"
#include "Selva.h"
#include "SelvaCaptureCamp.h"
#include "SelvaCharacter.h"
#include "SelvaSurvivalComponent.h"

namespace
{
	const TCHAR* PlightName(ESelvaPlayerPlight P)
	{
		switch (P)
		{
		case ESelvaPlayerPlight::Downed: return TEXT("à terre");
		case ESelvaPlayerPlight::Bound: return TEXT("ligoté");
		case ESelvaPlayerPlight::Hanging: return TEXT("pendu");
		default: return TEXT("debout");
		}
	}

	const TCHAR* ActionName(ESelvaHelpAction A)
	{
		switch (A)
		{
		case ESelvaHelpAction::Revive: return TEXT("relever");
		case ESelvaHelpAction::Untie: return TEXT("se détacher");
		case ESelvaHelpAction::CutVine: return TEXT("couper la liane");
		case ESelvaHelpAction::PickLock: return TEXT("crocheter la porte");
		default: return TEXT("rien");
		}
	}
}

float USelvaDownedComponent::TestDownedTime = 0.f;

USelvaDownedComponent::USelvaDownedComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	SetIsReplicatedByDefault(true);
}

void USelvaDownedComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(USelvaDownedComponent, Plight);
	DOREPLIFETIME(USelvaDownedComponent, TimeLeft);
	DOREPLIFETIME(USelvaDownedComponent, Action);
	DOREPLIFETIME(USelvaDownedComponent, ActionProgress);
	DOREPLIFETIME(USelvaDownedComponent, Dragger);
}

void USelvaDownedComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (APlayerController* PC = InputController.Get())
	{
		if (HelpInput)
		{
			PC->PopInputComponent(HelpInput);
		}
		if (ULocalPlayer* LP = PC->GetLocalPlayer())
		{
			if (UEnhancedInputLocalPlayerSubsystem* Sub = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
			{
				Sub->RemoveMappingContext(HelpContext);
			}
		}
	}
	Super::EndPlay(EndPlayReason);
}

float USelvaDownedComponent::GetSpeedFactor() const
{
	switch (Plight)
	{
	case ESelvaPlayerPlight::Downed: return 0.12f; // il rampe
	case ESelvaPlayerPlight::Bound:
	case ESelvaPlayerPlight::Hanging: return 0.f;
	default: return 1.f;
	}
}

// ---------------------------------------------------------------------------------------
// États (serveur)
// ---------------------------------------------------------------------------------------

bool USelvaDownedComponent::TryGoDown()
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !bCanGoDown || bBleedingOut || Plight != ESelvaPlayerPlight::Standing)
	{
		return false;
	}
	Plight = ESelvaPlayerPlight::Downed;
	TimeLeft = TestDownedTime > 0.f ? TestDownedTime : DownedDuration;
	bWasDragged = false;
	ApplyPlightLocally();
	UE_LOG(LogSelva, Log, TEXT("[À terre] %s est à terre : %.0f s pour le relever"), *GetOwner()->GetName(), TimeLeft);
	return true;
}

void USelvaDownedComponent::Revive(const AActor* By)
{
	if (Plight != ESelvaPlayerPlight::Downed)
	{
		return;
	}
	EndDrag(TEXT("relevé"));
	UE_LOG(LogSelva, Log, TEXT("[À terre] %s relevé par %s (il restait %.0f s)"), *GetOwner()->GetName(), *GetNameSafe(By), TimeLeft);
	Plight = ESelvaPlayerPlight::Standing;
	TimeLeft = 0.f;
	if (const ASelvaCharacter* Character = Cast<ASelvaCharacter>(GetOwner()))
	{
		if (USelvaSurvivalComponent* Survival = Character->GetSurvival())
		{
			Survival->Heal(30.f);
		}
	}
	ApplyPlightLocally();
}

void USelvaDownedComponent::SetBound(ASelvaCaptureCamp* Camp)
{
	Plight = ESelvaPlayerPlight::Bound;
	TimeLeft = 0.f;
	CaptureCamp = Camp;
	CaptureStartTime = GetWorld()->GetTimeSeconds();
	ApplyPlightLocally();
	UE_LOG(LogSelva, Log, TEXT("[Capture] %s se réveille ligoté dans la cage de %s"), *GetOwner()->GetName(), *GetNameSafe(Camp));
}

void USelvaDownedComponent::SetHanging()
{
	Plight = ESelvaPlayerPlight::Hanging;
	TimeLeft = 0.f;
	ApplyPlightLocally();
	UE_LOG(LogSelva, Log, TEXT("[Capture] %s se réveille pendu par les pieds au point de passage"), *GetOwner()->GetName());
}

void USelvaDownedComponent::SetStanding(const TCHAR* Why)
{
	if (Plight == ESelvaPlayerPlight::Standing)
	{
		return;
	}
	EndDrag(Why);
	UE_LOG(LogSelva, Log, TEXT("[À terre] %s n'est plus %s (%s)"), *GetOwner()->GetName(), PlightName(Plight), Why);
	Plight = ESelvaPlayerPlight::Standing;
	TimeLeft = 0.f;
	ApplyPlightLocally();
}

bool USelvaDownedComponent::BeginDrag(AActor* Enemy)
{
	ACharacter* Me = Cast<ACharacter>(GetOwner());
	if (!Me || !Enemy || !IsDowned() || Dragger.IsValid() || bWasDragged)
	{
		return false;
	}
	Dragger = Enemy;
	bWasDragged = true;
	Me->GetCharacterMovement()->DisableMovement();
	// Ni l'un ni l'autre ne bute contre l'autre pendant le traînage.
	Me->GetCapsuleComponent()->IgnoreActorWhenMoving(Enemy, true);
	if (UPrimitiveComponent* EnemyRoot = Cast<UPrimitiveComponent>(Enemy->GetRootComponent()))
	{
		EnemyRoot->IgnoreActorWhenMoving(Me, true);
	}
	Me->AttachToActor(Enemy, FAttachmentTransformRules::KeepWorldTransform);
	Me->SetActorRelativeLocation(FVector(-110.f, 20.f, -30.f));
	UE_LOG(LogSelva, Log, TEXT("[À terre] %s saisit %s et le traîne"), *Enemy->GetName(), *Me->GetName());
	return true;
}

void USelvaDownedComponent::EndDrag(const TCHAR* Why)
{
	ACharacter* Me = Cast<ACharacter>(GetOwner());
	AActor* Enemy = Dragger.Get();
	if (!Me || (!Dragger.IsValid() && !Me->GetAttachParentActor()))
	{
		Dragger = nullptr;
		return;
	}
	Me->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	Me->SetActorRotation(FRotator(0.f, Me->GetActorRotation().Yaw, 0.f));
	Me->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	Me->GetCapsuleComponent()->ClearMoveIgnoreActors();
	if (Enemy)
	{
		if (UPrimitiveComponent* EnemyRoot = Cast<UPrimitiveComponent>(Enemy->GetRootComponent()))
		{
			EnemyRoot->IgnoreActorWhenMoving(Me, false);
		}
	}
	Dragger = nullptr;
	UE_LOG(LogSelva, Log, TEXT("[À terre] %s lâche %s (%s)"), *GetNameSafe(Enemy), *Me->GetName(), Why);
}

void USelvaDownedComponent::OnRep_Plight()
{
	ApplyPlightLocally();
}

void USelvaDownedComponent::ApplyPlightLocally()
{
	// Caméra au ras du sol à terre ; la vitesse suit GetSpeedFactor (ASelvaCharacter::UpdateCarrySpeed).
	if (UCameraComponent* Camera = GetOwner() ? GetOwner()->FindComponentByClass<UCameraComponent>() : nullptr)
	{
		if (DefaultCameraZ == TNumericLimits<float>::Max())
		{
			DefaultCameraZ = Camera->GetRelativeLocation().Z;
		}
		FVector Loc = Camera->GetRelativeLocation();
		Loc.Z = Plight == ESelvaPlayerPlight::Downed ? -40.f : DefaultCameraZ;
		Camera->SetRelativeLocation(Loc);
	}
}

// ---------------------------------------------------------------------------------------
// Tick
// ---------------------------------------------------------------------------------------

void USelvaDownedComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	TrySetupInput();
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		TickServer(DeltaTime);
		TickAction(DeltaTime);
	}
}

void USelvaDownedComponent::TickServer(float DeltaTime)
{
	if (Plight != ESelvaPlayerPlight::Downed)
	{
		return;
	}
	// Le mutant qui traîne est mort ou a disparu : il lâche.
	if (Dragger.IsValid() || GetOwner()->GetAttachParentActor())
	{
		const APawn* DraggerPawn = Cast<APawn>(Dragger.Get());
		if (!DraggerPawn || !DraggerPawn->GetController())
		{
			EndDrag(TEXT("le mutant est tombé"));
		}
	}
	TimeLeft -= DeltaTime;
	if (TimeLeft > 0.f)
	{
		return;
	}
	// Personne ne l'a relevé : il meurt (puis capture).
	EndDrag(TEXT("fin de la minute"));
	UE_LOG(LogSelva, Log, TEXT("[À terre] Personne n'a relevé %s : il succombe"), *GetOwner()->GetName());
	bBleedingOut = true;
	Plight = ESelvaPlayerPlight::Standing;
	ApplyPlightLocally();
	if (const ASelvaCharacter* Character = Cast<ASelvaCharacter>(GetOwner()))
	{
		if (USelvaSurvivalComponent* Survival = Character->GetSurvival())
		{
			Survival->ApplyDamage(1.e6f);
		}
	}
	bBleedingOut = false;
}

ESelvaHelpAction USelvaDownedComponent::ChooseAction(AActor*& OutSubject, float& OutDuration) const
{
	const AActor* Me = GetOwner();
	OutSubject = nullptr;
	OutDuration = 0.f;
	if (!Me)
	{
		return ESelvaHelpAction::None;
	}
	switch (Plight)
	{
	case ESelvaPlayerPlight::Bound:
		OutDuration = UntieTime;
		return ESelvaHelpAction::Untie;
	case ESelvaPlayerPlight::Hanging:
		OutDuration = CutVineTime;
		return ESelvaHelpAction::CutVine;
	case ESelvaPlayerPlight::Downed:
		return ESelvaHelpAction::None;
	default:
		break;
	}
	const FVector MyLoc = Me->GetActorLocation();
	// Un allié à terre, tout près : le relever.
	float Best = HelpRange;
	for (TActorIterator<ASelvaCharacter> It(GetWorld()); It; ++It)
	{
		const USelvaDownedComponent* Other = *It != Me ? It->FindComponentByClass<USelvaDownedComponent>() : nullptr;
		const float Dist = Other ? FVector::Dist(MyLoc, It->GetActorLocation()) : TNumericLimits<float>::Max();
		if (Other && Other->IsDowned() && Dist < Best)
		{
			Best = Dist;
			OutSubject = *It;
		}
	}
	if (OutSubject)
	{
		OutDuration = ReviveTime;
		return ESelvaHelpAction::Revive;
	}
	// La porte fermée d'une cage : la crocheter.
	for (TActorIterator<ASelvaCaptureCamp> It(GetWorld()); It; ++It)
	{
		if (!It->IsDoorOpen() && FVector::Dist2D(MyLoc, It->GetDoorLocation()) < HelpRange)
		{
			OutSubject = *It;
			OutDuration = It->IsInsideCage(MyLoc) ? PickLockInsideTime : PickLockOutsideTime;
			return ESelvaHelpAction::PickLock;
		}
	}
	return ESelvaHelpAction::None;
}

void USelvaDownedComponent::TickAction(float DeltaTime)
{
	if (!bHelpHeld)
	{
		if (Action != ESelvaHelpAction::None)
		{
			Action = ESelvaHelpAction::None;
			ActionProgress = 0.f;
		}
		return;
	}
	AActor* Subject = nullptr;
	float Duration = 0.f;
	const ESelvaHelpAction Wanted = ChooseAction(Subject, Duration);
	if (Wanted != Action || Subject != ActionSubject.Get())
	{
		Action = Wanted;
		ActionSubject = Subject;
		ActionDuration = Duration;
		ActionProgress = 0.f;
		if (Wanted != ESelvaHelpAction::None)
		{
			UE_LOG(LogSelva, Log, TEXT("[À terre] %s commence à %s (%.0f s)"), *GetOwner()->GetName(), ActionName(Wanted), Duration);
		}
	}
	if (Action == ESelvaHelpAction::None || ActionDuration <= 0.f)
	{
		return;
	}
	ActionProgress = FMath::Min(1.f, ActionProgress + DeltaTime / ActionDuration);
	if (ActionProgress >= 1.f)
	{
		const ESelvaHelpAction Done = Action;
		Action = ESelvaHelpAction::None;
		ActionProgress = 0.f;
		FinishAction(Done, ActionSubject.Get());
		ActionSubject = nullptr;
	}
}

void USelvaDownedComponent::FinishAction(ESelvaHelpAction Done, AActor* Subject)
{
	switch (Done)
	{
	case ESelvaHelpAction::Revive:
		if (USelvaDownedComponent* Other = Subject ? Subject->FindComponentByClass<USelvaDownedComponent>() : nullptr)
		{
			Other->Revive(GetOwner());
		}
		break;
	case ESelvaHelpAction::Untie:
		SetStanding(TEXT("lien frotté contre la pierre"));
		break;
	case ESelvaHelpAction::CutVine:
		SetStanding(TEXT("liane coupée au couteau"));
		break;
	case ESelvaHelpAction::PickLock:
		if (ASelvaCaptureCamp* Camp = Cast<ASelvaCaptureCamp>(Subject))
		{
			Camp->SetDoorOpen(true);
		}
		break;
	default:
		break;
	}
}

// ---------------------------------------------------------------------------------------
// Entrée (joueur local) : maintenir H
// ---------------------------------------------------------------------------------------

void USelvaDownedComponent::Server_SetHelpHeld_Implementation(bool bHeld)
{
	bHelpHeld = bHeld;
}

void USelvaDownedComponent::SetHelpHeld(bool bHeld)
{
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		bHelpHeld = bHeld;
	}
	else
	{
		Server_SetHelpHeld(bHeld);
	}
}

void USelvaDownedComponent::OnHelpPressed()
{
	SetHelpHeld(true);
}

void USelvaDownedComponent::OnHelpReleased()
{
	SetHelpHeld(false);
}

void USelvaDownedComponent::TrySetupInput()
{
	if (HelpInput)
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
	HelpAction = NewObject<UInputAction>(this, TEXT("IA_SelvaHelp"));
	HelpAction->ValueType = EInputActionValueType::Boolean;
	HelpContext = NewObject<UInputMappingContext>(this, TEXT("IMC_SelvaHelp"));
	HelpContext->MapKey(HelpAction, EKeys::H);
	Sub->AddMappingContext(HelpContext, 1);

	HelpInput = NewObject<UEnhancedInputComponent>(PC, TEXT("SelvaHelpInput"));
	HelpInput->RegisterComponent();
	HelpInput->BindAction(HelpAction, ETriggerEvent::Started, this, &USelvaDownedComponent::OnHelpPressed);
	HelpInput->BindAction(HelpAction, ETriggerEvent::Completed, this, &USelvaDownedComponent::OnHelpReleased);
	PC->PushInputComponent(HelpInput);
	InputController = PC;
}
