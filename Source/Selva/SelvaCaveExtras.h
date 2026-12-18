// Selva - grottes : eau à traverser en apnée et embuscades (grotte G1).
//
//  - ASelvaCaveWater : volume d'eau (nage). Tête sous la surface : le souffle baisse (8 s par défaut),
//    puis la noyade retire de la vie chaque seconde. Remonter rend le souffle. Calcul chez le serveur ;
//    chaque client refait le même calcul pour son pion (affichage du souffle), sans réplication.
//  - ASelvaCaveAmbush : zone qui, au premier joueur entré, fait apparaître des mutants à des points
//    donnés (relatifs à la zone) et leur apprend où est le joueur. Une seule fois par partie.
//    Avec 3 joueurs ou plus, un mutant de plus par point (bDoubleForGroup).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PhysicsVolume.h"
#include "SelvaCaveExtras.generated.h"

class UBoxComponent;
class USelvaEnemyArchetype;

UCLASS()
class SELVA_API ASelvaCaveWater : public APhysicsVolume
{
	GENERATED_BODY()

public:
	ASelvaCaveWater();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Demi-taille du volume (cm). Le haut du volume est la surface de l'eau. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte")
	FVector HalfSize = FVector(1000.f, 1000.f, 200.f);

	/** Secondes d'apnée avant de se noyer. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte", meta = (ClampMin = "1"))
	float BreathSeconds = 8.f;

	/** Vie perdue par seconde quand le souffle est épuisé. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte", meta = (ClampMin = "0"))
	float DrownDamagePerSecond = 15.f;

	/** Souffle restant (secondes) du pion, BreathSeconds s'il a la tête hors de l'eau. */
	float GetBreathLeft(const APawn* Pawn) const;

	/** Altitude de la surface (cm). */
	float GetSurfaceZ() const;

	/** Souffle restant du pion dans n'importe quelle eau de grotte (-1 s'il n'est dans aucune). */
	static float FindBreathLeft(const APawn* Pawn, float* OutBreathMax = nullptr);

protected:
	UPROPERTY(VisibleAnywhere, Category = "Selva|Grotte")
	TObjectPtr<UBoxComponent> Zone;

private:
	struct FDiver
	{
		float Underwater = 0.f;
		float DamageCarry = 0.f;
		bool bWarned = false;
		bool bOutOfAir = false;
	};
	TMap<TWeakObjectPtr<APawn>, FDiver> Divers;
};

UCLASS()
class SELVA_API ASelvaCaveAmbush : public AActor
{
	GENERATED_BODY()

public:
	ASelvaCaveAmbush();

	virtual void OnConstruction(const FTransform& Transform) override;

	/** Demi-taille de la zone de déclenchement (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte")
	FVector HalfSize = FVector(800.f, 800.f, 300.f);

	/** Points d'apparition, relatifs à la zone (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte", meta = (MakeEditWidget))
	TArray<FVector> SpawnPoints;

	/** Type de mutant (vide : Greffé). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte")
	TObjectPtr<USelvaEnemyArchetype> Archetype;

	/** Les mutants savent tout de suite où est le joueur (embuscade) ; sinon ils rôdent (salle occupée). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte")
	bool bAlertOnSpawn = true;

	/** Un mutant de plus par point à partir de 3 joueurs. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte")
	bool bDoubleForGroup = false;

	/** Nom lisible dans le journal. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte")
	FString Title = TEXT("embuscade");

	/** Serveur : déclenche tout de suite (tests). */
	void Trigger(APawn* By);
	bool HasTriggered() const { return bTriggered; }

protected:
	virtual void NotifyActorBeginOverlap(AActor* OtherActor) override;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Grotte")
	TObjectPtr<UBoxComponent> Zone;

private:
	bool bTriggered = false;
};
