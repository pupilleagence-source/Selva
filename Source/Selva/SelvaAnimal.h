// Selva - animaux sauvages d'Amazonie (pas des mutants) : chasse, dépeçage, comportements.
//
// Huit espèces ordinaires, décrites en code dans une seule table (FSelvaAnimalSpecies,
// SelvaAnimals::GetSpecies) : vie, vitesses, taille, tempérament, taille de groupe, heures
// d'activité, milieu, portées de vue et d'ouïe, peur du feu, attaque, butin.
//   - Capybara      : farouche, en groupe près de l'eau ; fuit vers l'eau.
//   - Pécari        : défensif, harde de 4 à 8 ; charge en groupe si l'un est blessé ou si on approche.
//   - Daguet rouge  : farouche, seul ou à deux, fuit de loin et vite.
//   - Tapir         : farouche et solitaire ; fuit, mais charge s'il est acculé et blessé.
//   - Caïman        : embusqué immobile au bord de l'eau, détente courte et rapide, retourne à l'eau.
//   - Jaguar        : rôdeur de nuit ; suit un joueur à distance, attaque de dos ou s'il est seul ou
//                     blessé ; fuit le feu, les torches, les groupes et les grosses blessures.
//   - Singe hurleur : en troupe dans la canopée ; cris d'alarme qui alertent les autres animaux.
//   - Fer-de-lance  : serpent venimeux immobile ; mord quand on passe tout près (venin : dégâts dans le temps).
// Oiseaux et poissons : ASelvaFlock (un acteur par vol ou banc, bien moins cher).
//
// Le serveur décide de tout (Think, 4 fois par seconde près des joueurs, moins souvent au loin), le
// mouvement est celui d'un ACharacter, répliqué comme tel ; les clients ne reçoivent en plus que
// l'espèce, un état court (ESelvaAnimalState) et « dépecé ». Les coups et flèches des joueurs passent
// par TakeDamage. Mort : l'animal tombe sur le flanc et reste 10 minutes (endormi pour le réseau) ;
// E maintenu dessus le dépèce (couteau, hache ou hache en pierre).
//
// Population : USelvaWildlifeSubsystem (apparitions autour des joueurs, budget, bruits, venin) ;
// ASelvaWildlife ne sert plus qu'aux réglages par carte. Voir specs/faune-sauvage.md.
// Corps : vrais modèles animés (table SelvaAnimalModels dans SelvaAnimal.cpp, validés par Hugo le
// 12 déc. 2026) ; formes simples en repli quand un modèle manque (fer-de-lance pour l'instant).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "SelvaAnimal.generated.h"

class UStaticMeshComponent;
class UBoxComponent;
class UAnimationAsset;

UENUM(BlueprintType)
enum class ESelvaAnimalSpecies : uint8
{
	Capybara UMETA(DisplayName = "Capybara"),
	Peccary  UMETA(DisplayName = "Pécari"),
	Deer     UMETA(DisplayName = "Daguet rouge"),
	Tapir    UMETA(DisplayName = "Tapir"),
	Caiman   UMETA(DisplayName = "Caïman"),
	Jaguar   UMETA(DisplayName = "Jaguar"),
	Monkey   UMETA(DisplayName = "Singe hurleur"),
	Snake    UMETA(DisplayName = "Fer-de-lance"),
	Count    UMETA(Hidden),
};

/** États (répliqués, pour l'animation et les sons côté client). Ne pas réordonner les quatre premiers. */
UENUM(BlueprintType)
enum class ESelvaAnimalState : uint8
{
	Wander,     // erre, broute, suit son chef de groupe
	Flee,
	Attack,
	Dead,
	Alert,      // tête haute, regarde la menace
	Ambush,     // embusqué immobile (caïman, serpent)
	Stalk,      // suit une proie à distance (jaguar)
	ReturnHome, // retourne à son territoire (caïman vers l'eau, jaguar à l'aube)
	Rest,       // repos hors de ses heures d'activité
};

UENUM(BlueprintType)
enum class ESelvaTemperament : uint8
{
	Skittish,   // fuit
	Defensive,  // se défend en groupe si on l'approche ou le blesse
	Aggressive, // attaque à vue dans son rayon (aucune espèce pour l'instant)
	Ambusher,   // embusqué, attaque de près
	Stalker,    // suit et attaque par surprise
};

UENUM(BlueprintType)
enum class ESelvaActivity : uint8
{
	Day,
	Night,
	Both,
};

UENUM(BlueprintType)
enum class ESelvaHabitat : uint8
{
	ForestFloor,
	Riverbank,
	Water,
	Canopy,
	Clearing,
};

