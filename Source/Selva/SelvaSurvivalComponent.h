// Selva - statistiques de survie du joueur : vie, faim, soif, sommeil, endurance.
//
// Réseau : le serveur a l'autorité. Il fait évoluer les valeurs (Tick serveur) et les réplique
// au propriétaire et aux autres (COND_None : la vie des coéquipiers peut s'afficher).
// Les autres systèmes appellent les fonctions serveur Eat / Drink / Heal / Sleep / ConsumeStamina.
//
// Règles (valeurs par défaut, réglables dans un Blueprint enfant du personnage) :
//   Faim  100 -> 0 en ~40 min, Soif 100 -> 0 en ~25 min (sprint : x2).
//   Faim ou soif à 0 : perte de vie continue (1 et 1,5 PV/s, cumulables).
//   Sommeil 100 -> 0 en ~60 min (un cycle jour-nuit et demi) ; dormir sur un couchage le remplit.
//   À 0 : l'endurance revient deux fois moins vite. Les compagnons IA n'ont pas besoin de dormir.
//   Régénération naturelle : toute la barre de vie en FullRegenSeconds (60 s) quand faim, soif et
//   sommeil sont bons (au moins 50 %). Chaque besoin compte pour un tiers : sous 50 % sa part baisse,
//   sous 15 % elle est nulle (les trois bas : plus de régénération). Rien pendant
//   RegenDelayAfterDamage (5 s) après un coup, ni quand la faim ou la soif est à 0.
//   Endurance : sprint 15/s, coup de hache 8 ; récupère 20/s après 1 s sans effort.
//   Endurance vide : sprint coupé jusqu'à remonter à 20 (pas de sprint en boucle).
//   Vie à 0 : mort (bIsDead répliqué, délégué OnDeath) ; les valeurs se figent.
//   Compétences (USelvaSkillsComponent du PlayerState) : Santé (vie max, régénération), Physique
//   (endurance max et récupération) ; relues par le serveur à chaque mise à jour, bonus répliqués.
// Les dégâts génériques du moteur (UGameplayStatics::ApplyDamage) retirent de la vie.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SelvaSurvivalComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSelvaSurvivalDeath, AActor*, DeadActor);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FSelvaSurvivalChanged);

