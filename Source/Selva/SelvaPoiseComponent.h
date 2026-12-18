// Selva - équilibre (poise) et réactions aux coups : joueurs, mutants, animaux.
//
// Chaque coup reçu retire de l'équilibre (les dégâts, x1,8 pour un coup chargé, voir
// USelvaHeavyDamageType). Tant qu'il en reste, la créature bronche à peine (« flinch », 0,2 s) ;
// à zéro, elle vacille (« stagger », 0,9 s) : elle ne frappe plus et ne bouge plus, puis l'équilibre
// revient au plein. Sans coup reçu pendant 2 s, l'équilibre remonte.
//
// Réseau : le serveur décide (ServerApplyHit). La réaction est répliquée à tous (compteur + sorte +
// direction) ; chez le joueur touché, une petite secousse de la vue (provisoire, en attendant un
// vrai UCameraShake) et le délégué OnHitReaction pour brancher animations, sons, effets.
// Le recul (coup chargé) est un LaunchCharacter du serveur (ApplyKnockback).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SelvaPoiseComponent.generated.h"

struct FDamageEvent;

UENUM(BlueprintType)
enum class ESelvaHitReaction : uint8
{
	None    UMETA(DisplayName = "Aucune"),
	Flinch  UMETA(DisplayName = "Bronche"),
	Stagger UMETA(DisplayName = "Vacille"),
	Blocked UMETA(DisplayName = "Paré"),
	GuardBreak UMETA(DisplayName = "Garde brisée"),
};

USTRUCT()
struct FSelvaHitReactionRep
{
	GENERATED_BODY()

	/** Incrémenté à chaque réaction : force la réplication même pour deux réactions identiques. */
	UPROPERTY()
	uint8 Count = 0;

	UPROPERTY()
	ESelvaHitReaction Kind = ESelvaHitReaction::None;

	/** Direction du coup (de l'attaquant vers la cible). */
	UPROPERTY()
	FVector_NetQuantizeNormal Direction = FVector::ForwardVector;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSelvaHitReactionEvent, ESelvaHitReaction, Reaction, FVector, Direction);

UCLASS(ClassGroup = (Selva), meta = (BlueprintSpawnableComponent))
class SELVA_API USelvaPoiseComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USelvaPoiseComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Serveur : un coup retire PoiseDamage d'équilibre. Renvoie la réaction (Flinch ou Stagger). */
	ESelvaHitReaction ServerApplyHit(float PoiseDamage, const FVector& Direction);

	/** Serveur : depuis un TakeDamage (dégâts déjà appliqués, coup chargé selon le type de dégâts). */
	ESelvaHitReaction ServerApplyFromDamage(float Damage, const FDamageEvent& DamageEvent, const AActor* Causer);

	/** Serveur : réaction sans perte d'équilibre (parade, garde brisée), répliquée comme les autres. */
	void ServerPlayReaction(ESelvaHitReaction Kind, const FVector& Direction, float StaggerSeconds = 0.f);

	/** Serveur : recul d'un ACharacter (coup chargé). Strength en cm/s. */
	static void ApplyKnockback(AActor* Target, const FVector& Direction, float Strength);

	/** Serveur : remet l'équilibre au plein et arrête le vacillement (tests, réapparition). */
	void ServerReset();

	bool IsStaggered() const { return bStaggered; }
	float GetPoise() const { return Poise; }
	float GetMaxPoise() const { return MaxPoise; }
	ESelvaHitReaction GetLastReaction() const { return Reaction.Kind; }
	/** Temps du monde (local) de la dernière réaction reçue ici, pour le HUD. */
	float GetLastReactionTime() const { return LastReactionLocalTime; }

	/** Serveur et clients : à brancher sur animations, sons et secousses de caméra. */
	UPROPERTY(BlueprintAssignable, Category = "Selva|Combat")
	FSelvaHitReactionEvent OnHitReaction;

	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Équilibre", meta = (ClampMin = "1"))
	float MaxPoise = 30.f;

	/** Équilibre rendu par seconde, après RegenDelay sans coup. */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Équilibre")
	float RegenRate = 15.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Équilibre")
	float RegenDelay = 2.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Équilibre")
	float StaggerDuration = 0.9f;

	/** Secousse de la vue du joueur touché (degrés de tangage, provisoire). */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Équilibre")
	float FlinchViewKick = 1.2f;

	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Équilibre")
	float StaggerViewKick = 4.f;

protected:
	UFUNCTION()
	void OnRep_Reaction();

	UPROPERTY(ReplicatedUsing = OnRep_Reaction)
	FSelvaHitReactionRep Reaction;

	UPROPERTY(Replicated)
	bool bStaggered = false;

private:
	void LocalFeedback();

	float Poise = 30.f;
	float LastHitServerTime = -100.f;
	float StaggerEndServerTime = -1.f;
	float LastReactionLocalTime = -100.f;
	bool bInitialized = false;
};
