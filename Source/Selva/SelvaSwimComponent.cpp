// Selva - nage du joueur. Voir SelvaSwimComponent.h.

#include "SelvaSwimComponent.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/PointLightComponent.h"
#include "UObject/UObjectIterator.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimSequenceBase.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "RenderingThread.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "TwoBoneIK.h"
#include "Selva.h"
#include "SelvaCharacter.h"
#include "SelvaCombatComponent.h"
#include "SelvaCraftingComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaPlayerLightComponent.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaSwimAnimInstance.h"
#include "SelvaSwimArms.h"
#include "SelvaSwimMovement.h"
#include "SelvaWater.h"

namespace
{
	/** Courbe fermée passant par des points clés (phases croissantes dans [0,1)), Catmull-Rom. */
	FVector CyclicCurve(const TArray<TPair<float, FVector>>& Keys, float Phase)
	{
		const int32 N = Keys.Num();
		Phase = FMath::Fmod(FMath::Fmod(Phase, 1.f) + 1.f, 1.f);
		int32 I = N - 1;
		for (int32 K = 0; K < N; ++K)
		{
			const float Next = K + 1 < N ? Keys[K + 1].Key : 1.f + Keys[0].Key;
			if (Phase >= Keys[K].Key && Phase < Next)
			{
				I = K;
				break;
			}
		}
		const float P0 = Keys[I].Key;
		float P1 = Keys[(I + 1) % N].Key;
		if (P1 <= P0) P1 += 1.f;
		float Ph = Phase;
		if (Ph < P0) Ph += 1.f;
		const float T = FMath::Clamp((Ph - P0) / FMath::Max(P1 - P0, 0.001f), 0.f, 1.f);
		const FVector& A = Keys[(I + N - 1) % N].Value;
		const FVector& B = Keys[I].Value;
		const FVector& C = Keys[(I + 1) % N].Value;
		const FVector& D = Keys[(I + 2) % N].Value;
		const float T2 = T * T, T3 = T2 * T;
		return 0.5f * ((2.f * B) + (-A + C) * T + (2.f * A - 5.f * B + 4.f * C - D) * T2 + (-A + 3.f * B - 3.f * C + D) * T3);
	}

	// Corps vu des autres. Deux repères pour les cibles des mains et des pieds (par rapport à l'épaule /
	// la hanche, X du côté du membre multiplié par Side) :
	//  - « droit » : le maillage non basculé (avant = +Y, haut = +Z) ; sert en surface, où l'eau est
	//    horizontale quelle que soit la bascule du corps ;
	//  - « corps » : le maillage basculé ; sert sous l'eau, où le corps suit la direction de nage.
	const TArray<TPair<float, FVector>>& SurfaceArmUpright()
	{
		static const TArray<TPair<float, FVector>> Keys = {
			{ 0.00f, FVector(-8.f, 26.f, -18.f) },  // mains jointes sous le menton, sous l'eau
			{ 0.22f, FVector(-6.f, 58.f, -12.f) },  // tendues devant
			{ 0.36f, FVector(-4.f, 62.f, -13.f) },  // glisse
			{ 0.55f, FVector(34.f, 44.f, -20.f) },  // écartées
			{ 0.72f, FVector(26.f, 18.f, -32.f) },  // tirées
			{ 0.88f, FVector(2.f, 16.f, -28.f) },   // ramenées
		};
		return Keys;
	}

	const TArray<TPair<float, FVector>>& UnderArmBody()
	{
		static const TArray<TPair<float, FVector>> Keys = {
			{ 0.00f, FVector(-10.f, 24.f, 16.f) },  // sous le menton
			{ 0.25f, FVector(-8.f, 12.f, 66.f) },   // tendus au-delà de la tête
			{ 0.38f, FVector(-4.f, 12.f, 68.f) },   // glisse
			{ 0.55f, FVector(44.f, 18.f, 46.f) },   // grand écart
			{ 0.74f, FVector(34.f, 34.f, -2.f) },   // tirés jusqu'aux hanches
			{ 0.88f, FVector(-2.f, 30.f, 4.f) },    // ramenés
		};
		return Keys;
	}

	const TArray<TPair<float, FVector>>& SurfaceLegUpright()
	{
		// Brasse : ciseaux (talons ramenés, poussée vers l'extérieur, jambes serrées), en décalage avec les bras.
		static const TArray<TPair<float, FVector>> Keys = {
			{ 0.00f, FVector(6.f, -50.f, -74.f) },
			{ 0.35f, FVector(20.f, -22.f, -56.f) },
			{ 0.60f, FVector(36.f, -42.f, -70.f) },
			{ 0.80f, FVector(8.f, -52.f, -73.f) },
		};
		return Keys;
	}

	const FName SoundKinds[] = { TEXT("Entree"), TEXT("Sortie"), TEXT("Brasse"), TEXT("BrasseSous"), TEXT("Plonge"),
		TEXT("Bulles"), TEXT("Halete"), TEXT("SousEau") };
}

USelvaSwimComponent::USelvaSwimComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	SetIsReplicatedByDefault(false);
}

USelvaSwimComponent* USelvaSwimComponent::Get(const AActor* Owner)
{
	return Owner ? Owner->FindComponentByClass<USelvaSwimComponent>() : nullptr;
}

ASelvaCharacter* USelvaSwimComponent::GetCharacter() const
{
	return Cast<ASelvaCharacter>(GetOwner());
}

USelvaCharacterMovement* USelvaSwimComponent::GetSwimMovement() const
{
	const ASelvaCharacter* C = GetCharacter();
	return C ? Cast<USelvaCharacterMovement>(C->GetCharacterMovement()) : nullptr;
}

bool USelvaSwimComponent::IsSwimming() const
{
	const ASelvaCharacter* C = GetCharacter();
	return C && C->GetCharacterMovement() && C->GetCharacterMovement()->MovementMode == MOVE_Swimming;
}

bool USelvaSwimComponent::IsLocalViewer() const
{
	const ASelvaCharacter* C = GetCharacter();
	return C && C->IsLocallyControlled() && Cast<APlayerController>(C->GetController()) != nullptr;
}

void USelvaSwimComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() != NM_DedicatedServer)
	{
		LoadSounds();
	}
}

void USelvaSwimComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bMixPushed && UnderwaterMix)
	{
		UGameplayStatics::PopSoundMixModifier(this, UnderwaterMix);
		bMixPushed = false;
	}
	SetArmsFirstPerson(false);
	Super::EndPlay(EndPlayReason);
}

void USelvaSwimComponent::SetArmsFirstPerson(bool bOn)
{
	if (bOn == bArmsFirstPerson)
	{
		return;
	}
	bArmsFirstPerson = bOn;
	if (SwimArms)
	{
		SwimArms->SetFirstPersonPrimitiveType(bOn ? EFirstPersonPrimitiveType::FirstPerson : EFirstPersonPrimitiveType::None);
		SwimArms->SetOverlayMaterial(bOn && SurfaceArmsWetTint > 0.f ? WetArmsMID.Get() : nullptr);
	}
	// Seuls les maillages marqués « première personne » sont concernés par l'échelle de la caméra : le reste
	// de l'image ne change pas. Même champ que la caméra (bras à la même place à l'écran que sans ce rendu).
	ASelvaCharacter* C = GetCharacter();
	if (UCameraComponent* Camera = C ? C->GetFirstPersonCamera() : nullptr)
	{
		Camera->SetEnableFirstPersonFieldOfView(false);
		Camera->SetFirstPersonScale(FMath::Clamp(SurfaceArmsFirstPersonScale, 0.01f, 1.f));
		Camera->SetEnableFirstPersonScale(bOn);
	}
	// Bras rapprochés de l'œil : plan de coupe proche abaissé le temps de la nage en surface.
	if (SurfaceArmsNearClip > 0.f || !bOn)
	{
		float NewNear = 0.f;
		if (bOn)
		{
			SavedNearClip = GNearClippingPlane;
			NewNear = FMath::Min(SurfaceArmsNearClip, GNearClippingPlane);
		}
		else if (SavedNearClip > 0.f)
		{
			NewNear = SavedNearClip;
			SavedNearClip = 0.f;
		}
		if (NewNear > 0.f)
		{
			GNearClippingPlane = NewNear;
			ENQUEUE_RENDER_COMMAND(SelvaSwimNearClip)([NewNear](FRHICommandListImmediate&) { GNearClippingPlane_RenderThread = NewNear; });
		}
	}
	UE_LOG(LogSelva, Log, TEXT("[Nage] bras en rendu première personne : %d (échelle %.2f, plan proche %.1f cm)"),
		bOn ? 1 : 0, SurfaceArmsFirstPersonScale, GNearClippingPlane);
}

// ---------------------------------------------------------------------------------------------
// Sons
// ---------------------------------------------------------------------------------------------

void USelvaSwimComponent::LoadSounds()
{
	if (bSoundsLoaded)
	{
		return;
	}
	bSoundsLoaded = true;
	int32 Total = 0;
	for (const FName Kind : SoundKinds)
	{
		TArray<TObjectPtr<USoundBase>>& List = Sounds.FindOrAdd(Kind);
		const FString Base = FString::Printf(TEXT("S_Nage_%s"), *Kind.ToString());
		TArray<FString> Names = { Base };
		for (int32 i = 0; i < 10; ++i)
		{
			Names.Add(FString::Printf(TEXT("%s_%02d"), *Base, i));
		}
		for (const FString& Name : Names)
		{
			const FString Path = FString::Printf(TEXT("%s/%s.%s"), *SoundFolder, *Name, *Name);
			if (USoundBase* Sound = LoadObject<USoundBase>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				List.Add(Sound);
			}
		}
		Total += List.Num();
	}
	Attenuation = NewObject<USoundAttenuation>(this);
	Attenuation->Attenuation.bAttenuate = true;
	Attenuation->Attenuation.bSpatialize = true;
	Attenuation->Attenuation.AttenuationShapeExtents = FVector(250.f, 0.f, 0.f);
	Attenuation->Attenuation.FalloffDistance = 2600.f;
	UE_LOG(LogSelva, Log, TEXT("[Nage] %d son(s) de nage chargé(s) depuis %s"), Total, *SoundFolder);
}

void USelvaSwimComponent::PlaySound(FName Kind, const FVector& Location, float Volume, float Pitch)
{
	SoundEvents.FindOrAdd(Kind)++;
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const TArray<TObjectPtr<USoundBase>>* List = Sounds.Find(Kind);
	if (!List || List->IsEmpty())
	{
		return; // point d'accroche sans son
	}
	USoundBase* Sound = (*List)[FMath::RandRange(0, List->Num() - 1)];
	if (IsLocalViewer())
	{
		UGameplayStatics::PlaySound2D(this, Sound, Volume, Pitch);
	}
	else
	{
		UGameplayStatics::PlaySoundAtLocation(this, Sound, Location, Volume, Pitch, 0.f, Attenuation);
	}
}

// ---------------------------------------------------------------------------------------------
// Entrées du joueur local
// ---------------------------------------------------------------------------------------------

bool USelvaSwimComponent::HandleJumpPressed()
{
	if (!IsSwimming())
	{
		return false;
	}
	bSwimUpHeld = true;
	return true;
}

void USelvaSwimComponent::HandleJumpReleased()
{
	bSwimUpHeld = false;
}

bool USelvaSwimComponent::HandleDivePressed()
{
	if (!IsSwimming())
	{
		return false;
	}
	bDiveHeld = true;
	return true;
}

void USelvaSwimComponent::HandleDiveReleased()
{
	bDiveHeld = false;
}

FVector USelvaSwimComponent::GetSwimForward(const FRotator& ControlRotation) const
{
	const float Pitch = FRotator::NormalizeAxis(ControlRotation.Pitch);
	const USelvaCharacterMovement* Move = GetSwimMovement();
	const bool bAtSurface = Move && Move->GetFloatDepth() < 25.f;
	// En surface, on nage à plat ; on ne plonge qu'en regardant franchement vers le bas.
	if (bAtSurface && Pitch > -SurfaceDivePitch)
	{
		return FRotator(0.f, ControlRotation.Yaw, 0.f).Vector();
	}
	return FRotator(Pitch, ControlRotation.Yaw, 0.f).Vector();
}

void USelvaSwimComponent::SetTestInput(const FVector& Input, float Seconds)
{
	TestInput = Input;
	const UWorld* World = GetWorld();
	TestInputUntil = World ? World->GetTimeSeconds() + Seconds : 0.0;
}

