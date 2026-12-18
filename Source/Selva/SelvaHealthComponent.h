// Selva - vie des ennemis et des animaux (le joueur garde USelvaSurvivalComponent).
//
// Réseau : le serveur a l'autorité ; Health et bDead sont répliqués à tous (barre de vie,
// animation de mort). Les dégâts arrivent par ApplyDamage (le propriétaire applique d'abord
// le multiplicateur de zone, voir GetZoneMultiplier).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SelvaHealthComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSelvaHealthDamaged, float, Amount, AActor*, DamageCauser);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSelvaHealthDeath, AActor*, Killer);

UCLASS(ClassGroup = (Selva), meta = (BlueprintSpawnableComponent))
class SELVA_API USelvaHealthComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USelvaHealthComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintPure, Category = "Selva|Vie") float GetHealth() const { return Health; }
	UFUNCTION(BlueprintPure, Category = "Selva|Vie") float GetMaxHealth() const { return MaxHealth; }
	UFUNCTION(BlueprintPure, Category = "Selva|Vie") float GetHealthPct() const { return MaxHealth > 0.f ? Health / MaxHealth : 0.f; }
	UFUNCTION(BlueprintPure, Category = "Selva|Vie") bool IsDead() const { return bDead; }

	/** Serveur : fixe la vie maximale et remet la vie au plein. */
	void InitHealth(float InMaxHealth);

	/** Serveur : retire de la vie (déjà multipliée par la zone). Renvoie les dégâts réellement appliqués. */
	float ApplyDamage(float Amount, AActor* DamageCauser);

	/** Serveur : tue immédiatement (commandes de test). */
	void Kill(AActor* Killer = nullptr);

	/** Multiplicateur de dégâts pour l'os touché (1 si l'os n'est pas une zone). */
	float GetZoneMultiplier(FName Bone) const;

	/** Zones de dégâts : os -> multiplicateur (copiées depuis la fiche du type). */
	UPROPERTY(EditAnywhere, Category = "Selva|Vie") TMap<FName, float> DamageZones;

	/** Serveur et clients (via réplication). */
	UPROPERTY(BlueprintAssignable, Category = "Selva|Vie") FSelvaHealthDamaged OnDamaged;
	UPROPERTY(BlueprintAssignable, Category = "Selva|Vie") FSelvaHealthDeath OnDeath;

protected:
	UFUNCTION() void OnRep_Health(float OldHealth);
	UFUNCTION() void OnRep_Dead();

private:
	UPROPERTY(Replicated, VisibleInstanceOnly, Category = "Selva|Vie") float MaxHealth = 100.f;
	UPROPERTY(ReplicatedUsing = OnRep_Health, VisibleInstanceOnly, Category = "Selva|Vie") float Health = 100.f;
	UPROPERTY(ReplicatedUsing = OnRep_Dead, VisibleInstanceOnly, Category = "Selva|Vie") bool bDead = false;
};
