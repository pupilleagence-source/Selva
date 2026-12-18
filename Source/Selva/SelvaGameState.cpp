// Selva - GameState : jour de survie et horloge du cycle jour-nuit.

#include "SelvaGameState.h"
#include "SelvaSkillsComponent.h"
#include "SelvaAudio.h"

#include "Selva.h"
#include "SelvaDayNightCycle.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "GameFramework/PlayerState.h"
#include "SelvaMapData.h"
#include "SelvaMapSettings.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

void ASelvaGameState::Multicast_SelvaSound_Implementation(FName Key, FVector_NetQuantize Location, APawn* PredictedBy, float VolumeMul)
{
	if (PredictedBy && PredictedBy->IsLocallyControlled())
	{
		return; // déjà joué en local par ce joueur
	}
	SelvaSound::PlayAt(this, Key, Location, VolumeMul);
}

ASelvaGameState::ASelvaGameState()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	PrimaryActorTick.TickInterval = 0.2f; // les phases durent des minutes : inutile de vérifier à chaque image
}

void ASelvaGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaGameState, CurrentDay);
	DOREPLIFETIME(ASelvaGameState, Clock);
	DOREPLIFETIME(ASelvaGameState, DiscoveredPlaces);
	DOREPLIFETIME(ASelvaGameState, MapMarkers);
}

ASelvaGameState* ASelvaGameState::Get(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	return World ? World->GetGameState<ASelvaGameState>() : nullptr;
}

void ASelvaGameState::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority())
	{
		SetClockAnchor(StartHour, DayNightCycleSeconds, false);
		CurrentDay = ComputeDay(StartHour);
		bClockSynced = true;
	}
	LastBroadcastDay = CurrentDay;
	if (bClockSynced)
	{
		UpdateClockState(/*bBroadcast*/ false);
	}

	// Lumières du ciel : chaque machine qui affiche quelque chose pilote les siennes.
	UWorld* World = GetWorld();
	if (bAutoSpawnDayNightCycle && World && GetNetMode() != NM_DedicatedServer)
	{
		bool bFound = false;
		for (TActorIterator<ASelvaDayNightCycle> It(World); It; ++It)
		{
			bFound = true;
			break;
		}
		if (!bFound)
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Params.ObjectFlags |= RF_Transient;
			World->SpawnActor<ASelvaDayNightCycle>(ASelvaDayNightCycle::StaticClass(), FTransform::Identity, Params);
			UE_LOG(LogSelva, Log, TEXT("[JourNuit] aucun SelvaDayNightCycle dans la carte : créé automatiquement"));
		}
	}
}

void ASelvaGameState::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bClockSynced)
	{
		UpdateClockState(/*bBroadcast*/ true);
	}
	if (HasAuthority())
	{
		DiscoveryAccumulator += DeltaSeconds;
		if (DiscoveryAccumulator >= 1.f)
		{
			DiscoveryAccumulator = 0.f;
			UpdateDiscovery();
		}
	}
}

// --- Carte GPS ---------------------------------------------------------------------------

void ASelvaGameState::UpdateDiscovery()
{
	const FSelvaMapData& Map = FSelvaMapData::Get();
	if (!Map.IsLoaded() || DiscoveredPlaces.Num() >= Map.Pois.Num())
	{
		return;
	}
	const USelvaMapSettings* Settings = USelvaMapSettings::Get();
	const FSelvaMapCalibration Calib = USelvaMapSettings::GetCalibration(this);
	const float RadiusSq = FMath::Square(Settings->DiscoveryRadius);
	for (const APlayerState* PS : PlayerArray)
	{
		const APawn* Pawn = PS ? PS->GetPawn() : nullptr;
		if (!Pawn)
		{
			continue;
		}
		const FVector2D Here = Calib.WorldToMap(Pawn->GetActorLocation());
		for (const FSelvaMapPoi& Poi : Map.Pois)
		{
			if (FVector2D::DistSquared(Here, Poi.Pos) <= RadiusSq)
			{
				DiscoverPlace(Poi.Code, PS->GetPlayerName());
			}
		}
	}
}

