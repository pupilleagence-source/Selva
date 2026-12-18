// Selva - état « vivant » d'une structure terminée (construction v2), un composant par ASelvaBuildSite.
//
//  - Points de vie : toute structure terminée en a (USelvaStructureRecipe::GetMaxHealth). Dégâts par
//    TakeDamage (créatures, feu, explosions...), destruction à 0 (rien n'est rendu, le contenu tombe),
//    réparation par E en apportant la ressource principale de la recette.
//  - Coffre : objets partagés entre tous les joueurs (répliqué à tous), limité en poids.
//  - Séchoir : viande ou poisson crus suspendus ; séchés au bout de DryingSeconds, ils ne pourrissent plus.
//  - Récupérateur d'eau : se remplit lentement, vite sous la pluie (selva.Construction.Rain ou météo
//    future) ; on y boit ou on remplit sa gourde.
//  - Pieux défensifs : blessent les créatures (Greffés, animaux) au contact, et s'usent.
//  - Pièges : collet (petit gibier), pieux à ressort (gibier et créatures), piège à mutant (immobilise
//    et blesse). Un piège déclenché se réarme par E (un bâton, ou une corde pour le piège à mutant).
//
// Serveur autoritaire ; l'état tient dans quelques propriétés répliquées. Sauvegardé par la sauvegarde
// des constructions (ISelvaSaveable), sans changer le format des fiches.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SelvaInventoryComponent.h"
#include "SelvaResources.h"
#include "SelvaSaveGame.h"
#include "SelvaStructureState.generated.h"

class ASelvaBuildSite;
class APawn;
class UStaticMeshComponent;
class USelvaStructureRecipe;

/** Un morceau suspendu au séchoir. */
USTRUCT(BlueprintType)
struct FSelvaDryingSlot
{
	GENERATED_BODY()

	/** Objet cru d'origine. */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Construction")
	FName ItemId;

	/** Heure serveur (AGameStateBase::GetServerWorldTimeSeconds) où il est sec. */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Construction")
	float DoneAt = 0.f;
};

UCLASS(ClassGroup = (Selva))
class SELVA_API USelvaStructureStateComponent : public UActorComponent, public ISelvaSaveable
{
	GENERATED_BODY()

public:
	USelvaStructureStateComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SerializeForSave(FArchive& Ar) override;

	// --- Serveur ---------------------------------------------------------------------------------

	/** La structure vient d'être terminée (ou rechargée terminée) : PV pleins, piège armé, minuteries. */
	void OnSiteCompleted();

	/** Dégâts ; à 0 PV la structure est détruite. Renvoie les dégâts appliqués. */
	float ApplyStructureDamage(float Amount, AActor* By);

	/** Réparation : consomme une unité de la ressource de réparation de Holder. */
	ESelvaActionResult Repair(ISelvaResourceHolder* Holder);

	/** PV rendus par une unité de ressource de réparation. */
	float GetRepairPerUnit() const;

	/**
	 * Utilisation par un joueur (coffre, séchoir, eau, piège). ItemId : objet choisi dans son sac (coffre :
	 * déposer cette pile) ; bAlt : variante (accroupi : tout reprendre du coffre, boire au lieu de remplir).
	 */
	ESelvaActionResult ServerUse(APawn* User, FName ItemId, bool bAlt);

	/** Coffre : ajoute jusqu'à Count unités (limite de poids) ; renvoie le nombre ajouté. */
	int32 ChestAdd(FName ItemId, int32 Count, float SpoilAt = 0.f);
	/** Coffre : retire Count unités si elles y sont. */
	bool ChestRemove(FName ItemId, int32 Count);

	/** Séchoir : suspend un morceau cru (Ok, StorageFull, Invalid). */
	ESelvaActionResult HangToDry(FName RawItemId);

	/** Pose au sol tout le contenu (coffre, séchoir), avant démontage ou destruction. */
	void DropContents();

