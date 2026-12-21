// Selva - contrôleur IA des ennemis (hôte uniquement).
//
// Sens : vue, ouïe, dégâts (AIPerception). Les joueurs n'ont pas d'équipe (neutres) ; tous les
// mutants sont dans la même équipe et ne se perçoivent pas entre eux.
// Mémoire courte : chaque joueur perçu est retenu TargetMemory secondes avec sa dernière position.
//
// Comportement du lot 1 : rôder -> (repère un joueur) cri d'alerte qui prévient les autres ->
// chasser -> frapper -> chasser... ; cible perdue : va voir où elle a disparu, puis rôde.
// Les étapes (Begin/Tick) sont appelées soit par le StateTree de la fiche (tâches de
// SelvaStateTreeTasks.h), soit, sans StateTree, par le cerveau natif de ce contrôleur.
//
// Déplacement : navigation (NavMesh) si la carte en a une ; sinon guidage direct avec
// évitement simple des obstacles (aucune carte de Selva n'a de NavMesh au lot 1).
//
// Lot 2 (lumière, feu, regard), selon les réactions de la fiche :
//   - lampe d'un joueur au loin (Attracted) : vient voir au pas rapide, sans crier, jusqu'à le voir ;
//   - torche brandie trop près (BacksAway) : recule d'un pas, puis revient ;
//   - feu de camp (Avoids) : n'entre jamais dans sa lueur ; si la cible y est, rôde au bord ;
//   - faisceau d'une lampe (FreezesInBeam, Veilleur) : se fige tant qu'il est éclairé, et sait qui tient la lampe ;
//   - Souriant (comportement Smiler) : figé tant qu'un joueur le regarde (IsWatchedByPlayer), fonce à
//     ~20 m/s vers le joueur marqué le plus proche dès qu'on le quitte des yeux, s'arrête net si revu.
//
// Lot 3 : membre d'un groupe (USelvaSquad). Tant que le groupe observe, encercle ou se replie, le
// contrôleur suit l'ordre du groupe (aller à sa place, fixer la proie) ; à l'attaque, il chasse et
// frappe, mais seulement quand le groupe lui donne un « tour » (quelques frappeurs à la fois).

#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Perception/AIPerceptionTypes.h"
#include "SelvaAITypes.h"
#include "SelvaSquad.h"
#include "SelvaEnemyAIController.generated.h"

class ASelvaBuildSite;
class ASelvaEnemyCharacter;
class UAISenseConfig_Damage;
class UAISenseConfig_Hearing;
class UAISenseConfig_Sight;
class UStateTreeAIComponent;
class USelvaEnemyArchetype;

UCLASS()
class SELVA_API ASelvaEnemyAIController : public AAIController
{
	GENERATED_BODY()

public:
	ASelvaEnemyAIController();

	virtual void Tick(float DeltaSeconds) override;

	//~ IGenericTeamAgentInterface
	virtual FGenericTeamId GetGenericTeamId() const override { return SelvaAI::MutantTeam; }
	virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;

	// --- Lecture ---------------------------------------------------------------------------
	ASelvaEnemyCharacter* GetEnemy() const;
	const USelvaEnemyArchetype* GetArchetype() const;
	bool HasTarget() const;
	AActor* GetTarget() const { return Target.Get(); }
	/** La cible est vue en ce moment (sinon on ne connaît que sa dernière position). */
	bool IsTargetVisible() const;
	bool IsTargetInStrikeRange() const;
	bool IsStrikeReady() const;
	bool IsStaggered() const { return StaggerTimeLeft > 0.f; }
	float GetStaggerTimeLeft() const { return StaggerTimeLeft; }
	/** Serveur : équilibre épuisé (coup chargé, coups répétés) : vacille au moins Seconds. */
	void ExtendStagger(float Seconds);
	/** Un joueur le regarde en ce moment (rapports validés par l'hôte). Condition générique. */
	bool IsWatchedByPlayer() const;
	/** Pris dans le faisceau d'une lampe (vérifié 10 fois par seconde). */
	bool IsInLightBeam() const { return bInBeam; }
	/** Figé par la lumière (Veilleur) ou par le regard (Souriant). */
	bool IsFrozen() const { return bFrozenNow; }
	/** La cible se tient dans la lueur d'un feu de camp que ce type n'ose pas franchir. */
	bool IsTargetInFireRefuge() const;