/** Réglages d'une espèce (valeurs en code, une seule table). Distances en cm. */
struct FSelvaAnimalSpecies
{
	const TCHAR* Name = TEXT("?");
	ESelvaTemperament Temperament = ESelvaTemperament::Skittish;
	ESelvaActivity Activity = ESelvaActivity::Both;
	ESelvaHabitat Habitat = ESelvaHabitat::ForestFloor;
	float MaxHealth = 50.f;
	float WalkSpeed = 150.f;
	float RunSpeed = 550.f;
	/** Un joueur plus près le fait fuir (ou réagir selon le tempérament), quoi qu'il fasse. */
	float FleeRadius = 900.f;
	/** Charge le joueur à cette distance (0 : jamais). */
	float AggroRadius = 0.f;
	/** Vue : portée de jour (réduite de nuit sauf bNightVision), demi-angle. */
	float SightRange = 2500.f;
	float SightHalfAngle = 70.f;
	bool bNightVision = false;
	/** Ouïe : portée pour un joueur qui court (marche : 60 %, accroupi : 30 %, immobile : rien). */
	float HearingRange = 1500.f;
	/** Peur du feu (0 à 1) : à partir de 0,5 il fuit les feux de camp et les torches proches. */
	float FireFear = 0.8f;
	float BiteDamage = 0.f;
	float BiteRange = 140.f;
	float AttackCooldown = 1.2f;
	/** Embusqué : distance de la détente (caïman, serpent). */
	float StrikeRange = 0.f;
	/** Venin : dégâts par seconde et durée (s). */
	float VenomDamage = 0.f;
	int32 VenomSeconds = 0;
	/** Hauteur de vie au-dessus du sol (singes dans la canopée). */
	float CanopyHeight = 0.f;
	/** Cri d'alarme entendu par les autres animaux (0 : aucun). */
	float AlarmCallRadius = 0.f;
	float CapsuleRadius = 35.f;
	float CapsuleHalfHeight = 35.f;
	float LegLength = 20.f;
	FVector BodySize = FVector(100.f, 55.f, 50.f);
	FVector HeadSize = FVector(34.f, 26.f, 28.f);
	FLinearColor Color = FLinearColor(0.4f, 0.28f, 0.18f);
	int32 Meat = 2;
	int32 Bones = 2;
	int32 Hides = 1;
	int32 GroupMin = 1;
	int32 GroupMax = 1;
	/** Poids dans le tirage des apparitions (0 : jamais posé par le spawner). */
	float SpawnWeight = 1.f;
	/** Au plus autant d'animaux vivants de cette espèce sur la carte (0 : pas de limite propre). */
	int32 MaxAlive = 0;
	/** Au plus autant de groupes vivants de cette espèce sur la carte (0 : pas de limite propre). */
	int32 MaxGroups = 0;
};

namespace SelvaAnimals
{
	SELVA_API const FSelvaAnimalSpecies& GetSpecies(ESelvaAnimalSpecies Species);
	SELVA_API bool ParseSpecies(const FString& Text, ESelvaAnimalSpecies& Out);
	SELVA_API const TCHAR* GetStateName(ESelvaAnimalState State);
	constexpr int32 NumSpecies() { return static_cast<int32>(ESelvaAnimalSpecies::Count); }
}

UCLASS()
class SELVA_API ASelvaAnimal : public ACharacter
{
	GENERATED_BODY()

public:
	ASelvaAnimal();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual float TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	/**
	 * Cime d'un vrai arbre de la carte (instances de feuillage « Tree », « Ceiba » ou « Palm » de plus de 8 m de haut)
	 * dans un rayon autour de Near : point dans le houppier de l'arbre le plus proche. Faux s'il n'y en a pas
	 * (plage, clairière) : les singes ne flottent plus dans le vide.
	 */
	/** Relève les branches des arbres à singes du niveau dans Config/SelvaSingeBranches.txt (sans écran). Nombre d'arbres relevés. */
	static int32 BakeBranchTable(const UWorld* World);
	static bool FindTreeCrown(const UWorld* World, const FVector& Near, float Radius, FVector& OutCrown, FVector* OutTrunkBase = nullptr, FVector* OutTrunkTop = nullptr, FVector* OutTrunkAxis = nullptr, const AActor* Self = nullptr, int32 MaxPerTree = 0);

	/** Singe : 0 dans l'arbre, 1 monte, 2 descend, 3 au sol. */
	uint8 GetArborMode() const { return ArborMode; }

