// Selva - personnage ennemi de base (mutants, plus tard clans et animaux), répliqué.
//
// Réseau : l'hôte a l'autorité. L'IA (ASelvaEnemyAIController) n'existe que sur l'hôte ; les
// clients reçoivent le mouvement (UCharacterMovementComponent, lissage réseau), l'état court
// StateTag (animation), un compteur d'attaques (le geste de frappe) et la vie (USelvaHealthComponent).
//
// Apparence provisoire : mannequin Epic (plugin MoverExamples) teinté d'une couleur unie,
// racines en cylindres attachés aux os, lampe frontale (spot sans ombre), os cachés et formes
// simples de la fiche (main à yeux du Veilleur, sourire du Souriant). Aucun asset externe.
// Lot 2 : état Frozen (figé) = animation arrêtée ; les formes ont une pose « figée » (doigts qui
// se referment un par un) jouée chez tous les joueurs à partir de l'état répliqué.
//
// Les coups des joueurs arrivent par UGameplayStatics::ApplyDamage / ApplyPointDamage (l'os touché
// d'un ApplyPointDamage applique le multiplicateur de zone de la fiche).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "GameplayTagContainer.h"
#include "SelvaEnemyCharacter.generated.h"

class UAnimSequenceBase;
class UBlendSpace;
class USelvaEnemyArchetype;
class USelvaHealthComponent;
class USpotLightComponent;
class UStaticMeshComponent;

UCLASS()
class SELVA_API ASelvaEnemyCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	ASelvaEnemyCharacter();

	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual float TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	/** Fiche du type (l'asset donné, sinon le Greffé défini en code). */
	UFUNCTION(BlueprintPure, Category = "Selva|Ennemi")
	USelvaEnemyArchetype* GetArchetype() const;

	/** Serveur, avant ou juste après l'apparition : choisit le type (null = Greffé par défaut). */
	void SetArchetype(USelvaEnemyArchetype* InArchetype);

	/** Mutants sensibles au regard (Souriant) : les joueurs signalent s'ils le voient. */
	bool IsGazeSensitive() const;

	USelvaHealthComponent* GetHealth() const { return Health; }

	// --- Bestiaire (Entrelacs, Souche) ---
	/** Bras encore là (Souche). */
	int32 GetArmsLeft() const { return ArmsLeft; }
	/** Champignons intacts : les coups libèrent des spores. */
	bool HasLiveFungus() const;
	/** Serveur : le feu (torche, flamme) brûle les champignons, plus de spores. */
	void BurnFungus(const AActor* By);
	bool IsDead() const;
	bool IsImpressive() const;

	/** État court répliqué (Selva.AI.State.*). Serveur : SetStateTag ; tous : GetStateTag. */
	const FGameplayTag& GetStateTag() const { return StateTag; }
	void SetStateTag(const FGameplayTag& NewTag);

	/** Serveur : lance le geste de frappe chez tout le monde (le contrôleur gère l'impact). */
	void PlayAttack();

	/** Point d'apparition (centre de la zone de rôde). */
	FVector GetHomeLocation() const { return HomeLocation; }

	/**
	 * Serveur : fait apparaître Count ennemis posés au sol, à une distance comprise entre MinDistance
	 * et MaxDistance autour de Center. Renvoie le nombre réellement apparu.
	 */
	static int32 SpawnGroup(UWorld* World, const FVector& Center, int32 Count, USelvaEnemyArchetype* Archetype = nullptr,
		float MinDistance = 1500.f, float MaxDistance = 2500.f, TArray<ASelvaEnemyCharacter*>* OutSpawned = nullptr);

protected:
	UPROPERTY(VisibleAnywhere, Category = "Selva|Ennemi") TObjectPtr<USelvaHealthComponent> Health;
	UPROPERTY(VisibleAnywhere, Category = "Selva|Ennemi") TObjectPtr<USpotLightComponent> HeadLamp;
	UPROPERTY(VisibleAnywhere, Category = "Selva|Ennemi") TObjectPtr<UStaticMeshComponent> HeadLampHousing;
	/** Diffusion du faisceau dans le brouillard, à distance (atténuée près de la caméra). */
	UPROPERTY(EditAnywhere, Category = "Selva|Ennemi") float HeadLampScattering = 0.3f;

	/** Fiche du type (asset). Vide : Greffé par défaut défini en code. Répliquée pour l'apparence. */
	UPROPERTY(EditAnywhere, ReplicatedUsing = OnRep_Archetype, Category = "Selva|Ennemi")
	TObjectPtr<USelvaEnemyArchetype> ArchetypeAsset;

	/** Fiche définie en code (« veilleur », « souriant »...), désignée par son nom sur le réseau. */
	UPROPERTY(EditAnywhere, ReplicatedUsing = OnRep_Archetype, Category = "Selva|Ennemi")
	FName ArchetypeId;

	UPROPERTY(ReplicatedUsing = OnRep_StateTag, VisibleInstanceOnly, Category = "Selva|Ennemi")
	FGameplayTag StateTag;

	/** Incrémenté à chaque frappe ; les clients jouent le geste quand il change. */
	UPROPERTY(ReplicatedUsing = OnRep_AttackSerial)
	uint8 AttackSerial = 0;

	/** Bras restants (Souche) et champignons brûlés : répliqués pour l'apparence. */
	UPROPERTY(ReplicatedUsing = OnRep_Parts) uint8 ArmsLeft = 0;
	UPROPERTY(ReplicatedUsing = OnRep_Parts) bool bFungusBurnt = false;
	UFUNCTION() void OnRep_Parts();

	UFUNCTION() void OnRep_Archetype();
	UFUNCTION() void OnRep_StateTag(const FGameplayTag& OldTag);
	UFUNCTION() void OnRep_AttackSerial();

	UFUNCTION() void HandleDeath(AActor* Killer);
	UFUNCTION() void HandleDamaged(float Amount, AActor* DamageCauser);

private:
	/** Atténue la lampe frontale près de la caméra locale (pas d'auréole à bout portant). */
	void UpdateHeadLampForView();

	/** Applique la fiche : vie (serveur), vitesse, taille, couleurs, racines, lampe (tous). */
	void ApplyArchetype();
	void BuildVisuals();
	void UpdateAnimation();
	void PlayStateSound(const FGameplayTag& Tag);
	void UpdateFrozenPose(float DeltaSeconds);
	/** Bras coupés cachés, champignons noircis. */
	void UpdatePartVisuals();
	/** Serveur : nuage de spores ; la Souche réveille les mutants proches et les envoie sur l'agresseur. */
	void ReleaseSpores(AActor* Aggressor);
	float ArmRegrowLeft = 0.f;
	double LastSporeTime = -1000.0;

	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> RootMeshes;
	/** Pivots des formes de la fiche (même ordre que Shapes). */
	UPROPERTY(Transient) TArray<TObjectPtr<USceneComponent>> ShapePivots;
	UPROPERTY(Transient) TObjectPtr<UBlendSpace> LocomotionBlendSpace;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> AttackAnim;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> DeathAnim;

	enum class EAnimMode : uint8 { None, Locomotion, Attack, Death };
	EAnimMode AnimMode = EAnimMode::None;
	float AttackAnimTimeLeft = 0.f;
	/** Temps passé figé (positif) ou depuis la fin du figement (pose qui se rouvre). */
	float FrozenPoseTime = 0.f;
	bool bAnimPaused = false;
	FVector HomeLocation = FVector::ZeroVector;
	bool bVisualsBuilt = false;
	bool bDeathHandled = false;
};
