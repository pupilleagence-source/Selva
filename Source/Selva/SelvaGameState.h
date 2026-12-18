// Selva - GameState : état de la partie répliqué vers tous les clients.
//
// Porte aussi l'horloge du cycle jour-nuit. Le serveur ne réplique qu'une « ancre »
// (heure de jeu à un instant serveur donné, durée du cycle, pause) ; chaque machine
// en déduit l'heure courante toute seule à partir du temps serveur synchronisé.
// Rien ne transite donc à chaque image, et tous les joueurs voient la même heure.
// Les événements (changement de phase, nouveau jour) sont émis localement sur chaque
// machine : l'IA (serveur) comme l'affichage (clients) peuvent s'y abonner.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameStateBase.h"
#include "SelvaMapTypes.h"
#include "SelvaGameState.generated.h"

/** Grandes phases de la journée. */
UENUM(BlueprintType)
enum class ESelvaDayPhase : uint8
{
	Night UMETA(DisplayName = "Nuit"),
	Dawn  UMETA(DisplayName = "Aube"),
	Day   UMETA(DisplayName = "Jour"),
	Dusk  UMETA(DisplayName = "Crépuscule"),
};

/** Ancre répliquée de l'horloge : tout le reste se calcule localement. */
USTRUCT()
struct FSelvaClockAnchor
{
	GENERATED_BODY()

	/** Temps serveur (GetServerWorldTimeSeconds) au moment où l'ancre a été posée. */
	UPROPERTY()
	double ServerTime = 0.0;

	/** Heures de jeu écoulées depuis le jour 1 à 0 h, à cet instant (8.5 = jour 1, 8 h 30). */
	UPROPERTY()
	double GameHours = 8.0;

	/** Durée réelle d'un cycle de 24 h de jeu, en secondes. */
	UPROPERTY()
	float CycleSeconds = 2400.f;

	UPROPERTY()
	bool bPaused = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSelvaDayPhaseChangedSignature, ESelvaDayPhase, NewPhase);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSelvaNewDaySignature, int32, Day);
DECLARE_MULTICAST_DELEGATE_OneParam(FSelvaDayPhaseChangedNative, ESelvaDayPhase);
DECLARE_MULTICAST_DELEGATE_OneParam(FSelvaNewDayNative, int32);

UCLASS()
class SELVA_API ASelvaGameState : public AGameStateBase
{
	GENERATED_BODY()

public:
	ASelvaGameState();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Raccourci : le GameState Selva du monde de cet objet (nul hors partie). */
	static ASelvaGameState* Get(const UObject* WorldContextObject);

	/** Son pour tous (SelvaSound::PlayAtAll) : clé du registre jouée chez chaque joueur, sauf chez
	 *  celui qui contrôle PredictedBy (il l'a déjà joué en local). Non fiable : un son perdu n'est pas renvoyé. */
	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_SelvaSound(FName Key, FVector_NetQuantize Location, APawn* PredictedBy, float VolumeMul);

	/** Jour de survie en cours (écrit par le serveur uniquement). Change à l'aube : survivre à une nuit fait passer au jour suivant. */
	UPROPERTY(ReplicatedUsing = OnRep_CurrentDay, BlueprintReadOnly, Category = "Selva|Partie")
	int32 CurrentDay = 1;

