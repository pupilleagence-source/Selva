// Selva - types de ressources et abstraction « réserve de ressources » d'un joueur.
//
// Tout ce qui consomme ou donne des ressources (construction, ramassage, annulation) passe par
// ISelvaResourceHolder, jamais par un compteur précis. Aujourd'hui le PlayerState garde un simple
// compteur de bûches ; demain, des bûches portées à l'épaule ou un inventaire pourront
// implémenter la même interface sans toucher au système de construction.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "SelvaResources.generated.h"

UENUM(BlueprintType)
enum class ESelvaResource : uint8
{
	Log UMETA(DisplayName = "Bûche"),
	// Les ressources suivantes vivent dans l'inventaire (USelvaInventoryComponent), sous l'ItemId
	// donné par SelvaResources::GetItemId. Ajouter une ressource = une valeur ici + un objet du catalogue.
	Stick UMETA(DisplayName = "Bâton"),
	Stone UMETA(DisplayName = "Pierre"),
	Rope UMETA(DisplayName = "Corde"),
	// Roche : portée à deux mains comme les bûches (ASelvaRock, compteur du PlayerState), jamais dans le sac.
	Rock UMETA(DisplayName = "Roche"),
	// Caillou : petit, dans l'inventaire (ItemId « Pebble »).
	Pebble UMETA(DisplayName = "Caillou"),
};

/**
 * Résultat d'une action de construction / ressource demandée au serveur. Le serveur le renvoie
 * au client (ASelvaCharacter::Client_ActionResult) pour l'afficher dans le HUD.
 */
UENUM(BlueprintType)
enum class ESelvaActionResult : uint8
{
	Ok,
	TooFar,        // pose : trop loin
	Obstructed,    // pose : obstrué (arbre, rocher, construction)
	NotGround,     // pose : pas sur un sol naturel
	TooSteep,      // pose : sol trop pentu ou irrégulier
	NoResource,    // plus de ressource (ou plus rien d'attendu)
	OutOfReach,    // hors de portée
	TooManyPlans,  // trop de plans en cours
	TooFast,       // cadence dépassée
	HandsFull,     // déjà le maximum de bûches (ou de roches) portées, ou les mains prises par l'autre
	Invalid,       // cible invalide (supprimée, terminée...)
	StorageFull,   // râtelier plein
	StorageEmpty,  // râtelier vide
	NotReady,      // structure : action indisponible pour l'instant (repos trop récent...)
	Rested,        // couchage : repos pris (message positif, sans son de refus)
	Repaired,      // structure : réparée d'une unité (message positif)
	NoRoom,        // inventaire plein (reprise d'un coffre, d'un séchoir...)
	NothingToDo,   // structure : rien à prendre ni à déposer
};

/** Une quantité d'une ressource (coût d'une recette, restitution, etc.). */
USTRUCT(BlueprintType)
struct FSelvaResourceAmount
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Selva|Ressources")
	ESelvaResource Resource = ESelvaResource::Log;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Selva|Ressources", meta = (ClampMin = "0"))
	int32 Count = 0;
};

UINTERFACE(MinimalAPI, NotBlueprintable)
class USelvaResourceHolder : public UInterface
{
	GENERATED_BODY()
};

class SELVA_API ISelvaResourceHolder
{
	GENERATED_BODY()

public:
	/** Quantité disponible (lisible partout si l'implémentation est répliquée). */
	virtual int32 GetResourceCount(ESelvaResource Resource) const = 0;

	/** Serveur : retire Count unités si possible ; sinon ne change rien et renvoie false. */
	virtual bool TryConsumeResource(ESelvaResource Resource, int32 Count) = 0;

	/** Serveur : ajoute Count unités (dans la limite de la capacité). */
	virtual void GiveResource(ESelvaResource Resource, int32 Count) = 0;

	/** Nombre maximum d'unités portables. */
	virtual int32 GetResourceCapacity(ESelvaResource Resource) const { return MAX_int32; }
};

namespace SelvaResources
{
	/** Nom affiché (« Bûches », etc.). */
	SELVA_API FString GetDisplayName(ESelvaResource Resource, bool bPlural = true);

	/** Texte court affiché au joueur pour un résultat (vide pour Ok). */
	SELVA_API FString GetResultText(ESelvaActionResult Result);

	/** Classe d'objet au sol qui représente une unité de cette ressource (pour la restitution). */
	SELVA_API TSubclassOf<AActor> GetPickupClass(ESelvaResource Resource);

	/** Objet d'inventaire correspondant (NAME_None pour les bûches et les roches, portées à bras). */
	SELVA_API FName GetItemId(ESelvaResource Resource);

	/** Vrai pour ce qui se porte à bras (bûches, roches) plutôt que dans le sac. */
	inline bool IsCarriedInHands(ESelvaResource Resource) { return Resource == ESelvaResource::Log || Resource == ESelvaResource::Rock; }

	/** Serveur : pose au sol Count unités de la ressource près de Location (bûches, roches, ou objet ramassable). */
	SELVA_API void SpawnOnGround(UWorld* World, ESelvaResource Resource, int32 Count, const FVector& Location, float Yaw);
}
