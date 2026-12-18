// Selva - feu de camp : allumage, combustible et cuisson, répliqués.
//
// Composant de chaque ASelvaBuildSite, actif seulement quand la structure est un feu de camp
// terminé (fonction Fire). Le serveur décide de tout ; les clients reconstruisent le visuel
// (flammes, lumière, viande sur le feu, fumée) à partir de quelques valeurs répliquées.
//
// Règles (genre survie de référence) :
//   - Un feu terminé est éteint, avec InitialFuel secondes de bois. E l'allume avec le briquet
//     (équipement de départ). Il brûle tant qu'il reste du combustible, puis s'éteint.
//   - Combustible : E en portant une bûche (+LogFuel s), ou E avec un bâton sélectionné dans
//     l'inventaire (+StickFuel s), dans la limite de MaxFuel.
//   - Cuisson : E avec un objet cuisable sélectionné (viande crue, Tab pour le choisir) le pose
//     sur le feu (MaxSlots places). Il cuit seulement quand le feu brûle : cru, puis cuit au bout
//     de CookSeconds (définition de l'objet), puis brûlé BurnSeconds plus tard. E reprend en
//     priorité ce qui est cuit ou brûlé. La couleur de la viande et la fumée montrent où on en est.
//   - Démonter le feu fait tomber au sol ce qui était dessus.
//
// Réseau : l'avancement de chaque morceau se calcule partout à partir de l'heure serveur
// (CookBase + temps écoulé depuis CookFrom tant que le feu brûle) : rien n'est envoyé pendant la
// cuisson, seulement quand l'état change (poser, reprendre, allumer, s'éteindre). Le chantier
// est dormant : chaque changement le réveille une fois (FlushNetDormancy).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SelvaSaveGame.h"
#include "SelvaCampfireComponent.generated.h"

class ASelvaBuildSite;
class UPointLightComponent;
class UStaticMeshComponent;
class USelvaInventoryComponent;
class ISelvaResourceHolder;

/** Un morceau posé sur le feu. */
USTRUCT()
struct FSelvaCookingSlot
{
	GENERATED_BODY()

	/** Objet cru posé (ex. RawMeat). */
	UPROPERTY()
	FName ItemId;

	/** Secondes de cuisson déjà acquises au moment CookFrom (ou au moment où le feu s'est éteint). */
	UPROPERTY()
	float CookBase = 0.f;

	/** Heure serveur à partir de laquelle la cuisson avance (feu allumé), négatif : en pause. */
	UPROPERTY()
	float CookFrom = -1.f;
};

UENUM()
enum class ESelvaCookState : uint8
{
	Raw,
	Cooked,
	Burnt,
};

UCLASS(ClassGroup = (Selva))
class SELVA_API USelvaCampfireComponent : public UActorComponent, public ISelvaSaveable
{
	GENERATED_BODY()

public:
	USelvaCampfireComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// --- Réglages -------------------------------------------------------------------------------
	/** Bois dans un feu qu'on vient de terminer (s). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Feu")
	float InitialFuel = 300.f;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Feu")
	float MaxFuel = 900.f;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Feu")
	float LogFuel = 240.f;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Feu")
	float StickFuel = 45.f;

	/** Morceaux sur le feu en même temps. */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Feu", meta = (ClampMin = "1", ClampMax = "8"))
	int32 MaxSlots = 4;

	// --- Lecture (partout) -------------------------------------------------------------------
	/** Vrai si la structure est un feu de camp terminé. */
	bool IsFireStructure() const;
	bool IsLit() const { return bLit; }
	/** Combustible restant (s). */
	float GetFuelRemaining() const;
	const TArray<FSelvaCookingSlot>& GetSlots() const { return Slots; }
	/** Secondes de cuisson du morceau Index (heure serveur). */
	float GetCookSeconds(int32 Index) const;
	ESelvaCookState GetCookState(int32 Index) const;
	/** 0..1 jusqu'à cuit, 1..2 jusqu'à brûlé. */
	float GetCookProgress(int32 Index) const;
	/** Ce que ferait E pour ce joueur (texte du HUD), même ordre de priorité que le serveur. */
	FString DescribeInteraction(const USelvaInventoryComponent* Inventory, const ISelvaResourceHolder* Holder) const;

