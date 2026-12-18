// Selva - équipement du joueur (specs/equipement-objets.md).
//
// Composant du personnage (ASelvaCharacter), répliqué. Le serveur décide de tout ; le joueur local
// envoie ses demandes et affiche l'état répliqué.
//   - Traîneau (ASelvaSled) : F en le visant pour le tirer ou le lâcher, E pour charger ou décharger.
//     Le tirer ralentit (GetSpeedFactor, calculé des deux côtés).
//   - Gilet pare-balles : Q l'enfile ou l'ôte (visible sur le corps). Deux emplacements de plaque :
//     Q sur une plaque la glisse dans un emplacement libre. Une plaque encaisse 70 % de chaque coup
//     jusqu'à 100 points, puis se brise (message) ; le gilet seul retire 10 %. Ni l'un ni l'autre
//     n'arrête le feu.
//   - Fusil-harpon : la seule arme sous l'eau (l'arc, les armes à feu, la flamme et les coups sont
//     refusés en nage). Un harpon par tir, à récupérer là où il tombe. Tiré vers l'eau depuis la
//     berge (plus de 15° vers le bas), il pêche : 45 % de chances d'un poisson cru, le harpon revient.
//   - Grappin : clic gauche sur un premier ancrage (10 m au plus), puis sur le second (60 m au plus
//     du premier, vue dégagée) : tyrolienne (ASelvaZipline), une corde de l'inventaire chacune.
//     E près de la corde : descendre (vers le bout le plus bas) ; E pendant la descente : lâcher.
//     E avec des bûches dans les bras, près d'un bout : les envoyer à l'autre bout.
//     F près d'un bout : décrocher (la corde revient).
//   - Lance-flammes : clic maintenu, cône de 6,5 m. Un bidon d'essence tient 20 s. Feu x3 contre les
//     mutants végétaux (Entrelacs, Souche), brûle leurs champignons, met le feu aux constructions en
//     bois (ASelvaStructureFire). Très bruyant.
//   - Armes à feu (FAMAS automatique, fusil de précision à lunette) : tir instantané, dispersion,
//     munitions, bruit qui porte loin. Clic droit : lunette.
//
// Commandes de test (« Selva <commande> ») : equiptest (vérifications côté serveur), gear (donne
// tout l'équipement), gearuse <Id> (comme Q), sled [bûches], zipline [longueur] [dénivelé], logs [N],
// swim [0] ; côté joueur local : sledpull, sleduse, ride, ziplogs, zipdown, anchor, harpoon [pitch],
// flame [secondes], shots [secondes], scope, equipstate.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SelvaSaveGame.h"
#include "SelvaEquipmentComponent.generated.h"

class APawn;
class ASelvaSled;
class ASelvaZipline;
class UPointLightComponent;
class USceneComponent;
class UStaticMeshComponent;
class USelvaInventoryComponent;
class USelvaItemDefinition;
struct FDamageEvent;

UCLASS(ClassGroup = (Selva), meta = (BlueprintSpawnableComponent))
class SELVA_API USelvaEquipmentComponent : public UActorComponent, public ISelvaSaveable
{
	GENERATED_BODY()

public:
	USelvaEquipmentComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	//~ ISelvaSaveable : gilet, plaques, essence dans le réservoir.
	virtual void SerializeForSave(FArchive& Ar) override;

	/** En nage (sous l'eau) : seul le fusil-harpon fonctionne. */
	static bool IsUnderwater(const APawn* Pawn);

