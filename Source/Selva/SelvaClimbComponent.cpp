// Selva - escalade au piolet et échelles de corde (voir l'en-tête).

#include "SelvaClimbComponent.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "Net/UnrealNetwork.h"
#include "Selva.h"
#include "SelvaLog.h"
#include "SelvaCharacter.h"
#include "SelvaCombatComponent.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaSurvivalComponent.h"

USelvaClimbComponent::USelvaClimbComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	SetIsReplicatedByDefault(true);
}

USelvaClimbComponent* USelvaClimbComponent::Get(const AActor* Actor)
{
	return Actor ? Actor->FindComponentByClass<USelvaClimbComponent>() : nullptr;
}

void USelvaClimbComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(USelvaClimbComponent, bClimbing);
	DOREPLIFETIME(USelvaClimbComponent, Surface);
	DOREPLIFETIME(USelvaClimbComponent, WallNormal);
	DOREPLIFETIME(USelvaClimbComponent, bSlipping);
}

// ---------------------------------------------------------------------------------------------
// Recherches dans le décor
// ---------------------------------------------------------------------------------------------

namespace
{
	const TCHAR* RegripText = TEXT("Un instant : tu viens de lâcher");
	ACharacter* OwnerCharacter(const UActorComponent* Component)
	{
		return Cast<ACharacter>(Component->GetOwner());
	}

	float Radius(const ACharacter* C) { return C->GetCapsuleComponent()->GetScaledCapsuleRadius(); }
	float HalfHeight(const ACharacter* C) { return C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(); }

	/** Direction horizontale du regard. */
	FVector FacingDir(const ACharacter* C)
	{
		const FRotator Rot = C->GetController() ? C->GetControlRotation() : C->GetActorRotation();
		return FRotator(0.f, Rot.Yaw, 0.f).Vector();
	}

	/** Une paroi : pas un sol ni un plafond franc. */
	bool IsWallNormal(const FVector& Normal)
	{
		return FMath::Abs(Normal.Z) < 0.7f;
	}
}

bool USelvaClimbComponent::FindWall(const FVector& Point, const FVector& Normal, float Distance, FHitResult& OutHit) const
{
	const ACharacter* C = OwnerCharacter(this);
	if (!C)
	{
		return false;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaClimbWall), false, C);
	Params.bReturnPhysicalMaterial = true;
	const FVector Start = Point + Normal * 20.f;
	const FVector End = Point - Normal * Distance;
	if (!GetWorld()->LineTraceSingleByChannel(OutHit, Start, End, ECC_Visibility, Params))
	{
		return false;
	}
	return SelvaCache::GetSurface(OutHit) != ESelvaClimbSurface::None && IsWallNormal(OutHit.ImpactNormal);
}

bool USelvaClimbComponent::FindFloorBelow(const FVector& Point, float Distance) const
{
	const ACharacter* C = OwnerCharacter(this);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaClimbFloor), false, C);
	FHitResult Hit;
	const float Half = HalfHeight(C);
	const FCollisionShape Shape = FCollisionShape::MakeSphere(Radius(C) * 0.8f);
	const FVector Start = Point - FVector(0.f, 0.f, Half - Radius(C));
	if (!GetWorld()->SweepSingleByChannel(Hit, Start, Start - FVector(0.f, 0.f, Distance), FQuat::Identity, ECC_Pawn, Shape, Params))
	{
		return false;
	}
	// Un échelon d'échelle ou la paroi elle-même ne sont pas un palier.
	return Hit.ImpactNormal.Z > 0.7f && SelvaCache::GetSurface(Hit) != ESelvaClimbSurface::Ladder;
}

bool USelvaClimbComponent::CapsuleFits(const FVector& Location) const
{
	const ACharacter* C = OwnerCharacter(this);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaClimbFit), false, C);
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius(C) - 2.f, HalfHeight(C) - 2.f);
	return !GetWorld()->OverlapBlockingTestByChannel(Location, FQuat::Identity, ECC_Pawn, Shape, Params);
}

