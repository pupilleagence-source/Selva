// Selva - qualité graphique choisie par le joueur (voir SelvaGraphicsSubsystem.h).

#include "SelvaGraphicsSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "GameFramework/GameUserSettings.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"
#include "RHIGlobals.h"
#include "Scalability.h"
#include "Selva.h"

namespace SelvaGraphics
{
	const TCHAR* ConfigSection = TEXT("SelvaGraphics");
	const TCHAR* ConfigKey = TEXT("Preset");

	/** Sous ce seuil de mémoire vidéo (Go), premier lancement en Bas (PC léger). */
	constexpr float LightVideoMemoryGB = 7.f;

	struct FPresetValues
	{
		int32 ViewDistance;
		int32 AntiAliasing;
		int32 Shadow;
		int32 GlobalIllumination;
		int32 Reflection;
		int32 PostProcess;
		int32 Texture;
		int32 Effects;
		int32 Foliage;
		int32 Shading;
		int32 Landscape;
		/** Pourcentage de la résolution de l'écran réellement rendu (le TSR remonte le reste). */
		float ResolutionScale;
		/** Limite d'images par seconde, 0 = sans limite. */
		float FrameRateLimit;
	};

	// Niveaux des groupes : 0 Bas, 1 Moyen, 2 Élevé, 3 Épique (contenu : Engine/Config/BaseScalability.ini
	// et surcharges du projet dans Config/DefaultScalability.ini).
	const FPresetValues& GetValues(ESelvaGraphicsPreset Preset)
	{
		//                                   Vue AA Omb GI Refl PP Tex Eff Feuil Shad Sol  Échelle  I/s
		static const FPresetValues Light  = { 1, 1,  1,  1,  0,  1,  1,  1,  1,    1,   1,   75.f,  60.f };
		static const FPresetValues Medium = { 1, 1,  1,  1,  1,  1,  2,  1,  1,    1,   1,  100.f,   0.f };
		static const FPresetValues High   = { 2, 2,  2,  2,  2,  2,  2,  2,  2,    2,   2,  100.f,   0.f };
		switch (Preset)
		{
		case ESelvaGraphicsPreset::Light: return Light;
		case ESelvaGraphicsPreset::Medium: return Medium;
		default: return High;
		}
	}
}

void USelvaGraphicsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	int32 Stored = INDEX_NONE;
	const bool bHasStored = GConfig && GConfig->GetInt(SelvaGraphics::ConfigSection, SelvaGraphics::ConfigKey, Stored, GGameUserSettingsIni)
		&& Stored >= 0 && Stored <= static_cast<int32>(ESelvaGraphicsPreset::High);

	if (GIsEditor)
	{
		// Éditeur (PIE) : on ne touche pas aux réglages de l'éditeur, on retient seulement le choix enregistré.
		Current = bHasStored ? static_cast<ESelvaGraphicsPreset>(Stored) : ESelvaGraphicsPreset::High;
		return;
	}

	if (bHasStored)
	{
		ApplyPreset(static_cast<ESelvaGraphicsPreset>(Stored));
	}
	else
	{
		const ESelvaGraphicsPreset Detected = DetectPreset();
		ApplyPreset(Detected);
		bAutoDetected = true;
		UE_LOG(LogSelva, Log, TEXT("[Graphismes] premier lancement : %.1f Go de mémoire vidéo (%s), profil %s"),
			GetVideoMemoryGB(), *GRHIAdapterName, *GetPresetName(Detected));
	}
}

USelvaGraphicsSubsystem* USelvaGraphicsSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<USelvaGraphicsSubsystem>() : nullptr;
}

