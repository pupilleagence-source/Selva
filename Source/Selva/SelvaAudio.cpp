// Selva - son : registre, lecture, ambiances, pas, voix des créatures, musique. Voir SelvaAudio.h.

#include "SelvaAudio.h"

#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/DamageEvents.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Landscape.h"
#include "Misc/ConfigCacheIni.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "Sound/ReverbEffect.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundWave.h"
#include "TimerManager.h"
#include "UObject/UObjectIterator.h"

#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaAnimal.h"
#include "SelvaBuildSite.h"
#include "SelvaCave.h"
#include "SelvaCharacter.h"
#include "SelvaEnemyArchetype.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaGameState.h"
#include "SelvaHealthComponent.h"
#include "SelvaPlayerController.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaTree.h"

namespace
{
	// Clés que le code joue : soundtest vérifie qu'elles sont toutes dans le registre.
	const TCHAR* GRequiredKeys[] = {
		TEXT("Amb.JungleJour"), TEXT("Amb.JungleNuit"), TEXT("Amb.PluieLegere"), TEXT("Amb.PluieForte"), TEXT("Amb.PluieAbri"),
		TEXT("Amb.Vent"), TEXT("Amb.Grotte"), TEXT("Amb.Riviere"), TEXT("Amb.Cascade"), TEXT("Amb.Feu"), TEXT("Amb.Goutte"), TEXT("Amb.OiseauJour"),
		TEXT("Amb.Mer"), TEXT("Amb.Rapides"), TEXT("Amb.Grenouille"), TEXT("Amb.Craquement"), TEXT("Amb.SingeLointain"),
		TEXT("Pas.Terre"), TEXT("Pas.Herbe"), TEXT("Pas.Boue"), TEXT("Pas.Eau"), TEXT("Pas.Roche"), TEXT("Pas.Bois"), TEXT("Pas.Sable"),
		TEXT("Pas.Saut"), TEXT("Pas.Atterrissage"), TEXT("Veg.Feuillage"), TEXT("Veg.Herbe"), TEXT("Veg.Branches"),
		TEXT("Arbre.Hache"), TEXT("Arbre.Craque"), TEXT("Arbre.Chute"), TEXT("Arbre.Impact"), TEXT("Buche.Ramasse"), TEXT("Buche.Pose"),
		TEXT("Constr.Plan"), TEXT("Constr.Depot"), TEXT("Constr.Piece"), TEXT("Constr.Fini"), TEXT("Constr.Annule"),
		TEXT("Craft.Fabrique"), TEXT("Manger"), TEXT("Boire"), TEXT("Cuisson"), TEXT("Feu.Allume"), TEXT("Objet.Ramasse"),
		TEXT("Sac.Ouvre"), TEXT("Sac.Ferme"), TEXT("UI.Clic"), TEXT("UI.Survol"), TEXT("UI.Ouvre"), TEXT("UI.Carte"), TEXT("UI.Refus"),
		TEXT("Melee.Swing"), TEXT("Melee.SwingLourd"), TEXT("Impact.Chair"), TEXT("Impact.Bois"), TEXT("Impact.Pierre"),
		TEXT("Melee.Blocage"), TEXT("Melee.GardeBrisee"), TEXT("Esquive"),
		TEXT("Pistolet.Tir"), TEXT("M4.Tir"), TEXT("Sniper.Tir"), TEXT("Arme.Queue"), TEXT("Arme.Recharge"), TEXT("Arme.Vide"),
		TEXT("Arc.Bande"), TEXT("Arc.Relache"), TEXT("Fleche.Impact"), TEXT("Harpon.Tir"),
		TEXT("LanceFlammes.Allume"), TEXT("LanceFlammes.Boucle"), TEXT("LanceFlammes.Eteint"),
		TEXT("Joueur.Douleur"), TEXT("Joueur.Mort"),
		TEXT("Animal.Ara"), TEXT("Animal.Toucan"), TEXT("Animal.OiseauNuit"),
		TEXT("Mutant.Souffle"), TEXT("Mutant.Chuchote"), TEXT("Mutant.Rire"), TEXT("Mutant.Os"), TEXT("Mutant.Gargouille"),
		TEXT("Mutant.PasRapides"), TEXT("Mutant.Alerte"), TEXT("Mutant.Attaque"), TEXT("Mutant.Douleur"), TEXT("Mutant.Mort"), TEXT("Mutant.Granulaire"),
		TEXT("Mus.Decouverte"), TEXT("Mus.Danger"), TEXT("Mus.Combat"), TEXT("Mus.Tension"), TEXT("Mus.Mort"), TEXT("Mus.Construit"),
	};

	const TCHAR* GSpeciesNames[] = { TEXT("Capybara"), TEXT("Peccary"), TEXT("Deer"), TEXT("Tapir"), TEXT("Caiman"), TEXT("Jaguar"), TEXT("Monkey"), TEXT("Snake") };

	FName AnimalKey(ESelvaAnimalSpecies Species, const TCHAR* Kind)
	{
		return SelvaSound::AnimalKey(Species, Kind);
	}

	bool ContainsAny(const FString& Text, std::initializer_list<const TCHAR*> Words)
	{
		for (const TCHAR* Word : Words)
		{
			if (Text.Contains(Word))
			{
				return true;
			}
		}
		return false;
	}

	// Lieux de l'île (Tools/Ile/ile_meta.json, en mètres) : la cascade et la rivière du départ.
	TArray<FSelvaMapEmitter> DefaultMapEmitters()
	{
		TArray<FSelvaMapEmitter> Out;
		auto Add = [&Out](const TCHAR* Map, const TCHAR* Key, const FVector& Meters, float Volume)
		{
			FSelvaMapEmitter E;
			E.Map = Map; E.Key = Key; E.Location = Meters * 100.f; E.Volume = Volume;
			Out.Add(E);
		};
		Add(TEXT("L_Ile"), TEXT("Amb.Cascade"), FVector(2245.f, 540.f, 12.f), 1.f);  // entre le haut de la cascade et le bassin
		Add(TEXT("L_Ile"), TEXT("Amb.Rapides"), FVector(2264.3f, 562.4f, 6.f), 0.8f); // bassin : eau brassée au pied de la chute (Rain Forest Pack)
		Add(TEXT("L_Ile"), TEXT("Amb.Rapides"), FVector(2300.f, 700.f, 5.f), 0.5f);   // sortie du bassin
		Add(TEXT("L_Ile"), TEXT("Amb.Riviere"), FVector(2340.8f, 863.2f, 5.f), 0.9f); // pont-tronc
		Add(TEXT("L_Ile"), TEXT("Amb.Riviere"), FVector(2460.f, 970.f, 2.f), 0.8f);   // entre le pont et l'embouchure
		Add(TEXT("L_Ile"), TEXT("Amb.Riviere"), FVector(2583.3f, 1080.1f, 0.f), 0.7f); // embouchure
		return Out;
	}
}

// ---------------------------------------------------------------------------------------------
// Fonctions libres
// ---------------------------------------------------------------------------------------------

bool SelvaSound::IsLocal(const APawn* Pawn)
{
	return Pawn && Pawn->IsLocallyControlled();
}

FName SelvaSound::AnimalKey(ESelvaAnimalSpecies Species, const TCHAR* Kind)
{
	const int32 Index = FMath::Clamp(static_cast<int32>(Species), 0, static_cast<int32>(UE_ARRAY_COUNT(GSpeciesNames)) - 1);
	return FName(*FString::Printf(TEXT("Animal.%s.%s"), GSpeciesNames[Index], Kind));
}

FName SelvaSound::ImpactKeyFor(const AActor* Target, const UPrimitiveComponent* Component, FName Default)
{
	if (!Target)
	{
		return Default;
	}
	if (Target->IsA<APawn>())
	{
		return TEXT("Impact.Chair");
	}
	if (Target->IsA<ASelvaTree>() || Target->IsA<ASelvaBuildSite>())
	{
		return TEXT("Impact.Bois");
	}
	FString Name = GetNameSafe(Target);
	if (const UStaticMeshComponent* SM = Cast<UStaticMeshComponent>(Component))
	{
		Name += TEXT(" ") + GetNameSafe(SM->GetStaticMesh());
	}
	Name = Name.ToLower();
	if (ContainsAny(Name, { TEXT("rock"), TEXT("roche"), TEXT("cliff"), TEXT("falaise"), TEXT("stone"), TEXT("pierre"), TEXT("landscape"), TEXT("granite") }))
	{
		return TEXT("Impact.Pierre");
	}
	if (ContainsAny(Name, { TEXT("tree"), TEXT("arbre"), TEXT("wood"), TEXT("bois"), TEXT("log"), TEXT("dummy"), TEXT("mannequin") }))
	{
		return TEXT("Impact.Bois");
	}
	return Default;
}

UAudioComponent* SelvaSound::PlayAt(const UObject* WorldContext, FName Key, const FVector& Location, float VolumeMul, float PitchMul)
{
	USelvaAudioSubsystem* Audio = USelvaAudioSubsystem::Get(WorldContext);
	if (!Audio)
	{
		return nullptr;
	}
	Audio->NoteRequest(Key);
	if (!Audio->CanPlay())
	{
		return nullptr;
	}
	float Volume = 1.f, Pitch = 1.f;
	USoundBase* Sound = Audio->Pick(Key, Volume, Pitch);
	if (!Sound)
	{
		return nullptr;
	}
	const FSelvaResolvedSound* Entry = Audio->Find(Key);
	if (Entry && Entry->bLoop)
	{
		return UGameplayStatics::SpawnSoundAtLocation(WorldContext, Sound, Location, FRotator::ZeroRotator, Volume * VolumeMul, Pitch * PitchMul);
	}
	UGameplayStatics::PlaySoundAtLocation(WorldContext, Sound, Location, Volume * VolumeMul, Pitch * PitchMul);
	return nullptr;
}