bool USelvaClimbComponent::FindMantle(const FVector& From, const FVector& Normal, FVector& OutDest) const
{
	const ACharacter* C = OwnerCharacter(this);
	const float Half = HalfHeight(C);
	// Au-dessus du rebord, un peu en arrière de la paroi : on cherche un sol où poser les pieds.
	const FVector Over = From + FVector(0.f, 0.f, Half + 60.f) - Normal * (Radius(C) * 2.f + 25.f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaClimbMantle), false, C);
	FHitResult Hit;
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Over, Over - FVector(0.f, 0.f, Half * 2.f + 80.f), ECC_Visibility, Params)
		|| Hit.ImpactNormal.Z < 0.7f)
	{
		return false;
	}
	OutDest = Hit.ImpactPoint + FVector(0.f, 0.f, Half + 3.f);
	return CapsuleFits(OutDest);
}

bool USelvaClimbComponent::ProbeFront(FClimbProbe& Out) const
{
	const ACharacter* C = OwnerCharacter(this);
	if (!C)
	{
		return false;
	}
	const FVector Dir = FacingDir(C);
	const FVector Loc = C->GetActorLocation();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaClimbProbe), false, C);
	Params.bReturnPhysicalMaterial = true;
	FHitResult Hit;
	// Deux hauteurs : poitrine et taille (une paroi qui commence un peu au-dessus du sol).
	for (const float Z : { 30.f, -20.f })
	{
		const FVector Start = Loc + FVector(0.f, 0.f, Z);
		const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, Start, Start + Dir * (Radius(C) + Reach), ECC_Visibility, Params);
		UE_LOG(LogSelva, Verbose, TEXT("[Escalade] sonde %s dir %s : %s %s n=%s"), *Start.ToString(), *Dir.ToString(), bHit ? TEXT("touche") : TEXT("rien"), *GetNameSafe(Hit.GetActor()), *Hit.ImpactNormal.ToString());
		if (bHit && IsWallNormal(Hit.ImpactNormal))
		{
			const ESelvaClimbSurface Kind = SelvaCache::GetSurface(Hit);
			if (Kind == ESelvaClimbSurface::None)
			{
				return false; // une paroi ordinaire
			}
			const FVector N = FVector(Hit.ImpactNormal.X, Hit.ImpactNormal.Y, 0.f).GetSafeNormal();
			Out.Kind = Kind;
			Out.Normal = N;
			Out.Location = Hit.ImpactPoint + N * (Radius(C) + WallGap);
			Out.Location.Z = Loc.Z + 15.f; // décolle les pieds du sol
			Out.bFits = CapsuleFits(Out.Location);
			return true;
		}
	}
	return false;
}

bool USelvaClimbComponent::ProbeEdge(FClimbProbe& Out) const
{
	const ACharacter* C = OwnerCharacter(this);
	if (!C || !C->GetCharacterMovement()->IsMovingOnGround())
	{
		return false;
	}
	const FVector Dir = FacingDir(C);
	const FVector Loc = C->GetActorLocation();
	const float Half = HalfHeight(C);
	const FVector Probe = Loc + Dir * (Radius(C) + 70.f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaClimbEdge), false, C);
	Params.bReturnPhysicalMaterial = true;
	FHitResult Hit;
	// Du sol devant soi : ce n'est pas un bord.
	if (GetWorld()->LineTraceSingleByChannel(Hit, Probe, Probe - FVector(0.f, 0.f, Half + 120.f), ECC_Visibility, Params))
	{
		return false;
	}
	// Sous le bord, la paroi regarde vers le vide (sa normale suit le regard).
	const FVector Below = Probe - FVector(0.f, 0.f, Half + 60.f);
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Below, Below - Dir * (Radius(C) + 140.f), ECC_Visibility, Params)
		|| !IsWallNormal(Hit.ImpactNormal) || FVector::DotProduct(Hit.ImpactNormal, Dir) < 0.5f)
	{
		return false;
	}
	const ESelvaClimbSurface Kind = SelvaCache::GetSurface(Hit);
	if (Kind == ESelvaClimbSurface::None)
	{
		return false;
	}
	const FVector N = FVector(Hit.ImpactNormal.X, Hit.ImpactNormal.Y, 0.f).GetSafeNormal();
	Out.Kind = Kind;
	Out.Normal = N;
	Out.Location = Hit.ImpactPoint + N * (Radius(C) + WallGap);
	Out.Location.Z = Loc.Z - Half * 2.f + 30.f; // la tête juste sous le rebord
	Out.bFits = CapsuleFits(Out.Location);
	return true;
}

