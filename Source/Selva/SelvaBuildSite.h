// Selva - chantier de construction répliqué (et aperçu fantôme local), piloté par une recette.
//
// Cycle de vie :
//   1. Aperçu (local, non répliqué) : suit la visée du joueur en mode construction, teinté
//      vert/rouge selon la validité de l'emplacement (ASelvaBuildSite::EvaluatePlacement).
//   2. Chantier (créé par le serveur, répliqué) : les pièces non construites sont translucides,
//      traversables mais visables. N'importe quel joueur y dépose des ressources (E) ; chaque
//      pièce se construit quand sa ressource est apportée. Le chantier n'a pas de propriétaire :
//      il survit au départ du joueur qui l'a posé.
//   3. Pièce construite : elle ne devient solide (collision joueurs) que lorsque personne ne se
//      tient dedans ; sinon le serveur réessaie toutes les 0,25 s et le HUD affiche « Écartez-vous ».
//      Les bûches au sol prises dans la pièce sont poussées hors de l'emprise.
//   Annulation (serveur) : le chantier est marqué supprimé (plus aucun dépôt accepté), puis
//   disparaît et les ressources déjà apportées retombent au sol.
//   4. Structure terminée : selon la fonction de la recette, E range/reprend des bûches (râtelier),
//      ouvre/ferme (porte), fait se reposer (couchage) ; un feu de camp terminé s'allume, se nourrit de
//      bois et cuit la viande (USelvaCampfireComponent). C maintenu la
//      démonte : tout son coût (et ce qui y est rangé) retombe au sol.
//
// Réseau : l'état tient dans quelques propriétés répliquées (RecipeId, PiecesBuilt, UnitsInCurrentPiece,
// SolidPieces, StoredUnits, bDoorOpen) et le visuel est entièrement reconstruit à partir d'elles (OnRep). Un joueur qui
// rejoint en cours de partie, ou qui revient dans la zone, voit donc exactement le même chantier,
// sans son. Le chantier est « dormant » (aucun coût réseau) entre deux changements, et n'est
// répliqué qu'aux joueurs à moins de NetCullDistance.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaResources.h"
#include "SelvaStructureRecipe.h"
#include "SelvaBuildSite.generated.h"

class USelvaStructureRecipe;
class USoundBase;
class UStaticMeshComponent;
class UPointLightComponent;
class USelvaCampfireComponent;
class USelvaStructureStateComponent;

/** Point d'accroche offert par une structure (aimantation, voir ESelvaSnapRole). */
struct FSelvaSnapSocket
{
	FVector Location = FVector::ZeroVector;
	float Yaw = 0.f;
	/** Rôles acceptés (masque de bits 1 << ESelvaSnapRole). */
	uint32 Accepts = 0;
	/** Le lacet peut tourner par quarts de tour (escalier). */
	bool bAnyQuarter = false;
	/** Le lacet peut se retourner (mur, porte : sens de la face avant). */
	bool bFlip = false;
};

/** Résultat d'un test de pose. */
USTRUCT(BlueprintType)
struct FSelvaPlacementResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Construction")
	bool bValid = false;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Construction")
	ESelvaActionResult Code = ESelvaActionResult::Invalid;

	/** Point au sol retenu (origine de la structure). */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Construction")
	FVector Location = FVector::ZeroVector;

	/** Vrai quand la structure s'accroche à un emplacement qui impose son angle (barricade) : utiliser SnapYaw. */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Construction")
	bool bSnapped = false;

	UPROPERTY(BlueprintReadOnly, Category = "Selva|Construction")
	int32 SnapYaw = 0;

	/** Raison du refus, affichable (vide si valide). */
	UPROPERTY(BlueprintReadOnly, Category = "Selva|Construction")
	FString Reason;
};

UCLASS()
class SELVA_API ASelvaBuildSite : public AActor
{
	GENERATED_BODY()

public:
	ASelvaBuildSite();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Arrondit un point au centimètre (forme envoyée au serveur). */
	static FVector QuantizePoint(const FVector& Point);

