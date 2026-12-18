// Selva - GPS tenu dans la main gauche. Voir SelvaGpsComponent.h.

#include "SelvaGpsComponent.h"

#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/CanvasRenderTarget2D.h"
#include "Engine/StaticMesh.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "SelvaCharacter.h"
#include "SelvaCombatComponent.h"
#include "SelvaCraftingComponent.h"
#include "SelvaHUD.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaLog.h"
#include "SelvaShapes.h"
#include "SelvaSurvivalComponent.h"

namespace
{
	// Boîtier provisoire (cm) : repère de l'appareil, X = vers l'œil du porteur, Z = haut, Y = gauche vu de face.
	const FVector GpsBodySize(2.6f, 8.4f, 14.f);
	const FVector2D GpsScreenSize(7.f, 8.75f); // même rapport que la cible de rendu (480 × 600)
	const float GpsScreenZ = 1.9f;             // centre de l'écran, un peu au-dessus du milieu
	const FLinearColor GpsBodyColor(0.16f, 0.17f, 0.10f);
	const FLinearColor GpsRubberColor(0.03f, 0.03f, 0.03f);
	const FLinearColor GpsAccentColor(0.75f, 0.55f, 0.08f);
	constexpr float GpsMinZoom = 0.12f;
	constexpr float GpsMaxZoom = 3.f;

	UStaticMeshComponent* GpsPart(USceneComponent* Root, const TCHAR* Shape, const FVector& Location, const FRotator& Rotation,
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
		SelvaShapes::ApplyColor(Part, Color, 0.6f);
		return Part;
	}

	void GpsDestroyTree(USceneComponent*& Root)
	{
		if (!Root)
		{
			return;
		}
		TArray<USceneComponent*> Children;
		Root->GetChildrenComponents(true, Children);
		for (USceneComponent* Child : Children)
		{
			Child->DestroyComponent();
		}
		Root->DestroyComponent();
		Root = nullptr;
	}
}

USelvaGpsComponent::USelvaGpsComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork; // après le personnage (bras et balancement)
	SetIsReplicatedByDefault(true);
}

void USelvaGpsComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	// Le porteur l'applique lui-même tout de suite ; le serveur le corrige par Client_SetRaised.
	DOREPLIFETIME_CONDITION(USelvaGpsComponent, bRaised, COND_SkipOwner);
}

void USelvaGpsComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner()->HasAuthority())
	{
		if (const ASelvaCharacter* Character = Cast<ASelvaCharacter>(GetOwner()))
		{
			if (USelvaInventoryComponent* Inventory = Character->GetInventory())
			{
				Inventory->OnItemUsed.AddDynamic(this, &USelvaGpsComponent::HandleItemUsed);
			}
		}
	}
}

void USelvaGpsComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	DestroyVisual();
	Super::EndPlay(EndPlayReason);
}

bool USelvaGpsComponent::IsLocalOwner() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	return Pawn && Pawn->IsLocallyControlled();
}

bool USelvaGpsComponent::HasGps() const
{
	const ASelvaCharacter* Character = Cast<ASelvaCharacter>(GetOwner());
	const USelvaInventoryComponent* Inventory = Character ? Character->GetInventory() : nullptr;
	return Inventory && Inventory->CountOf(SelvaItems::Ids::Gps) > 0;
}

bool USelvaGpsComponent::CanRaise(FString& OutWhy) const
{
	const ASelvaCharacter* Character = Cast<ASelvaCharacter>(GetOwner());
	if (!Character)
	{
		return false;
	}
	if (!HasGps())
	{
		OutWhy = TEXT("Tu n'as pas de GPS");
		return false;
	}
	if (Character->GetSurvival() && Character->GetSurvival()->IsDead())
	{
		return false;
	}
	if (Character->GetCrafting() && Character->GetCrafting()->IsTorchLit())
	{
		OutWhy = TEXT("La torche occupe ta main gauche");
		return false;
	}
	return true;
}