	// --- Serveur -----------------------------------------------------------------------------
	/**
	 * E sur le feu : reprendre ce qui est cuit, poser l'objet cuisable sélectionné, allumer,
	 * ajouter une bûche portée ou le bâton sélectionné. SelectedItem : objet sélectionné dans
	 * l'inventaire du client (la sélection est locale), vérifié ici. Renvoie le message à afficher ;
	 * bOutPositive : action réussie. La cadence est contrôlée par l'appelant.
	 */
	FString ServerInteract(USelvaInventoryComponent* Inventory, ISelvaResourceHolder* Holder, FName SelectedItem, bool& bOutPositive);

	/** Serveur : allume (si du combustible reste). */
	bool ServerLight();
	/** Serveur : ajoute du combustible (s), renvoie false si le feu est déjà plein. */
	bool ServerAddFuel(float Seconds);
	/** Serveur : pose un objet cuisable, renvoie false s'il n'y a plus de place. */
	bool ServerPlaceItem(FName ItemId);
	/** Serveur : démontage, ce qui est sur le feu tombe au sol. */
	void ServerDropContents();
	/** Serveur, test : avance la cuisson de tous les morceaux de Seconds (feu allumé seulement). */
	void ServerDebugAdvance(float Seconds);
	/** Serveur : étouffé (mottes de terre jetées par les mutants, mémoire de la forêt feu 2). */
	void ServerSmother() { ServerExtinguish(); }
	/** Serveur, test : règle le bois restant (s). */
	void ServerDebugSetFuel(float Seconds);

	/** Sauvegarde : allumé, bois restant, morceaux posés et leur cuisson acquise (en secondes). */
	virtual void SerializeForSave(FArchive& Ar) override;

	/** Appelé par ASelvaBuildSite quand la fonction de la structure change (feu terminé ou non). */
	void RefreshVisual();
	/** Sons du feu (boucle, grésillement de la viande, allumage), sur chaque machine. */
	void UpdateFireAudio();
	TWeakObjectPtr<class UAudioComponent> FireAudio;
	TWeakObjectPtr<class UAudioComponent> CookAudio;
	bool bAudioLit = false;

protected:
	UPROPERTY(ReplicatedUsing = OnRep_State)
	bool bLit = false;

	/** Combustible restant à l'heure FuelRefTime (s). */
	UPROPERTY(ReplicatedUsing = OnRep_State)
	float FuelSeconds = 300.f;

	UPROPERTY(ReplicatedUsing = OnRep_State)
	float FuelRefTime = 0.f;

	UPROPERTY(ReplicatedUsing = OnRep_State)
	TArray<FSelvaCookingSlot> Slots;

	UFUNCTION()
	void OnRep_State();

private:
	float ServerNow() const;
	ASelvaBuildSite* GetSite() const;
	void MarkChanged();
	/** Serveur : éteint le feu (plus de combustible), la cuisson se fige. */
	void ServerExtinguish();
	void ScheduleBurnOut();
	/** Serveur : reprend un morceau, renvoie l'objet obtenu (None si l'inventaire est plein). */
	FName ServerTakeSlot(int32 Index, USelvaInventoryComponent* Inventory);
	FName ResultFor(int32 Index) const;
	/** Place sur le feu du morceau Index (repère de la structure). */
	FVector SlotLocation(int32 Index) const;

	FTimerHandle BurnOutTimer;

	// Visuel (clients et hôte).
	void UpdateVisualTick(float DeltaTime);
	void ClearVisual();
	bool bVisualActive = false;
	float FlickerTime = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> Light;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Flames;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> FoodMeshes;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Smoke;
	TArray<float> SmokeAge;
	float SmokeSpawnTimer = 0.f;
};
