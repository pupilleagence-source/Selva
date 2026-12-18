// Selva - végétation de la carte qu'on coupe : arbres, palmiers, arbustes, fougères, grandes feuilles.
//
// La végétation des cartes est posée en instances (HISM, par Tools/Ile/build_depart.py). Ce système la
// rend coupable sans toucher aux cartes :
//   - Le maillage de chaque composant d'instances donne sa sorte (USelvaFoliageSubsystem::Classify) :
//     fougère, grande feuille, arbuste, palmier bas, bananier, arbre. Les herbes, lierres, rochers et
//     arbres géants (fromagers) ne se coupent pas.
//   - Clic gauche avec une arme ou un outil de mêlée : la plante visée (même sans collision, au plus
//     près de la ligne de visée) prend un coup (ASelvaCharacter::Server_CutFoliage). Une fougère tombe
//     d'un coup, un arbuste en deux, un palmier bas ou un bananier en trois. Elle disparaît chez tout le
//     monde et laisse ce qu'elle donne au sol : feuilles, bâtons, parfois une liane.
//   - Un arbre de la carte est remplacé au premier coup par un ASelvaTree du même modèle, à la même place :
//     la suite (vie, chute, bûches) est celle des arbres abattables ; il laisse en plus bâtons et lianes.
//   - Les plantes coupées sont répliquées (ASelvaFoliageCutState, toujours pertinent, invités tardifs
//     compris) et gardées par la sauvegarde. Un arbre entamé mais pas abattu repousse au chargement.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "SelvaFoliageCut.generated.h"

class ASelvaTree;
class UInstancedStaticMeshComponent;
class UStaticMesh;
class USoundBase;
class ULevel;

UENUM()
enum class ESelvaFoliageKind : uint8
{
	None,
	Fern,     // fougère, plante basse : 1 coup, feuilles
	Leaves,   // grandes feuilles (monstera, taro, héliconia) : 1 coup, feuilles
	Bush,     // arbuste, petit arbre : 2 coups, bâtons et feuilles, parfois une liane
	Palm,     // palmier bas, bananier : 3 coups, feuilles et lianes
	Tree,     // arbre : remplacé par un ASelvaTree (bûches)
};

/** Une plante coupée : composant d'instances (nom de l'acteur de carte + nom du composant) et instance. */
USTRUCT()
struct FSelvaCutFoliage
{
	GENERATED_BODY()

	UPROPERTY()
	FName Owner;

	UPROPERTY()
	FName Component;

	UPROPERTY()
	int32 Index = INDEX_NONE;

	bool operator==(const FSelvaCutFoliage& Other) const { return Owner == Other.Owner && Component == Other.Component && Index == Other.Index; }
};

FORCEINLINE uint32 GetTypeHash(const FSelvaCutFoliage& Cut)
{
	return HashCombine(HashCombine(GetTypeHash(Cut.Owner), GetTypeHash(Cut.Component)), GetTypeHash(Cut.Index));
}

/** Liste répliquée des plantes coupées (une par partie, créée par le serveur). */
UCLASS(NotPlaceable)
class SELVA_API ASelvaFoliageCutState : public AActor
{
	GENERATED_BODY()

public:
	ASelvaFoliageCutState();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(ReplicatedUsing = OnRep_Cuts)
	TArray<FSelvaCutFoliage> Cuts;

	UFUNCTION()
	void OnRep_Cuts();

	/** Coup sur une plante : son chez tout le monde (cosmétique). */
	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_Hit(FVector_NetQuantize Where, bool bCut);

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> HitSound;
};