	// --- Étapes de comportement (StateTree ou cerveau natif) ------------------------------------
	void BeginWander();
	ESelvaAIStep TickWander(float DeltaSeconds);
	/** Chasse ; le premier repérage passe d'abord par le cri d'alerte. Succeeded = à portée et prêt à frapper. */
	void BeginHunt();
	ESelvaAIStep TickHunt(float DeltaSeconds);
	void BeginStrike();
	ESelvaAIStep TickStrike(float DeltaSeconds);
	/** Arrête le déplacement en cours (sortie d'état). */
	void EndStep();
	/** Souriant : figé sous le regard, sinon fonce vers le joueur marqué le plus proche. Ne finit jamais. */
	void BeginSmiler();
	ESelvaAIStep TickSmiler(float DeltaSeconds);
	/** Reste figé (état Frozen) ; pour un StateTree : tant que la condition « dans le faisceau » est vraie. */
	void BeginFreeze();
	ESelvaAIStep TickFreeze(float DeltaSeconds);

	// --- Groupe (lot 3) -----------------------------------------------------------------------
	void SetSquad(USelvaSquad* InSquad) { Squad = InSquad; }
	USelvaSquad* GetSquad() const { return Squad.Get(); }
	ESelvaSquadRole GetSquadRole() const;
	/** Sa cible actuelle : où elle est (ou était), et s'il la voit en ce moment. */
	bool GetSighting(AActor*& OutActor, FVector& OutLocation, bool& bOutSeen) const;
	/** Le groupe lui apprend où est la proie (sans qu'il la voie lui-même). */
	void ShareSighting(AActor* Actor, const FVector& Location);
	/** Oublie toutes ses cibles (fin d'un repli). */
	void ForgetTargets();
	/** Suit l'ordre du groupe (observer, encercler, se replier). Succeeded quand l'ordre n'est plus de tenir. */
	ESelvaAIStep TickSquadOrder(float DeltaSeconds);
	/** L'ordre actuel du groupe demande-t-il de tenir sa place (observer, encercler, se replier) ? */
	bool HasSquadHoldOrder() const;

	// --- Évènements ------------------------------------------------------------------------
	void NotifyDamaged(AActor* DamageCauser);
	void NotifyPawnDied();
	/** Un autre mutant a crié : la cible est connue à cet endroit. */
	void ReceiveAlert(AActor* AlertTarget, const FVector& Location);

	// --- Bestiaire, lot 7 (SelvaEnemyBestiary.cpp) ---------------------------------------------
	/** Entrelacs : sur un mur ou au plafond (ou en plein bond vers lui). */
	bool IsCrawling() const { return CrawlPhase != ECrawlPhase::None; }
	FVector GetCrawlNormal() const { return CrawlNormal; }
	/** Entrelacs : lâche prise et tombe (touché, perd l'appui) ; Stagger = sonné à l'arrivée. */
	void DropFromSurface(const TCHAR* Why, float Stagger);
	/** Test : grimper dès qu'une cible est connue, à n'importe quelle distance. */
	bool bForceClimb = false;
	/** Pendu : accroché au plafond, ou serrant un joueur. */
	bool IsHanging() const { return HangPhase == EHangPhase::Hanging; }
	bool IsHoldingVictim() const { return HangPhase == EHangPhase::Holding; }
	APawn* GetHangVictim() const { return HangVictim.Get(); }
	bool IsSwaying() const { return bSwaying; }
	/** Pendu tombé : il se bat au sol (vrai dès qu'il a quitté le plafond). Bonds de côté faits. */
	bool IsPenduOnGround() const { return HangPhase == EHangPhase::Free; }
	int32 GetErraticLunges() const { return ErraticLunges; }
	/** Pendu : un coup (d'un allié, ou du joueur s'il est seul en partie) le fait lâcher. Vrai si le coup compte. */
	bool HandleHangHit(AActor* Aggressor, bool bFire);
	/** Souffleur : touché à la nuque, il se tait et fuit. */
	void SilenceAndFlee(AActor* From);
	bool IsSilenced() const;
	/** Fouisseur : encore enterré. */
	bool IsBuried() const { return bBuriedNow; }
	/** Noyé : flotte inerte, nage, tient un plongeur, attend au bord (feu), ou sorti de l'eau. */
	bool IsDrownedFloating() const { return DrownPhase == EDrownPhase::Floating; }
	bool IsDrownedSwimming() const { return DrownPhase == EDrownPhase::Swimming; }
	bool IsHoldingDiver() const { return DrownPhase == EDrownPhase::Holding; }
	bool IsDrownedAshore() const { return DrownPhase == EDrownPhase::Ashore; }
	bool IsWaitingAtShore() const { return DrownPhase == EDrownPhase::Swimming && bWaitingAtShore; }
	APawn* GetDiver() const { return DrownVictim.Get(); }
	/** Noyé : un coup le réveille, ou lui fait lâcher le plongeur. */
	void HandleDrownedHit(AActor* Aggressor);
	/** Veilleur : une torche brandie le touche (il est figé tant qu'elle brûle). */
	bool IsTorchTouching() const { return bTorchTouch; }
	/** Distance (cm) entre la flamme d'une torche et le Veilleur pour qu'elle le fige. */
	static constexpr float TorchTouchRange = 220.f;