UCLASS(ClassGroup = (Selva), meta = (BlueprintSpawnableComponent))
class SELVA_API USelvaSurvivalComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USelvaSurvivalComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// --- Lecture (client et serveur) ------------------------------------------------------
	UFUNCTION(BlueprintPure, Category = "Selva|Survie") float GetHealth() const { return Health; }
	UFUNCTION(BlueprintPure, Category = "Selva|Survie") float GetHunger() const { return Hunger; }
	UFUNCTION(BlueprintPure, Category = "Selva|Survie") float GetThirst() const { return Thirst; }
	UFUNCTION(BlueprintPure, Category = "Selva|Survie") float GetStamina() const { return Stamina; }
	UFUNCTION(BlueprintPure, Category = "Selva|Survie") float GetRest() const { return Rest; }
	UFUNCTION(BlueprintPure, Category = "Selva|Survie") bool IsDead() const { return bIsDead; }
	UFUNCTION(BlueprintPure, Category = "Selva|Survie") bool IsSprinting() const { return bSprinting; }
	/** Maximums réels (compétences comprises). */
	float GetMaxHealth() const { return MaxHealth + HealthBonus; }
	float GetMaxStamina() const { return MaxStamina * StaminaFactor; }
	/** Fractions 0..1 pour le HUD. */
	float GetHealthPct() const { return GetMaxHealth() > 0.f ? Health / GetMaxHealth() : 0.f; }
	float GetHungerPct() const { return MaxHunger > 0.f ? Hunger / MaxHunger : 0.f; }
	float GetThirstPct() const { return MaxThirst > 0.f ? Thirst / MaxThirst : 0.f; }
	float GetStaminaPct() const { return GetMaxStamina() > 0.f ? Stamina / GetMaxStamina() : 0.f; }
	float GetRestPct() const { return MaxRest > 0.f ? Rest / MaxRest : 0.f; }
	/** Faux pour un compagnon IA (pas de sommeil). */
	bool TracksRest() const { return bTracksRest; }

	/** Part d'un besoin (0..1) : 1 au-dessus de NeedOkPct, 0 sous NeedLowPct. */
	float GetNeedFactor(float Pct) const;
	/** Part de la régénération permise par les besoins (0..1) : un tiers par besoin. */
	float GetNeedsRegenFactor() const;
	/** Vie rendue par seconde en ce moment (0 si blessé récemment, affamé, assoiffé, pleine ou mort). */
	float GetCurrentRegenRate() const;
	/** Vie rendue par seconde si rien ne l'empêchait (besoins et compétence compris). */
	float GetRegenRateIgnoringDelay() const;
	/** Blessé il y a moins de RegenDelayAfterDamage secondes. */
	bool IsRegenDelayed() const;
	/** Sommeil vide : endurance lente. */
	bool IsExhausted() const { return bTracksRest && Rest <= 0.f; }

	/** Multiplicateur de vitesse à appliquer (sprint actif ou non), même calcul client/serveur. */
	float GetSpeedFactor() const { return bSprinting ? SprintSpeedFactor : 1.f; }

	// --- Serveur uniquement (ignoré ailleurs) ----------------------------------------------
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Survie") void Eat(float Amount);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Survie") void Drink(float Amount);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Survie") void Heal(float Amount);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Survie") void ApplyDamage(float Amount);
	/** Retire de l'endurance si possible. Renvoie false (rien retiré) si l'endurance manque. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Survie") bool ConsumeStamina(float Amount);
	/** Effort en cours sans coût (parade tenue) : l'endurance attend StaminaRegenDelay pour remonter. */
	void DelayStaminaRegen();
	/** Rend de l'endurance (repos sur un couchage). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Survie") void RestoreStamina(float Amount);
	/** Dort (couchage) : le sommeil remonte au plein. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Survie") void Sleep();
	/** Chargement d'une partie : reprend ces valeurs (vivant, vie au moins 1). Sommeil < 0 : plein. */
	void RestoreFromSave(float InHealth, float InHunger, float InThirst, float InStamina, float InRest = -1.f);
	/** Remet tout au maximum (réapparition). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Survie") void ResetStats();
	/** Serveur : relit les compétences (vie max, endurance, régénération). */
	void RefreshSkillBonuses();
	/** Tests : oublie le dernier coup reçu (la régénération reprend tout de suite). */
	void ClearDamageDelay() { LastDamageTime = -100.f; }

	/** Client propriétaire : demande à sprinter ou non (le serveur décide). */
	void RequestSprint(bool bWants);

	UPROPERTY(BlueprintAssignable, Category = "Selva|Survie") FSelvaSurvivalDeath OnDeath;
	/** Appelé quand une valeur répliquée change (client) ou après une mise à jour serveur. */
	UPROPERTY(BlueprintAssignable, Category = "Selva|Survie") FSelvaSurvivalChanged OnStatsChanged;

	// --- Réglages -------------------------------------------------------------------------
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float MaxHealth = 100.f;
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float MaxHunger = 100.f;
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float MaxThirst = 100.f;
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float MaxStamina = 100.f;
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float MaxRest = 100.f;

	/** Perte par seconde. */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float HungerDecay = 100.f / 2400.f;
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float ThirstDecay = 100.f / 1500.f;
	/** Sommeil perdu par seconde (100 en 3600 s, un cycle jour-nuit et demi). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float RestDecay = 100.f / 3600.f;
	/** Multiplicateur de la faim/soif pendant le sprint. */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float SprintDecayFactor = 2.f;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float StarvingDamage = 1.f;
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float DehydratedDamage = 1.5f;

	/** Régénération : toute la vie en tant de secondes quand les trois besoins sont bons. */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float FullRegenSeconds = 60.f;
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float RegenDelayAfterDamage = 5.f;
	/** Au-dessus de cette fraction, le besoin compte en entier ; sous NeedLowPct, plus du tout. */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float NeedOkPct = 0.5f;
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float NeedLowPct = 0.15f;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float SprintStaminaCost = 15.f;
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float StaminaRegen = 20.f;
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float StaminaRegenDelay = 1.f;
	/** Endurance récupérée en moins quand le sommeil est vide. */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float ExhaustedStaminaRegenFactor = 0.5f;
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float SprintResumeStamina = 20.f;
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float SprintSpeedFactor = 1.6f;
	/** Vitesse minimale (cm/s) pour que le sprint compte (immobile = pas de coût). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Survie") float SprintMinSpeed = 50.f;

protected:
	UFUNCTION(Server, Reliable)
	void Server_SetWantsSprint(bool bWants);

	UFUNCTION() void OnRep_Stats();
	UFUNCTION() void OnRep_Dead();

	UFUNCTION()
	void HandleAnyDamage(AActor* DamagedActor, float Damage, const UDamageType* DamageType, AController* InstigatedBy, AActor* DamageCauser);

private:
	bool HasAuth() const;
	void Die();
	/** Heure partagée serveur/clients (GameState), pour le délai de régénération. */
	float GetSharedNow() const;

	UPROPERTY(ReplicatedUsing = OnRep_Stats, VisibleInstanceOnly, Category = "Selva|Survie") float Health = 100.f;
	UPROPERTY(ReplicatedUsing = OnRep_Stats, VisibleInstanceOnly, Category = "Selva|Survie") float Hunger = 100.f;
	UPROPERTY(ReplicatedUsing = OnRep_Stats, VisibleInstanceOnly, Category = "Selva|Survie") float Thirst = 100.f;
	UPROPERTY(ReplicatedUsing = OnRep_Stats, VisibleInstanceOnly, Category = "Selva|Survie") float Stamina = 100.f;
	UPROPERTY(ReplicatedUsing = OnRep_Stats, VisibleInstanceOnly, Category = "Selva|Survie") float Rest = 100.f;
	UPROPERTY(ReplicatedUsing = OnRep_Dead, VisibleInstanceOnly, Category = "Selva|Survie") bool bIsDead = false;
	/** Sprint effectif décidé par le serveur ; répliqué pour que le client calcule la même vitesse. */
	UPROPERTY(Replicated, VisibleInstanceOnly, Category = "Selva|Survie") bool bSprinting = false;
	/** Bonus des compétences (Santé, Physique), répliqués pour les jauges. */
	UPROPERTY(ReplicatedUsing = OnRep_Stats, VisibleInstanceOnly, Category = "Selva|Survie") float HealthBonus = 0.f;
	UPROPERTY(ReplicatedUsing = OnRep_Stats, VisibleInstanceOnly, Category = "Selva|Survie") float StaminaFactor = 1.f;
	UPROPERTY(Replicated, VisibleInstanceOnly, Category = "Selva|Survie") float RegenSkillFactor = 1.f;
	/** Heure partagée (GetSharedNow) du dernier coup reçu, répliquée : le HUD sait si la vie remonte. */
	UPROPERTY(Replicated) float LastDamageTime = -100.f;
	/** Faux pour un compagnon IA : pas de besoin de sommeil. Répliqué pour le HUD. */
	UPROPERTY(Replicated) bool bTracksRest = true;

	bool bWantsSprint = false;
	bool bSprintLocked = false;
	float LastStaminaUseTime = -100.f;
};
