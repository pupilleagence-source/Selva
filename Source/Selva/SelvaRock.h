// Selva - roche portée à bras (comme les bûches), répliquée.
//
// Trois tailles de pierre dans Selva :
//   - Caillou (« Pebble ») et Pierre (« Stone ») : petits objets ramassés dans l'inventaire. Sur la
//     carte : un ASelvaItemPickup avec ItemId = Pebble ou Stone (et Count), gardé par la sauvegarde.
//   - Roche (cette classe) : trop grosse pour le sac. E la prend à deux mains, deux au plus, et on
//     n'a alors plus les mains libres pour des bûches (une sorte de charge à la fois). Elle ralentit
//     plus qu'une bûche. G : la poser devant soi ; G maintenu puis relâché : la lancer (moins loin
//     qu'une bûche). Elle se dépose sur les chantiers qui demandent des roches (muret, foyer).
//
// À poser sur la carte : régler RockMesh (un rocher du Rain Forest Pack par exemple) et l'échelle de
// l'acteur. Sans RockMesh : SM_Rock01_Moss du Rain Forest Pack ramené à ~46 cm, ou, si le pack n'est
// pas installé, une forme provisoire (sphère grise aplatie). Le maillage et
// l'échelle suivent la roche quand on la porte puis qu'on la repose, et sont gardés par la sauvegarde.
// Garder des roches de 25 à 60 cm : au-delà, c'est un rocher de décor (non ramassable).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaRock.generated.h"

class UStaticMesh;
class UStaticMeshComponent;

/** Une roche portée : son allure, pour la reposer telle qu'elle était. */
USTRUCT(BlueprintType)
struct FSelvaHeldRock
{
	GENERATED_BODY()

	/** Maillage (nul : forme provisoire). */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Roche")
	TObjectPtr<UStaticMesh> Mesh;

	/** Échelle de l'acteur. */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Roche")
	FVector Scale = FVector::OneVector;
};

UCLASS()
class SELVA_API ASelvaRock : public AActor
{
	GENERATED_BODY()

public:
	ASelvaRock();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	/** Serveur : marque la roche comme prise (évite un double ramassage) et la détruit. */
	bool TryConsume();

	/** Allure de cette roche (maillage et échelle), gardée tant qu'elle est portée. */
	FSelvaHeldRock MakeHeld() const;

	/** Serveur : pose une roche au sol sous Location (lacet Yaw), avec l'allure donnée. */
	static ASelvaRock* SpawnRock(UWorld* World, const FVector& Location, float Yaw, const FSelvaHeldRock& Look, const AActor* Ignore = nullptr);

	/** Rocher par défaut quand RockMesh est vide : SM_Rock01_Moss du Rain Forest Pack, ramené à la taille
	 *  provisoire ; nul si le pack n'est pas installé (alors : sphère grise aplatie). */
	static UStaticMesh* GetDefaultMesh();

	/** Échelle qui ramène le rocher par défaut à la taille provisoire. */
	static float GetDefaultMeshScale();

	/** Taille provisoire (cm) quand RockMesh est vide. */
	static FVector GetPlaceholderSize() { return FVector(46.f, 38.f, 28.f); }

	/** Maillage de la roche (vide : forme provisoire). Réglable sur la carte. */
	UPROPERTY(EditAnywhere, ReplicatedUsing = OnRep_Look, Category = "Selva|Roche")
	TObjectPtr<UStaticMesh> RockMesh;

	/** Teinte de la forme provisoire (sans effet sur un vrai maillage). */
	UPROPERTY(EditAnywhere, Category = "Selva|Roche")
	FLinearColor PlaceholderColor = FLinearColor(0.36f, 0.35f, 0.32f);

protected:
	UFUNCTION()
	void OnRep_Look();

	void RefreshLook();

	UPROPERTY(VisibleAnywhere, Category = "Selva|Roche")
	TObjectPtr<UStaticMeshComponent> Mesh;

private:
	bool bConsumed = false;
};
