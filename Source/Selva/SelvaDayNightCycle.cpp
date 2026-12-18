// Selva - pilote visuel du cycle jour-nuit.

#include "SelvaDayNightCycle.h"

#include "Selva.h"
#include "SelvaGameState.h"
#include "SelvaCave.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"

ASelvaDayNightCycle::ASelvaDayNightCycle()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.1f;
	bReplicates = false;
	SetCanBeDamaged(false);

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Movable);

	MoonLight = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("MoonLight"));
	MoonLight->SetupAttachment(RootComponent);
	MoonLight->SetMobility(EComponentMobility::Movable);
	MoonLight->SetAbsolute(true, true, true);
	MoonLight->Intensity = 0.f;
	MoonLight->LightColor = FColor(140, 173, 255);
	MoonLight->bAtmosphereSunLight = true;
	MoonLight->AtmosphereSunLightIndex = 1;
	MoonLight->LightSourceAngle = 0.55f;
	MoonLight->CastShadows = false;
	MoonLight->bAffectsWorld = true;
	MoonLight->SetVisibility(false);

	NightPostProcess = CreateDefaultSubobject<UPostProcessComponent>(TEXT("NightPostProcess"));
	NightPostProcess->SetupAttachment(RootComponent);
	NightPostProcess->bUnbound = true;
	NightPostProcess->Priority = 50.f; // au-dessus des volumes de la carte
	NightPostProcess->BlendWeight = 0.f;

	CavePostProcess = CreateDefaultSubobject<UPostProcessComponent>(TEXT("CavePostProcess"));
	CavePostProcess->SetupAttachment(RootComponent);
	CavePostProcess->bUnbound = true;
	CavePostProcess->Priority = 60.f; // au-dessus de la nuit
	CavePostProcess->BlendWeight = 0.f;
}

bool ASelvaDayNightCycle::IsLocalPlayerInCave() const
{
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn)
	{
		return false;
	}
	TArray<AActor*> Zones;
	Pawn->GetOverlappingActors(Zones, ASelvaCaveZone::StaticClass());
	return Zones.Num() > 0;
}

void ASelvaDayNightCycle::BeginPlay()
{
	Super::BeginPlay();

	if (GetNetMode() == NM_DedicatedServer)
	{
		SetActorTickEnabled(false);
		return;
	}

	FindLevelLights();
	CaptureDayValues();
	ApplyNightPostProcessSettings();
	CaveAlpha = IsLocalPlayerInCave() ? 1.f : 0.f;

	if (const ASelvaGameState* GS = ASelvaGameState::Get(this))
	{
		Apply(*GS, /*bForce*/ true);
	}
}

void ASelvaDayNightCycle::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const bool bInCave = IsLocalPlayerInCave();
	if (bInCave != bLoggedInCave)
	{
		bLoggedInCave = bInCave;
		UE_LOG(LogSelva, Log, TEXT("[JourNuit] joueur %s"), bInCave ? TEXT("en grotte : ciel et brouillard baissés, exposition de grotte") : TEXT("dehors"));
	}
	CaveAlpha = FMath::FInterpConstantTo(CaveAlpha, bInCave ? 1.f : 0.f, DeltaSeconds, 1.f / CaveBlendSeconds);
	if (const ASelvaGameState* GS = ASelvaGameState::Get(this))
	{
		Apply(*GS, bForceNextApply);
		bForceNextApply = false;
	}
}

void ASelvaDayNightCycle::SetNightTuning(const TArray<float>& V)
{
	if (V.Num() > 0) NightExposureMinEV = V[0];
	if (V.Num() > 1) NightExposureMaxEV = V[1];
	if (V.Num() > 2) NightSkyRealTimeBoost = FMath::Max(0.f, V[2]);
	if (V.Num() > 3) MoonFullIntensity = FMath::Max(0.f, V[3]);
	if (V.Num() > 4) MoonlessFraction = FMath::Clamp(V[4], 0.f, 1.f);
	ApplyNightPostProcessSettings();
	bForceNextApply = true;
	UE_LOG(LogSelva, Log, TEXT("[JourNuit] réglage de nuit : expo %.1f..%.1f EV, ciel x%.2f, pleine lune %.2f lux, sans lune %.2f"),
		NightExposureMinEV, NightExposureMaxEV, NightSkyRealTimeBoost, MoonFullIntensity, MoonlessFraction);
}