	/** Pièges et pieux : un passage de détection (appelé par la minuterie ; public pour les tests). */
	void ServerScan();

	/** Piège : réarmé gratuitement (tests). */
	void DebugArm() { SetTrapArmed(true); }

	/** Eau : règle le niveau (tests). */
	void DebugSetWater(float Units);

	/** Séchoir : avance le séchage de Seconds (tests). */
	void DebugAgeDrying(float Seconds);

	/** Eau : gorgées gagnées par seconde (selon la pluie). */
	float GetFillRate() const;

	/** Eau : un passage de remplissage (minuterie ; public pour les tests). */
	void TickWater();

	// --- Lecture (partout) -----------------------------------------------------------------------

	float GetHealth() const { return Health; }
	float GetMaxHealth() const;
	bool IsDamaged() const { return Health > 0.f && Health < GetMaxHealth() - 0.5f; }
	const TArray<FSelvaItemStack>& GetChestItems() const { return ChestItems; }
	float GetChestWeight() const;
	float GetChestCapacity() const;
	int32 ChestCountOf(FName ItemId) const;
	const TArray<FSelvaDryingSlot>& GetDrying() const { return Drying; }
	int32 GetDryingCapacity() const;
	/** Morceaux secs prêts (selon l'heure serveur répliquée). */
	int32 CountDried() const;
	float GetWater() const { return Water; }
	float GetWaterCapacity() const;
	bool IsTrapArmed() const { return bTrapArmed; }

	/** Durée de séchage (s), selva.Construction.DryingSeconds ou un quart de cycle jour-nuit. */
	float GetDryingSeconds() const;

	/** Vrai s'il pleut (selva.Construction.Rain, en attendant une météo). */
	static bool IsRaining(const UWorld* World);

	/** Texte d'état pour le HUD (PV, contenu). */
	void DescribeState(TArray<FString>& OutLines) const;

	/** Invite E pour le HUD (vide si rien). */
	FString DescribeUse(const APawn* Viewer) const;

private:
	ASelvaBuildSite* GetSite() const;
	const USelvaStructureRecipe* GetRecipe() const;
	float ServerNow() const;
	void MarkChanged();
	void SetTrapArmed(bool bArmed);
	void TickDrying();
	void ReleaseHeld();
	void RefreshVisual();

	ESelvaActionResult UseChest(APawn* User, FName ItemId, bool bAlt);
	ESelvaActionResult UseDryingRack(APawn* User);
	ESelvaActionResult UseWater(APawn* User, bool bAlt);
	ESelvaActionResult UseTrap(APawn* User);

	UFUNCTION() void OnRep_State();

	UPROPERTY(ReplicatedUsing = OnRep_State, VisibleInstanceOnly, Category = "Selva|Construction")
	float Health = 0.f;

	UPROPERTY(ReplicatedUsing = OnRep_State, VisibleInstanceOnly, Category = "Selva|Construction")
	TArray<FSelvaItemStack> ChestItems;

	UPROPERTY(ReplicatedUsing = OnRep_State, VisibleInstanceOnly, Category = "Selva|Construction")
	TArray<FSelvaDryingSlot> Drying;

	UPROPERTY(ReplicatedUsing = OnRep_State, VisibleInstanceOnly, Category = "Selva|Construction")
	float Water = 0.f;

	UPROPERTY(ReplicatedUsing = OnRep_State, VisibleInstanceOnly, Category = "Selva|Construction")
	bool bTrapArmed = false;

	FTimerHandle ScanTimer;
	FTimerHandle SlowTimer;

	/** Pieux : dernière blessure par victime (cadence). */
	TMap<TWeakObjectPtr<AActor>, float> LastHit;

	/** Piège à mutant : créature tenue et heure de libération. */
	TWeakObjectPtr<APawn> Held;
	float HeldUntil = 0.f;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> ContentMeshes;
};
