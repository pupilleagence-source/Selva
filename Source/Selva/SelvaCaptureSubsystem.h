// Selva - capture après la mort (lot 4), hôte uniquement.
//
//   Mort en grotte (point de passage connu) : réveil pendu par les pieds à la liane du point de passage
//     (le sac reste au point de passage, comme avant).
//   Mort en surface : écran noir, puis réveil dans la cage du camp de capture le plus proche, presque
//     sans vie (15 %) et sans sac : le sac est caché dans le camp. Si aucun camp n'est posé dans la
//     carte, un camp des Brûlés provisoire (blocs gris) est posé par le code à 50-70 m.
//   Évasion : se détacher (H), crocheter la porte (H), sortir du camp (25 m). Les amis debout peuvent
//     crocheter la porte de dehors. Si tout le groupe tombe, tous se réveillent dans le même camp.
//
// Le GameMode appelle PrepareDeath (lieu du sac) à la mort, puis WakeUp à la réapparition.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "SelvaCaptureSubsystem.generated.h"

class AController;
class ASelvaCaptureCamp;
class ASelvaCharacter;

UENUM()
enum class ESelvaWakeKind : uint8
{
	Normal,   // réapparition classique (capture désactivée)
	Camp,     // cage d'un camp
	Vine      // liane de grotte
};

UCLASS()
class SELVA_API USelvaCaptureSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static USelvaCaptureSubsystem* Get(const UObject* WorldContext);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;

	/**
	 * Serveur, à la mort. Décide du réveil et renvoie où laisser le sac (OutBagSpot).
	 * bCave : mort en grotte avec un point de passage.
	 */
	ESelvaWakeKind PrepareDeath(ASelvaCharacter* Dead, AController* Controller, bool bCave, FVector& OutBagSpot);

	/** Serveur, à la réapparition : où faire réapparaître ce joueur (faux = comme avant). */
	bool GetWakeTransform(AController* Controller, FTransform& OutTransform) const;

	/** Serveur, une fois le nouveau pion en place : lien, liane, vie basse. */
	void WakeUp(AController* Controller, APawn* NewPawn);

	/** Le camp le plus proche de ce point (posé dans la carte ou par le code), ou un nouveau. */
	ASelvaCaptureCamp* FindOrCreateCamp(const FVector& Near);

	/** Capture en surface active (sinon réapparition comme avant). Faux par défaut : réservé aux
	 *  séquences scénarisées (Selva.Capture.Test enable 1, -SelvaTestCapture=camp). */
	static bool bEnabled;

private:
	struct FPending
	{
		ESelvaWakeKind Kind = ESelvaWakeKind::Normal;
		TWeakObjectPtr<ASelvaCaptureCamp> Camp;
		int32 Slot = 0;
	};
	struct FCaptive
	{
		TWeakObjectPtr<APawn> Pawn;
		TWeakObjectPtr<ASelvaCaptureCamp> Camp;
		double StartTime = 0.0;
	};

	bool FindCampSpot(const FVector& Near, FVector& OutLocation) const;

	TMap<TWeakObjectPtr<AController>, FPending> Pending;
	TArray<FCaptive> Captives;
};