	// --- Outils de test (console Selva.AI.*) -----------------------------------------------
	static bool bFrozen;
	static bool bDebugDraw;

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;

	UFUNCTION()
	void HandlePerceptionUpdated(AActor* Actor, FAIStimulus Stimulus);

	UPROPERTY(VisibleAnywhere, Category = "Selva|IA") TObjectPtr<UAIPerceptionComponent> Perception;
	UPROPERTY(Transient) TObjectPtr<UAISenseConfig_Sight> SightConfig;
	UPROPERTY(Transient) TObjectPtr<UAISenseConfig_Hearing> HearingConfig;
	UPROPERTY(Transient) TObjectPtr<UAISenseConfig_Damage> DamageConfig;
	/** Créé seulement si la fiche donne un StateTree. */
	UPROPERTY(Transient) TObjectPtr<UStateTreeAIComponent> StateTreeComponent;

private:
	struct FKnownTarget
	{
		TWeakObjectPtr<AActor> Actor;
		FVector LastKnownLocation = FVector::ZeroVector;
		double LastSensedTime = 0.0;
		double LastSeenTime = -1000.0;
		bool bLure = false; // connu seulement par la lampe qu'il tient (vu de loin, pas lui)
	};

	void ConfigureSenses(const USelvaEnemyArchetype& A);
	void Remember(AActor* Actor, const FVector& Location, bool bSeen);
	void RefreshMemory();
	void SelectTarget();
	const FKnownTarget* FindKnown(const AActor* Actor) const;
	void EmitPlayerFootsteps();
	void RememberLure(AActor* Actor, const FVector& Location);
	void SenseLights();
	void UpdateBeamFreeze(float DeltaSeconds);
	bool ShouldAvoidFire() const;
	/** Si Goal est dans la lueur d'un feu à éviter, le ramène au bord. Vrai si modifié. */
	bool ClampOutOfFire(FVector& Goal) const;
	ESelvaAIStep TickProwl(float DeltaSeconds, const FVector& TargetLocation);
	bool TryRecoilFromTorch(AActor* T);
	void SetState(const FGameplayTag& Tag);
	void SetSpeed(float Speed);
	/** Bestiaire : fuit la lampe braquée sur lui (vrai tant qu'il fuit). */
	bool UpdateLampFlee(float DeltaSeconds);
	/** Bestiaire : course par à-coups (Entrelacs), enracinement (Souche). Après le cerveau. */
	void ApplyGait(float DeltaSeconds);

	// Déplacement
	void MoveToGoalActor(AActor* Goal, float Acceptance);
	void MoveToGoalLocation(const FVector& Goal, float Acceptance);
	void StopMoving();
	void TickSteering(float DeltaSeconds);
	bool IsMoving() const;
	FVector PickWanderPoint() const;
	void FaceTowards(const FVector& Location, float DeltaSeconds);
	float StrikeReach() const;

