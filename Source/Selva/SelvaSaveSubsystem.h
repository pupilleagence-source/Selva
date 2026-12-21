// Selva - sauvegarde et chargement de partie (serveur / hôte uniquement).
//
// Quand :
//   - en se reposant sur un couchage (« dormir à l'abri ») : sauvegarde dans l'emplacement de la partie ;
//   - automatiquement toutes les AutosaveInterval secondes, et quand l'hôte quitte le jeu, dans
//     l'emplacement « <partie>_auto » (une sauvegarde auto n'écrase jamais celle du couchage) ;
//   - à la demande : Selva save [emplacement].
// Plusieurs emplacements : un fichier Saved/SaveGames/Selva_<emplacement>.sav chacun. Une nouvelle
// partie prend le premier nom libre (Partie1, Partie2...) à sa première sauvegarde.
//
// Charger (Selva load <emplacement>, ou -SelvaLoad=<emplacement> au lancement) recharge la carte de
// la sauvegarde (les invités suivent l'hôte), puis, une fois tous les acteurs prêts :
//   monde : horloge, arbres abattus et entamés, constructions (feux de camp compris), bûches, objets
//   et sacs au sol, verrous, seuils et barricades des grottes ;
//   joueurs : chacun retrouve sa position, sa survie, son inventaire, ses bûches et son couchage à
//   son arrivée (l'hôte tout de suite, un invité quand il se reconnecte, même plus tard).
// Un joueur qui part avant la sauvegarde suivante garde sa fiche (position, couchage, survie) ; ses
// affaires sont tombées au sol à son départ (règle existante) et sont sauvegardées là.
//
// Passage de grotte (ASelvaCavePortal) : PrepareTravel emporte joueurs et horloge, la carte quittée reste en
// mémoire et dans les sauvegardes (OtherMaps).
// Menu de partie : Échap ou M (ASelvaPlayerController, ASelvaHUD).
// Non sauvegardé pour l'instant : les ennemis et les animaux (ils réapparaissent). Un composant ou un
// acteur de carte qui a son propre état s'ajoute avec ISelvaSaveable, voir specs/sauvegarde.md.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "SelvaSaveGame.h"
#include "SelvaSaveSubsystem.generated.h"

class AController;
class ASelvaCharacter;
class ASelvaTree;