void USelvaGpsComponent::ShowMessage(const FString& Text) const
{
	if (Text.IsEmpty())
	{
		return;
	}
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (ASelvaHUD* HUD = Pawn && Pawn->GetController<APlayerController>() ? Cast<ASelvaHUD>(Pawn->GetController<APlayerController>()->GetHUD()) : nullptr)
	{
		HUD->PushNotice(Text, FLinearColor(0.9f, 0.64f, 0.24f), 2.5f);
	}
}

void USelvaGpsComponent::Client_Message_Implementation(const FString& Text)
{
	ShowMessage(Text);
}

void USelvaGpsComponent::Client_SetRaised_Implementation(bool bNow)
{
	bRaised = bNow;
}

void USelvaGpsComponent::SetRaised(bool bWant)
{
	if (bWant == bRaised)
	{
		return;
	}
	if (bWant)
	{
		// Vérifié aussi chez le porteur : pas de geste pour rien quand le serveur refusera.
		FString Why;
		if (!CanRaise(Why))
		{
			ShowMessage(Why);
			return;
		}
	}
	if (GetOwner()->HasAuthority())
	{
		ApplyRaised(bWant);
	}
	else
	{
		bRaised = bWant;
		Server_SetRaised(bWant);
	}
}

void USelvaGpsComponent::Server_SetRaised_Implementation(bool bWant)
{
	ApplyRaised(bWant);
}

void USelvaGpsComponent::ApplyRaised(bool bWant)
{
	// Serveur.
	FString Why;
	if (bWant && !CanRaise(Why))
	{
		bWant = false;
		if (!IsLocalOwner())
		{
			Client_Message(Why);
		}
		else
		{
			ShowMessage(Why);
		}
	}
	if (bWant)
	{
		// La main gauche ne tient qu'une chose : le briquet s'éteint.
		if (const ASelvaCharacter* Character = Cast<ASelvaCharacter>(GetOwner()))
		{
			if (USelvaCombatComponent* Combat = Character->GetCombat(); Combat && Combat->IsLighterOn())
			{
				Combat->SetLighterOn(false);
			}
		}
	}
	bRaised = bWant;
	GetOwner()->ForceNetUpdate();
	if (!IsLocalOwner())
	{
		Client_SetRaised(bRaised); // le porteur suit le serveur (refus compris)
	}
	UE_LOG(LogSelva, Verbose, TEXT("[GPS] %s %s"), *GetOwner()->GetName(), bRaised ? TEXT("levé") : TEXT("baissé"));
}

void USelvaGpsComponent::HandleItemUsed(const USelvaItemDefinition* Item, AActor* User)
{
	// « Utiliser » le GPS dans le sac : le lever (ou le baisser).
	if (Item && User == GetOwner() && Item->ItemId == SelvaItems::Ids::Gps)
	{
		ApplyRaised(!bRaised);
	}
}

void USelvaGpsComponent::ZoomStep(int32 Direction)
{
	SetScreenZoom(ScreenZoom * (Direction > 0 ? 1.3f : 1.f / 1.3f));
}

void USelvaGpsComponent::SetScreenZoom(float Zoom)
{
	ScreenZoom = FMath::Clamp(Zoom, GpsMinZoom, GpsMaxZoom);
	ScreenAccum = 1.f; // redessiner tout de suite
}

bool USelvaGpsComponent::GetWantedDeviceInCamera(FTransform& OutDevice, float& OutAlpha) const
{
	OutAlpha = FMath::SmoothStep(0.f, 1.f, RaiseAlpha);
	if (RaiseAlpha <= 0.01f)
	{
		return false;
	}
	const FVector Location = FMath::Lerp(LoweredLocation, HeldLocation, OutAlpha);
	// L'écran regarde l'œil (origine de la caméra), le haut vers le haut, puis le biais réglé.
	const FVector ToEye = (-Location).GetSafeNormal();
	const FQuat Facing = FRotationMatrix::MakeFromXZ(ToEye.IsNearlyZero() ? FVector(-1.f, 0.f, 0.f) : ToEye, FVector::UpVector).ToQuat();
	OutDevice = FTransform(Facing * HeldRotation.Quaternion(), Location);
	return true;
}