void USelvaSwimComponent::ApplyLocalInput()
{
	ASelvaCharacter* C = GetCharacter();
	if (!C)
	{
		return;
	}
	if (IsSwimming())
	{
		if (bSwimUpHeld)
		{
			C->AddMovementInput(FVector::UpVector, 1.f);
		}
		if (bDiveHeld)
		{
			C->AddMovementInput(FVector::UpVector, -1.f);
		}
	}
	else
	{
		bSwimUpHeld = bDiveHeld = false;
	}
	if (!TestInput.IsNearlyZero() && GetWorld()->GetTimeSeconds() < TestInputUntil)
	{
		C->AddMovementInput(TestInput.GetSafeNormal(), FMath::Min(TestInput.Size(), 1.f));
	}
}

// ---------------------------------------------------------------------------------------------
// Image par image
// ---------------------------------------------------------------------------------------------

void USelvaSwimComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!GetCharacter())
	{
		return;
	}
	TickState(DeltaTime);
	if (GetOwner()->HasAuthority())
	{
		TickServer();
	}
	if (GetNetMode() != NM_DedicatedServer)
	{
		TickSounds(DeltaTime);
#if !UE_BUILD_SHIPPING
		if (IsLocalViewer())
		{
			TickDemo(DeltaTime);
			if (bFollowOther)
			{
				TickFollow(DeltaTime);
			}
		}
		if (ExternalCamera.IsValid())
		{
			// Caméra de spectateur : on se voit comme les autres (pose du corps, pas de bras ni d'image sous l'eau).
			const FVector Target = GetCharacter()->GetActorLocation() - FVector(0.f, 0.f, 30.f);
			const FRotator Want = (Target - ExternalCamera->GetActorLocation()).Rotation();
			ExternalCamera->SetActorRotation(FMath::RInterpTo(ExternalCamera->GetActorRotation(), Want, DeltaTime, 4.f));
			TickBodyPose(DeltaTime);
		}
		else
#endif
		if (IsLocalViewer())
		{
			TickLocalView(DeltaTime);
			SetBodyPoseActive(false); // fin d'une caméra de spectateur : le corps normal revient
		}
		else
		{
			TickBodyPose(DeltaTime);
		}
	}
}

void USelvaSwimComponent::TickState(float DeltaTime)
{
	ASelvaCharacter* C = GetCharacter();
	const USelvaCharacterMovement* Move = GetSwimMovement();
	const bool bSwimming = IsSwimming();
	HeadDepth = Move ? Move->GetDepthOf(C->GetPawnViewLocation()) : -1000.f;
	bHeadUnder = bSwimming && HeadDepth > 2.f;

	const float MaxSpeed = Move ? FMath::Max(Move->MaxSwimSpeed, 1.f) : 260.f;
	const float Speed = C->GetVelocity().Size();
	SpeedRatio = FMath::FInterpTo(SpeedRatio, FMath::Clamp(Speed / MaxSpeed, 0.f, 1.3f), DeltaTime, 4.f);
	// Par rapport à la vitesse de base : dépasse 1 au sprint (brassées plus rapides et plus amples).
	SpeedAbs = FMath::FInterpTo(SpeedAbs, FMath::Clamp(Speed / FMath::Max(C->BaseSwimSpeed, 1.f), 0.f, 1.8f), DeltaTime, 3.f);
	UnderBlend = FMath::FInterpTo(UnderBlend, bHeadUnder ? 1.f : 0.f, DeltaTime, 2.5f);
	if (bSwimming)
	{
		// Brassées plus lentes et amples sous l'eau, petites godilles sur place.
		const float Rate = (0.5f + 0.5f * FMath::Min(SpeedAbs, 1.6f)) * FMath::Lerp(1.f, 0.92f, UnderBlend);
		LastStrokePhase = StrokePhase;
		StrokePhase = FMath::Fmod(StrokePhase + DeltaTime * Rate, 1.f);
	}
}

bool USelvaSwimComponent::IsWeaponStowed() const
{
	return IsSwimming() && !IsHarpoonHeld();
}

void USelvaSwimComponent::TickServer()
{
	const bool bSwimming = IsSwimming();
	if (bSwimming && !bServerSwimming)
	{
		++ServerWaterEntries;
		ASelvaCharacter* C = GetCharacter();
		// Pas de bûches ni de grosses pierres à la nage : elles tombent dans l'eau.
		C->DropCarriedLoads();
		// Arme rangée, sauf le fusil-harpon qui sert sous l'eau.
		if (USelvaCombatComponent* Combat = C->GetCombat())
		{
			const FName Held = Combat->GetEquippedId();
			if (!Held.IsNone() && !IsHarpoonHeld())
			{
				Combat->ServerEquip(NAME_None);
				UE_LOG(LogSelva, Log, TEXT("[Nage] %s range %s pour nager"), *C->GetName(), *Held.ToString());
			}
		}
		UE_LOG(LogSelva, Log, TEXT("[Nage] %s entre dans l'eau"), *C->GetName());
	}
	else if (!bSwimming && bServerSwimming)
	{
		UE_LOG(LogSelva, Log, TEXT("[Nage] %s sort de l'eau"), *GetNameSafe(GetOwner()));
	}
	bServerSwimming = bSwimming;

	if (bHeadUnder && !bServerHeadUnder)
	{
		ASelvaCharacter* C = GetCharacter();
		// Les flammes s'éteignent ; la lampe et la frontale sont étanches.
		bool bDoused = false;
		if (USelvaCombatComponent* Combat = C->GetCombat())
		{
			bDoused |= Combat->ServerDouseLighter();
		}
		if (USelvaCraftingComponent* Crafting = C->GetCrafting())
		{
			bDoused |= Crafting->ServerExtinguishTorch();
		}
		if (USelvaPlayerLightComponent* Light = C->FindComponentByClass<USelvaPlayerLightComponent>(); Light && Light->GetMode() == ESelvaPlayerLightMode::Torch)
		{
			Light->RequestMode(ESelvaPlayerLightMode::Off);
			bDoused = true;
		}
		if (bDoused)
		{
			C->Client_ShowNotice(TEXT("L'eau a éteint la flamme"));
		}
	}
	bServerHeadUnder = bHeadUnder;
}

bool USelvaSwimComponent::IsHarpoonHeld() const
{
	const ASelvaCharacter* C = GetCharacter();
	const USelvaCombatComponent* Combat = C ? C->GetCombat() : nullptr;
	const USelvaItemDefinition* Weapon = Combat ? Combat->GetWeapon() : nullptr;
	return Weapon && Weapon->WeaponKind == ESelvaWeaponKind::Harpoon;
}

void USelvaSwimComponent::TickSounds(float DeltaTime)
{
	ASelvaCharacter* C = GetCharacter();
	const bool bSwimming = IsSwimming();
	const FVector Location = C->GetActorLocation();
	const double Now = GetWorld()->GetTimeSeconds();
	if (bSwimming != bWasSwimming)
	{
		if (bSwimming)
		{
			OnEnterWater();
		}
		else
		{
			OnLeaveWater();
		}
		bWasSwimming = bSwimming;
	}
	if (bSwimming)
	{
		// Une brassée à chaque extension des bras.
		const bool bCrossed = LastStrokePhase < 0.22f && StrokePhase >= 0.22f;
		if (bCrossed && SpeedRatio > 0.2f)
		{
			PlaySound(bHeadUnder ? TEXT("BrasseSous") : TEXT("Brasse"), Location, bHeadUnder ? 0.6f : 0.55f + 0.3f * FMath::Min(SpeedRatio, 1.f), FMath::FRandRange(0.92f, 1.08f));
		}
	}
	if (bHeadUnder != bWasHeadUnder)
	{
		if (bHeadUnder)
		{
			HeadUnderSince = Now;
			PlaySound(TEXT("Plonge"), Location, 0.8f);
			NextBubbleTime = Now + FMath::FRandRange(2.f, 4.f);
		}
		else if (bSwimming)
		{
			// Reprise de souffle : haletante après une longue apnée (ou air bas, pour le joueur lui-même).
			bool bGasp = Now - HeadUnderSince > GaspAfter;
			if (const USelvaBreathComponent* Breath = C->FindComponentByClass<USelvaBreathComponent>(); Breath && C->IsLocallyControlled())
			{
				bGasp |= Breath->GetAirPct() < 0.5f;
			}
			if (bGasp)
			{
				PlaySound(TEXT("Halete"), Location + FVector(0.f, 0.f, 60.f), 0.9f);
			}
		}
		bWasHeadUnder = bHeadUnder;
	}
	if (bHeadUnder && Now >= NextBubbleTime)
	{
		PlaySound(TEXT("Bulles"), C->GetPawnViewLocation(), 0.5f, FMath::FRandRange(0.9f, 1.1f));
		NextBubbleTime = Now + FMath::FRandRange(2.5f, 5.f);
	}
}

void USelvaSwimComponent::OnEnterWater()
{
	ASelvaCharacter* C = GetCharacter();
	const FVector V = C->GetVelocity();
	// Plongeon ou chute : grande gerbe ; entrée à pied : petite.
	const float Strength = FMath::Clamp((-V.Z - 150.f) / 700.f, 0.f, 1.f);
	const USelvaCharacterMovement* Move = GetSwimMovement();
	FVector At = C->GetActorLocation();
	if (Move)
	{
		At.Z = Move->GetFloatPointZ();
	}
	PlaySound(TEXT("Entree"), At, 0.45f + 0.55f * Strength, 1.05f - 0.15f * Strength);
}

void USelvaSwimComponent::OnLeaveWater()
{
	ASelvaCharacter* C = GetCharacter();
	PlaySound(TEXT("Sortie"), C->GetActorLocation(), 0.8f);
	if (IsLocalViewer())
	{
		WetUntil = GetWorld()->GetTimeSeconds() + WetDuration;
	}
	bSwimUpHeld = bDiveHeld = false;
}

float USelvaSwimComponent::GetWetAlpha() const
{
	const UWorld* World = GetWorld();
	if (!World || WetUntil <= 0.0)
	{
		return 0.f;
	}
	const float Left = static_cast<float>(WetUntil - World->GetTimeSeconds());
	return FMath::Clamp(Left / FMath::Max(WetDuration, 0.1f), 0.f, 1.f);
}

// ---------------------------------------------------------------------------------------------
// Joueur local : vue, bras, image et son sous l'eau
// ---------------------------------------------------------------------------------------------