void ASelvaDayNightCycle::FindLevelLights()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	if (!Sun)
	{
		for (TActorIterator<ADirectionalLight> It(World); It; ++It)
		{
			const UDirectionalLightComponent* Light = Cast<UDirectionalLightComponent>(It->GetLightComponent());
			if (Light && Light->AtmosphereSunLightIndex == 0)
			{
				Sun = *It;
				break;
			}
			if (!Sun)
			{
				Sun = *It; // à défaut, la première trouvée
			}
		}
	}
	if (!SkyLight)
	{
		for (TActorIterator<ASkyLight> It(World); It; ++It)
		{
			SkyLight = *It;
			break;
		}
	}
	if (!Fog)
	{
		for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
		{
			Fog = *It;
			break;
		}
	}

	// Le soleil, la lumière du ciel et le brouillard doivent pouvoir changer en jeu.
	auto MakeMovable = [](USceneComponent* Component, const TCHAR* What)
	{
		if (Component && Component->Mobility != EComponentMobility::Movable)
		{
			UE_LOG(LogSelva, Warning, TEXT("[JourNuit] %s n'est pas Movable dans la carte : passé en Movable au lancement (à corriger dans la carte)."), What);
			Component->SetMobility(EComponentMobility::Movable);
		}
	};
	if (Sun && bDriveSun)
	{
		MakeMovable(Sun->GetRootComponent(), TEXT("Le soleil"));
		MakeMovable(Sun->GetLightComponent(), TEXT("La lumière du soleil"));
	}
	if (SkyLight && bDriveSkyLight)
	{
		MakeMovable(SkyLight->GetLightComponent(), TEXT("La lumière du ciel"));
	}

	Daylights.Reset();
	if (!DaylightTag.IsNone())
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->ActorHasTag(DaylightTag))
			{
				TArray<ULightComponent*> Lights;
				It->GetComponents(Lights);
				for (ULightComponent* L : Lights)
				{
					Daylights.Emplace(L, L->Intensity);
				}
			}
		}
	}

	UE_LOG(LogSelva, Log, TEXT("[JourNuit] soleil %s, ciel %s, brouillard %s, lumières du jour en grotte %d"),
		Sun ? *Sun->GetName() : TEXT("absent"), SkyLight ? *SkyLight->GetName() : TEXT("absent"), Fog ? *Fog->GetName() : TEXT("absent"), Daylights.Num());
}

void ASelvaDayNightCycle::CaptureDayValues()
{
	NoonElevation = SunNoonElevation;
	NoonAzimuth = 0.f;
	if (Sun)
	{
		if (const ULightComponent* Light = Sun->GetLightComponent())
		{
			DaySunIntensity = Light->Intensity;
		}
		// Le soleil de la carte pointe vers le sol : l'astre est dans la direction opposée.
		const FRotator ToSun = (-Sun->GetActorForwardVector()).Rotation();
		NoonAzimuth = ToSun.Yaw;
		if (bUseLevelSunAsNoon)
		{
			NoonElevation = FMath::Clamp(ToSun.Pitch, 15.f, 89.f);
		}
		if (ULightComponent* Light = Sun->GetLightComponent())
		{
			Light->SetUseTemperature(true);
		}
	}
	if (SkyLight)
	{
		if (const USkyLightComponent* Sky = SkyLight->GetLightComponent())
		{
			DaySkyIntensity = Sky->Intensity;
			DaySkyIndirect = Sky->IndirectLightingIntensity;
			bSkyRealTime = Sky->IsRealTimeCaptureEnabled();
		}
	}
	if (Fog)
	{
		if (const UExponentialHeightFogComponent* FogComponent = Fog->GetComponent())
		{
			DayFogDensity = FogComponent->FogDensity;
			DayFogColor = FogComponent->FogInscatteringLuminance;
			DayFogDirectional = FogComponent->DirectionalInscatteringLuminance;
		}
	}
	bDayValuesCaptured = true;
	UE_LOG(LogSelva, Log, TEXT("[JourNuit] midi : soleil %.1f lux à %.0f° (azimut %.0f°), ciel %.2f%s, brouillard %.4f"),
		DaySunIntensity, NoonElevation, NoonAzimuth, DaySkyIntensity, bSkyRealTime ? TEXT(" (temps réel)") : TEXT(""), DayFogDensity);
}