FTransform USelvaGpsComponent::GetDeviceInHand(const FTransform& PalmFrame) const
{
	return FTransform(GripRotation.Quaternion(), GripOffset) * PalmFrame;
}

UTexture* USelvaGpsComponent::GetScreenTexture() const
{
	return FirstRoot && bShowScreenImage && RaiseAlpha > 0.05f ? ScreenTarget.Get() : nullptr;
}

bool USelvaGpsComponent::GetScreenCorners(FVector OutCorners[4]) const
{
	if (!FirstRoot)
	{
		return false;
	}
	const FTransform T = FirstRoot->GetComponentTransform();
	const float X = FrontX + ScreenDepth;
	const float HW = ScreenSize.X * 0.5f * DeviceScale, HH = ScreenSize.Y * 0.5f * DeviceScale;
	const float CY = ScreenCenter.X * DeviceScale, CZ = ScreenCenter.Y * DeviceScale;
	// Vu de face, la gauche du porteur est +Y de l'appareil.
	OutCorners[0] = T.TransformPosition(FVector(X, CY + HW, CZ + HH));
	OutCorners[1] = T.TransformPosition(FVector(X, CY - HW, CZ + HH));
	OutCorners[2] = T.TransformPosition(FVector(X, CY - HW, CZ - HH));
	OutCorners[3] = T.TransformPosition(FVector(X, CY + HW, CZ - HH));
	return true;
}

void USelvaGpsComponent::DrawScreen(UCanvas* Canvas, int32 Width, int32 Height)
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const APlayerController* PC = Pawn ? Pawn->GetController<APlayerController>() : nullptr;
	if (ASelvaHUD* HUD = PC ? Cast<ASelvaHUD>(PC->GetHUD()) : nullptr)
	{
		HUD->DrawGpsScreen(Canvas, static_cast<float>(Width), static_cast<float>(Height), ScreenZoom);
	}
}

void USelvaGpsComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AActor* Owner = GetOwner();

	// Serveur : la main gauche reprise (briquet allumé, torche), GPS perdu, mort -> baissé.
	if (Owner->HasAuthority() && bRaised)
	{
		const ASelvaCharacter* Character = Cast<ASelvaCharacter>(Owner);
		const USelvaCombatComponent* Combat = Character ? Character->GetCombat() : nullptr;
		FString Why;
		if (!CanRaise(Why) || (Combat && Combat->IsLighterOn()))
		{
			ApplyRaised(false);
		}
	}

	if (Owner->GetNetMode() != NM_DedicatedServer)
	{
		UpdateVisual(DeltaTime);
	}
}

