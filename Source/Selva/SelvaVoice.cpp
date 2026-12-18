// Selva - voix des joueurs (lot 6).

#include "SelvaVoice.h"

#include "AudioCaptureCore.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Modules/ModuleManager.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWaveProcedural.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaEnemyAIController.h"
#include "SelvaEnemyArchetype.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaEnemyDirector.h"
#include "SelvaForestMemory.h"

namespace
{
	/** Niveau injecté pour les tests (< 0 : micro réel). */
	float GDebugVoiceLevel = -1.f;
	FAutoConsoleVariableRef CVarDebugLevel(TEXT("Selva.Voice.DebugLevel"), GDebugVoiceLevel,
		TEXT("Niveau de voix injecté (0..1) à la place du micro ; -1 = micro réel"));

	const TCHAR* SettingsSlot = TEXT("SelvaVoiceSettings");
	constexpr int32 RingSeconds = 6;
	constexpr int32 ChunkBytes = 8 * 1024;
	constexpr float MinClipSeconds = 1.f;
	constexpr float MaxClipSeconds = 4.f;

	USelvaVoiceActivityComponent* LocalVoice(UWorld* World)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* PC = It->Get();
			if (PC && PC->IsLocalController() && PC->GetPawn())
			{
				return PC->GetPawn()->FindComponentByClass<USelvaVoiceActivityComponent>();
			}
		}
		return nullptr;
	}

	UWorld* FirstGameWorld()
	{
		if (!GEngine)
		{
			return nullptr;
		}
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.World() && (Context.WorldType == EWorldType::Game || Context.WorldType == EWorldType::PIE))
			{
				return Context.World();
			}
		}
		return nullptr;
	}

	FAutoConsoleCommand ConsentCmd(TEXT("Selva.Voice.Consent"), TEXT("Selva.Voice.Consent 0|1 : les mutants peuvent voler ma voix"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			UWorld* W = FirstGameWorld();
			USelvaVoiceActivityComponent* Voice = W ? LocalVoice(W) : nullptr;
			if (Voice)
			{
				Voice->SetConsent(Args.Num() == 0 || FCString::Atoi(*Args[0]) != 0);
			}
		}));
	FAutoConsoleCommand MicNoiseCmd(TEXT("Selva.Voice.MicNoise"), TEXT("Selva.Voice.MicNoise 0|1 : le volume du micro fait du bruit en jeu"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			UWorld* W = FirstGameWorld();
			USelvaVoiceActivityComponent* Voice = W ? LocalVoice(W) : nullptr;
			if (Voice)
			{
				Voice->SetMicNoise(Args.Num() == 0 || FCString::Atoi(*Args[0]) != 0);
			}
		}));
	FAutoConsoleCommand EraseCmd(TEXT("Selva.Voice.Erase"), TEXT("Selva.Voice.Erase : efface mes extraits de voix chez l'hôte"),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			UWorld* W = FirstGameWorld();
			if (USelvaVoiceActivityComponent* Voice = W ? LocalVoice(W) : nullptr)
			{
				Voice->EraseMyVoice();
			}
		}));
	FAutoConsoleCommand CooldownCmd(TEXT("Selva.Voice.Cooldown"), TEXT("Selva.Voice.Cooldown Secondes : délai entre deux imitations (0 = 20 à 30 min)"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			USelvaStolenVoiceSubsystem::CooldownOverride = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 0.f;
		}));
}

// ---------------------------------------------------------------------------------------
// Réglages locaux
// ---------------------------------------------------------------------------------------

USelvaVoiceSettings* USelvaVoiceSettings::LoadOrCreate()
{
	if (USelvaVoiceSettings* Loaded = Cast<USelvaVoiceSettings>(UGameplayStatics::LoadGameFromSlot(SettingsSlot, 0)))
	{
		return Loaded;
	}
	return NewObject<USelvaVoiceSettings>();
}

void USelvaVoiceSettings::SaveNow()
{
	UGameplayStatics::SaveGameToSlot(this, SettingsSlot, 0);
}

// ---------------------------------------------------------------------------------------
// Composant de voix
// ---------------------------------------------------------------------------------------

USelvaVoiceActivityComponent::~USelvaVoiceActivityComponent()
{
	StopCapture();
}

