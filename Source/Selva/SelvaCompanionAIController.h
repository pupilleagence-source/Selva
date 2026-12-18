// Selva - compagnon IA : contrôleur qui tient la place d'un joueur absent.
//
// Il possède un ASelvaCharacter ordinaire (même pion, mêmes composants, mêmes règles que les
// joueurs) et un PlayerState de robot (bWantsPlayerState) : bûches portées, inventaire, nom et
// personnage passent par les mêmes chemins que pour un humain. Il n'existe que sur l'hôte.
//
// Cerveau en C++ (comme le socle des mutants sans StateTree), décisions toutes les 0,2 s, par
// priorité : fuir (vie basse) > relever un allié à terre > combattre une menace > soigner un allié
// blessé > exécuter l'ordre (suivre en formation, attendre, aller à un point, ramasser et rapporter,
// aider à construire, défendre, libre). Navigation par le NavMesh s'il existe, sinon guidage direct
// avec contournement ; rattrapage par téléportation si le meneur est très loin ou s'il est bloqué.
// Les coups passent par USelvaCombatComponent (mêmes vérifications serveur que pour un joueur) ;
// un compagnon ne vise jamais un survivant et retient son coup si un allié est dans l'axe.

#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "SelvaCompanionTypes.h"
#include "SelvaResources.h"
#include "SelvaCompanionAIController.generated.h"

class ASelvaCharacter;
class ASelvaBuildSite;
class ASelvaPlayerState;
class USelvaSurvivorProfile;

UCLASS()
class SELVA_API ASelvaCompanionAIController : public AAIController
{
	GENERATED_BODY()

public:
	ASelvaCompanionAIController();

	virtual void Tick(float DeltaSeconds) override;
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;

	/** Compagnon qui pilote ce pion (nullptr si joueur ou personne). */
	static ASelvaCompanionAIController* FromPawn(const AActor* Pawn);

	/** Personnage tenu (Elio, Allan, Leny, Ronnie) : fiche et nom du PlayerState. */
	void SetSurvivor(FName InSurvivorId);
	FName GetSurvivorId() const { return SurvivorId; }
	const USelvaSurvivorProfile* GetProfile() const;
	ASelvaCharacter* GetCharacter() const;
	ASelvaPlayerState* GetSelvaPlayerState() const;

	/** Serveur : nouvel ordre, déjà validé (USelvaCompanionSubsystem::IssueOrder). */
	void SetOrder(ESelvaCompanionOrder InOrder, APawn* Issuer, const FVector& Point, AActor* Target);
	ESelvaCompanionOrder GetOrder() const { return Order; }
	ESelvaCompanionActivity GetActivity() const { return Activity; }
	APawn* GetLeader() const { return Leader.Get(); }
	AActor* GetThreat() const { return Threat.Get(); }
	ASelvaBuildSite* GetWorkSite() const;
	const FVector& GetOrderPoint() const { return OrderPoint; }
	FString Describe() const;
	/** Suivi par rayon : sa place dans l'anneau autour du meneur (valide si HasFollowPlace). */
	bool HasFollowPlace() const { return bHasFollowPlace; }
	const FVector& GetFollowPlace() const { return FollowPlace; }
	/** Arrivé à sa place et immobile (flâne). */
	bool IsAtFollowPlace() const { return bHasFollowPlace && bAtFollowPlace; }

	// --- Compteurs (tests et état) --------------------------------------------------------------
	int32 StatPickedUp = 0;
	int32 StatDelivered = 0;
	int32 StatDropped = 0;
	int32 StatHits = 0;
	int32 StatHeldBack = 0;   // coups retenus : un allié dans l'axe
	int32 StatRevives = 0;
	int32 StatHeals = 0;
	int32 StatCatchUps = 0;   // rattrapages par téléportation
	int32 StatRelocations = 0; // nouvelles places prises dans l'anneau de suivi
	int32 StatChops = 0;
	int32 MaxLogsCarried = 0;