void USelvaGpsComponent::UpdateVisual(float DeltaTime)
{
	const bool bLocal = IsLocalOwner();
	RaiseAlpha = FMath::FInterpConstantTo(RaiseAlpha, bRaised ? 1.f : 0.f, DeltaTime, 1.f / FMath::Max(RaiseTime, 0.01f));
	const ASelvaCharacter* Character = Cast<ASelvaCharacter>(GetOwner());
	FTransform Palm;
	const bool bPalm = Character && Character->GetLeftPalmFrame(Palm) && UsesHand();

	// Les autres joueurs : l'appareil dans la main gauche du corps.
	const bool bWantBody = !bLocal && bRaised;
	if (bWantBody && !BodyRoot)
	{
		BuildBody();
	}
	else if (!bWantBody && BodyRoot)
	{
		USceneComponent* Root = BodyRoot;
		GpsDestroyTree(Root);
		BodyRoot = nullptr;
	}


	if (!bLocal)
	{
		return;
	}
	const bool bWantFirst = RaiseAlpha > 0.f;
	if (FirstRoot && (!bWantFirst || bInHand != bPalm))
	{
		USceneComponent* Root = FirstRoot;
		GpsDestroyTree(Root);
		FirstRoot = nullptr;
		DeviceMesh = nullptr;
	}
	if (bWantFirst && !FirstRoot)
	{
		BuildFirstPerson();
	}
	if (!FirstRoot)
	{
		return;
	}

	if (bInHand)
	{
		// Dans la main : l'appareil suit l'os de la main gauche ; c'est la main qui est placée
		// (ASelvaCharacter::UpdateFirstPersonArms) pour que l'écran regarde l'œil.
		FirstRoot->SetRelativeTransform(GetDeviceInHand(Palm));
	}
	else
	{
		// Sans bras animés : l'appareil flotte devant la caméra, avec le geste et le balancement.
		FTransform Device;
		float A = 0.f;
		GetWantedDeviceInCamera(Device, A);
		if (Character)
		{
			Device.SetLocation(Character->RevealArmsPoint(Device.GetLocation() + Character->GetArmsSway() * FVector(1.f, -1.f, 1.f)));
			Device.SetRotation(Character->GetArmsRevealRotation().Quaternion() * Device.GetRotation());
		}
		FirstRoot->SetRelativeTransform(Device);
	}

	// Écran : quelques images par seconde suffisent.
	if (ScreenTarget && RaiseAlpha > 0.05f)
	{
		ScreenAccum += DeltaTime * FMath::Max(ScreenRate, 1.f);
		if (ScreenAccum >= 1.f)
		{
			ScreenAccum = FMath::Fmod(ScreenAccum, 1.f);
			ScreenTarget->UpdateResource();
		}
	}
}

float USelvaGpsComponent::AddDeviceParts(USceneComponent* Root, bool bFirstPerson)
{
	static const TCHAR* TripoPath = TEXT("/Game/Props/Tripo/Gps/SM_GpsTripo.SM_GpsTripo");
	if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, TripoPath))
	{
		// Le maillage sort de Tripo penché : MeshRotation le redresse (écran vers +X, antenne vers +Z),
		// MeshPivot (repère du maillage) vient au centre de l'appareil, MeshLength (antenne comprise) donne l'échelle.
		const float Scale = DeviceHeight / FMath::Max(MeshLength, 0.01f);
		const FVector Size = MeshSize * Scale;
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(Root->GetOwner());
		Part->SetupAttachment(Root);
		Part->SetStaticMesh(Mesh);
		Part->SetRelativeLocationAndRotation(-MeshRotation.RotateVector(MeshPivot) * Scale, MeshRotation);
		Part->SetRelativeScale3D(FVector(Scale));
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCastShadow(!bFirstPerson);
		Part->SetOnlyOwnerSee(bFirstPerson);
		Part->SetOwnerNoSee(!bFirstPerson);
		Part->BoundsScale = bFirstPerson ? 4.f : 1.f;
		Part->RegisterComponent();
		if (bFirstPerson)
		{
			DeviceMesh = Part;
			DeviceScale = Scale;
		}
		UE_LOG(LogSelva, Log, TEXT("[GPS] modèle Tripo : %.1f × %.1f × %.1f cm (épaisseur, largeur, hauteur), échelle %.3f"), Size.X, Size.Y, Size.Z, Scale);
		return Size.X * 0.5f;
	}

	// Repli : boîtier en formes de base (le modèle manque) ; l'écran est alors mesuré en cm.
	if (bFirstPerson)
	{
		DeviceScale = 1.f;
	}
	GpsPart(Root, SelvaShapes::CubePath, FVector::ZeroVector, FRotator::ZeroRotator, GpsBodySize, GpsBodyColor, bFirstPerson);
	GpsPart(Root, SelvaShapes::CubePath, FVector(GpsBodySize.X * 0.5f, 0.f, GpsScreenZ), FRotator::ZeroRotator,
		FVector(0.1f, GpsScreenSize.X + 0.4f, GpsScreenSize.Y + 0.4f), FLinearColor(0.01f, 0.012f, 0.01f), bFirstPerson);
	GpsPart(Root, SelvaShapes::CylinderPath, FVector(-0.2f, 2.9f, GpsBodySize.Z * 0.5f + 2.f), FRotator::ZeroRotator,
		FVector(1.2f, 1.2f, 4.5f), GpsRubberColor, bFirstPerson);
	return GpsBodySize.X * 0.5f;
}