	// Cerveau natif
	enum class EBrainMode : uint8 { Wander, Hunt, Strike, Smiler, Squad };
	void TickNativeBrain(float DeltaSeconds);
	void DrawDebug() const;

	EBrainMode BrainMode = EBrainMode::Wander;
	bool bBrainStarted = false;

	TArray<FKnownTarget> Known;
	TWeakObjectPtr<AActor> Target;
	double NextThinkTime = 0.0;

	// Rôde
	FVector WanderGoal = FVector::ZeroVector;
	float WanderPauseLeft = 0.f;
	bool bWanderMoving = false;

	// Chasse
	bool bAlertDone = false;          // le cri a déjà été poussé pour cette chasse
	/** Dernier cri : pas plus d'un cri toutes les 8 s (une cible à terre faisait boucler chasse/rôde). */
	double LastCryTime = -100.0;
	float AlertTimeLeft = 0.f;
	float AlertDelayLeft = 0.f;       // prévenu par un autre : petit temps de réaction
	double LastHuntActivity = 0.0;

	// Frappe
	float StrikeTime = 0.f;
	bool bStrikeImpactDone = false;
	bool bStrikeCancelled = false;
	double LastStrikeEndTime = -1000.0;

	// Sonné
	float StaggerTimeLeft = 0.f;

	// Lumière et feu (lot 2)
	bool bInBeam = false;
	bool bFrozenNow = false;
	float BeamGraceLeft = 0.f;       // reste figé un court instant après la sortie du faisceau
	float NextBeamCheck = 0.f;
	float RecoilTimeLeft = 0.f;
	double LastRecoilTime = -1000.0;
	float ProwlAngle = 0.f;
	float ProwlDirection = 1.f;
	float ProwlRepathLeft = 0.f;
	// Traînage du joueur à terre (lot 4)
	TWeakObjectPtr<AActor> DragTarget;
	FVector DragGoal = FVector::ZeroVector;
	float DragTime = 0.f;
	bool bDragDone = false;
	ESelvaAIStep TickDrag(float DeltaSeconds, AActor* Downed);
	bool IsDragging() const;
	bool bWaitingFireOut = false; // mémoire de la forêt, feu 1 : attend que le feu meure
	float ClodTime = 0.f;         // feu 2 : temps passé à jeter des mottes sur le feu
	float StoneCooldown = 0.f;    // feu 3 : pierres jetées depuis le noir
	/** Mémoire de la forêt, feu 2 et 3 : étouffer le feu, harceler à coups de pierres. Vrai si occupé. */
	bool TickFireCounter(float DeltaSeconds, const FVector& Fire, float Radius, AActor* T);
	/** Mémoire de la forêt : ce qu'il voit faire aux joueurs (feu, hauteur). */
	void WitnessTactics(const AActor* Player);
	bool bLoggedLure = false;

	// Bestiaire (Entrelacs, Souche)
	float RequestedSpeed = 0.f;
	float FleeTimeLeft = 0.f;
	float NextFleeCheck = 0.f;
	float BurstClock = 0.f;
	bool bBurstOn = false;
	bool bRooted = false;

	// Couronné (aveugle) : il s'arrête pour écouter, puis charge ; un mur l'assomme.
	float ListenTimeLeft = 0.f;
	double LastHeardTime = -100.0;
	float BlockedTime = 0.f;
	bool bCharging = false;
	void TickBlindCharge(float DeltaSeconds);
	bool IsBlind() const;

	// Groupe
	TWeakObjectPtr<USelvaSquad> Squad;