	/** Sans meneur humain à moins de cette distance, il le rejoint d'un coup (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Compagnon")
	float CatchUpDistance = 6000.f;

	/** Rayon de recherche des bûches, bâtons et pierres autour du point de travail (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Compagnon")
	float GatherRadius = 2500.f;

	/** Distance de formation derrière le meneur (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Compagnon")
	float FormationRadius = 330.f;

protected:
	// --- Décision ---------------------------------------------------------------------------
	void Decide();
	void Execute(float DeltaSeconds);
	void SetActivity(ESelvaCompanionActivity NewActivity);
	void PublishState();
	void RefreshLeader();
	void KeepFed(float DeltaSeconds);

	AActor* FindThreat(float& OutDistance) const;
	ASelvaCharacter* FindDownedAlly(float MaxDistance) const;
	ASelvaCharacter* FindWoundedAlly(float MaxDistance) const;
	float GetHealthPct() const;

	// --- Comportements ------------------------------------------------------------------------
	void TickFollow(float DeltaSeconds, bool bTight);
	void TickHold(float DeltaSeconds, const FVector& Spot);
	/** Ramasser / construire ; faux s'il n'y a rien à faire (ordre Libre : il suit alors). */
	bool TickWork(float DeltaSeconds);
	void TickFight(float DeltaSeconds);
	void TickFlee(float DeltaSeconds);
	void TickRevive(float DeltaSeconds);
	void TickHeal(float DeltaSeconds);

	/** Travail : plan à servir (ordre Construire, ou plan proche du point de travail). */
	ASelvaBuildSite* ResolveSite();
	/** Ressource portée qu'attend le plan (faux si rien d'utile en main). */
	bool CarriesNeeded(ASelvaBuildSite* Site, ESelvaResource& OutResource) const;
	int32 CountCarried(ESelvaResource Resource) const;
	bool IsCarryFull() const;
	bool HasRoomFor(ESelvaResource Resource) const;
	AActor* FindResourceItem(const TArray<ESelvaResource>& Wanted, const FVector& Around) const;
	class ASelvaTree* FindTree(const FVector& Around) const;
	bool TryPickup(AActor* Item);
	bool DepositOne(ASelvaBuildSite* Site);
	void DropAtPile();
	void SetHelpHeld(bool bHeld);
	/** Message au joueur qui a donné l'ordre (HUD) et au journal. */
	void Notify(const FString& Text) const;
	/** Un allié est-il dans l'axe du coup, plus près que la cible ? */
	bool IsAllyInLine(const AActor* Target) const;

	// --- Déplacement ------------------------------------------------------------------------
	/** Va vers Goal ; vrai si arrivé (distance horizontale <= Acceptance). */
	bool MoveTowards(const FVector& Goal, float Acceptance, bool bSprint, float DeltaSeconds);
	void StopMoving();
	bool HasNavMesh() const;
	/** Téléporte le pion près de Spot, sur le sol et sans chevaucher (rattrapage, dépannage). */
	bool TeleportNear(const FVector& Spot, const FVector& FaceTowards);
	FVector GetFormationSpot(const APawn* LeaderPawn) const;
	int32 GetFormationIndex() const;

private:
	FName SurvivorId;
	ESelvaCompanionOrder Order = ESelvaCompanionOrder::Follow;
	ESelvaCompanionActivity Activity = ESelvaCompanionActivity::Idle;
	TWeakObjectPtr<APawn> Leader;
	TWeakObjectPtr<APawn> OrderIssuer;
	FVector OrderPoint = FVector::ZeroVector;
	bool bHasOrderPoint = false;
	TWeakObjectPtr<AActor> OrderTarget;

	// Décision courante.
	enum class EMode : uint8 { Order, Flee, Revive, Fight, Heal };
	EMode Mode = EMode::Order;
	TWeakObjectPtr<AActor> Threat;
	TWeakObjectPtr<ASelvaCharacter> Patient;
	TWeakObjectPtr<AActor> WorkItem;
	TWeakObjectPtr<AActor> WorkSite;
	bool bFleeing = false;
	float DecisionTimer = 0.f;
	float ActionTimer = 0.f;
	float NextSwingTime = 0.f;
	float NextChopTime = 0.f;
	float LastHealTime = -1000.f;
	float FedTimer = 0.f;
	float BackOffUntil = -1.f;
	bool bHelpHeld = false;
	bool bReportedIdle = false;
	bool bEquippedPreferred = false;
	TMap<TWeakObjectPtr<AActor>, float> Blacklist;

	// Déplacement.
	FVector MoveGoal = FVector::ZeroVector;
	bool bPathing = false;
	bool bForceDirect = false;
	float BestGoalDistance = TNumericLimits<float>::Max();
	float StuckTime = 0.f;
	float SteerSide = 1.f;

	// Suivi par rayon.
	bool PickFollowPlace(const APawn* LeaderPawn, float RingScale);
	bool FindGroundBelow(const FVector& Point, float MaxRise, FVector& Out) const;
	void TickLooseFollow(float DeltaSeconds);
	FVector FollowPlace = FVector::ZeroVector;
	bool bHasFollowPlace = false;
	bool bAtFollowPlace = false;
	float NextPlaceTry = 0.f;
	float NextLookTime = 0.f;
};
