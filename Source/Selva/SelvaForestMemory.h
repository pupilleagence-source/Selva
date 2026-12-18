// Selva - mémoire de la forêt (lot 5), hôte uniquement.
//
// La forêt tient six compteurs de tactiques. Un compteur monte quand un mutant VOIT les joueurs
// utiliser la tactique (témoin obligatoire), jamais dans une fumée épaisse. Chaque compteur débloque
// trois réponses successives (seuils 3, 7, 12). Les compteurs baissent très lentement quand la
// tactique n'est plus vue (1 point par tranche de 30 min de jeu), pour que changer de façon de jouer paie.
//
// Sauvegarde à part de la partie (emplacement « SelvaForestMemory ») : recharger une partie n'efface
// rien. Pour qu'un rechargement ne fasse gagner au plus qu'une réponse, la sauvegarde de partie
// garde GetLevelsSnapshot() et le chargement appelle OnGameLoaded(niveaux gardés).
//
// Réponses branchées à ce lot : Feu 1 (le groupe attend que le feu meure, à l'écart de la lueur).
// Les autres niveaux sont lisibles par GetResponseLevel() pour les lots suivants (bestiaire, surface).

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "GameFramework/SaveGame.h"
#include "Containers/Ticker.h"
#include "SelvaForestMemory.generated.h"

UENUM(BlueprintType)
enum class ESelvaForestTactic : uint8
{
	Fire,        // feu de camp : les joueurs s'abritent dans la lueur
	Traps,       // pièges
	Ranged,      // tir à distance
	HighGround,  // repli en hauteur
	Base,        // base fortifiée
	Voice,       // appels à la voix
	Count UMETA(Hidden)
};

UCLASS()
class SELVA_API USelvaForestMemorySave : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY() TArray<float> Counters;
	/** Ce qui a déjà été compté une fois pour toutes (un feu donné, par exemple). */
	UPROPERTY() TArray<FString> CountedKeys;
	/** Temps de jeu (s) depuis la dernière fois que chaque tactique a été vue. */
	UPROPERTY() TArray<float> SinceSeen;
};

UCLASS()
class SELVA_API USelvaForestMemory : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static USelvaForestMemory* Get(const UObject* WorldContext);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/**
	 * Un mutant (Witness) a vu les joueurs utiliser une tactique à cet endroit.
	 * Key : identité de l'usage, comptée une seule fois (ex. « feu X=..,Y=.. ») ; vide = compte toujours.
	 * Faux si rien n'a été appris (pas de témoin, fumée, déjà compté).
	 */
	bool RecordWitnessed(ESelvaForestTactic Tactic, const AActor* Witness, const FVector& Where, const FString& Key, float Amount = 1.f);

	/** Réponse débloquée pour cette tactique : 0 (aucune) à 3. */
	int32 GetResponseLevel(ESelvaForestTactic Tactic) const;
	float GetCounter(ESelvaForestTactic Tactic) const;

	/** Fumée épaisse (liane langue-de-feu) : rien n'y est appris. Durée 0 = jusqu'à retrait. */
	void AddSmokeZone(const FVector& Center, float Radius, float Duration);
	bool IsInSmoke(const FVector& Point) const;

	/** Sauvegarde de partie : niveaux à garder, puis à rendre au chargement (au plus +1 réponse). */
	TArray<int32> GetLevelsSnapshot() const;
	void OnGameLoaded(const TArray<int32>& SavedLevels);

	/** Test et réglage. */
	void Reset();
	void SetCounter(ESelvaForestTactic Tactic, float Value);
	void LogState() const;
	static const TCHAR* TacticName(ESelvaForestTactic T);
	static bool ParseTactic(const FString& Name, ESelvaForestTactic& Out);

	static constexpr float Thresholds[3] = { 3.f, 7.f, 12.f };
	/** Baisse : 1 point par tranche de DecayInterval secondes de jeu sans voir la tactique. */
	float DecayInterval = 1800.f;
	/** Attente avant la première baisse. */
	float DecayGrace = 1800.f;

private:
	static int32 LevelFor(float Counter);
	bool TickDecay(float DeltaTime);
	void Load();
	void Save() const;
	static const TCHAR* TacticNameFor(int32 Index) { return TacticName(ESelvaForestTactic(Index)); }

	UPROPERTY(Transient) TArray<float> Counters;
	UPROPERTY(Transient) TArray<float> SinceSeen;
	TSet<FString> CountedKeys;

	struct FSmoke
	{
		FVector Center;
		float Radius;
		double ExpireTime; // temps réel (FPlatformTime), 0 = sans fin
	};
	TArray<FSmoke> Smokes;
	FTSTicker::FDelegateHandle TickHandle;
	double LastSmokeLog = 0.0;

	static const TCHAR* SlotName;
};
