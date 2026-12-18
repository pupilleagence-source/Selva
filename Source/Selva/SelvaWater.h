// Selva - eau où l'on nage, et souffle sous l'eau.
//
//   ASelvaWaterZone      : volume d'eau en boîte (posable en carte ou par code). Le personnage qui le
//                          touche nage (volume de physique « eau », au contact, sans pinceau).
//                          FindWater : l'eau (cette zone ou tout volume d'eau) qui contient un point.
//   USelvaBreathComponent : réserve d'air du joueur (serveur, répliquée au propriétaire pour le HUD).
//                          Tête sous l'eau, l'air baisse ; tête dehors, il remonte vite (tuba : point d'accroche).
//                          Bouteille d'oxygène : 3 min, grande bouteille : 6 min 40, sinon 30 s.
//                          Air à 0 : noyade progressive (3 PV/s, +1 par s, 10 au plus). PullHose : un Noyé arrache le tuyau, l'air
//                          fond cinq fois plus vite le temps de l'étreinte.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/PhysicsVolume.h"
#include "SelvaWater.generated.h"

class UBoxComponent;
class UStaticMeshComponent;

UCLASS()
class SELVA_API ASelvaWaterZone : public APhysicsVolume
{
	GENERATED_BODY()

public:
	ASelvaWaterZone();
	virtual void OnConstruction(const FTransform& Transform) override;

	/** Demi-dimensions de l'eau (cm). L'acteur est au centre ; la surface est en haut de la boîte.
	 *  Répliquées : une eau posée par le serveur a la même taille chez les invités (la nage y est prédite). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_HalfSize, Category = "Selva|Eau")
	FVector HalfSize = FVector(1000.f, 1000.f, 300.f);

	/** Plan bleu-vert provisoire visible (une carte qui a sa propre eau le cache). Répliqué. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_HalfSize, Category = "Selva|Eau")
	bool bShowSurface = true;

	float GetSurfaceZ() const;

	/** Code et tests : une eau de cette taille, centre en Center. */
	static ASelvaWaterZone* Spawn(UWorld* World, const FVector& Center, const FVector& InHalfSize);

	/** L'eau qui contient ce point (Margin : tolérance, cm). Vrai si trouvée ; OutSurfaceZ = sa surface. */
	static bool FindWater(const UWorld* World, const FVector& Point, float Margin, float* OutSurfaceZ = nullptr, FBox* OutBox = nullptr);

	/**
	 * Colonne d'eau au-dessus ou autour de ce point : le point est dans l'emprise (vue de dessus) d'une
	 * eau, entre son fond et MarginAbove au-dessus de sa surface. Sert à la nage (surface, profondeur).
	 * Toutes les eaux comptent (cette zone, l'eau des grottes, tout volume physique « eau »).
	 */
	static bool FindSurface(const UWorld* World, const FVector& Point, float MarginAbove, float& OutSurfaceZ, FBox* OutBox = nullptr);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Selva|Eau")
	TObjectPtr<UBoxComponent> Zone;

	/** Surface visible (plan bleu-vert, forme provisoire). */
	UPROPERTY(VisibleAnywhere, Category = "Selva|Eau")
	TObjectPtr<UStaticMeshComponent> Surface;

	void ApplySize();

	UFUNCTION()
	void OnRep_HalfSize() { ApplySize(); }
};

UCLASS(ClassGroup = (Selva), meta = (BlueprintSpawnableComponent))
class SELVA_API USelvaBreathComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USelvaBreathComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	float GetAir() const { return Air; }
	float GetMaxAir() const { return MaxAir; }
	float GetAirPct() const { return MaxAir > 0.f ? Air / MaxAir : 0.f; }
	bool IsUnderwater() const { return bUnderwater; }
	bool IsHosePulled() const { return bHosePulled; }

	/** Serveur : un Noyé tient le plongeur et tire sur son tuyau pendant Seconds. */
	void PullHose(float Seconds, const AActor* By);

	/** Secondes d'air sans bouteille, avec la bouteille, avec la grande. */
	static constexpr float LungAir = 30.f;
	static constexpr float TankAir = 180.f;
	static constexpr float BigTankAir = 400.f;
	/** Air perdu par seconde quand le tuyau est arraché (multiplicateur). */
	static constexpr float PulledDrain = 5.f;

	/** Test : nage forcée (sans eau). */
	bool bTestForceUnderwater = false;

	/** Tests : fixe la réserve d'air. */
	void SetAirForTest(float Value) { Air = FMath::Clamp(Value, 0.f, MaxAir); }

	/** Profondeur de la tête sous la surface (cm, 0 hors de l'eau). */
	float GetHeadDepth() const { return HeadDepth; }

	/** Point d'accroche du tuba : objet porté qui laisse respirer la tête juste sous la surface. */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Eau")
	FName SnorkelItemId = TEXT("Tuba");
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Eau")
	float SnorkelDepth = 25.f;

	/** Air regagné par seconde, tête hors de l'eau. */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Eau")
	float RecoverPerSecond = 25.f;

	/** Noyade : PV perdus la première seconde sans air, hausse par seconde, plafond. */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Eau")
	float DrownDamage = 3.f;
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Eau")
	float DrownDamageRamp = 1.f;
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Eau")
	float DrownDamageMax = 10.f;

protected:
	UPROPERTY(Replicated) float Air = LungAir;
	UPROPERTY(Replicated) float MaxAir = LungAir;
	UPROPERTY(Replicated) bool bUnderwater = false;
	UPROPERTY(Replicated) bool bHosePulled = false;
	double HosePulledUntil = -1.0;

	float DrownClock = 0.f;
	float DrownSeconds = 0.f;
	float HeadDepth = 0.f;
};
