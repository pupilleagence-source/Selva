// Selva - PlayerController.
//
// Existe sur le serveur pour chaque joueur, et sur le client uniquement pour son propre joueur.
// Fournit pour l'instant deux commandes console de test réseau (LAN / OnlineSubsystemNull) :
//   HostGame          -> recharge la carte courante en listen server (cet ordinateur devient l'hôte)
//   JoinGame 127.0.0.1 -> rejoint l'hôte à cette adresse
// Et les panneaux de l'interface qui prennent toutes les touches (dessinés par ASelvaHUD) :
//   Échap      menu pause : reprendre, sauvegarder, nouvelle partie, charger (hôte), quitter
//   I ou Tab   sac ouvert (objets par catégorie, poids, utiliser / équiper, jeter, examiner) ;
//              V ou l'onglet « Fabrication » passe à la fabrication (USelvaCraftingComponent)
//   M          GPS tenu en main gauche (appui court : lever / baisser ; molette : zoom de l'écran) ;
//              M maintenue (ou sans GPS) : carte détaillée plein écran : molette zoom, clic gauche glisser, clic droit poser / retirer un marqueur
//              (partagé), 1 à 5 icône du marqueur, Espace recentrer
//   H          aide des touches

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "SelvaMapTypes.h"
#include "SelvaPlayerController.generated.h"

/** Une ligne du menu de partie. */
struct FSelvaSaveMenuRow
{
	enum class EAction : uint8 { None, Save, NewGame, Load, Close, Quit, VoiceAccept, VoiceRefuse, VoiceToggle, VoiceErase, Graphics };
	EAction Action = EAction::None;
	FString Label;
	FString Detail;
	FString Slot;
	/** Demande une seconde validation (la partie en cours non sauvegardée est perdue). */
	bool bNeedsConfirm = false;
};

UCLASS()
class SELVA_API ASelvaPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ASelvaPlayerController();

	/** Héberge une partie sur la carte courante (listen server). */
	UFUNCTION(Exec, BlueprintCallable, Category = "Selva|Réseau")
	void HostGame();

	/** Rejoint une partie hébergée à l'adresse donnée (ip ou ip:port). */
	UFUNCTION(Exec, BlueprintCallable, Category = "Selva|Réseau")
	void JoinGame(const FString& Address);

	// --- Commandes de test et de mesure (sans effet en build final) ------------------------
	/** Ex. : Selva "spawnplans 8"  (voir ASelvaCharacter::DebugCommand). */
	UFUNCTION(Exec)
	void Selva(const FString& Command);

	UFUNCTION(Exec)
	void SelvaGiveLogs(int32 Count);

	UFUNCTION(Exec)
	void SelvaSpawnPlans(int32 Count);

	UFUNCTION(Exec)
	void SelvaSpawnBuilt(int32 Count);

	UFUNCTION(Exec)
	void SelvaPerf(float Seconds);

	// --- Menu de partie (joueur local) -------------------------------------------------------
	bool IsSaveMenuOpen() const { return bSaveMenuOpen; }
	void OpenSaveMenu();
	void CloseSaveMenu();
	/** Active une ligne ; bForce saute la seconde validation (tests). */
	void ActivateSaveMenuRow(int32 Index, bool bForce = false);
	const TArray<FSelvaSaveMenuRow>& GetSaveMenuRows() const { return SaveMenuRows; }
	int32 GetSaveMenuSelected() const { return SaveMenuSelected; }
	/** Ligne qui attend sa seconde validation (INDEX_NONE sinon). */
	int32 GetSaveMenuPendingConfirm() const { return SaveMenuPendingConfirm; }
	/** Message affiché en bas du menu (résultat de la dernière action, consigne pour un invité). */
	const FString& GetSaveMenuMessage() const { return SaveMenuMessage; }
	/** Le menu pose la question de l'accord aux voix volées (premier lancement). */
	bool IsConsentPrompt() const { return bSaveMenuOpen && bConsentPrompt; }
	/** Ouvre la question de l'accord (au premier lancement ; appelable par les tests). */
	void OpenConsentPrompt();

	/** Menu d'ordres aux compagnons IA (touche O). */
	class USelvaCompanionCommandComponent* GetCompanionCommand() const { return CompanionCommand; }

	// --- Sac et carte (joueur local) ---------------------------------------------------------
	bool IsBagOpen() const { return bBagOpen; }
	bool IsMapOpen() const { return bMapOpen; }
	/** Un panneau plein écran (pause, sac, carte, fabrication, livre) est ouvert. */
	bool IsAnyPanelOpen() const;
	void OpenBag();
	void CloseBag();
	void OpenMap();
	void CloseMap();
	/** Panneau des compétences (K) : niveau, expérience, points à placer. */
	bool IsSkillsOpen() const { return bSkillsOpen; }
	void OpenSkills();
	void CloseSkills();
	int32 GetSkillSelected() const { return SkillSelected; }
	/** Ferme tout panneau ouvert (mort, chargement). */
	void CloseAllPanels();

	/** Carte : pose un marqueur partagé (serveur), retire un marqueur. */
	UFUNCTION(Server, Reliable)
	void Server_AddMapMarker(FVector2D MapPos, ESelvaMarkerIcon Icon);

	UFUNCTION(Server, Reliable)
	void Server_RemoveMapMarker(int32 MarkerId);

