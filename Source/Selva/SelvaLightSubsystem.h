// Selva - lumières et feux vus par l'IA (lot 2).
//
// La lumière n'est pas un sens de la perception : l'IA pose des questions à ce sous-système.
//   IsLit(point)          : ce point est-il éclairé (lueur d'un feu ou d'une torche, faisceau d'une lampe) ?
//   IsInBeam(acteur)      : cet acteur est-il dans le faisceau dirigé d'une lampe ?
//   FindFireRefuge(point) : le feu de camp dont la lueur protège ce point.
//   GetAttractingLights   : lampes et torches de joueurs visibles de loin (elles attirent les Greffés).
//
// Sources : les USelvaLightSourceComponent s'inscrivent d'eux-mêmes ; les feux de camp terminés
// (ASelvaBuildSite de fonction « Feu ») sont relevés une fois par seconde, sans toucher à leur code.
// Les lampes des mutants (frontale du Greffé) ne s'inscrivent pas.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "SelvaLightSubsystem.generated.h"

UENUM(BlueprintType)
enum class ESelvaLightKind : uint8
{
	Flashlight,  // lampe torche ou frontale : faisceau dirigé
	Torch,       // torche brandie : lueur autour du porteur
	Campfire,    // feu de camp : refuge
	MuzzleFlash
};

/** Une source de lumière connue de l'IA. Faisceau = son axe X (ou la visée du pion porteur). */
UCLASS(ClassGroup = (Selva), meta = (BlueprintSpawnableComponent))
class SELVA_API USelvaLightSourceComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	USelvaLightSourceComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Lumière") ESelvaLightKind Kind = ESelvaLightKind::Flashlight;
	/** Rayon de la lueur autour de la source (cm). Feu de camp : rayon du refuge. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Lumière") float GlowRadius = 300.f;
	/** Portée du faisceau (cm), 0 = pas de faisceau. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Lumière") float BeamRange = 0.f;
	/** Demi-angle du faisceau (degrés). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Lumière") float BeamHalfAngle = 14.f;
	/** Distance à laquelle cette lumière se voit et attire les mutants qui y sont sensibles (cm, 0 = jamais). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Lumière") float AttractRange = 4000.f;
	/** Le faisceau suit la visée du pion propriétaire (lampe tenue par un joueur). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Lumière") bool bFollowOwnerView = true;

	UFUNCTION(BlueprintPure, Category = "Selva|Lumière") bool IsLit() const { return bLit; }
	/** Serveur (répliqué) ; en local hors réseau aussi. */
	UFUNCTION(BlueprintCallable, Category = "Selva|Lumière") void SetLit(bool bInLit);

	/** Origine et direction du faisceau. */
	void GetBeam(FVector& OutOrigin, FVector& OutDirection) const;

protected:
	UPROPERTY(Replicated, EditAnywhere, Category = "Selva|Lumière") bool bLit = true;
};

/** Une lumière telle que l'IA la voit (copie, valable le temps d'une requête). */
struct FSelvaLightInfo
{
	ESelvaLightKind Kind = ESelvaLightKind::Flashlight;
	FVector Location = FVector::ZeroVector;
	FVector BeamDirection = FVector::ForwardVector;
	float GlowRadius = 0.f;
	float BeamRange = 0.f;
	float BeamHalfAngle = 0.f;
	float AttractRange = 0.f;
	TWeakObjectPtr<AActor> Owner;
};

UCLASS()
class SELVA_API USelvaLightSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static USelvaLightSubsystem* Get(const UObject* WorldContext);

	void Register(USelvaLightSourceComponent* Source);
	void Unregister(USelvaLightSourceComponent* Source);

	/** Toutes les lumières allumées (sources inscrites + feux de camp). */
	void GetLights(TArray<FSelvaLightInfo>& Out) const;

	/** Ce point est-il éclairé ? (lueur, ou faisceau non masqué) */
	bool IsLit(const FVector& Point) const;

	/** L'acteur est-il dans un faisceau dirigé, non masqué ? OutBeamOwner : qui tient la lampe. */
	bool IsInBeam(const AActor* Actor, AActor** OutBeamOwner = nullptr) const;

	/** Le feu de camp dont la zone de refuge (rayon + marge) contient ce point. */
	bool FindFireRefuge(const FVector& Point, float Margin, FVector& OutFireLocation, float& OutRadius) const;

	/** Feu de camp le plus proche (rayon de recherche en cm). */
	bool FindNearestFire(const FVector& Point, float MaxDistance, FVector& OutFireLocation, float& OutRadius) const;

	/** Lampes et torches de joueurs qui attirent : à portée de Viewer et visibles depuis ViewPoint. */
	void GetAttractingLights(const FVector& ViewPoint, float RangeMultiplier, const AActor* Viewer, TArray<FSelvaLightInfo>& Out) const;

	/** Le pion tient-il une torche allumée ? */
	bool IsHoldingTorch(const AActor* Actor) const;

	/** Serveur : éteint le feu de camp le plus proche de Near (à MaxDistance au plus). Vrai si un feu est mort. */
	bool ExtinguishFire(const FVector& Near, float MaxDistance, const AActor* By);

	/** Test : un feu de camp fictif (refuge) à cet endroit, sans maillage. Durée 0 = sans fin. */
	void AddTestFire(const FVector& Location, float Radius, float Lifetime = 0.f);
	void ClearTestFires() { TestFires.Reset(); }

	/** Rayon de refuge d'un feu de camp de construction (cm). */
	static constexpr float CampfireRefugeRadius = 450.f;

private:
	void RefreshCampfires() const;
	bool HasLineOfSight(const FVector& From, const FVector& To, const AActor* IgnoreA, const AActor* IgnoreB) const;

	TArray<TWeakObjectPtr<USelvaLightSourceComponent>> Sources;
	mutable TArray<FVector> CampfireLocations;
	mutable double LastCampfireRefresh = -1000.0;
	struct FTestFire
	{
		FVector Location;
		float Radius;
		double ExpireTime; // temps du monde, 0 = sans fin
	};
	TArray<FTestFire> TestFires;
};