USelvaVoiceActivityComponent::USelvaVoiceActivityComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	SetIsReplicatedByDefault(true);
}

bool USelvaVoiceActivityComponent::IsLocallyOwned() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	return Pawn && Pawn->IsLocallyControlled() && Pawn->IsPlayerControlled();
}

void USelvaVoiceActivityComponent::BeginPlay()
{
	Super::BeginPlay();
	if (!IsLocallyOwned())
	{
		return;
	}
	// Accord demandé une fois, à l'écran (menu de partie, mode « accord ») : tant qu'il n'a pas
	// répondu, rien n'est gardé. Ensuite réglable dans le menu Échap (ou Selva.Voice.Consent 0|1).
	USelvaVoiceSettings* Settings = USelvaVoiceSettings::LoadOrCreate();
	bConsentPending = !Settings->bConsentAsked;
	if (bConsentPending)
	{
		UE_LOG(LogSelva, Log, TEXT("[Voix] Voix volées : question de l'accord à poser (rien n'est gardé d'ici là)"));
	}
	bLocalConsent = Settings->bConsent && !bConsentPending;
	bLocalMicNoise = Settings->bMicNoise;
	Server_SetConsent(bLocalConsent);
	StartCapture();
}

void USelvaVoiceActivityComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopCapture();
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		// Le pion disparaît (mort, départ) : ses extraits restent chez l'hôte, rattachés au joueur.
	}
	Super::EndPlay(EndPlayReason);
}

void USelvaVoiceActivityComponent::StartCapture()
{
	if (bCaptureOpen || IsRunningDedicatedServer() || FApp::IsUnattended())
	{
		return; // sans écran (tests) : pas de micro, niveau injecté
	}
	// Les implémentations (WASAPI, RtAudio) sont des modules à part : on les charge si elles existent.
	FModuleManager::Get().LoadModule(TEXT("AudioCaptureWasapi"));
	FModuleManager::Get().LoadModule(TEXT("AudioCaptureRtAudio"));
	Capture = new Audio::FAudioCapture();
	Audio::FAudioCaptureDeviceParams Params;
	TWeakObjectPtr<USelvaVoiceActivityComponent> WeakThis(this);
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	bCaptureOpen = Capture->OpenCaptureStream(Params, [WeakThis, this](const float* Audio, int32 NumFrames, int32 NumChannels, int32 SampleRate, double, bool)
	{
		// Fil audio : niveau (RMS) et extrait ramené à 8 kHz mono dans l'anneau.
		if (!WeakThis.IsValid() || NumFrames <= 0 || NumChannels <= 0)
		{
			return;
		}
		double Sum = 0.0;
		FScopeLock Lock(&CaptureLock);
		CaptureRate = SampleRate;
		const float Step = float(ClipSampleRate) / float(FMath::Max(SampleRate, 1));
		for (int32 F = 0; F < NumFrames; ++F)
		{
			const float S = Audio[F * NumChannels];
			Sum += S * S;
			ResampleAccum += Step;
			if (ResampleAccum >= 1.f)
			{
				ResampleAccum -= 1.f;
				CaptureRing.Add(int16(FMath::Clamp(S, -1.f, 1.f) * 32767.f));
			}
		}
		const int32 MaxSamples = RingSeconds * ClipSampleRate;
		if (CaptureRing.Num() > MaxSamples * 2)
		{
			const int32 Drop = CaptureRing.Num() - MaxSamples;
			CaptureRing.RemoveAt(0, Drop, EAllowShrinking::No);
			SpeakStartIndex = FMath::Max(0, SpeakStartIndex - Drop);
		}
		// Échelle : une voix normale (RMS ~0,05) vaut ~0,5.
		CaptureLevel = FMath::Clamp(FMath::Sqrt(float(Sum / NumFrames)) * 10.f, 0.f, 1.f);
	}, 1024);
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	if (bCaptureOpen)
	{
		bCaptureOpen = Capture->StartStream();
	}
	UE_LOG(LogSelva, Log, TEXT("[Voix] Micro %s"), bCaptureOpen ? TEXT("ouvert") : TEXT("indisponible (niveau injecté seulement)"));
}

void USelvaVoiceActivityComponent::StopCapture()
{
	if (Capture)
	{
		if (bCaptureOpen)
		{
			Capture->StopStream();
			Capture->CloseStream();
		}
		delete Capture;
		Capture = nullptr;
	}
	bCaptureOpen = false;
}

void USelvaVoiceActivityComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (IsLocallyOwned())
	{
		TickLocal(DeltaTime);
	}
}

void USelvaVoiceActivityComponent::TickLocal(float DeltaTime)
{
	float Level = 0.f;
	{
		FScopeLock Lock(&CaptureLock);
		Level = CaptureLevel;
	}
	if (GDebugVoiceLevel >= 0.f)
	{
		Level = GDebugVoiceLevel;
	}

	// Phrases : on parle au-dessus du seuil ; 0,4 s de silence clôt la phrase. Une phrase de 1 à 4 s
	// devient un extrait (si le joueur est d'accord et que le micro est réel).
	if (bCaptureOpen)
	{
		if (Level >= SpeakThreshold)
		{
			if (!bSpeaking)
			{
				FScopeLock Lock(&CaptureLock);
				bSpeaking = true;
				SpeakTime = 0.f;
				SpeakStartIndex = FMath::Max(0, CaptureRing.Num() - ClipSampleRate / 5); // 0,2 s avant
			}
			SilenceTime = 0.f;
		}
		else if (bSpeaking)
		{
			SilenceTime += DeltaTime;
		}
		if (bSpeaking)
		{
			SpeakTime += DeltaTime;
			if (SilenceTime >= 0.4f || SpeakTime >= MaxClipSeconds)
			{
				bSpeaking = false;
				TArray<int16> Samples;
				{
					FScopeLock Lock(&CaptureLock);
					const int32 Count = FMath::Min(CaptureRing.Num() - SpeakStartIndex, int32(MaxClipSeconds * ClipSampleRate));
					if (Count > 0)
					{
						Samples.Append(CaptureRing.GetData() + SpeakStartIndex, Count);
					}
				}
				if (bLocalConsent && Samples.Num() >= int32(MinClipSeconds * ClipSampleRate))
				{
					SendClip(Samples);
				}
			}
		}
	}

	SendTimer -= DeltaTime;
	if (SendTimer <= 0.f)
	{
		SendTimer = 0.2f; // 5 fois par seconde
		Server_ReportVoiceLevel(uint8(FMath::Clamp(Level, 0.f, 1.f) * 255.f), bLocalMicNoise);
	}
}

void USelvaVoiceActivityComponent::SendClip(const TArray<int16>& Samples)
{
	TArray<uint8> Encoded;
	Encoded.Reserve(Samples.Num());
	for (const int16 S : Samples)
	{
		Encoded.Add(EncodeMuLaw(S));
	}
	const int32 ClipId = NextClipId++;
	const int32 ChunkCount = FMath::DivideAndRoundUp(Encoded.Num(), ChunkBytes);
	for (int32 I = 0; I < ChunkCount; ++I)
	{
		const int32 Start = I * ChunkBytes;
		TArray<uint8> Chunk(Encoded.GetData() + Start, FMath::Min(ChunkBytes, Encoded.Num() - Start));
		Server_SendClipChunk(ClipId, I, ChunkCount, Chunk);
	}
}

void USelvaVoiceActivityComponent::SendTestClip(float Seconds)
{
	// Une « voix » synthétique : un son qui monte et descend, comme une phrase courte.
	TArray<int16> Samples;
	const int32 Count = int32(FMath::Clamp(Seconds, MinClipSeconds, MaxClipSeconds) * ClipSampleRate);
	Samples.SetNumUninitialized(Count);
	for (int32 I = 0; I < Count; ++I)
	{
		const float T = float(I) / ClipSampleRate;
		const float Pitch = 180.f + 60.f * FMath::Sin(T * 3.f);
		const float Envelope = FMath::Sin(PI * T / Seconds);
		Samples[I] = int16(FMath::Sin(2.f * PI * Pitch * T) * Envelope * 12000.f);
	}
	SendClip(Samples);
}

void USelvaVoiceActivityComponent::SetConsent(bool bInConsent)
{
	bLocalConsent = bInConsent;
	bConsentPending = false;
	USelvaVoiceSettings* Settings = USelvaVoiceSettings::LoadOrCreate();
	Settings->bConsentAsked = true;
	Settings->bConsent = bInConsent;
	Settings->SaveNow();
	Server_SetConsent(bInConsent);
	UE_LOG(LogSelva, Log, TEXT("[Voix] Voix volées %s"), bInConsent ? TEXT("acceptées") : TEXT("refusées"));
}