UAudioComponent* SelvaSound::Play2D(const UObject* WorldContext, FName Key, float VolumeMul)
{
	USelvaAudioSubsystem* Audio = USelvaAudioSubsystem::Get(WorldContext);
	if (!Audio)
	{
		return nullptr;
	}
	Audio->NoteRequest(Key);
	if (!Audio->CanPlay())
	{
		return nullptr;
	}
	float Volume = 1.f, Pitch = 1.f;
	USoundBase* Sound = Audio->Pick(Key, Volume, Pitch);
	if (!Sound)
	{
		return nullptr;
	}
	return UGameplayStatics::SpawnSound2D(WorldContext, Sound, Volume * VolumeMul, Pitch);
}

UAudioComponent* SelvaSound::Attach(USceneComponent* To, FName Key, float VolumeMul, bool bAutoDestroy)
{
	USelvaAudioSubsystem* Audio = To ? USelvaAudioSubsystem::Get(To) : nullptr;
	if (!Audio)
	{
		return nullptr;
	}
	Audio->NoteRequest(Key);
	if (!Audio->CanPlay())
	{
		return nullptr;
	}
	float Volume = 1.f, Pitch = 1.f;
	USoundBase* Sound = Audio->Pick(Key, Volume, Pitch);
	if (!Sound)
	{
		return nullptr;
	}
	return UGameplayStatics::SpawnSoundAttached(Sound, To, NAME_None, FVector::ZeroVector, EAttachLocation::KeepRelativeOffset,
		false, Volume * VolumeMul, Pitch, 0.f, nullptr, nullptr, bAutoDestroy);
}

void SelvaSound::PlayAtAll(const UObject* WorldContext, FName Key, const FVector& Location, const APawn* PredictedBy, float VolumeMul)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	if (World->GetNetMode() != NM_Client)
	{
		if (ASelvaGameState* GS = ASelvaGameState::Get(WorldContext))
		{
			GS->Multicast_SelvaSound(Key, Location, const_cast<APawn*>(PredictedBy), VolumeMul);
			return;
		}
	}
	// Client (ou pas de GameState) : lecture locale seulement.
	PlayAt(WorldContext, Key, Location, VolumeMul);
}

// ---------------------------------------------------------------------------------------------
// Émetteur placé
// ---------------------------------------------------------------------------------------------

ASelvaSoundEmitter::ASelvaSoundEmitter()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	Audio = CreateDefaultSubobject<UAudioComponent>(TEXT("Audio"));
	Audio->bAutoActivate = false;
	RootComponent = Audio;
}

void ASelvaSoundEmitter::BeginPlay()
{
	Super::BeginPlay();
	USelvaAudioSubsystem* Sub = USelvaAudioSubsystem::Get(this);
	if (!Sub)
	{
		return;
	}
	Sub->NoteRequest(Key);
	float V = 1.f, P = 1.f;
	if (USoundBase* Sound = Sub->CanPlay() ? Sub->Pick(Key, V, P) : nullptr)
	{
		Audio->SetSound(Sound);
		Audio->SetVolumeMultiplier(V * Volume);
		Audio->SetPitchMultiplier(P);
		// Départ décalé : deux rivières voisines ne bouclent pas en phase.
		Audio->Play(FMath::FRandRange(0.f, 8.f));
	}
}

// ---------------------------------------------------------------------------------------------
// Sous-système
// ---------------------------------------------------------------------------------------------

USelvaAudioSubsystem* USelvaAudioSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<USelvaAudioSubsystem>() : nullptr;
}

bool USelvaAudioSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId USelvaAudioSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USelvaAudioSubsystem, STATGROUP_Tickables);
}

void USelvaAudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	for (int32 Index = 0; Index < static_cast<int32>(ESelvaSoundCategory::Count); ++Index)
	{
		float Value = Volumes[Index];
		if (GConfig && GConfig->GetFloat(TEXT("SelvaAudio"), GetCategoryName(static_cast<ESelvaSoundCategory>(Index)), Value, GGameUserSettingsIni))
		{
			Volumes[Index] = FMath::Clamp(Value, 0.f, 1.f);
		}
	}
}

void USelvaAudioSubsystem::Deinitialize()
{
	for (FSelvaAudioLayer& L : Layers)
	{
		if (UAudioComponent* Comp = L.Comp.Get())
		{
			Comp->Stop();
		}
	}
	Layers.Reset();
	Super::Deinitialize();
}

void USelvaAudioSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	BeginPlayTime = InWorld.GetTimeSeconds();
	if (InWorld.GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	LoadRegistry();
	ApplyVolumes();
	SpawnMapEmitters();
}

bool USelvaAudioSubsystem::CanPlay() const
{
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return false;
	}
	return World->GetAudioDevice().IsValid();
}

void USelvaAudioSubsystem::LoadRegistry()
{
	if (bRegistryLoaded)
	{
		return;
	}
	bRegistryLoaded = true;
	const UDataTable* Table = USelvaAudioSettings::Get()->Registry.LoadSynchronous();
	if (!Table)
	{
		UE_LOG(LogSelva, Warning, TEXT("[Son] registre introuvable (%s) : aucun son"), *USelvaAudioSettings::Get()->Registry.ToString());
		return;
	}
	int32 Missing = 0;
	for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
	{
		const FSelvaSoundRow* Row = reinterpret_cast<const FSelvaSoundRow*>(Pair.Value);
		FSelvaResolvedSound& Out = Registry.Add(Pair.Key);
		Out.Volume = Row->Volume;
		Out.PitchMin = Row->PitchMin;
		Out.PitchMax = FMath::Max(Row->PitchMin, Row->PitchMax);
		Out.bLoop = Row->bLoop;
		Out.bProvisoire = Row->bProvisoire;
		Out.Category = Row->Category;
		for (const TSoftObjectPtr<USoundBase>& Soft : Row->Sounds)
		{
			if (USoundBase* Sound = Soft.LoadSynchronous())
			{
				Out.Sounds.Add(Sound);
			}
			else
			{
				++Missing;
			}
		}
	}
	UE_LOG(LogSelva, Log, TEXT("[Son] registre chargé : %d clés, %d son(s) introuvable(s)"), Registry.Num(), Missing);
}

const FSelvaResolvedSound* USelvaAudioSubsystem::Find(FName Key) const
{
	return Registry.Find(Key);
}

USoundBase* USelvaAudioSubsystem::Pick(FName Key, float& OutVolume, float& OutPitch)
{
	FSelvaResolvedSound* Entry = Registry.Find(Key);
	if (!Entry || Entry->Sounds.Num() == 0)
	{
		UE_LOG(LogSelva, Verbose, TEXT("[Son] clé inconnue : %s"), *Key.ToString());
		return nullptr;
	}
	// Jamais une des deux dernières variantes (s'il y en a au moins trois), jamais la dernière (s'il y en a deux).
	const int32 Count = Entry->Sounds.Num();
	int32 Index = FMath::RandRange(0, Count - 1);
	for (int32 Try = 0; Try < 8 && Count > 1 && (Index == Entry->LastIndex || (Count > 2 && Index == Entry->PrevIndex)); ++Try)
	{
		Index = FMath::RandRange(0, Count - 1);
	}
	if (Count > 1 && Index == Entry->LastIndex)
	{
		Index = (Index + 1) % Count;
	}
	Entry->PrevIndex = Entry->LastIndex;
	Entry->LastIndex = Index;
	// Sons ponctuels : léger écart de volume en plus de la hauteur (pas, impacts, oiseaux : pas deux coups identiques).
	OutVolume = Entry->Volume * (Entry->bLoop ? 1.f : FMath::FRandRange(0.85f, 1.f));
	OutPitch = FMath::FRandRange(Entry->PitchMin, Entry->PitchMax);
	return Entry->Sounds[Index];
}

void USelvaAudioSubsystem::NoteRequest(FName Key)
{
	++RequestCounts.FindOrAdd(Key);
}

const TCHAR* USelvaAudioSubsystem::GetCategoryName(ESelvaSoundCategory Category)
{
	switch (Category)
	{
	case ESelvaSoundCategory::Master: return TEXT("Master");
	case ESelvaSoundCategory::SFX: return TEXT("SFX");
	case ESelvaSoundCategory::Ambiance: return TEXT("Ambiance");
	case ESelvaSoundCategory::Musique: return TEXT("Musique");
	case ESelvaSoundCategory::Voix: return TEXT("Voix");
	case ESelvaSoundCategory::UI: return TEXT("UI");
	default: return TEXT("?");
	}
}

void USelvaAudioSubsystem::SetCategoryVolume(ESelvaSoundCategory Category, float Value, bool bSave)
{
	const int32 Index = static_cast<int32>(Category);
	if (Index < 0 || Index >= static_cast<int32>(ESelvaSoundCategory::Count))
	{
		return;
	}
	Volumes[Index] = FMath::Clamp(Value, 0.f, 1.f);
	if (bSave && GConfig)
	{
		GConfig->SetFloat(TEXT("SelvaAudio"), GetCategoryName(Category), Volumes[Index], GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
	ApplyVolumes();
}

void USelvaAudioSubsystem::ApplyVolumes()
{
	UWorld* World = GetWorld();
	if (!World || !CanPlay())
	{
		return;
	}
	USoundMix* Mix = USelvaAudioSettings::Get()->VolumeMix.LoadSynchronous();
	if (!Mix)
	{
		return;
	}
	const FString& Folder = USelvaAudioSettings::Get()->ClassFolder;
	for (int32 Index = 0; Index < static_cast<int32>(ESelvaSoundCategory::Count); ++Index)
	{
		const FString Name = FString::Printf(TEXT("SC_%s"), GetCategoryName(static_cast<ESelvaSoundCategory>(Index)));
		if (USoundClass* Class = LoadObject<USoundClass>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), *Folder, *Name, *Name)))
		{
			UGameplayStatics::SetSoundMixClassOverride(World, Mix, Class, Volumes[Index], 1.f, 0.2f, true);
		}
	}
	UGameplayStatics::PushSoundMixModifier(World, Mix);
}