bool USelvaClimbComponent::HasIceAxeInHand() const
{
	const USelvaCombatComponent* Combat = GetOwner() ? GetOwner()->FindComponentByClass<USelvaCombatComponent>() : nullptr;
	return Combat && Combat->GetEquippedId() == SelvaItems::Ids::IceAxe;
}

FString USelvaClimbComponent::RefusalFor(ESelvaClimbSurface Kind) const
{
	if (Kind != ESelvaClimbSurface::Rock || HasIceAxeInHand())
	{
		return FString();
	}
	const USelvaInventoryComponent* Inventory = GetOwner()->FindComponentByClass<USelvaInventoryComponent>();
	if (Inventory && Inventory->CountOf(SelvaItems::Ids::IceAxe) > 0)
	{
		return TEXT("Prends le piolet en main (Q) pour grimper");
	}
	return TEXT("Trop lisse. Il faudrait de quoi s'accrocher.");
}

// ---------------------------------------------------------------------------------------------
// Entrées locales
// ---------------------------------------------------------------------------------------------

bool USelvaClimbComponent::IsInRegripDelay() const
{
	const ACharacter* C = OwnerCharacter(this);
	return C && C->IsLocallyControlled() && GetWorld()->GetTimeSeconds() - LastStopTime < 0.25;
}

void USelvaClimbComponent::Notify(const FString& Text) const
{
	if (Text == RegripText)
	{
		return; // on vient de lâcher : pas de message pour un double appui
	}
	if (ASelvaCharacter* Character = Cast<ASelvaCharacter>(GetOwner()); Character && !Text.IsEmpty())
	{
		Character->Client_ShowNotice(Text);
	}
	UE_LOG(LogSelva, Log, TEXT("[Escalade] %s : %s"), *GetNameSafe(GetOwner()), *Text);
}

bool USelvaClimbComponent::HandleMoveInput(const FVector2D& Axis)
{
	if (!bClimbing)
	{
		return false;
	}
	PendingInput = Axis;
	return true;
}

bool USelvaClimbComponent::HandleJump()
{
	if (bClimbing)
	{
		StopClimb(true, PendingInput.X);
		return true;
	}
	// Saut contre une paroi marquée, piolet en main : on s'y accroche.
	FClimbProbe Probe;
	if (HasIceAxeInHand() && ProbeFront(Probe) && Probe.Kind == ESelvaClimbSurface::Rock)
	{
		return TryStartClimb().IsEmpty();
	}
	return false;
}