bool ASelvaGameState::DiscoverPlace(FName Code, const FString& By)
{
	if (!HasAuthority() || Code.IsNone() || DiscoveredPlaces.Contains(Code) || !FSelvaMapData::Get().FindPoi(Code))
	{
		return false;
	}
	DiscoveredPlaces.Add(Code);
	ForceNetUpdate();
	// Un lieu découvert profite à tout le groupe.
	for (const APlayerState* Member : PlayerArray)
	{
		USelvaSkillsComponent::GrantXp(Member, 25, TEXT("lieu découvert"));
	}
	UE_LOG(LogSelva, Log, TEXT("[Carte] lieu découvert : %s (%s)%s"), *Code.ToString(), *FSelvaMapData::Get().FindPoi(Code)->Label,
		By.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" par %s"), *By));
	return true;
}

int32 ASelvaGameState::AddMapMarker(const FVector2D& MapPos, ESelvaMarkerIcon Icon, int8 OwnerIndex)
{
	if (!HasAuthority())
	{
		return 0;
	}
	const int32 Max = USelvaMapSettings::Get()->MaxMarkersPerPlayer;
	const int32 Owned = MapMarkers.FilterByPredicate([OwnerIndex](const FSelvaMapMarker& M) { return M.OwnerIndex == OwnerIndex; }).Num();
	if (Owned >= Max)
	{
		return 0;
	}
	FSelvaMapMarker& Marker = MapMarkers.AddDefaulted_GetRef();
	Marker.Id = NextMarkerId++;
	Marker.Pos = FVector2D(FMath::Clamp(MapPos.X, -20000.0, 20000.0), FMath::Clamp(MapPos.Y, -20000.0, 20000.0));
	Marker.Icon = static_cast<uint8>(Icon) < static_cast<uint8>(ESelvaMarkerIcon::Count) ? Icon : ESelvaMarkerIcon::Pin;
	Marker.OwnerIndex = OwnerIndex;
	ForceNetUpdate();
	UE_LOG(LogSelva, Log, TEXT("[Carte] marqueur %d posé en (%.0f, %.0f), icône %d, joueur %d"), Marker.Id, Marker.Pos.X, Marker.Pos.Y,
		static_cast<int32>(Marker.Icon), OwnerIndex);
	return Marker.Id;
}

bool ASelvaGameState::RemoveMapMarker(int32 MarkerId)
{
	if (!HasAuthority())
	{
		return false;
	}
	const int32 Removed = MapMarkers.RemoveAll([MarkerId](const FSelvaMapMarker& M) { return M.Id == MarkerId; });
	if (Removed > 0)
	{
		ForceNetUpdate();
		UE_LOG(LogSelva, Log, TEXT("[Carte] marqueur %d retiré"), MarkerId);
	}
	return Removed > 0;
}

void ASelvaGameState::RestoreMap(const TArray<FName>& Places, const TArray<FSelvaMapMarker>& Markers)
{
	if (!HasAuthority())
	{
		return;
	}
	// Sauvegardes d'une autre version des données : on ne garde que les lieux connus, sans doublon (sinon le
	// compte « tout est découvert » d'UpdateDiscovery serait faussé et les nouveaux lieux jamais trouvés).
	DiscoveredPlaces.Reset();
	for (const FName& Code : Places)
	{
		if (!Code.IsNone() && FSelvaMapData::Get().FindPoi(Code))
		{
			DiscoveredPlaces.AddUnique(Code);
		}
	}
	MapMarkers = Markers;
	NextMarkerId = 1;
	for (const FSelvaMapMarker& Marker : MapMarkers)
	{
		NextMarkerId = FMath::Max(NextMarkerId, Marker.Id + 1);
	}
	ForceNetUpdate();
}

// --- Horloge -----------------------------------------------------------------------------

double ASelvaGameState::GetClockNow() const
{
	return GetServerWorldTimeSeconds();
}

double ASelvaGameState::GetTotalGameHours() const
{
	if (Clock.bPaused || Clock.CycleSeconds <= 0.f)
	{
		return Clock.GameHours;
	}
	const double Elapsed = FMath::Max(0.0, GetClockNow() - Clock.ServerTime);
	return Clock.GameHours + Elapsed * 24.0 / Clock.CycleSeconds;
}

