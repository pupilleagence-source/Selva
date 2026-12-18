// Selva - niveau de test « bac à sable » : sol plat, bonne lumière, tout le contenu du jeu à portée.
//
// Aucun fichier de carte : la carte vide du moteur (/Engine/Maps/Entry) est ouverte avec ce GameMode
// (option d'URL ?game=), et tout est posé par le code au lancement, à partir des catalogues :
//   - devant le départ (+X) : un exemplaire de chaque objet du catalogue (SelvaItems), en rangées
//     étiquetées par catégorie, puis des bûches, des arbres à abattre et des mannequins d'entraînement ;
//   - derrière (-X) : chaque plan de construction (SelvaBuild) terminé, plus quelques plans à remplir ;
//   - à droite (+Y) : un enclos par espèce de faune (ASelvaAnimal) ;
//   - à gauche (-Y) : un enclos fermé par type de mutant (USelvaEnemyArchetype::GetBuiltIn) ;
//   - les compagnons IA arrivent comme dans une partie normale.
// Le décor fixe (sol, lumières, murs des enclos, panneaux) n'est pas répliqué : chaque machine le
// construit elle-même avec la même disposition (ASelvaBacGameState sur un invité). Le contenu
// (objets, plans, animaux, mutants) est créé par l'hôte et répliqué comme d'habitude.
//
// Lancement : Tools/BacASable/Lancer-BacASable.bat, ou console « Bac ouvrir » depuis une partie.
// Commandes : « Bac aide » (voir SelvaBacCommands.cpp). Spec : specs/bac-a-sable.md.

#pragma once

#include "CoreMinimal.h"
#include "SelvaGameMode.h"
#include "SelvaGameState.h"
#include "SelvaAnimal.h"
#include "SelvaBacGameMode.generated.h"

class UStaticMeshComponent;
class UTextRenderComponent;
class USelvaStructureRecipe;
class USkyAtmosphereComponent;

/** Disposition du bac à sable, calculée pareil sur chaque machine. */
namespace SelvaBac
{
	/** Carte ouverte et URL complète (solo) du bac à sable. */
	SELVA_API extern const TCHAR* MapPath;
	SELVA_API FString MakeTravelURL(bool bListen);

	struct FItemSlot { FName ItemId; int32 Count = 1; FVector Location; };
	struct FSite { USelvaStructureRecipe* Recipe = nullptr; FVector Location; float Yaw = 0.f; int32 Deposit = -1; };
	struct FPen { FVector Center; FVector Size; bool bMutant = false; ESelvaAnimalSpecies Species = ESelvaAnimalSpecies::Capybara; FName MutantId; int32 Count = 1; };
	struct FSign { FVector Location; float Yaw = 0.f; FString Text; float Size = 40.f; FColor Color = FColor::White; };
	struct FWall { FVector Center; FVector Size; FLinearColor Color; };

	struct FLayout
	{
		TArray<FItemSlot> Items;
		TArray<FVector> Logs;
		TArray<FVector> Trees;
		TArray<FVector> Dummies;
		TArray<FSite> Sites;
		TArray<FPen> Pens;
		TArray<FSign> Signs;
		TArray<FWall> Walls;
		/** Zones nommées (« Bac zone objets ») : point au sol. */
		TArray<TPair<FString, FVector>> Zones;
	};

	/** Calcule la disposition à partir des catalogues (objets, plans, espèces, mutants). */
	SELVA_API void BuildLayout(FLayout& Out);

	/** Types de mutants connus (ceux qui existent dans ce build : GetBuiltIn non nul). */
	SELVA_API void GetMutantIds(TArray<FName>& Out);

	/** Décor fixe local (sol, lumières, enclos, panneaux) : une seule fois par monde. */
	SELVA_API void EnsureEnvironment(UWorld* World);

	/** Vrai si ce monde est le bac à sable (décor présent). */
	SELVA_API bool IsBacWorld(const UWorld* World);

	/** Demi-taille du sol (cm). */
	constexpr float HalfExtent = 15000.f;
}

/** Décor fixe du bac à sable : sol, ciel, murs des enclos, panneaux. Un par machine, non répliqué. */
UCLASS(NotPlaceable)
class SELVA_API ASelvaBacEnvironment : public AActor
{
	GENERATED_BODY()

public:
	ASelvaBacEnvironment();

	void Build(const SelvaBac::FLayout& Layout);

private:
	UStaticMeshComponent* AddBox(const FVector& Center, const FVector& Size, UMaterialInterface* Material, const FLinearColor& Color);
	void AddSign(const SelvaBac::FSign& Sign);

	UPROPERTY(VisibleAnywhere, Category = "Selva|Bac")
	TObjectPtr<UStaticMeshComponent> Floor;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Bac")
	TObjectPtr<USkyAtmosphereComponent> Atmosphere;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UPrimitiveComponent>> Pieces;
};

/** GameState du bac à sable : construit le décor local sur un invité avant que le cycle jour-nuit cherche ses lumières. */
UCLASS()
class SELVA_API ASelvaBacGameState : public ASelvaGameState
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
};

UCLASS()
class SELVA_API ASelvaBacGameMode : public ASelvaGameMode
{
	GENERATED_BODY()

public:
	ASelvaBacGameMode();

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Pose (ou repose) tout le contenu : objets, bûches, arbres, plans, animaux, mutants. */
	void Populate();
	/** Retire le contenu posé par Populate (et ce qui en est tombé : bûches, flèches restent). */
	void ClearContent();

	/** Mode dieu : aucun dégât, besoins toujours pleins (tous les joueurs et compagnons). */
	bool bGodMode = true;
	void SetGodMode(bool bEnable);

	/** Vérifie que tout est en place (objets, plans, enclos, navigation). Résultats « [Bac] » au journal. */
	int32 RunSelfTest();

	/** Point au sol d'une zone nommée (faux si inconnue). */
	bool FindZone(const FString& Name, FVector& OutLocation) const;
	const SelvaBac::FLayout& GetLayout() const { return Layout; }

private:
	/** Navigation construite au lancement (carte vide : pas de navmesh enregistrée). */
	void SetupNavigation();

	SelvaBac::FLayout Layout;
	float GodAccumulator = 0.f;
};