void ASelvaDayNightCycle::ApplyNightPostProcessSettings()
{
	FPostProcessSettings& S = NightPostProcess->Settings;
	S.bOverride_AutoExposureMinBrightness = true;
	S.AutoExposureMinBrightness = NightExposureMinEV;
	S.bOverride_AutoExposureMaxBrightness = true;
	S.AutoExposureMaxBrightness = FMath::Max(NightExposureMaxEV, NightExposureMinEV);
	S.bOverride_ColorSaturation = true;
	S.ColorSaturation = FVector4(NightSaturation, NightSaturation, NightSaturation, 1.f);
	S.bOverride_SceneColorTint = true;
	S.SceneColorTint = NightTint;
	S.bOverride_VignetteIntensity = true;
	S.VignetteIntensity = NightVignette;
	S.bOverride_FilmGrainIntensity = true;
	S.FilmGrainIntensity = NightFilmGrain;
	NightPostProcess->bEnabled = bDrivePostProcess;

	FPostProcessSettings& C = CavePostProcess->Settings;
	C.bOverride_AutoExposureMinBrightness = true;
	C.AutoExposureMinBrightness = CaveExposureMinEV;
	C.bOverride_AutoExposureMaxBrightness = true;
	C.AutoExposureMaxBrightness = FMath::Max(CaveExposureMaxEV, CaveExposureMinEV);
	C.bOverride_AutoExposureSpeedUp = true;
	C.AutoExposureSpeedUp = 1.5f;
	C.bOverride_AutoExposureSpeedDown = true;
	C.AutoExposureSpeedDown = 0.6f;
	C.bOverride_VignetteIntensity = true;
	C.VignetteIntensity = 0.55f;
	CavePostProcess->bEnabled = bDrivePostProcess;
}

FRotator ASelvaDayNightCycle::LightRotationFromSky(float Elevation, float Azimuth)
{
	// Une lumière directionnelle éclaire le long de son axe avant : de l'astre vers le sol.
	const FVector ToBody = FRotator(Elevation, Azimuth, 0.f).Vector();
	return (-ToBody).Rotation();
}