	/** Serveur : crée un animal posé au sol (espèce fixée avant BeginPlay). */
	static ASelvaAnimal* SpawnAnimal(UWorld* World, ESelvaAnimalSpecies Species, const FVector& GroundPoint, float Yaw);
	/** Serveur : un groupe (chef + suiveurs) autour du point ; Count <= 0 : taille tirée dans la fourchette de l'espèce. */
	static int32 SpawnHerd(UWorld* World, ESelvaAnimalSpecies Species, const FVector& GroundPoint, int32 Count, TArray<ASelvaAnimal*>* OutSpawned = nullptr);

	ESelvaAnimalSpecies GetSpecies() const { return Species; }
	const FSelvaAnimalSpecies& GetSpeciesData() const { return SelvaAnimals::GetSpecies(Species); }
	FString GetDisplayName() const;
	bool IsDead() const { return State == ESelvaAnimalState::Dead; }
	bool IsSkinned() const { return bSkinned; }
	ESelvaAnimalState GetState() const { return State; }
	float GetHealth() const { return Health; }
	AActor* GetThreat() const { return Threat.Get(); }
	ASelvaAnimal* GetLeader() const { return Leader.Get(); }
	int32 GetHerdId() const { return HerdId; }
	FVector GetHome() const { return Home; }
	bool IsAggressiveNow() const { return State == ESelvaAnimalState::Attack || State == ESelvaAnimalState::Stalk; }

	/** Serveur : dépèce la carcasse pour ce joueur. Renvoie le message à afficher ; bOutOk si c'est fait. */
	FString ServerSkin(APawn* By, bool& bOutOk);
	/** Le sac contient de quoi dépecer (couteau, hache ou hache en pierre). */
	static bool HasSkinningTool(const class USelvaInventoryComponent* Inventory);

	/** Serveur : l'animal a été blessé ou effrayé par Source (fuite ou charge, le groupe suit). */
	void ServerAlarm(AActor* Source, bool bHurt);
	/** Serveur : un bruit (coup, arbre, tir, cri d'alarme d'un autre animal) à Location, entendu jusqu'à Range. */
	void ServerHearNoise(AActor* Source, const FVector& Location, float Range, bool bAlarmCall);

	/** Serveur : une décision de l'IA tout de suite (tests). */
	void ServerThinkNow() { Think(); }
	/** Serveur : la carcasse est posée : on la laisse dormir côté réseau. */
	void ServerSettleCarcass();
	/** Serveur : réveille la réplication (carcasse déplacée : traîneau...). */
	void WakeReplication();

	/** Serveur : niveau de détail de l'IA (0 près d'un joueur, 1 moyen, 2 loin). */
	void SetSignificance(int32 Level);
	int32 GetSignificance() const { return Significance; }
	float GetThinkInterval() const;

	/** Serveur : commandes de test de la chasse (renvoie true si la commande est connue). */
	static bool ServerDebugCommand(APawn* Pawn, const TArray<FString>& Parts);
	/** Joueur local : « aimanimal [espèce] » (vise l'animal le plus proche), « animalstate », « faunedebug ». */
	static bool LocalDebugCommand(APawn* Pawn, const TArray<FString>& Parts);

	/** Temps pendant lequel la carcasse reste au sol (s). */
	UPROPERTY(EditAnywhere, Category = "Selva|Chasse")
	float CarcassLifetime = 600.f;

	// --- Tests ------------------------------------------------------------------------
	/** Test : reste immobile et ne fuit pas tant qu'il n'est pas blessé. */
	bool bTestCalm = false;
	void SetHealthForTest(float Value) { Health = FMath::Max(1.f, Value); }
	void ForceStateForTest(ESelvaAnimalState NewState, AActor* NewThreat) { Threat = NewThreat; SetState(NewState); }
	void SetStateTimeForTest(float Seconds) { StateTime = Seconds; }
	void ResetAttackCooldownForTest() { LastBiteTime = -100.f; LastAlarmCallTime = -100.f; }
	void SetHomeForTest(const FVector& InHome) { Home = InHome; }

	/** Affichage local de l'état au-dessus des animaux (commande « faunedebug »). */
	static bool bDebugDraw;

protected:
	UPROPERTY(ReplicatedUsing = OnRep_Species)
	ESelvaAnimalSpecies Species = ESelvaAnimalSpecies::Capybara;

	UPROPERTY(ReplicatedUsing = OnRep_State)
	ESelvaAnimalState State = ESelvaAnimalState::Wander;

	UPROPERTY(Replicated)
	bool bSkinned = false;

