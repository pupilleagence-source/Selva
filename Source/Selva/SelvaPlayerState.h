// Selva - PlayerState : données d'un joueur, répliquées vers tous les clients
// (contrairement au PlayerController, visible seulement par son propriétaire et le serveur).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "SelvaResources.h"
#include "SelvaRock.h"
#include "SelvaPlayerState.generated.h"

class USelvaInventoryComponent;
class USelvaSkillsComponent;

UCLASS()
class SELVA_API ASelvaPlayerState : public APlayerState, public ISelvaResourceHolder
{
	GENERATED_BODY()

public:
	ASelvaPlayerState();

	/** Expérience, niveau et compétences du personnage (survivent à la mort du pion). */
	USelvaSkillsComponent* GetSkills() const { return Skills; }

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Vrai pour le joueur qui héberge la partie (listen server). Écrit par le serveur. */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Selva|Joueur")
	bool bIsHost = false;

	/**
	 * Nombre de bûches portées (0 à MaxCarriedLogs). Écrit par le serveur uniquement, visible par
	 * tous. Chaque changement force un envoi réseau immédiat (ForceNetUpdate).
	 */
	UFUNCTION(BlueprintPure, Category = "Selva|Inventaire")
	int32 GetLogCount() const { return LogCount; }

	//~ Begin ISelvaResourceHolder : bûches = compteur ci-dessous (portées à bras) ; bâtons, pierres... =
	//~ inventaire du pion (USelvaInventoryComponent), sous l'ItemId de SelvaResources::GetItemId.
	virtual int32 GetResourceCount(ESelvaResource Resource) const override;
	virtual bool TryConsumeResource(ESelvaResource Resource, int32 Count) override;
	virtual void GiveResource(ESelvaResource Resource, int32 Count) override;
	virtual int32 GetResourceCapacity(ESelvaResource Resource) const override;
	//~ End ISelvaResourceHolder

	/** Bûches portables en même temps (portées à bras, elles ralentissent). */
	static constexpr int32 MaxCarriedLogs = 2;

	/** Serveur : ajoute des bûches, dans la limite de MaxCarriedLogs. Renvoie le nombre ajouté. */
	int32 AddLogs(int32 Amount);

	/** Serveur : retire Amount bûches si possible. Renvoie false (et ne change rien) sinon. */
	bool TrySpendLogs(int32 Amount);

	// --- Roches portées à bras (ASelvaRock) ------------------------------------------------
	// Les mains portent une seule sorte de charge à la fois : des bûches OU des roches.

	/** Roches portables en même temps (à deux mains, elles ralentissent plus qu'une bûche). */
	static constexpr int32 MaxCarriedRocks = 2;

	UFUNCTION(BlueprintPure, Category = "Selva|Inventaire")
	int32 GetRockCount() const { return HeldRocks.Num(); }

	/** Roches portées (allure de chacune), la dernière prise en dernier. Répliqué à tous. */
	const TArray<FSelvaHeldRock>& GetHeldRocks() const { return HeldRocks; }

	/** Bûches et roches portées à bras. */
	int32 GetHandsLoad() const { return LogCount + HeldRocks.Num(); }

	/** Serveur : prend une roche si les mains le permettent (pas de bûche, moins de MaxCarriedRocks). */
	bool AddRock(const FSelvaHeldRock& Rock);

	/** Serveur : lâche la dernière roche prise (rien si l'on n'en porte pas). */
	bool PopRock(FSelvaHeldRock& OutRock);

	/** Dernier point de passage de grotte (ASelvaCaveCheckpoint). Serveur. */
	UPROPERTY(VisibleInstanceOnly, Category = "Selva|Joueur")
	FTransform CaveCheckpoint;

	UPROPERTY(VisibleInstanceOnly, Category = "Selva|Joueur")
	bool bHasCaveCheckpoint = false;

	/** Nombre de zones de grotte (ASelvaCaveZone) où se trouve le pion. > 0 = dans une grotte. Serveur. */
	int32 CaveZoneCount = 0;
	bool IsInCave() const { return CaveZoneCount > 0; }

	/** Dernier point de repos (couchage) : point de réapparition hors grotte. Serveur. */
	UPROPERTY(VisibleInstanceOnly, Category = "Selva|Joueur")
	FVector RestPoint = FVector::ZeroVector;

	UPROPERTY(VisibleInstanceOnly, Category = "Selva|Joueur")
	bool bHasRestPoint = false;

	/** Heure serveur du dernier repos (un repos par minute au plus). */
	float LastRestServerTime = -1000.f;

	// --- Personnage et réapparition (interface) ------------------------------------------

	/** Personnage joué : 0 Elio, 1 Allan, 2 Leny, 3 Ronnie (attribué par le serveur à l'arrivée). */
	UPROPERTY(Replicated, VisibleInstanceOnly, Category = "Selva|Joueur")
	int32 CharacterIndex = -1;

	/** Nom du personnage (« Elio »...), ou le nom du joueur si aucun n'est attribué. */
	FString GetCharacterName() const;
	/** Couleur du joueur sur la carte et dans l'interface. */
	FLinearColor GetCharacterColor() const;
	static FString GetCharacterNameAt(int32 Index);
	static FLinearColor GetCharacterColorAt(int32 Index);

	/** Mort : heure serveur de la réapparition (0 = vivant) et où elle aura lieu, pour l'écran de mort. */
	UPROPERTY(Replicated, VisibleInstanceOnly, Category = "Selva|Joueur")
	float RespawnServerTime = 0.f;

	UPROPERTY(Replicated, VisibleInstanceOnly, Category = "Selva|Joueur")
	FString RespawnWhere;

	/** Sac laissé à la dernière mort (lot 4) : où il est, pour la carte GPS. Faux une fois vidé. */
	UPROPERTY(Replicated, VisibleInstanceOnly, Category = "Selva|Joueur")
	FVector_NetQuantize DeathBagLocation = FVector::ZeroVector;

	UPROPERTY(Replicated, VisibleInstanceOnly, Category = "Selva|Joueur")
	bool bHasDeathBag = false;

	/** Serveur : sac courant (le dernier posé). */
	TWeakObjectPtr<AActor> DeathBag;

	// --- Compagnons IA (specs/compagnons-ia.md) ---------------------------------------------
	/** Personnage incarné en identifiant (Elio, Allan, Leny, Ronnie) : CharacterIndex sous un autre nom. */
	FName GetSurvivorId() const;
	/** Serveur : change le personnage incarné (None : aucun). */
	void SetSurvivorId(FName Id);

	/** Personnage tenu par un compagnon IA (PlayerState de robot). */
	bool IsCompanion() const { return IsABot(); }

	/** Compagnon : ordre en cours et activité (ESelvaCompanionOrder / ESelvaCompanionActivity), pour le HUD. */
	UPROPERTY(Replicated)
	uint8 CompanionOrder = 0;

	UPROPERTY(Replicated)
	uint8 CompanionActivity = 0;

protected:
	USelvaInventoryComponent* GetPawnInventory() const;

	UPROPERTY(Replicated, VisibleInstanceOnly, Category = "Selva|Joueur")
	int32 LogCount = 0;

	UPROPERTY(Replicated, VisibleInstanceOnly, Category = "Selva|Joueur")
	TArray<FSelvaHeldRock> HeldRocks;

	/** Serveur : dernières roches dépensées, pour rendre la même si le dépôt est refusé. */
	TArray<FSelvaHeldRock> SpentRocks;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Joueur")
	TObjectPtr<USelvaSkillsComponent> Skills;
};