	/** Durée d'un cycle jour-nuit complet (s). La viande crue pourrit au bout d'un cycle. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Selva|Partie", meta = (ClampMin = "60"))
	float DayNightCycleSeconds = 2400.f;

	/** Serveur uniquement : passe au jour suivant (avance l'horloge jusqu'au prochain réveil, comme une nuit de sommeil). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Partie")
	void AdvanceDay();

	// --- Réglages du cycle (heures de jeu, 0 à 24) ---------------------------------------

	/** Heure à laquelle commence une nouvelle partie. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Selva|Jour et nuit", meta = (ClampMin = "0", ClampMax = "24"))
	float StartHour = 8.f;

	/** Début de l'aube (le ciel s'éclaircit) ; le jour change à cette heure-là. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Selva|Jour et nuit", meta = (ClampMin = "0", ClampMax = "24"))
	float DawnHour = 5.f;

	/** Lever du soleil (le soleil passe l'horizon). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Selva|Jour et nuit", meta = (ClampMin = "0", ClampMax = "24"))
	float SunriseHour = 6.f;

	/** Plein jour (fin de l'aube). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Selva|Jour et nuit", meta = (ClampMin = "0", ClampMax = "24"))
	float DayHour = 7.f;

	/** Début du crépuscule. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Selva|Jour et nuit", meta = (ClampMin = "0", ClampMax = "24"))
	float DuskHour = 19.f;

	/** Coucher du soleil. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Selva|Jour et nuit", meta = (ClampMin = "0", ClampMax = "24"))
	float SunsetHour = 20.f;

	/** Nuit noire. Avec les valeurs par défaut : 8 h de nuit sur 24, soit un tiers du cycle (13 min sur 40). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Selva|Jour et nuit", meta = (ClampMin = "0", ClampMax = "24"))
	float NightHour = 21.f;

	/** Heure de réveil après AdvanceDay / skipnight (sommeil). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Selva|Jour et nuit", meta = (ClampMin = "0", ClampMax = "24"))
	float WakeUpHour = 6.5f;

	/** Durée d'une lunaison en jours de jeu (pleine lune, puis nuits sans lune presque noires). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Selva|Jour et nuit", meta = (ClampMin = "2"))
	int32 MoonCycleDays = 8;

	/** Agressivité des Greffés en pleine nuit (1 = comme le jour). Voir GetNightAggressionMultiplier. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Selva|Jour et nuit", meta = (ClampMin = "1"))
	float NightAggression = 1.6f;

	/** Si aucun ASelvaDayNightCycle n'est posé dans la carte, en crée un au lancement (sur chaque machine, pas sur un serveur dédié). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Jour et nuit")
	bool bAutoSpawnDayNightCycle = true;

	// --- Lecture de l'horloge (toutes machines) -----------------------------------------

	/** Heures de jeu écoulées depuis le jour 1 à 0 h. Monotone, saute en avant au sommeil. Base conseillée des minuteries de jeu (pourriture...). */
	UFUNCTION(BlueprintPure, Category = "Selva|Jour et nuit")
	double GetTotalGameHours() const;

	/** Heure de la journée, 0 à 24 (21.5 = 21 h 30). */
	UFUNCTION(BlueprintPure, Category = "Selva|Jour et nuit")
	float GetTimeOfDay() const;

	/** Durée réelle actuelle d'un cycle complet (s), réglage en cours de partie compris. */
	UFUNCTION(BlueprintPure, Category = "Selva|Jour et nuit")
	float GetCycleSeconds() const { return Clock.CycleSeconds; }

	UFUNCTION(BlueprintPure, Category = "Selva|Jour et nuit")
	ESelvaDayPhase GetDayPhase() const { return CurrentPhase; }

	/** Vrai en pleine nuit (entre NightHour et DawnHour). */
	UFUNCTION(BlueprintPure, Category = "Selva|Jour et nuit")
	bool IsNight() const { return CurrentPhase == ESelvaDayPhase::Night; }

	/** 0 en plein jour, 1 en pleine nuit, transition douce à l'aube et au crépuscule. */
	UFUNCTION(BlueprintPure, Category = "Selva|Jour et nuit")
	float GetNightAlpha() const;

	/** Éclat de la lune selon la lunaison : 0 nouvelle lune, 1 pleine lune. */
	UFUNCTION(BlueprintPure, Category = "Selva|Jour et nuit")
	float GetMoonBrightness() const;

	/** 1 le jour, NightAggression en pleine nuit : à multiplier par l'IA (portée de vue, envie d'attaquer, taille des groupes...). */
	UFUNCTION(BlueprintPure, Category = "Selva|Jour et nuit")
	float GetNightAggressionMultiplier() const;

	/** Texte d'horloge, ex. « Jour 3 · 21:40 ». */
	FString GetClockText() const;

	// --- Pilotage (serveur) -------------------------------------------------------------

