// Selva - mannequin d'entraînement : cible pour essayer les armes (serveur, répliqué).
//
// Un poteau, un sac de paille, une tête. Il encaisse les coups et les flèches comme une créature
// (tag « SelvaCible »), compte les dégâts, vacille à chaque coup et tombe à 0 PV, puis se relève
// après quelques secondes. Commande de test : « Selva dummy » le pose devant soi.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaTrainingDummy.generated.h"

class UStaticMeshComponent;

UCLASS()
class SELVA_API ASelvaTrainingDummy : public AActor
{
	GENERATED_BODY()

public:
	ASelvaTrainingDummy();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual float TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	UPROPERTY(EditAnywhere, Category = "Selva|Combat", meta = (ClampMin = "1"))
	float MaxHealth = 150.f;

	/** Temps avant de se relever après être tombé (s). */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat")
	float RespawnDelay = 4.f;

	float GetHealth() const { return Health; }
	float GetTotalDamage() const { return TotalDamage; }
	int32 GetHits() const { return Hits; }
	bool IsDown() const { return Health <= 0.f; }

	/** Serveur : remet à zéro (test). */
	void ResetDummy();

protected:
	UPROPERTY(VisibleAnywhere, Category = "Selva|Combat")
	TObjectPtr<UStaticMeshComponent> Post;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Combat")
	TObjectPtr<UStaticMeshComponent> Body;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Combat")
	TObjectPtr<UStaticMeshComponent> Head;

	UPROPERTY(ReplicatedUsing = OnRep_Hits)
	int32 Hits = 0;

	UPROPERTY(Replicated)
	float Health = 150.f;

	UPROPERTY(Replicated)
	float TotalDamage = 0.f;

	/** Direction du dernier coup (vacillement). */
	UPROPERTY(Replicated)
	FVector_NetQuantizeNormal LastHitDirection;

	UFUNCTION()
	void OnRep_Hits();

private:
	static constexpr float BodyHeight = 105.f; // centre du sac (cm au-dessus du pied)
	static constexpr float HeadHeight = 157.f;
	float WobbleTime = -1.f;
	FTimerHandle RespawnTimer;
};
