// Selva - vie des ennemis et des animaux.

#include "SelvaHealthComponent.h"

#include "GameFramework/Actor.h"
#include "Net/UnrealNetwork.h"

USelvaHealthComponent::USelvaHealthComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void USelvaHealthComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(USelvaHealthComponent, MaxHealth);
	DOREPLIFETIME(USelvaHealthComponent, Health);
	DOREPLIFETIME(USelvaHealthComponent, bDead);
}

void USelvaHealthComponent::InitHealth(float InMaxHealth)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	MaxHealth = FMath::Max(1.f, InMaxHealth);
	Health = MaxHealth;
	bDead = false;
}

float USelvaHealthComponent::ApplyDamage(float Amount, AActor* DamageCauser)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || bDead || Amount <= 0.f)
	{
		return 0.f;
	}
	const float Applied = FMath::Min(Amount, Health);
	Health -= Applied;
	OnDamaged.Broadcast(Applied, DamageCauser);
	if (Health <= 0.f)
	{
		Health = 0.f;
		bDead = true;
		OnDeath.Broadcast(DamageCauser);
	}
	return Applied;
}

void USelvaHealthComponent::Kill(AActor* Killer)
{
	if (!bDead)
	{
		ApplyDamage(Health + 1.f, Killer);
	}
}

float USelvaHealthComponent::GetZoneMultiplier(FName Bone) const
{
	if (const float* Mult = DamageZones.Find(Bone))
	{
		return *Mult;
	}
	return 1.f;
}

void USelvaHealthComponent::OnRep_Health(float OldHealth)
{
	if (Health < OldHealth)
	{
		OnDamaged.Broadcast(OldHealth - Health, nullptr);
	}
}

void USelvaHealthComponent::OnRep_Dead()
{
	if (bDead)
	{
		OnDeath.Broadcast(nullptr);
	}
}