	/** Avance l'horloge jusqu'à la prochaine occurrence de cette heure (jamais en arrière). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Jour et nuit")
	void SkipToHour(float Hour);

	/** Change la durée réelle d'un cycle en cours de partie (10 s minimum, pour les tests). Met aussi à jour DayNightCycleSeconds. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Jour et nuit")
	void SetCycleSeconds(float Seconds);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Selva|Jour et nuit")
	void SetClockPaused(bool bPaused);

	UFUNCTION(BlueprintPure, Category = "Selva|Jour et nuit")
	bool IsClockPaused() const { return Clock.bPaused; }

	/** Chargement d'une partie : reprend l'horloge telle quelle (jour et phase recalculés, sans événement). */
	void RestoreClock(double TotalHours, float CycleSeconds, bool bPaused);

	/** Commandes de test « Selva time ... » (serveur). Vrai si la commande était pour l'horloge. */
	bool HandleDebugCommand(const TArray<FString>& Parts);
	/** Selva maptest : repère carte GPS <-> monde (L_Ile, L_Sandbox, défaut), sans écran. */
	void RunMapTest();


	// --- Carte GPS : lieux découverts et marqueurs, partagés par tout le groupe ------------

	/** Codes des lieux découverts (FSelvaMapData::Pois), écrits par le serveur. */
	UPROPERTY(Replicated, VisibleInstanceOnly, Category = "Selva|Carte")
	TArray<FName> DiscoveredPlaces;

	/** Marqueurs posés par les joueurs (clic droit sur la carte). */
	UPROPERTY(Replicated, VisibleInstanceOnly, Category = "Selva|Carte")
	TArray<FSelvaMapMarker> MapMarkers;

	bool IsPlaceDiscovered(FName Code) const { return DiscoveredPlaces.Contains(Code); }

	/** Serveur : découvre un lieu (proximité, ou information ramassée). Vrai s'il était inconnu. */
	bool DiscoverPlace(FName Code, const FString& By = FString());

	/** Serveur : pose un marqueur ; renvoie son identifiant (0 si refusé : limite par joueur). */
	int32 AddMapMarker(const FVector2D& MapPos, ESelvaMarkerIcon Icon, int8 OwnerIndex);

	/** Serveur : retire un marqueur. */
	bool RemoveMapMarker(int32 MarkerId);

	/** Chargement d'une partie : reprend la carte telle quelle. */
	void RestoreMap(const TArray<FName>& Places, const TArray<FSelvaMapMarker>& Markers);

	// --- Événements (émis sur chaque machine, serveur compris) --------------------------

	UPROPERTY(BlueprintAssignable, Category = "Selva|Jour et nuit")
	FSelvaDayPhaseChangedSignature OnDayPhaseChanged;

	/** Nouveau jour (à l'aube). Sur les clients, émis quand CurrentDay arrive par le réseau. */
	UPROPERTY(BlueprintAssignable, Category = "Selva|Jour et nuit")
	FSelvaNewDaySignature OnNewDay;

	FSelvaDayPhaseChangedNative OnDayPhaseChangedNative;
	FSelvaNewDayNative OnNewDayNative;

private:
	UPROPERTY(ReplicatedUsing = OnRep_Clock)
	FSelvaClockAnchor Clock;

	UFUNCTION()
	void OnRep_Clock();

	UFUNCTION()
	void OnRep_CurrentDay();

	/** Pose une nouvelle ancre (serveur) à partir de l'heure totale donnée. */
	void SetClockAnchor(double TotalHours, float CycleSeconds, bool bPaused);

	double GetClockNow() const;
	ESelvaDayPhase ComputePhase(float Hour) const;
	int32 ComputeDay(double TotalHours) const;
	void UpdateClockState(bool bBroadcast);
	void BroadcastNewDay();

	/** Serveur : découverte par proximité des pions (une fois par seconde). */
	void UpdateDiscovery();
	float DiscoveryAccumulator = 0.f;
	int32 NextMarkerId = 1;

	ESelvaDayPhase CurrentPhase = ESelvaDayPhase::Day;
	bool bPhaseInitialized = false;
	bool bClockSynced = false;
	int32 LastBroadcastDay = 0;
};
