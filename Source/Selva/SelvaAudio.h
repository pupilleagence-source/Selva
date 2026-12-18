// Selva - son : registre data-driven (clé -> sons), lecture locale ou pour tous les joueurs,
// ambiances, pas, musique d'intensité et réglages de volume.
//
// Registre : DataTable /Game/Audio/DT_SelvaSons (lignes FSelvaSoundRow), remplie par
// Tools/Sons/import_sons.py (commandlet pythonscript, sans éditeur) depuis Tools/Sons/manifest.json.
// Chaque son (SoundWave) porte déjà sa classe (SC_SFX, SC_Ambiance, SC_Musique, SC_Voix, SC_UI,
// toutes filles de SC_Master), son atténuation (ATT_*) et sa limite de voix (SCON_*).
//
// Lecture :
//   SelvaSound::PlayAt / Play2D / Attach : local, sur cette machine seulement.
//   SelvaSound::PlayAtAll : appelé par le SERVEUR ; tous les joueurs l'entendent (multicast non fiable
//   porté par le GameState). PredictedBy = pion dont le joueur l'a déjà joué en local (pas de double lecture).
// Les ambiances, les pas et la musique sont calculés sur chaque client (rien ne passe par le réseau).
//
// Voix clonées des joueurs (plus tard) : ISelvaVoiceProvider, enregistré auprès du sous-système ;
// les mutants lui demandent une réplique avant de retomber sur les sons du registre.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Engine/DeveloperSettings.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/Interface.h"
#include "SelvaAudio.generated.h"

class UAudioComponent;
class UPhysicalMaterial;
class USoundBase;
class USoundClass;
class USoundMix;
class UReverbEffect;
class ACharacter;
class UStaticMeshComponent;
enum class ESelvaAnimalSpecies : uint8;

/** Une clé du registre : plusieurs variantes tirées au hasard, volume et hauteur. */
USTRUCT(BlueprintType)
struct SELVA_API FSelvaSoundRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Son")
	TArray<TSoftObjectPtr<USoundBase>> Sounds;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Son")
	float Volume = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Son")
	float PitchMin = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Son")
	float PitchMax = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Son")
	bool bLoop = false;

	/** SFX, Ambiance, Musique, Voix ou UI (information : la classe est portée par le son). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Son")
	FString Category;

	/** Son de synthèse en attendant un vrai enregistrement. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Son")
	bool bProvisoire = false;
};

/** Boucle placée dans un niveau sans l'éditeur (DefaultGame.ini) : cascade, rivière... */
USTRUCT()
struct SELVA_API FSelvaMapEmitter
{
	GENERATED_BODY()

	/** Nom court du niveau (L_Ile). */
	UPROPERTY(EditAnywhere, Category = "Son") FString Map;
	UPROPERTY(EditAnywhere, Category = "Son") FName Key;
	/** Position dans le monde (cm). */
	UPROPERTY(EditAnywhere, Category = "Son") FVector Location = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, Category = "Son") float Volume = 1.f;
};

UENUM(BlueprintType)
enum class ESelvaSoundCategory : uint8
{
	Master, SFX, Ambiance, Musique, Voix, UI, Count UMETA(Hidden)
};

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Selva - Son"))
class SELVA_API USelvaAudioSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override { return TEXT("Game"); }
	static const USelvaAudioSettings* Get() { return GetDefault<USelvaAudioSettings>(); }

	UPROPERTY(Config, EditAnywhere, Category = "Registre")
	TSoftObjectPtr<UDataTable> Registry = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/Audio/DT_SelvaSons.DT_SelvaSons")));

	UPROPERTY(Config, EditAnywhere, Category = "Volumes")
	TSoftObjectPtr<USoundMix> VolumeMix = TSoftObjectPtr<USoundMix>(FSoftObjectPath(TEXT("/Game/Audio/Classes/SM_SelvaVolumes.SM_SelvaVolumes")));

	/** Dossier des classes : SC_Master, SC_SFX, SC_Ambiance, SC_Musique, SC_Voix, SC_UI. */
	UPROPERTY(Config, EditAnywhere, Category = "Volumes")
	FString ClassFolder = TEXT("/Game/Audio/Classes");

	UPROPERTY(Config, EditAnywhere, Category = "Niveaux")
	TArray<FSelvaMapEmitter> MapEmitters;

	/** Réverbération activée sous terre (grottes). */
	UPROPERTY(Config, EditAnywhere, Category = "Volumes")
	TSoftObjectPtr<UReverbEffect> CaveReverb = TSoftObjectPtr<UReverbEffect>(FSoftObjectPath(TEXT("/Game/Audio/RE_Grotte.RE_Grotte")));

	/** Distance (cm) jusqu'à laquelle les pas des personnages sont calculés. */
	UPROPERTY(Config, EditAnywhere, Category = "Pas")
	float FootstepRadius = 3500.f;
};

/** Fournisseur de répliques (voix clonées des joueurs, plus tard). Rien ne l'implémente encore. */
UINTERFACE(MinimalAPI, Blueprintable)
class USelvaVoiceProvider : public UInterface
{
	GENERATED_BODY()
};