bool USelvaClimbComponent::HandleInteract()
{
	ACharacter* C = OwnerCharacter(this);
	ASelvaCharacter* Character = Cast<ASelvaCharacter>(C);
	if (!C || bClimbing)
	{
		return false;
	}
	// Un objet visé garde la priorité (ramasser au pied d'une paroi).
	if (Character && (Character->GetAimedPickup() || Character->GetAimedLog() || Character->GetAimedSite() || Character->GetAimedArrow() || Character->GetAimedCarcass()))
	{
		return false;
	}
	// Ancrage ou hamac visés.
	if (Character && Character->GetFirstPersonCamera())
	{
		const UCameraComponent* Camera = Character->GetFirstPersonCamera();
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaClimbUse), false, C);
		const FVector Start = Camera->GetComponentLocation();
		if (GetWorld()->LineTraceSingleByChannel(Hit, Start, Start + Camera->GetForwardVector() * ASelvaRopeAnchor::UseRange, ECC_Visibility, Params))
		{
			if (ASelvaRopeAnchor* Anchor = Cast<ASelvaRopeAnchor>(Hit.GetActor()); Anchor && !Anchor->IsDeployed())
			{
				const FString Refusal = Anchor->CanDeploy(C);
				if (!Refusal.IsEmpty())
				{
					Notify(Refusal);
					return true;
				}
				Server_Use(Anchor);
				return true;
			}
			if (ASelvaCacheHammock* Hammock = Cast<ASelvaCacheHammock>(Hit.GetActor()))
			{
				Server_Use(Hammock);
				return true;
			}
		}
	}
	FClimbProbe Probe;
	if (ProbeFront(Probe))
	{
		const FString Refusal = TryStartClimb();
		if (!Refusal.IsEmpty())
		{
			Notify(Refusal);
		}
		return true;
	}
	if (ProbeEdge(Probe))
	{
		const FString Refusal = TryDescend();
		if (!Refusal.IsEmpty())
		{
			Notify(Refusal);
		}
		return true;
	}
	return false;
}

FString USelvaClimbComponent::TryStartClimb()
{
	FClimbProbe Probe;
	if (bClimbing)
	{
		return TEXT("Déjà accroché");
	}
	if (IsInRegripDelay())
	{
		return RegripText;
	}
	if (!ProbeFront(Probe))
	{
		return TEXT("Rien où s'accrocher");
	}
	const FString Refusal = RefusalFor(Probe.Kind);
	if (!Refusal.IsEmpty())
	{
		return Refusal;
	}
	if (!Probe.bFits)
	{
		return TEXT("Pas la place de s'accrocher ici");
	}
	BeginLocal(Probe);
	return FString();
}

FString USelvaClimbComponent::TryDescend()
{
	FClimbProbe Probe;
	if (bClimbing)
	{
		return TEXT("Déjà accroché");
	}
	if (IsInRegripDelay())
	{
		return RegripText;
	}
	if (!ProbeEdge(Probe))
	{
		return TEXT("Pas de prise sous le bord");
	}
	const FString Refusal = RefusalFor(Probe.Kind);
	if (!Refusal.IsEmpty())
	{
		return Refusal;
	}
	if (!Probe.bFits)
	{
		return TEXT("Pas la place de passer le bord ici");
	}
	BeginLocal(Probe);
	return FString();
}

void USelvaClimbComponent::BeginLocal(const FClimbProbe& Probe)
{
	ACharacter* C = OwnerCharacter(this);
	if (!C || IsInRegripDelay())
	{
		return;
	}
	// Le joueur s'accroche tout de suite chez lui ; le serveur confirme ou le fait lâcher.
	C->SetActorLocation(Probe.Location, false, nullptr, ETeleportType::TeleportPhysics);
	WallNormal = Probe.Normal;
	Surface = Probe.Kind;
	bClimbing = true;
	bSlipping = false;
	PendingInput = FVector2D::ZeroVector;
	ApplyClimbMovement(true);
	Server_StartClimb(Probe.Location, Probe.Normal, Probe.Kind);
}