	/** Vrai si l'acteur est un sol naturel (Landscape, ou acteur tagué « Sol » / « Ground »). */
	static bool IsGroundActor(const AActor* Actor);

	/**
	 * Teste un emplacement : distance au constructeur, sol naturel (pente, écart de hauteur aux
	 * coins), obstacles dans l'emprise (arbres, rochers, structures et chantiers ; le sol, les bûches
	 * et les joueurs sont ignorés). DesiredPoint est arrondi au cm et Yaw est un nombre entier de
	 * degrés : l'aperçu local et la validation serveur appellent cette fonction avec exactement les
	 * mêmes valeurs.
	 */
	static FSelvaPlacementResult EvaluatePlacement(const UWorld* World, const USelvaStructureRecipe* Recipe,
		const FVector& DesiredPoint, int32 YawDegrees, const FVector& BuilderLocation, const TArray<const AActor*>& IgnoredActors,
		float DistanceTolerance = 0.f);

	// --- Aperçu local ----------------------------------------------------------------------

	/** Crée un aperçu fantôme local (non répliqué, sans collision). */
	static ASelvaBuildSite* SpawnPreview(UWorld* World, USelvaStructureRecipe* InRecipe, const FTransform& Transform);
	void SetPreviewValid(bool bValid);

	// --- Serveur -----------------------------------------------------------------------------

	/** Serveur : crée un chantier répliqué. */
	static ASelvaBuildSite* SpawnSite(UWorld* World, USelvaStructureRecipe* InRecipe, const FVector& Location, float Yaw, APawn* Builder);

	/** Serveur : nombre de chantiers non terminés et non supprimés. */
	static int32 CountPlansInProgress(const UWorld* World);

	/** Serveur : apporte une unité de la ressource attendue (Ok, ou la raison du refus). */
	ESelvaActionResult DepositResource(ESelvaResource Resource);

	/** Serveur : supprime le chantier (non terminé) et fait retomber au sol les ressources apportées. */
	ESelvaActionResult CancelAndRefund();

	/** Serveur : démonte une structure terminée ; tout son coût et ce qui y est rangé retombent au sol. */
	ESelvaActionResult Dismantle();

	/** Dégâts (créatures, explosions, outils...) : voir USelvaStructureStateComponent. Les coups des joueurs sont ignorés. */
	virtual float TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	/** Serveur : PV à zéro : la structure s'écroule ; rien n'est rendu, son contenu tombe au sol. */
	void DestroyByDamage(AActor* By);

	/** Points d'accroche offerts par cette structure (repère monde) ; vide tant qu'elle n'a aucune pièce construite. */
	void GetSnapSockets(TArray<FSelvaSnapSocket>& Out) const;

	/**
	 * Aimantation : cherche, près de DesiredPoint, un point d'accroche d'une structure existante qui accepte la
	 * recette. Même entrées que EvaluatePlacement (déterministe, client et serveur).
	 */
	static bool FindSnap(const UWorld* World, const USelvaStructureRecipe* Recipe, const FVector& DesiredPoint, int32 YawDegrees,
		const TArray<const AActor*>& IgnoredActors, FVector& OutLocation, int32& OutYaw);

	/** Barricade (chantier) posée sur l'emplacement de grotte Socket, ou nullptr. */
	static ASelvaBuildSite* FindBarricadeOn(const AActor* Socket);

	/** État de la structure terminée (PV, coffre, séchoir, eau, piège). */
	USelvaStructureStateComponent* GetState() const { return State; }

	/** Part des ressources rendue au démontage d'une structure intacte (multipliée par sa solidité restante). */
	static constexpr float DismantleRefundRatio = 0.5f;

	/** Serveur : la structure a brûlé (feu de lance-flammes) : rien n'est rendu, le contenu d'un feu tombe au sol. */
	void BurnDown();