	// --- Lecture (partout) -----------------------------------------------------------------------
	/** Ralentissement dû au traîneau tiré (1 sans traîneau). */
	float GetSpeedFactor() const;
	ASelvaSled* GetPulledSled() const;
	bool IsVestWorn() const { return bVestWorn; }
	float GetPlateHealth(int32 Slot) const { return Slot >= 0 && Slot < PlateSlots ? PlateHealth[Slot] : 0.f; }
	/** Essence dans le réservoir (s), et en tout avec les bidons de l'inventaire. */
	float GetTankFuel() const { return FuelSeconds; }
	float GetTotalFuel() const;
	bool IsFlaming() const { return bFlaming; }
	bool IsRiding() const { return RideLine != nullptr; }
	ASelvaZipline* GetRideLine() const { return RideLine; }
	bool HasPendingAnchor() const { return bHasPendingAnchor; }
	bool IsScoped() const { return bScoped; }
	/** Lignes d'état pour le HUD (gilet, essence, munitions de l'arme tenue). */
	void GetStatusLines(TArray<FString>& OutLines) const;
	/** Ce que le joueur local vise (traîneau, tyrolienne) et son texte. */
	AActor* GetAimedGear() const { return AimedGear.Get(); }
	FString GetAimText() const;
	/** Dernier message (vide si expiré) et s'il est positif. */
	FString GetMessage() const;

	// --- Joueur local (appelé par ASelvaCharacter) ----------------------------------------------
	/** Clic gauche : vrai si l'équipement le prend (harpon, grappin, flamme, arme à feu, refus sous l'eau). */
	bool HandlePrimaryPressed();
	void HandlePrimaryReleased();
	/** E : traîneau ou tyrolienne visés, ou lâcher la tyrolienne en descente. */
	bool HandleInteract();
	/** F : tirer / lâcher le traîneau visé, décrocher la tyrolienne. */
	bool HandleSecondary();
	/** Clic droit : lunette (arme qui en a une). */
	bool ToggleScope();

	// --- Serveur ---------------------------------------------------------------------------------
	/** Gilet et plaques : renvoie les dégâts qui passent. */
	float ModifyIncomingDamage(float Damage, const FDamageEvent& DamageEvent);
	FString ServerFireHarpoon(const FVector& Origin, const FVector& Direction, float ForcedFishRoll = -1.f);
	FString ServerPlaceZipline(const FVector& A, const FVector& B);
	FString ServerZiplineAction(ASelvaZipline* Line, uint8 Action);
	FString ServerSledAction(ASelvaSled* Sled, uint8 Action);
	FString ServerFireShot(const FVector& Origin, const FVector& Direction);
	void ServerSetFlaming(bool bOn);
	void ServerStopRide(bool bFall = true);

	bool ServerDebugCommand(const TArray<FString>& Parts);
	bool LocalDebugCommand(const TArray<FString>& Parts);

	static constexpr int32 PlateSlots = 2;

	/** Points encaissés par une plaque neuve, part de chaque coup qu'elle prend, et réduction du gilet seul. */
	UPROPERTY(EditAnywhere, Category = "Selva|Équipement|Gilet")
	float PlateMaxHealth = 100.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Équipement|Gilet")
	float PlateAbsorb = 0.7f;

	UPROPERTY(EditAnywhere, Category = "Selva|Équipement|Gilet")
	float VestReduction = 0.1f;

	/** Harpon : vitesse (cm/s), chance de pêche, inclinaison minimale vers le bas (degrés). */
	UPROPERTY(EditAnywhere, Category = "Selva|Équipement|Harpon")
	float HarpoonSpeed = 5000.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Équipement|Harpon")
	float FishChance = 0.45f;

	UPROPERTY(EditAnywhere, Category = "Selva|Équipement|Harpon")
	float FishMinPitch = 15.f;

	/** Grappin : portée du premier ancrage (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Équipement|Grappin")
	float AnchorReach = 1000.f;

	/** Lance-flammes : essence par bidon (s), portée (cm), demi-angle (degrés), dégâts par 0,2 s. */
	UPROPERTY(EditAnywhere, Category = "Selva|Équipement|Lance-flammes")
	float FuelPerCan = 20.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Équipement|Lance-flammes")
	float FlameRange = 650.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Équipement|Lance-flammes")
	float FlameHalfAngle = 18.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Équipement|Lance-flammes")
	float FlameDamage = 6.f;

protected:
	UFUNCTION(Server, Reliable)
	void Server_FireHarpoon(FVector_NetQuantize Origin, FVector_NetQuantizeNormal Direction);