class SELVA_API ISelvaVoiceProvider
{
	GENERATED_BODY()

public:
	/** Une réplique dans la voix d'un survivant (Context : « appel », « nom », « rire »...), ou nullptr. */
	virtual USoundBase* GetVoiceLine(FName Context, int32 SurvivorIndex) = 0;
};

/** Boucle 3D placée à la main (cascade, rivière, feu de décor) : clé du registre jouée en boucle. */
UCLASS()
class SELVA_API ASelvaSoundEmitter : public AActor
{
	GENERATED_BODY()

public:
	ASelvaSoundEmitter();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Selva|Son")
	FName Key = TEXT("Amb.Riviere");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Selva|Son")
	float Volume = 1.f;

	UAudioComponent* GetAudio() const { return Audio; }

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Son")
	TObjectPtr<UAudioComponent> Audio;
};

/** Variantes chargées d'une clé. */
struct FSelvaResolvedSound
{
	TArray<TObjectPtr<USoundBase>> Sounds;
	float Volume = 1.f;
	float PitchMin = 1.f;
	float PitchMax = 1.f;
	bool bLoop = false;
	bool bProvisoire = false;
	FString Category;
	int32 LastIndex = INDEX_NONE;
	int32 PrevIndex = INDEX_NONE;
};

/** Une couche d'ambiance ou de musique en boucle, avec fondu. */
struct FSelvaAudioLayer
{
	FName Key;
	TWeakObjectPtr<UAudioComponent> Comp;
	float Current = 0.f;
	float Target = 0.f;
	float FadeSpeed = 0.5f; // part du volume par seconde
};

UCLASS()
class SELVA_API USelvaAudioSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static USelvaAudioSubsystem* Get(const UObject* WorldContext);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

	/** Variantes chargées d'une clé (nullptr si inconnue). */
	const FSelvaResolvedSound* Find(FName Key) const;
	/** Un son tiré parmi les variantes (jamais deux fois le même de suite), et sa hauteur. */
	USoundBase* Pick(FName Key, float& OutVolume, float& OutPitch);
	int32 GetKeyCount() const { return Registry.Num(); }
	void GetKeys(TArray<FName>& Out) const { Registry.GetKeys(Out); }
	/** Vrai si cette machine peut jouer du son (pas serveur dédié, pas -nosound). */
	bool CanPlay() const;

	/** Compte des lectures demandées par clé (tests : les points d'accroche se déclenchent). */
	void NoteRequest(FName Key);
	int32 GetRequestCount(FName Key) const { return RequestCounts.FindRef(Key); }
	void ResetRequestCounts() { RequestCounts.Reset(); }

	// --- météo (pas encore de système de météo : piloté par commande ou par un futur système)
	void SetRainIntensity(float Value) { RainIntensity = FMath::Clamp(Value, 0.f, 1.f); }
	float GetRainIntensity() const { return RainIntensity; }

	// --- volumes (0..1), gardés dans GameUserSettings.ini [SelvaAudio]
	void SetCategoryVolume(ESelvaSoundCategory Category, float Value, bool bSave = true);
	float GetCategoryVolume(ESelvaSoundCategory Category) const { return Volumes[static_cast<int32>(Category)]; }
	static const TCHAR* GetCategoryName(ESelvaSoundCategory Category);

	// --- musique
	/** Stinger musical (Mus.Decouverte, Mus.Danger, Mus.Mort, Mus.Construit), avec délai minimal par clé. */
	void PlayStinger(FName Key, float Cooldown = 20.f);
	float GetMusicIntensity() const { return MusicIntensity; }
	/** Force l'intensité (tests) ; < 0 rend la main au calcul automatique. */
	void SetMusicIntensityOverride(float Value) { IntensityOverride = Value; }

	// --- voix clonées (point d'accroche)
	void RegisterVoiceProvider(UObject* Provider);
	USoundBase* GetVoiceLine(FName Context, int32 SurvivorIndex) const;

	/** Couche (ambiance/musique) par clé, pour les tests. */
	float GetLayerVolume(FName Key) const;

	/** « Selva son ... » : commandes de réglage et de test. */
	bool HandleCommand(const TArray<FString>& Parts, APlayerController* PC);

	/** Volume des pas d'un personnage (test). */
	FName DebugSurfaceKey(const ACharacter* Character) const;

