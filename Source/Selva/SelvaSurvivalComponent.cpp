// Selva - statistiques de survie (voir l'en-tête pour les règles).

#include "SelvaSurvivalComponent.h"
#include "SelvaAudio.h"
#include "SelvaDownedComponent.h"
#include "SelvaPlayerState.h"
#include "SelvaSkillsComponent.h"

#include "GameFramework/Actor.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "Selva.h"

USelvaSurvivalComponent::USelvaSurvivalComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.1f; // 10 Hz suffit pour des jauges
	SetIsReplicatedByDefault(true);
}

void USelvaSurvivalComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(USelvaSurvivalComponent, Health);
	DOREPLIFETIME_CONDITION(USelvaSurvivalComponent, Hunger, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USelvaSurvivalComponent, Thirst, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USelvaSurvivalComponent, Stamina, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USelvaSurvivalComponent, Rest, COND_OwnerOnly);
	DOREPLIFETIME(USelvaSurvivalComponent, bIsDead);
	DOREPLIFETIME(USelvaSurvivalComponent, bSprinting);
	DOREPLIFETIME(USelvaSurvivalComponent, HealthBonus);
	DOREPLIFETIME_CONDITION(USelvaSurvivalComponent, StaminaFactor, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USelvaSurvivalComponent, RegenSkillFactor, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USelvaSurvivalComponent, LastDamageTime, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USelvaSurvivalComponent, bTracksRest, COND_OwnerOnly);
}

bool USelvaSurvivalComponent::HasAuth() const
{
	const AActor* Owner = GetOwner();
	return Owner && Owner->HasAuthority();
}

float USelvaSurvivalComponent::GetSharedNow() const
{
	const UWorld* World = GetWorld();
	const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	return GS ? static_cast<float>(GS->GetServerWorldTimeSeconds()) : (World ? World->GetTimeSeconds() : 0.f);
}

void USelvaSurvivalComponent::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuth())
	{
		ResetStats();
		GetOwner()->OnTakeAnyDamage.AddDynamic(this, &USelvaSurvivalComponent::HandleAnyDamage);
	}
	else
	{
		// Le client n'a rien à simuler : il lit les valeurs répliquées.
		SetComponentTickEnabled(false);
	}
}

float USelvaSurvivalComponent::GetNeedFactor(float Pct) const
{
	if (NeedOkPct <= NeedLowPct)
	{
		return Pct >= NeedOkPct ? 1.f : 0.f;
	}
	return FMath::Clamp((Pct - NeedLowPct) / (NeedOkPct - NeedLowPct), 0.f, 1.f);
}

float USelvaSurvivalComponent::GetNeedsRegenFactor() const
{
	const float Sleep = bTracksRest ? GetNeedFactor(GetRestPct()) : 1.f;
	return (GetNeedFactor(GetHungerPct()) + GetNeedFactor(GetThirstPct()) + Sleep) / 3.f;
}

bool USelvaSurvivalComponent::IsRegenDelayed() const
{
	return GetSharedNow() - LastDamageTime < RegenDelayAfterDamage;
}

float USelvaSurvivalComponent::GetRegenRateIgnoringDelay() const
{
	if (bIsDead || Hunger <= 0.f || Thirst <= 0.f || FullRegenSeconds <= 0.f)
	{
		return 0.f;
	}
	return GetMaxHealth() / FullRegenSeconds * GetNeedsRegenFactor() * RegenSkillFactor;
}

float USelvaSurvivalComponent::GetCurrentRegenRate() const
{
	if (Health >= GetMaxHealth() || IsRegenDelayed())
	{
		return 0.f;
	}
	// À terre, ligoté ou pendu : la vie ne remonte pas seule (un allié relève).
	if (const USelvaDownedComponent* Downed = GetOwner() ? GetOwner()->FindComponentByClass<USelvaDownedComponent>() : nullptr; Downed && Downed->IsIncapacitated())
	{
		return 0.f;
	}
	return GetRegenRateIgnoringDelay();
}

