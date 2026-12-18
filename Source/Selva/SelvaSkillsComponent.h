// Selva - expérience, niveaux et arbre de compétences d'un personnage (specs/vie-competences.md).
//
// Porté par le PlayerState (ASelvaPlayerState) : il survit à la mort du pion et suit le joueur ou le
// compagnon IA. Le serveur a l'autorité ; l'expérience et les rangs sont répliqués à tous.
//
// Progression : chaque niveau gagné donne 1 point. Passer du niveau N au niveau N+1 demande
// XpPerLevelBase + XpPerLevelStep x (N-1) points d'expérience (100, 150, 200...). Six compétences de
// 5 rangs chacune (30 points, niveau 31 pour tout avoir). Les compagnons IA dépensent leurs points seuls.
//
// Effets par rang (voir les Get...() plus bas) :
//   Vitesse     +3 % de vitesse de déplacement
//   Robustesse  -5 % de dégâts subis (après le gilet)
//   Force       +8 % de dégâts de mêlée et de coupe du bois
//   Physique    +10 % d'endurance maximale et de récupération, +3 kg portés
//   Santé       +10 points de vie maximum, +10 % de régénération
//   Chance      +6 % de chance d'un objet en plus (cueillette, dépeçage) et de ne pas user une munition

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SelvaSkillsComponent.generated.h"

UENUM(BlueprintType)
enum class ESelvaSkill : uint8
{
	Speed,
	Robustness,
	Strength,
	Physique,
	Health,
	Luck,
	Count UMETA(Hidden)
};

UCLASS(ClassGroup = (Selva), meta = (BlueprintSpawnableComponent))
class SELVA_API USelvaSkillsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USelvaSkillsComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	static constexpr int32 NumSkills = static_cast<int32>(ESelvaSkill::Count);
	static constexpr int32 MaxRank = 5;
	static constexpr int32 XpPerLevelBase = 100;
	static constexpr int32 XpPerLevelStep = 50;
	static constexpr int32 MaxLevel = 1 + NumSkills * MaxRank;

	/** Compétences du personnage qui tient ce pion, ce contrôleur ou ce PlayerState (nullptr sinon). */
	static USelvaSkillsComponent* Get(const AActor* PawnControllerOrState);

	// --- Lecture (client et serveur) ------------------------------------------------------
	int32 GetXp() const { return Xp; }
	int32 GetLevel() const { return LevelForXp(Xp); }
	int32 GetRank(ESelvaSkill Skill) const;
	int32 GetSpentPoints() const;
	int32 GetUnspentPoints() const;
	/** Avancée dans le niveau en cours (0..1), expérience dans le niveau et pour le finir. */
	float GetLevelProgress(int32* OutInLevel = nullptr, int32* OutNeeded = nullptr) const;

	/** Expérience totale pour atteindre ce niveau (niveau 1 = 0). */
	static int32 XpForLevel(int32 Level);
	static int32 LevelForXp(int32 InXp);

	static FString GetSkillName(ESelvaSkill Skill);
	/** Effet d'un rang, pour l'interface (« +3 % de vitesse par rang »). */
	static FString GetSkillEffect(ESelvaSkill Skill);
	/** Effet total au rang donné (« +9 % de vitesse »). */
	static FString GetSkillTotal(ESelvaSkill Skill, int32 Rank);

	// --- Effets ---------------------------------------------------------------------------
	float GetSpeedFactor() const;        // x vitesse de marche
	float GetDamageTakenFactor() const;  // x dégâts subis
	float GetMeleeFactor() const;        // x dégâts de mêlée et de coupe
	float GetStaminaFactor() const;      // x endurance max et récupération
	float GetCarryBonus() const;         // kg en plus
	float GetHealthBonus() const;        // PV max en plus
	float GetRegenFactor() const;        // x régénération de la vie
	float GetLuckChance() const;         // 0..1

	/** Serveur : tirage de chance (butin en plus, munition gardée). */
	bool RollLuck() const;
	/** Raccourci : tirage pour le personnage de cet acteur (pion, flèche tirée...). Faux sans compétences. */
	static bool RollLuckFor(const AActor* Who);

	// --- Serveur --------------------------------------------------------------------------
	/** Ajoute de l'expérience ; prévient le joueur d'un niveau gagné. */
	void AddXp(int32 Amount, const FString& Reason);
	/**
	 * Donne de l'expérience au personnage responsable de Credit : un pion, son contrôleur, ou un
	 * projectile (son instigateur ou son propriétaire). Ne fait rien côté client ou pour un ennemi.
	 */
	static void GrantXp(const AActor* Credit, int32 Amount, const FString& Reason);
	/** Dépense un point. Renvoie un message d'erreur (vide si fait). */
	FString SpendPoint(ESelvaSkill Skill);
	/** Chargement d'une partie / passage de carte. */
	void RestoreFromSave(int32 InXp, const TArray<int32>& InRanks);
	void ResetAll();

	/** Client propriétaire : demande à dépenser un point. */
	UFUNCTION(Server, Reliable)
	void Server_SpendPoint(ESelvaSkill Skill);

	/** Commandes de test : Selva skills | xp N | skill nom | skillreset | skilltest. */
	static bool HandleDebugCommand(APawn* Caller, const TArray<FString>& Parts);

	/** Changement reçu (client) ou fait (serveur) : le pion recalcule sa vitesse, la vie max suit. */
	DECLARE_MULTICAST_DELEGATE(FSelvaSkillsChanged);
	FSelvaSkillsChanged OnSkillsChanged;

protected:
	UFUNCTION()
	void OnRep_Skills();

	UFUNCTION(Client, Reliable)
	void Client_Notice(const FString& Text, bool bLevelUp);

private:
	bool HasAuth() const;
	void AutoSpend();
	void Changed();

	UPROPERTY(ReplicatedUsing = OnRep_Skills, VisibleInstanceOnly, Category = "Selva|Compétences")
	int32 Xp = 0;

	UPROPERTY(ReplicatedUsing = OnRep_Skills, VisibleInstanceOnly, Category = "Selva|Compétences")
	TArray<uint8> Ranks;
};
