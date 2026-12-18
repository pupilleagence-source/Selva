// Selva - objet posé au sol, ramassable (E), répliqué.
//
// Placé dans le niveau (régler ItemId et Count dans les détails) ou créé par le serveur quand
// un joueur lâche un objet. Le ramassage passe par USelvaInventoryComponent::Server_PickupItem.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemPickup.generated.h"

class UMeshComponent;
class UStaticMeshComponent;
class USelvaItemDefinition;

UCLASS()
class SELVA_API ASelvaItemPickup : public AActor
{
	GENERATED_BODY()

public:
	ASelvaItemPickup();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	/** Serveur : crée un objet au sol (posé sur le sol sous Location). */
	static ASelvaItemPickup* SpawnPickup(UWorld* World, FName ItemId, int32 Count, const FVector& Location, float Yaw);

	FName GetItemId() const { return ItemId; }
	int32 GetCount() const { return Count; }
	const USelvaItemDefinition* GetDefinition() const;

	/** Serveur : retire jusqu'à Amount unités ; détruit l'objet quand il est vide. */
	void RemoveCount(int32 Amount);
	bool IsEmpty() const { return Count <= 0; }

	/** Serveur : met dans l'inventaire ce qui rentre (le reste demeure). Renvoie le nombre pris. */
	virtual int32 TransferTo(USelvaInventoryComponent* Inventory);
	/** Texte affiché quand on le vise. */
	virtual FString GetLabel() const;
	virtual bool IsBag() const { return false; }

	/** Serveur : heure où l'objet pourrit (0 = jamais), transmise à l'inventaire au ramassage. */
	float SpoilAt = 0.f;

	/** Objet du catalogue (voir SelvaItems::Ids). */
	UPROPERTY(EditAnywhere, ReplicatedUsing = OnRep_Item, Category = "Selva|Objet")
	FName ItemId = TEXT("Stone");

	UPROPERTY(EditAnywhere, Replicated, Category = "Selva|Objet", meta = (ClampMin = "1"))
	int32 Count = 1;

protected:
	UFUNCTION()
	void OnRep_Item();

	void RefreshVisual();

	UPROPERTY(VisibleAnywhere, Category = "Selva|Objet")
	TObjectPtr<UStaticMeshComponent> Mesh;

	/**
	 * Vrai modèle 3D de l'objet (SelvaPropVisuals), posé à plat sur le sol. Mesh devient alors une
	 * boîte invisible à sa taille, qui garde la visée (E) ; sans modèle, Mesh montre la forme provisoire.
	 */
	UPROPERTY(Transient)
	TObjectPtr<UMeshComponent> Model;
};

/**
 * Sac laissé à la mort d'un joueur : tout son inventaire sauf l'équipement de départ.
 * E le vide dans l'inventaire de celui qui le ramasse, dans la limite du poids ; il disparaît vide.
 */
UCLASS()
class SELVA_API ASelvaItemBag : public ASelvaItemPickup
{
	GENERATED_BODY()

public:
	ASelvaItemBag();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual int32 TransferTo(USelvaInventoryComponent* Inventory) override;
	virtual FString GetLabel() const override;
	virtual bool IsBag() const override { return true; }

	static ASelvaItemBag* SpawnBag(UWorld* World, TArray<FSelvaItemStack>&& Contents, const FVector& Location, const FString& OwnerName);

	/** Serveur : contenu (sauvegarde). */
	const TArray<FSelvaItemStack>& GetContents() const { return Contents; }
	const FString& GetOwnerName() const { return OwnerName; }

	/** Serveur : joueur à qui appartient le sac de mort (repère GPS effacé quand le sac est vidé). */
	TWeakObjectPtr<APlayerState> OwnerState;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

protected:
	/** Contenu (serveur). */
	TArray<FSelvaItemStack> Contents;

	UPROPERTY(Replicated)
	FString OwnerName;
};