void USelvaSurvivalComponent::RefreshSkillBonuses()
{
	if (!HasAuth())
	{
		return;
	}
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const ASelvaPlayerState* PS = Pawn ? Pawn->GetPlayerState<ASelvaPlayerState>() : nullptr;
	const USelvaSkillsComponent* Skills = PS ? PS->GetSkills() : nullptr;
	const float NewHealthBonus = Skills ? Skills->GetHealthBonus() : 0.f;
	const float NewStaminaFactor = Skills ? Skills->GetStaminaFactor() : 1.f;
	RegenSkillFactor = Skills ? Skills->GetRegenFactor() : 1.f;
	// Pas encore de PlayerState (pion tout juste apparu) : on garde l'avis précédent.
	if (PS)
	{
		bTracksRest = !PS->IsABot();
	}
	if (!bTracksRest)
	{
		Rest = MaxRest;
	}
	if (!FMath::IsNearlyEqual(NewHealthBonus, HealthBonus))
	{
		// Vie max qui monte : la vie suit (un rang de Santé soigne d'autant) ; qui baisse : plafonnée.
		const float Delta = NewHealthBonus - HealthBonus;
		HealthBonus = NewHealthBonus;
		if (!bIsDead)
		{
			Health = FMath::Clamp(Health + FMath::Max(Delta, 0.f), 1.f, GetMaxHealth());
		}
	}
	if (!FMath::IsNearlyEqual(NewStaminaFactor, StaminaFactor))
	{
		const float Ratio = GetStaminaPct();
		StaminaFactor = NewStaminaFactor;
		Stamina = FMath::Clamp(Ratio * GetMaxStamina(), 0.f, GetMaxStamina());
	}
}

void USelvaSurvivalComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!HasAuth() || bIsDead)
	{
		return;
	}
	RefreshSkillBonuses();
	const float Now = GetWorld()->GetTimeSeconds();

	// Sprint : seulement si demandé, en mouvement, et pas verrouillé par l'épuisement.
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const bool bMoving = Pawn && Pawn->GetVelocity().Size2D() > SprintMinSpeed;
	if (bSprintLocked && Stamina >= SprintResumeStamina)
	{
		bSprintLocked = false;
	}
	const bool bNowSprinting = bWantsSprint && !bSprintLocked && Stamina > 0.f;
	if (bNowSprinting != bSprinting)
	{
		bSprinting = bNowSprinting;
	}

	if (bSprinting && bMoving)
	{
		Stamina = FMath::Max(0.f, Stamina - SprintStaminaCost * DeltaTime);
		LastStaminaUseTime = Now;
		if (Stamina <= 0.f)
		{
			bSprintLocked = true;
			bSprinting = false;
		}
	}
	else if (Now - LastStaminaUseTime >= StaminaRegenDelay)
	{
		// Physique : récupération plus rapide ; sommeil vide : plus lente.
		const float Regen = StaminaRegen * StaminaFactor * (IsExhausted() ? ExhaustedStaminaRegenFactor : 1.f);
		Stamina = FMath::Min(GetMaxStamina(), Stamina + Regen * DeltaTime);
	}

	// Faim, soif, sommeil.
	const float DecayMul = (bSprinting && bMoving) ? SprintDecayFactor : 1.f;
	Hunger = FMath::Max(0.f, Hunger - HungerDecay * DecayMul * DeltaTime);
	Thirst = FMath::Max(0.f, Thirst - ThirstDecay * DecayMul * DeltaTime);
	if (bTracksRest)
	{
		Rest = FMath::Max(0.f, Rest - RestDecay * DeltaTime);
	}

	// Vie : dégâts de privation, sinon régénération selon les besoins.
	float HealthDelta = 0.f;
	if (Hunger <= 0.f) HealthDelta -= StarvingDamage;
	if (Thirst <= 0.f) HealthDelta -= DehydratedDamage;
	if (HealthDelta == 0.f)
	{
		HealthDelta = GetCurrentRegenRate();
	}
	if (HealthDelta != 0.f)
	{
		Health = FMath::Clamp(Health + HealthDelta * DeltaTime, 0.f, GetMaxHealth());
		if (Health <= 0.f)
		{
			Die();
		}
	}
	OnStatsChanged.Broadcast();
}

void USelvaSurvivalComponent::Eat(float Amount)
{
	if (!HasAuth() || bIsDead) return;
	Hunger = FMath::Clamp(Hunger + Amount, 0.f, MaxHunger);
	if (Amount > 0.f && GetOwner())
	{
		SelvaSound::PlayAtAll(this, TEXT("Manger"), GetOwner()->GetActorLocation() + FVector(0.f, 0.f, 60.f));
	}
	OnStatsChanged.Broadcast();
}

void USelvaSurvivalComponent::Drink(float Amount)
{
	if (!HasAuth() || bIsDead) return;
	Thirst = FMath::Clamp(Thirst + Amount, 0.f, MaxThirst);
	if (Amount > 0.f && GetOwner())
	{
		SelvaSound::PlayAtAll(this, TEXT("Boire"), GetOwner()->GetActorLocation() + FVector(0.f, 0.f, 60.f));
	}
	OnStatsChanged.Broadcast();
}