void USelvaClimbComponent::StopClimb(bool bJumpOff, float SideInput)
{
	ACharacter* C = OwnerCharacter(this);
	if (!C || !bClimbing)
	{
		return;
	}
	// Saut de côté (Q/D) ou en arrière, loin de la paroi.
	const FVector N = WallNormal;
	const FVector Right = FVector::CrossProduct(FVector::UpVector, -N).GetSafeNormal();
	const FVector Push = (N + Right * FMath::Clamp(SideInput, -1.f, 1.f) * 1.5f).GetSafeNormal();
	if (C->HasAuthority())
	{
		ServerStop(bJumpOff ? TEXT("saut") : TEXT("lâché"), bJumpOff, Push);
		return;
	}
	bClimbing = false;
	bSlipping = false;
	ApplyClimbMovement(false);
	if (bJumpOff)
	{
		C->GetCharacterMovement()->Velocity = Push * JumpOffSpeed + FVector(0.f, 0.f, 200.f);
	}
	LastStopTime = GetWorld()->GetTimeSeconds();
	Server_StopClimb(bJumpOff, Push);
}

// ---------------------------------------------------------------------------------------------
// Serveur
// ---------------------------------------------------------------------------------------------

void USelvaClimbComponent::Server_StartClimb_Implementation(FVector_NetQuantize Location, FVector_NetQuantizeNormal Normal, ESelvaClimbSurface Kind)
{
	ACharacter* C = OwnerCharacter(this);
	const USelvaSurvivalComponent* Survival = C ? C->FindComponentByClass<USelvaSurvivalComponent>() : nullptr;
	auto Refuse = [this](const FString& Why)
	{
		UE_LOG(LogSelva, Log, TEXT("[Escalade] %s : départ refusé (%s)"), *GetNameSafe(GetOwner()), *Why);
		bClimbing = false;
		bSlipping = false;
		ApplyClimbMovement(false);
		Client_Message(Why, true);
	};
	if (!C || (Survival && Survival->IsDead()) || Kind == ESelvaClimbSurface::None)
	{
		Refuse(TEXT("Impossible de grimper maintenant"));
		return;
	}
	if (FVector::Dist(Location, C->GetActorLocation()) > 250.f)
	{
		Refuse(TEXT("Trop loin de la paroi"));
		return;
	}
	const FString Refusal = RefusalFor(Kind);
	if (!Refusal.IsEmpty())
	{
		Refuse(Refusal);
		return;
	}
	FHitResult Hit;
	if (!FindWall(Location, Normal, Radius(C) + WallGap + Reach + 60.f, Hit) || SelvaCache::GetSurface(Hit) != Kind)
	{
		Refuse(TEXT("Rien où s'accrocher"));
		return;
	}
	C->SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
	WallNormal = Normal;
	Surface = Kind;
	bClimbing = true;
	bSlipping = false;
	SlipTimeLeft = 0.f;
	WallCheckTime = 0.f;
	LastServerLocation = Location;
	LastStopReason.Reset();
	GetOwner()->ForceNetUpdate();
	ApplyClimbMovement(true);
	UE_LOG(LogSelva, Log, TEXT("[Escalade] %s s'accroche (%s) en %s"), *GetNameSafe(C), Kind == ESelvaClimbSurface::Ladder ? TEXT("échelle") : TEXT("roche"),
		*Location.ToCompactString());
}

void USelvaClimbComponent::Server_StopClimb_Implementation(bool bJumpOff, FVector_NetQuantizeNormal Push)
{
	ServerStop(bJumpOff ? TEXT("saut") : TEXT("lâché"), bJumpOff, Push);
}

void USelvaClimbComponent::Server_Mantle_Implementation(FVector_NetQuantize Destination)
{
	ACharacter* C = OwnerCharacter(this);
	if (!C || !bClimbing)
	{
		return;
	}
	if (FVector::Dist(Destination, C->GetActorLocation()) > 400.f)
	{
		ServerStop(TEXT("rétablissement refusé (trop loin)"));
		return;
	}
	C->SetActorLocation(Destination, false, nullptr, ETeleportType::TeleportPhysics);
	ServerStop(TEXT("rétablissement"));
	C->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
}