private:
	void LoadRegistry();
	void ApplyVolumes();
	void SpawnMapEmitters();
	void UpdateAmbience(float DeltaTime);
	void UpdateLayers(float DeltaTime);
	void UpdateFootsteps(float DeltaTime, const FVector& Listener);
	void UpdateVegetation(float DeltaTime, const FVector& Listener);
	void RebuildVegetation();
	FName VegetationKeyAt(const FVector& Point, float Radius) const;
	void UpdateCreatureVoices(float DeltaTime, const FVector& Listener);
	void UpdateMusic(float DeltaTime, const FVector& Listener);
	void UpdateOneShots(float DeltaTime, const FVector& Listener, bool bCave, float Night);
	FSelvaAudioLayer& Layer(FName Key);
	bool GetListener(FVector& OutLocation) const;
	FName SurfaceKeyFromHit(const struct FHitResult& Hit) const;
	void RunSoundTest(APlayerController* PC);
	void SoundTestStep(TWeakObjectPtr<APlayerController> PC, int32 Step);
	void TestCheck(bool bOk, const FString& What);

	int32 TestOk = 0;
	int32 TestFail = 0;
	bool bTestWalking = false;
	float TestWalkUntil = 0.f;
	bool bTestNoTree = false;

	TMap<FName, FSelvaResolvedSound> Registry;
	TMap<FName, int32> RequestCounts;
	TArray<FSelvaAudioLayer> Layers;

	struct FStepState
	{
		float Distance = 0.f;
		bool bWasFalling = false;
		float FallSpeed = 0.f;
	};
	TMap<TWeakObjectPtr<ACharacter>, FStepState> Steps;

	// Passage dans la végétation : plantes (modèles nommés fougère, buisson, herbe, palme, branche...) relevées
	// toutes les 10 s ; on teste les instances proches du bassin de chaque personnage.
	struct FVegComponent
	{
		TWeakObjectPtr<UStaticMeshComponent> Comp;
		FName Key;
	};
	TArray<FVegComponent> VegComponents;
	float VegRebuildTimer = 0.f;
	float VegCheckTimer = 0.f;
	struct FVegState
	{
		float Cooldown = 0.f;
		bool bInside = false;
	};
	TMap<TWeakObjectPtr<ACharacter>, FVegState> VegStates;

	struct FVoiceState
	{
		float NextTime = 0.f;
		FName LastState;
		float LastHealth = -1.f;
		bool bWasDead = false;
	};
	TMap<TWeakObjectPtr<AActor>, FVoiceState> Voices;

	TArray<TWeakObjectPtr<UObject>> VoiceProviders;
	TMap<FName, double> LastStingerTime;

	float Volumes[static_cast<int32>(ESelvaSoundCategory::Count)] = { 1.f, 1.f, 1.f, 0.8f, 1.f, 1.f };
	float RainIntensity = 0.f;
	float AmbienceTimer = 0.f;
	float NextOneShot = 3.f;
	float MusicIntensity = 0.f;
	float IntensityOverride = -1.f;
	float CombatHoldUntil = 0.f;
	float LastLocalHealth = -1.f;
	bool bLocalWasDead = false;
	int32 LastDiscovered = -1;
	double BeginPlayTime = 0.0;
	bool bInCave = false;
	bool bUnderShelter = false;
	bool bCaveReverbOn = false;
	/** 1 hors combat, jusqu'à 0,6 en combat : appliqué aux lits d'ambiance. */
	float CombatDuck = 1.f;
	bool bRegistryLoaded = false;
};

/** Outils pour les scripts d'import (Python, commandlet) : l'enum des surfaces n'est pas réglable depuis Python. */
UCLASS()
class SELVA_API USelvaAudioLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Règle la surface (SurfaceType1..62) d'une matière physique ; renvoie false si l'indice est hors plage. */
	UFUNCTION(BlueprintCallable, Category = "Selva|Son")
	static bool SetPhysicalMaterialSurface(UPhysicalMaterial* Material, int32 SurfaceIndex);
};

namespace SelvaSound
{
	/** Joue une clé à un endroit (local). Renvoie le composant (boucles) ou nullptr. */
	SELVA_API UAudioComponent* PlayAt(const UObject* WorldContext, FName Key, const FVector& Location, float VolumeMul = 1.f, float PitchMul = 1.f);
	/** Joue une clé sans position (interface, musique), local. */
	SELVA_API UAudioComponent* Play2D(const UObject* WorldContext, FName Key, float VolumeMul = 1.f);
	/** Attache une clé à un composant (boucle qui suit : feu, lance-flammes), local. */
	SELVA_API UAudioComponent* Attach(USceneComponent* To, FName Key, float VolumeMul = 1.f, bool bAutoDestroy = true);
	/** Serveur : tous les joueurs entendent la clé ; PredictedBy l'a déjà jouée en local. Ailleurs : lecture locale. */
	SELVA_API void PlayAtAll(const UObject* WorldContext, FName Key, const FVector& Location, const APawn* PredictedBy = nullptr, float VolumeMul = 1.f);
	/** Vrai si ce pion est joué sur cette machine (le son est alors déjà parti en local). */
	SELVA_API bool IsLocal(const APawn* Pawn);
	/** Clé d'impact selon ce qui est touché : chair (créatures), bois (arbres, constructions), pierre. */
	SELVA_API FName ImpactKeyFor(const AActor* Target, const UPrimitiveComponent* Component, FName Default = TEXT("Impact.Bois"));
	/** « Animal.<Espece>.<Kind> » (Idle, Alerte, Attaque, Douleur, Mort). */
	SELVA_API FName AnimalKey(ESelvaAnimalSpecies Species, const TCHAR* Kind);
}
