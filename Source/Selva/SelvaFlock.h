// Selva - vols d'oiseaux et bancs de poissons : un seul acteur par groupe (bon marché).
//
// Les membres ne sont pas des personnages : ce sont les instances d'un seul maillage, dont la
// position est une fonction du temps du serveur (répliqué par l'horloge du GameState), du centre et
// d'une graine. Les clients calculent donc les mêmes positions sans recevoir de mouvement : seuls
// le centre, le point de départ d'un envol, son heure, l'heure d'une dispersion et le masque des
// membres vivants sont répliqués.
//   - Oiseaux : picorent au sol d'une clairière ; un joueur qui approche (12 m, 20 m en courant), un
//     bruit ou un cri d'alarme les envole vers un autre point à 60-100 m.
//   - Poissons : tournent en banc sous la surface ; ils se dispersent quand on approche ou qu'on frappe.
// Chaque membre peut être touché (flèche, lance, harpon, balle) : il tombe et laisse de la viande
// crue (oiseau) ou un poisson cru (poisson) à ramasser.
// Formes simples PROVISOIRES.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaFlock.generated.h"

class UInstancedStaticMeshComponent;

UENUM(BlueprintType)
enum class ESelvaFlockKind : uint8
{
	Birds UMETA(DisplayName = "Oiseaux"),
	Fish  UMETA(DisplayName = "Poissons"),
};

UCLASS()
class SELVA_API ASelvaFlock : public AActor
{
	GENERATED_BODY()

public:
	ASelvaFlock();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual float TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	/** Serveur : un vol (Center = sol) ou un banc (Center = surface de l'eau). Count <= 0 : au hasard. */
	static ASelvaFlock* SpawnFlock(UWorld* World, ESelvaFlockKind Kind, const FVector& Center, int32 Count = 0);

	ESelvaFlockKind GetKind() const { return Kind; }
	int32 GetCount() const { return Count; }
	int32 GetNumAlive() const;
	bool IsMemberAlive(int32 Index) const { return Index >= 0 && Index < Count && (AliveMask & (1u << Index)) != 0; }
	FVector GetCenter() const { return Center; }
	/** Position d'un membre à ce temps du serveur. */
	FVector GetMemberLocation(int32 Index, double ServerTime) const;
	double GetServerTime() const;
	/** En vol (oiseaux) ou dispersé (poissons). */
	bool IsScared(double ServerTime) const;
	FString GetDisplayName() const;
	/** Centre des oiseaux visibles (captures de test) ; faux s'il n'y en a pas. */
	bool GetBirdsCenter(FVector& Out) const;

	/** Serveur : un danger à ce point : envol (oiseaux) ou dispersion (poissons). */
	void ServerScare(const FVector& From);
	/** Serveur : tue un membre (index ou le plus proche du point) ; dépose sa viande. Renvoie vrai si un membre est tombé. */
	bool ServerKillMember(int32 Index, const FVector& Near);

	/** Serveur : décision tout de suite (tests). */
	void ServerThinkNow() { Think(); }
	void SetSignificance(int32 Level);

	/** Distance d'envol (cm) : marche ; en courant x1,7. */
	float ScareRadius = 1200.f;

protected:
	UPROPERTY(Replicated)
	ESelvaFlockKind Kind = ESelvaFlockKind::Birds;

	UPROPERTY(Replicated)
	uint8 Count = 8;

	UPROPERTY(Replicated)
	int32 Seed = 0;

	UPROPERTY(Replicated)
	uint32 AliveMask = 0xFFFFFFFFu;

	/** Centre actuel (sol ou surface), point de départ du dernier envol, son heure (temps serveur). */
	UPROPERTY(Replicated)
	FVector_NetQuantize Center;

	UPROPERTY(Replicated)
	FVector_NetQuantize From;

	UPROPERTY(Replicated)
	float MoveStart = -1000.f;

	UPROPERTY(Replicated)
	float MoveDuration = 0.f;
	/** Heure serveur du prochain changement de coin sans danger (les oiseaux bougent d'eux-mêmes). */
	double NextWander = -1.0;
	void Wander(double Now);

	UPROPERTY(Replicated)
	float ScatterStart = -1000.f;

private:
	void Think();
	void BuildVisual();
	void UpdateInstances(double ServerTime);
	/** Données propres à un membre, tirées de la graine. */
	void GetMemberParams(int32 Index, float& OutRadius, float& OutPhase, float& OutSpeed, float& OutDepth, FVector& OutOffset) const;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Faune")
	TObjectPtr<UInstancedStaticMeshComponent> Members;

	/** Oiseaux : un vrai modèle animé par membre (les instances restent, cachées, pour les touches). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<class USkeletalMeshComponent>> BirdMeshes;

	UPROPERTY(Transient)
	TArray<TObjectPtr<class UAnimationAsset>> BirdAnims;

	void UpdateBirdMeshes(double ServerTime);

	/** Hauteur du sol sous chaque oiseau posé, pour le centre où elle a été mesurée. */
	TArray<float> BirdGroundZ;
	FVector BirdGroundCenter = FVector(1e9f);
	float BirdScale = 1.f;
	float BirdFeetZ = 0.f;
	float ThinkCooldown = 0.f;
	float ThinkInterval = 0.4f;
	float InstanceCooldown = 0.f;
	float InstanceInterval = 0.f;
	bool bVisualBuilt = false;
};