void USelvaClimbComponent::ServerStop(const TCHAR* Reason, bool bJumpOff, const FVector& Push)
{
	ACharacter* C = OwnerCharacter(this);
	if (!C || !bClimbing)
	{
		return;
	}
	bClimbing = false;
	bSlipping = false;
	SlipTimeLeft = 0.f;
	LastStopReason = Reason;
	LastStopTime = GetWorld()->GetTimeSeconds();
	GetOwner()->ForceNetUpdate();
	ApplyClimbMovement(false);
	if (bJumpOff)
	{
		C->GetCharacterMovement()->Velocity = Push * JumpOffSpeed + FVector(0.f, 0.f, 200.f);
	}
	UE_LOG(LogSelva, Log, TEXT("[Escalade] %s lâche la paroi : %s"), *GetNameSafe(C), Reason);
}

void USelvaClimbComponent::Server_Use_Implementation(AActor* Target)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !IsValid(Target))
	{
		return;
	}
	if (ASelvaRopeAnchor* Anchor = Cast<ASelvaRopeAnchor>(Target))
	{
		if (FVector::Dist(Pawn->GetActorLocation(), Anchor->GetActorLocation()) > ASelvaRopeAnchor::UseRange + 150.f)
		{
			return;
		}
		const FString Refusal = Anchor->CanDeploy(Pawn);
		if (!Refusal.IsEmpty())
		{
			Client_Message(Refusal, false);
			return;
		}
		Anchor->SetDeployed(true);
		Client_Message(TEXT("Échelle de corde déroulée : tout le monde peut monter"), false);
		return;
	}
	if (ASelvaCacheHammock* Hammock = Cast<ASelvaCacheHammock>(Target))
	{
		const FString Result = Hammock->ServerRest(Pawn);
		if (!Result.IsEmpty())
		{
			Client_Message(Result, false);
		}
	}
}

void USelvaClimbComponent::Client_Message_Implementation(const FString& Text, bool bStopClimb)
{
	if (bStopClimb && !GetOwner()->HasAuthority() && bClimbing)
	{
		bClimbing = false;
		bSlipping = false;
		ApplyClimbMovement(false);
	}
	Notify(Text);
}

void USelvaClimbComponent::OnRep_Climb()
{
	ApplyClimbMovement(bClimbing);
}

void USelvaClimbComponent::ApplyClimbMovement(bool bOn)
{
	ACharacter* C = OwnerCharacter(this);
	UCharacterMovementComponent* Movement = C ? C->GetCharacterMovement() : nullptr;
	if (!Movement || bApplied == bOn)
	{
		return;
	}
	bApplied = bOn;
	if (C->HasAuthority() || C->IsLocallyControlled())
	{
		// Accroché : le joueur pose lui-même sa position (comme sur la tyrolienne).
		Movement->StopMovementImmediately();
		Movement->SetMovementMode(bOn ? MOVE_Custom : MOVE_Falling);
	}
	if (C->HasAuthority())
	{
		Movement->bIgnoreClientMovementErrorChecksAndCorrection = bOn;
		Movement->bServerAcceptClientAuthoritativePosition = bOn;
	}
	if (!bOn)
	{
		PendingInput = FVector2D::ZeroVector;
	}
}

// ---------------------------------------------------------------------------------------------
// Tick
// ---------------------------------------------------------------------------------------------

void USelvaClimbComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	ACharacter* C = OwnerCharacter(this);
	if (!C)
	{
		return;
	}
	if (bClimbing != bApplied)
	{
		ApplyClimbMovement(bClimbing);
	}
	if (!bClimbing)
	{
		return;
	}
	if (C->IsLocallyControlled())
	{
		TickOwner(DeltaTime);
	}
	if (C->HasAuthority())
	{
		TickServer(DeltaTime);
	}
}