	UFUNCTION(Server, Reliable)
	void Server_PlaceZipline(FVector_NetQuantize A, FVector_NetQuantize B);

	UFUNCTION(Server, Reliable)
	void Server_ZiplineAction(ASelvaZipline* Line, uint8 Action);

	UFUNCTION(Server, Reliable)
	void Server_SledAction(ASelvaSled* Sled, uint8 Action);

	UFUNCTION(Server, Reliable)
	void Server_SetFlaming(bool bOn);

	UFUNCTION(Server, Reliable)
	void Server_FireShot(FVector_NetQuantize Origin, FVector_NetQuantizeNormal Direction);

	UFUNCTION(Client, Reliable)
	void Client_Message(const FString& Text, bool bPositive);

	/** Éclair et traçante d'un tir (chez tous). */
	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_Shot(FVector_NetQuantize Muzzle, FVector_NetQuantize End);

	UPROPERTY(ReplicatedUsing = OnRep_Vest)
	bool bVestWorn = false;

	UPROPERTY(Replicated)
	float PlateHealth[2];

	UPROPERTY(Replicated)
	float FuelSeconds = 0.f;

	UPROPERTY(ReplicatedUsing = OnRep_Flaming)
	bool bFlaming = false;

	/** Descente en tyrolienne : la corde, le sens (+1 vers B), le départ (0..1) et l'heure serveur du départ. */
	UPROPERTY(ReplicatedUsing = OnRep_Ride)
	TObjectPtr<ASelvaZipline> RideLine;

	UPROPERTY(Replicated)
	int8 RideDirection = 0;

	UPROPERTY(Replicated)
	float RideStartAlpha = 0.f;

	UPROPERTY(Replicated)
	float RideStartTime = 0.f;

	UFUNCTION()
	void OnRep_Vest();

	UFUNCTION()
	void OnRep_Flaming();

	UFUNCTION()
	void OnRep_Ride();

private:
	UFUNCTION()
	void HandleItemUsed(const USelvaItemDefinition* Item, AActor* User);
	UFUNCTION()
	void HandleInventoryChanged();

	USelvaInventoryComponent* GetInventory() const;
	const USelvaItemDefinition* GetHeldWeapon() const;
	bool IsOwnerAlive() const;
	void GetEye(FVector& OutLocation, FVector& OutDirection) const;
	void ShowMessage(const FString& Text, bool bPositive = false);
	void Tell(const FString& Text, bool bPositive = false);
	float GetServerTime() const;

	/** Point du câble où pend le joueur pendant la descente, et si la descente est finie. */
	bool GetRidePoint(FVector& OutLocation) const;
	void ApplyRideMovement(bool bStart);
	void TickRide();

	void ServerFlameTick();
	void UpdateFlameVisual();
	void UpdateVestVisual();
	void UpdateAimedGear();
	void LocalFireOnce();

	// Serveur.
	float LastHarpoonServerTime = -100.f;
	float LastShotServerTime = -100.f;
	float LastZiplineServerTime = -100.f;
	float LastFlameNoiseTime = -100.f;
	FTimerHandle FlameTimer;

	// Joueur local.
	bool bHasPendingAnchor = false;
	FVector PendingAnchor = FVector::ZeroVector;
	bool bTriggerHeld = false;
	float LastLocalShotTime = -100.f;
	bool bScoped = false;
	float UnscopedFov = 90.f;
	FString Message;
	bool bMessagePositive = false;
	float MessageTime = -100.f;
	TWeakObjectPtr<AActor> AimedGear;
	bool bRideApplied = false;

	/** Formes provisoires : gilet sur le corps, flamme et lumière, éclair du tir. */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> VestMesh;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> FlameMeshes;
	TWeakObjectPtr<class UAudioComponent> FlameAudio;
	bool bFlameAudioOn = false;

	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> FlameLight;

	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> MuzzleLight;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Tracer;

	float MuzzleTime = -100.f;
};