float ASelvaGameState::GetTimeOfDay() const
{
	const double Hours = FMath::Fmod(GetTotalGameHours(), 24.0);
	return static_cast<float>(Hours < 0.0 ? Hours + 24.0 : Hours);
}

ESelvaDayPhase ASelvaGameState::ComputePhase(float Hour) const
{
	if (Hour >= NightHour || Hour < DawnHour)
	{
		return ESelvaDayPhase::Night;
	}
	if (Hour < DayHour)
	{
		return ESelvaDayPhase::Dawn;
	}
	if (Hour < DuskHour)
	{
		return ESelvaDayPhase::Day;
	}
	return ESelvaDayPhase::Dusk;
}

int32 ASelvaGameState::ComputeDay(double TotalHours) const
{
	// Le jour change à l'aube : la nuit appartient encore au jour qui l'a précédée.
	return FMath::Max(1, 1 + FMath::FloorToInt32((TotalHours - DawnHour) / 24.0));
}

float ASelvaGameState::GetNightAlpha() const
{
	const float Hour = GetTimeOfDay();
	switch (ComputePhase(Hour))
	{
	case ESelvaDayPhase::Night: return 1.f;
	case ESelvaDayPhase::Day:   return 0.f;
	case ESelvaDayPhase::Dawn:  return 1.f - FMath::SmoothStep(DawnHour, DayHour, Hour);
	case ESelvaDayPhase::Dusk:  return FMath::SmoothStep(DuskHour, NightHour, Hour);
	}
	return 0.f;
}

float ASelvaGameState::GetMoonBrightness() const
{
	// Jour 1 : demi-lune croissante, pleine lune vers le jour 3, nouvelle lune vers le jour 7 (lunaison de 8 jours).
	const int32 Day = ComputeDay(GetTotalGameHours());
	const float Cycle = static_cast<float>(FMath::Max(2, MoonCycleDays));
	const float Fraction = FMath::Frac(static_cast<float>(Day - 1) / Cycle + 0.25f);
	return 0.5f - 0.5f * FMath::Cos(2.f * PI * Fraction);
}

float ASelvaGameState::GetNightAggressionMultiplier() const
{
	return 1.f + (FMath::Max(1.f, NightAggression) - 1.f) * GetNightAlpha();
}

FString ASelvaGameState::GetClockText() const
{
	const float Hour = GetTimeOfDay();
	const int32 Minutes = FMath::FloorToInt32(Hour * 60.f);
	return FString::Printf(TEXT("Jour %d · %02d:%02d"), ComputeDay(GetTotalGameHours()), (Minutes / 60) % 24, Minutes % 60);
}

void ASelvaGameState::UpdateClockState(bool bBroadcast)
{
	const ESelvaDayPhase Phase = ComputePhase(GetTimeOfDay());
	if (!bPhaseInitialized)
	{
		CurrentPhase = Phase;
		bPhaseInitialized = true;
	}
	else if (Phase != CurrentPhase)
	{
		CurrentPhase = Phase;
		if (bBroadcast)
		{
			UE_LOG(LogSelva, Log, TEXT("[JourNuit] %s : phase %s"), *GetClockText(), *UEnum::GetDisplayValueAsText(Phase).ToString());
			OnDayPhaseChanged.Broadcast(Phase);
			OnDayPhaseChangedNative.Broadcast(Phase);
		}
	}

	if (HasAuthority())
	{
		const int32 Day = ComputeDay(GetTotalGameHours());
		if (Day != CurrentDay)
		{
			CurrentDay = Day;
			if (bBroadcast)
			{
				BroadcastNewDay();
			}
			else
			{
				LastBroadcastDay = CurrentDay;
			}
		}
	}
}

void ASelvaGameState::BroadcastNewDay()
{
	if (CurrentDay == LastBroadcastDay)
	{
		return;
	}
	LastBroadcastDay = CurrentDay;
	UE_LOG(LogSelva, Log, TEXT("[JourNuit] nouveau jour : %d"), CurrentDay);
	OnNewDay.Broadcast(CurrentDay);
	OnNewDayNative.Broadcast(CurrentDay);
}

