// Selva - cache derrière la cascade (specs/cache-cascade-piolet.md) : acteurs de carte.
//
//  - ASelvaClimbWall : paroi de « roche à piolet » provisoire (bloc ocre). Toute surface peut aussi
//    être rendue grimpable par l'étiquette « SelvaPiolet » (acteur ou composant) ou par un matériau
//    physique dont le nom contient « RochePiolet ». Voir USelvaClimbComponent.
//  - ASelvaRopeAnchor : point d'ancrage en haut d'une paroi. Un joueur qui a le piolet y déroule une
//    échelle de corde (E) ; tout le groupe s'en sert ensuite sans piolet. Répliqué, sauvegardé.
//  - ASelvaCocoonWall : mur de cocons de sève qui ferme la Réserve. Se taille (arme de mêlée : hache,
//    machette, couteau...) ou se brûle (torche allumée tenue contre lui, lance-flammes). Sauvegardé.
//  - ASelvaCacheReserve : la Réserve. Garnit ses caisses (munitions, soins, silencieux) la première
//    fois qu'un joueur approche, une seule fois par partie (sauvegardé ; les objets posés sont gardés
//    par la sauvegarde comme tous les objets au sol).
//  - ASelvaCacheHammock : hamac de la Réserve. E : se reposer, la Réserve devient le point de
//    réapparition (comme un couchage) et la partie est sauvegardée.
//
// Formes provisoires du moteur seulement : aucun modèle 3D tant qu'Hugo n'a pas validé d'image.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaSaveGame.h"
#include "SelvaCacheActors.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class UTextRenderComponent;
struct FHitResult;

/** Nature d'une surface grimpable. */
UENUM()
enum class ESelvaClimbSurface : uint8
{
	None,
	Rock,    // roche à piolet : piolet en main, coûte de l'endurance
	Ladder   // échelle de corde : tout le monde, sans endurance
};

namespace SelvaCache
{
	/** Étiquettes reconnues sur un acteur ou un composant. */
	inline const FName RockTag(TEXT("SelvaPiolet"));
	inline const FName LadderTag(TEXT("SelvaEchelle"));

	/** Nature de la surface touchée (étiquette du composant ou de l'acteur, ou matériau physique). */
	SELVA_API ESelvaClimbSurface GetSurface(const FHitResult& Hit);

	/** Portée du bruit d'un tir : réduite si l'arme est un pistolet et que le tireur a le silencieux. */
	SELVA_API float GetShotNoiseRange(const AActor* Shooter, FName AmmoId, float DefaultRange);

	/** Portée à laquelle on entend encore un tir silencieux (cm). [H] */
	inline constexpr float SilencedShotRange = 1500.f;
}

UCLASS()
class SELVA_API ASelvaClimbWall : public AActor
{
	GENERATED_BODY()

public:
	ASelvaClimbWall();
	virtual void OnConstruction(const FTransform& Transform) override;

	/** Taille du bloc en cm (X = épaisseur, Y = largeur, Z = hauteur). L'origine de l'acteur est au centre du bloc. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Escalade")
	FVector Size = FVector(200.f, 600.f, 1800.f);

	void SetSize(const FVector& InSize);

protected:
	UPROPERTY(VisibleAnywhere, Category = "Selva|Escalade")
	TObjectPtr<UStaticMeshComponent> Block;
};

UCLASS()
class SELVA_API ASelvaRopeAnchor : public AActor, public ISelvaSaveable
{
	GENERATED_BODY()

public:
	ASelvaRopeAnchor();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void SerializeForSave(FArchive& Ar) override;

	/** Longueur de l'échelle sous l'ancrage (cm). L'échelle pend le long de -Z, collée à la paroi
	 *  qui est derrière l'ancrage (-X) ; poser l'acteur au bord, X tourné vers le vide. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Escalade", meta = (ClampMin = "100"))
	float LadderLength = 1800.f;

	/** Serveur : déroule (ou retire, tests) l'échelle. Après un changement de LadderLength en jeu, appeler RebuildLadder. */
	void SetDeployed(bool bNew);
	bool IsDeployed() const { return bDeployed; }

	/** Le joueur peut-il dérouler l'échelle (piolet dans le sac) ? Texte de refus sinon. */
	FString CanDeploy(const APawn* Pawn) const;
	FString GetAimText(const APawn* Viewer) const;

