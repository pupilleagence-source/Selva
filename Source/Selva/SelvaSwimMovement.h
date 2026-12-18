// Selva - mouvement du personnage joueur, avec une vraie nage.
//
// USelvaCharacterMovement remplace le UCharacterMovementComponent de ASelvaCharacter. Tout le reste
// (marche, chute, accroupi, prédiction réseau) est celui du moteur ; seule la nage est refaite :
//
//   - Entrée dans l'eau : quand le point de flottaison (la poitrine, FloatOffset au-dessus du centre
//     de la capsule, ~1,42 m au-dessus des pieds) passe sous la surface. Avant, on marche dans l'eau.
//     Le simple contact d'un volume d'eau ne fait plus nager (un ruisseau se traverse à pied).
//   - Flottaison : en surface, la poitrine reste à fleur d'eau, la tête dehors (yeux ~18 cm au-dessus).
//     Sans rien toucher, une légère poussée d'Archimède ramène vers la surface (RiseSpeed).
//   - Nage : accélération et vitesse propres (SwimAcceleration, MaxSwimSpeed réglée par le personnage,
//     sprint compris), glisse quand on lâche les touches (SwimDrag), freinage fort si l'on arrive trop
//     vite (plongeon depuis une berge).
//   - Plongée / remontée : l'entrée de mouvement est en 3D (le personnage y ajoute la visée et les
//     touches Espace / Ctrl). La surface bloque la remontée : on n'en sort pas en sautant.
//   - Sortie : sur une pente (plage), on reprend pied dès que l'eau est moins profonde que
//     WadeExitDepth. Contre un bord vertical dont le dessus est à moins de MaxHoistHeight au-dessus de
//     l'eau, en avançant vers lui, on se hisse dessus (élan calculé, puis poussée vers l'avant une fois
//     les pieds au-dessus du bord).
//
// Réseau : tout est calculé dans la simulation du mouvement (PhysSwimming / PhysFalling), à partir de
// l'entrée et de la position : le client prédit, le serveur refait le même calcul et corrige au besoin.
// Rien d'autre n'est répliqué que ce que le moteur réplique déjà (mode de mouvement, position, vitesse).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "SelvaSwimMovement.generated.h"

UCLASS()
class SELVA_API USelvaCharacterMovement : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	USelvaCharacterMovement();

	/** Hauteur du point de flottaison (poitrine) au-dessus du centre de la capsule (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float FloatOffset = 46.f;

	/** En nage, on reprend pied quand l'eau au-dessus du sol est moins profonde que ceci (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float WadeExitDepth = 125.f;

	/** Accélération dans l'eau (cm/s²) : plus faible qu'à terre, d'où l'inertie. */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float SwimAcceleration = 650.f;

	/** Ralentissement quand on ne nage plus (par seconde, exponentiel) : la glisse. */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float SwimDrag = 1.3f;

	/** Freinage au-delà de la vitesse de nage (plongeon, chute dans l'eau), cm/s². */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float OverspeedBraking = 1600.f;

	/** Vitesse de remontée naturelle quand on ne nage ni vers le haut ni vers le bas (cm/s). */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float RiseSpeed = 45.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float RiseAcceleration = 90.f;

	/** Hauteur maximale d'un bord au-dessus de l'eau pour s'y hisser (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float MaxHoistHeight = 110.f;

	/** Vitesse vers l'avant une fois les pieds au-dessus du bord (cm/s). */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float HoistForwardSpeed = 240.f;

	/** Profondeur maximale de la poitrine pour tenter de se hisser (cm) : il faut être en surface. */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float HoistMaxDepth = 60.f;

	// --- Lecture (tout le monde) -------------------------------------------------------------------

	/** Surface de l'eau qui contient ce point (marge en cm). Vrai si trouvée. */
	bool GetWaterSurfaceAt(const FVector& Point, float Margin, float& OutSurfaceZ) const;

	/** Altitude du point de flottaison (poitrine). */
	float GetFloatPointZ() const;

	/** Profondeur de la poitrine sous la surface (cm, négatif au-dessus, -1e6 hors de l'eau). */
	float GetFloatDepth() const;

	/** Profondeur d'un point quelconque sous la surface de l'eau qui l'entoure (-1e6 hors de l'eau). */
	float GetDepthOf(const FVector& Point) const;

	/** Vrai pendant l'élan d'une sortie d'eau par le haut d'un bord. */
	bool IsHoisting() const { return HoistTimeLeft > 0.f; }
	/** Nombre de sorties par un bord (tests). */
	int32 GetHoistCount() const { return HoistCount; }
	/** Direction de la dernière sortie par un bord (horizontale). */
	FVector GetHoistDir() const { return HoistDir; }
	/** Hauteur du dessus du bord de la dernière sortie (monde). */
	float GetHoistTopZ() const { return HoistTopZ; }

	//~ UCharacterMovementComponent
	virtual bool IsInWater() const override;
	virtual float ImmersionDepth() const override;
	virtual float GetMaxAcceleration() const override;
	virtual void PhysicsVolumeChanged(class APhysicsVolume* NewVolume) override;
	virtual void UpdateCharacterStateBeforeMovement(float DeltaSeconds) override;

protected:
	virtual void PhysSwimming(float DeltaTime, int32 Iterations) override;
	virtual void PhysFalling(float DeltaTime, int32 Iterations) override;
	virtual void OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode) override;

private:
	/** Cherche un bord où se hisser dans la direction Dir ; si oui, lance l'élan. */
	bool TryHoist(float SurfaceZ);

	FVector HoistDir = FVector::ZeroVector;
	float HoistTopZ = 0.f;
	float HoistTimeLeft = 0.f;
	int32 HoistCount = 0;
};