void ASelvaGameState::OnRep_CurrentDay()
{
	if (!HasActorBegunPlay())
	{
		LastBroadcastDay = CurrentDay; // valeur initiale à la connexion : pas un « nouveau jour »
		return;
	}
	BroadcastNewDay();
}

void ASelvaGameState::OnRep_Clock()
{
	if (!bClockSynced)
	{
		// Première heure reçue à la connexion : on se cale sans annoncer de changement de phase.
		bClockSynced = true;
		bPhaseInitialized = false;
		UpdateClockState(/*bBroadcast*/ false);
	}
	else if (HasActorBegunPlay())
	{
		UpdateClockState(/*bBroadcast*/ true);
	}
}

// --- Pilotage (serveur) ------------------------------------------------------------------

void ASelvaGameState::SetClockAnchor(double TotalHours, float CycleSeconds, bool bPaused)
{
	if (!HasAuthority())
	{
		return;
	}
	Clock.ServerTime = GetClockNow();
	Clock.GameHours = TotalHours;
	Clock.CycleSeconds = FMath::Max(10.f, CycleSeconds);
	DayNightCycleSeconds = Clock.CycleSeconds; // la viande crue pourrit au bout d'un cycle : même durée que l'horloge
	Clock.bPaused = bPaused;
	ForceNetUpdate();
}

void ASelvaGameState::RestoreClock(double TotalHours, float CycleSeconds, bool bPaused)
{
	if (!HasAuthority())
	{
		return;
	}
	SetClockAnchor(FMath::Max(0.0, TotalHours), CycleSeconds, bPaused);
	CurrentDay = ComputeDay(Clock.GameHours);
	LastBroadcastDay = CurrentDay;
	bClockSynced = true;
	// Le jour est repris tel quel (pas d'événement « nouveau jour ») ; un changement de phase est
	// annoncé, pour que ceux qui suivent les phases (ciel, IA) passent directement à la bonne.
	UpdateClockState(/*bBroadcast*/ true);
	ForceNetUpdate();
}

void ASelvaGameState::AdvanceDay()
{
	if (HasAuthority())
	{
		SkipToHour(WakeUpHour);
	}
}

void ASelvaGameState::SkipToHour(float Hour)
{
	if (!HasAuthority())
	{
		return;
	}
	const double Total = GetTotalGameHours();
	const double Now = FMath::Fmod(Total, 24.0);
	double Delta = FMath::Fmod(static_cast<double>(Hour), 24.0) - Now;
	if (Delta <= 0.01)
	{
		Delta += 24.0;
	}
	SetClockAnchor(Total + Delta, Clock.CycleSeconds, Clock.bPaused);
	UpdateClockState(/*bBroadcast*/ true);
}

void ASelvaGameState::SetCycleSeconds(float Seconds)
{
	if (HasAuthority())
	{
		SetClockAnchor(GetTotalGameHours(), Seconds, Clock.bPaused);
	}
}

void ASelvaGameState::SetClockPaused(bool bPaused)
{
	if (HasAuthority())
	{
		SetClockAnchor(GetTotalGameHours(), Clock.CycleSeconds, bPaused);
	}
}