void USelvaAudioSubsystem::SpawnMapEmitters()
{
	UWorld* World = GetWorld();
	const FString MapName = UGameplayStatics::GetCurrentLevelName(World, true);
	TArray<FSelvaMapEmitter> All = DefaultMapEmitters();
	All.Append(USelvaAudioSettings::Get()->MapEmitters);
	int32 Count = 0;
	for (const FSelvaMapEmitter& E : All)
	{
		if (!MapName.Equals(E.Map, ESearchCase::IgnoreCase))
		{
			continue;
		}
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.bDeferConstruction = true;
		if (ASelvaSoundEmitter* Emitter = World->SpawnActor<ASelvaSoundEmitter>(E.Location, FRotator::ZeroRotator, Params))
		{
			Emitter->Key = E.Key;
			Emitter->Volume = E.Volume;
			Emitter->FinishSpawning(FTransform(E.Location));
			++Count;
		}
	}
	if (Count > 0)
	{
		UE_LOG(LogSelva, Log, TEXT("[Son] %d émetteur(s) posé(s) sur %s"), Count, *MapName);
	}
}

void USelvaAudioSubsystem::RegisterVoiceProvider(UObject* Provider)
{
	if (Provider && Provider->GetClass()->ImplementsInterface(USelvaVoiceProvider::StaticClass()))
	{
		VoiceProviders.AddUnique(Provider);
	}
}

USoundBase* USelvaAudioSubsystem::GetVoiceLine(FName Context, int32 SurvivorIndex) const
{
	for (const TWeakObjectPtr<UObject>& Weak : VoiceProviders)
	{
		if (ISelvaVoiceProvider* Provider = Cast<ISelvaVoiceProvider>(Weak.Get()))
		{
			if (USoundBase* Line = Provider->GetVoiceLine(Context, SurvivorIndex))
			{
				return Line;
			}
		}
	}
	return nullptr;
}

void USelvaAudioSubsystem::PlayStinger(FName Key, float Cooldown)
{
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (const double* Last = LastStingerTime.Find(Key); Last && Now - *Last < Cooldown)
	{
		return;
	}
	LastStingerTime.Add(Key, Now);
	SelvaSound::Play2D(this, Key);
	UE_LOG(LogSelva, Log, TEXT("[Son] musique : %s"), *Key.ToString());
}

FSelvaAudioLayer& USelvaAudioSubsystem::Layer(FName Key)
{
	for (FSelvaAudioLayer& L : Layers)
	{
		if (L.Key == Key)
		{
			return L;
		}
	}
	FSelvaAudioLayer& L = Layers.AddDefaulted_GetRef();
	L.Key = Key;
	return L;
}

float USelvaAudioSubsystem::GetLayerVolume(FName Key) const
{
	for (const FSelvaAudioLayer& L : Layers)
	{
		if (L.Key == Key)
		{
			return L.Target;
		}
	}
	return 0.f;
}

bool USelvaAudioSubsystem::GetListener(FVector& OutLocation) const
{
	const UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->IsLocalController())
	{
		return false;
	}
	FRotator Rot;
	PC->GetPlayerViewPoint(OutLocation, Rot);
	return true;
}

void USelvaAudioSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || !bRegistryLoaded)
	{
		return;
	}
	FVector Listener;
	if (!GetListener(Listener))
	{
		return;
	}
	AmbienceTimer -= DeltaTime;
	if (AmbienceTimer <= 0.f)
	{
		AmbienceTimer = 0.25f;
		UpdateAmbience(0.25f);
		UpdateMusic(0.25f, Listener);
	}
	UpdateLayers(DeltaTime);
	// soundtest : marche continue (une poussée à chaque image, comme une touche tenue).
	if (bTestWalking && World->GetTimeSeconds() < TestWalkUntil)
	{
		if (APlayerController* WalkPC = World->GetFirstPlayerController())
		{
			if (APawn* WalkPawn = WalkPC->GetPawn())
			{
				WalkPawn->AddMovementInput(WalkPawn->GetActorForwardVector(), 1.f);
			}
		}
	}
	UpdateFootsteps(DeltaTime, Listener);
	UpdateVegetation(DeltaTime, Listener);
	UpdateCreatureVoices(DeltaTime, Listener);
}

// --- ambiances --------------------------------------------------------------------------------

void USelvaAudioSubsystem::UpdateAmbience(float DeltaTime)
{
	UWorld* World = GetWorld();
	const ASelvaGameState* GS = ASelvaGameState::Get(World);
	const float Night = GS ? FMath::Clamp(GS->GetNightAlpha(), 0.f, 1.f) : 0.f;
	APlayerController* PC = World->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	FVector Listener;
	GetListener(Listener);

	// Grotte : niveau de grotte, ou zone de grotte autour du joueur.
	const FString MapName = UGameplayStatics::GetCurrentLevelName(World, true);
	bInCave = MapName.Contains(TEXT("Grotte"));
	if (!bInCave && Pawn)
	{
		TArray<AActor*> Zones;
		Pawn->GetOverlappingActors(Zones, ASelvaCaveZone::StaticClass());
		bInCave = Zones.Num() > 0;
	}
	// Abri : une structure au-dessus de la tête (pluie sur le toit).
	bUnderShelter = false;
	if (RainIntensity > 0.01f && !bInCave)
	{
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaShelter), false, Pawn);
		if (World->LineTraceSingleByChannel(Hit, Listener, Listener + FVector(0.f, 0.f, 800.f), ECC_Visibility, Params))
		{
			bUnderShelter = Cast<ASelvaBuildSite>(Hit.GetActor()) != nullptr;
		}
	}

	const float Out = bInCave ? 0.f : 1.f;
	const float Rain = RainIntensity;
	const float RainDuck = 1.f - 0.5f * Rain;
	const float Strong = FMath::Clamp((Rain - 0.5f) * 2.f, 0.f, 1.f);
	const float Light = FMath::Clamp(Rain * 2.f, 0.f, 1.f) * (1.f - Strong);
	const float Exposed = bUnderShelter ? 0.3f : 1.f;
	const float Height = Pawn ? FMath::Clamp((Pawn->GetActorLocation().Z - 1500.f) / 4000.f, 0.f, 1.f) : 0.f;

	// Combat : les lits d'ambiance s'effacent sous la musique (jusqu'à -40 %), comme un mixage de film.
	CombatDuck = 1.f - 0.4f * FMath::Clamp((MusicIntensity - 0.3f) / 0.6f, 0.f, 1.f);
	const float Duck = CombatDuck;
	// Ressac : sur l'île, toujours un peu au loin, plus présent en bas près du rivage (niveau de la mer = 0).
	const bool bIsland = MapName.Contains(TEXT("Ile"));
	const float Coast = bIsland ? 0.15f + 0.85f * FMath::Clamp(1.f - Listener.Z / 2500.f, 0.f, 1.f) : 0.f;

	Layer(TEXT("Amb.JungleJour")).Target = Out * (1.f - Night) * RainDuck * Duck;
	Layer(TEXT("Amb.JungleNuit")).Target = Out * Night * RainDuck * Duck;
	Layer(TEXT("Amb.Vent")).Target = Out * (0.35f + 0.25f * Rain + 0.4f * Height) * Duck;
	Layer(TEXT("Amb.Mer")).Target = Out * Coast * Duck;
	Layer(TEXT("Amb.PluieLegere")).Target = Out * Light * Exposed;
	Layer(TEXT("Amb.PluieForte")).Target = Out * Strong * Exposed;
	Layer(TEXT("Amb.PluieAbri")).Target = Out * (bUnderShelter ? Rain : 0.f);
	Layer(TEXT("Amb.Grotte")).Target = (bInCave ? 1.f : 0.f) * Duck;

	// Grotte : réverbération (RE_Grotte) tant que le joueur est sous terre.
	if (bInCave != bCaveReverbOn)
	{
		bCaveReverbOn = bInCave;
		if (bInCave)
		{
			if (UReverbEffect* Reverb = USelvaAudioSettings::Get()->CaveReverb.LoadSynchronous())
			{
				UGameplayStatics::ActivateReverbEffect(World, Reverb, TEXT("SelvaGrotte"), 1.f, 0.7f, 1.5f);
			}
		}
		else
		{
			UGameplayStatics::DeactivateReverbEffect(World, TEXT("SelvaGrotte"));
		}
	}

	UpdateOneShots(DeltaTime, Listener, bInCave, Night);
}

void USelvaAudioSubsystem::UpdateOneShots(float DeltaTime, const FVector& Listener, bool bCave, float Night)
{
	NextOneShot -= DeltaTime;
	if (NextOneShot > 0.f)
	{
		return;
	}
	const FVector Dir = FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector();
	if (bCave)
	{
		NextOneShot = FMath::FRandRange(2.f, 7.f);
		SelvaSound::PlayAt(this, TEXT("Amb.Goutte"), Listener + Dir * FMath::FRandRange(300.f, 1500.f) + FVector(0.f, 0.f, 200.f));
		return;
	}
	// Couche d'événements autour du joueur, comme dans les cartes de démo du Rain Forest Pack : le lit stéréo
	// donne le fond, des sons 3D ponctuels (oiseaux dans la canopée, grenouilles, branches, singes au loin)
	// viennent d'une direction au hasard, à des distances variées. Moins fréquents sous la pluie et en combat.
	NextOneShot = FMath::FRandRange(3.f, 9.f) * (1.f + RainIntensity * 2.f) * (CombatDuck < 0.8f ? 2.5f : 1.f);
	const FVector High = Listener + Dir * FMath::FRandRange(1200.f, 4000.f) + FVector(0.f, 0.f, FMath::FRandRange(600.f, 1800.f));
	const FVector Low = Listener + Dir * FMath::FRandRange(600.f, 2000.f) + FVector(0.f, 0.f, FMath::FRandRange(-50.f, 150.f));
	const FVector Far = Listener + Dir * FMath::FRandRange(5000.f, 9000.f) + FVector(0.f, 0.f, FMath::FRandRange(500.f, 2000.f));
	const ASelvaGameState* GS = ASelvaGameState::Get(GetWorld());
	const float Hour = GS ? GS->GetTimeOfDay() : 12.f;
	const bool bTwilight = (Hour > 5.f && Hour < 8.f) || (Hour > 17.f && Hour < 19.5f);
	const float R = FMath::FRand();
	if (Night > 0.6f)
	{
		if (R < 0.45f)
		{
			SelvaSound::PlayAt(this, TEXT("Amb.Grenouille"), Low);
		}
		else if (R < 0.65f)
		{
			SelvaSound::PlayAt(this, TEXT("Animal.OiseauNuit"), High);
		}
		else if (R < 0.8f)
		{
			SelvaSound::PlayAt(this, TEXT("Amb.Craquement"), Low, 0.8f);
		}
		return;
	}
	if (bTwilight && R < 0.12f)
	{
		SelvaSound::PlayAt(this, TEXT("Amb.SingeLointain"), Far);
	}
	else if (R < 0.55f)
	{
		SelvaSound::PlayAt(this, TEXT("Amb.OiseauJour"), High);
	}
	else if (R < 0.7f)
	{
		SelvaSound::PlayAt(this, TEXT("Animal.Ara"), High);
	}
	else if (R < 0.8f)
	{
		SelvaSound::PlayAt(this, TEXT("Animal.Toucan"), High);
	}
	else if (R < 0.92f)
	{
		SelvaSound::PlayAt(this, TEXT("Amb.Craquement"), Low);
	}
}