void USelvaClimbComponent::TickOwner(float DeltaTime)
{
	ACharacter* C = OwnerCharacter(this);
	const FVector2D Input = bUseDebugInput ? DebugInput : PendingInput;
	PendingInput = FVector2D::ZeroVector; // ZQSD est renvoyé à chaque image tant que la touche est tenue
	UCharacterMovementComponent* Movement = C->GetCharacterMovement();
	if (Movement->MovementMode != MOVE_Custom)
	{
		Movement->SetMovementMode(MOVE_Custom);
	}
	const FVector N = WallNormal;
	const FVector Up = (FVector::UpVector - N * FVector::DotProduct(N, FVector::UpVector)).GetSafeNormal();
	const FVector Right = FVector::CrossProduct(Up, -N).GetSafeNormal();
	const float Vertical = FMath::Clamp(Input.Y, -1.f, 1.f);
	const float Side = FMath::Clamp(Input.X, -1.f, 1.f);
	const FVector Delta = (Up * Vertical * (Vertical > 0.f ? UpSpeed : DownSpeed) + Right * Side * SideSpeed) * DeltaTime;
	const FVector Loc = C->GetActorLocation();
	if (Delta.IsNearlyZero(0.01f))
	{
		Movement->Velocity = FVector::ZeroVector;
		return;
	}
	const FVector Target = Loc + Delta;
	// En descendant sur un palier ou au pied de la paroi : on y prend pied.
	if (Vertical < -0.1f && FindFloorBelow(Target, 12.f))
	{
		if (C->HasAuthority())
		{
			ServerStop(TEXT("pied à terre"));
		}
		else
		{
			bClimbing = false;
			ApplyClimbMovement(false);
			LastStopTime = GetWorld()->GetTimeSeconds();
			Server_StopClimb(false, FVector::ZeroVector);
		}
		C->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		return;
	}
	FHitResult Wall;
	const float Gap = Radius(C) + WallGap;
	if (FindWall(Target, N, Gap + 80.f, Wall) && (SelvaCache::GetSurface(Wall) == Surface || Surface == ESelvaClimbSurface::Rock))
	{
		// Recollé à la paroi (qui peut tourner un peu).
		const FVector NewNormal = FVector(Wall.ImpactNormal.X, Wall.ImpactNormal.Y, 0.f).GetSafeNormal();
		const float Distance = FVector::DotProduct(Target - Wall.ImpactPoint, NewNormal);
		const FVector Snapped = Target - NewNormal * (Distance - Gap);
		C->SetActorLocation(Snapped, true, nullptr, ETeleportType::None);
		WallNormal = NewNormal;
		Movement->Velocity = (C->GetActorLocation() - Loc) / FMath::Max(DeltaTime, 0.001f);
		return;
	}
	// Plus de paroi au-dessus : rétablissement sur le rebord.
	FVector Dest;
	if (Vertical > 0.1f && FindMantle(Loc, N, Dest))
	{
		C->SetActorLocation(Dest, false, nullptr, ETeleportType::TeleportPhysics);
		if (C->HasAuthority())
		{
			Server_Mantle(Dest);
		}
		else
		{
			bClimbing = false;
			ApplyClimbMovement(false);
			LastStopTime = GetWorld()->GetTimeSeconds();
			Server_Mantle(Dest);
		}
		Movement->SetMovementMode(MOVE_Walking);
		return;
	}
	// Bord de la paroi sur le côté ou rebord sans place : on ne bouge pas.
	Movement->Velocity = FVector::ZeroVector;
}