bool ASelvaGameState::HandleDebugCommand(const TArray<FString>& Parts)
{
	// Selva time               -> affiche l'heure
	// Selva time 22 | 22:30    -> avance jusqu'à cette heure
	// Selva time night | day | skip (sommeil jusqu'au réveil)
	// Selva time len 300       -> cycle complet de 300 s
	// Selva time pause | play
	if (Parts.Num() >= 3 && Parts[0] == TEXT("caveev"))
	{
		for (TActorIterator<ASelvaDayNightCycle> It(GetWorld()); It; ++It)
		{
			It->SetCaveExposure(FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]), Parts.Num() > 3 ? FCString::Atof(*Parts[3]) : -1.f);
			UE_LOG(LogSelva, Log, TEXT("[Test] exposition de grotte : %s à %s EV"), *Parts[1], *Parts[2]);
		}
		return true;
	}
	if (!Parts.IsEmpty() && Parts[0] == TEXT("maptest"))
	{
		RunMapTest();
		return true;
	}
	// Selva nuit <expo min EV> [expo max EV] [ciel x] [pleine lune lux] [sans lune] : réglage de la nuit à chaud, pour les essais
	// (ex. « Selva nuit 0.5 2 1 0.5 0.2 » ; plus haut = plus noir). Les valeurs absentes gardent la leur.
	if (!Parts.IsEmpty() && Parts[0] == TEXT("nuit") && HasAuthority())
	{
		TArray<float> Values;
		for (int32 i = 1; i < Parts.Num() && i <= 5; ++i)
		{
			Values.Add(FCString::Atof(*Parts[i]));
		}
		int32 Count = 0;
		for (TActorIterator<ASelvaDayNightCycle> It(GetWorld()); It; ++It)
		{
			It->SetNightTuning(Values);
			++Count;
		}
		UE_LOG(LogSelva, Log, TEXT("[JourNuit] Selva nuit : %d valeur(s) sur %d cycle(s)"), Values.Num(), Count);
		return true;
	}
	if (Parts.IsEmpty() || Parts[0] != TEXT("time") || !HasAuthority())
	{
		return false;
	}
	const FString Arg = Parts.Num() > 1 ? Parts[1].ToLower() : FString();
	if (Arg == TEXT("len") && Parts.Num() > 2)
	{
		SetCycleSeconds(FCString::Atof(*Parts[2]));
	}
	else if (Arg == TEXT("pause"))
	{
		SetClockPaused(true);
	}
	else if (Arg == TEXT("play"))
	{
		SetClockPaused(false);
	}
	else if (Arg == TEXT("night"))
	{
		SkipToHour(NightHour + 1.f);
	}
	else if (Arg == TEXT("day"))
	{
		SkipToHour(12.f);
	}
	else if (Arg == TEXT("skip"))
	{
		AdvanceDay();
	}
	else if (!Arg.IsEmpty())
	{
		FString HoursText = Arg, MinutesText;
		float Hour = 0.f;
		if (Arg.Split(TEXT(":"), &HoursText, &MinutesText))
		{
			Hour = FCString::Atof(*HoursText) + FCString::Atof(*MinutesText) / 60.f;
		}
		else
		{
			Hour = FCString::Atof(*Arg);
		}
		SkipToHour(Hour);
	}
	UE_LOG(LogSelva, Log, TEXT("[JourNuit] %s, phase %s, nuit %.2f, lune %.2f, cycle %.0f s%s"),
		*GetClockText(), *UEnum::GetDisplayValueAsText(CurrentPhase).ToString(), GetNightAlpha(), GetMoonBrightness(),
		Clock.CycleSeconds, Clock.bPaused ? TEXT(" (en pause)") : TEXT(""));
	return true;
}