void USelvaSwimComponent::EnsureLocalEffects()
{
	if (UnderwaterPP)
	{
		return;
	}
	AActor* Owner = GetOwner();
	UnderwaterPP = NewObject<UPostProcessComponent>(Owner, TEXT("UnderwaterPP"));
	UnderwaterPP->bUnbound = true;
	UnderwaterPP->Priority = 50.f;
	UnderwaterPP->BlendWeight = 0.f;
	FPostProcessSettings& S = UnderwaterPP->Settings;
	S.bOverride_ColorSaturation = true;
	S.ColorSaturation = FVector4(0.72f, 0.72f, 0.72f, 1.f);
	S.bOverride_ColorContrast = true;
	S.ColorContrast = FVector4(0.86f, 0.86f, 0.86f, 1.f);
	S.bOverride_ColorGain = true;
	S.ColorGain = FVector4(0.68f, 0.9f, 0.88f, 1.f);
	S.bOverride_SceneColorTint = true;
	S.SceneColorTint = FLinearColor(0.7f, 0.92f, 0.9f);
	S.bOverride_VignetteIntensity = true;
	S.VignetteIntensity = 0.6f;
	S.bOverride_BloomIntensity = true;
	S.BloomIntensity = 1.4f;
	S.bOverride_SceneFringeIntensity = true;
	S.SceneFringeIntensity = 0.5f;
	// Eau trouble : le lointain se brouille, les mains (30 à 80 cm) restent nettes.
	S.bOverride_DepthOfFieldFocalDistance = true;
	S.DepthOfFieldFocalDistance = 70.f;
	S.bOverride_DepthOfFieldFstop = true;
	S.DepthOfFieldFstop = 4.f;
	S.bOverride_DepthOfFieldNearTransitionRegion = true;
	S.DepthOfFieldNearTransitionRegion = 60.f;
	// Pas d'exposition écrasée : les bras restaient presque noirs.
	S.bOverride_AutoExposureBias = true;
	S.AutoExposureBias = 0.f;
	S.bOverride_MotionBlurAmount = true;
	S.MotionBlurAmount = 0.15f;
	UnderwaterPP->SetupAttachment(Owner->GetRootComponent());
	UnderwaterPP->RegisterComponent();

	// À la nage (surface comprise) : les bras bougent vite près de l'œil, le flou de mouvement les noyait.
	SwimPP = NewObject<UPostProcessComponent>(Owner, TEXT("SwimPP"));
	SwimPP->bUnbound = true;
	SwimPP->Priority = 49.f;
	SwimPP->BlendWeight = 0.f;
	SwimPP->Settings.bOverride_MotionBlurAmount = true;
	SwimPP->Settings.MotionBlurAmount = 0.15f;
	SwimPP->SetupAttachment(Owner->GetRootComponent());
	SwimPP->RegisterComponent();

	// Lumière d'appoint des bras sous l'eau, sur un canal d'éclairage à part : elle n'éclaire qu'eux.
	if (ASelvaCharacter* C = GetCharacter(); C && UnderwaterArmLight > 0.f)
	{
		if (UCameraComponent* Camera = C->GetFirstPersonCamera())
		{
			ArmLight = NewObject<UPointLightComponent>(Owner, TEXT("SwimArmLight"));
			ArmLight->SetupAttachment(Camera);
			ArmLight->SetRelativeLocation(FVector(10.f, 0.f, 25.f));
			ArmLight->SetIntensityUnits(ELightUnits::Candelas);
			ArmLight->SetIntensity(0.f);
			ArmLight->SetAttenuationRadius(160.f);
			ArmLight->SetCastShadows(false);
			ArmLight->SetLightColor(FLinearColor(0.85f, 0.97f, 1.f));
			ArmLight->LightingChannels.bChannel0 = false;
			ArmLight->LightingChannels.bChannel2 = true;
			ArmLight->RegisterComponent();
			TArray<UActorComponent*> Comps;
			Owner->GetComponents(UPoseableMeshComponent::StaticClass(), Comps);
			for (UActorComponent* Comp : Comps)
			{
				if (UPoseableMeshComponent* Arms = Cast<UPoseableMeshComponent>(Comp); Arms && Arms->GetFName() == TEXT("FirstPersonArms"))
				{
					Arms->SetLightingChannels(true, false, true);
					// Matériaux des bras (enquête sur les bouts de doigts rouges sous l'eau).
					for (int32 i = 0; i < Arms->GetNumMaterials(); ++i)
					{
						UE_LOG(LogSelva, Log, TEXT("[Nage] bras : matériau %d = %s"), i, *GetPathNameSafe(Arms->GetMaterial(i)));
					}
				}
			}
		}
	}

	// Sons étouffés : filtre passe-bas et volume réduit sur toutes les classes de son.
	UnderwaterMix = NewObject<USoundMix>(this);
	UnderwaterMix->FadeInTime = 0.15f;
	UnderwaterMix->FadeOutTime = 0.35f;
	for (const TCHAR* ClassPath : { TEXT("/Engine/EngineSounds/Master.Master"), TEXT("/Game/Audio/Classes/SC_Master.SC_Master") })
	{
		if (USoundClass* Class = LoadObject<USoundClass>(nullptr, ClassPath, nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			FSoundClassAdjuster Adjuster;
			Adjuster.SoundClassObject = Class;
			Adjuster.VolumeAdjuster = 0.55f;
			Adjuster.PitchAdjuster = 1.f;
			Adjuster.LowPassFilterFrequency = 700.f;
			Adjuster.bApplyToChildren = true;
			UnderwaterMix->SoundClassEffects.Add(Adjuster);
		}
	}
	if (const TArray<TObjectPtr<USoundBase>>* Loop = Sounds.Find(TEXT("SousEau")); Loop && !Loop->IsEmpty())
	{
		UnderwaterLoop = UGameplayStatics::CreateSound2D(this, (*Loop)[0], 0.8f, 1.f, 0.f, nullptr, false, false);
	}
}

void USelvaSwimComponent::SetHeldItemsHidden(bool bHidden)
{
	if (bHeldHidden == bHidden)
	{
		return;
	}
	bHeldHidden = bHidden;
	// Les objets tenus en vue subjective (hache, arme) sont rangés pendant la nage. La visibilité
	// « dans le jeu » est distincte de celle que gère le combat : rien n'est perdu au retour.
	TArray<UActorComponent*> Comps;
	GetOwner()->GetComponents(UPoseableMeshComponent::StaticClass(), Comps);
	for (UActorComponent* Comp : Comps)
	{
		UPoseableMeshComponent* Arms = Cast<UPoseableMeshComponent>(Comp);
		if (!Arms || Arms == SwimBody || Arms->GetFName() != TEXT("FirstPersonArms"))
		{
			continue;
		}
		for (USceneComponent* Child : Arms->GetAttachChildren())
		{
			if (Child)
			{
				Child->SetHiddenInGame(bHidden, true);
			}
		}
	}
}

void USelvaSwimComponent::TickLocalView(float DeltaTime)
{
	ASelvaCharacter* C = GetCharacter();
	const bool bSwimming = IsSwimming();
	ArmBlend = FMath::FInterpConstantTo(ArmBlend, bSwimming ? 1.f : 0.f, DeltaTime, 3.f);
	SetHeldItemsHidden(ArmBlend > 0.3f && !IsHarpoonHeld());

	// Balancement de la vue en surface (la houle), presque rien sous l'eau.
	const float T = GetWorld()->GetTimeSeconds();
	if (bSwimming)
	{
		// En surface les yeux sont à SurfaceEyeAbove au-dessus de l'eau (la tête est un peu plus basse
		// qu'à pied, au-dessus du point de flottaison), avec la houle et une poussée à chaque brassée.
		const USelvaCharacterMovement* SwimMove = GetSwimMovement();
		const float Standing = C->GetFirstPersonCamera() ? C->GetFirstPersonCamera()->GetRelativeLocation().Z - CameraBob.Z : 64.f;
		const float EyeOffset = SwimMove ? FMath::Clamp(SurfaceEyeAbove - (Standing - SwimMove->FloatOffset), -15.f, 5.f) : -5.f;
		const float Surge = FMath::Sin(2.f * UE_PI * (StrokePhase - 0.6f)) * FMath::Min(SpeedAbs, 1.4f);
		const FVector Surface(FMath::Sin(T * 0.9f) * 1.2f + Surge * 1.2f, FMath::Sin(T * 0.7f + 1.f) * 1.5f,
			EyeOffset + FMath::Sin(T * 1.6f) * 1.8f + FMath::Sin(T * 0.83f) * 1.f + Surge * 1.2f);
		const FVector Under(0.f, 0.f, FMath::Sin(T * 0.8f) * 0.8f);
		CameraBob = FMath::VInterpTo(CameraBob, FMath::Lerp(Surface, Under, UnderBlend), DeltaTime, 6.f);
	}
	else
	{
		CameraBob = FMath::VInterpTo(CameraBob, FVector::ZeroVector, DeltaTime, 4.f);
	}

	// Caméra sous la surface : image et son de l'eau.
	const UCameraComponent* Camera = C->GetFirstPersonCamera();
	const USelvaCharacterMovement* Move = GetSwimMovement();
	const float CameraDepth = Camera && Move ? Move->GetDepthOf(Camera->GetComponentLocation()) : -1000.f;
	const bool bUnder = CameraDepth > 0.f && (bSwimming || CameraDepth < 400.f);
	if (bUnder || bSwimming || UnderwaterPP)
	{
		EnsureLocalEffects();
	}
	if (bUnder != bCameraUnder)
	{
		bCameraUnder = bUnder;
		if (UnderwaterMix)
		{
			if (bUnder && !bMixPushed)
			{
				UGameplayStatics::PushSoundMixModifier(this, UnderwaterMix);
				bMixPushed = true;
			}
			else if (!bUnder && bMixPushed)
			{
				UGameplayStatics::PopSoundMixModifier(this, UnderwaterMix);
				bMixPushed = false;
			}
		}
		if (UnderwaterLoop)
		{
			if (bUnder)
			{
				UnderwaterLoop->FadeIn(0.3f, 0.8f);
			}
			else
			{
				UnderwaterLoop->FadeOut(0.4f, 0.f);
			}
		}
	}
	if (UnderwaterPP)
	{
		UnderwaterPP->BlendWeight = FMath::FInterpConstantTo(UnderwaterPP->BlendWeight, bUnder ? 1.f : 0.f, DeltaTime, 8.f);
	}
	if (SwimPP)
	{
		SwimPP->BlendWeight = ArmBlend;
	}
	TickSwimArms();
	if (ArmLight)
	{
		ArmLightAlpha = FMath::FInterpConstantTo(ArmLightAlpha, bUnder && ArmBlend > 0.f ? 1.f : 0.f, DeltaTime, 3.f);
		if (ArmLightAlpha > 0.f && T >= NextSkyLuxTime)
		{
			// Éclairement du soleil et de la lune (lux) sur un sol plat, relu chaque seconde.
			NextSkyLuxTime = T + 1.0;
			SkyLux = 0.f;
			for (TObjectIterator<UDirectionalLightComponent> It; It; ++It)
			{
				if (It->GetWorld() == GetWorld() && It->IsVisible() && It->GetOwner())
				{
					SkyLux += It->Intensity * FMath::Max(0.f, -It->GetDirection().Z);
				}
			}
		}
		// Intensité en candelas pour un éclairement de UnderwaterArmLight × SkyLux à 50 cm.
		ArmLight->SetIntensity(UnderwaterArmLight * SkyLux * 0.25f * ArmLightAlpha);
		ArmLight->SetVisibility(ArmLightAlpha > 0.f);
	}
}

void USelvaSwimComponent::GetStrokeWeights(float* W) const
{
	// Godille sur place mêlée à la brasse selon la vitesse ; surface et plongée en fondu ; sprint au-delà
	// de la vitesse de base.
	const float Move = FMath::Clamp((SpeedRatio - 0.1f) / 0.5f, 0.f, 1.f);
	const float Sprint = FMath::Clamp((SpeedAbs - 1.f) / 0.5f, 0.f, 1.f);
	const float U = FMath::Clamp(UnderBlend, 0.f, 1.f);
	using SelvaSwimArms::EStroke;
	W[(int32)EStroke::IdleSurface] = (1.f - Move) * (1.f - U);
	W[(int32)EStroke::IdleUnder] = (1.f - Move) * U;
	// En surface, même brasse que sous l'eau (geste jugé le meilleur) : les boucles AS_BrasNage_Surface*
	// ne sont plus jouées ; seuls les bras sont descendus sous la surface (SurfaceStrokeDrop).
	W[(int32)EStroke::Surface] = 0.f;
	W[(int32)EStroke::SurfaceSprint] = 0.f;
	W[(int32)EStroke::Under] = Move * (1.f - Sprint);
	W[(int32)EStroke::UnderSprint] = Move * Sprint;
}

float USelvaSwimComponent::GetArmStroke(FVector& OutRight, FVector& OutLeft, FRotator& OutRightRotation, FRotator& OutLeftRotation) const
{
	if (ArmBlend <= 0.f)
	{
		return 0.f;
	}
	// Mêmes cibles que les animations AS_BrasNage_* (SelvaSwimArms) : les bras calculés (fondus
	// d'entrée et de sortie, fusil-harpon) et les bras animés font le même geste.
	float W[SelvaSwimArms::NumStrokes];
	GetStrokeWeights(W);
	const SelvaSwimArms::FTargets T = SelvaSwimArms::EvaluateBlend(W, StrokePhase);
	OutRight = T.HandR;
	OutLeft = T.HandL;
	OutRightRotation = T.RotR;
	OutLeftRotation = T.RotL;
	return FMath::SmoothStep(0.f, 1.f, ArmBlend);
}

void USelvaSwimComponent::GetArmElbows(FVector& OutRight, FVector& OutLeft) const
{
	float W[SelvaSwimArms::NumStrokes];
	GetStrokeWeights(W);
	const SelvaSwimArms::FTargets T = SelvaSwimArms::EvaluateBlend(W, StrokePhase);
	OutRight = T.ElbowR;
	OutLeft = T.ElbowL;
}

void USelvaSwimComponent::EnsureSwimArms()
{
	ASelvaCharacter* C = GetCharacter();
	UPoseableMeshComponent* FP = C ? C->GetFirstPersonArms() : nullptr;
	if (!bArmAnimsLoaded)
	{
		bArmAnimsLoaded = true;
		for (int32 S = 0; S < SelvaSwimArms::NumStrokes; ++S)
		{
			const FString Name = SelvaSwimArms::GetAnimName(static_cast<SelvaSwimArms::EStroke>(S));
			UAnimSequenceBase* Anim = LoadObject<UAnimSequenceBase>(nullptr, *FString::Printf(TEXT("/Game/Animations/Nage/%s.%s"), *Name, *Name),
				nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Anim)
			{
				UE_LOG(LogSelva, Warning, TEXT("[Nage] animation des bras manquante : %s (bras calculés à la place)"), *Name);
				ArmAnims.Reset();
				return;
			}
			ArmAnims.Add(Anim);
		}
	}
	if (SwimArms || !FP || ArmAnims.Num() != SelvaSwimArms::NumStrokes)
	{
		return;
	}
	USkeletalMesh* Asset = Cast<USkeletalMesh>(FP->GetSkinnedAsset());
	if (!Asset)
	{
		return;
	}
	SwimArms = NewObject<USkeletalMeshComponent>(C, TEXT("SwimArmsFP"));
	SwimArms->SetupAttachment(FP->GetAttachParent());
	SwimArms->SetSkeletalMeshAsset(Asset);
	SwimArms->SetOnlyOwnerSee(true);
	SwimArms->SetCastShadow(false);
	SwimArms->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SwimArms->BoundsScale = 4.f; // jamais éliminés quand ils touchent le bord de l'écran
	SwimArms->LightingChannels = FP->LightingChannels;
	SwimArms->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	SwimArms->SetAnimationMode(EAnimationMode::AnimationBlueprint);
	SwimArms->SetAnimInstanceClass(USelvaSwimAnimInstance::StaticClass());
	SwimArms->SetVisibility(false);
	SwimArms->RegisterComponent();
	for (int32 i = 0; i < FP->GetNumMaterials(); ++i)
	{
		SwimArms->SetMaterial(i, FP->GetMaterial(i));
	}
	if (UMaterialInterface* Wet = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/Nage/M_BrasHumide.M_BrasHumide"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		WetArmsMID = UMaterialInstanceDynamic::Create(Wet, this);
	}
	// Ni tête ni jambes dans la vue (masquées, sans toucher à l'échelle des os).
	for (const TCHAR* Bone : { TEXT("neck_01"), TEXT("thigh_l"), TEXT("thigh_r") })
	{
		SwimArms->HideBoneByName(Bone, EPhysBodyOp::PBO_None);
	}
}

void USelvaSwimComponent::TickSwimArms()
{
	ASelvaCharacter* C = GetCharacter();
	UPoseableMeshComponent* FP = C ? C->GetFirstPersonArms() : nullptr;
	const bool bWanted = !bArmsProcedural && FP && IsSwimming() && ArmBlend >= 0.999f && !IsHarpoonHeld();
	if (bWanted && !SwimArms)
	{
		EnsureSwimArms();
	}
	// Seulement si les bras de la vue subjective étaient visibles (sinon une autre vue est active).
	const bool bShow = bWanted && SwimArms && (FP->IsVisible() || bHidFirstPersonArms);
	if (!bShow)
	{
		if (bHidFirstPersonArms && FP)
		{
			FP->SetVisibility(true, false);
		}
		bHidFirstPersonArms = false;
		SetArmsFirstPerson(false);
		if (SwimArms && SwimArms->IsVisible())
		{
			SwimArms->SetVisibility(false);
		}
		return;
	}
	if (!bHidFirstPersonArms)
	{
		FP->SetVisibility(false, false);
		bHidFirstPersonArms = true;
		SwimArms->SetVisibility(true);
	}
	// Même place que les bras de la vue subjective. Sous l'eau, même remontée selon le tangage qu'eux
	// (le corps suit le regard). En surface, le corps reste à plat dans l'eau : les bras gardent l'horizon
	// (ni tangage ni roulis de la caméra, rotation rigide autour de l'œil), sinon regarder vers le bas ou
	// tourner les ferait sortir de l'eau.
	FTransform Frame = C->GetArmsRevealTransform();
	if (const USceneComponent* Camera = SwimArms->GetAttachParent())
	{
		const FQuat CamQuat = Camera->GetComponentQuat();
		const FQuat Level = FRotator(0.f, CamQuat.Rotator().Yaw, 0.f).Quaternion();
		const FQuat LevelInCamera = CamQuat.Inverse() * Level;
		// Placement de surface propre (suivi de l'eau, descente, inclinaison) seulement si les bras ne sont
		// pas placés comme sous l'eau.
		const float Surface = bSurfaceArmsLikeUnder ? 0.f : 1.f - FMath::Clamp(UnderBlend, 0.f, 1.f);
		const float StrokeMove = FMath::Clamp((SpeedRatio - 0.1f) / 0.5f, 0.f, 1.f);
		const FQuat Blended = FQuat::Slerp(Frame.GetRotation(), LevelInCamera, Surface);
		FVector Pivot = FMath::Lerp(Frame.GetTranslation(), FVector::ZeroVector, Surface);
		// La houle et la poussée des brassées font varier les yeux de 7 à 14 cm au-dessus de l'eau : en
		// surface, les bras suivent l'eau et non la caméra (toujours à la même profondeur sous la surface).
		if (const USelvaCharacterMovement* Move = GetSwimMovement())
		{
			const float EyeAbove = -Move->GetDepthOf(Camera->GetComponentLocation());
			// Clés des animations calées pour des yeux à ArmsEyeAbove cm de l'eau : plus haut, les bras descendent d'autant.
			float Down = FMath::Clamp(EyeAbove - ArmsEyeAbove, -12.f, 12.f) * Surface;
			// Brasse (celle du dessous) jouée en surface : tout le geste descend d'un bloc, sans changer de forme.
			Down += SurfaceStrokeDrop * Surface * StrokeMove;
			Pivot += CamQuat.Inverse().RotateVector(FVector(0.f, 0.f, -Down));
		}
		Frame = FTransform(Blended, Pivot);
		// Brasse du dessous jouée en surface : le geste entier (rigide, même forme) est penché vers l'avant
		// autour des épaules (elles ne bougent pas, sinon le torse entre dans l'image) : l'allonge, loin
		// devant, descend plus que la traction, et le bout des doigts ne crève plus l'eau.
		const float Tilt = SurfaceStrokeTilt * Surface * StrokeMove;
		if (!FMath::IsNearlyZero(Tilt))
		{
			const FVector Center(0.f, 0.f, -20.f);
			const FQuat TiltQuat = FRotator(-Tilt, 0.f, 0.f).Quaternion();
			Frame = FTransform(TiltQuat, Center - TiltQuat.RotateVector(Center)) * Frame;
		}
		// Placés comme sous l'eau : en surface on regarde à l'horizon, le geste est remonté d'autant que sous
		// l'eau en regardant un peu vers le bas (même place à l'écran).
		const float Raise = bSurfaceArmsLikeUnder ? SurfaceArmsRaise * (1.f - FMath::Clamp(UnderBlend, 0.f, 1.f)) : 0.f;
		if (!FMath::IsNearlyZero(Raise))
		{
			const FVector Center(0.f, 0.f, -20.f);
			const FQuat RaiseQuat = FRotator(Raise, 0.f, 0.f).Quaternion();
			Frame = Frame * FTransform(RaiseQuat, Center - RaiseQuat.RotateVector(Center));
		}
	}
	SwimArms->SetRelativeTransform(FP->GetRelativeTransform() * Frame);
	// Caméra hors de l'eau : bras dessinés devant le plan d'eau (rendu « première personne »). Sous l'eau,
	// rendu normal (inchangé : lumière d'appoint et post-process de plongée).
	SetArmsFirstPerson(SurfaceArmsFirstPersonScale > 0.f && !bCameraUnder);
	if (bArmsFirstPerson && WetArmsMID)
	{
		// Partie des bras sous la ligne d'eau teintée (bleutée, assombrie) : la ligne suit l'eau, pas la caméra.
		const USelvaCharacterMovement* Move = GetSwimMovement();
		const USceneComponent* Camera = SwimArms->GetAttachParent();
		const float EyeAbove = Move && Camera ? -Move->GetDepthOf(Camera->GetComponentLocation()) : 10.f;
		const float K = bWetLineScaled ? FMath::Clamp(SurfaceArmsFirstPersonScale, 0.01f, 1.f) : 1.f;
		WetArmsMID->SetScalarParameterValue(TEXT("LigneEau"), -EyeAbove * K);
		WetArmsMID->SetScalarParameterValue(TEXT("Fondu"), 2.f * K);
		WetArmsMID->SetScalarParameterValue(TEXT("Force"), FMath::Clamp(SurfaceArmsWetTint, 0.f, 1.f));
	}

	if (USelvaSwimAnimInstance* Instance = Cast<USelvaSwimAnimInstance>(SwimArms->GetAnimInstance()))
	{
		float W[SelvaSwimArms::NumStrokes];
		GetStrokeWeights(W);
		TArray<FSelvaSwimAnimLayer> Layers;
		for (int32 S = 0; S < SelvaSwimArms::NumStrokes; ++S)
		{
			FSelvaSwimAnimLayer& L = Layers.AddDefaulted_GetRef();
			L.Anim = ArmAnims[S];
			L.Weight = W[S];
			// Toutes les boucles sont calées sur la même phase : le mélange ne casse pas le geste.
			L.Time = StrokePhase * ArmAnims[S]->GetPlayLength();
		}
		Instance->SetLayers(Layers);
	}
}

// ---------------------------------------------------------------------------------------------
// Corps vu des autres : pose de nage
// ---------------------------------------------------------------------------------------------

void USelvaSwimComponent::EnsureSwimBody()
{
	if (SwimBody)
	{
		return;
	}
	ASelvaCharacter* C = GetCharacter();
	USkeletalMeshComponent* Mesh = C->GetMesh();
	if (!Mesh || !Mesh->GetSkeletalMeshAsset())
	{
		return;
	}
	SwimBody = NewObject<UPoseableMeshComponent>(C, TEXT("SwimBody"));
	SwimBody->SetupAttachment(C->GetCapsuleComponent());
	SwimBody->SetSkinnedAsset(Mesh->GetSkeletalMeshAsset());
	SwimBody->SetRelativeTransform(Mesh->GetRelativeTransform());
	SwimBody->SetOwnerNoSee(true);
	SwimBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SwimBody->BoundsScale = 2.f;
	SwimBody->SetVisibility(false);
	SwimBody->RegisterComponent();
	for (int32 i = 0; i < Mesh->GetNumMaterials(); ++i)
	{
		SwimBody->SetMaterial(i, Mesh->GetMaterial(i));
	}
}

void USelvaSwimComponent::SetBodyPoseActive(bool bActive)
{
	if (bBodyPoseActive == bActive || (!SwimBody && !SwimAnimBody))
	{
		return;
	}
	bBodyPoseActive = bActive;
	ASelvaCharacter* C = GetCharacter();
	USkeletalMeshComponent* Mesh = C->GetMesh();
	if (bActive)
	{
		bAnimBody = HasSwimAnims() && SwimAnimBody != nullptr;
	}
	USceneComponent* Body = bAnimBody ? static_cast<USceneComponent*>(SwimAnimBody.Get()) : static_cast<USceneComponent*>(SwimBody.Get());
	if (!Body)
	{
		bBodyPoseActive = false;
		return;
	}
	USceneComponent* From = bActive ? static_cast<USceneComponent*>(Mesh) : Body;
	USceneComponent* To = bActive ? Body : static_cast<USceneComponent*>(Mesh);
	// Ce que tient la main (hache, arme, torche) suit le corps qui nage ; rangé sauf le fusil-harpon.
	const bool bHideHeld = bActive && !IsHarpoonHeld();
	TArray<USceneComponent*> Children = From->GetAttachChildren();
	for (USceneComponent* Child : Children)
	{
		if (!Child || Child == SwimBody || Child == SwimAnimBody)
		{
			continue;
		}
		Child->AttachToComponent(To, FAttachmentTransformRules::KeepRelativeTransform, Child->GetAttachSocketName());
		Child->SetHiddenInGame(bHideHeld, true);
	}
	Mesh->SetVisibility(!bActive);
	Body->SetVisibility(bActive);
	if (bAnimBody)
	{
		// Le corps normal, caché, continue de s'animer : sa pose sert au fondu de sortie de l'eau.
		if (bActive)
		{
			SavedMeshTickOption = static_cast<uint8>(Mesh->VisibilityBasedAnimTickOption);
			Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		}
		else
		{
			Mesh->VisibilityBasedAnimTickOption = static_cast<EVisibilityBasedAnimTickOption>(SavedMeshTickOption);
		}
	}
	if (bActive)
	{
		// Départ debout, bras le long du corps : on bascule en pose de nage en douceur.
		BodyPitch = 0.f;
		BodyRoll = 0.f;
		BodyLift = 0.f;
		BodyEnter = 0.f;
		BodyYawRate = 0.f;
		LastBodyYaw = C->GetActorRotation().Yaw;
	}
}

void USelvaSwimComponent::TickBodyPose(float DeltaTime)
{
	if (HasSwimAnims() ? (!bBodyPoseActive || bAnimBody) : (bBodyPoseActive && bAnimBody))
	{
		TickAnimBodyPose(DeltaTime);
		return;
	}
	ASelvaCharacter* C = GetCharacter();
	const bool bSwimming = IsSwimming();
	if (!bSwimming && !bBodyPoseActive)
	{
		return;
	}
	EnsureSwimBody();
	if (!SwimBody)
	{
		return;
	}
	SetBodyPoseActive(bSwimming);
	if (!bSwimming)
	{
		return;
	}
	const USkinnedAsset* Asset = SwimBody->GetSkinnedAsset();
	const FReferenceSkeleton& Ref = Asset->GetRefSkeleton();
	const TArray<FTransform>& RefPose = Ref.GetRefBonePose();
	TArray<FTransform>& Local = SwimBody->BoneSpaceTransforms;
	if (Local.Num() != RefPose.Num() || RefPose.Num() == 0)
	{
		return;
	}
	if (!bBodyBonesCached)
	{
		bBodyBonesCached = true;
		for (const TCHAR* Name : { TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"),
			TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"), TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r"), TEXT("head"), TEXT("neck_01") })
		{
			BodyBones.Add(Ref.FindBoneIndex(Name));
		}
	}

	if (SpineBones.IsEmpty())
	{
		for (const TCHAR* Name : { TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05") })
		{
			if (const int32 Bone = Ref.FindBoneIndex(Name); Bone != INDEX_NONE)
			{
				SpineBones.Add(Bone);
			}
		}
	}
	BodyEnter = FMath::FInterpConstantTo(BodyEnter, 1.f, DeltaTime, 1.6f);
	const float Enter = FMath::SmoothStep(0.f, 1.f, BodyEnter);

	// Bascule du corps (0 = debout). En surface : brasse à ~36°, corps presque droit sur place (godille).
	// Sous l'eau : à plat en nageant, en suivant la pente (tête en bas en plongeant, redressé en remontant).
	const FVector V = C->GetVelocity();
	const float MoveW = FMath::Clamp((SpeedRatio - 0.1f) / 0.5f, 0.f, 1.f);
	const float SurfacePitch = FMath::Lerp(SurfaceTreadPitch, SurfaceSwimPitch, MoveW);
	float UnderPitch = FMath::Lerp(25.f, 80.f, MoveW);
	if (V.Size() > 60.f)
	{
		const float VelPitch = FMath::RadiansToDegrees(FMath::Atan2(V.Z, V.Size2D()));
		UnderPitch = FMath::Lerp(UnderPitch, FMath::Clamp(90.f - VelPitch, 20.f, 125.f), MoveW);
	}
	BodyPitch = FMath::FInterpTo(BodyPitch, FMath::Lerp(SurfacePitch, UnderPitch, UnderBlend) * Enter, DeltaTime, 3.f);

	// Virages : le corps s'incline (roulis) au lieu de tordre les membres.
	const float Yaw = C->GetActorRotation().Yaw;
	const float YawRate = FMath::FindDeltaAngleDegrees(LastBodyYaw, Yaw) / FMath::Max(DeltaTime, 0.001f);
	LastBodyYaw = Yaw;
	BodyYawRate = FMath::FInterpTo(BodyYawRate, YawRate, DeltaTime, 5.f);
	const float WantedRoll = FMath::Clamp(BodyYawRate * 0.16f, -24.f, 24.f) * FMath::Lerp(0.35f, 1.f, MoveW) * FMath::Lerp(0.6f, 1.f, UnderBlend);
	BodyRoll = FMath::FInterpTo(BodyRoll, WantedRoll, DeltaTime, 3.f);

	const FTransform Base = C->GetMesh()->GetRelativeTransform();
	const FQuat Tilt = FRotator(-BodyPitch, 0.f, 0.f).Quaternion();
	const FQuat Roll = FRotator(0.f, 0.f, BodyRoll).Quaternion();
	const FQuat BodyRotation = Roll * Tilt * Base.GetRotation();
	// Cibles « droites » (surface) -> repère du maillage basculé.
	const FQuat UprightToBody = BodyRotation.Inverse() * Base.GetRotation();

	// Membres : à partir de la pose de référence, mains et pieds placés par IK à deux os.
	Local = RefPose;
	auto ComponentSpace = [&Local, &Ref](int32 Bone)
	{
		FTransform Result = Local[Bone];
		for (int32 Parent = Ref.GetParentIndex(Bone); Parent != INDEX_NONE; Parent = Ref.GetParentIndex(Parent))
		{
			Result = Result * Local[Parent];
		}
		return Result;
	};
	auto RotateInComponent = [&](int32 Bone, const FQuat& Q)
	{
		if (Bone == INDEX_NONE)
		{
			return;
		}
		FTransform CS = ComponentSpace(Bone);
		CS.SetRotation(Q * CS.GetRotation());
		Local[Bone] = CS.GetRelativeTransform(ComponentSpace(Ref.GetParentIndex(Bone)));
	};
	// Ondulation légère du tronc (plus marquée en nageant sous l'eau), autour de l'axe des épaules.
	{
		const float Wave = (2.5f + 3.5f * UnderBlend * MoveW) * Enter;
		for (int32 i = 0; i < SpineBones.Num(); ++i)
		{
			const float Angle = Wave * FMath::Sin(2.f * UE_PI * 2.f * StrokePhase - i * 0.9f);
			RotateInComponent(SpineBones[i], FQuat(FVector::XAxisVector, FMath::DegreesToRadians(Angle)));
		}
	}
	auto Solve = [&](int32 Upper, int32 Lower, int32 End, const FVector& Target, const FVector& Hint)
	{
		if (Upper == INDEX_NONE || Lower == INDEX_NONE || End == INDEX_NONE)
		{
			return;
		}
		FTransform UpperCS = ComponentSpace(Upper);
		FTransform LowerCS = ComponentSpace(Lower);
		FTransform EndCS = ComponentSpace(End);
		const FTransform EndToLower = EndCS.GetRelativeTransform(LowerCS);
		AnimationCore::SolveTwoBoneIK(UpperCS, LowerCS, EndCS, Hint, Target, false, 1.0, 1.0);
		EndCS = EndToLower * LowerCS;
		Local[Upper] = UpperCS.GetRelativeTransform(ComponentSpace(Ref.GetParentIndex(Upper)));
		Local[Lower] = LowerCS.GetRelativeTransform(ComponentSpace(Ref.GetParentIndex(Lower)));
		Local[End] = EndCS.GetRelativeTransform(ComponentSpace(Ref.GetParentIndex(End)));
	};
	// Un côté (Side) : X multiplié par Side, et jamais de l'autre côté du corps (pas de bras ni de jambes croisés).
	auto Sided = [](const FVector& Off, float Side, float MinOut) { return FVector(FMath::Max(Off.X, MinOut) * Side, Off.Y, Off.Z); };
	const float Amp = FMath::Clamp(0.8f + 0.25f * SpeedAbs, 0.8f, 1.15f);
	for (int32 SideIdx = 0; SideIdx < 2; ++SideIdx)
	{
		const int32 UA = BodyBones[SideIdx * 3 + 0], LA = BodyBones[SideIdx * 3 + 1], HA = BodyBones[SideIdx * 3 + 2];
		const int32 TL = BodyBones[6 + SideIdx * 3 + 0], CL = BodyBones[6 + SideIdx * 3 + 1], FL = BodyBones[6 + SideIdx * 3 + 2];
		const float Phase = StrokePhase - (SideIdx == 1 ? 0.025f : 0.f);
		const float A = Phase * 2.f * UE_PI;
		if (UA != INDEX_NONE)
		{
			const FVector Shoulder = ComponentSpace(UA).GetLocation();
			const float Side = FMath::Sign(Shoulder.X) != 0.f ? FMath::Sign(Shoulder.X) : (SideIdx == 0 ? 1.f : -1.f);
			// Sur place : godille, mains sous la surface, corps droit.
			const FVector Scull = UprightToBody.RotateVector(Sided(FVector(26.f + FMath::Cos(A) * 10.f, 22.f + FMath::Sin(A) * 8.f, -26.f), Side, 10.f));
			const FVector Surface = UprightToBody.RotateVector(Sided(CyclicCurve(SurfaceArmUpright(), Phase) * Amp, Side, -10.f));
			const FVector Under = Sided(CyclicCurve(UnderArmBody(), Phase) * Amp, Side, -10.f);
			const FVector Hang = UprightToBody.RotateVector(Sided(FVector(18.f, 4.f, -56.f), Side, 10.f));
			const FVector Off = FMath::Lerp(Hang, FMath::Lerp(Scull, FMath::Lerp(Surface, Under, UnderBlend), MoveW), Enter);
			// Coude vers l'extérieur et un peu en arrière.
			Solve(UA, LA, HA, Shoulder + Off, Shoulder + FVector(Side * 50.f, -15.f, -10.f));
		}
		if (TL != INDEX_NONE)
		{
			const FVector Hip = ComponentSpace(TL).GetLocation();
			const float Side = FMath::Sign(Hip.X) != 0.f ? FMath::Sign(Hip.X) : (SideIdx == 0 ? 1.f : -1.f);
			// Sur place : pédalage alterné ; surface : ciseaux de brasse ; sous l'eau : battements alternés.
			const float Pedal = A + (SideIdx == 0 ? 0.f : UE_PI);
			const FVector Tread = UprightToBody.RotateVector(Sided(FVector(14.f, 6.f + FMath::Sin(Pedal) * 16.f, -80.f + FMath::Cos(Pedal) * 8.f), Side, 8.f));
			const FVector Frog = UprightToBody.RotateVector(Sided(CyclicCurve(SurfaceLegUpright(), Phase + 0.45f), Side, 6.f));
			const float Flutter = 2.f * A + (SideIdx == 0 ? 0.f : UE_PI);
			const FVector Kick = Sided(FVector(10.f, -4.f + FMath::Sin(Flutter) * 15.f * Amp, -88.f + FMath::Abs(FMath::Cos(Flutter)) * 4.f), Side, 8.f);
			const FVector Hang = UprightToBody.RotateVector(Sided(FVector(10.f, 0.f, -90.f), Side, 8.f));
			const FVector Off = FMath::Lerp(Hang, FMath::Lerp(Tread, FMath::Lerp(Frog, Kick, UnderBlend), MoveW), Enter);
			// Genoux devant (vers l'extérieur pour les ciseaux).
			Solve(TL, CL, FL, Hip + Off, Hip + FVector(Side * FMath::Lerp(32.f, 18.f, UnderBlend), 30.f, -45.f));
		}
	}
	// La tête se relève pour regarder devant (le corps est basculé).
	const int32 Head = BodyBones[12];
	if (Head != INDEX_NONE)
	{
		const float Lift = FMath::Clamp(BodyPitch - 12.f, 0.f, 60.f) * FMath::Lerp(0.85f, 0.4f, UnderBlend);
		RotateInComponent(Head, FQuat(FVector::XAxisVector, FMath::DegreesToRadians(-Lift)));
	}
	SwimBody->RefreshBoneTransforms();

	// Placement : bascule autour du point de flottaison, puis, en surface, hauteur réglée pour que la tête
	// (et le haut des épaules) sorte de l'eau ; sous l'eau, le corps reste centré sur la capsule.
	const USelvaCharacterMovement* Move = GetSwimMovement();
	const float FloatOffset = Move ? Move->FloatOffset : 46.f;
	const float FloatDepth = Move ? FMath::Clamp(Move->GetFloatDepth(), -100.f, 1000.f) : 0.f;
	const FVector Pivot(0.f, 0.f, FloatOffset);
	const FVector Placed = Pivot + (Roll * Tilt).RotateVector(Base.GetLocation() - Pivot);
	const FVector HeadInMesh = Head != INDEX_NONE ? ComponentSpace(Head).GetLocation() : FVector(0.f, 0.f, 160.f);
	const float HeadZ = Placed.Z + BodyRotation.RotateVector(HeadInMesh).Z;
	const float SurfaceZ = FloatOffset + FloatDepth;
	const float WantedLift = FMath::Clamp(SurfaceZ + SurfaceHeadAbove - HeadZ, -30.f, 80.f) * (1.f - UnderBlend) * Enter
		// En remontant à plat, le corps se redresse d'abord : sinon tout le dos sortait de l'eau.
		* FMath::Clamp((75.f - BodyPitch) / 30.f, 0.f, 1.f);
	BodyLift = FMath::FInterpTo(BodyLift, WantedLift, DeltaTime, 4.f);
	BodyHeadAbove = HeadZ + BodyLift - SurfaceZ;
	SwimBody->SetRelativeLocationAndRotation(Placed + FVector(0.f, 0.f, BodyLift), BodyRotation);
}

// ---------------------------------------------------------------------------------------------
// Corps vu des autres : animations du pack « Free Animation Library »
// ---------------------------------------------------------------------------------------------

namespace
{
	const TCHAR* SwimAnimFolder = TEXT("/Game/FreeAnimationLibrary/Animations");
	/** Fondu d'entrée (pose de marche -> nage) et de sortie (nage -> corps normal), s. */
	constexpr float SwimEnterSeconds = 0.6f;
	constexpr float SwimLeaveSeconds = 0.45f;
	/** Partie utile de l'animation de hisse (s) et vitesse de lecture. */
	constexpr float ClimbAnimEnd = 1.5f;
	constexpr float ClimbAnimRate = 1.25f;
	/** Dans LedgeClimb_ClimbUp, à l'instant 0 : mains sur le bord à 22 cm devant et 143 cm au-dessus de l'origine ;
	 *  à la fin, os racine à (0, 51, 151) (repère du maillage : avant = +Y). */
	const FVector ClimbHandsAtStart(0.f, 22.f, 143.f);
	const FVector ClimbRootAtEnd(0.f, 51.f, 151.f);
}

bool USelvaSwimComponent::HasSwimAnims() const
{
	const_cast<USelvaSwimComponent*>(this)->LoadSwimAnims();
	return !bAnimsDisabled && AnimSwimFwd && AnimSwimIdle;
}

void USelvaSwimComponent::LoadSwimAnims()
{
	if (bAnimsLoaded)
	{
		return;
	}
	bAnimsLoaded = true;
	auto Load = [](const TCHAR* Path) -> UAnimSequenceBase*
	{
		const FString Full = FString::Printf(TEXT("%s/%s"), SwimAnimFolder, Path);
		return LoadObject<UAnimSequenceBase>(nullptr, *Full, nullptr, LOAD_NoWarn | LOAD_Quiet);
	};
	AnimSwimIdle = Load(TEXT("Swim/anim_SwimIdle.anim_SwimIdle"));
	AnimSwimFwd = Load(TEXT("Swim/anim_Swim_Surface_Fwd.anim_Swim_Surface_Fwd"));
	AnimSwimLeft = Load(TEXT("Swim/anim_Swim_Surface_Left.anim_Swim_Surface_Left"));
	AnimSwimRight = Load(TEXT("Swim/anim_Swim_Surface_Right.anim_Swim_Surface_Right"));
	AnimClimbUp = Load(TEXT("LedgeClimb/anim_LedgeClimb_ClimbUp.anim_LedgeClimb_ClimbUp"));
	UE_LOG(LogSelva, Log, TEXT("[Nage] animations du pack : sur place %d, avant %d, gauche %d, droite %d, hisse %d"),
		AnimSwimIdle ? 1 : 0, AnimSwimFwd ? 1 : 0, AnimSwimLeft ? 1 : 0, AnimSwimRight ? 1 : 0, AnimClimbUp ? 1 : 0);
}

void USelvaSwimComponent::EnsureSwimAnimBody()
{
	if (SwimAnimBody)
	{
		return;
	}
	ASelvaCharacter* C = GetCharacter();
	USkeletalMeshComponent* Mesh = C ? C->GetMesh() : nullptr;
	if (!Mesh || !Mesh->GetSkeletalMeshAsset())
	{
		return;
	}
	SwimAnimBody = NewObject<USkeletalMeshComponent>(C, TEXT("SwimAnimBody"));
	SwimAnimBody->SetupAttachment(C->GetCapsuleComponent());
	SwimAnimBody->SetSkeletalMeshAsset(Mesh->GetSkeletalMeshAsset());
	SwimAnimBody->SetRelativeTransform(Mesh->GetRelativeTransform());
	SwimAnimBody->SetOwnerNoSee(true);
	SwimAnimBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SwimAnimBody->BoundsScale = 2.f;
	// Toujours évalué quand il est actif : la hauteur de la tête sert au placement (et aux tests sans écran).
	SwimAnimBody->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	SwimAnimBody->SetAnimationMode(EAnimationMode::AnimationBlueprint);
	SwimAnimBody->SetAnimInstanceClass(USelvaSwimAnimInstance::StaticClass());
	SwimAnimBody->SetVisibility(false);
	SwimAnimBody->RegisterComponent();
	for (int32 i = 0; i < Mesh->GetNumMaterials(); ++i)
	{
		SwimAnimBody->SetMaterial(i, Mesh->GetMaterial(i));
	}
}

void USelvaSwimComponent::StartClimbAnim()
{
	ASelvaCharacter* C = GetCharacter();
	const USelvaCharacterMovement* Move = GetSwimMovement();
	FVector Dir = C->GetVelocity().GetSafeNormal2D();
	if (Move && Move->IsHoisting() && !Move->GetHoistDir().IsNearlyZero())
	{
		Dir = Move->GetHoistDir().GetSafeNormal2D();
	}
	if (Dir.IsNearlyZero())
	{
		Dir = C->GetActorForwardVector().GetSafeNormal2D();
	}
	float Radius = 34.f, HalfHeight = 96.f;
	C->GetCapsuleComponent()->GetScaledCapsuleSize(Radius, HalfHeight);
	const FVector Center = C->GetActorLocation();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaSwimClimbAnim), false, C);
	// Même canal que la capsule : l'eau ne bloque pas, le bord si.
	const ECollisionChannel Channel = C->GetCapsuleComponent()->GetCollisionObjectType();
	const FCollisionResponseParams Response(C->GetCapsuleComponent()->GetCollisionResponseToChannels());
	UWorld* World = GetWorld();
	// Dessus du bord : connu du mouvement ici (joueur local, serveur) ; sinon cherché devant la capsule.
	float TopZ = Center.Z - HalfHeight + 70.f;
	FHitResult Hit;
	if (Move && Move->IsHoisting())
	{
		TopZ = Move->GetHoistTopZ();
	}
	else
	{
		const FVector Probe = Center + Dir * (Radius + 25.f);
		if (World->LineTraceSingleByChannel(Hit, Probe + FVector(0.f, 0.f, 150.f), Probe - FVector(0.f, 0.f, 250.f), Channel, Params, Response))
		{
			TopZ = Hit.ImpactPoint.Z;
		}
	}
	// Arête du bord : la face du mur, un peu sous le dessus.
	FVector Edge = Center + Dir * (Radius + 5.f);
	const FVector EdgeStart(Center.X, Center.Y, TopZ - 12.f);
	if (World->LineTraceSingleByChannel(Hit, EdgeStart, EdgeStart + Dir * (Radius + 80.f), Channel, Params, Response))
	{
		Edge = Hit.ImpactPoint;
	}
	UE_LOG(LogSelva, Verbose, TEXT("[Nage] hisse animée : dessus du bord %.0f, arête %s (capsule %s)"), TopZ, *Edge.ToCompactString(), *Center.ToCompactString());
	ClimbRotation = FRotator(0.f, Dir.Rotation().Yaw - 90.f, 0.f);
	ClimbAnchor = FVector(Edge.X, Edge.Y, TopZ) - ClimbRotation.RotateVector(ClimbHandsAtStart);
	ClimbTime = 0.f;
	++ClimbAnimCount;
}

