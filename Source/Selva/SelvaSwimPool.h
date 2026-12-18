// Selva - bassin d'essai de la nage (carte L_TestNage, suite nagetest).
//
// Formes provisoires du moteur, origine au niveau du sol, eau de 3 m (surface à 3,10 m) :
//   +X : berge haute de 80 cm au-dessus de l'eau, épaisse (on s'y hisse), rampe extérieure.
//   -X : plage en pente douce (on reprend pied en nageant vers elle), terrasse, rampe extérieure.
//   +Y : mur haut de 2,10 m au-dessus de l'eau (on ne peut pas s'y hisser).
//   -Y : rebord bas de 50 cm au-dessus de l'eau (on s'y hisse aussi).
// L'eau (ASelvaWaterZone) est posée par le serveur au début de la partie ; l'acteur est répliqué
// pour qu'un bassin posé en cours de partie existe aussi chez les invités.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaSwimPool.generated.h"

class ASelvaWaterZone;
class UStaticMeshComponent;

UCLASS()
class SELVA_API ASelvaSwimPool : public AActor
{
	GENERATED_BODY()

public:
	ASelvaSwimPool();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// Dimensions (repère de l'acteur, cm).
	static constexpr float InnerX = 1000.f;
	static constexpr float InnerY = 700.f;
	static constexpr float FloorTop = 10.f;
	static constexpr float WaterTop = 310.f;
	static constexpr float BankTop = 390.f;     // +X
	static constexpr float HighWallTop = 520.f; // +Y
	static constexpr float LowLedgeTop = 360.f; // -Y
	static constexpr float BeachTop = 330.f;    // -X, terrasse
	static constexpr float BeachBottomX = -200.f;

	/** Surface de l'eau (monde). */
	float GetWaterSurfaceZ() const { return GetActorLocation().Z + WaterTop; }
	/** Point du repère du bassin vers le monde. */
	FVector ToWorld(const FVector& Local) const { return GetActorTransform().TransformPosition(Local); }
	float ToWorldYaw(float LocalYaw) const { return GetActorRotation().Yaw + LocalYaw; }

	ASelvaWaterZone* GetWater() const { return Water.Get(); }

	/** Serveur : pose un bassin (Location = coin du sol, au centre du bassin). */
	static ASelvaSwimPool* Spawn(UWorld* World, const FVector& Location, float Yaw);

protected:
	UStaticMeshComponent* AddBlock(const TCHAR* Name, const FVector& Center, const FVector& Size, const FRotator& Rotation, const FLinearColor& Color);

	UPROPERTY(VisibleAnywhere, Category = "Selva|Nage")
	TArray<TObjectPtr<UStaticMeshComponent>> Blocks;

	/** Surface visible (translucide), dessus et dessous. */
	UPROPERTY(VisibleAnywhere, Category = "Selva|Nage")
	TObjectPtr<UStaticMeshComponent> SurfaceTop;
	UPROPERTY(VisibleAnywhere, Category = "Selva|Nage")
	TObjectPtr<UStaticMeshComponent> SurfaceBottom;

	TWeakObjectPtr<ASelvaWaterZone> Water;
	bool bColorsApplied = false;
};
