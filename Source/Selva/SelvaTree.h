// Selva - arbre abattable (prototype S0), répliqué.
//
// Flux réseau (l'hôte a l'autorité) :
//   1. Le client vise l'arbre et clique : trace locale -> RPC serveur (ASelvaCharacter::Server_ChopTree).
//   2. Le serveur valide (portée, cadence) et appelle ApplyChop : la vie baisse (répliquée),
//      et un multicast joue la secousse + le son chez tout le monde.
//   3. À 0 PV : le serveur fixe bFelled + FallYaw (répliqués). Chaque machine anime la chute
//      localement (rotation autour du pied), puis le serveur fait apparaître 3 bûches et détruit l'arbre.
//
// Visuel provisoire : tronc cylindre brun + feuillage en sphères (feuillu) ou cônes (conifère).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaTree.generated.h"

class ASelvaLog;
class USceneComponent;
class USoundBase;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

UCLASS()
class SELVA_API ASelvaTree : public AActor
{
	GENERATED_BODY()

public:
	ASelvaTree();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Serveur uniquement : inflige un coup venant de InstigatorLocation. */
	void ApplyChop(float Damage, const FVector& InstigatorLocation);

	bool IsFelled() const { return bFelled; }

	/** Serveur, chargement d'une partie : vie d'un arbre entamé (au moins 1, l'arbre reste debout). */
	void SetHealthFromSave(float NewHealth);
	float GetHealth() const { return Health; }
	float GetMaxHealth() const { return MaxHealth; }

	// --- Forme (modifiable par arbre dans l'éditeur) -------------------------------------

	/** Hauteur du tronc en cm (avant l'échelle de l'acteur). */
	UPROPERTY(EditAnywhere, ReplicatedUsing = OnRep_Shape, Category = "Selva|Arbre|Forme", meta = (ClampMin = "100"))
	float TrunkHeight = 650.f;

	/** Rayon du tronc en cm. */
	UPROPERTY(EditAnywhere, ReplicatedUsing = OnRep_Shape, Category = "Selva|Arbre|Forme", meta = (ClampMin = "5"))
	float TrunkRadius = 28.f;

	/** Conifère (cônes empilés) ou feuillu (boules). */
	UPROPERTY(EditAnywhere, Category = "Selva|Arbre|Forme")
	bool bConifer = false;

	/** Graine de variation (taille et position des feuillages, teinte). */
	UPROPERTY(EditAnywhere, Category = "Selva|Arbre|Forme")
	int32 Seed = 0;

	// --- Modèle 3D (optionnel) -----------------------------------------------------------

	/**
	 * Vrai modèle d'arbre. S'il est renseigné, il remplace le visuel provisoire : le cylindre du
	 * tronc devient invisible et ne sert plus que de collision (visée, joueurs), le feuillage en
	 * formes simples est masqué. TrunkRadius / TrunkHeight règlent alors la collision.
	 */
	UPROPERTY(EditAnywhere, ReplicatedUsing = OnRep_Shape, Category = "Selva|Arbre|Modèle")
	TObjectPtr<UStaticMesh> ModelMesh;

	/** Matériaux du modèle à la place des siens (arbre de la carte remplacé : ceux de ses instances). */
	UPROPERTY(EditAnywhere, ReplicatedUsing = OnRep_Shape, Category = "Selva|Arbre|Modèle")
	TArray<TObjectPtr<UMaterialInterface>> ModelMaterials;

	/** Échelle du modèle (les arbres du pack font ~20 m). */
	UPROPERTY(EditAnywhere, ReplicatedUsing = OnRep_Shape, Category = "Selva|Arbre|Modèle", meta = (ClampMin = "0.05"))
	float ModelScale = 1.f;

	/** Rotation du modèle autour de la verticale (degrés), pour varier les silhouettes. */
	UPROPERTY(EditAnywhere, ReplicatedUsing = OnRep_Shape, Category = "Selva|Arbre|Modèle")
	float ModelYaw = 0.f;

	/** Décalage vertical du modèle, en unités du modèle (pour un modèle dont l'origine n'est pas au pied). */
	UPROPERTY(EditAnywhere, Category = "Selva|Arbre|Modèle")
	float ModelZOffset = 0.f;

	// --- Gameplay ---------------------------------------------------------------------

	UPROPERTY(EditAnywhere, Replicated, Category = "Selva|Arbre", meta = (ClampMin = "1"))
	float MaxHealth = 100.f;

	/** Nombre de bûches laissées à l'abattage. */
	UPROPERTY(EditAnywhere, Category = "Selva|Arbre", meta = (ClampMin = "0", ClampMax = "10"))
	int32 LogsOnFell = 3;

	/** Durée de la chute (s). */
	UPROPERTY(EditAnywhere, Category = "Selva|Arbre", meta = (ClampMin = "0.2"))
	float FallDuration = 1.6f;

	/** Temps au sol avant de disparaître (s). */
	UPROPERTY(EditAnywhere, Category = "Selva|Arbre", meta = (ClampMin = "0"))
	float LieOnGroundDuration = 1.2f;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Arbre")
	TSubclassOf<ASelvaLog> LogClass;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Selva|Arbre")
	TObjectPtr<USceneComponent> Pivot;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Arbre")
	TObjectPtr<UStaticMeshComponent> Trunk;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Arbre")
	TArray<TObjectPtr<UStaticMeshComponent>> Foliage;

	/** Vrai modèle (purement visuel, sans collision). */
	UPROPERTY(VisibleAnywhere, Category = "Selva|Arbre")
	TObjectPtr<UStaticMeshComponent> Model;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Arbre|Son")
	TObjectPtr<USoundBase> ChopSound;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Arbre|Son")
	TObjectPtr<USoundBase> FallSound;

	UPROPERTY(Replicated, VisibleInstanceOnly, Category = "Selva|Arbre")
	float Health = 100.f;

	UPROPERTY(ReplicatedUsing = OnRep_Felled, VisibleInstanceOnly, Category = "Selva|Arbre")
	bool bFelled = false;

	/** Direction de chute (lacet, degrés), choisie par le serveur à l'opposé du dernier coup. */
	UPROPERTY(Replicated)
	float FallYaw = 0.f;

	UFUNCTION()
	void OnRep_Felled();

	UFUNCTION()
	void OnRep_Shape();

	/** Secousse + son chez tout le monde (purement cosmétique, donc non fiable). */
	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_OnChopped();

private:
	friend struct FSelvaFoliageTestAccess;

	void RebuildShape();
	void StartFall(bool bPlaySound = true);
	/** La chute a commencé pendant la partie : son d'impact au sol à la fin. */
	bool bFallAudible = false;
	void FinishFall(); // serveur

	FQuat StandingRotation = FQuat::Identity;
	float ShakeTimeLeft = 0.f;
	float FallAlpha = -1.f; // < 0 : pas en chute
	float LastChopServerTime = -100.f;
	FTimerHandle FinishTimer;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> SphereMesh;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> ConeMesh;
};
