// Selva - équilibre et réactions aux coups (voir l'en-tête).

#include "SelvaPoiseComponent.h"

#include "Engine/DamageEvents.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "Selva.h"
#include "SelvaMeleeDamageType.h"

USelvaPoiseComponent::USelvaPoiseComponent()
{
	SetIsReplicatedByDefault(true);
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickInterval = 0.1f;
}

void USelvaPoiseComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(USelvaPoiseComponent, Reaction);
	DOREPLIFETIME(USelvaPoiseComponent, bStaggered);
}

void USelvaPoiseComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!GetOwner()->HasAuthority())
	{
		return;
	}
	if (!bInitialized)
	{
		bInitialized = true;
		Poise = MaxPoise;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	if (bStaggered && Now >= StaggerEndServerTime)
	{
		bStaggered = false;
		Poise = MaxPoise;
		GetOwner()->ForceNetUpdate();
	}
	if (!bStaggered && Poise < MaxPoise && Now - LastHitServerTime >= RegenDelay)
	{
		Poise = FMath::Min(MaxPoise, Poise + RegenRate * DeltaTime);
	}
}

ESelvaHitReaction USelvaPoiseComponent::ServerApplyHit(float PoiseDamage, const FVector& Direction)
{
	if (!GetOwner()->HasAuthority() || PoiseDamage <= 0.f)
	{
		return ESelvaHitReaction::None;
	}
	if (!bInitialized)
	{
		bInitialized = true;
		Poise = MaxPoise;
	}
	LastHitServerTime = GetWorld()->GetTimeSeconds();
	if (bStaggered)
	{
		// Déjà déséquilibré : il bronche encore, sans prolonger le vacillement (pas de verrou infini).
		ServerPlayReaction(ESelvaHitReaction::Flinch, Direction);
		return ESelvaHitReaction::Flinch;
	}
	Poise -= PoiseDamage;
	if (Poise <= 0.f)
	{
		Poise = 0.f;
		ServerPlayReaction(ESelvaHitReaction::Stagger, Direction, StaggerDuration);
		return ESelvaHitReaction::Stagger;
	}
	ServerPlayReaction(ESelvaHitReaction::Flinch, Direction);
	return ESelvaHitReaction::Flinch;
}

ESelvaHitReaction USelvaPoiseComponent::ServerApplyFromDamage(float Damage, const FDamageEvent& DamageEvent, const AActor* Causer)
{
	if (Damage <= 0.f)
	{
		return ESelvaHitReaction::None;
	}
	const bool bHeavy = DamageEvent.DamageTypeClass && DamageEvent.DamageTypeClass->IsChildOf(USelvaHeavyDamageType::StaticClass());
	FVector Direction = FVector::ZeroVector;
	if (DamageEvent.IsOfType(FPointDamageEvent::ClassID))
	{
		Direction = static_cast<const FPointDamageEvent&>(DamageEvent).ShotDirection;
	}
	if (Direction.IsNearlyZero() && Causer)
	{
		Direction = GetOwner()->GetActorLocation() - Causer->GetActorLocation();
	}
	Direction = Direction.GetSafeNormal2D();
	if (Direction.IsNearlyZero())
	{
		Direction = -GetOwner()->GetActorForwardVector();
	}
	return ServerApplyHit(Damage * (bHeavy ? USelvaHeavyDamageType::PoiseMultiplier : 1.f), Direction);
}

void USelvaPoiseComponent::ServerPlayReaction(ESelvaHitReaction Kind, const FVector& Direction, float StaggerSeconds)
{
	if (!GetOwner()->HasAuthority())
	{
		return;
	}
	if (StaggerSeconds > 0.f)
	{
		bStaggered = true;
		StaggerEndServerTime = FMath::Max(StaggerEndServerTime, GetWorld()->GetTimeSeconds() + StaggerSeconds);
	}
	++Reaction.Count;
	Reaction.Kind = Kind;
	Reaction.Direction = Direction.GetSafeNormal();
	GetOwner()->ForceNetUpdate();
	UE_LOG(LogSelva, Verbose, TEXT("[Combat] %s : réaction %d (équilibre %.0f / %.0f)"), *GetOwner()->GetName(), static_cast<int32>(Kind), Poise, MaxPoise);
	OnRep_Reaction(); // serveur d'écoute : même retour que chez les clients
}

void USelvaPoiseComponent::ServerReset()
{
	bInitialized = true;
	Poise = MaxPoise;
	bStaggered = false;
	StaggerEndServerTime = -1.f;
	LastHitServerTime = -100.f;
}

void USelvaPoiseComponent::ApplyKnockback(AActor* Target, const FVector& Direction, float Strength)
{
	ACharacter* Character = Cast<ACharacter>(Target);
	if (!Character || !Character->HasAuthority() || Strength <= 0.f)
	{
		return;
	}
	const UCharacterMovementComponent* Move = Character->GetCharacterMovement();
	if (!Move || Move->MovementMode == MOVE_None)
	{
		return; // mort, ligoté, pendu : pas de recul
	}
	const FVector Push = Direction.GetSafeNormal2D() * Strength + FVector(0.f, 0.f, Strength * 0.25f);
	Character->LaunchCharacter(Push, true, false);
}

void USelvaPoiseComponent::OnRep_Reaction()
{
	if (Reaction.Kind == ESelvaHitReaction::None)
	{
		return;
	}
	LastReactionLocalTime = GetWorld()->GetTimeSeconds();
	LocalFeedback();
	OnHitReaction.Broadcast(Reaction.Kind, Reaction.Direction);
}

void USelvaPoiseComponent::LocalFeedback()
{
	// Joueur touché, sur sa propre machine : la vue sursaute (provisoire, à remplacer par un UCameraShake).
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !Pawn->IsLocallyControlled())
	{
		return;
	}
	if (APlayerController* PC = Cast<APlayerController>(Pawn->GetController()))
	{
		float Kick = 0.f;
		switch (Reaction.Kind)
		{
		case ESelvaHitReaction::Flinch:     Kick = FlinchViewKick; break;
		case ESelvaHitReaction::Blocked:    Kick = FlinchViewKick * 0.5f; break;
		case ESelvaHitReaction::Stagger:
		case ESelvaHitReaction::GuardBreak: Kick = StaggerViewKick; break;
		default: break;
		}
		if (Kick > 0.f)
		{
			// AddPitchInput passe par l'échelle d'entrée du contrôleur : on vise directement la rotation.
			FRotator Control = PC->GetControlRotation();
			Control.Pitch = FRotator::NormalizeAxis(Control.Pitch + Kick);
			Control.Yaw += FMath::FRandRange(-Kick, Kick) * 0.5f;
			PC->SetControlRotation(Control);
		}
	}
}