	/** Structure en bois (bûches ou bâtons dans son coût, pas un feu) : elle peut prendre feu. */
	bool IsFlammable() const;

	/** Serveur, stockage : range une unité (Ok, StorageFull, ou Invalid si ce n'est pas un stockage terminé). */
	ESelvaActionResult StoreUnit();

	/** Serveur, stockage : retire une unité (Ok ou StorageEmpty). */
	ESelvaActionResult TakeUnit();

	/** Serveur, porte : ouvre ou ferme. */
	ESelvaActionResult ToggleDoor();

	/** Serveur, test : apporte Units unités d'un coup (-1 = tout) (fonction de débogage). */
	void DebugDeposit(int32 Units);

	/** Serveur, chargement d'une partie : remet l'avancement et l'état (râtelier, porte), sans son. */
	void RestoreFromSave(int32 InPiecesBuilt, int32 InUnitsInCurrentPiece, int32 InStoredUnits, bool bInDoorOpen);

	// --- Lecture (partout) -------------------------------------------------------------------

	USelvaStructureRecipe* GetRecipe() const { return Recipe; }
	FName GetRecipeId() const { return RecipeId; }
	int32 GetPiecesBuilt() const { return PiecesBuilt; }
	int32 GetUnitsInCurrentPiece() const { return UnitsInCurrentPiece; }

	/** Fonction de la structure (None tant qu'elle n'est pas terminée). */
	ESelvaStructureFunction GetActiveFunction() const;
	int32 GetStoredUnits() const { return StoredUnits; }
	int32 GetStorageCapacity() const;
	bool IsDoorOpen() const { return bDoorOpen; }
	bool IsPreview() const { return bPreview; }
	bool IsComplete() const;
	/** Serveur : annulé (en cours de destruction). */
	bool IsRemoved() const { return bRemoved; }

	/** Des pièces construites attendent que les joueurs s'écartent pour devenir solides. */
	bool IsWaitingForClearance() const { return SolidPieces < PiecesBuilt; }

	/** Vrai si le point est dans l'emprise (agrandie de Margin). */
	bool IsInsideFootprint(const FVector& Point, float Margin = 0.f) const;

	/** Vrai si ce composant est une pièce traversable (à construire, ou construite en attente). */
	bool IsPassThroughComponent(const UPrimitiveComponent* Component) const;

	/** Feu de camp (allumage, combustible, cuisson) : actif seulement pour un feu terminé. */
	USelvaCampfireComponent* GetCampfire() const { return Campfire; }

	/** Ressource attendue pour la prochaine pièce (false si terminé). */
	bool GetNeededResource(ESelvaResource& OutResource) const;

	/** Unités déjà apportées / requises pour une ressource. */
	int32 GetDelivered(ESelvaResource Resource) const;
	int32 GetRequired(ESelvaResource Resource) const;

protected:
	/** Recette, par identifiant (SelvaBuild::Find) : les recettes créées en code n'ont pas d'adresse réseau. */
	UPROPERTY(ReplicatedUsing = OnRep_Recipe, VisibleInstanceOnly, Category = "Selva|Construction")
	FName RecipeId;

	UPROPERTY(Transient, VisibleInstanceOnly, Category = "Selva|Construction")
	TObjectPtr<USelvaStructureRecipe> Recipe;

	/** Stockage : unités rangées. */
	UPROPERTY(ReplicatedUsing = OnRep_Function, VisibleInstanceOnly, Category = "Selva|Construction")
	int32 StoredUnits = 0;

	/** Porte : ouverte. */
	UPROPERTY(ReplicatedUsing = OnRep_Function, VisibleInstanceOnly, Category = "Selva|Construction")
	bool bDoorOpen = false;

	/** Nombre de pièces entièrement construites (dans l'ordre de la recette). */
	UPROPERTY(ReplicatedUsing = OnRep_Progress, VisibleInstanceOnly, Category = "Selva|Construction")
	int32 PiecesBuilt = 0;

