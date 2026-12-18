// Selva - voix des joueurs (lot 6).
//
// USelvaVoiceActivityComponent (sur chaque joueur) :
//   - Chez le joueur : niveau du micro (Audio::FAudioCapture, micro par défaut) mesuré en continu,
//     envoyé à l'hôte 5 fois par seconde. Sans micro (ou en test), un niveau injecté par la console
//     (Selva.Voice.DebugLevel 0..1) le remplace.
//   - Chez l'hôte : un niveau au-dessus du seuil devient un bruit « Voix » entendu par les mutants
//     (plus fort = plus loin) et, si un mutant l'entend, la mémoire de la forêt compte la tactique Voix.
//     Réglage du joueur « le micro fait du bruit en jeu » (Selva.Voice.MicNoise 0|1).
//   - Voix volées : si le joueur est d'accord, de courts extraits (1 à 4 s) de sa voix sont découpés
//     chez lui quand il parle, compressés (8 kHz, loi µ) et envoyés à l'hôte. Les autres joueurs ne les
//     reçoivent qu'au moment d'une imitation (Client_PlayStolenVoice), jouée un peu déformée et
//     spatialisée depuis un point du monde.
//   - Accord : demandé une fois (tous les amis ont dit oui : accord par défaut), réglable à tout moment
//     (Selva.Voice.Consent 0|1), et « effacer ma voix » (Selva.Voice.Erase) efface ses extraits chez l'hôte.
//
// USelvaStolenVoiceSubsystem (hôte) : garde les extraits par joueur et rejoue, au plus une fois toutes
// les 20 à 30 min (Selva.Voice.Cooldown pour les tests), jamais en plein combat, la voix d'un joueur
// proche d'un joueur isolé, depuis un mutant caché (un Souffleur de préférence) ou depuis le noir.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "GameFramework/SaveGame.h"
#include "SelvaVoice.generated.h"

class APawn;
class ASelvaEnemyCharacter;
namespace Audio { class FAudioCapture; }

/** Réglages locaux du joueur (emplacement « SelvaVoiceSettings »). */
UCLASS()
class SELVA_API USelvaVoiceSettings : public USaveGame
{
	GENERATED_BODY()

public:
	/** La question de l'accord a déjà été posée. */
	UPROPERTY() bool bConsentAsked = false;
	/** D'accord pour que les mutants volent sa voix. */
	UPROPERTY() bool bConsent = true;
	/** Le volume du micro fait du bruit en jeu (Couronné, Souffleur). */
	UPROPERTY() bool bMicNoise = true;

	static USelvaVoiceSettings* LoadOrCreate();
	void SaveNow();
};

UCLASS(ClassGroup = (Selva), meta = (BlueprintSpawnableComponent))
class SELVA_API USelvaVoiceActivityComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USelvaVoiceActivityComponent();
	virtual ~USelvaVoiceActivityComponent() override;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Hôte : dernier niveau reçu (0..1) et heure de réception. */
	float GetHostLevel() const { return HostLevel; }
	bool HostAllowsStealing() const { return bHostConsent; }

	/** Joueur local : accord et réglages (enregistrés, envoyés à l'hôte). */
	void SetConsent(bool bInConsent);
	void SetMicNoise(bool bInMicNoise);
	void EraseMyVoice();
	bool IsConsenting() const { return bLocalConsent; }
	/** Joueur local : la question de l'accord n'a jamais eu de réponse (écran de premier lancement). */
	bool NeedsConsentPrompt() const { return bConsentPending; }
	/** Test : repose la question comme au premier lancement. */
	void ResetConsentForTest();

	/** Test : envoie à l'hôte un extrait synthétique (comme s'il venait du micro). */
	void SendTestClip(float Seconds);

	/** Joueur local : imitations reçues (tests). */
	int32 GetPlayedCount() const { return PlayedCount; }

	/** Seuil de voix (niveau 0..1) au-dessus duquel on « parle ». */
	static constexpr float SpeakThreshold = 0.12f;
	/** Fréquence des extraits envoyés à l'hôte. */
	static constexpr int32 ClipSampleRate = 8000;

	/** Envoie un extrait (loi µ, 8 kHz) à ce joueur, joué déformé et spatialisé. */
	UFUNCTION(Client, Reliable)
	void Client_PlayStolenVoice(const TArray<uint8>& MuLaw, FVector_NetQuantize Where, AActor* Follow);

	/** Niveau mesuré (0..255), envoyé 5 fois par seconde. */
	UFUNCTION(Server, Unreliable)
	void Server_ReportVoiceLevel(uint8 Level, bool bMicNoise);

	UFUNCTION(Server, Reliable)
	void Server_SetConsent(bool bInConsent);

	UFUNCTION(Server, Reliable)
	void Server_EraseVoice();

	/** Un morceau d'extrait (8 Ko au plus) ; l'hôte rassemble les morceaux. */
	UFUNCTION(Server, Reliable)
	void Server_SendClipChunk(int32 ClipId, int32 ChunkIndex, int32 ChunkCount, const TArray<uint8>& Data);

	/** Encodage loi µ (16 bits -> 8 bits) et retour. */
	static uint8 EncodeMuLaw(int16 Sample);
	static int16 DecodeMuLaw(uint8 Value);