UCLASS()
class SELVA_API USelvaSaveSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static USelvaSaveSubsystem* Get(const UObject* WorldContextObject);

	/** Temps réel joué dans cette partie (s), sauvegardes précédentes comprises (paliers de sortie des mutants). */
	double GetPlayTimeSeconds() const;

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Deinitialize() override;

	// --- Emplacements (partout, lecture de fichiers) ----------------------------------------

	/** Toutes les sauvegardes présentes, la plus récente d'abord. */
	UFUNCTION(BlueprintCallable, Category = "Selva|Sauvegarde")
	static void GetSaveSlots(TArray<FSelvaSaveSlotInfo>& OutSlots);

	UFUNCTION(BlueprintCallable, Category = "Selva|Sauvegarde")
	static bool DoesSaveExist(const FString& SlotName);

	UFUNCTION(BlueprintCallable, Category = "Selva|Sauvegarde")
	static bool DeleteSave(const FString& SlotName);

	/** Nom d'emplacement propre (lettres, chiffres, - et _ ; 32 caractères au plus). */
	static FString SanitizeSlotName(const FString& SlotName);

	static USelvaSaveGame* LoadSaveFile(const FString& SlotName);

	// --- Serveur ---------------------------------------------------------------------------

	/** Emplacement de la partie en cours (vide : nouvelle partie jamais sauvegardée). */
	UFUNCTION(BlueprintPure, Category = "Selva|Sauvegarde")
	FString GetCurrentSlot() const { return CurrentSlot; }

	/** Sauvegarde maintenant. Slot vide : emplacement de la partie (créé si besoin). Prévient les joueurs. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Sauvegarde")
	bool SaveGame(const FString& SlotName, const FString& Reason = TEXT("manuelle"));

	/** Sauvegarde automatique dans « <partie>_auto ». */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Sauvegarde")
	bool Autosave(const FString& Reason = TEXT("auto"));

	/**
	 * Charge une sauvegarde : recharge sa carte puis restaure tout. Slot vide : la plus récente.
	 * bVerify (test) : après restauration, compare le monde au fichier et écrit le résultat au journal.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Sauvegarde")
	bool LoadGame(const FString& SlotName, bool bVerify = false);

	/** Nouvelle partie sur la carte courante (le monde repart de zéro, la partie en cours n'est pas sauvegardée). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Sauvegarde")
	bool StartNewGame();

	/**
	 * ASelvaCavePortal::Travel, juste avant le voyage du serveur : garde la carte quittée en mémoire et emporte
	 * les joueurs (inventaire, survie, bûches) et l'horloge vers la carte d'arrivée (option d'URL SelvaPortal).
	 */
	void PrepareTravel();

	/** Le voyage a été refusé : rien n'est emporté. */
	void CancelTravel();

	/** Vrai pour le joueur local de l'hôte (seul à pouvoir sauvegarder et charger). */
	static bool IsHostController(const AController* Controller);

	/** Toutes les AutosaveInterval secondes (0 = jamais). */
	UPROPERTY(EditAnywhere, Category = "Selva|Sauvegarde")
	float AutosaveInterval = 600.f;

	/** Sauvegarde auto quand l'hôte quitte le jeu. */
	UPROPERTY(EditAnywhere, Category = "Selva|Sauvegarde")
	bool bAutosaveOnQuit = true;

	// --- Appels du jeu (serveur) -------------------------------------------------------------

	/** ASelvaGameMode::InitGame : option d'URL SelvaLoad=<emplacement> (et SelvaVerify). */
	void InitFromOptions(const FString& Options);

	/** ASelvaGameMode::BeginPlay : restauration (à l'image suivante, tous les acteurs prêts), sauvegarde auto. */
	void OnGameStarted();

	/** ASelvaGameMode::FinishRestartPlayer : rend sa fiche à un joueur qui arrive. */
	void OnPlayerSpawned(AController* Controller);

	/** ASelvaPlayerController::PawnLeavingGame, avant que ses affaires tombent : garde sa fiche. */
	void OnPlayerLeaving(AController* Controller);

	/** ASelvaTree::FinishFall : arbre de la carte abattu. */
	void NoteTreeFelled(const ASelvaTree* Tree);

	/** Repos sur un couchage : sauvegarde de la partie. */
	void OnPlayerRested(AController* Controller);

	/** ASelvaGameMode::EndPlay. */
	void OnGameEnding(EEndPlayReason::Type Reason);

	/** Commandes « Selva save / load / saves / delsave / autosave / saveverify / savetest ». Vrai si traitée. */
	bool HandleDebugCommand(ASelvaCharacter* Caller, const TArray<FString>& Parts);

	// --- Capture et restauration (publiques pour les tests) ---------------------------------

	/** Photographie le monde et les joueurs (connectés + fiches des absents). */
	USelvaSaveGame* Capture(UObject* Outer = nullptr);

	FSelvaSavedPlayer CapturePlayer(AController* Controller) const;

	/** Restaure le monde dans la carte courante (constructions, objets, bûches et sacs remplacés). */
	void ApplyWorld(const USelvaSaveGame* Save);

	/** Rend une fiche à un joueur présent (ou à un compagnon IA). */
	void ApplyPlayer(AController* Controller, const FSelvaSavedPlayer& Record);

	/** Une fiche attend-elle ce joueur (partie chargée, pas encore apparu) ? */
	bool HasPendingRecord(const AController* Controller) const;

	/**
	 * Serveur : ajoute à ce personnage les affaires d'une fiche (sac, bûches, usure), sans rien lui retirer.
	 * L'équipement de départ qu'il a déjà n'est pas doublé ; ce qui ne rentre pas tombe à ses pieds.
	 * Sert quand un humain occupe le survivant d'un compagnon sauvegardé. Renvoie un résumé.
	 */
	FString GiveBelongings(AController* To, const FSelvaSavedPlayer& From) const;

	/** Tests : ajoute une fiche en attente (comme un joueur pas encore revenu). */
	void AddPendingRecord(const FSelvaSavedPlayer& Record) { PendingPlayers.Add(Record); }

	/** Chargement vérifié en cours (savetest, companion savetest). */
	bool IsVerifyingLoad() const { return bVerifyAfterLoad; }
	/** Arrivée par un passage : on garde les positions (devant le portail). */
	bool IsKeepingPositions() const { return bKeepPlayerPositions; }

	/** Compare deux photos ; renvoie les écarts lisibles (vide = identiques, aux tolérances près). */
	static TArray<FString> CompareWorld(const USelvaSaveGame* Expected, const USelvaSaveGame* Actual);
	static TArray<FString> ComparePlayer(const FSelvaSavedPlayer& Expected, const FSelvaSavedPlayer& Actual);

private:
	bool IsServer() const;
	bool WriteSave(USelvaSaveGame* Save, const FString& SlotName, const FString& Reason);
	FString MakeNewSlotName() const;
	FString GetAutosaveSlot() const;
	void ApplyPendingLoad();
	void ApplyPortalArrival();
	void StartAutosaveTimer();
	void NotifyPlayers(const FString& Text) const;
	/** Fiche en attente pour ce joueur (retirée de la liste), ou faux. */
	bool TakePendingRecord(AController* Controller, FSelvaSavedPlayer& OutRecord);
	int32 FindPendingRecord(const AController* Controller) const;
	static FString GetPlayerKey(const AController* Controller);
	void RunSelfTest(ASelvaCharacter* Caller, const FString& Mode);

	FString CurrentSlot;
	FString PendingLoadSlot;
	bool bVerifyAfterLoad = false;
	bool bWorldApplied = false;

	UPROPERTY(Transient)
	TObjectPtr<USelvaSaveGame> LoadedSave;

	/** Arrivée par un passage de grotte : joueurs et horloge emportés depuis l'autre carte. */
	UPROPERTY(Transient)
	TObjectPtr<USelvaSaveGame> CarriedSave;

	/** Arrivée par un passage : les joueurs restent devant le portail (pas à leur position de l'autre carte). */
	bool bKeepPlayerPositions = false;

	/** Fiches de joueurs pas encore revenus (ou partis), gardées jusqu'à la prochaine sauvegarde. */
	TArray<FSelvaSavedPlayer> PendingPlayers;

	/** Arbres de la carte abattus depuis le début de la partie (sauvegardes précédentes comprises). */
	TSet<FName> FelledTrees;

	double PlayTimeAtLoad = 0.0;
	double SessionStartRealTime = 0.0;
	FTimerHandle AutosaveTimer;
};
