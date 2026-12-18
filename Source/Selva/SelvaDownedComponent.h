// Selva - joueur à terre, ligoté ou pendu (lot 4). Autorité : serveur ; état répliqué à tous.
//
//   À terre : quand sa vie tombe à 0, le joueur ne meurt pas tout de suite. Il rampe, ne prend plus
//     de dégâts, et un allié a une minute pour le relever (maintenir H à côté de lui, 4 s). Un mutant
//     peut le traîner vers le noir pendant ce temps (BeginDrag) ; frapper le mutant le fait lâcher.
//     Au bout de la minute : mort, puis capture (USelvaCaptureSubsystem).
//   Ligoté : réveil dans la cage d'un camp. Maintenir H 6 s pour frotter le lien contre une pierre.
//   Pendu : réveil pendu par les pieds au dernier point de passage d'une grotte. Maintenir H 3 s pour
//     couper la liane au couteau.
//   Maintenir H devant la porte fermée d'une cage : la crocheter (5 s de l'intérieur, 2 s de dehors).
//
// La touche H est provisoire (contexte d'entrée à part, comme la lampe L et la torche T).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SelvaDownedComponent.generated.h"

class APlayerController;
class ASelvaCaptureCamp;
class UEnhancedInputComponent;
class UInputAction;
class UInputMappingContext;

UENUM(BlueprintType)
enum class ESelvaPlayerPlight : uint8
{
	Standing,
	Downed,    // à terre, attend qu'on le relève
	Bound,     // ligoté dans une cage
	Hanging    // pendu à une liane de grotte
};

UENUM()
enum class ESelvaHelpAction : uint8
{
	None,
	Revive,    // relever un allié
	Untie,     // se détacher
	CutVine,   // couper sa liane
	PickLock   // crocheter la porte d'une cage
};

UCLASS(ClassGroup = (Selva), meta = (BlueprintSpawnableComponent))
class SELVA_API USelvaDownedComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USelvaDownedComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	ESelvaPlayerPlight GetPlight() const { return Plight; }
	bool IsDowned() const { return Plight == ESelvaPlayerPlight::Downed; }
	/** À terre, ligoté ou pendu : ne prend pas de dégâts, ne se bat pas. */
	bool IsIncapacitated() const { return Plight != ESelvaPlayerPlight::Standing; }
	float GetTimeLeft() const { return TimeLeft; }
	float GetActionProgress() const { return ActionProgress; }
	ESelvaHelpAction GetAction() const { return Action; }
	AActor* GetDragger() const { return Dragger.Get(); }
	/** Déjà traîné une fois depuis sa chute : on ne le traîne plus. */
	bool WasDragged() const { return bWasDragged; }

	/** Serveur : la vie vient de tomber à 0. Vrai s'il passe à terre (au lieu de mourir). */
	bool TryGoDown();
	/** Serveur : relevé par un allié (ou commande de test). */
	void Revive(const AActor* By);
	/** Serveur : réveil au camp, ligoté, dans cette cage. */
	void SetBound(ASelvaCaptureCamp* Camp);
	/** Serveur : réveil pendu à une liane de grotte. */
	void SetHanging();
	/** Serveur : libre (fin du lien ou de la liane). */
	void SetStanding(const TCHAR* Why);

	/** Serveur : un mutant le saisit et le traîne. */
	bool BeginDrag(AActor* Enemy);
	void EndDrag(const TCHAR* Why);

	/** Facteur de vitesse de marche (lu par ASelvaCharacter::UpdateCarrySpeed). */
	float GetSpeedFactor() const;
	/** Bouton d'aide maintenu ou relâché (H) ; aussi pour les tests. */
	void SetHelpHeld(bool bHeld);

	/** Serveur : bouton d'aide maintenu ou relâché (H). */
	UFUNCTION(Server, Reliable)
	void Server_SetHelpHeld(bool bHeld);

	/** Passer à terre au lieu de mourir (désactivable pour les tests). */
	UPROPERTY(EditAnywhere, Category = "Selva|À terre") bool bCanGoDown = true;
	UPROPERTY(EditAnywhere, Category = "Selva|À terre") float DownedDuration = 60.f;
	UPROPERTY(EditAnywhere, Category = "Selva|À terre") float ReviveTime = 4.f;
	UPROPERTY(EditAnywhere, Category = "Selva|À terre") float UntieTime = 6.f;
	UPROPERTY(EditAnywhere, Category = "Selva|À terre") float CutVineTime = 3.f;
	UPROPERTY(EditAnywhere, Category = "Selva|À terre") float PickLockInsideTime = 5.f;
	UPROPERTY(EditAnywhere, Category = "Selva|À terre") float PickLockOutsideTime = 2.f;
	UPROPERTY(EditAnywhere, Category = "Selva|À terre") float HelpRange = 220.f;
	UPROPERTY(EditAnywhere, Category = "Selva|À terre") float CrawlSpeed = 60.f;

	/** Test : durée de la minute de relevé pour tous (0 = DownedDuration). */
	static float TestDownedTime;

	/** Durée de la dernière capture (s), de réveil à sortie du camp ; -1 si aucune en cours. */
	double CaptureStartTime = -1.0;
	TWeakObjectPtr<ASelvaCaptureCamp> CaptureCamp;

private:
	UFUNCTION() void OnRep_Plight();
	void ApplyPlightLocally();
	void TickServer(float DeltaTime);
	void TickAction(float DeltaTime);
	/** Ce que ferait H maintenant, et sur qui (serveur). */
	ESelvaHelpAction ChooseAction(AActor*& OutSubject, float& OutDuration) const;
	void FinishAction(ESelvaHelpAction Done, AActor* Subject);
	void TrySetupInput();
	void OnHelpPressed();
	void OnHelpReleased();

	UPROPERTY(ReplicatedUsing = OnRep_Plight) ESelvaPlayerPlight Plight = ESelvaPlayerPlight::Standing;
	UPROPERTY(Replicated) float TimeLeft = 0.f;
	UPROPERTY(Replicated) ESelvaHelpAction Action = ESelvaHelpAction::None;
	UPROPERTY(Replicated) float ActionProgress = 0.f;
	UPROPERTY(Replicated) TWeakObjectPtr<AActor> Dragger;

	bool bHelpHeld = false;
	bool bBleedingOut = false;
	bool bWasDragged = false;
	TWeakObjectPtr<AActor> ActionSubject;
	float ActionDuration = 0.f;
	float DefaultCameraZ = TNumericLimits<float>::Max();

	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> HelpContext;
	UPROPERTY(Transient) TObjectPtr<UInputAction> HelpAction;
	UPROPERTY(Transient) TObjectPtr<UEnhancedInputComponent> HelpInput;
	TWeakObjectPtr<APlayerController> InputController;
};