void USelvaGraphicsSubsystem::ApplyPreset(ESelvaGraphicsPreset Preset)
{
	Current = Preset;
	const SelvaGraphics::FPresetValues& V = SelvaGraphics::GetValues(Preset);

	if (UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr)
	{
		Settings->SetViewDistanceQuality(V.ViewDistance);
		Settings->SetAntiAliasingQuality(V.AntiAliasing);
		Settings->SetShadowQuality(V.Shadow);
		Settings->SetGlobalIlluminationQuality(V.GlobalIllumination);
		Settings->SetReflectionQuality(V.Reflection);
		Settings->SetPostProcessingQuality(V.PostProcess);
		Settings->SetTextureQuality(V.Texture);
		Settings->SetVisualEffectQuality(V.Effects);
		Settings->SetFoliageQuality(V.Foliage);
		Settings->SetShadingQuality(V.Shading);
		Settings->SetLandscapeQuality(V.Landscape);
		Settings->SetResolutionScaleValueEx(V.ResolutionScale);
		Settings->SetFrameRateLimit(V.FrameRateLimit);
		Settings->ApplyNonResolutionSettings();
		Settings->SaveSettings();
	}
	else
	{
		// Sans réglages utilisateur (ne devrait pas arriver en jeu) : on règle au moins les groupes.
		Scalability::FQualityLevels Levels = Scalability::GetQualityLevels();
		Levels.ViewDistanceQuality = V.ViewDistance;
		Levels.AntiAliasingQuality = V.AntiAliasing;
		Levels.ShadowQuality = V.Shadow;
		Levels.GlobalIlluminationQuality = V.GlobalIllumination;
		Levels.ReflectionQuality = V.Reflection;
		Levels.PostProcessQuality = V.PostProcess;
		Levels.TextureQuality = V.Texture;
		Levels.EffectsQuality = V.Effects;
		Levels.FoliageQuality = V.Foliage;
		Levels.ShadingQuality = V.Shading;
		Levels.LandscapeQuality = V.Landscape;
		Levels.ResolutionQuality = V.ResolutionScale;
		Scalability::SetQualityLevels(Levels);
	}

	if (GConfig)
	{
		GConfig->SetInt(SelvaGraphics::ConfigSection, SelvaGraphics::ConfigKey, static_cast<int32>(Preset), GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
	UE_LOG(LogSelva, Log, TEXT("[Graphismes] %s"), *DescribeState());
}

void USelvaGraphicsSubsystem::CyclePreset(int32 Direction)
{
	const int32 Count = static_cast<int32>(ESelvaGraphicsPreset::High) + 1;
	const int32 Next = ((static_cast<int32>(Current) + (Direction >= 0 ? 1 : -1)) % Count + Count) % Count;
	ApplyPreset(static_cast<ESelvaGraphicsPreset>(Next));
}

float USelvaGraphicsSubsystem::GetVideoMemoryGB()
{
	return static_cast<float>(static_cast<double>(GRHIGlobals.GpuInfo.DedicatedVideoMemory) / (1024.0 * 1024.0 * 1024.0));
}

ESelvaGraphicsPreset USelvaGraphicsSubsystem::DetectPreset()
{
	const float VideoMemory = GetVideoMemoryGB();
	if (!FApp::CanEverRender() || VideoMemory <= 0.f)
	{
		return ESelvaGraphicsPreset::High; // carte inconnue (tests sans rendu) : réglage de référence
	}
	return VideoMemory < SelvaGraphics::LightVideoMemoryGB ? ESelvaGraphicsPreset::Light : ESelvaGraphicsPreset::High;
}

FString USelvaGraphicsSubsystem::GetPresetName(ESelvaGraphicsPreset Preset)
{
	switch (Preset)
	{
	case ESelvaGraphicsPreset::Light: return TEXT("Bas (PC léger)");
	case ESelvaGraphicsPreset::Medium: return TEXT("Moyen");
	default: return TEXT("Haut");
	}
}

FString USelvaGraphicsSubsystem::GetPresetDescription(ESelvaGraphicsPreset Preset)
{
	switch (Preset)
	{
	case ESelvaGraphicsPreset::Light: return TEXT("pour GTX 1660 Ti, rendu 75 %, 60 i/s");
	case ESelvaGraphicsPreset::Medium: return TEXT("ombres et lumière allégées");
	default: return TEXT("qualité de référence, 8 Go et plus");
	}
}

FString USelvaGraphicsSubsystem::DescribeState() const
{
	const Scalability::FQualityLevels L = Scalability::GetQualityLevels();
	const UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	const float FrameLimit = Settings ? Settings->GetFrameRateLimit() : 0.f;
	return FString::Printf(TEXT("profil %d %s | vue %d aa %d ombres %d gi %d refl %d pp %d tex %d eff %d feuil %d shad %d sol %d | rendu %.0f %% | limite %.0f i/s | carte %s %.1f Go"),
		static_cast<int32>(Current), *GetPresetName(Current),
		L.ViewDistanceQuality, L.AntiAliasingQuality, L.ShadowQuality, L.GlobalIlluminationQuality, L.ReflectionQuality,
		L.PostProcessQuality, L.TextureQuality, L.EffectsQuality, L.FoliageQuality, L.ShadingQuality, L.LandscapeQuality,
		L.ResolutionQuality, FrameLimit, GRHIAdapterName.IsEmpty() ? TEXT("?") : *GRHIAdapterName, GetVideoMemoryGB());
}