void USelvaSwimComponent::TickAnimBodyPose(float DeltaTime)
{
	ASelvaCharacter* C = GetCharacter();
	USkeletalMeshComponent* Mesh = C->GetMesh();
	const USelvaCharacterMovement* Move = GetSwimMovement();
	const bool bSwimming = IsSwimming();
	if (!HasSwimAnims())
	{
		SetBodyPoseActive(false);
		return;
	}

	// Hisse sur un bord : pendant l'élan (ici) ou sortie de l'eau vers le haut (pions des autres joueurs).
	const bool bLeftUpward = bWasSwimmingForClimb && !bSwimming && C->GetVelocity().Z > 150.f;
	if (AnimClimbUp && ClimbTime < 0.f && bBodyPoseActive && ((Move && Move->IsHoisting()) || bLeftUpward))
	{
		StartClimbAnim();
	}
	bWasSwimmingForClimb = bSwimming;
	if (ClimbTime >= 0.f && bSwimming && ClimbTime > 0.3f)
	{
		ClimbTime = -1.f; // retombé dans l'eau
	}
	const bool bClimbing = ClimbTime >= 0.f && ClimbTime < ClimbAnimEnd;
	const bool bWanted = bSwimming || bClimbing;
	if (!bWanted && !bBodyPoseActive)
	{
		return;
	}
	EnsureSwimAnimBody();
	if (!SwimAnimBody)
	{
		return;
	}
	USelvaSwimAnimInstance* Anim = Cast<USelvaSwimAnimInstance>(SwimAnimBody->GetAnimInstance());
	if (!Anim)
	{
		return;
	}
	if (bWanted && !bBodyPoseActive)
	{
		SetBodyPoseActive(true);
		// Fondu depuis la pose de marche du moment.
		Anim->SetOverPose(Mesh->GetBoneSpaceTransforms(), 1.f);
		BodyPitch = BodyRoll = BodyLift = BodyEnter = BodyYawRate = TurnBlend = 0.f;
		LastBodyYaw = C->GetActorRotation().Yaw;
		LeaveBlend = -1.f;
		ClimbTime = -1.f;
	}
	if (bWanted)
	{
		LeaveBlend = -1.f;
	}
	else
	{
		LeaveBlend = FMath::Max(LeaveBlend, 0.f) + DeltaTime / SwimLeaveSeconds;
		if (LeaveBlend >= 1.f)
		{
			Anim->SetOverWeight(0.f);
			Anim->SetLayers({});
			LeaveBlend = -1.f;
			ClimbTime = -1.f;
			SetBodyPoseActive(false);
			return;
		}
	}
	BodyEnter = FMath::Min(BodyEnter + DeltaTime / SwimEnterSeconds, 1.f);
	const float Enter = FMath::SmoothStep(0.f, 1.f, BodyEnter);
	const float Leave = LeaveBlend >= 0.f ? FMath::SmoothStep(0.f, 1.f, LeaveBlend) : 0.f;

	// --- Couches : sur place / brasse (avant, virages), hisse -----------------------------------
	const float MoveW = FMath::Clamp((SpeedRatio - 0.08f) / 0.45f, 0.f, 1.f);
	const float Yaw = C->GetActorRotation().Yaw;
	const float YawRate = FMath::FindDeltaAngleDegrees(LastBodyYaw, Yaw) / FMath::Max(DeltaTime, 0.001f);
	LastBodyYaw = Yaw;
	BodyYawRate = FMath::FInterpTo(BodyYawRate, YawRate, DeltaTime, 5.f);
	TurnBlend = FMath::FInterpTo(TurnBlend, FMath::Clamp(BodyYawRate / 70.f, -1.f, 1.f), DeltaTime, 4.f);
	const float Turn = FMath::Abs(TurnBlend);

	const float IdleRate = FMath::Lerp(1.f, 0.8f, UnderBlend);
	IdleAnimTime = FMath::Fmod(IdleAnimTime + DeltaTime * IdleRate, AnimSwimIdle->GetPlayLength());
	// La brasse suit StrokePhase (le rythme des bras en vue subjective et des sons) : la phase 0,22 de
	// StrokePhase (bras tendus) tombe sur l'extension des bras de l'animation (~0,1 de sa durée).
	const float SwimPhase = FMath::Fmod(StrokePhase - 0.12f + 1.f, 1.f);
	auto Layer = [](UAnimSequenceBase* A, float Time, float Weight, bool bStrip = false)
	{
		FSelvaSwimAnimLayer L;
		L.Anim = A;
		L.Time = Time;
		L.Weight = Weight;
		L.bStripRoot = bStrip;
		return L;
	};
	TArray<FSelvaSwimAnimLayer> Layers;
	float ClimbW = 0.f;
	if (ClimbTime >= 0.f)
	{
		ClimbTime += DeltaTime * ClimbAnimRate;
		ClimbW = FMath::SmoothStep(0.f, 0.25f, ClimbTime);
	}
	const float SwimW = (1.f - ClimbW);
	Layers.Add(Layer(AnimSwimIdle, IdleAnimTime, SwimW * (1.f - MoveW)));
	const float FwdLen = AnimSwimFwd->GetPlayLength();
	Layers.Add(Layer(AnimSwimFwd, SwimPhase * FwdLen, SwimW * MoveW * (AnimSwimLeft && AnimSwimRight ? 1.f - Turn : 1.f)));
	if (AnimSwimLeft && AnimSwimRight)
	{
		Layers.Add(Layer(AnimSwimLeft, SwimPhase * AnimSwimLeft->GetPlayLength(), SwimW * MoveW * FMath::Max(0.f, -TurnBlend)));
		Layers.Add(Layer(AnimSwimRight, SwimPhase * AnimSwimRight->GetPlayLength(), SwimW * MoveW * FMath::Max(0.f, TurnBlend)));
	}
	if (ClimbW > 0.f && AnimClimbUp)
	{
		Layers.Add(Layer(AnimClimbUp, FMath::Min(ClimbTime, ClimbAnimEnd), ClimbW));
	}
	Anim->SetLayers(Layers);
	if (LeaveBlend >= 0.f)
	{
		// Sortie : vers la pose du corps normal (qui continue de s'animer, caché).
		Anim->SetOverPose(Mesh->GetBoneSpaceTransforms(), Leave);
	}
	else
	{
		Anim->SetOverWeight(1.f - Enter);
	}

	// --- Bascule et roulis ------------------------------------------------------------------------
	// L'animation de brasse a déjà le corps penché (jambes à plat, buste à ~45°) : en surface rien à ajouter.
	// Sous l'eau, le corps suit la pente de la nage (l'axe pieds-tête de la brasse est à 25° au-dessus de l'horizon).
	const FVector V = C->GetVelocity();
	float UnderPitch = 0.f;
	if (V.Size() > 60.f)
	{
		const float VelPitch = FMath::RadiansToDegrees(FMath::Atan2(V.Z, V.Size2D()));
		UnderPitch = FMath::Clamp(25.f - VelPitch, -35.f, 100.f) * MoveW;
	}
	const bool bSwimPose = bSwimming && ClimbW < 0.5f;
	const float WantedPitch = bSwimPose ? UnderPitch * UnderBlend * Enter : 0.f;
	BodyPitch = FMath::FInterpTo(BodyPitch, WantedPitch, DeltaTime, 3.f);
	const float WantedRoll = bSwimPose ? FMath::Clamp(BodyYawRate * 0.08f, -12.f, 12.f) * MoveW * FMath::Lerp(0.5f, 1.f, UnderBlend) : 0.f;
	BodyRoll = FMath::FInterpTo(BodyRoll, WantedRoll, DeltaTime, 3.f);

	const FTransform Base = Mesh->GetRelativeTransform();
	const FQuat Tilt = FRotator(-BodyPitch, 0.f, 0.f).Quaternion();
	const FQuat Roll = FRotator(0.f, 0.f, BodyRoll).Quaternion();
	const FQuat BodyRotation = Roll * Tilt * Base.GetRotation();

	// --- Placement --------------------------------------------------------------------------------
	// Bascule autour du point de flottaison ; en surface, la tête (os « head ») à SurfaceHeadAbove au-dessus de l'eau.
	const float FloatOffset = Move ? Move->FloatOffset : 46.f;
	const float FloatDepth = Move ? FMath::Clamp(Move->GetFloatDepth(), -100.f, 1000.f) : 0.f;
	const FVector Pivot(0.f, 0.f, FloatOffset);
	const FVector Placed = Pivot + (Roll * Tilt).RotateVector(Base.GetLocation() - Pivot);
	const FVector HeadInMesh = SwimAnimBody->GetSocketTransform(TEXT("head"), RTS_Component).GetLocation();
	const float HeadZ = Placed.Z + BodyRotation.RotateVector(HeadInMesh).Z;
	const float SurfaceZ = FloatOffset + FloatDepth;
	const float WantedLift = bSwimming ? FMath::Clamp(SurfaceZ + SurfaceHeadAbove - HeadZ, -30.f, 80.f) * (1.f - UnderBlend) * Enter
		* FMath::Clamp((75.f - BodyPitch) / 30.f, 0.f, 1.f) : 0.f;
	BodyLift = FMath::FInterpTo(BodyLift, WantedLift, DeltaTime, 4.f);
	BodyHeadAbove = HeadZ + BodyLift - SurfaceZ;

	FVector Location = Placed + FVector(0.f, 0.f, BodyLift);
	FQuat Rotation = BodyRotation;
	USceneComponent* Capsule = C->GetCapsuleComponent();
	if (ClimbW > 0.f)
	{
		// Hisse : l'animation est posée contre le bord (mains sur l'arête), puis rejoint la capsule à la fin.
		const FTransform CapsuleToWorld = Capsule->GetComponentTransform();
		const FQuat ClimbQuat = ClimbRotation.Quaternion();
		const FVector AnchorLocal = CapsuleToWorld.InverseTransformPosition(ClimbAnchor);
		const FQuat ClimbRotLocal = CapsuleToWorld.GetRotation().Inverse() * ClimbQuat;
		// À la fin, l'os racine de l'animation (monté sur le bord) tombe sous les pieds de la capsule.
		const FVector FeetLocal = Base.GetLocation() - ClimbRotLocal.RotateVector(ClimbRootAtEnd);
		const float Join = FMath::SmoothStep(0.65f, 1.f, ClimbTime / ClimbAnimEnd);
		const FVector ClimbLocal = FMath::Lerp(AnchorLocal, FeetLocal, Join);
		Location = FMath::Lerp(Location, ClimbLocal, ClimbW);
		Rotation = FQuat::Slerp(Rotation, ClimbRotLocal, ClimbW);	}
	if (Leave > 0.f)
	{
		Location = FMath::Lerp(Location, Base.GetLocation(), Leave);
		Rotation = FQuat::Slerp(Rotation, Base.GetRotation(), Leave);
	}
	SwimAnimBody->SetRelativeLocationAndRotation(Location, Rotation);
}