void ASelvaGameState::RunMapTest()
{
	// Selva maptest : repère carte GPS <-> monde, par niveau (sans écran, aucune carte à charger).
	int32 Passed = 0, Failed = 0;
	auto Check = [&Passed, &Failed](bool bOk, const FString& What)
	{
		(bOk ? Passed : Failed)++;
		UE_LOG(LogSelva, Log, TEXT("[Test] %s %s"), bOk ? TEXT("OK    ") : TEXT("ÉCHEC "), *What);
	};
	const USelvaMapSettings* Settings = USelvaMapSettings::Get();
	const FSelvaMapData& Data = FSelvaMapData::Get();
	Check(Data.IsLoaded() && Data.Coast.Points.Num() > 10 && Data.Pois.Num() > 0, FString::Printf(TEXT("données chargées (%s, %d points de côte, %d lieux)"),
		*Settings->DataFile, Data.Coast.Points.Num(), Data.Pois.Num()));

	const FSelvaMapCalibration Ile = Settings->GetCalibrationForMap(TEXT("L_Ile"));
	const FSelvaMapCalibration IlePath = Settings->GetCalibrationForMap(TEXT("/Game/Maps/L_Ile"));
	const FSelvaMapCalibration IlePie = Settings->GetCalibrationForMap(UWorld::RemovePIEPrefix(TEXT("UEDPIE_0_L_Ile")));
	const FSelvaMapCalibration Sandbox = Settings->GetCalibrationForMap(TEXT("L_Sandbox"));
	const FSelvaMapCalibration Other = Settings->GetCalibrationForMap(TEXT("L_Inconnue"));
	Check(Ile.Map == TEXT("L_Ile") && IlePath.Map == TEXT("L_Ile") && IlePie.Map == TEXT("L_Ile"), TEXT("L_Ile trouvé (nom court, chemin, préfixe PIE)"));
	Check(Sandbox.Map == TEXT("L_Sandbox") && Sandbox.WorldToMap(FVector::ZeroVector).IsNearlyZero(0.01), TEXT("L_Sandbox : centre du monde = point de départ"));
	Check(Other.Map.IsEmpty() && Other.WorldOrigin.Equals(Settings->WorldOrigin) && FMath::IsNearlyEqual(Other.CmPerMapMeter, Settings->CmPerMapMeter),
		TEXT("niveau inconnu : repère par défaut"));

	// Aller-retour carte -> monde -> carte, et orientation : Nord = -Y, Est = +X (monde et carte).
	for (const FSelvaMapCalibration& C : { Ile, Sandbox })
	{
		const FVector2D P(-1234.5f, 678.9f);
		Check(C.WorldToMap(C.MapToWorld(P)).Equals(P, 0.01), FString::Printf(TEXT("%s : aller-retour carte/monde"), *C.Map));
		const FVector O = C.MapToWorld(FVector2D::ZeroVector);
		const FVector2D North = C.WorldToMap(O + FVector(0.f, -100000.f, 0.f));
		const FVector2D East = C.WorldToMap(O + FVector(100000.f, 0.f, 0.f));
		Check(North.Y < -900.f && FMath::Abs(North.X) < 1.f && East.X > 900.f && FMath::Abs(East.Y) < 1.f,
			FString::Printf(TEXT("%s : 1 km au nord (-Y) -> (%.0f ; %.0f), 1 km à l'est (+X) -> (%.0f ; %.0f)"), *C.Map, North.X, North.Y, East.X, East.Y));
		Check(FMath::IsNearlyEqual(C.WorldYawToMapAngle(-90.f), -UE_HALF_PI, 0.001f), FString::Printf(TEXT("%s : face au nord (lacet -90) = haut de l'écran"), *C.Map));
	}

	// L_Ile : Landscape de 7112 x 5080 m centré sur l'origine du monde (Tools/Ile/ile_meta.json).
	// Ses coins en UV de l'emprise des données : nord-ouest < 0, sud-est > 1 ; l'île des données tient dans le Landscape.
	if (Data.IsLoaded() && Data.Bounds.bIsValid)
	{
		const FVector2D BMin = Data.Bounds.Min, BSize = Data.Bounds.GetSize();
		auto UV = [&](const FVector& World) { return (Ile.WorldToMap(World) - BMin) / BSize; };
		const FVector2D NW = UV(FVector(-355600.f, -254000.f, 0.f));
		const FVector2D SE = UV(FVector(355600.f, 254000.f, 0.f));
		const FVector2D NE = UV(FVector(355600.f, -254000.f, 0.f));
		Check(NW.X < 0.f && NW.Y < 0.f && SE.X > 1.f && SE.Y > 1.f && NE.X > 1.f && NE.Y < 0.f,
			FString::Printf(TEXT("L_Ile : coins du monde en UV NO (%.2f ; %.2f), NE (%.2f ; %.2f), SE (%.2f ; %.2f)"), NW.X, NW.Y, NE.X, NE.Y, SE.X, SE.Y));
		const FVector Center = Ile.MapToWorld(Data.Bounds.GetCenter());
		Check(FVector2D(Center).Size() < 15000.f, FString::Printf(TEXT("L_Ile : centre de l'île des données à %.0f m du centre du monde"), FVector2D(Center).Size() / 100.f));
		const FVector Min = Ile.MapToWorld(BMin), Max = Ile.MapToWorld(Data.Bounds.Max);
		Check(Min.X > -355600.f && Min.Y > -254000.f && Max.X < 355600.f && Max.Y < 254000.f,
			FString::Printf(TEXT("L_Ile : île des données dans le Landscape (%.0f..%.0f m, %.0f..%.0f m)"), Min.X / 100.f, Max.X / 100.f, Min.Y / 100.f, Max.Y / 100.f));
		// Barque du monde (repère de ile_meta.json) : sur la côte est, au sud de l'île des données.
		const FVector2D Boat = UV(FVector(242570.f, 118180.f, 0.f));
		Check(Boat.X > 0.85f && Boat.X < 1.05f && Boat.Y > 0.6f && Boat.Y < 1.05f, FString::Printf(TEXT("L_Ile : barque en UV (%.2f ; %.2f), côte sud-est"), Boat.X, Boat.Y));
	}

	// Lieux de la zone de départ (×2) : à moins de 20 m de leur repère du monde (Tools/Ile/ile_meta.json, écrit par
	// gen_relief.py), une fois passés dans le repère de L_Ile.
	{
		FString MetaText;
		TSharedPtr<FJsonObject> Meta;
		const FString MetaPath = FPaths::ProjectDir() / TEXT("Tools/Ile/ile_meta.json");
		const bool bMeta = FFileHelper::LoadFileToString(MetaText, *MetaPath) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(MetaText), Meta) && Meta.IsValid();
		Check(bMeta, TEXT("repères du départ lus (Tools/Ile/ile_meta.json)"));
		const TSharedPtr<FJsonObject>* Marks = nullptr;
		if (bMeta && Data.IsLoaded() && Meta->TryGetObjectField(TEXT("reperes"), Marks))
		{
			auto RefOnMap = [&](const TArray<TSharedPtr<FJsonValue>>& Values, FVector2D& Out)
			{
				if (Values.Num() < 2)
				{
					return false;
				}
				Out = Ile.WorldToMap(FVector(Values[0]->AsNumber() * 100.0, Values[1]->AsNumber() * 100.0, 0.0));
				return true;
			};
			auto Mark = [&](const TCHAR* Name, FVector2D& Out)
			{
				const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
				return (*Marks)->TryGetArrayField(Name, Values) && RefOnMap(*Values, Out);
			};
			auto NearestLine = [&](const FVector2D& P)
			{
				double Best = TNumericLimits<double>::Max();
				for (const FSelvaMapLine& L : Data.Lines)
				{
					for (int32 i = 0; i + 1 < L.Points.Num(); ++i)
					{
						Best = FMath::Min(Best, FMath::Sqrt(FMath::PointDistToSegmentSquared(FVector(P, 0.0), FVector(L.Points[i], 0.0), FVector(L.Points[i + 1], 0.0))));
					}
				}
				return Best;
			};
			const TPair<const TCHAR*, const TCHAR*> PoiRefs[] = { { TEXT("G1"), TEXT("porche_g1") }, { TEXT("13"), TEXT("bassin") } };
			for (const TPair<const TCHAR*, const TCHAR*>& Ref : PoiRefs)
			{
				FVector2D World;
				const FSelvaMapPoi* Poi = Data.FindPoi(FName(Ref.Key));
				const double Dist = Poi && Mark(Ref.Value, World) ? FVector2D::Distance(Poi->Pos, World) : -1.0;
				Check(Dist >= 0.0 && Dist <= 20.0, FString::Printf(TEXT("lieu %s à %.0f m du repère %s"), Ref.Key, Dist, Ref.Value));
			}
			// Tracés : ruisseau (haut de la cascade, pont-tronc, embouchure), sentiers (départ du joueur, clairière).
			for (const TCHAR* Name : { TEXT("cascade_haut"), TEXT("pont_tronc"), TEXT("embouchure"), TEXT("clairiere"), TEXT("porche_g1") })
			{
				FVector2D World;
				const double Dist = Mark(Name, World) ? NearestLine(World) : -1.0;
				Check(Dist >= 0.0 && Dist <= 20.0, FString::Printf(TEXT("tracé à %.0f m du repère %s"), Dist, Name));
			}
			// Barque échouée (14) et clairière du départ (15) : sur leur repère, et découvertes en s'en approchant.
			const float Radius = Settings->DiscoveryRadius;
			const TPair<const TCHAR*, const TCHAR*> StartPlaces[] = { { TEXT("14"), TEXT("barque") }, { TEXT("15"), TEXT("clairiere") } };
			for (const TPair<const TCHAR*, const TCHAR*>& Ref : StartPlaces)
			{
				FVector2D World;
				const FSelvaMapPoi* Poi = Data.FindPoi(FName(Ref.Key));
				const double Dist = Poi && Mark(Ref.Value, World) ? FVector2D::Distance(Poi->Pos, World) : -1.0;
				Check(Poi && Poi->Kind == ESelvaPoiKind::Place && Dist >= 0.0 && Dist <= 20.0,
					FString::Printf(TEXT("lieu %s « %s » à %.0f m du repère %s"), Ref.Key, Poi ? *Poi->Label : TEXT("absent"), Dist, Ref.Value));
				Check(Dist >= 0.0 && Dist < Radius, FString::Printf(TEXT("lieu %s : découvert depuis son repère (rayon %.0f m)"), Ref.Key, Radius));
			}
			const TArray<TSharedPtr<FJsonValue>>* Start = nullptr;
			FVector2D StartOnMap;
			const double StartDist = Meta->TryGetArrayField(TEXT("depart_joueur"), Start) && RefOnMap(*Start, StartOnMap) ? NearestLine(StartOnMap) : -1.0;
			Check(StartDist >= 0.0 && StartDist <= 20.0, FString::Printf(TEXT("sentiers partant du départ du joueur (%.0f m)"), StartDist));
		}
	}

	// Découverte et anciennes sauvegardes : une liste sans 14/15 (et avec un code inconnu, en double) se recharge,
	// puis 14 et 15 se découvrent ; l'état de la partie est remis comme avant.
	if (HasAuthority() && Data.IsLoaded())
	{
		const TArray<FName> SavedPlaces = DiscoveredPlaces;
		const TArray<FSelvaMapMarker> SavedMarkers = MapMarkers;
		const int32 SavedNextId = NextMarkerId;
		RestoreMap({ FName(TEXT("1")), FName(TEXT("99")), FName(TEXT("1")) }, MapMarkers);
		Check(DiscoveredPlaces.Num() == 1 && DiscoveredPlaces[0] == FName(TEXT("1")), TEXT("ancienne sauvegarde : lieux inconnus et doublons écartés"));
		Check(!IsPlaceDiscovered(TEXT("14")) && !IsPlaceDiscovered(TEXT("15")), TEXT("ancienne sauvegarde : barque et clairière encore à découvrir"));
		const bool bBoat = DiscoverPlace(TEXT("14"), TEXT("maptest"));
		const bool bClearing = DiscoverPlace(TEXT("15"), TEXT("maptest"));
		Check(bBoat && bClearing && IsPlaceDiscovered(TEXT("14")) && IsPlaceDiscovered(TEXT("15")), TEXT("barque et clairière découvertes"));
		Check(!DiscoverPlace(TEXT("99")) && !DiscoverPlace(TEXT("14")), TEXT("code inconnu ou déjà découvert : refusé"));
		DiscoveredPlaces = SavedPlaces;
		MapMarkers = SavedMarkers;
		NextMarkerId = SavedNextId;
		ForceNetUpdate();
	}

	const FSelvaMapCalibration Here = USelvaMapSettings::GetCalibration(this);
	UE_LOG(LogSelva, Log, TEXT("[Test] niveau courant %s : repère %s, origine (%.0f ; %.0f) cm, %.1f cm/m"), *UWorld::RemovePIEPrefix(GetWorld()->GetMapName()),
		Here.Map.IsEmpty() ? TEXT("par défaut") : *Here.Map, Here.WorldOrigin.X, Here.WorldOrigin.Y, Here.CmPerMapMeter);
	UE_LOG(LogSelva, Log, TEXT("[Test] maptest terminé : %d OK, %d échec(s)"), Passed, Failed);
}
