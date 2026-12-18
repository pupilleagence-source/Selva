// Selva - flèche tirée à l'arc (serveur, répliquée).
//
// Créée par USelvaCombatComponent (Server_FireArrow) : vitesse et dégâts selon la tension de
// l'arc, trajectoire en cloche (gravité). Le serveur seul décide de l'impact :
//   - créature (pion non joueur, joueur si le tir ami est actif, acteur tagué « SelvaCible ») :
//     dégâts ponctuels (UGameplayStatics::ApplyPointDamage, l'os touché est transmis), la flèche
//     reste plantée ; quand la créature meurt, elle tombe à côté du corps, à ramasser (sauf si elle
//     casse : RecoverChance) ;
//   - décor : la flèche reste plantée là où elle a touché (10 min) ; E dessus la reprend dans le
//     sac (ASelvaCharacter -> USelvaCombatComponent::RequestRecoverArrow). Cassée, elle disparaît.
// Les clients voient le vol par le mouvement répliqué.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaArrow.generated.h"

class USphereComponent;
class UStaticMeshComponent;
class UProjectileMovementComponent;

UCLASS()
class SELVA_API ASelvaArrow : public AActor
{
	GENERATED_BODY()

public:
	ASelvaArrow();

	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Serveur : lance la flèche (vitesse en cm/s). */
	void Launch(const FVector& Direction, float Speed, float InDamage, FName InItemId, float InRecoverChance);

	/**
	 * Serveur, avant Launch : harpon (USelvaEquipmentComponent). Plus lourd (gravité), plus long,
	 * jamais perdu : il retombe à ramasser même après une créature touchée ou un vol dans le vide.
	 */
	void MakeHarpoon();

	virtual void LifeSpanExpired() override;

	/** Vrai si cet acteur peut être blessé par un joueur (créature, mannequin ; autre joueur si tir ami). */
	static bool IsCombatTarget(const AActor* Target, const AActor* Attacker, bool bFriendlyFire);

	/** Vrai si la cible est à terre (mannequin tombé, mutant, animal ou joueur mort, détruite). */
	static bool IsTargetDown(const AActor* Target);

	/** Plantée dans le décor : E la reprend. */
	bool IsRecoverable() const { return bStuck && !ItemId.IsNone(); }

	/** Serveur : la flèche plantée retourne dans le sac de By. Renvoie false si le sac est plein. */
	bool ServerRecover(APawn* By);

	/** Serveur : regarde si la créature où elle est plantée est morte (elle tombe alors au sol). */
	void ServerCheckHost();

	/** Serveur, tests : impact immédiat comme si le vol s'arrêtait sur Hit. */
	void ServerStopForTest(const FHitResult& Hit) { HandleStop(Hit); }

	FName GetItemId() const { return ItemId; }

protected:
	UPROPERTY(VisibleAnywhere, Category = "Selva|Combat")
	TObjectPtr<USphereComponent> Collision;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Combat")
	TObjectPtr<UStaticMeshComponent> Shaft;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Combat")
	TObjectPtr<UStaticMeshComponent> Tip;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Combat")
	TObjectPtr<UProjectileMovementComponent> Movement;

	/** Vitesse de départ, répliquée : chaque client simule le vol lui-même (fluide). */
	UPROPERTY(ReplicatedUsing = OnRep_Launch)
	FVector_NetQuantize10 LaunchVelocity;

	/** Flèche ou flèche en os (couleur de la pointe, objet ramassé). */
	UPROPERTY(Replicated)
	FName ItemId;

	/** Plantée dans le décor (répliqué : la visée du joueur la trouve pour la reprendre). */
	UPROPERTY(ReplicatedUsing = OnRep_Stuck)
	bool bStuck = false;

	UFUNCTION()
	void OnRep_Launch();

	UFUNCTION()
	void OnRep_Stuck();

private:
	UFUNCTION()
	void HandleStop(const FHitResult& Hit);

	float Damage = 30.f;
	float RecoverChance = 0.75f;
	bool bDone = false;
	/** Harpon : toujours rendu (pickup au point d'arrêt). */
	bool bAlwaysRecover = false;
	void DropRecoverable(const FVector& Spot);
	/** Plantée dans une créature : surveille sa mort. */
	FTimerHandle HostTimer;
};