	/** Unités déjà apportées pour la pièce en cours (pièces qui demandent plusieurs unités). */
	UPROPERTY(ReplicatedUsing = OnRep_Progress, VisibleInstanceOnly, Category = "Selva|Construction")
	int32 UnitsInCurrentPiece = 0;

	/** Pièces construites ET solides (collision joueurs). <= PiecesBuilt. */
	UPROPERTY(ReplicatedUsing = OnRep_Progress, VisibleInstanceOnly, Category = "Selva|Construction")
	int32 SolidPieces = 0;

	/**
	 * Heure serveur du dernier dépôt. Un client ne joue sons et effets que si le changement est
	 * récent (< 1 s) : un état reçu en retard (retour dans la zone, arrivée en cours de partie)
	 * s'affiche directement, sans son.
	 */
	UPROPERTY(Replicated)
	float LastProgressServerTime = -100.f;

	UFUNCTION()
	void OnRep_Recipe();

	UFUNCTION()
	void OnRep_Progress();

	UFUNCTION()
	void OnRep_Function();

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Son")
	TObjectPtr<USoundBase> DepositSound;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Son")
	TObjectPtr<USoundBase> CompleteSound;

private:
	/** (Re)crée les maillages à partir de la recette (même code sur serveur et clients). */
	void BuildMeshes();

	/** Applique l'état (pièces solides / translucides) ; bAnimate joue sons et « pop ». */
	void RefreshVisual(bool bAnimate);

	/** Serveur : passe les pièces gratuites (Amount = 0) à partir de la pièce courante. */
	void SkipFreePieces();
	void MarkBarricadeSocket(bool bBuilt);

	/** Serveur : rend solides les pièces construites dont l'emprise est libre de joueurs. */
	void TrySolidify();

	/** Serveur : vrai si un joueur se tient dans un maillage de la pièce. */
	bool PieceOverlapsPawn(int32 PieceIndex) const;

	/** Serveur : pousse hors de l'emprise les bûches au sol prises dans la pièce. */
	void PushLogsOutOfPiece(int32 PieceIndex);

	/** Serveur : signale un changement d'état (sortie de dormance + envoi immédiat). */
	void MarkStateChanged();

	void Pop(int32 MeshIndex, float Strength);

	/** Résout Recipe depuis RecipeId (catalogue). */
	void ResolveRecipe();

	/** Visuel des fonctions : bûches rangées, battant de porte, feu (USelvaCampfireComponent). */
	void RefreshFunctionVisual();

	/** Serveur : pose au sol des ressources (restitution), en cercle autour de la structure. */
	void SpawnRefund(const TArray<TPair<ESelvaResource, int32>>& Refund);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Meshes;

	/** Pièce de la recette à laquelle appartient chaque maillage. */
	TArray<int32> MeshPiece;
	/** Index du maillage dans la pièce (FSelvaStructurePiece::Meshes). */
	TArray<int32> MeshDef;
	TArray<FVector> MeshBaseScale;
	/** Amplitude restante de l'effet « pop » (0 = au repos). */
	TArray<float> MeshPopAmount;

	TWeakObjectPtr<USelvaStructureRecipe> BuiltRecipe;
	int32 ShownPiecesBuilt = -1;
	int32 ShownUnits = -1;

	bool bPreview = false;
	bool bPreviewValid = true;
	bool bRemoved = false;

	FTimerHandle SolidifyTimer;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> StoredMeshes;

	/** Feu de camp : présent sur chaque structure, actif seulement pour un feu terminé. */
	UPROPERTY(VisibleAnywhere, Category = "Selva|Construction")
	TObjectPtr<USelvaCampfireComponent> Campfire;

	/** État v2 : présent sur chaque structure, actif une fois terminée. */
	UPROPERTY(VisibleAnywhere, Category = "Selva|Construction")
	TObjectPtr<USelvaStructureStateComponent> State;

	/** Serveur : la structure vient d'être terminée (fonction, barricade, état). */
	void OnCompleted();
};