private:
	void StartCapture();
	void StopCapture();
	void TickLocal(float DeltaTime);
	void HostHandleLevel(float Level, bool bMicNoise);
	void SendClip(const TArray<int16>& Samples);
	bool IsLocallyOwned() const;

	// Capture (fil audio -> fil de jeu).
	Audio::FAudioCapture* Capture = nullptr; // détruit dans StopCapture (type incomplet ici)
	FCriticalSection CaptureLock;
	TArray<int16> CaptureRing;     // 8 kHz, mono : les dernières secondes
	float CaptureLevel = 0.f;      // RMS du dernier bloc
	int32 CaptureRate = 48000;
	float ResampleAccum = 0.f;
	bool bCaptureOpen = false;

	// Joueur local.
	float SendTimer = 0.f;
	float SpeakTime = 0.f;
	float SilenceTime = 0.f;
	bool bSpeaking = false;
	int32 SpeakStartIndex = 0;      // position dans CaptureRing au début de la phrase
	int32 NextClipId = 1;
	int32 PlayedCount = 0;
	bool bLocalConsent = true;
	bool bConsentPending = false;
	bool bLocalMicNoise = true;

	// Hôte.
	float HostLevel = 0.f;
	double LastNoiseTime = -100.0;
	bool bHostConsent = true;
	TMap<int32, TArray<TArray<uint8>>> PendingClips;
};

/** Un extrait de voix gardé par l'hôte. */
struct FSelvaVoiceClip
{
	TArray<uint8> MuLaw;
	double ReceivedTime = 0.0;
	float Seconds = 0.f;
};

UCLASS()
class SELVA_API USelvaStolenVoiceSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static USelvaStolenVoiceSubsystem* Get(const UObject* WorldContext);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;

	/** Hôte : nouvel extrait d'un joueur (seulement s'il est d'accord). */
	void AddClip(APawn* Speaker, TArray<uint8>&& MuLaw);
	/** Hôte : efface toutes les voix de ce joueur. */
	void EraseVoice(APawn* Speaker);
	int32 GetClipCount(const APawn* Speaker) const;
	int32 GetImitationCount() const { return ImitationCount; }
	float GetCooldownLeft() const { return CooldownLeft; }

	/** Essaie une imitation maintenant (hors délai). Vrai si une voix a été jouée. */
	bool TryImitation(const TCHAR* Why);

	/** Délai entre deux imitations : 20 à 30 min, sauf réglage de test (> 0, en secondes). */
	static float CooldownOverride;
	static constexpr int32 MaxClipsPerPlayer = 6;

private:
	static FString KeyOf(const APawn* Speaker);
	void ResetCooldown();
	bool IsCombatNow() const;

	TMap<FString, TArray<FSelvaVoiceClip>> Clips;
	float CooldownLeft = 1500.f;
	int32 ImitationCount = 0;
};