	/** Singe : 0 dans l'arbre, 1 monte le tronc, 2 descend le tronc, 3 au sol (répliqué : animation). */
	UPROPERTY(Replicated)
	uint8 ArborMode = 0;

	/** Compteur de coups reçus : chaque machine joue le sursaut quand il change. */
	UPROPERTY(ReplicatedUsing = OnRep_HitCount)
	uint8 HitCount = 0;

	UFUNCTION()
	void OnRep_HitCount();

	UFUNCTION()
	void OnRep_Species();

	UFUNCTION()
	void OnRep_State();

private:
	void ApplySpecies();
	void BuildVisual();
	/** Vrai modèle animé de l'espèce (SelvaAnimalModels) ; false s'il manque : formes simples. */
	bool BuildModelVisual();
	void UpdateVisual(float DeltaSeconds);
	void UpdateModelAnimation(float Speed, float DeltaSeconds);
	/** Sursaut d'un coup (toutes les machines). */
	void PlayHitReaction();
	void Think();
	void Die(AActor* Killer);
	void SetState(ESelvaAnimalState NewState);
	bool PickWanderPoint(float MinRadius = 300.f, float MaxRadius = 1500.f);
	void MoveTo(const FVector& Target, bool bRun);
	void FleeFrom(const FVector& Danger, float Distance = 1500.f);
	bool TryBite(AActor* Target);
	FVector GroundUnder(const FVector& At, bool& bOutFound) const;
	bool IsArboreal() const { return GetSpeciesData().CanopyHeight > 0.f; }
	/** Le caïman seul va dans l'eau ; les autres s'arrêtent au bord. */
	bool CanEnterWater() const { return Species == ESelvaAnimalSpecies::Caiman || GetSpeciesData().Habitat == ESelvaHabitat::Water; }

	// Comportements (serveur).
	void ThinkWander(float Now);
	void ThinkAlert(float Now);
	void ThinkFlee(float Now);
	void ThinkAttack(float Now);
	void ThinkAmbush(float Now);
	void ThinkStalk(float Now);
	void ThinkReturnHome(float Now);
	void ThinkRest(float Now);
	/** Singe : descendre, flâner au sol, courir au tronc et grimper. true si la décision est prise. */
	bool ThinkArboreal(float Now);
	/** Singe dans l'arbre : part vers le haut du tronc le plus proche pour descendre (faux si aucun tronc à portée). */
	bool BeginDescent();
	/** Singe : monte (bUp) du pied Bottom au haut du tronc Top puis à la branche Perch, ou descend de Perch au pied. */
	void StartClimb(bool bUp, const FVector& Bottom, const FVector& Top, const FVector& Perch, float Speed);
	void TickClimb(float DeltaSeconds);
	/** Singe : tronc d'un feuillu proche (de préférence à l'opposé du danger) : pied, haut du tronc et perchoir. */
	bool FindClimbTree(const FVector& Danger, FVector& OutBottom, FVector& OutTop, FVector& OutPerch, float& OutFaceYaw) const;
	bool IsActiveNow() const;
	/** Le survivant le plus menaçant perçu (vue, ouïe, proximité). bOutClose : sous FleeRadius. */
	APawn* PerceiveThreat(float& OutDistance, bool& bOutClose) const;
	/** Feu de camp ou torche tout près de ce point. */
	bool IsFireNear(const FVector& Point, float Margin, FVector* OutFire = nullptr) const;
	bool FearsFire() const { return GetSpeciesData().FireFear >= 0.5f; }
	/** Survivants vivants dans ce rayon autour du point. */
	int32 CountSurvivorsNear(const FVector& Point, float Radius) const;
	/** Le groupe (même troupe, ou même espèce tout près) passe dans cet état. */
	void AlarmHerd(AActor* Source, ESelvaAnimalState NewState, const FVector& Danger);
	void DoAlarmCall(AActor* Source);
	void StartAttack(AActor* Target);

	float Health = 50.f;
	FVector Home = FVector::ZeroVector;
	FVector MoveTarget = FVector::ZeroVector;
	bool bHasMoveTarget = false;
	bool bRunning = false;
	float ThinkCooldown = 0.f;
	float StateTime = 0.f;
	float NextWanderTime = 0.f;
	float LastBiteTime = -100.f;
	float LastAlarmCallTime = -100.f;
	/** Jaguar : ne se remet pas à suivre une proie avant ce temps (après un repli). */
	float StalkCooldownUntil = 0.f;
	float StuckTime = 0.f;
	float WaterCheckCooldown = 0.f;
	int32 StuckCount = 0;
	int32 BitesThisAttack = 0;
	int32 Significance = 0;
	bool bWasHurt = false;
	TWeakObjectPtr<AActor> Threat;
	FVector DangerPoint = FVector::ZeroVector;

