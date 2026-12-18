// Selva - bûches portées visibles sur l'épaule (purement visuel, rien sur le réseau).
//
// Le nombre de bûches portées est déjà répliqué (ASelvaPlayerState::GetLogCount) : chaque machine
// affiche localement autant de bûches que ce nombre.
//   - Vue subjective (le joueur lui-même) : bûches attachées à la caméra, sur l'épaule droite ; on en
//     voit le bout en bas à droite de l'écran, comme dans les jeux de survie du genre.
//   - Vue des autres joueurs : bûches posées sur l'épaule droite du corps.
// Les roches portées (ASelvaPlayerState::GetHeldRocks) s'affichent de la même façon, tenues à deux mains
// devant la poitrine (on en voit le haut en bas de l'écran), avec le maillage et l'échelle de chacune.
// Les réglages sont des UPROPERTY modifiables en jeu (PIE) pour caler la pose sans recompiler.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SelvaCarriedLogsComponent.generated.h"

class UStaticMeshComponent;

UCLASS(ClassGroup = (Selva), meta = (BlueprintSpawnableComponent))
class SELVA_API USelvaCarriedLogsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USelvaCarriedLogsComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Nombre de bûches actuellement affichées. */
	int32 GetShownCount() const { return Shown; }

	/** Vue subjective : bûche la plus basse, repère caméra (X devant, Y droite, Z haut). */
	UPROPERTY(EditAnywhere, Category = "Selva|Bûches portées")
	FVector FirstPersonLocation = FVector(18.f, 30.f, -26.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Bûches portées")
	FRotator FirstPersonRotation = FRotator(-8.f, -12.f, 0.f);

	/** Décalage de la deuxième bûche (posée sur la première). */
	UPROPERTY(EditAnywhere, Category = "Selva|Bûches portées")
	FVector FirstPersonStack = FVector(0.f, -6.f, 13.f);

	/** Vue extérieure : épaule droite, repère du personnage (X devant, Y droite, Z haut, origine au centre de la capsule). */
	UPROPERTY(EditAnywhere, Category = "Selva|Bûches portées")
	FVector BodyLocation = FVector(-5.f, 22.f, 62.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Bûches portées")
	FRotator BodyRotation = FRotator(-10.f, 0.f, 0.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Bûches portées")
	FVector BodyStack = FVector(0.f, -4.f, 14.f);

	/** Taille d'une bûche portée (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Bûches portées")
	float LogLength = 140.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Bûches portées")
	float LogDiameter = 26.f;

	/** Vue subjective : roche la plus basse, repère caméra, tenue devant soi à deux mains. */
	UPROPERTY(EditAnywhere, Category = "Selva|Roches portées")
	FVector FirstPersonRockLocation = FVector(42.f, 2.f, -44.f);

	/** Décalage de la deuxième roche (posée sur la première). */
	UPROPERTY(EditAnywhere, Category = "Selva|Roches portées")
	FVector FirstPersonRockStack = FVector(-4.f, 0.f, 20.f);

	/** Vue extérieure : devant la poitrine, repère du personnage. */
	UPROPERTY(EditAnywhere, Category = "Selva|Roches portées")
	FVector BodyRockLocation = FVector(38.f, 0.f, 18.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Roches portées")
	FVector BodyRockStack = FVector(-2.f, 0.f, 22.f);

	/** Taille maximale affichée d'une roche portée (cm) : une grosse roche est réduite à cette taille. */
	UPROPERTY(EditAnywhere, Category = "Selva|Roches portées")
	float RockMaxSize = 45.f;

	/** Balancement à la marche (cm), vue subjective. */
	UPROPERTY(EditAnywhere, Category = "Selva|Bûches portées")
	float WalkBob = 1.5f;

private:
	int32 ReadCarriedCount() const;
	void Rebuild(int32 Count);
	void ApplyPose(float DeltaTime);
	void RebuildRocks();
	void ApplyRockPose(const FVector& Bob);
	uint32 ReadRocksHash() const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> FirstPersonLogs;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> BodyLogs;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> FirstPersonRocks;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> BodyRocks;

	/** Échelle relative de chaque roche affichée (même ordre que les tableaux ci-dessus). */
	TArray<FVector> RockScales;
	TArray<FVector> RockCenters;

	int32 Shown = -1;
	uint32 ShownRocksHash = 0;
	bool bRocksShown = false;
	float BobTime = 0.f;
};