void USelvaAudioSubsystem::UpdateLayers(float DeltaTime)
{
	const bool bCanPlay = CanPlay();
	for (FSelvaAudioLayer& L : Layers)
	{
		L.Current = FMath::FInterpConstantTo(L.Current, L.Target, DeltaTime, L.FadeSpeed);
		UAudioComponent* Comp = L.Comp.Get();
		if (!bCanPlay)
		{
			continue;
		}
		if (L.Current > 0.005f && !Comp)
		{
			float V = 1.f, P = 1.f;
			if (USoundBase* Sound = Pick(L.Key, V, P))
			{
				NoteRequest(L.Key);
				Comp = UGameplayStatics::CreateSound2D(this, Sound, 1.f, 1.f, 0.f, nullptr, false, false);
				if (Comp)
				{
					Comp->Play(FMath::FRandRange(0.f, 10.f));
					L.Comp = Comp;
				}
			}
		}
		if (Comp)
		{
			const FSelvaResolvedSound* Entry = Find(L.Key);
			Comp->SetVolumeMultiplier(FMath::Max(L.Current * (Entry ? Entry->Volume : 1.f), 0.001f));
			if (L.Current <= 0.005f && L.Target <= 0.f)
			{
				Comp->Stop();
				Comp->DestroyComponent();
				L.Comp = nullptr;
			}
		}
	}
}

// --- pas --------------------------------------------------------------------------------------

FName USelvaAudioSubsystem::SurfaceKeyFromHit(const FHitResult& Hit) const
{
	if (const UPhysicalMaterial* Phys = Hit.PhysMaterial.Get())
	{
		switch (Phys->SurfaceType)
		{
		case SurfaceType1: return TEXT("Pas.Terre");
		case SurfaceType2: return TEXT("Pas.Herbe");
		case SurfaceType3: return TEXT("Pas.Boue");
		case SurfaceType4: return TEXT("Pas.Eau");
		case SurfaceType5: return TEXT("Pas.Roche");
		case SurfaceType6: return TEXT("Pas.Bois");
		case SurfaceType7: return TEXT("Pas.Sable");
		default: break;
		}
	}
	const AActor* Actor = Hit.GetActor();
	if (Cast<ASelvaBuildSite>(Actor))
	{
		return TEXT("Pas.Bois");
	}
	// Pas de matériau physique : on devine d'après le nom du modèle ou de sa matière.
	if (const UPrimitiveComponent* Comp = Hit.GetComponent())
	{
		FString Name;
		if (const UStaticMeshComponent* SM = Cast<UStaticMeshComponent>(Comp))
		{
			Name = GetNameSafe(SM->GetStaticMesh());
			if (UMaterialInterface* Mat = SM->GetMaterial(0))
			{
				Name += TEXT(" ") + Mat->GetName();
			}
		}
		Name += TEXT(" ") + GetNameSafe(Actor);
		Name = Name.ToLower();
		if (ContainsAny(Name, { TEXT("rock"), TEXT("roche"), TEXT("rocher"), TEXT("cliff"), TEXT("falaise"), TEXT("granite"), TEXT("stone"), TEXT("pierre"), TEXT("ledge"), TEXT("calcite") }))
		{
			return TEXT("Pas.Roche");
		}
		if (ContainsAny(Name, { TEXT("sand"), TEXT("sable"), TEXT("beach"), TEXT("plage") }))
		{
			return TEXT("Pas.Sable");
		}
		if (ContainsAny(Name, { TEXT("wood"), TEXT("bois"), TEXT("plank"), TEXT("planche"), TEXT("log"), TEXT("tronc"), TEXT("barque"), TEXT("pirogue") }))
		{
			return TEXT("Pas.Bois");
		}
		if (ContainsAny(Name, { TEXT("mud"), TEXT("boue") }))
		{
			return TEXT("Pas.Boue");
		}
		if (ContainsAny(Name, { TEXT("water"), TEXT("eau") }))
		{
			return TEXT("Pas.Eau");
		}
	}
	if (bInCave)
	{
		return TEXT("Pas.Roche");
	}
	const bool bLandscape = Actor && Actor->IsA<ALandscapeProxy>();
	// Bord de mer de l'île (niveau 0) : sable.
	if (bLandscape && Hit.ImpactPoint.Z < 120.f && UGameplayStatics::GetCurrentLevelName(GetWorld(), true) == TEXT("L_Ile"))
	{
		return TEXT("Pas.Sable");
	}
	// Terre ou herbe par plaques de 4 m ; sous la pluie, la terre devient boue.
	const int32 Cell = HashCombine(GetTypeHash(FMath::FloorToInt(Hit.ImpactPoint.X / 400.f)), GetTypeHash(FMath::FloorToInt(Hit.ImpactPoint.Y / 400.f)));
	const bool bGrass = (Cell % 10) < 6;
	if (bGrass)
	{
		return TEXT("Pas.Herbe");
	}
	return RainIntensity > 0.4f ? FName(TEXT("Pas.Boue")) : FName(TEXT("Pas.Terre"));
}

FName USelvaAudioSubsystem::DebugSurfaceKey(const ACharacter* Character) const
{
	if (!Character)
	{
		return NAME_None;
	}
	const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
	const FVector Start = Character->GetActorLocation();
	const FVector End = Start - FVector(0.f, 0.f, Capsule->GetScaledCapsuleHalfHeight() + 60.f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaStep), false, Character);
	Params.bReturnPhysicalMaterial = true;
	FHitResult Hit;
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params))
	{
		return NAME_None;
	}
	return SurfaceKeyFromHit(Hit);
}

