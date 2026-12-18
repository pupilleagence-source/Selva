// Selva - tyrolienne posée au grappin (specs/equipement-objets.md).
//
// Deux ancrages (arbres, rochers, falaises) reliés par une corde, 60 m au plus. Créée par
// USelvaEquipmentComponent (grappin en main : clic sur le premier ancrage, puis sur le second ;
// une corde de l'inventaire par tyrolienne). Le serveur décide, les deux points sont répliqués.
//   - E près d'un bout ou sur la corde : descendre jusqu'à l'autre bout (on ne remonte pas une
//     tyrolienne qui monte de plus de 1,5 m). E pendant la descente : lâcher.
//   - E avec des bûches dans les bras, près d'un bout : les envoyer à l'autre bout.
//   - F près d'un bout : la décrocher (la corde revient).
// Forme provisoire : deux colliers aux ancrages et un câble (cylindres du moteur).
// Gardée par la sauvegarde (ses deux ancrages).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaZipline.generated.h"

class UCapsuleComponent;
class UStaticMeshComponent;

UCLASS()
class SELVA_API ASelvaZipline : public AActor
{
	GENERATED_BODY()

public:
	ASelvaZipline();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Serveur : crée la tyrolienne entre deux ancrages. */
	static ASelvaZipline* SpawnZipline(UWorld* World, const FVector& A, const FVector& B, APawn* Builder);

	/** Tyrolienne posée dans la carte (ex. clocher de la mission, 410 m) : A = position de l'acteur, B = FixedEndB (monde, cm).
	 *  Elle n'est ni décrochée (F) ni gardée par la sauvegarde ; sa longueur n'est pas limitée à MaxLength. */
	UPROPERTY(EditInstanceOnly, Category = "Selva|Tyrolienne")
	FVector FixedEndB = FVector::ZeroVector;
	bool IsFixedRoute() const { return !FixedEndB.IsNearlyZero(); }

	FVector GetPointA() const { return PointA; }
	FVector GetPointB() const { return PointB; }
	float GetLength() const { return FVector::Dist(PointA, PointB); }
	/** Point du câble (Alpha 0 = A, 1 = B), avec un léger ventre au milieu. */
	FVector GetPointAt(float Alpha) const;
	/** Position (0..1) du point du câble le plus proche de Location. */
	float GetClosestAlpha(const FVector& Location) const;
	/** Distance de Location au câble (cm). */
	float GetDistanceToCable(const FVector& Location) const;
	/** Bout le plus proche (0 = A, 1 = B) et sa distance. */
	int32 GetNearestEnd(const FVector& Location, float& OutDistance) const;
	/** Sens de descente depuis Alpha : +1 vers B, -1 vers A, 0 si la corde monte des deux côtés. */
	int32 GetRideDirection(float FromAlpha) const;
	FString GetAimText(const APawn* Viewer) const;

	/** Serveur : envoie des bûches d'un bout à l'autre (elles tombent au sol à l'arrivée). */
	void ServerSendLogs(int32 Count, bool bTowardB);

	/** Vitesse de descente (cm/s) et dénivelé admis en remontée (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Tyrolienne")
	float RideSpeed = 1200.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Tyrolienne")
	float MaxClimb = 150.f;

	/** Longueur maximale et minimale d'une tyrolienne (cm). */
	static constexpr float MaxLength = 6000.f;
	static constexpr float MinLength = 500.f;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Selva|Tyrolienne")
	TObjectPtr<UCapsuleComponent> Cable;

	UPROPERTY(ReplicatedUsing = OnRep_Points)
	FVector_NetQuantize PointA;

	UPROPERTY(ReplicatedUsing = OnRep_Points)
	FVector_NetQuantize PointB;

	UFUNCTION()
	void OnRep_Points();

	/** Bûches en route : visibles chez tous, chacun les fait glisser lui-même. */
	UFUNCTION(NetMulticast, Reliable)
	void Multicast_Cargo(bool bTowardB, int32 Count);

private:
	void RebuildVisual();
	void ArriveCargo(int32 Count, bool bTowardB);

	struct FCargo
	{
		UStaticMeshComponent* Mesh = nullptr; // possédé par l'acteur (composant enregistré)
		float Alpha = 0.f;
		float Direction = 1.f;
	};
	TArray<FCargo> Cargo;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Parts;
};