UCLASS()
class SELVA_API USelvaFoliageSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static USelvaFoliageSubsystem* Get(const UObject* WorldContextObject);

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** Sorte de plante d'après le nom de son maillage. */
	static ESelvaFoliageKind Classify(const UStaticMesh* Mesh);

	/** Nom affiché (« Fougère », « Arbuste »...). */
	static FString GetKindName(ESelvaFoliageKind Kind);

	/**
	 * Plante coupable visée depuis Start dans la direction Direction, à Range au plus : l'instance touchée
	 * par la visée si AimHit en est une (plante avec collision), sinon la plus proche de la ligne de visée
	 * dans un cône étroit, à vue (Ignore : le pion qui vise). Renvoie false si rien.
	 */
	bool FindTarget(const FVector& Start, const FVector& Direction, float Range, const FHitResult* AimHit, const AActor* Ignore,
		UInstancedStaticMeshComponent*& OutComponent, int32& OutIndex) const;

	/** Sorte d'une instance précise (None si coupée, introuvable ou arbre géant). */
	ESelvaFoliageKind GetInstanceKind(const UInstancedStaticMeshComponent* Component, int32 Index) const;

	/** Instance d'un composant coupable par son nom (réseau, sauvegarde). */
	UInstancedStaticMeshComponent* FindComponent(FName Owner, FName Component) const;

	/** Clé réseau d'un composant (acteur de carte + nom du composant). */
	static bool MakeKey(const UInstancedStaticMeshComponent* Component, FName& OutOwner, FName& OutComponent);

	/** Sorte d'un composant indexé (None s'il n'est pas coupable). */
	ESelvaFoliageKind GetKind(const UInstancedStaticMeshComponent* Component) const;

	/** Vrai si l'instance a déjà été coupée (ou remplacée par un arbre). */
	bool IsCut(const UInstancedStaticMeshComponent* Component, int32 Index) const;

	/**
	 * Serveur : un coup sur une instance. Damage = efficacité de l'outil (1 = hache). Instigator : le pion.
	 * Renvoie l'arbre remplaçant si l'instance est un arbre (le coup lui est alors appliqué), sinon nullptr.
	 */
	ASelvaTree* ServerHit(UInstancedStaticMeshComponent* Component, int32 Index, float ChopDamage, float ToolFactor, APawn* Instigator);

	/** Coups déjà portés sur une plante qui en demande plusieurs (tests). */
	int32 GetHitCount(const UInstancedStaticMeshComponent* Component, int32 Index) const;

	/** Coups qu'il faut pour couper une plante de cette sorte (0 : arbre, voir ASelvaTree). */
	static int32 GetHitsToCut(ESelvaFoliageKind Kind);

	/** Liste répliquée des coupes (tests). */
	int32 GetCutCount() const;

	/** Serveur : un arbre remplaçant est tombé (ASelvaTree::FinishFall) : bâtons, lianes, coupe définitive. */
	void OnProxyTreeFelled(ASelvaTree* Tree);

	/** Serveur, sauvegarde : coupes définitives (sans les arbres remplaçants encore debout). */
	void GetPermanentCuts(TArray<FSelvaCutFoliage>& Out) const;

	/** Serveur, chargement : remplace la liste des coupes. */
	void RestoreCuts(const TArray<FSelvaCutFoliage>& Saved);

	/** Applique la liste répliquée (client) ou serveur : instances cachées. */
	void ApplyCuts(const TArray<FSelvaCutFoliage>& Cuts);

	/** Nombre de composants coupables indexés (tests). */
	int32 GetIndexedCount() const { return Indexed.Num(); }

	/** Composants indexés (tests). */
	void GetIndexed(TArray<UInstancedStaticMeshComponent*>& Out) const;

	/** Construit (ou reconstruit) l'index des composants coupables de la carte. */
	void BuildIndex();

private:
	ASelvaFoliageCutState* GetState(bool bCreate);
	void HideInstance(UInstancedStaticMeshComponent* Component, int32 Index);
	void ShowInstance(const FSelvaCutFoliage& Cut);
	void SpawnDrops(ESelvaFoliageKind Kind, const UStaticMesh* Mesh, const FVector& Where, float Yaw);
	void MarkCut(const FSelvaCutFoliage& Cut);
	void IndexLevel(ULevel* Level);
	void OnLevelAdded(ULevel* Level, UWorld* World);
	void OnLevelRemoved(ULevel* Level, UWorld* World);
	bool MakeCut(const UInstancedStaticMeshComponent* Component, int32 Index, FSelvaCutFoliage& Out) const;
	static float GetMeshTop(const UStaticMesh* Mesh);

	FDelegateHandle LevelAddedHandle;
	FDelegateHandle LevelRemovedHandle;

	struct FIndexed
	{
		TWeakObjectPtr<UInstancedStaticMeshComponent> Component;
		ESelvaFoliageKind Kind = ESelvaFoliageKind::None;
	};
	TArray<FIndexed> Indexed;
	TMap<TPair<FName, FName>, int32> ByKey;

	/** Instances déjà cachées ici, avec leur place d'origine (pour les rendre au chargement). */
	TMap<FSelvaCutFoliage, FTransform> Hidden;

	/** Serveur : coups reçus par instance (plantes qui en demandent plusieurs). */
	TMap<FSelvaCutFoliage, int32> Hits;

	/** Serveur : arbres remplaçants encore debout, et l'instance qu'ils remplacent. */
	TMap<TWeakObjectPtr<ASelvaTree>, FSelvaCutFoliage> Proxies;

	TWeakObjectPtr<ASelvaFoliageCutState> State;
	bool bIndexed = false;
};