void USelvaAudioSubsystem::UpdateFootsteps(float DeltaTime, const FVector& Listener)
{
	UWorld* World = GetWorld();
	const float Radius = USelvaAudioSettings::Get()->FootstepRadius;
	for (TActorIterator<ACharacter> It(World); It; ++It)
	{
		ACharacter* Character = *It;
		if (!IsValid(Character) || Character->IsA<ASelvaAnimal>() || FVector::DistSquared(Character->GetActorLocation(), Listener) > Radius * Radius)
		{
			continue;
		}
		const UCharacterMovementComponent* Move = Character->GetCharacterMovement();
		if (!Move)
		{
			continue;
		}
		if (const USelvaSurvivalComponent* Survival = Character->FindComponentByClass<USelvaSurvivalComponent>(); Survival && Survival->IsDead())
		{
			continue;
		}
		const ASelvaEnemyCharacter* Enemy = Cast<ASelvaEnemyCharacter>(Character);
		if (Enemy && Enemy->IsDead())
		{
			continue;
		}
		FStepState& State = Steps.FindOrAdd(Character);
		const FVector Velocity = Character->GetVelocity();
		const bool bFalling = Move->IsFalling();
		const FVector Feet = Character->GetActorLocation() - FVector(0.f, 0.f, Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());

		// Saut et atterrissage (aussi chez les autres joueurs : le mode de déplacement est répliqué).
		if (bFalling && !State.bWasFalling && Velocity.Z > 150.f)
		{
			SelvaSound::PlayAt(this, TEXT("Pas.Saut"), Feet, Enemy ? 0.6f : 1.f);
		}
		if (bFalling)
		{
			State.FallSpeed = FMath::Max(State.FallSpeed, -Velocity.Z);
		}
		else if (State.bWasFalling)
		{
			if (State.FallSpeed > 350.f)
			{
				SelvaSound::PlayAt(this, TEXT("Pas.Atterrissage"), Feet, FMath::Clamp(State.FallSpeed / 900.f, 0.4f, 1.3f));
			}
			const FName Surface = DebugSurfaceKey(Character);
			if (!Surface.IsNone())
			{
				SelvaSound::PlayAt(this, Surface, Feet, 1.1f);
			}
			State.FallSpeed = 0.f;
		}
		State.bWasFalling = bFalling;

		const float Speed = Velocity.Size2D();
		const bool bSwimming = Move->IsSwimming();
		if ((bFalling && !bSwimming) || Speed < 40.f)
		{
			State.Distance = 0.f;
			continue;
		}
		const bool bCrouch = Move->IsCrouching();
		const bool bCrawler = Enemy && Enemy->GetArchetype() && Enemy->GetArchetype()->Behavior == ESelvaEnemyBehavior::Crawler;
		// Un son par pas, à la foulée réelle : distance parcourue depuis le pas précédent (0,75 m au pas, 1,4 m en
		// courant, 0,5 m accroupi, 0,6 m pour l'Entrelacs qui rampe).
		const float Stride = bCrawler ? 60.f : (bCrouch ? 50.f : FMath::GetMappedRangeValueClamped(FVector2D(150.f, 600.f), FVector2D(75.f, 140.f), Speed));
		State.Distance += Speed * DeltaTime;
		if (State.Distance < Stride)
		{
			continue;
		}
		State.Distance = FMath::Fmod(State.Distance, Stride);
		FName Key = bCrawler ? FName(TEXT("Mutant.PasRapides")) : (bSwimming ? FName(TEXT("Pas.Eau")) : DebugSurfaceKey(Character));
		if (Key.IsNone())
		{
			continue;
		}
		float Volume = bCrouch ? 0.4f : FMath::GetMappedRangeValueClamped(FVector2D(150.f, 600.f), FVector2D(0.75f, 1.2f), Speed);
		if (Enemy && !bCrawler)
		{
			Volume *= 0.8f;
		}
		SelvaSound::PlayAt(this, Key, Feet, Volume);
	}
	// Ménage des personnages disparus.
	for (auto It = Steps.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

// --- passage dans la végétation -------------------------------------------------------------------

namespace
{
	FName VegKeyForName(const FString& InName)
	{
		const FString Name = InName.ToLower();
		auto Has = [&Name](std::initializer_list<const TCHAR*> Words)
		{
			for (const TCHAR* W : Words)
			{
				if (Name.Contains(W))
				{
					return true;
				}
			}
			return false;
		};
		// Troncs, rochers et souches : on s'y cogne, on ne les traverse pas.
		if (Has({ TEXT("trunk"), TEXT("tronc"), TEXT("rock"), TEXT("roche"), TEXT("stone"), TEXT("cliff"), TEXT("log"), TEXT("stump"), TEXT("souche"), TEXT("root") }))
		{
			return NAME_None;
		}
		if (Has({ TEXT("grass"), TEXT("herbe"), TEXT("reed"), TEXT("roseau"), TEXT("sedge") }))
		{
			return TEXT("Veg.Herbe");
		}
		if (Has({ TEXT("branch"), TEXT("twig"), TEXT("sapling"), TEXT("bamboo"), TEXT("bambou"), TEXT("dead_bush"), TEXT("deadbush") }))
		{
			return TEXT("Veg.Branches");
		}
		if (Has({ TEXT("fern"), TEXT("fougere"), TEXT("bush"), TEXT("buisson"), TEXT("shrub"), TEXT("plant"), TEXT("palm"), TEXT("palme"),
			TEXT("leaf"), TEXT("leaves"), TEXT("feuill"), TEXT("banana"), TEXT("bananier"), TEXT("foliage"), TEXT("monstera"), TEXT("calathea"),
			TEXT("heliconia"), TEXT("philodendron"), TEXT("vine"), TEXT("liana"), TEXT("liane"), TEXT("ivy"), TEXT("undergrowth"), TEXT("alocasia"),
			TEXT("elephant_ear"), TEXT("colocasia"), TEXT("cycad"), TEXT("bromeli") }))
		{
			return Has({ TEXT("tree") }) && !Has({ TEXT("palm"), TEXT("fern") }) ? NAME_None : FName(TEXT("Veg.Feuillage"));
		}
		return NAME_None;
	}
}

void USelvaAudioSubsystem::RebuildVegetation()
{
	VegComponents.Reset();
	UWorld* World = GetWorld();
	for (TObjectIterator<UStaticMeshComponent> It; It; ++It)
	{
		UStaticMeshComponent* Comp = *It;
		if (!IsValid(Comp) || Comp->GetWorld() != World || !Comp->IsRegistered() || !Comp->GetStaticMesh())
		{
			continue;
		}
		const AActor* Owner = Comp->GetOwner();
		FName Key = NAME_None;
		// Repère posé à la main (ou par un script de carte) : « SelvaVeg », « SelvaVeg.Herbe »...
		for (const FName& Tag : Comp->ComponentTags)
		{
			if (Tag.ToString().StartsWith(TEXT("SelvaVeg")))
			{
				Key = Tag.ToString().Len() > 9 ? FName(*(TEXT("Veg.") + Tag.ToString().Mid(9))) : FName(TEXT("Veg.Feuillage"));
			}
		}
		if (Key.IsNone() && Owner)
		{
			for (const FName& Tag : Owner->Tags)
			{
				if (Tag.ToString().StartsWith(TEXT("SelvaVeg")))
				{
					Key = Tag.ToString().Len() > 9 ? FName(*(TEXT("Veg.") + Tag.ToString().Mid(9))) : FName(TEXT("Veg.Feuillage"));
				}
			}
		}
		if (Key.IsNone())
		{
			Key = VegKeyForName(GetNameSafe(Comp->GetStaticMesh()));
		}
		if (!Key.IsNone())
		{
			VegComponents.Add({ Comp, Key });
		}
	}
}

FName USelvaAudioSubsystem::VegetationKeyAt(const FVector& Point, float Radius) const
{
	for (const FVegComponent& V : VegComponents)
	{
		const UStaticMeshComponent* Comp = V.Comp.Get();
		if (!Comp || Comp->Bounds.GetBox().ComputeSquaredDistanceToPoint(Point) > Radius * Radius)
		{
			continue;
		}
		if (const UInstancedStaticMeshComponent* ISM = Cast<UInstancedStaticMeshComponent>(Comp))
		{
			// Boîte de chaque instance, réduite aux deux tiers : on frôle la plante, on ne la touche pas de loin.
			const FBox MeshBox = Comp->GetStaticMesh()->GetBoundingBox();
			const FBox Inner(MeshBox.GetCenter() - MeshBox.GetExtent() * 0.66f, MeshBox.GetCenter() + MeshBox.GetExtent() * 0.66f);
			for (const int32 Index : ISM->GetInstancesOverlappingSphere(Point, Radius, true))
			{
				FTransform T;
				if (ISM->GetInstanceTransform(Index, T, true) && Inner.TransformBy(T).ComputeSquaredDistanceToPoint(Point) <= Radius * Radius)
				{
					return V.Key;
				}
			}
			continue;
		}
		return V.Key;
	}
	return NAME_None;
}

void USelvaAudioSubsystem::UpdateVegetation(float DeltaTime, const FVector& Listener)
{
	VegRebuildTimer -= DeltaTime;
	if (VegRebuildTimer <= 0.f)
	{
		VegRebuildTimer = 10.f;
		RebuildVegetation();
	}
	VegCheckTimer -= DeltaTime;
	if (VegCheckTimer > 0.f)
	{
		return;
	}
	const float Step = 0.1f;
	VegCheckTimer = Step;
	if (VegComponents.Num() == 0)
	{
		return;
	}
	const float Radius = USelvaAudioSettings::Get()->FootstepRadius;
	for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
	{
		ACharacter* Character = *It;
		if (!IsValid(Character) || Character->IsA<ASelvaAnimal>() || FVector::DistSquared(Character->GetActorLocation(), Listener) > Radius * Radius)
		{
			continue;
		}
		FVegState& State = VegStates.FindOrAdd(Character);
		State.Cooldown -= Step;
		const float Speed = Character->GetVelocity().Size2D();
		const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
		const FVector Feet = Character->GetActorLocation() - FVector(0.f, 0.f, Capsule->GetScaledCapsuleHalfHeight());
		// Jambes et bassin : deux points, 30 et 80 cm au-dessus du sol.
		FName Key = VegetationKeyAt(Feet + FVector(0.f, 0.f, 30.f), 35.f);
		if (Key.IsNone())
		{
			Key = VegetationKeyAt(Feet + FVector(0.f, 0.f, 80.f), 35.f);
		}
		const bool bInside = !Key.IsNone();
		if (bInside && Speed > 60.f && (!State.bInside || State.Cooldown <= 0.f))
		{
			// Plus on va vite, plus c'est fort et rapproché.
			const float Volume = FMath::GetMappedRangeValueClamped(FVector2D(60.f, 600.f), FVector2D(0.35f, 1.1f), Speed);
			SelvaSound::PlayAt(this, Key, Feet + FVector(0.f, 0.f, 60.f), Volume);
			State.Cooldown = FMath::GetMappedRangeValueClamped(FVector2D(100.f, 600.f), FVector2D(0.75f, 0.28f), Speed) * FMath::FRandRange(0.85f, 1.15f);
		}
		State.bInside = bInside;
	}
	for (auto It = VegStates.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

// --- voix des créatures (calculées sur chaque client à partir de l'état répliqué) ----------------

void USelvaAudioSubsystem::UpdateCreatureVoices(float DeltaTime, const FVector& Listener)
{
	UWorld* World = GetWorld();
	const float Now = World->GetTimeSeconds();
	const ASelvaGameState* GS = ASelvaGameState::Get(World);
	const float Hour = GS ? GS->GetTimeOfDay() : 12.f;
	const bool bTwilight = (Hour > 5.f && Hour < 7.5f) || (Hour > 17.5f && Hour < 19.5f);

	// Greffés et autres mutants : souffles, chuchotements, rires étouffés ; cris sur changement d'état.
	for (TActorIterator<ASelvaEnemyCharacter> It(World); It; ++It)
	{
		ASelvaEnemyCharacter* Enemy = *It;
		if (!IsValid(Enemy))
		{
			continue;
		}
		// Enracinés : des humains silencieux, aucune voix de mutant.
		if (const USelvaEnemyArchetype* Arch = Enemy->GetArchetype(); Arch && Arch->bSilent)
		{
			continue;
		}
		const float Dist = FVector::Dist(Enemy->GetActorLocation(), Listener);
		FVoiceState& V = Voices.FindOrAdd(Enemy);
		const FName StateName = Enemy->GetStateTag().GetTagName();
		const FVector Head = Enemy->GetActorLocation() + FVector(0.f, 0.f, 60.f);
		const bool bDead = Enemy->IsDead();
		const USelvaHealthComponent* Health = Enemy->FindComponentByClass<USelvaHealthComponent>();
		const float HealthNow = Health ? Health->GetHealth() : -1.f;
		const bool bFirst = V.LastState.IsNone() && V.LastHealth < 0.f;
		if (!bFirst && Dist < 6000.f)
		{
			if (bDead && !V.bWasDead)
			{
				SelvaSound::PlayAt(this, TEXT("Mutant.Mort"), Head);
			}
			else if (!bDead && StateName != V.LastState)
			{
				if (Enemy->GetStateTag() == TAG_SelvaAI_State_Alert)
				{
					SelvaSound::PlayAt(this, TEXT("Mutant.Alerte"), Head);
				}
				else if (Enemy->GetStateTag() == TAG_SelvaAI_State_Strike)
				{
					SelvaSound::PlayAt(this, TEXT("Mutant.Attaque"), Head);
				}
				else if (Enemy->GetStateTag() == TAG_SelvaAI_State_Stagger)
				{
					SelvaSound::PlayAt(this, TEXT("Mutant.Os"), Head);
				}
			}
			if (!bDead && HealthNow >= 0.f && V.LastHealth > 0.f && HealthNow < V.LastHealth - 1.f)
			{
				SelvaSound::PlayAt(this, TEXT("Mutant.Douleur"), Head);
			}
		}
		V.LastState = StateName;
		V.LastHealth = HealthNow;
		V.bWasDead = bDead;
		if (bDead || Dist > 4000.f || Now < V.NextTime)
		{
			continue;
		}
		// Bruits de fond selon l'état : au repos souffles et gargouillis, en chasse rires et chuchotements.
		const bool bHunting = Enemy->GetStateTag() == TAG_SelvaAI_State_Hunt || Enemy->GetStateTag() == TAG_SelvaAI_State_Stalk
			|| Enemy->GetStateTag() == TAG_SelvaAI_State_Search || Enemy->GetStateTag() == TAG_SelvaAI_State_Prowl;
		const bool bFrozen = Enemy->GetStateTag() == TAG_SelvaAI_State_Frozen;
		V.NextTime = Now + (bHunting ? FMath::FRandRange(3.f, 7.f) : FMath::FRandRange(6.f, 16.f));
		if (V.NextTime - Now < 0.5f || bFirst)
		{
			continue;
		}
		const float R = FMath::FRand();
		FName Key;
		if (bFrozen)
		{
			Key = R < 0.5f ? FName(TEXT("Mutant.Chuchote")) : FName(TEXT("Mutant.Os"));
		}
		else if (bHunting)
		{
			Key = R < 0.4f ? FName(TEXT("Mutant.Rire")) : (R < 0.8f ? FName(TEXT("Mutant.Chuchote")) : FName(TEXT("Mutant.Souffle")));
		}
		else
		{
			Key = R < 0.45f ? FName(TEXT("Mutant.Souffle")) : (R < 0.7f ? FName(TEXT("Mutant.Gargouille")) : (R < 0.85f ? FName(TEXT("Mutant.Os")) : FName(TEXT("Mutant.Chuchote"))));
		}
		// Voix clonée d'un survivant si un fournisseur existe (plus tard), sinon le registre.
		if (Key == TEXT("Mutant.Chuchote") && CanPlay())
		{
			if (USoundBase* Line = GetVoiceLine(TEXT("chuchote"), FMath::RandRange(0, 3)))
			{
				NoteRequest(TEXT("Voix.Clonee"));
				UGameplayStatics::PlaySoundAtLocation(this, Line, Head, 0.8f, FMath::FRandRange(0.85f, 1.f));
				continue;
			}
		}
		SelvaSound::PlayAt(this, Key, Head);
	}

	// Faune : cris d'alerte, d'attaque, de mort ; appels de repos de temps en temps.
	for (TActorIterator<ASelvaAnimal> It(World); It; ++It)
	{
		ASelvaAnimal* Animal = *It;
		if (!IsValid(Animal))
		{
			continue;
		}
		const ESelvaAnimalSpecies Species = Animal->GetSpecies();
		const float Dist = FVector::Dist(Animal->GetActorLocation(), Listener);
		const float Reach = Species == ESelvaAnimalSpecies::Monkey ? 15000.f : 5000.f;
		FVoiceState& V = Voices.FindOrAdd(Animal);
		const ESelvaAnimalState State = Animal->GetState();
		const FName StateName(SelvaAnimals::GetStateName(State));
		const FVector Head = Animal->GetActorLocation() + FVector(0.f, 0.f, 40.f);
		const bool bFirst = V.LastState.IsNone();
		if (!bFirst && StateName != V.LastState && Dist < Reach)
		{
			switch (State)
			{
			case ESelvaAnimalState::Alert:
			case ESelvaAnimalState::Flee:
			case ESelvaAnimalState::Stalk:
				SelvaSound::PlayAt(this, AnimalKey(Species, TEXT("Alerte")), Head);
				break;
			case ESelvaAnimalState::Attack:
				SelvaSound::PlayAt(this, AnimalKey(Species, TEXT("Attaque")), Head);
				break;
			case ESelvaAnimalState::Dead:
				SelvaSound::PlayAt(this, AnimalKey(Species, TEXT("Mort")), Head);
				break;
			default:
				break;
			}
		}
		V.LastState = StateName;
		if (State == ESelvaAnimalState::Dead || Dist > Reach || Now < V.NextTime)
		{
			continue;
		}
		// Les hurleurs crient surtout à l'aube et au crépuscule, de très loin.
		const bool bMonkey = Species == ESelvaAnimalSpecies::Monkey;
		V.NextTime = Now + (bMonkey ? (bTwilight ? FMath::FRandRange(20.f, 45.f) : FMath::FRandRange(60.f, 150.f)) : FMath::FRandRange(12.f, 35.f));
		if (bFirst || State == ESelvaAnimalState::Ambush)
		{
			continue; // un caïman ou un serpent à l'affût reste silencieux
		}
		SelvaSound::PlayAt(this, AnimalKey(Species, TEXT("Idle")), Head);
	}

	for (auto It = Voices.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

// --- musique d'intensité ----------------------------------------------------------------------

void USelvaAudioSubsystem::UpdateMusic(float DeltaTime, const FVector& Listener)
{
	UWorld* World = GetWorld();
	const float Now = World->GetTimeSeconds();
	APlayerController* PC = World->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;

	// Menace : mutant vivant proche, animal agressif proche, coups reçus.
	float Threat = 0.f;
	for (TActorIterator<ASelvaEnemyCharacter> It(World); It; ++It)
	{
		if (!IsValid(*It) || It->IsDead())
		{
			continue;
		}
		const float D = FVector::Dist(It->GetActorLocation(), Listener);
		const bool bEngaged = It->GetStateTag() == TAG_SelvaAI_State_Hunt || It->GetStateTag() == TAG_SelvaAI_State_Strike || It->GetStateTag() == TAG_SelvaAI_State_Rush;
		Threat = FMath::Max(Threat, D < 2000.f && bEngaged ? 1.f : (D < 5000.f ? 0.5f : 0.f));
	}
	for (TActorIterator<ASelvaAnimal> It(World); It; ++It)
	{
		if (IsValid(*It) && It->IsAggressiveNow() && FVector::Dist(It->GetActorLocation(), Listener) < 2500.f)
		{
			Threat = FMath::Max(Threat, 1.f);
		}
	}
	if (const USelvaSurvivalComponent* Survival = Pawn ? Pawn->FindComponentByClass<USelvaSurvivalComponent>() : nullptr)
	{
		const float Health = Survival->GetHealth();
		if (LastLocalHealth >= 0.f && Health < LastLocalHealth - 2.f && !Survival->IsDead())
		{
			CombatHoldUntil = Now + 8.f;
			SelvaSound::PlayAt(this, TEXT("Joueur.Douleur"), Pawn->GetActorLocation(), 0.8f);
		}
		LastLocalHealth = Health;
		if (Survival->IsDead() && !bLocalWasDead)
		{
			SelvaSound::PlayAt(this, TEXT("Joueur.Mort"), Pawn->GetActorLocation());
			PlayStinger(TEXT("Mus.Mort"), 10.f);
			CombatHoldUntil = 0.f;
		}
		bLocalWasDead = Survival->IsDead();
	}
	if (Now < CombatHoldUntil)
	{
		Threat = 1.f;
	}
	if (bLocalWasDead)
	{
		Threat = 0.f;
	}
	if (IntensityOverride >= 0.f)
	{
		Threat = IntensityOverride;
	}
	const float Previous = MusicIntensity;
	MusicIntensity = FMath::FInterpConstantTo(MusicIntensity, Threat, DeltaTime, Threat > MusicIntensity ? 2.f : 0.1f);
	if (Previous < 0.4f && MusicIntensity >= 0.4f)
	{
		PlayStinger(TEXT("Mus.Danger"), 120.f);
	}
	FSelvaAudioLayer& Tension = Layer(TEXT("Mus.Tension"));
	FSelvaAudioLayer& Combat = Layer(TEXT("Mus.Combat"));
	Tension.FadeSpeed = 0.25f;
	Combat.FadeSpeed = 0.4f;
	Tension.Target = MusicIntensity >= 0.35f ? (MusicIntensity >= 0.9f ? 0.3f : 0.8f) : 0.f;
	Combat.Target = MusicIntensity >= 0.85f ? 1.f : 0.f;

	// Lieu découvert (liste répliquée du GameState).
	if (const ASelvaGameState* GS = ASelvaGameState::Get(World))
	{
		const int32 Count = GS->DiscoveredPlaces.Num();
		if (LastDiscovered >= 0 && Count > LastDiscovered && Now - BeginPlayTime > 5.0)
		{
			PlayStinger(TEXT("Mus.Decouverte"), 15.f);
		}
		LastDiscovered = Count;
	}
}

// --- commandes --------------------------------------------------------------------------------

bool USelvaAudioSubsystem::HandleCommand(const TArray<FString>& Parts, APlayerController* PC)
{
	if (Parts.Num() == 0)
	{
		return false;
	}
	if (Parts[0] == TEXT("soundtest"))
	{
		RunSoundTest(PC);
		return true;
	}
	if (Parts[0] != TEXT("son"))
	{
		return false;
	}
	const FString Verb = Parts.Num() > 1 ? Parts[1] : TEXT("etat");
	if (Verb == TEXT("volume") && Parts.Num() >= 4)
	{
		for (int32 Index = 0; Index < static_cast<int32>(ESelvaSoundCategory::Count); ++Index)
		{
			if (Parts[2].Equals(GetCategoryName(static_cast<ESelvaSoundCategory>(Index)), ESearchCase::IgnoreCase))
			{
				SetCategoryVolume(static_cast<ESelvaSoundCategory>(Index), FCString::Atof(*Parts[3]) / 100.f);
			}
		}
	}
	else if (Verb == TEXT("pluie") && Parts.Num() >= 3)
	{
		SetRainIntensity(FCString::Atof(*Parts[2]));
	}
	else if (Verb == TEXT("intensite") && Parts.Num() >= 3)
	{
		SetMusicIntensityOverride(FCString::Atof(*Parts[2]));
	}
	else if (Verb == TEXT("joue") && Parts.Num() >= 3)
	{
		FVector Where;
		if (GetListener(Where))
		{
			SelvaSound::PlayAt(this, FName(*Parts[2]), Where + (PC ? PC->GetControlRotation().Vector() * 300.f : FVector::ZeroVector));
		}
	}
	else if (Verb == TEXT("tous") && Parts.Num() >= 3)
	{
		// Test réseau : le serveur joue un son « pour tous » (chaque invité doit le recevoir une fois).
		FVector Where;
		if (GetListener(Where))
		{
			SelvaSound::PlayAtAll(GetWorld(), FName(*Parts[2]), Where, nullptr);
		}
	}
	else if (Verb == TEXT("frappe"))
	{
		// Test réseau : un coup dans le vide (souffle local, et chez les autres par le serveur).
		if (ASelvaCharacter* Me = PC ? Cast<ASelvaCharacter>(PC->GetPawn()) : nullptr)
		{
			Me->StartMeleeSwing();
		}
	}
	else if (Verb == TEXT("compte"))
	{
		for (int32 Index = 2; Index < Parts.Num(); ++Index)
		{
			UE_LOG(LogSelva, Log, TEXT("[SonNet] %s %s = %d"), GetWorld()->GetNetMode() == NM_Client ? TEXT("invité") : TEXT("hôte"), *Parts[Index], GetRequestCount(FName(*Parts[Index])));
		}
		return true;
	}
	FString Line;
	for (int32 Index = 0; Index < static_cast<int32>(ESelvaSoundCategory::Count); ++Index)
	{
		Line += FString::Printf(TEXT("%s %.0f %% "), GetCategoryName(static_cast<ESelvaSoundCategory>(Index)), Volumes[Index] * 100.f);
	}
	UE_LOG(LogSelva, Log, TEXT("[Son] %d clés, %s, pluie %.2f, intensité %.2f, grotte %d, abri %d"), Registry.Num(), *Line, RainIntensity, MusicIntensity, bInCave, bUnderShelter);
	for (const FSelvaAudioLayer& L : Layers)
	{
		UE_LOG(LogSelva, Log, TEXT("[Son]   couche %s : %.2f -> %.2f"), *L.Key.ToString(), L.Current, L.Target);
	}
	return true;
}

void USelvaAudioSubsystem::TestCheck(bool bOk, const FString& What)
{
	bOk ? ++TestOk : ++TestFail;
	UE_LOG(LogSelva, Log, TEXT("[SonTest] %s : %s"), bOk ? TEXT("OK") : TEXT("ÉCHEC"), *What);
}

void USelvaAudioSubsystem::RunSoundTest(APlayerController* PC)
{
	TestOk = 0;
	TestFail = 0;
	LoadRegistry();
	UE_LOG(LogSelva, Log, TEXT("[SonTest] début (lecture possible : %d)"), CanPlay());

	// 1. Registre : chaque clé a des sons chargés, avec classe, et les boucles bouclent.
	TestCheck(Registry.Num() >= 100, FString::Printf(TEXT("registre chargé (%d clés)"), Registry.Num()));
	int32 Empty = 0, NoClass = 0, BadLoop = 0, No3D = 0, Provisional = 0, Waves = 0;
	for (const TPair<FName, FSelvaResolvedSound>& Pair : Registry)
	{
		const FSelvaResolvedSound& E = Pair.Value;
		Provisional += E.bProvisoire ? 1 : 0;
		if (E.Sounds.Num() == 0)
		{
			++Empty;
			UE_LOG(LogSelva, Log, TEXT("[SonTest]   clé sans son : %s"), *Pair.Key.ToString());
		}
		for (const USoundBase* Sound : E.Sounds)
		{
			++Waves;
			if (!Sound->GetSoundClass())
			{
				++NoClass;
			}
			if (const USoundWave* Wave = Cast<USoundWave>(Sound); Wave && Wave->bLooping != E.bLoop)
			{
				++BadLoop;
			}
			const bool b2D = E.Category == TEXT("Musique") || E.Category == TEXT("UI") || (E.bLoop && Pair.Key.ToString().StartsWith(TEXT("Amb.")) && Pair.Key != TEXT("Amb.Riviere") && Pair.Key != TEXT("Amb.Cascade") && Pair.Key != TEXT("Amb.Rapides"));
			if (!b2D && !Sound->AttenuationSettings)
			{
				++No3D;
			}
		}
	}
	TestCheck(Empty == 0, FString::Printf(TEXT("chaque clé pointe vers au moins un son valide (%d vide(s))"), Empty));
	TestCheck(NoClass == 0, FString::Printf(TEXT("%d sons ont une classe de son (%d sans)"), Waves, NoClass));
	TestCheck(BadLoop == 0, FString::Printf(TEXT("boucles réglées (%d erronée(s))"), BadLoop));
	TestCheck(No3D == 0, FString::Printf(TEXT("sons 3D avec atténuation (%d sans)"), No3D));
	UE_LOG(LogSelva, Log, TEXT("[SonTest]   %d clé(s) provisoire(s) sur %d"), Provisional, Registry.Num());
	int32 MissingKeys = 0;
	for (const TCHAR* Key : GRequiredKeys)
	{
		if (!Registry.Contains(Key))
		{
			++MissingKeys;
			UE_LOG(LogSelva, Log, TEXT("[SonTest]   clé du code absente du registre : %s"), Key);
		}
	}
	for (const TCHAR* Species : GSpeciesNames)
	{
		for (const TCHAR* Kind : { TEXT("Idle"), TEXT("Alerte"), TEXT("Attaque"), TEXT("Douleur"), TEXT("Mort") })
		{
			if (!Registry.Contains(FName(*FString::Printf(TEXT("Animal.%s.%s"), Species, Kind))))
			{
				++MissingKeys;
			}
		}
	}
	TestCheck(MissingKeys == 0, FString::Printf(TEXT("toutes les clés jouées par le code existent (%d absente(s))"), MissingKeys));
	TestCheck(USelvaAudioSettings::Get()->VolumeMix.LoadSynchronous() != nullptr, TEXT("mix de volumes SM_SelvaVolumes"));
	int32 Classes = 0;
	for (int32 Index = 0; Index < static_cast<int32>(ESelvaSoundCategory::Count); ++Index)
	{
		const FString Name = FString::Printf(TEXT("SC_%s"), GetCategoryName(static_cast<ESelvaSoundCategory>(Index)));
		Classes += LoadObject<USoundClass>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), *USelvaAudioSettings::Get()->ClassFolder, *Name, *Name)) ? 1 : 0;
	}
	TestCheck(Classes == static_cast<int32>(ESelvaSoundCategory::Count), FString::Printf(TEXT("classes de son (%d/6)"), Classes));

	// 2. Points d'accroche : étapes chronométrées (marche, arbre, interface, ambiance, musique, faune, chantier).
	ResetRequestCounts();
	SoundTestStep(PC, 0);
}

void USelvaAudioSubsystem::SoundTestStep(TWeakObjectPtr<APlayerController> WeakPC, int32 Step)
{
	UWorld* World = GetWorld();
	ASelvaPlayerController* PC = Cast<ASelvaPlayerController>(WeakPC.Get());
	ASelvaCharacter* Pawn = PC ? Cast<ASelvaCharacter>(PC->GetPawn()) : nullptr;
	if (!World || !PC || !Pawn)
	{
		TestCheck(false, TEXT("joueur présent pour les points d'accroche"));
		UE_LOG(LogSelva, Log, TEXT("[SonTest] terminé : %d OK, %d échec(s)"), TestOk, TestFail);
		return;
	}
	auto Next = [this, WeakPC, Step](float Delay)
	{
		FTimerHandle Handle;
		GetWorld()->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateUObject(this, &USelvaAudioSubsystem::SoundTestStep, WeakPC, Step + 1), Delay, false);
	};
	auto CountPrefix = [this](const TCHAR* Prefix)
	{
		int32 N = 0;
		for (const TPair<FName, int32>& Pair : RequestCounts)
		{
			N += Pair.Key.ToString().StartsWith(Prefix) ? Pair.Value : 0;
		}
		return N;
	};
	ASelvaGameState* GS = ASelvaGameState::Get(World);

	switch (Step)
	{
	case 0:
		// Marche : 2,5 s vers l'avant (pas) ; un saut (saut + atterrissage).
		bTestWalking = true;
		{
			const FName Surface = DebugSurfaceKey(Pawn);
			TestCheck(!Surface.IsNone(), FString::Printf(TEXT("surface sous le joueur : %s"), *Surface.ToString()));
		}
		// Buisson de test (repère SelvaVeg) sur le chemin : on doit l'entendre en le traversant.
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			const FVector At = Pawn->GetActorLocation() + Pawn->GetActorForwardVector() * 150.f;
			if (AStaticMeshActor* Bush = World->SpawnActor<AStaticMeshActor>(At, FRotator::ZeroRotator, Params))
			{
				Bush->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
				Bush->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
				Bush->GetStaticMeshComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Bush->SetActorScale3D(FVector(1.f, 3.f, 2.f));
				Bush->Tags.Add(TEXT("SelvaVeg"));
				Bush->SetLifeSpan(6.f);
				RebuildVegetation();
			}
		}
		TestWalkUntil = World->GetTimeSeconds() + 2.5f;
		Next(2.8f);
		break;
	case 1:
		TestCheck(CountPrefix(TEXT("Pas.")) >= 2, FString::Printf(TEXT("pas joués en marchant (%d)"), CountPrefix(TEXT("Pas."))));
		TestCheck(CountPrefix(TEXT("Veg.")) >= 1, FString::Printf(TEXT("buisson traversé entendu (%d)"), CountPrefix(TEXT("Veg."))));
		TestCheck(VegetationKeyAt(FVector(1.e7f), 10.f).IsNone(), TEXT("pas de végétation loin de tout"));
		Pawn->Jump();
		Next(1.6f);
		break;
	case 2:
		TestCheck(GetRequestCount(TEXT("Pas.Saut")) + GetRequestCount(TEXT("Pas.Atterrissage")) >= 1,
			FString::Printf(TEXT("saut entendu (saut %d, atterrissage %d)"), GetRequestCount(TEXT("Pas.Saut")), GetRequestCount(TEXT("Pas.Atterrissage"))));
		// Arbre : le serveur abat l'arbre le plus proche (coups, craquement, chute, impact).
		{
			ASelvaTree* Best = nullptr;
			float BestDist = MAX_flt;
			for (TActorIterator<ASelvaTree> It(World); It; ++It)
			{
				const float D = FVector::Dist(It->GetActorLocation(), Pawn->GetActorLocation());
				if (!It->IsFelled() && D < BestDist)
				{
					Best = *It;
					BestDist = D;
				}
			}
			if (!Best)
			{
				// Carte sans arbre abattable (L_Ile : végétation en foliage) : ces vérifications sont faites sur L_Sandbox.
				UE_LOG(LogSelva, Log, TEXT("[SonTest]   pas d'arbre abattable sur cette carte : sons d'arbre non vérifiés ici"));
				bTestNoTree = true;
			}
			else
			{
				Best->ApplyChop(Best->GetMaxHealth() * 2.f, Pawn->GetActorLocation());
			}
		}
		// Interface : sac, carte.
		PC->OpenBag();
		PC->CloseBag();
		PC->OpenMap();
		PC->CloseMap();
		Next(4.5f);
		break;
	case 3:
		if (!bTestNoTree)
		{
			TestCheck(GetRequestCount(TEXT("Arbre.Hache")) >= 1, TEXT("coup de hache dans l'arbre"));
			TestCheck(GetRequestCount(TEXT("Arbre.Craque")) >= 1 && GetRequestCount(TEXT("Arbre.Chute")) >= 1, TEXT("arbre qui craque et tombe"));
			TestCheck(GetRequestCount(TEXT("Arbre.Impact")) >= 1, TEXT("tronc qui frappe le sol"));
		}
		TestCheck(GetRequestCount(TEXT("Sac.Ouvre")) >= 1 && GetRequestCount(TEXT("Sac.Ferme")) >= 1, TEXT("sac ouvert et fermé"));
		TestCheck(GetRequestCount(TEXT("UI.Carte")) >= 1, TEXT("carte ouverte"));
		// Ambiances : jour, puis nuit et pluie forte.
		TestCheck(GetLayerVolume(TEXT("Amb.JungleJour")) + GetLayerVolume(TEXT("Amb.JungleNuit")) > 0.5f, TEXT("ambiance de jungle active"));
		if (GS)
		{
			GS->SkipToHour(23.f);
		}
		SetRainIntensity(0.9f);
		Next(1.5f);
		break;
	case 4:
		TestCheck(GetLayerVolume(TEXT("Amb.JungleNuit")) > 0.3f, FString::Printf(TEXT("ambiance de nuit (%.2f)"), GetLayerVolume(TEXT("Amb.JungleNuit"))));
		TestCheck(GetLayerVolume(TEXT("Amb.PluieForte")) > 0.3f, FString::Printf(TEXT("pluie forte (%.2f)"), GetLayerVolume(TEXT("Amb.PluieForte"))));
		SetRainIntensity(0.f);
		if (GS)
		{
			GS->SkipToHour(12.f);
		}
		// Musique : intensité forcée au maximum.
		SetMusicIntensityOverride(1.f);
		Next(2.f);
		break;
	case 5:
		TestCheck(GetLayerVolume(TEXT("Mus.Combat")) > 0.5f, TEXT("musique de combat à intensité haute"));
		TestCheck(GetRequestCount(TEXT("Mus.Danger")) >= 1, TEXT("stinger de danger"));
		TestCheck(CombatDuck < 0.75f, FString::Printf(TEXT("ambiance effacée sous la musique de combat (%.2f)"), CombatDuck));
		if (UGameplayStatics::GetCurrentLevelName(World, true).Contains(TEXT("Ile")))
		{
			TestCheck(GetLayerVolume(TEXT("Amb.Mer")) > 0.05f, FString::Printf(TEXT("ressac sur l'île (%.2f)"), GetLayerVolume(TEXT("Amb.Mer"))));
		}
		SetMusicIntensityOverride(-1.f);
		// Faune : un pécari passe en alerte puis est blessé (cri d'alerte, cri de douleur).
		{
			const FVector Spot = Pawn->GetActorLocation() + Pawn->GetActorForwardVector() * 800.f;
			if (ASelvaAnimal* Animal = ASelvaAnimal::SpawnAnimal(World, ESelvaAnimalSpecies::Peccary, Spot, 0.f))
			{
				Animal->bTestCalm = true;
				FTimerHandle Handle;
				TWeakObjectPtr<ASelvaAnimal> WeakAnimal = Animal;
				TWeakObjectPtr<ASelvaCharacter> WeakPawn = Pawn;
				World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([WeakAnimal, WeakPawn]()
				{
					if (ASelvaAnimal* A = WeakAnimal.Get())
					{
						A->ForceStateForTest(ESelvaAnimalState::Alert, WeakPawn.Get());
					}
				}), 0.4f, false);
				FTimerHandle HurtHandle;
				World->GetTimerManager().SetTimer(HurtHandle, FTimerDelegate::CreateLambda([WeakAnimal, WeakPawn]()
				{
					if (ASelvaAnimal* A = WeakAnimal.Get())
					{
						A->TakeDamage(5.f, FDamageEvent(), WeakPawn.IsValid() ? WeakPawn->GetController() : nullptr, WeakPawn.Get());
					}
				}), 0.9f, false);
			}
			else
			{
				TestCheck(false, TEXT("pécari de test posé"));
			}
		}
		// Chantier : un plan posé, puis des bûches déposées.
		PC->SelvaSpawnPlans(2); // Abri, puis Mur (formes simples : sans dépendre des modèles Fab)
		Next(1.5f);
		break;
	case 6:
		TestCheck(GetRequestCount(TEXT("Animal.Peccary.Alerte")) >= 1, TEXT("pécari : cri d'alerte"));
		TestCheck(GetRequestCount(TEXT("Animal.Peccary.Douleur")) >= 1, TEXT("pécari : cri de douleur"));
		{
			ASelvaBuildSite* Site = nullptr;
			for (TActorIterator<ASelvaBuildSite> It(World); It; ++It)
			{
				if (!It->IsPreview() && !It->IsComplete() && (!Site || It->GetRecipeId() == FName(TEXT("Mur"))))
				{
					Site = *It;
				}
			}
			TestCheck(Site != nullptr, TEXT("chantier de test"));
			if (Site)
			{
				for (int32 I = 0; I < 4; ++I)
				{
					ESelvaResource Needed;
					const bool bNeeds = Site->GetNeededResource(Needed);
					const ESelvaActionResult Result = bNeeds ? Site->DepositResource(Needed) : ESelvaActionResult::Invalid;
					UE_LOG(LogSelva, Log, TEXT("[SonTest]   dépôt %d sur %s : attendu %d, résultat %d"), I, *Site->GetName(), bNeeds ? static_cast<int32>(Needed) : -1, static_cast<int32>(Result));
				}
			}
		}
		Next(1.f);
		break;
	case 7:
		TestCheck(GetRequestCount(TEXT("Constr.Plan")) >= 1, TEXT("plan posé"));
		TestCheck(GetRequestCount(TEXT("Constr.Depot")) + GetRequestCount(TEXT("Constr.Piece")) >= 1, TEXT("dépôt sur le chantier"));
		// Un son joué « pour tous » depuis le serveur passe par le GameState.
		{
			const int32 Before = GetRequestCount(TEXT("Impact.Bois"));
			SelvaSound::PlayAtAll(World, TEXT("Impact.Bois"), Pawn->GetActorLocation(), nullptr);
			SelvaSound::PlayAtAll(World, TEXT("Impact.Bois"), Pawn->GetActorLocation(), Pawn); // déjà joué en local : ignoré
			TestCheck(GetRequestCount(TEXT("Impact.Bois")) == Before + 1, TEXT("son pour tous : joué une fois, pas de double lecture chez l'auteur"));
		}
		UE_LOG(LogSelva, Log, TEXT("[SonTest] terminé : %d OK, %d échec(s)"), TestOk, TestFail);
		bTestWalking = false;
		bTestNoTree = false;
		break;
	default:
		break;
	}
}

bool USelvaAudioLibrary::SetPhysicalMaterialSurface(UPhysicalMaterial* Material, int32 SurfaceIndex)
{
	if (!Material || SurfaceIndex < 0 || SurfaceIndex >= static_cast<int32>(SurfaceType_Max))
	{
		return false;
	}
	Material->Modify();
	Material->SurfaceType = static_cast<EPhysicalSurface>(SurfaceIndex);
	Material->MarkPackageDirty();
	return true;
}