void USelvaGpsComponent::BuildFirstPerson()
{
	AActor* Owner = GetOwner();
	ASelvaCharacter* Character = Cast<ASelvaCharacter>(Owner);
	FTransform Palm;
	bInHand = Character && Character->GetFirstPersonArms() && Character->GetLeftPalmFrame(Palm) && UsesHand();
	FirstRoot = NewObject<USceneComponent>(Owner);
	if (bInHand)
	{
		FirstRoot->SetupAttachment(Character->GetFirstPersonArms(), TEXT("hand_l"));
		FirstRoot->SetRelativeTransform(GetDeviceInHand(Palm));
	}
	else
	{
		USceneComponent* Parent = Character && Character->GetFirstPersonCamera() ? static_cast<USceneComponent*>(Character->GetFirstPersonCamera()) : Owner->GetRootComponent();
		FirstRoot->SetupAttachment(Parent);
		FirstRoot->SetRelativeLocation(LoweredLocation);
	}
	FirstRoot->RegisterComponent();
	FrontX = AddDeviceParts(FirstRoot, true);

	if (!ScreenTarget)
	{
		ScreenTarget = Cast<UCanvasRenderTarget2D>(UCanvasRenderTarget2D::CreateCanvasRenderTarget2D(this, UCanvasRenderTarget2D::StaticClass(),
			FMath::Max(ScreenResolution.X, 64), FMath::Max(ScreenResolution.Y, 64)));
		if (ScreenTarget)
		{
			ScreenTarget->ClearColor = FLinearColor(0.01f, 0.012f, 0.01f, 1.f);
			ScreenTarget->OnCanvasRenderTargetUpdate.AddDynamic(this, &USelvaGpsComponent::DrawScreen);
		}
	}
	ScreenAccum = 1.f; // première image tout de suite
}

void USelvaGpsComponent::BuildBody()
{
	ACharacter* Owner = Cast<ACharacter>(GetOwner());
	FTransform Palm;
	USkeletalMeshComponent* Body = Owner ? Owner->GetMesh() : nullptr;
	const USkinnedAsset* BodyAsset = Body ? Body->GetSkinnedAsset() : nullptr;
	BodyRoot = NewObject<USceneComponent>(GetOwner());
	if (BodyAsset && Body->DoesSocketExist(TEXT("hand_l")) && ASelvaCharacter::ComputeLeftPalmFrame(BodyAsset->GetRefSkeleton(), Palm))
	{
		// Dans la main gauche du corps (le bras reste le long du corps : pas encore d'animation de lecture).
		BodyRoot->SetupAttachment(Body, TEXT("hand_l"));
		BodyRoot->SetRelativeTransform(GetDeviceInHand(Palm));
	}
	else
	{
		// Corps sans squelette : devant la poitrine, côté gauche, l'écran tourné vers le visage.
		BodyRoot->SetupAttachment(GetOwner()->GetRootComponent());
		BodyRoot->SetRelativeLocationAndRotation(FVector(34.f, -20.f, 36.f), FRotator(55.f, 180.f, 0.f));
	}
	BodyRoot->RegisterComponent();
	AddDeviceParts(BodyRoot, false);
	UE_LOG(LogSelva, Log, TEXT("[GPS] vu par un autre joueur : %s"), BodyRoot->GetAttachSocketName() == TEXT("hand_l") ? TEXT("dans la main gauche") : TEXT("devant la poitrine"));
}

void USelvaGpsComponent::DestroyVisual()
{
	USceneComponent* Root = FirstRoot;
	GpsDestroyTree(Root);
	FirstRoot = nullptr;
	DeviceMesh = nullptr;
	Root = BodyRoot;
	GpsDestroyTree(Root);
	BodyRoot = nullptr;
}