void USelvaSurvivalComponent::Heal(float Amount)
{
	if (!HasAuth() || bIsDead) return;
	Health = FMath::Clamp(Health + Amount, 0.f, GetMaxHealth());
	OnStatsChanged.Broadcast();
}

void USelvaSurvivalComponent::Sleep()
{
	if (!HasAuth() || bIsDead) return;
	Rest = MaxRest;
	GetOwner()->ForceNetUpdate();
	OnStatsChanged.Broadcast();
}

void USelvaSurvivalComponent::ApplyDamage(float Amount)
{
	if (!HasAuth() || bIsDead || Amount <= 0.f) return;
	// À terre, ligoté ou pendu : plus de dégâts (lot 4 des mutants).
	USelvaDownedComponent* Downed = GetOwner()->FindComponentByClass<USelvaDownedComponent>();
	if (Downed && Downed->IsIncapacitated()) return;
	Health = FMath::Max(0.f, Health - Amount);
	LastDamageTime = GetSharedNow();
	OnStatsChanged.Broadcast();
	if (Health <= 0.f)
	{
		// D'abord à terre : un allié a une minute pour le relever.
		if (Downed && Downed->TryGoDown())
		{
			Health = 1.f;
			OnStatsChanged.Broadcast();
			return;
		}
		Die();
	}
}

bool USelvaSurvivalComponent::ConsumeStamina(float Amount)
{
	if (!HasAuth() || bIsDead || Stamina < Amount) return false;
	Stamina -= Amount;
	LastStaminaUseTime = GetWorld()->GetTimeSeconds();
	OnStatsChanged.Broadcast();
	return true;
}

void USelvaSurvivalComponent::DelayStaminaRegen()
{
	if (HasAuth() && GetWorld())
	{
		LastStaminaUseTime = GetWorld()->GetTimeSeconds();
	}
}

void USelvaSurvivalComponent::RestoreStamina(float Amount)
{
	if (!HasAuth() || bIsDead || Amount <= 0.f) return;
	Stamina = FMath::Clamp(Stamina + Amount, 0.f, GetMaxStamina());
	OnStatsChanged.Broadcast();
}

void USelvaSurvivalComponent::RestoreFromSave(float InHealth, float InHunger, float InThirst, float InStamina, float InRest)
{
	if (!HasAuth()) return;
	ResetStats();
	Health = FMath::Clamp(InHealth, 1.f, GetMaxHealth());
	Hunger = FMath::Clamp(InHunger, 0.f, MaxHunger);
	Thirst = FMath::Clamp(InThirst, 0.f, MaxThirst);
	Stamina = FMath::Clamp(InStamina, 0.f, GetMaxStamina());
	Rest = InRest < 0.f ? MaxRest : FMath::Clamp(InRest, 0.f, MaxRest);
	GetOwner()->ForceNetUpdate();
	OnStatsChanged.Broadcast();
}

void USelvaSurvivalComponent::ResetStats()
{
	if (!HasAuth()) return;
	RefreshSkillBonuses();
	Health = GetMaxHealth();
	Hunger = MaxHunger;
	Thirst = MaxThirst;
	Stamina = GetMaxStamina();
	Rest = MaxRest;
	bIsDead = false;
	bSprinting = bSprintLocked = false;
	LastDamageTime = -100.f;
	SetComponentTickEnabled(true);
	OnStatsChanged.Broadcast();
}

void USelvaSurvivalComponent::RequestSprint(bool bWants)
{
	if (bWants == bWantsSprint) return;
	bWantsSprint = bWants;
	if (!HasAuth())
	{
		Server_SetWantsSprint(bWants);
	}
}

void USelvaSurvivalComponent::Server_SetWantsSprint_Implementation(bool bWants)
{
	bWantsSprint = bWants;
}

void USelvaSurvivalComponent::HandleAnyDamage(AActor* DamagedActor, float Damage, const UDamageType* DamageType, AController* InstigatedBy, AActor* DamageCauser)
{
	ApplyDamage(Damage);
}

void USelvaSurvivalComponent::Die()
{
	if (bIsDead) return;
	bIsDead = true;
	bSprinting = false;
	UE_LOG(LogSelva, Log, TEXT("%s est mort (faim %.0f, soif %.0f, sommeil %.0f)"), *GetNameSafe(GetOwner()), Hunger, Thirst, Rest);
	OnDeath.Broadcast(GetOwner());
}

void USelvaSurvivalComponent::OnRep_Stats()
{
	OnStatsChanged.Broadcast();
}

void USelvaSurvivalComponent::OnRep_Dead()
{
	if (bIsDead)
	{
		OnDeath.Broadcast(GetOwner());
	}
	OnStatsChanged.Broadcast();
}
