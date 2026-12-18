// Selva - mini-boss de la cache de la cascade : l'Aïeule (specs/cache-cascade-piolet.md).
//
// Une très vieille Entrelacs, 2,5 fois plus grande, peau plus sombre, ventre couvert de cocons.
// Corps provisoire : la fiche Entrelacs (formes simples) mise à l'échelle, rien de nouveau à valider.
//
//  - ASelvaAieuleArena : posée au centre du sol du Puits. Elle tient le combat : apparition de
//    l'Aïeule quand un joueur entre, trois amarres, spores et petites Entrelacs selon le nombre de
//    joueurs, victoire gardée par la sauvegarde (elle ne réapparaît jamais). Elle ne sort jamais du puits.
//  - ASelvaAieuleMooring : amarre (grosse racine tendue en travers du puits). Se coupe de près
//    (arme de mêlée) ou se brûle ; flèches et balles n'y font rien.
//  - ASelvaAieule : le boss. Accrochée aux murs et à la voûte (hors de portée) tant qu'il reste une
//    amarre ; chaque amarre coupée la fait tomber, sonnée 6 s (fenêtre de mêlée), puis elle remonte.
//    Après la troisième, elle se bat au sol (cerveau des Entrelacs, plus rapide, charges et morsures).
//    Feu : les mutants végétaux brûlent (multiplicateur commun du lance-flammes) et une torche brandie
//    la fait reculer au sol. Flèches efficaces sur le ventre (x1,5 tant qu'elle est accrochée).
//
// Réseau : l'hôte décide de tout ; la phase est répliquée (sonnée = figée chez tous).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaSaveGame.h"
#include "SelvaAieule.generated.h"

class ASelvaAieuleArena;
class UStaticMeshComponent;
class USelvaEnemyArchetype;

namespace SelvaAieule
{
	/** Fiche de l'Aïeule (copie de l'Entrelacs, à l'échelle), désignée « aieule ». */
	SELVA_API USelvaEnemyArchetype* GetArchetype();
}

UENUM()
enum class ESelvaAieulePhase : uint8
{
	Clinging,  // accrochée aux murs et à la voûte
	Falling,   // une amarre coupée : elle tombe
	Stunned,   // sonnée au sol
	Climbing,  // remonte vers la voûte
	Ground     // plus d'amarre : combat au sol
};

UCLASS()
class SELVA_API ASelvaAieuleMooring : public AActor
{
	GENERATED_BODY()

public:
	ASelvaAieuleMooring();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual float TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	/** Serveur : pose l'amarre entre deux points (monde). */
	void Setup(ASelvaAieuleArena* InArena, int32 InIndex, const FVector& A, const FVector& B, float InHealth);
	/** Serveur : coupe ou rétablit (chargement, tests). */
	void SetCut(bool bNew, bool bNotify);
	bool IsCut() const { return bCut; }
	float GetHealth() const { return Health; }
	int32 GetIndex() const { return Index; }
	/** Point de l'amarre le plus proche. */
	FVector GetClosestPoint(const FVector& From) const;

	/** Distance (cm) depuis laquelle un coup porté par un pion compte comme un coup de mêlée. */
	static constexpr float MeleeReach = 450.f;

protected:
	UFUNCTION() void OnRep_Shape();
	void RebuildVisual();

	UPROPERTY(VisibleAnywhere, Category = "Selva|Aïeule")
	TObjectPtr<UStaticMeshComponent> Root;

	UPROPERTY(ReplicatedUsing = OnRep_Shape) FVector_NetQuantize PointA;
	UPROPERTY(ReplicatedUsing = OnRep_Shape) FVector_NetQuantize PointB;
	UPROPERTY(ReplicatedUsing = OnRep_Shape) bool bCut = false;
	UPROPERTY(Replicated) float Health = 60.f;

	TWeakObjectPtr<ASelvaAieuleArena> Arena;
	int32 Index = 0;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Stumps;
};