// ---------------------------------------------------------------------------------------------
// Démo filmée (captures vidéo) : le bassin d'essai est à l'origine de L_TestNage
// ---------------------------------------------------------------------------------------------

void USelvaSwimComponent::StartDemo(const FString& Variant)
{
	DemoSteps.Reset();
	DemoIndex = INDEX_NONE;
	DemoStepTime = -1.f;
	SetTestInput(FVector::ZeroVector, 0.f);
	if (Variant == TEXT("stop"))
	{
		return;
	}
	auto Step = [this](const TCHAR* Label, float Duration) -> FSelvaSwimDemoStep&
	{
		FSelvaSwimDemoStep& S = DemoSteps.AddDefaulted_GetRef();
		S.Label = Label;
		S.Duration = Duration;
		return S;
	};
	auto Steer = [](FSelvaSwimDemoStep& S, float X, float Y) { S.bSteer = true; S.Target = FVector2D(X, Y); };
	if (Variant == TEXT("ext"))
	{
		// Vu de l'extérieur : nage en surface devant le rebord bas, plongée, retour.
		// Entrée à pied par la plage (-X) : fondu de la marche à la nage.
		{ auto& S = Step(TEXT("départ sur la terrasse"), 1.5f); S.Command = TEXT("tp -1150 -330 430"); S.bSnapYaw = true; S.SnapYaw = 0.f; }
		{ auto& S = Step(TEXT("entre dans l'eau à pied"), 9.f); Steer(S, -300.f, -330.f); S.bMove = true; S.Until = 2; }
		{ auto& S = Step(TEXT("nage en surface"), 5.5f); Steer(S, 550.f, -330.f); S.bMove = true; S.Until = 1; }
		{ auto& S = Step(TEXT("virage"), 1.5f); Steer(S, 250.f, 300.f); S.bMove = true; }
		{ auto& S = Step(TEXT("plongée"), 1.6f); Steer(S, 250.f, 300.f); S.Pitch = -50.f; S.bMove = true; S.Up = -0.6f; }
		{ auto& S = Step(TEXT("sous l'eau"), 3.f); Steer(S, 0.f, 350.f); S.Pitch = -5.f; S.bMove = true; }
		{ auto& S = Step(TEXT("retour sous l'eau"), 2.f); Steer(S, -250.f, -250.f); S.Pitch = 0.f; S.bMove = true; }
		{ auto& S = Step(TEXT("remontée"), 2.f); Steer(S, -250.f, -350.f); S.Pitch = 40.f; S.bMove = true; S.Up = 1.f; }
		{ auto& S = Step(TEXT("surface"), 3.f); Steer(S, -550.f, -150.f); S.bMove = true; }
		{ auto& S = Step(TEXT("sur place"), 2.f); }
		// Sortie par la berge haute (+X, 80 cm), vue de côté depuis la caméra : animation de hisse.
		{ auto& S = Step(TEXT("vers la berge, hisse"), 14.f); Steer(S, 1150.f, -350.f); S.bMove = true; S.Until = 3; }
		{ auto& S = Step(TEXT("sur la berge"), 2.5f); }
	}
	else
	{
		// Vue subjective : marche, entrée par la plage, surface, sprint, plongée, remontée, hisse sur la berge.
		{ auto& S = Step(TEXT("départ"), 2.f); S.Command = TEXT("tp -2500 0 120"); S.bSnapYaw = true; S.SnapYaw = 0.f; S.Pitch = -6.f; }
		{ auto& S = Step(TEXT("marche vers le bassin"), 9.f); Steer(S, -500.f, 0.f); S.Pitch = -10.f; S.bMove = true; S.Until = 2; }
		{ auto& S = Step(TEXT("nage en surface"), 6.f); Steer(S, 600.f, -420.f); S.Pitch = -2.f; S.bMove = true; S.Until = 1; }
		{ auto& S = Step(TEXT("nage en surface (virage)"), 4.f); Steer(S, 650.f, 350.f); S.Pitch = 0.f; S.bMove = true; S.Until = 1; }
		{ auto& S = Step(TEXT("flotte"), 2.5f); Steer(S, -350.f, 350.f); S.Pitch = 0.f; }
		{ auto& S = Step(TEXT("sprint à la nage"), 4.f); Steer(S, -350.f, 350.f); S.bMove = true; S.bSprint = true; S.Until = 1; }
		{ auto& S = Step(TEXT("demi-tour"), 1.8f); Steer(S, 700.f, -300.f); S.bMove = true; }
		{ auto& S = Step(TEXT("plongée"), 1.6f); Steer(S, 700.f, -300.f); S.Pitch = -50.f; S.bMove = true; S.Up = -0.6f; S.Command = TEXT("nage air 14"); }
		{ auto& S = Step(TEXT("sous l'eau"), 4.5f); Steer(S, 700.f, -450.f); S.Pitch = -8.f; S.bMove = true; S.Until = 1; }
		{ auto& S = Step(TEXT("sous l'eau (virage)"), 2.5f); Steer(S, 300.f, 100.f); S.Pitch = -5.f; S.bMove = true; }
		{ auto& S = Step(TEXT("remontée"), 2.2f); Steer(S, 700.f, 200.f); S.Pitch = 40.f; S.bMove = true; S.Up = 1.f; }
		{ auto& S = Step(TEXT("reprend son souffle"), 1.8f); Steer(S, 1300.f, 150.f); S.Pitch = -5.f; }
		{ auto& S = Step(TEXT("vers la berge, hisse"), 8.f); Steer(S, 1300.f, 150.f); S.Pitch = -10.f; S.bMove = true; S.Until = 3; }
		{ auto& S = Step(TEXT("sur la berge"), 0.8f); Steer(S, 1400.f, 150.f); S.Pitch = -5.f; S.bMove = true; }
		{ auto& S = Step(TEXT("écran mouillé"), 2.5f); S.Pitch = -5.f; }
		{ auto& S = Step(TEXT("regarde le bassin"), 3.5f); Steer(S, 0.f, -100.f); S.Pitch = -20.f; }
	}
	DemoIndex = 0;
	// La question « Voix volées » (premier lancement) couvrirait l'image : réponse « non » pour la capture.
	if (APlayerController* PC = Cast<APlayerController>(GetCharacter()->GetController()))
	{
		PC->ConsoleCommand(TEXT("Selva.Voice.Consent 0"));
	}
	UE_LOG(LogSelva, Log, TEXT("[Nage] démo %s : %d étapes"), *Variant, DemoSteps.Num());
}