void USelvaClimbComponent::TickServer(float DeltaTime)
{
	ACharacter* C = OwnerCharacter(this);
	USelvaSurvivalComponent* Survival = C->FindComponentByClass<USelvaSurvivalComponent>();
	if (!Survival || Survival->IsDead())
	{
		ServerStop(TEXT("mort"));
		return;
	}
	if (Surface == ESelvaClimbSurface::Rock && !HasIceAxeInHand())
	{
		ServerStop(TEXT("piolet lâché"));
		return;
	}
	const FVector Loc = C->GetActorLocation();
	// La paroi est-elle toujours là (position posée par le joueur) ?
	WallCheckTime += DeltaTime;
	if (WallCheckTime >= 0.5f)
	{
		WallCheckTime = 0.f;
		FHitResult Wall;
		if (!FindWall(Loc, WallNormal, Radius(C) + WallGap + Reach + 60.f, Wall))
		{
			ServerStop(TEXT("plus de paroi"));
			return;
		}
	}
	const float Speed = FVector::Dist(Loc, LastServerLocation) / FMath::Max(DeltaTime, 0.001f);
	LastServerLocation = Loc;
	if (Surface != ESelvaClimbSurface::Rock)
	{
		return; // l'échelle ne fatigue pas
	}
	const float Cost = (Speed > 20.f ? StaminaMoving : StaminaIdle) * DeltaTime;
	Survival->ConsumeStamina(FMath::Min(Cost, Survival->GetStamina()));
	Survival->DelayStaminaRegen();
	if (!bSlipping && Survival->GetStamina() <= 0.01f)
	{
		bSlipping = true;
		SlipTimeLeft = SlipWarning;
		GetOwner()->ForceNetUpdate();
		UE_LOG(LogSelva, Log, TEXT("[Escalade] %s : plus d'endurance, il glisse"), *GetNameSafe(C));
	}
	if (bSlipping)
	{
		SlipTimeLeft -= DeltaTime;
		if (SlipTimeLeft <= 0.f)
		{
			ServerStop(TEXT("chute (épuisé)"));
		}
	}
}

// ---------------------------------------------------------------------------------------------
// HUD
// ---------------------------------------------------------------------------------------------

FString USelvaClimbComponent::GetAimText() const
{
	const ACharacter* C = OwnerCharacter(this);
	const ASelvaCharacter* Character = Cast<ASelvaCharacter>(C);
	if (!C || bClimbing || !C->IsLocallyControlled())
	{
		return FString();
	}
	if (Character && Character->GetFirstPersonCamera())
	{
		const UCameraComponent* Camera = Character->GetFirstPersonCamera();
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaClimbAim), false, C);
		const FVector Start = Camera->GetComponentLocation();
		if (GetWorld()->LineTraceSingleByChannel(Hit, Start, Start + Camera->GetForwardVector() * ASelvaRopeAnchor::UseRange, ECC_Visibility, Params))
		{
			if (const ASelvaRopeAnchor* Anchor = Cast<ASelvaRopeAnchor>(Hit.GetActor()))
			{
				return Anchor->GetAimText(C);
			}
			if (const ASelvaCacheHammock* Hammock = Cast<ASelvaCacheHammock>(Hit.GetActor()))
			{
				return Hammock->GetAimText(C);
			}
		}
	}
	FClimbProbe Probe;
	if (ProbeFront(Probe))
	{
		if (Probe.Kind == ESelvaClimbSurface::Ladder)
		{
			return TEXT("E : monter à l'échelle");
		}
		const FString Refusal = RefusalFor(Probe.Kind);
		return Refusal.IsEmpty() ? TEXT("E ou Espace : grimper") : FString::Printf(TEXT("Roche lisse — %s"), *Refusal);
	}
	if (ProbeEdge(Probe))
	{
		const FString Refusal = RefusalFor(Probe.Kind);
		return Refusal.IsEmpty() ? (Probe.Kind == ESelvaClimbSurface::Ladder ? TEXT("E : descendre l'échelle") : TEXT("E : descendre la paroi"))
			: FString();
	}
	return FString();
}

FString USelvaClimbComponent::GetStatusText() const
{
	if (!bClimbing)
	{
		return FString();
	}
	if (bSlipping)
	{
		return TEXT("Tu glisses ! Trouve un palier ou lâche (Espace)");
	}
	return Surface == ESelvaClimbSurface::Ladder ? TEXT("Échelle — avancer : monter   reculer : descendre   Espace : lâcher")
		: TEXT("Escalade — avancer : monter   reculer : descendre   côtés : se décaler   Espace : lâcher");
}
