// Selva - compagnons IA : places de l'équipe, passage de main entre humains et IA, ordres.
//
// Hôte uniquement (sous-système de monde ; rien sur les clients).
//   - Places : l'équipe compte GetMaxSurvivors() personnages (MaxPlayers du GameMode, 4). Chaque
//     humain incarne un survivant (SurvivorId de son PlayerState) ; les survivants libres sont
//     tenus par des compagnons IA, posés près de l'hôte au lancement (EnsureSlots).
//   - Un humain qui rejoint prend le pion d'un compagnon (position, vie, sac et bûches gardés), le
//     contrôleur IA disparaît. Un humain qui part laisse son pion à un nouveau compagnon qui garde
//     son personnage (ses affaires tombent au sol, règle de départ existante).
//   - Ordres : IssueOrder valide tout côté serveur (appelant vivant et debout, compagnon réel et à
//     portée, point à portée, plan valide, cadence) avant de toucher au compagnon.
//   - Remplissage automatique coupé dans les lancements scriptés (-ExecCmds, captures et tests
//     existants) et par -SelvaNoCompanions ; forcé par -SelvaCompanions. Commandes : voir
//     HandleDebugCommand et specs/compagnons-ia.md.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "SelvaCompanionTypes.h"
#include "SelvaCompanionSubsystem.generated.h"

class APlayerController;
class ASelvaCharacter;
class ASelvaPlayerState;
class ASelvaCompanionAIController;
class UDamageType;
class USelvaSaveSubsystem;
struct FSelvaSavedCompanion;

UCLASS()
class SELVA_API USelvaCompanionSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static USelvaCompanionSubsystem* Get(const UObject* WorldContext);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;

	// --- Places ----------------------------------------------------------------------------------
	/** GameMode::BeginPlay : décide du remplissage automatique et le lance peu après. */
	void StartGame();
	/** Remplit les places libres au tick suivant (arrivée, départ, mort d'un contrôleur). */
	void RequestRefill();
	/** Serveur : autant de compagnons que de places sans humain. */
	void EnsureSlots();
	int32 GetMaxSurvivors() const;
	bool IsAutoFill() const { return bAutoFill; }
	void SetAutoFill(bool bEnable);

	/** Serveur : crée un compagnon pour ce survivant (libre), près de Near ou de l'hôte. */
	ASelvaCompanionAIController* SpawnCompanion(FName SurvivorId, const FVector* Near = nullptr);
	/** Serveur : retire un compagnon (pion et contrôleur). */
	void RemoveCompanion(ASelvaCompanionAIController* Companion);
	/** Serveur : survivant libre attribué à un humain (le sien s'il en a déjà un). */
	FName AssignSurvivor(ASelvaPlayerState* PS);
	/** Serveur : l'humain prend le pion d'un compagnon. Vrai si fait. */
	bool TakeOverCompanion(APlayerController* PC, ASelvaCompanionAIController* Preferred = nullptr);
	/** Serveur : l'humain lâche son pion, un compagnon le reprend. Vrai si fait. */
	bool ReleaseToCompanion(APlayerController* PC);
	/** Serveur : l'humain et le compagnon échangent leurs pions (et leurs personnages). Tests, debug. */
	bool SwapWithCompanion(APlayerController* PC, ASelvaCompanionAIController* Companion);

	void GetCompanions(TArray<ASelvaCompanionAIController*>& Out) const;
	ASelvaCompanionAIController* FindCompanion(FName SurvivorId) const;
	/** Survivants tenus par des humains ou des compagnons. */
	void GetTakenSurvivors(TSet<FName>& Out) const;

	// --- Sauvegarde (SelvaCompanionSave.cpp) -----------------------------------------------------
	/** Serveur : corps (fiche de joueur) et ordre de chaque compagnon. */
	void CaptureForSave(const USelvaSaveSubsystem& SaveSystem, TArray<FSelvaSavedCompanion>& Out) const;
	/**
	 * Serveur, partie chargée ou passage de grotte (après les joueurs présents) : chaque compagnon
	 * réapparaît avec ses affaires et son ordre. Si un humain tient déjà ce survivant, c'est lui qui
	 * reçoit les affaires (USelvaSaveSubsystem::GiveBelongings).
	 */
	void RestoreFromSave(const TArray<FSelvaSavedCompanion>& Saved);

	// --- Ordres ----------------------------------------------------------------------------------
	/**
	 * Serveur : ordre d'un joueur à un compagnon (CompanionPawn nul : à tous ceux à portée).
	 * Vrai si accepté ; OutMessage dit pourquoi sinon (ou résume ce qui est fait).
	 */
	bool IssueOrder(APlayerController* Caller, ASelvaCharacter* CompanionPawn, uint8 OrderValue, const FVector& Point, AActor* Target, FString& OutMessage);

	/** Portée des ordres (cm) : le compagnon doit être à moins de cette distance de l'appelant. */
	float OrderRange = 6000.f;
	/** Distance maximale d'un point d'ordre (Aller là, Ramasser) à l'appelant (cm). */
	float MaxPointDistance = 5000.f;

	// --- Partage du travail entre compagnons -----------------------------------------------------
	bool IsClaimedByOther(const AActor* Item, const AController* By) const;
	void Claim(AActor* Item, AController* By);
	void ReleaseClaims(const AController* By);
	/** Tas de ressources posés par les compagnons (exclus du ramassage). */
	void AddPile(const FVector& Point) { Piles.AddUnique(Point); }
	bool IsNearPile(const FVector& Point) const;

	// --- Commandes de test -----------------------------------------------------------------------
	/** « companion ... » et « companiontest » (Selva <commande>). Vrai si la commande est connue. */
	bool HandleDebugCommand(APawn* Caller, const TArray<FString>& Parts);

private:
	UFUNCTION()
	void HandleTestDamage(AActor* DamagedActor, float Damage, const UDamageType* DamageType, AController* InstigatedBy, AActor* DamageCauser);

	void StartTest(APawn* Caller);
	void TickTest();
	void EndTest();
	void LogState() const;

	bool bAutoFill = true;
	bool bStarted = false;
	FTimerHandle RefillHandle;
	TMap<TWeakObjectPtr<AActor>, TWeakObjectPtr<AController>> Claims;
	TArray<FVector> Piles;

	struct FOrderTokens
	{
		float Tokens = 5.f;
		float Time = 0.f;
	};
	TMap<TWeakObjectPtr<APlayerController>, FOrderTokens> OrderTokens;

	// Test automatisé (companiontest).
	struct FTestStep
	{
		FString Name;
		float Timeout = 10.f;
		TFunction<void()> Start;
		/** 1 : réussi, -1 : échec, 0 : continuer. */
		TFunction<int32()> Poll;
	};
	TArray<FTestStep> TestSteps;
	int32 TestIndex = INDEX_NONE;
	float TestStepStart = 0.f;
	bool bTestStepStarted = false;
	int32 TestPassed = 0;
	int32 TestFailed = 0;
	FTimerHandle TestTimer;
	TWeakObjectPtr<APlayerController> TestPC;
	float TestFriendlyDamage = 0.f;
	void TestCheck(bool bOk, const FString& What);

	/** « companion savetest » : prépare des compagnons, sauvegarde, recharge la carte, vérifie (SelvaCompanionSave.cpp). */
	void StartSaveTest(APawn* Caller);
	void VerifySaveTest(const TArray<FSelvaSavedCompanion>& Saved);
};