void USelvaVoiceActivityComponent::SetMicNoise(bool bInMicNoise)
{
	bLocalMicNoise = bInMicNoise;
	USelvaVoiceSettings* Settings = USelvaVoiceSettings::LoadOrCreate();
	Settings->bMicNoise = bInMicNoise;
	Settings->SaveNow();
	UE_LOG(LogSelva, Log, TEXT("[Voix] Le micro %s du bruit en jeu"), bInMicNoise ? TEXT("fait") : TEXT("ne fait plus"));
}

void USelvaVoiceActivityComponent::EraseMyVoice()
{
	Server_EraseVoice();
}

void USelvaVoiceActivityComponent::ResetConsentForTest()
{
	USelvaVoiceSettings* Settings = USelvaVoiceSettings::LoadOrCreate();
	Settings->bConsentAsked = false;
	Settings->SaveNow();
	bConsentPending = true;
	bLocalConsent = false;
	Server_SetConsent(false);
}

// --- Hôte ---------------------------------------------------------------------------------------

void USelvaVoiceActivityComponent::Server_ReportVoiceLevel_Implementation(uint8 Level, bool bMicNoise)
{
	HostHandleLevel(Level / 255.f, bMicNoise);
}

void USelvaVoiceActivityComponent::HostHandleLevel(float Level, bool bMicNoise)
{
	HostLevel = Level;
	APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !bMicNoise || Level < SpeakThreshold || !SelvaAI::IsLivingPlayerPawn(Pawn))
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - LastNoiseTime < 0.2)
	{
		return;
	}
	LastNoiseTime = Now;
	// Plus fort = plus loin : un murmure s'entend à 6 m, un cri à 30 m.
	const float Range = 600.f + 2400.f * Level;
	const FVector Where = Pawn->GetActorLocation();
	SelvaAI::ReportNoise(Pawn, Where, Level, TAG_SelvaNoise_Voice, Range);
	// Mémoire de la forêt : un mutant qui entend les voix en est témoin (une fois toutes les 30 s par joueur).
	if (USelvaForestMemory* Memory = USelvaForestMemory::Get(this))
	{
		for (TActorIterator<ASelvaEnemyCharacter> It(GetWorld()); It; ++It)
		{
			const USelvaEnemyArchetype* A = It->GetArchetype();
			if (!It->IsDead() && A && FVector::Dist(It->GetActorLocation(), Where) <= FMath::Min(Range, A->HearingRange))
			{
				Memory->RecordWitnessed(ESelvaForestTactic::Voice, *It, Where,
					FString::Printf(TEXT("%s@%d"), *Pawn->GetName(), FMath::FloorToInt(Now / 30.0)));
				break;
			}
		}
	}
}

void USelvaVoiceActivityComponent::Server_SetConsent_Implementation(bool bInConsent)
{
	bHostConsent = bInConsent;
	if (!bInConsent)
	{
		if (USelvaStolenVoiceSubsystem* Voices = USelvaStolenVoiceSubsystem::Get(this))
		{
			Voices->EraseVoice(Cast<APawn>(GetOwner()));
		}
	}
}

void USelvaVoiceActivityComponent::Server_EraseVoice_Implementation()
{
	if (USelvaStolenVoiceSubsystem* Voices = USelvaStolenVoiceSubsystem::Get(this))
	{
		Voices->EraseVoice(Cast<APawn>(GetOwner()));
	}
}

void USelvaVoiceActivityComponent::Server_SendClipChunk_Implementation(int32 ClipId, int32 ChunkIndex, int32 ChunkCount, const TArray<uint8>& Data)
{
	// Garde-fous : un extrait fait au plus 4 s (32 Ko), jamais plus de quelques extraits en cours.
	if (ChunkCount <= 0 || ChunkCount > 8 || ChunkIndex < 0 || ChunkIndex >= ChunkCount || Data.Num() > ChunkBytes || PendingClips.Num() > 4)
	{
		PendingClips.Remove(ClipId);
		return;
	}
	TArray<TArray<uint8>>& Parts = PendingClips.FindOrAdd(ClipId);
	Parts.SetNum(ChunkCount);
	Parts[ChunkIndex] = Data;
	for (const TArray<uint8>& Part : Parts)
	{
		if (Part.Num() == 0)
		{
			return; // il manque encore des morceaux
		}
	}
	TArray<uint8> Whole;
	for (const TArray<uint8>& Part : Parts)
	{
		Whole.Append(Part);
	}
	PendingClips.Remove(ClipId);
	if (!bHostConsent)
	{
		return;
	}
	if (USelvaStolenVoiceSubsystem* Voices = USelvaStolenVoiceSubsystem::Get(this))
	{
		Voices->AddClip(Cast<APawn>(GetOwner()), MoveTemp(Whole));
	}
}

