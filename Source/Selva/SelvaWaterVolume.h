// Selva - Eau de surface (mer, lacs, bassin de la cascade) : on y nage.
//  - Volume physique d'eau : le CharacterMovement passe en nage dès que le centre du joueur est dedans
//    (un ruisseau de 35 cm se traverse donc à pied).
//  - Mêmes règles que l'eau des grottes (apnée de G1) : tête sous la surface, le souffle baisse (8 s),
//    puis la noyade retire 15 points de vie par seconde ; remonter rend le souffle. Calcul chez le serveur,
//    chaque client refait le calcul pour son propre pion (barre de souffle), sans réplication.
//  - Sous la surface, l'image prend une teinte d'eau (post-traitement limité au volume).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PhysicsVolume.h"
#include "SelvaWaterVolume.generated.h"

class UBoxComponent;
class UPostProcessComponent;

UCLASS()
class SELVA_API ASelvaWaterVolume : public APhysicsVolume
{
	GENERATED_BODY()

public:
	ASelvaWaterVolume();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Demi-taille du volume (cm). Le haut du volume est la surface de l'eau. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Eau")
	FVector HalfSize = FVector(1000.f, 1000.f, 300.f);

	/** Secondes d'apnée avant de se noyer (comme l'eau des grottes). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Eau", meta = (ClampMin = "1"))
	float BreathSeconds = 8.f;

	/** Vie perdue par seconde quand le souffle est épuisé. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Eau", meta = (ClampMin = "0"))
	float DrownDamagePerSecond = 15.f;

	/** Teinte de l'image sous la surface. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Eau")
	FLinearColor UnderwaterTint = FLinearColor(0.42f, 0.78f, 0.74f);

	/** Altitude de la surface (cm). */
	float GetSurfaceZ() const;

	/** Souffle restant (s) du pion dans ce volume, BreathSeconds s'il a la tête hors de l'eau. */
	float GetBreathLeft(const APawn* Pawn) const;

	/** Souffle restant du pion dans n'importe quelle eau de surface (-1 s'il n'est dans aucune). */
	static float FindBreathLeft(const APawn* Pawn, float* OutBreathMax = nullptr);

	/** Eau de surface qui contient ce point (nullptr sinon). */
	static ASelvaWaterVolume* FindWaterAt(const UWorld* World, const FVector& Point);

protected:
	UPROPERTY(VisibleAnywhere, Category = "Selva|Eau")
	TObjectPtr<UBoxComponent> Zone;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Eau")
	TObjectPtr<UPostProcessComponent> Underwater;

private:
	void ApplyUnderwaterLook();

	struct FDiver
	{
		float Underwater = 0.f;
		float DamageCarry = 0.f;
		bool bWarned = false;
		bool bOutOfAir = false;
	};
	TMap<TWeakObjectPtr<APawn>, FDiver> Divers;
};
