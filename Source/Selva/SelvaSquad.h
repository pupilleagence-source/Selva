// Selva - groupe de mutants (lot 3), hôte uniquement.
//
// Un groupe partage ce que voit chacun de ses membres et suit une tactique commune :
//   Rôde      : chacun pour soi (comportement du lot 1).
//   Observe   : la proie est repérée ; le groupe se tient à distance (22 à 28 m) et la regarde.
//   Encercle  : chacun gagne sa place sur un cercle de 9 m autour d'elle : le Meneur devant,
//               les Flanqueurs sur les côtés, le Rabatteur derrière (il la pousse vers le Meneur),
//               le Guetteur reste en retrait.
//   Attaque   : chasse et coups, au plus StrikeTokens frappeurs à la fois (les autres tournent autour).
//   Repli     : tout le groupe part ensemble à 45 m, puis attend avant de recommencer.
// Le passage d'une tactique à l'autre dépend de la phase du directeur (USelvaEnemyDirector) :
// pas d'encerclement au calme, pas d'attaque avant le pic, repli à la détente.
//
// Groupe « silhouettes » (SetWatchOnly, première nuit, USelvaFirstNight) : il ne fait qu'observer un
// point (le camp) à 28 m, ne passe jamais à l'encerclement ni à l'attaque, recule à 45 m si un joueur
// approche à moins de 14 m ou le touche, puis revient observer un peu plus loin sur le cercle.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "SelvaSquad.generated.h"

class APawn;
class ASelvaEnemyAIController;
class ASelvaEnemyCharacter;

UENUM(BlueprintType)
enum class ESelvaSquadRole : uint8
{
	None,
	Leader,    // Meneur : devant la proie, frappe en premier
	Beater,    // Rabatteur : derrière, pousse la proie vers le Meneur
	Flanker,   // Flanqueur : sur les côtés, coupe les fuites
	Lookout    // Guetteur : en retrait, garde la proie en vue
};

UENUM(BlueprintType)
enum class ESelvaSquadTactic : uint8
{
	Roam,
	Observe,
	Encircle,
	Attack,
	Retreat
};

UENUM(BlueprintType)
enum class ESelvaTensionPhase : uint8
{
	Calm,     // les groupes rôdent ou observent de loin
	BuildUp,  // ils encerclent, se montrent
	Peak,     // ils attaquent
	Relax     // ils se replient
};

/** Ordre donné par le groupe à un membre (lu par son contrôleur). */
struct FSelvaSquadOrder
{
	ESelvaSquadTactic Tactic = ESelvaSquadTactic::Roam;
	/** Où se tenir (Observe, Encircle) ou où aller (Retreat). */
	FVector Location = FVector::ZeroVector;
	TWeakObjectPtr<AActor> Target;
};

UCLASS()
class SELVA_API USelvaSquad : public UObject
{
	GENERATED_BODY()

public:
	void Init(int32 InId, const TArray<ASelvaEnemyCharacter*>& InMembers);

	/** Hôte : 4 fois par seconde (appelé par le directeur). */
	void Tick(float DeltaSeconds, ESelvaTensionPhase Phase, int32 PlayerCount);

	bool IsEmpty() const;
	int32 GetId() const { return Id; }
	int32 NumAlive() const;
	ESelvaSquadTactic GetTactic() const { return Tactic; }
	APawn* GetTarget() const { return Target.Get(); }
	ESelvaSquadRole GetRole(const ASelvaEnemyAIController* Member) const;
	FSelvaSquadOrder GetOrder(const ASelvaEnemyAIController* Member) const;

	/** Coups : au plus N frappeurs à la fois. Vrai si ce membre peut frapper maintenant. */
	bool TryTakeStrikeToken(const ASelvaEnemyAIController* Member);
	void ReleaseStrikeToken(const ASelvaEnemyAIController* Member);

	/** Test : force une tactique. */
	void ForceTactic(ESelvaSquadTactic NewTactic);

	// --- Silhouettes (première nuit) -----------------------------------------------------------
	/** Le groupe ne fait plus qu'observer Focus (le camp) : jamais d'encerclement ni d'attaque. */
	void SetWatchOnly(const FVector& Focus);
	bool IsWatchOnly() const { return bWatchOnly; }
	FVector GetWatchFocus() const { return WatchFocus; }
	/** Le camp a bougé (feu allumé, joueurs partis) : les places suivent. */
	void SetWatchFocus(const FVector& Focus) { WatchFocus = Focus; }
	/** Fin de la nuit : repli sans retour. */
	void LeaveForGood();
	bool IsLeavingForGood() const { return bWatchLeaving; }
	/** Replis depuis le début (joueur trop près, coup reçu). */
	int32 GetWatchRetreats() const { return WatchRetreats; }
	/** Distance d'observation autour du camp et distance qui fait reculer (cm). */
	static constexpr float WatchRadius = 2800.f;
	static constexpr float WatchTooClose = 1400.f;

	FString Describe() const;

	static const TCHAR* TacticName(ESelvaSquadTactic T);
	static const TCHAR* RoleName(ESelvaSquadRole R);

private:
	struct FMember
	{
		TWeakObjectPtr<ASelvaEnemyAIController> Controller;
		ESelvaSquadRole Role = ESelvaSquadRole::None;
		float SlotAngle = 0.f;      // radians, autour de la proie (encerclement)
		FVector Slot = FVector::ZeroVector;
		bool bInSlot = false;
	};

	void AssignRoles();
	void UpdateTarget(int32 PlayerCount);
	void TickWatch(float DeltaSeconds, int32 PlayerCount);
	void SetTactic(ESelvaSquadTactic NewTactic, const TCHAR* Why);
	void AssignRingAngles(float LeaderBias);
	void ComputeSlots(float Radius, float LookoutRadius);
	FVector Centroid() const;
	FVector GroundAt(const FVector& Point) const;
	ASelvaEnemyAIController* GetController(const FMember& M) const;

	int32 Id = 0;
	int32 InitialCount = 0;
	TArray<FMember> Members;
	TWeakObjectPtr<APawn> Target;
	FVector TargetLocation = FVector::ZeroVector;
	double LastTargetSeenTime = -1000.0;
	ESelvaSquadTactic Tactic = ESelvaSquadTactic::Roam;
	float TacticTime = 0.f;
	float ObserveDuration = 6.f;
	FVector RetreatPoint = FVector::ZeroVector;
	float CooldownLeft = 0.f;      // repos au point de repli
	float RetreatRest = 20.f;      // durée de ce repos (s)
	bool bRetreatHolding = false;
	TMap<TWeakObjectPtr<const ASelvaEnemyAIController>, double> StrikeTokens;
	int32 MaxStrikeTokens = 2;
	bool bForced = false;

	// Silhouettes
	bool bWatchOnly = false;
	bool bWatchLeaving = false;
	FVector WatchFocus = FVector::ZeroVector;
	int32 WatchRetreats = 0;
	float LastWatchHealth = -1.f;
};