void USelvaSwimComponent::TickDemo(float DeltaTime)
{
	if (!DemoSteps.IsValidIndex(DemoIndex))
	{
		return;
	}
	ASelvaCharacter* C = GetCharacter();
	APlayerController* PC = C ? Cast<APlayerController>(C->GetController()) : nullptr;
	if (!PC)
	{
		return;
	}
	USelvaSurvivalComponent* Survival = C->FindComponentByClass<USelvaSurvivalComponent>();
	const FSelvaSwimDemoStep& S = DemoSteps[DemoIndex];
	FRotator R = PC->GetControlRotation();
	R.Pitch = FRotator::NormalizeAxis(R.Pitch);
	if (DemoStepTime < 0.f)
	{
		DemoStepTime = 0.f;
		UE_LOG(LogSelva, Log, TEXT("[Nage] démo %.2f s : %s"), GetWorld()->GetTimeSeconds(), *S.Label);
		if (!S.Command.IsEmpty())
		{
			PC->ConsoleCommand(TEXT("Selva ") + S.Command);
		}
		if (S.bSnapYaw)
		{
			R.Yaw = S.SnapYaw;
			R.Pitch = S.Pitch;
		}
	}
	DemoStepTime += DeltaTime;
	const FVector Loc = C->GetActorLocation();
	const FVector2D Here(Loc.X, Loc.Y);
	if (S.bSteer && FVector2D::Distance(Here, S.Target) > 30.f)
	{
		const float Want = FMath::RadiansToDegrees(FMath::Atan2(S.Target.Y - Here.Y, S.Target.X - Here.X));
		const float Delta = FMath::FindDeltaAngleDegrees(R.Yaw, Want);
		const float MaxTurn = 95.f * DeltaTime;
		R.Yaw += FMath::Clamp(Delta * FMath::Min(1.f, 3.f * DeltaTime), -MaxTurn, MaxTurn);
	}
	R.Pitch = FMath::FInterpTo(R.Pitch, S.Pitch, DeltaTime, 2.5f);
	R.Roll = 0.f;
	PC->SetControlRotation(R);

	FVector Input = FVector::ZeroVector;
	if (S.bMove)
	{
		Input = IsSwimming() ? GetSwimForward(R) : FRotator(0.f, R.Yaw, 0.f).Vector();
	}
	Input.Z += S.Up;
	SetTestInput(Input, Input.IsNearlyZero() ? 0.f : 0.3f);
	if (Survival)
	{
		Survival->RequestSprint(S.bSprint);
	}

	bool bDone = DemoStepTime >= S.Duration;
	if (S.Until == 1 && FVector2D::Distance(Here, S.Target) < 90.f)
	{
		bDone = true;
	}
	else if (S.Until == 2 && IsSwimming())
	{
		bDone = true;
	}
	else if (S.Until == 3 && !IsSwimming() && C->GetCharacterMovement() && C->GetCharacterMovement()->IsMovingOnGround())
	{
		bDone = true;
	}
	if (bDone)
	{
		++DemoIndex;
		DemoStepTime = -1.f;
		if (!DemoSteps.IsValidIndex(DemoIndex))
		{
			SetTestInput(FVector::ZeroVector, 0.f);
			if (Survival)
			{
				Survival->RequestSprint(false);
			}
			UE_LOG(LogSelva, Log, TEXT("[Nage] démo finie %.2f s"), GetWorld()->GetTimeSeconds());
		}
	}
}

