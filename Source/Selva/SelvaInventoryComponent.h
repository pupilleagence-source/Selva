// Selva - inventaire du joueur, serveur autoritaire, répliqué au seul propriétaire.
//
// Contenu : une pile par objet (identifiant + quantité). La limite est le POIDS total (MaxWeight),
// pas le nombre : 1000 flèches et rien d'autre, c'est possible. Au-delà de 75 % de la charge, on
// marche un peu moins vite (x0,9) : assez pour pousser à faire une base, pas pour bloquer.
// Un objet unique (pièces, équipement de départ) n'existe qu'une fois.
// Les bûches restent portées à bras (PlayerState, 2 max) : l'inventaire les refuse.
// Équipement de départ (briquet, couteau, GPS) : donné à l'apparition, ne se lâche pas, gardé à la mort.
// Viande crue : pourrit (devient avariée) un cycle jour-nuit après avoir été obtenue ; cuite, jamais.
// Mort : tout sauf l'équipement de départ part dans un sac (ASelvaItemBag), voir ASelvaGameMode.
//
// Le client demande (Request*), le serveur vérifie (portée, quantités, cadence) et applique.
// Utiliser un objet : nourriture/boisson -> USelvaSurvivalComponent::Eat / Drink, soin -> Heal,
// objet à examiner -> inspection locale (I) ; les autres catégories (arme, munitions, pile)
// déclenchent OnItemUsed sur le serveur pour les futurs systèmes (équipement, lampe).
//
// Touches (ASelvaCharacter) : Tab objet suivant, Q utiliser, X lâcher, I examiner (souris : tourner).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SelvaInventoryComponent.generated.h"

class ASelvaItemPickup;
class ASelvaItemBag;
class USelvaItemDefinition;
class UStaticMeshComponent;
class UTexture2D;

