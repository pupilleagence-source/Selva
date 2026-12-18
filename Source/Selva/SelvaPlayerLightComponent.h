// Selva - lampe torche et torche du joueur (provisoires, lot 2).
//
// En attendant les objets « lampe » et « torche » de l'inventaire : L allume ou éteint la lampe
// (faisceau qui suit le regard), T brandit ou range une torche (lueur autour du joueur).
// Une seule des deux à la fois. L'état est répliqué ; l'IA l'interroge par USelvaLightSubsystem
// (la lampe attire les Greffés et fige le Veilleur, la torche fait reculer les Greffés).
// Les touches s'ajoutent d'elles-mêmes pour le joueur local (contexte d'entrée à part).

#pragma once

#include "CoreMinimal.h"
#include "SelvaLightSubsystem.h"
#include "SelvaPlayerLightComponent.generated.h"

class UEnhancedInputComponent;
class UInputAction;
class UInputMappingContext;
class UPointLightComponent;
class USpotLightComponent;
class UStaticMeshComponent;
class USelvaItemDefinition;

UENUM(BlueprintType)
enum class ESelvaPlayerLightMode : uint8
{
	Off,
	Flashlight,
	Torch,
	/** Lampe frontale (objet trouvé) : faisceau large, sans ombre, use les piles. */
	Headlamp
};

UCLASS(ClassGroup = (Selva), meta = (BlueprintSpawnableComponent))
class SELVA_API USelvaPlayerLightComponent : public USelvaLightSourceComponent
{
	GENERATED_BODY()

public:
	USelvaPlayerLightComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintPure, Category = "Selva|Lumière") ESelvaPlayerLightMode GetMode() const { return Mode; }

	/** Propriétaire ou hôte : change de mode (passe par l'hôte). */
	UFUNCTION(BlueprintCallable, Category = "Selva|Lumière") void RequestMode(ESelvaPlayerLightMode NewMode);
	/** Bascule : même mode -> éteint. */
	void ToggleMode(ESelvaPlayerLightMode NewMode);

	// Réglages (provisoires)
	UPROPERTY(EditAnywhere, Category = "Selva|Lumière") float FlashlightRange = 2500.f;
	UPROPERTY(EditAnywhere, Category = "Selva|Lumière") float FlashlightHalfAngle = 14.f;
	UPROPERTY(EditAnywhere, Category = "Selva|Lumière") float FlashlightAttractRange = 4000.f;
	UPROPERTY(EditAnywhere, Category = "Selva|Lumière") float TorchGlowRadius = 500.f;
	UPROPERTY(EditAnywhere, Category = "Selva|Lumière") float TorchAttractRange = 3000.f;
	/** Lumens, à l'échelle des cartes (frontale des Greffés : 90). À régler à l'œil en jeu. */
	UPROPERTY(EditAnywhere, Category = "Selva|Lumière") float FlashlightLumens = 150.f;
	UPROPERTY(EditAnywhere, Category = "Selva|Lumière") float TorchLumens = 80.f;

	// --- Lampe frontale (objet Headlamp, grotte G1) -------------------------------------------
	// Q (objet) la met sur la tête ou l'enlève ; J l'allume. Le serveur use les piles du sac.
	// Faisceau sans ombre ni brouillard épais, coupé au-delà de HeadlampDrawDistance chez les autres.
	UPROPERTY(EditAnywhere, Category = "Selva|Lumière") float HeadlampLumens = 80.f;
	UPROPERTY(EditAnywhere, Category = "Selva|Lumière") float HeadlampRange = 1800.f;
	UPROPERTY(EditAnywhere, Category = "Selva|Lumière") float HeadlampHalfAngle = 24.f;
	UPROPERTY(EditAnywhere, Category = "Selva|Lumière") float HeadlampAttractRange = 3000.f;
	UPROPERTY(EditAnywhere, Category = "Selva|Lumière") float HeadlampDrawDistance = 6000.f;
	/** Secondes d'éclairage par pile. */
	UPROPERTY(EditAnywhere, Category = "Selva|Lumière", meta = (ClampMin = "1")) float HeadlampSecondsPerBattery = 480.f;

	bool IsHeadlampWorn() const { return bHeadlampWorn; }
	/** Charge de la pile en place, 0 à 100 (répliquée). */
	int32 GetHeadlampChargePct() const { return HeadlampChargePct; }
	/** Serveur : met ou enlève la frontale (Q sur l'objet). */
	void ServerSetHeadlampWorn(bool bWorn);
	/** Serveur (tests) : charge restante en secondes. */
	void ServerSetHeadlampCharge(float Seconds);
	float GetHeadlampChargeSeconds() const { return HeadlampCharge; }

protected:
	UFUNCTION(Server, Reliable)
	void Server_SetMode(ESelvaPlayerLightMode NewMode);

	UFUNCTION()
	void OnRep_Mode();

	UPROPERTY(ReplicatedUsing = OnRep_Mode)
	ESelvaPlayerLightMode Mode = ESelvaPlayerLightMode::Off;

	UPROPERTY(ReplicatedUsing = OnRep_Mode)
	bool bHeadlampWorn = false;

	UPROPERTY(ReplicatedUsing = OnRep_Mode)
	uint8 HeadlampChargePct = 0;

	UFUNCTION()
	void HandleItemUsed(const USelvaItemDefinition* Item, AActor* User);
	UFUNCTION()
	void HandleInventoryChanged();

private:
	void ApplyMode();
	void BuildVisuals();
	void TrySetupInput();
	void OnToggleFlashlight();
	void OnToggleTorch();
	void OnToggleHeadlamp();
	/** Serveur : met une pile neuve si le sac en a une. */
	bool ServerLoadBattery();
	void ServerTickHeadlamp(float DeltaTime);
	void TellOwner(const FString& Text) const;
	class USelvaInventoryComponent* GetInventory() const;

	UPROPERTY(Transient) TObjectPtr<USpotLightComponent> Beam;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> TorchLight;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> TorchStick;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> TorchFlame;
	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> LightContext;
	UPROPERTY(Transient) TObjectPtr<UInputAction> FlashlightAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> TorchAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> HeadlampAction;
	UPROPERTY(Transient) TObjectPtr<USpotLightComponent> HeadBeam;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> HeadlampMesh;
	/** Serveur : secondes restantes dans la pile en place. */
	float HeadlampCharge = 0.f;
	UPROPERTY(Transient) TObjectPtr<UEnhancedInputComponent> LightInput;
	TWeakObjectPtr<APlayerController> InputController;
	float FlickerTime = 0.f;
};