// --- Lecture chez le joueur -----------------------------------------------------------------------

void USelvaVoiceActivityComponent::Client_PlayStolenVoice_Implementation(const TArray<uint8>& MuLaw, FVector_NetQuantize Where, AActor* Follow)
{
	++PlayedCount;
	UE_LOG(LogSelva, Log, TEXT("[Voix] %s entend une voix (%.1f s) venue de %s"), *GetNameSafe(GetOwner()), MuLaw.Num() / float(ClipSampleRate),
		Follow ? *Follow->GetName() : *FVector(Where).ToCompactString());
	// Un peu déformée : 6 % plus grave, écrêtage doux, un léger battement.
	TArray<int16> Pcm;
	Pcm.SetNumUninitialized(MuLaw.Num());
	for (int32 I = 0; I < MuLaw.Num(); ++I)
	{
		float S = DecodeMuLaw(MuLaw[I]) / 32768.f;
		S = FMath::Tanh(S * 1.8f) * (0.85f + 0.15f * FMath::Sin(I * 0.0045f));
		Pcm[I] = int16(S * 30000.f);
	}
	USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>(this);
	Wave->SetSampleRate(int32(ClipSampleRate * 0.94f));
	Wave->NumChannels = 1;
	Wave->Duration = Pcm.Num() / float(ClipSampleRate) / 0.94f;
	Wave->SoundGroup = SOUNDGROUP_Voice;
	Wave->bLooping = false;
	Wave->QueueAudio(reinterpret_cast<const uint8*>(Pcm.GetData()), Pcm.Num() * sizeof(int16));
	USoundAttenuation* Attenuation = NewObject<USoundAttenuation>(this);
	Attenuation->Attenuation.bAttenuate = true;
	Attenuation->Attenuation.bSpatialize = true;
	Attenuation->Attenuation.AttenuationShape = EAttenuationShape::Sphere;
	Attenuation->Attenuation.AttenuationShapeExtents = FVector(400.f, 0.f, 0.f);
	Attenuation->Attenuation.FalloffDistance = 4000.f;
	if (Follow)
	{
		UGameplayStatics::SpawnSoundAttached(Wave, Follow->GetRootComponent(), NAME_None, FVector(0.f, 0.f, 60.f), EAttachLocation::KeepRelativeOffset,
			true, 1.f, 1.f, 0.f, Attenuation);
	}
	else
	{
		UGameplayStatics::SpawnSoundAtLocation(this, Wave, Where, FRotator::ZeroRotator, 1.f, 1.f, 0.f, Attenuation);
	}
}

// --- Loi µ -------------------------------------------------------------------------------------------

uint8 USelvaVoiceActivityComponent::EncodeMuLaw(int16 Sample)
{
	constexpr int32 Bias = 0x84;
	constexpr int32 Clip = 32635;
	int32 S = Sample;
	const int32 Sign = (S >> 8) & 0x80;
	if (Sign)
	{
		S = -S;
	}
	S = FMath::Min(S, Clip) + Bias;
	int32 Exponent = 7;
	for (int32 Mask = 0x4000; (S & Mask) == 0 && Exponent > 0; Mask >>= 1)
	{
		--Exponent;
	}
	const int32 Mantissa = (S >> (Exponent + 3)) & 0x0F;
	return uint8(~(Sign | (Exponent << 4) | Mantissa));
}

int16 USelvaVoiceActivityComponent::DecodeMuLaw(uint8 Value)
{
	const int32 V = ~Value & 0xFF;
	const int32 Sign = V & 0x80;
	const int32 Exponent = (V >> 4) & 0x07;
	const int32 Mantissa = V & 0x0F;
	int32 S = ((Mantissa << 3) + 0x84) << Exponent;
	S -= 0x84;
	return int16(Sign ? -S : S);
}