/** Une amarre : deux points relatifs au centre du sol de l'arène. */
USTRUCT(BlueprintType)
struct FSelvaMooringSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Aïeule", meta = (MakeEditWidget = true)) FVector Start = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Aïeule", meta = (MakeEditWidget = true)) FVector End = FVector::ZeroVector;
	/** D'où on la coupe (repère pour la carte : sol, galerie, paroi). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Aïeule") FString From;
};

UCLASS()
class SELVA_API ASelvaAieuleArena : public AActor, public ISelvaSaveable
{
	GENERATED_BODY()

public:
	ASelvaAieuleArena();
	virtual void Tick(float DeltaSeconds) override;
	virtual void SerializeForSave(FArchive& Ar) override;

	// --- Puits (repère : l'acteur au centre du sol) ---------------------------------------------
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Aïeule") float Radius = 1200.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Aïeule") float Height = 2400.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Aïeule") TArray<FSelvaMooringSpec> Moorings;

	// --- Combat [H] --------------------------------------------------------------------------------
	/** Vie pour un joueur ; x (1 + PerExtraPlayer par joueur en plus). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Aïeule") float BaseHealth = 600.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Aïeule") float HealthPerExtraPlayer = 0.5f;
	/** Petites Entrelacs à la fois, selon le nombre de joueurs (1, 2, 3, 4). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Aïeule") TArray<int32> AddsByPlayers = { 1, 2, 3, 4 };
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Aïeule") float AddsInterval = 25.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Aïeule") float SporeInterval = 10.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Aïeule") float SporeRadius = 450.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Aïeule") float StunSeconds = 6.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Aïeule") float MooringHealth = 60.f;

	// --- Lecture ------------------------------------------------------------------------------------
	bool IsDefeated() const { return bDefeated; }
	ASelvaAieule* GetBoss() const { return Boss; }
	int32 GetMooringsLeft() const;
	ASelvaAieuleMooring* GetMooring(int32 Index) const { return SpawnedMoorings.IsValidIndex(Index) ? SpawnedMoorings[Index].Get() : nullptr; }
	bool IsInside(const FVector& Location, float Margin = 0.f) const;
	/** Joueurs vivants dans le puits. */
	void GetPlayersInside(TArray<APawn*>& Out) const;
	/** Nombre de joueurs de la partie (pour la vie et les renforts). */
	int32 GetPlayerCount() const;
	/** Point d'accroche au hasard sur les murs hauts ou la voûte (monde). */
	FVector RandomPerch() const;
	FVector GetFloorCenter() const { return GetActorLocation(); }

	// --- Serveur -------------------------------------------------------------------------------------
	/** Fait apparaître l'Aïeule (sauf si vaincue ou déjà là). */
	ASelvaAieule* StartFight();
	void OnMooringCut(int32 Index);
	/** Renforts : petites Entrelacs au sol, sans dépasser le maximum du nombre de joueurs. */
	int32 SpawnAdds();
	int32 CountAliveAdds() const;
	/** Tests : remet le puits à neuf (amarres, victoire, boss retiré). */
	void ResetForTest();

	/** Amarres par défaut : une depuis le sol, une depuis la galerie, une depuis la paroi à piolet. */
	static TArray<FSelvaMooringSpec> MakeDefaultMoorings(float InRadius, float InHeight);

protected:
	virtual void BeginPlay() override;
	void SpawnMoorings();
	void ApplySavedCuts();

	UPROPERTY(Transient) TObjectPtr<ASelvaAieule> Boss;
	UPROPERTY(Transient) TArray<TObjectPtr<ASelvaAieuleMooring>> SpawnedMoorings;
	TArray<TWeakObjectPtr<ASelvaEnemyCharacter>> Adds;

	bool bDefeated = false;
	TArray<bool> SavedCuts;
};

UCLASS()
class SELVA_API ASelvaAieule : public ASelvaEnemyCharacter
{
	GENERATED_BODY()

public:
	ASelvaAieule();
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual float TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	void SetArena(ASelvaAieuleArena* InArena) { Arena = InArena; }
	ESelvaAieulePhase GetPhase() const { return Phase; }
	/** Serveur : une amarre vient d'être coupée. */
	void OnMooringCut();
	/** Serveur : passe directement à une phase (chargement d'une partie, tests). */
	void SetPhase(ESelvaAieulePhase NewPhase);

	/** Vitesse sur les murs (cm/s). [H] */
	UPROPERTY(EditAnywhere, Category = "Selva|Aïeule") float WallSpeed = 450.f;

protected:
	UFUNCTION() void OnRep_Phase();

	UPROPERTY(ReplicatedUsing = OnRep_Phase)
	ESelvaAieulePhase Phase = ESelvaAieulePhase::Clinging;

	TWeakObjectPtr<ASelvaAieuleArena> Arena;

private:
	void TickWall(float DeltaSeconds);
	bool MoveToward(const FVector& Goal, float Speed, float DeltaSeconds);
	FVector Perch = FVector::ZeroVector;
	float PerchPause = 0.f;
	float PhaseTime = 0.f;
	float SporeTimer = 0.f;
	float AddsTimer = 0.f;
};