void USelvaSwimComponent::TickFollow(float DeltaTime)
{
	ASelvaCharacter* C = GetCharacter();
	APlayerController* PC = C ? Cast<APlayerController>(C->GetController()) : nullptr;
	if (!PC)
	{
		return;
	}
	const ASelvaCharacter* Best = nullptr;
	float BestDist = TNumericLimits<float>::Max();
	for (TActorIterator<ASelvaCharacter> It(GetWorld()); It; ++It)
	{
		const float D = FVector::Dist(It->GetActorLocation(), C->GetActorLocation());
		if (*It != C && D < BestDist)
		{
			Best = *It;
			BestDist = D;
		}
	}
	if (!Best)
	{
		return;
	}
	const FVector Eye = C->GetPawnViewLocation();
	const FRotator Want = (Best->GetActorLocation() - FVector(0.f, 0.f, 25.f) - Eye).Rotation();
	FRotator R = PC->GetControlRotation();
	R.Pitch = FRotator::NormalizeAxis(R.Pitch);
	R = FMath::RInterpTo(R, Want, DeltaTime, 3.f);
	R.Roll = 0.f;
	PC->SetControlRotation(R);
}

// ---------------------------------------------------------------------------------------------
// Commandes de test du joueur local
// ---------------------------------------------------------------------------------------------