// ---------------------------------------------------------------------------------------
// Réglages en jeu
// ---------------------------------------------------------------------------------------

bool USelvaGpsComponent::DebugSet(const TArray<FString>& Args)
{
	if (Args.Num() < 2)
	{
		return false;
	}
	const FString& Name = Args[0];
	auto F = [&Args](int32 i) { return Args.IsValidIndex(i) ? FCString::Atof(*Args[i]) : 0.f; };
	const FVector V(F(1), F(2), F(3));
	const FRotator R(F(1), F(2), F(3));
	bool bRebuild = false;
	if (Name == TEXT("held")) { HeldLocation = V; }
	else if (Name == TEXT("heldrot")) { HeldRotation = R; }
	else if (Name == TEXT("lowered")) { LoweredLocation = V; }
	else if (Name == TEXT("grip")) { GripOffset = V; }
	else if (Name == TEXT("griprot")) { GripRotation = R; }
	else if (Name == TEXT("curl")) { GripFingerCurl = R; }
	else if (Name == TEXT("curltip")) { GripFingerCurlTip = R; }
	else if (Name == TEXT("curlend")) { GripFingerCurlEnd = R; }
	else if (Name == TEXT("finger") && Args.Num() >= 8)
	{
		// « finger <0-3> p y r  p y r » : ajout sur la 1re phalange, puis sur les suivantes.
		const int32 Finger = FMath::Clamp(FCString::Atoi(*Args[1]), 0, 3);
		GripFingerBase[Finger] = FRotator(F(2), F(3), F(4));
		GripFingerTip[Finger] = FRotator(F(5), F(6), F(7));
	}
	else if (Name == TEXT("thumb")) { GripThumbCurl = R; }
	else if (Name == TEXT("thumbtip")) { GripThumbCurlTip = R; }
	else if (Name == TEXT("height")) { DeviceHeight = FMath::Max(F(1), 1.f); bRebuild = true; }
	else if (Name == TEXT("meshrot")) { MeshRotation = R; bRebuild = true; }
	else if (Name == TEXT("screen")) { ScreenCenter = FVector2D(F(1), F(2)); if (Args.Num() >= 5) { ScreenSize = FVector2D(F(3), F(4)); } }
	else if (Name == TEXT("depth")) { ScreenDepth = F(1); }
	else if (Name == TEXT("image")) { bShowScreenImage = F(1) != 0.f; }
	else if (Name == TEXT("bright")) { ScreenBrightness = F(1); }
	else if (Name == TEXT("float")) { bDebugFloat = F(1) != 0.f; }
	else if (Name == TEXT("hide")) { if (DeviceMesh) { DeviceMesh->SetVisibility(F(1) == 0.f); } }
	else { return false; }
	if (bRebuild)
	{
		DestroyVisual(); // reconstruit à la prochaine image
	}
	return true;
}

void USelvaGpsComponent::DebugLog() const
{
	UE_LOG(LogSelva, Log, TEXT("[GPS] réglages : held %s heldrot %s grip %s griprot %s curl %s curltip %s thumb %s height %.1f meshrot %s screen (%.2f %.2f %.2f %.2f) depth %.2f front %.2f main %d"),
		*HeldLocation.ToString(), *HeldRotation.ToString(), *GripOffset.ToString(), *GripRotation.ToString(), *GripFingerCurl.ToString(),
		*GripFingerCurlTip.ToString(), *GripThumbCurl.ToString(), DeviceHeight, *MeshRotation.ToString(), ScreenCenter.X, ScreenCenter.Y, ScreenSize.X, ScreenSize.Y,
		ScreenDepth, FrontX, bInHand);
	for (int32 i = 0; i < 4; ++i)
	{
		UE_LOG(LogSelva, Log, TEXT("[GPS] doigt %d : base %s, bout %s"), i, *GripFingerBase[i].ToString(), *GripFingerTip[i].ToString());
	}
}