	/** Distance d'utilisation (cm). */
	static constexpr float UseRange = 300.f;

protected:
	virtual void BeginPlay() override;
	UFUNCTION() void OnRep_Deployed();

public:
	void RebuildLadder();

protected:

	UPROPERTY(VisibleAnywhere, Category = "Selva|Escalade")
	TObjectPtr<UStaticMeshComponent> Peg;

	/** Surface grimpable de l'échelle (étiquette SelvaEchelle), active une fois déroulée. */
	UPROPERTY(VisibleAnywhere, Category = "Selva|Escalade")
	TObjectPtr<UBoxComponent> LadderSurface;

	UPROPERTY(ReplicatedUsing = OnRep_Deployed)
	bool bDeployed = false;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> LadderParts;
};

UCLASS()
class SELVA_API ASelvaCocoonWall : public AActor, public ISelvaSaveable
{
	GENERATED_BODY()

public:
	ASelvaCocoonWall();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual float TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;
	virtual void SerializeForSave(FArchive& Ar) override;

	/** Largeur et hauteur du passage (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Cache")
	FVector2D Size = FVector2D(300.f, 260.f);

	/** Coups de mêlée cumulés pour le tailler (points de dégâts). [H] */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Cache", meta = (ClampMin = "1"))
	float MaxHealth = 90.f;

	/** Torche allumée tenue à moins de cette distance (cm) pendant BurnSeconds : il brûle. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Cache")
	float TorchRange = 220.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Cache")
	float BurnSeconds = 2.f;

	bool IsCleared() const { return bCleared; }
	float GetHealth() const { return Health; }
	/** Serveur : ouvre (ou referme, tests) le passage. */
	void SetCleared(bool bNew, const TCHAR* How = TEXT("test"));

protected:
	virtual void BeginPlay() override;
	UFUNCTION() void OnRep_Cleared();
	void RebuildVisual();

	UPROPERTY(VisibleAnywhere, Category = "Selva|Cache")
	TObjectPtr<UBoxComponent> Blocker;

	UPROPERTY(ReplicatedUsing = OnRep_Cleared)
	bool bCleared = false;

	UPROPERTY(Replicated)
	float Health = 90.f;

	float TorchTime = 0.f;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Cocoons;
};

/** Un lot du butin : objet, nombre, place relative à la Réserve. */
USTRUCT(BlueprintType)
struct FSelvaCacheLoot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Cache") FName ItemId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Cache") int32 Count = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Cache") FVector Offset = FVector::ZeroVector;
};

UCLASS()
class SELVA_API ASelvaCacheReserve : public AActor, public ISelvaSaveable
{
	GENERATED_BODY()

public:
	ASelvaCacheReserve();
	virtual void SerializeForSave(FArchive& Ar) override;

	/** Le butin (rempli par défaut selon la spec, réglable dans la carte). [H] quantités. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Cache")
	TArray<FSelvaCacheLoot> Loot;

	/** Un joueur à cette distance (cm) déclenche le garnissage. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Cache")
	float StockRange = 1500.f;

	/** Serveur : pose le butin s'il ne l'a jamais été. Renvoie le nombre d'objets posés. */
	int32 Stock();
	bool IsStocked() const { return bStocked; }

	/** Butin par défaut de la spec : munitions de chaque arme à feu, flèches, soins, silencieux. */
	static TArray<FSelvaCacheLoot> MakeDefaultLoot();

protected:
	virtual void BeginPlay() override;
	void ServerCheck();

	/** Trois caisses (formes provisoires). */
	UPROPERTY(VisibleAnywhere, Category = "Selva|Cache")
	TArray<TObjectPtr<UStaticMeshComponent>> Crates;

	bool bStocked = false;
	FTimerHandle CheckTimer;
};

UCLASS()
class SELVA_API ASelvaCacheHammock : public AActor
{
	GENERATED_BODY()

public:
	ASelvaCacheHammock();

	/** Serveur : le joueur se repose (point de réapparition, endurance, sommeil, sauvegarde). Texte du résultat. */
	FString ServerRest(APawn* Pawn);
	FString GetAimText(const APawn* Viewer) const;

	/** Délai minimum entre deux repos du même joueur (s), comme un couchage. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Cache")
	float RestInterval = 60.f;

	static constexpr float UseRange = 300.f;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Selva|Cache")
	TObjectPtr<UStaticMeshComponent> Cloth;
};