bool USelvaSwimComponent::LocalDebugCommand(const TArray<FString>& Parts)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	if (Parts.Num() < 2 || Parts[0] != TEXT("nage"))
	{
		return false;
	}
	ASelvaCharacter* C = GetCharacter();
	const FString& Verb = Parts[1];
	if (Verb == TEXT("avance") || Verb == TEXT("input"))
	{
		// nage avance <secondes> [haut] : nage vers l'avant de la vue (haut : +1 monte, -1 plonge).
		const float Seconds = Parts.Num() > 2 ? FCString::Atof(*Parts[2]) : 2.f;
		const float Up = Parts.Num() > 3 ? FCString::Atof(*Parts[3]) : 0.f;
		const FRotator Control = C->GetControlRotation();
		SetTestInput(FRotator(0.f, Control.Yaw, 0.f).Vector() + FVector(0.f, 0.f, Up), Seconds);
		return true;
	}
	if (Verb == TEXT("monte") || Verb == TEXT("plonge"))
	{
		SetTestInput(FVector(0.f, 0.f, Verb == TEXT("monte") ? 1.f : -1.f), Parts.Num() > 2 ? FCString::Atof(*Parts[2]) : 1.f);
		return true;
	}
	if (Verb == TEXT("vue"))
	{
		// nage vue <tangage> [lacet] : oriente la vue (captures).
		if (AController* Controller = C->GetController())
		{
			FRotator R = Controller->GetControlRotation();
			R.Pitch = Parts.Num() > 2 ? FCString::Atof(*Parts[2]) : 0.f;
			if (Parts.Num() > 3)
			{
				R.Yaw = FCString::Atof(*Parts[3]);
			}
			Controller->SetControlRotation(R);
		}
		return true;
	}
	if (Verb == TEXT("demo"))
	{
		// nage demo [fps|ext|stop] : parcours filmé, piloté tout seul (captures vidéo).
		StartDemo(Parts.Num() > 2 ? Parts[2] : TEXT("fps"));
		return true;
	}
	if (Verb == TEXT("camext") && Parts.Num() > 4)
	{
		// nage camext x y z : caméra fixe à cet endroit, qui suit son propre corps.
		APlayerController* PC = Cast<APlayerController>(C->GetController());
		if (PC)
		{
			const FVector At(FCString::Atof(*Parts[2]), FCString::Atof(*Parts[3]), FCString::Atof(*Parts[4]));
			ACameraActor* Cam = GetWorld()->SpawnActor<ACameraActor>(At, (C->GetActorLocation() - At).Rotation());
			if (Cam)
			{
				Cam->GetCameraComponent()->SetFieldOfView(Parts.Num() > 5 ? FCString::Atof(*Parts[5]) : 55.f);
				Cam->GetCameraComponent()->bConstrainAspectRatio = false;
				ExternalCamera = Cam;
				PC->SetViewTarget(Cam);
				PC->bAutoManageActiveCameraTarget = false;
			}
		}
		return true;
	}
	if (Verb == TEXT("suivre"))
	{
		// nage suivre [off] : la vue suit l'autre joueur le plus proche (vue de l'extérieur).
		bFollowOther = !(Parts.Num() > 2 && Parts[2] == TEXT("off"));
		return true;
	}
	if (Verb == TEXT("brasdrop") && Parts.Num() > 2)
	{
		// nage brasdrop <cm> : descente de la brasse jouée en surface (réglage).
		SurfaceStrokeDrop = FCString::Atof(*Parts[2]);
		UE_LOG(LogSelva, Log, TEXT("[Nage] brasse en surface descendue de %.1f cm"), SurfaceStrokeDrop);
		return true;
	}
	if (Verb == TEXT("bras1p") && Parts.Num() > 2)
	{
		// nage bras1p <échelle> [plan proche cm] : rendu « première personne » des bras en surface (0 : coupé).
		SetArmsFirstPerson(false);
		SurfaceArmsFirstPersonScale = FCString::Atof(*Parts[2]);
		if (Parts.Num() > 3)
		{
			SurfaceArmsNearClip = FCString::Atof(*Parts[3]);
		}
		return true;
	}
	if (Verb == TEXT("brascadre") && Parts.Num() > 2)
	{
		// nage brascadre sous|surface : bras de surface placés comme sous l'eau, ou suivant l'eau (ancien réglage).
		bSurfaceArmsLikeUnder = Parts[2] != TEXT("surface");
		return true;
	}
	if (Verb == TEXT("brashumide") && Parts.Num() > 2)
	{
		// nage brashumide <0..1> : teinte humide des bras sous la ligne d'eau.
		SurfaceArmsWetTint = FCString::Atof(*Parts[2]);
		if (Parts.Num() > 3)
		{
			bWetLineScaled = Parts[3] != TEXT("0");
		}
		if (Parts.Num() > 6 && WetArmsMID)
		{
			// Teinte r g b (réglage, essais).
			WetArmsMID->SetVectorParameterValue(TEXT("Teinte"), FLinearColor(FCString::Atof(*Parts[4]), FCString::Atof(*Parts[5]), FCString::Atof(*Parts[6])));
		}
		UE_LOG(LogSelva, Log, TEXT("[Nage] teinte humide des bras %.2f (ligne %s, matériau %s)"), SurfaceArmsWetTint,
			bWetLineScaled ? TEXT("rapprochée") : TEXT("réelle"), WetArmsMID ? TEXT("chargé") : TEXT("absent"));
		SetArmsFirstPerson(false);
		return true;
	}
	if (Verb == TEXT("brastilt") && Parts.Num() > 2)
	{
		// nage brastilt <degrés> : inclinaison vers l'avant de la brasse jouée en surface (réglage).
		SurfaceStrokeTilt = FCString::Atof(*Parts[2]);
		UE_LOG(LogSelva, Log, TEXT("[Nage] brasse en surface penchée de %.1f°"), SurfaceStrokeTilt);
		return true;
	}
	if (Verb == TEXT("bras") && Parts.Num() > 2)
	{
		// nage bras anim|proc : bras de la vue subjective animés (AS_BrasNage_*) ou pose calculée.
		bArmsProcedural = Parts[2] == TEXT("proc");
		UE_LOG(LogSelva, Log, TEXT("[Nage] bras de la vue subjective : %s"), bArmsProcedural ? TEXT("pose calculée") : TEXT("animations"));
		return true;
	}
	if (Verb == TEXT("anim"))
	{
		// nage anim 0|1 : pose procédurale (0) ou animations du pack (1), sur tous les personnages de cette machine.
		const bool bOff = Parts.Num() > 2 && Parts[2] == TEXT("0");
		for (TActorIterator<ASelvaCharacter> It(GetWorld()); It; ++It)
		{
			if (USelvaSwimComponent* Other = USelvaSwimComponent::Get(*It))
			{
				Other->SetBodyPoseActive(false);
				Other->bAnimsDisabled = bOff;
			}
		}
		UE_LOG(LogSelva, Log, TEXT("[Nage] corps vu des autres : %s"), bOff ? TEXT("pose procédurale") : TEXT("animations du pack"));
		return true;
	}
	if (Verb == TEXT("local"))
	{
		const USelvaCharacterMovement* Move = GetSwimMovement();
		const USelvaBreathComponent* Breath = C->FindComponentByClass<USelvaBreathComponent>();
		UE_LOG(LogSelva, Log, TEXT("[Nage] local %s : nage %d, tête %.0f cm sous l'eau, poitrine %.0f, caméra sous l'eau %d, bras %.2f, air %.1f/%.0f, z %.0f"),
			*C->GetName(), IsSwimming() ? 1 : 0, HeadDepth, Move ? Move->GetFloatDepth() : -1.f, bCameraUnder ? 1 : 0, ArmBlend,
			Breath ? Breath->GetAir() : -1.f, Breath ? Breath->GetMaxAir() : -1.f, C->GetActorLocation().Z);
		// Ce que ce joueur voit des autres (réseau) : pose de nage des pions des autres joueurs.
		for (TActorIterator<ASelvaCharacter> It(GetWorld()); It; ++It)
		{
			if (*It == C)
			{
				continue;
			}
			const USelvaSwimComponent* Other = USelvaSwimComponent::Get(*It);
			UE_LOG(LogSelva, Log, TEXT("[Nage] local %s voit %s : nage %d, pose de nage %d, z %.0f"), *C->GetName(), *It->GetName(),
				Other && Other->IsSwimming() ? 1 : 0, Other && Other->IsSwimPoseActive() ? 1 : 0, It->GetActorLocation().Z);
		}
		return true;
	}
	return false;
#endif
}