	// Bestiaire, lot 7 (SelvaEnemyBestiary.cpp). Vrai : il s'occupe de tout ce tick.
	bool TickBestiary(float DeltaSeconds);
	// Entrelacs : murs et plafonds
	enum class ECrawlPhase : uint8 { None, Leap, Crawl };
	ECrawlPhase CrawlPhase = ECrawlPhase::None;
	FVector CrawlNormal = FVector::UpVector;
	FVector CrawlDirection = FVector::ForwardVector;
	FVector LeapFrom = FVector::ZeroVector;
	FVector LeapTo = FVector::ZeroVector;
	FQuat LeapFromRotation = FQuat::Identity;
	float LeapAlpha = 0.f;
	float CrawlTime = 0.f;
	float CrawlBurstClock = 0.f;
	bool bCrawlBurstOn = true;
	double NextCrawlTime = 0.0;
	bool TickCrawl(float DeltaSeconds);
	bool TryStartCrawl();
	void BeginLeap(const FVector& SurfacePoint, const FVector& Normal);
	float CrawlOffset() const;
	bool TraceSurface(const FVector& From, const FVector& To, FHitResult& Hit) const;
	// Pendu
	enum class EHangPhase : uint8 { Unset, Hanging, Holding, Free };
	EHangPhase HangPhase = EHangPhase::Unset;
	TWeakObjectPtr<APawn> HangVictim;
	float SqueezeClock = 0.f;
	float WhisperClock = 0.f;
	float SwayTime = 0.f;
	bool bSwaying = false;
	FVector HangAnchor = FVector::ZeroVector;
	float ErraticClock = 0.f;
	int32 ErraticLunges = 0;
	bool TickHanging(float DeltaSeconds);
	void ReleaseVictim(const TCHAR* Why);
	void FallFromVine(const TCHAR* Why);
	// Souche : mur de racines
	double NextRootWallTime = 0.0;
	void TickRootWall();
	// Souffleur
	double SilencedUntil = -100.0;
	// Gorgé : crache sur les feux
	float SpitTime = 0.f;
	void TickSpit(float DeltaSeconds);
	// Fouisseur
	bool bBuriedNow = false;
	bool bBuriedInit = false;
	bool TickBuried(float DeltaSeconds);
	// Cinquième
	bool TickMimic(float DeltaSeconds);
	// Porteuse
	float CocoonClock = 0.f;
	void TickCocoons(float DeltaSeconds);
	// Lot 8 : barricades (Blindé, Souche ; Greffés une fois la base apprise)
	float BarricadeClock = 0.f;
	bool TickBarricade(float DeltaSeconds);
	// Base attaquée : construction terminée des joueurs (mur, portail, porte...) entre lui et sa proie.
	ASelvaBuildSite* FindBlockingStructure(const FVector& From, const FVector& Toward, FVector& OutHitPoint) const;
	// Noyé (SelvaEnemyDrowned.cpp)
	enum class EDrownPhase : uint8 { Unset, Floating, Swimming, Holding, Ashore, Free };
	EDrownPhase DrownPhase = EDrownPhase::Unset;
	TWeakObjectPtr<APawn> DrownVictim;
	FBox DrownWater = FBox(ForceInit);
	float DrownSurfaceZ = 0.f;
	float DrownHoldLeft = 0.f;
	float DrownStagger = 0.f;
	double DrownGrabReadyAt = 0.0;
	bool bWaitingAtShore = false;
	bool TickDrowned(float DeltaSeconds);
	void WakeDrowned(AActor* By);
	void ReleaseDiver(const TCHAR* Why, float Stagger);
	APawn* PickDrownedTarget() const;
	// Veilleur : torche qui le touche
	bool bTorchTouch = false;

	// Souriant
	float UnwatchedTime = 0.f;
	float ContactCooldownLeft = 0.f;
	bool bSmilerWasWatched = false;
	bool bSmilerRushing = false;

	// Déplacement en cours (navigation ou guidage)
	TWeakObjectPtr<AActor> CurrentMoveActor;
	FVector CurrentMoveLocation = FVector::ZeroVector;

	// Guidage direct (pas de NavMesh)
	bool bSteering = false;
	TWeakObjectPtr<AActor> SteerGoalActor;
	FVector SteerGoalLocation = FVector::ZeroVector;
	float SteerAcceptance = 50.f;
	FVector SteerDirection = FVector::ZeroVector;
	float SteerDetourLeft = 0.f;
	float NextObstacleCheck = 0.f;
	float StuckTime = 0.f;
};