// ---------------------------------------------------------------------------------------
// Voix volées (hôte)
// ---------------------------------------------------------------------------------------

float USelvaStolenVoiceSubsystem::CooldownOverride = 0.f;

USelvaStolenVoiceSubsystem* USelvaStolenVoiceSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<USelvaStolenVoiceSubsystem>() : nullptr;
}

bool USelvaStolenVoiceSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
}

void USelvaStolenVoiceSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	ResetCooldown();
}

bool USelvaStolenVoiceSubsystem::IsTickable() const
{
	const UWorld* World = GetWorld();
	return World && World->GetNetMode() != NM_Client && !IsTemplate();
}

TStatId USelvaStolenVoiceSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USelvaStolenVoiceSubsystem, STATGROUP_Tickables);
}

FString USelvaStolenVoiceSubsystem::KeyOf(const APawn* Speaker)
{
	const APlayerState* PS = Speaker ? Speaker->GetPlayerState() : nullptr;
	return PS ? PS->GetPlayerName() : GetNameSafe(Speaker);
}

void USelvaStolenVoiceSubsystem::ResetCooldown()
{
	CooldownLeft = CooldownOverride > 0.f ? CooldownOverride : FMath::FRandRange(1200.f, 1800.f);
}

void USelvaStolenVoiceSubsystem::AddClip(APawn* Speaker, TArray<uint8>&& MuLaw)
{
	if (!Speaker || MuLaw.Num() == 0)
	{
		return;
	}
	TArray<FSelvaVoiceClip>& List = Clips.FindOrAdd(KeyOf(Speaker));
	FSelvaVoiceClip& Clip = List.AddDefaulted_GetRef();
	Clip.Seconds = MuLaw.Num() / float(USelvaVoiceActivityComponent::ClipSampleRate);
	Clip.MuLaw = MoveTemp(MuLaw);
	Clip.ReceivedTime = GetWorld()->GetTimeSeconds();
	while (List.Num() > MaxClipsPerPlayer)
	{
		List.RemoveAt(0);
	}
	UE_LOG(LogSelva, Log, TEXT("[Voix] Extrait de %s gardé (%.1f s, %d gardés)"), *KeyOf(Speaker), Clip.Seconds, List.Num());
}

void USelvaStolenVoiceSubsystem::EraseVoice(APawn* Speaker)
{
	if (Clips.Remove(KeyOf(Speaker)) > 0)
	{
		UE_LOG(LogSelva, Log, TEXT("[Voix] Voix de %s effacée"), *KeyOf(Speaker));
	}
}

int32 USelvaStolenVoiceSubsystem::GetClipCount(const APawn* Speaker) const
{
	const TArray<FSelvaVoiceClip>* List = Clips.Find(KeyOf(Speaker));
	return List ? List->Num() : 0;
}

bool USelvaStolenVoiceSubsystem::IsCombatNow() const
{
	// Jamais en plein combat : pic de tension, ou un mutant qui chasse ou frappe un joueur.
	if (const USelvaEnemyDirector* Director = USelvaEnemyDirector::Get(this); Director && Director->GetPhase() == ESelvaTensionPhase::Peak)
	{
		return true;
	}
	for (TActorIterator<ASelvaEnemyCharacter> It(GetWorld()); It; ++It)
	{
		const FGameplayTag& Tag = It->GetStateTag();
		if (!It->IsDead() && (Tag == TAG_SelvaAI_State_Hunt || Tag == TAG_SelvaAI_State_Strike || Tag == TAG_SelvaAI_State_Rush || Tag == TAG_SelvaAI_State_Alert))
		{
			return true;
		}
	}
	return false;
}

void USelvaStolenVoiceSubsystem::Tick(float DeltaTime)
{
	if (CooldownOverride > 0.f && CooldownLeft > CooldownOverride)
	{
		CooldownLeft = CooldownOverride; // réglage de test pris tout de suite
	}
	CooldownLeft -= DeltaTime;
	if (CooldownLeft > 0.f)
	{
		return;
	}
	if (IsCombatNow())
	{
		CooldownLeft = 5.f; // on retente un peu plus tard
		return;
	}
	if (!TryImitation(TEXT("délai écoulé")))
	{
		CooldownLeft = 10.f;
	}
}