void ASelvaDayNightCycle::Apply(const ASelvaGameState& GS, bool bForce)
{
	const float Hour = GS.GetTimeOfDay();
	const float Night = GS.GetNightAlpha();

	// Course du soleil : arc de jour entre lever et coucher, arc sous l'horizon la nuit.
	const float Rise = GS.SunriseHour;
	const float Set = FMath::Max(GS.SunsetHour, Rise + 1.f);
	const float DayLength = Set - Rise;
	float SunElevation = 0.f;
	float Track = 0.f; // 0 au lever, 1 au coucher, 2 au lever suivant
	float NightTrack = 0.f; // 0 au coucher, 1 au lever
	if (Hour >= Rise && Hour <= Set)
	{
		Track = (Hour - Rise) / DayLength;
		SunElevation = NoonElevation * FMath::Sin(PI * Track);
	}
	else
	{
		NightTrack = FMath::Fmod(Hour - Set + 24.f, 24.f) / (24.f - DayLength);
		Track = 1.f + NightTrack;
		SunElevation = -SunMidnightDepth * FMath::Sin(PI * NightTrack);
	}
	const float SunAzimuth = NoonAzimuth + (Track - 0.5f) * 180.f;

	if (Sun && bDriveSun)
	{
		ULightComponent* Light = Sun->GetLightComponent();
		const FRotator Rotation = LightRotationFromSky(SunElevation, SunAzimuth);
		if (bForce || !Rotation.Equals(LastSunRotation, RotationStepDegrees))
		{
			Sun->SetActorRotation(Rotation);
			LastSunRotation = Rotation;
		}
		if (Light)
		{
			// L'atmosphère éteint déjà le soleil sous l'horizon ; on coupe aussi la lumière pour ne pas éclairer le relief par en dessous.
			const float Visible = FMath::SmoothStep(-6.f, 4.f, SunElevation);
			Light->SetIntensity(DaySunIntensity * Visible);
			Light->SetTemperature(FMath::Lerp(SunHorizonTemperature, SunHighTemperature, FMath::SmoothStep(0.f, 35.f, SunElevation)));
			const bool bShadows = SunElevation > -4.f;
			if (bForce || bShadows != bSunShadows)
			{
				Light->SetCastShadows(bShadows);
				bSunShadows = bShadows;
			}
		}
	}

	// Lune : haute au milieu de la nuit, légèrement décalée de la route du soleil.
	if (MoonLight)
	{
		const float MoonElevation = Track >= 1.f
			? MoonHighElevation * FMath::Sin(PI * NightTrack)
			: -MoonHighElevation * FMath::Sin(PI * Track);
		const float MoonAzimuth = SunAzimuth + 180.f + MoonYawOffset;
		const float Phase = FMath::Lerp(MoonlessFraction, 1.f, GS.GetMoonBrightness());
		const float Intensity = bDriveMoon ? MoonFullIntensity * Phase * FMath::SmoothStep(-3.f, 8.f, MoonElevation) : 0.f;
		const FRotator Rotation = LightRotationFromSky(MoonElevation, MoonAzimuth);
		if (bForce || !Rotation.Equals(LastMoonRotation, RotationStepDegrees))
		{
			MoonLight->SetWorldRotation(Rotation);
			LastMoonRotation = Rotation;
		}
		MoonLight->SetIntensity(Intensity);
		MoonLight->SetLightColor(MoonColor);
		MoonLight->SetVisibility(Intensity > KINDA_SMALL_NUMBER);
		// Une seule lumière directionnelle projette des ombres à la fois (coût des ombres virtuelles).
		const bool bShadows = bMoonCastShadows && Intensity > MoonFullIntensity * 0.05f && !bSunShadows;
		if (bForce || bShadows != bMoonShadows)
		{
			MoonLight->SetCastShadows(bShadows);
			bMoonShadows = bShadows;
		}
	}

	if (SkyLight && bDriveSkyLight)
	{
		if (USkyLightComponent* Sky = SkyLight->GetLightComponent())
		{
			// Capture figée : on la baisse nous-mêmes. Capture temps réel : elle suit déjà la lune, on la remonte pour garder de l'ambiante sous les arbres.
			const float NightScale = bSkyRealTime ? NightSkyRealTimeBoost : NightSkyLightScale;
			const float Intensity = DaySkyIntensity * FMath::Lerp(1.f, NightScale, Night) * FMath::Lerp(1.f, CaveSkyLightScale, CaveAlpha);
			if (bForce || !FMath::IsNearlyEqual(Intensity, LastSkyIntensity, 0.005f))
			{
				Sky->SetIntensity(Intensity);
				LastSkyIntensity = Intensity;
			}
			// Rebond du ciel : celui de la carte le jour, celui du réglage de nuit la nuit (voir NightSkyIndirectIntensity).
			const float Indirect = FMath::Lerp(DaySkyIndirect, NightSkyIndirectIntensity, Night);
			if (bForce || !FMath::IsNearlyEqual(Indirect, LastSkyIndirect, 0.01f))
			{
				Sky->SetIndirectLightingIntensity(Indirect);
				LastSkyIndirect = Indirect;
			}
		}
	}

	if (Fog && bDriveFog)
	{
		if (UExponentialHeightFogComponent* FogComponent = Fog->GetComponent())
		{
			// Brume du petit matin : monte avant l'aube, culmine au lever, se dissipe dans la matinée.
			const float Mist = FMath::SmoothStep(GS.DawnHour - 1.f, Rise, Hour) * (1.f - FMath::SmoothStep(GS.DayHour, GS.DayHour + 2.5f, Hour));
			const float Density = DayFogDensity * FMath::Lerp(1.f, NightFogDensityScale, Night) * FMath::Lerp(1.f, DawnMistDensityScale, Mist);
			FogComponent->SetFogDensity(Density);
			const float CaveFog = FMath::Lerp(1.f, CaveFogColorScale, CaveAlpha);
			FogComponent->SetFogInscatteringColor(FMath::Lerp(DayFogColor, NightFogColor, Night) * CaveFog);
			FogComponent->SetDirectionalInscatteringColor(DayFogDirectional * (1.f - Night) * CaveFog);
		}
	}

	if (NightPostProcess)
	{
		NightPostProcess->BlendWeight = bDrivePostProcess ? Night : 0.f;
	}
	if (CavePostProcess)
	{
		CavePostProcess->BlendWeight = bDrivePostProcess ? CaveAlpha : 0.f;
	}

	// Lumières du jour de la grotte (cheminées, fentes) : pleines à midi, éteintes la nuit.
	const float DaylightScale = FMath::SmoothStep(-4.f, 20.f, SunElevation);
	if (bForce || !FMath::IsNearlyEqual(DaylightScale, LastDaylightScale, 0.01f))
	{
		for (const TPair<TWeakObjectPtr<ULightComponent>, float>& D : Daylights)
		{
			if (ULightComponent* L = D.Key.Get())
			{
				L->SetIntensity(D.Value * DaylightScale);
				L->SetVisibility(DaylightScale > 0.01f);
			}
		}
		LastDaylightScale = DaylightScale;
	}
}