USTRUCT(BlueprintType)
struct FSelvaItemStack
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Inventaire")
	FName ItemId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Inventaire")
	int32 Count = 0;

	/** Heure serveur où la pile pourrit (0 = jamais). Pour une pile fusionnée : la plus proche. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Inventaire")
	float SpoilAt = 0.f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FSelvaInventoryChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSelvaItemUsed, const USelvaItemDefinition*, Item, AActor*, User);

UCLASS(ClassGroup = (Selva), meta = (BlueprintSpawnableComponent))
class SELVA_API USelvaInventoryComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USelvaInventoryComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// --- Lecture (serveur et client propriétaire) -----------------------------------------------
	const TArray<FSelvaItemStack>& GetSlots() const { return Slots; }
	UFUNCTION(BlueprintPure, Category = "Selva|Inventaire") int32 CountOf(FName ItemId) const;
	/** Combien d'unités de cet objet peuvent encore entrer. */
	UFUNCTION(BlueprintPure, Category = "Selva|Inventaire") int32 RoomFor(FName ItemId) const;
	/** Poids porté (kg) et maximum. */
	UFUNCTION(BlueprintPure, Category = "Selva|Inventaire") float GetCurrentWeight() const;
	/** Charge maximale réelle : MaxWeight, x BackpackFactor avec le grand sac à dos. */
	UFUNCTION(BlueprintPure, Category = "Selva|Inventaire") float GetMaxWeight() const;
	/**
	 * Ralentissement dû à la charge, progressif : 1 jusqu'à OverweightStart (part du maximum), puis
	 * descend en douceur jusqu'à OverweightSpeedFactor à pleine charge.
	 */
	float GetSpeedFactor() const;
	int32 GetSelectedSlot() const { return SelectedSlot; }
	const FSelvaItemStack* GetSelectedStack() const { return Slots.IsValidIndex(SelectedSlot) ? &Slots[SelectedSlot] : nullptr; }

	// --- Serveur ---------------------------------------------------------------------------------
	/** Ajoute jusqu'à Count unités ; renvoie le nombre réellement ajouté. */
	/** SpoilAt : heure serveur où l'objet pourrit ; négatif = objet frais (calculé ici). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Inventaire") int32 AddItem(FName ItemId, int32 Count, float SpoilAt = -1.f);
	/** Retire Count unités si elles y sont toutes ; sinon ne change rien et renvoie false. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Inventaire") bool RemoveItem(FName ItemId, int32 Count);
	/** Lâche tout au sol sauf l'équipement de départ (déconnexion). */
	void DropAll();
	/** Mort : met tout sauf l'équipement de départ et les outils clés (bKeptOnDeath) dans un sac posé en Where. */
	ASelvaItemBag* DropIntoBag(const FVector& Where, const FString& OwnerName);
	/** Donne l'équipement de départ manquant (apparition). */
	void GrantStarterGear();
	/** Chargement d'une partie : remplace tout le contenu (SpoilAt en heure serveur), puis redonne l'équipement de départ manquant. */
	void RestoreFromSave(const TArray<FSelvaItemStack>& Stacks);

	UPROPERTY(BlueprintAssignable, Category = "Selva|Inventaire") FSelvaInventoryChanged OnInventoryChanged;
	/** Serveur : un objet sans effet direct a été utilisé (arme, munitions, pile...). */
	UPROPERTY(BlueprintAssignable, Category = "Selva|Inventaire") FSelvaItemUsed OnItemUsed;

	// --- Client propriétaire : demandes ---------------------------------------------------------
	void RequestPickup(ASelvaItemPickup* Pickup);
	void RequestUseSelected();
	void RequestDropSelected();
	void SelectNext();
	/** Sélectionne une pile (écran d'inventaire). */
	void SetSelectedSlot(int32 Index);

	// --- Inspection (locale, rien sur le réseau) -----------------------------------------------
	/** Ouvre/ferme l'inspection de l'objet sélectionné s'il est examinable. */
	void ToggleInspect();
	bool IsInspecting() const { return InspectMesh != nullptr; }
	/** Tourne l'objet examiné (entrée souris). */
	void AddInspectRotation(const FVector2D& Delta);

	// --- Lecture d'un document (locale) : croquis, notes, en plein écran -----------------------
	/** Ouvre/ferme le document sélectionné (objet avec ReadImage). */
	void ToggleRead();
	void CloseRead() { ReadTexture = nullptr; }

	/** Serveur, tests : ramasse comme la touche E (mêmes règles). */
	void DebugPickup(ASelvaItemPickup* Pickup);
	bool IsReading() const { return ReadTexture != nullptr; }
	UTexture2D* GetReadTexture() const { return ReadTexture; }

	/** Dernier message (refus) à afficher, vide si expiré. */
	FString GetMessage() const;

	/** Charge maximale (kg). Ex. 30 pierres + 30 bâtons ; ou 1000 flèches. */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Inventaire", meta = (ClampMin = "1"))
	float MaxWeight = 40.f;

	/** Grand sac à dos (trouvé au cimetière de bateaux) : charge maximale multipliée. */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Inventaire", meta = (ClampMin = "1"))
	float BackpackFactor = 1.5f;

	/** Vitesse à pleine charge (le ralentissement commence à OverweightStart). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Inventaire")
	float OverweightSpeedFactor = 0.8f;

	/** Part de la charge maximale à partir de laquelle on ralentit. */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Inventaire", meta = (ClampMin = "0", ClampMax = "1"))
	float OverweightStart = 0.6f;

	/** Garde-fou réseau : piles différentes au plus. */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Inventaire", meta = (ClampMin = "1"))
	int32 MaxSlots = 64;

	/** Portée de ramassage (cm, marge de latence comprise). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Inventaire")
	float PickupRange = 450.f;

protected:
	UFUNCTION(Server, Reliable) void Server_PickupItem(ASelvaItemPickup* Pickup);
	UFUNCTION(Server, Reliable) void Server_UseItem(FName ItemId);
	UFUNCTION(Server, Reliable) void Server_DropItem(FName ItemId, int32 Count);
	UFUNCTION(Client, Reliable) void Client_Message(const FString& Text);

	UFUNCTION() void OnRep_Slots();

private:
	bool HasAuth() const;
	/** Cadence serveur : 10 demandes / s au plus. */
	bool ServerRateOk();
	void ShowMessage(const FString& Text);
	void ClampSelection();
	void EndInspect();
	/** Serveur : transforme les piles pourries (toutes les 5 s). */
	void CheckSpoilage();
	FTimerHandle SpoilTimer;

	UPROPERTY(ReplicatedUsing = OnRep_Slots, VisibleInstanceOnly, Category = "Selva|Inventaire")
	TArray<FSelvaItemStack> Slots;

	int32 SelectedSlot = 0;

	FString Message;
	float MessageTime = -100.f;

	float RateTokens = 10.f;
	float RateTime = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> InspectMesh;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> ReadTexture;
};