bool USelvaStolenVoiceSubsystem::TryImitation(const TCHAR* Why)
{
	UWorld* World = GetWorld();
	TArray<APawn*> Players;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* P = It->Get() ? It->Get()->GetPawn() : nullptr;
		if (P && SelvaAI::IsLivingPlayerPawn(P) && P->FindComponentByClass<USelvaVoiceActivityComponent>())
		{
			Players.Add(P);
		}
	}
	if (Players.Num() == 0)
	{
		return false;
	}
	// L'auditeur : le joueur le plus isolé (le plus loin de son plus proche ami).
	APawn* Listener = nullptr;
	float BestIsolation = -1.f;
	for (APawn* P : Players)
	{
		float Nearest = 1.e9f;
		for (APawn* Other : Players)
		{
			if (Other != P)
			{
				Nearest = FMath::Min(Nearest, float(FVector::Dist(P->GetActorLocation(), Other->GetActorLocation())));
			}
		}
		if (Nearest > BestIsolation)
		{
			BestIsolation = Nearest;
			Listener = P;
		}
	}
	// La voix : de préférence celle de l'ami le plus proche de l'auditeur ; seul, la sienne.
	const FSelvaVoiceClip* Clip = nullptr;
	FString Speaker;
	float BestDist = 1.e9f;
	for (APawn* P : Players)
	{
		const TArray<FSelvaVoiceClip>* List = Clips.Find(KeyOf(P));
		const USelvaVoiceActivityComponent* Voice = P->FindComponentByClass<USelvaVoiceActivityComponent>();
		if (!List || List->Num() == 0 || !Voice || !Voice->HostAllowsStealing())
		{
			continue;
		}
		const float D = P == Listener ? 1.e8f : float(FVector::Dist(P->GetActorLocation(), Listener->GetActorLocation()));
		if (D < BestDist)
		{
			BestDist = D;
			Clip = &(*List)[FMath::RandRange(0, List->Num() - 1)];
			Speaker = KeyOf(P);
		}
	}
	if (!Clip)
	{
		return false;
	}
	// D'où : un mutant caché à 10-40 m (un Souffleur de préférence), sinon un point dans le noir.
	ASelvaEnemyCharacter* Source = nullptr;
	float SourceScore = 1.e9f;
	const FVector ListenerLoc = Listener->GetActorLocation();
	for (TActorIterator<ASelvaEnemyCharacter> It(World); It; ++It)
	{
		const float D = FVector::Dist(It->GetActorLocation(), ListenerLoc);
		if (It->IsDead() || D < 1000.f || D > 4000.f)
		{
			continue;
		}
		const ASelvaEnemyAIController* AI = Cast<ASelvaEnemyAIController>(It->GetController());
		if (AI && AI->IsSilenced())
		{
			continue; // un Souffleur touché à la nuque se tait
		}
		const bool bWhisperer = It->GetArchetype() && It->GetArchetype()->BuiltInId == TEXT("souffleur");
		const float Score = D - (bWhisperer ? 10000.f : 0.f);
		if (Score < SourceScore)
		{
			SourceScore = Score;
			Source = *It;
		}
	}
	FVector Where = Source ? Source->GetActorLocation() : ListenerLoc - Listener->GetActorForwardVector() * 1800.f + FVector(0.f, 0.f, 50.f);
	if (USelvaVoiceActivityComponent* Voice = Listener->FindComponentByClass<USelvaVoiceActivityComponent>())
	{
		Voice->Client_PlayStolenVoice(Clip->MuLaw, Where, Source);
	}
	++ImitationCount;
	UE_LOG(LogSelva, Log, TEXT("[Voix] Imitation (%s) : la voix de %s rejouée pour %s depuis %s"), Why, *Speaker, *Listener->GetName(),
		Source ? *Source->GetName() : TEXT("le noir"));
	// Le mutant qui imite va guetter l'auditeur.
	if (ASelvaEnemyAIController* AI = Source ? Cast<ASelvaEnemyAIController>(Source->GetController()) : nullptr)
	{
		AI->ReceiveAlert(Listener, ListenerLoc);
	}
	ResetCooldown();
	return true;
}