protected:
	virtual void BeginPlay() override;

	/** Menu de partie ouvert : il prend toutes les touches ; sinon Échap / M l'ouvre. */
	virtual bool InputKey(const FInputKeyEventArgs& Params) override;

	/** Serveur, départ du joueur : ses bûches portées tombent au sol avant que son pion disparaisse. */
	virtual void PawnLeavingGame() override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Selva|Compagnons")
	TObjectPtr<class USelvaCompanionCommandComponent> CompanionCommand;

	void RebuildSaveMenu();
	/** Ligne « Qualité graphique » du menu pause (tout le monde, hôte ou invité). */
	void AddGraphicsMenuRow();
	/** Profil graphique suivant (+1) ou précédent (-1), menu reconstruit, ligne gardée. */
	void ChangeGraphicsPreset(int32 Direction);
	bool HandleSaveMenuKey(const FKey& Key);

	void ShowCursorMode(bool bShow);
	bool HandleBagKey(const FKey& Key);
	bool HandleMapKey(const FInputKeyEventArgs& Params);
	bool HandleSkillsKey(const FKey& Key);
	/** Demande au serveur un point dans cette compétence (0..5). */
	void SpendSkillPoint(int32 Index);
	/** Sac : agit sur la pile choisie (Q utiliser, X jeter). */
	void BagUseSelected();
	void BagDropSelected();
	void BagSelectStep(int32 Delta);
	class USelvaInventoryComponent* GetPawnInventory() const;

	bool bBagOpen = false;
	bool bMapOpen = false;
	bool bSkillsOpen = false;
	int32 SkillSelected = 0;
	bool bMapDragging = false;
	/** Touche M : appui en cours, GPS levé par cet appui, carte ouverte par l'appui maintenu. */
	bool bGpsKeyDown = false;
	bool bGpsRaisedByPress = false;
	bool bGpsHoldOpenedMap = false;
	float GpsKeyDownTime = 0.f;
	/** Durée d'appui sur M qui ouvre la carte détaillée (s). */
	float GpsHoldTime = 0.45f;
	bool bMapDragMoved = false;
	FVector2D MapDragLast = FVector2D::ZeroVector;
	/** Le pion était mort à l'image précédente (fermeture des panneaux, sac sur la carte). */
	bool bWasDead = false;

	virtual void PlayerTick(float DeltaTime) override;

	bool bSaveMenuOpen = false;
	bool bConsentPrompt = false;
	TArray<FSelvaSaveMenuRow> SaveMenuRows;
	int32 SaveMenuSelected = 0;
	int32 SaveMenuPendingConfirm = INDEX_NONE;
	FString SaveMenuMessage;
};