	// Groupe.
	TWeakObjectPtr<ASelvaAnimal> Leader;
	FVector FollowOffset = FVector::ZeroVector;
	int32 HerdId = 0;

	// Visuel (formes du moteur, provisoires), toutes les machines sauf serveur dédié.
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> VisualRoot;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> HeadPart;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Legs;

	/** Serpent : anneaux du corps qui ondulent. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Segments;

	/** Boîte de visée du corps entier (coups et flèches), sans collision avec les joueurs. */
	UPROPERTY(VisibleAnywhere, Category = "Selva|Chasse")
	TObjectPtr<UBoxComponent> HitBox;

	/** Animation jouée par le modèle (rien si l'espèce est encore en formes simples). */
	UPROPERTY(Transient)
	TObjectPtr<UAnimationAsset> CurrentAnim;

	bool bHasModel = false;
	/** Modèle sans animation d'attente (Tripo : capybara, tapir, jaguar) : à l'arrêt il est figé, donc il flâne plus. */
	bool bNoIdleAnim = false;
	/** Modèles à marche seule : marche, fondu vers la pose debout, tête et respiration (USelvaTripoAnimInstance). */
	float TripoWalkTime = 0.f;
	float TripoWalkRate = 0.f;
	float TripoStand = 0.f;
	bool bTripoWasWalking = false;
	/** Échelle du modèle, base de la respiration à l'arrêt. */
	float ModelScale = 1.f;
	FVector HeadBase = FVector::ZeroVector;
	float WalkPhase = 0.f;
	float DeathTilt = 0.f;
	/** Place du modèle debout (base de la bascule de mort et du sursaut). */
	FTransform ModelBase = FTransform::Identity;
	/** Sursaut : temps restant (s) et côté. */
	float FlinchTime = 0.f;
	float FlinchSide = 1.f;
	/** Animation de coup en cours (cochon, cerf) : on n'en change pas avant ce temps. */
	float HitAnimUntil = 0.f;
	bool bFlinchApplied = false;
	bool bModelHasDeath = false;
	/** Singe posé dans une cime par SpawnAnimal : vit dans l'arbre (sinon il n'a rien à faire au sol). */
	bool bStartInTree = false;
	// 14 déc. : dans l'arbre, accroché contre l'écorce, tourné vers le tronc (axe à hauteur de la prise).
	FVector PerchTrunk = FVector::ZeroVector;
	bool bHasPerch = false;
	// Pose du singe accroché : le corps penché vers le tronc (base de la pose mémorisée au premier passage).
	FTransform PerchSkinBase;
	bool bPerchSkinSaved = false;
	float PerchLeanNow = 0.f;
	// Recul du corps (cm, vers l'extérieur du tronc) mesuré une fois la pose figée : touche l'écorce sans la traverser.
	float PerchFit = 0.f;
	bool bPerchFitDone = false;
	void FitPerchToBark();
public:
	/** Lisière : posé dans les premiers buissons face au sable ; il y flâne sans sortir à découvert. */
	bool bEdgeHome = false;
private:
	/** Singe : tronc en cours (pied, perchoir), avancée 0-1, vitesse, rythme des tractions, orientation face au tronc. */
	FVector ClimbBottom = FVector::ZeroVector;
	FVector ClimbTop = FVector::ZeroVector;
	FVector ClimbPerch = FVector::ZeroVector;
	float ClimbAlpha = 0.f;
	float ClimbSpeed = 200.f;
	float ClimbPhase = 0.f;
	float ClimbWait = 0.f;
	float ClimbYaw = 0.f;
	/** Singe : prochaine descente possible, fin du séjour au sol, tronc visé pour remonter. */
	float NextDescentTime = 0.f;
	float GroundUntil = 0.f;
	bool bHasClimbTree = false;
	/** Animation (toutes les machines) : dernier mode vu, fins des passages tronc-sol. */
	uint8 LastArborMode = 0;
	float ClimbSitUntil = 0.f;
	float SitClimbUntil = 0.f;
	/** Captures : animation imposée (commande animalanim), jouée en boucle à la place du choix habituel. */
	UPROPERTY(Transient)
	TObjectPtr<UAnimationAsset> ForcedAnim;
	bool bSkinVisualDone = false;
	bool bVisualBuilt = false;
	FTimerHandle SettleTimer;

	friend class USelvaWildlifeSubsystem;
};
