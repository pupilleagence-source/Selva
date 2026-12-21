// Selva - première nuit : des silhouettes observent le camp sans attaquer (voir SelvaFirstNight.h).

#include "SelvaFirstNight.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaAudio.h"
#include "SelvaCaveActors.h"
#include "SelvaEnemyAIController.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaEnemyDirector.h"
#include "SelvaGameState.h"
#include "SelvaLightSubsystem.h"
#include "SelvaSquad.h"
#include "SelvaVoice.h"

bool USelvaFirstNight::bFastForTest = false;

namespace
{
	TAutoConsoleVariable<int32> CVarFirstNight(TEXT("Selva.PremiereNuit"), 1,
		TEXT("1 : la première nuit, des silhouettes observent le camp sans attaquer (cartes de partie normale). 0 : rien."));

	constexpr float FNThinkInterval = 0.5f;
	/** Obscurité à partir de laquelle la première nuit commence (0 jour, 1 nuit). */
	constexpr float FNNightStartAlpha = 0.6f;
	/** Le feu de camp sert de camp s'il est à moins de 40 m d'un joueur. */
	constexpr float FNCampFireSearch = 4000.f;
	/** Apparition hors de vue, entre 35 et 50 m du camp. */
	constexpr float FNSpawnMinDistance = 3500.f;
	constexpr float FNSpawnMaxDistance = 5000.f;
	/** Les sons viennent de la bouche de G1 quand un joueur en est à moins de 60 m. */
	constexpr float FNG1SoundRadius = 6000.f;
	/** À l'aube, une silhouette disparaît hors de vue et à plus de 30 m de tous ; au bout de 4 min, quoi qu'il arrive. */
	constexpr float FNLeaveHiddenDistance = 3000.f;
	constexpr float FNLeaveMaxSeconds = 240.f;
	/** Clé du registre des sons pour les coups sur le bois (à remplir avec un son de banque gratuite), sinon un craquement. */
	const FName FNKnockSoundKey(TEXT("Nuit.CoupsBois"));
	const FName FNKnockFallbackKey(TEXT("Amb.Craquement"));
	const FName FNWhisperKey(TEXT("Mutant.Chuchote"));

	USelvaFirstNight* FindFirstNight(UWorld* World)
	{
		USelvaFirstNight* FN = World ? USelvaFirstNight::Get(World) : nullptr;
		if (!FN || World->GetNetMode() == NM_Client)
		{
			UE_LOG(LogSelva, Warning, TEXT("[PremiereNuit] commande réservée à l'hôte d'une partie en cours"));
			return nullptr;
		}
		return FN;
	}

	FAutoConsoleCommandWithWorldAndArgs GFirstNightGoCmd(TEXT("Selva.PremiereNuit.Go"),
		TEXT("Selva.PremiereNuit.Go : lance la première nuit tout de suite (silhouettes autour du camp), quelle que soit l'heure."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (USelvaFirstNight* FN = FindFirstNight(World))
			{
				FN->ForceStart();
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs GFirstNightStopCmd(TEXT("Selva.PremiereNuit.Stop"),
		TEXT("Selva.PremiereNuit.Stop : les silhouettes partent (comme à l'aube)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (USelvaFirstNight* FN = FindFirstNight(World))
			{
				FN->ForceLeave(TEXT("commande"));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs GFirstNightStateCmd(TEXT("Selva.PremiereNuit.Etat"),
		TEXT("Selva.PremiereNuit.Etat : étape, camp observé, silhouettes, sons joués."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (USelvaFirstNight* FN = FindFirstNight(World))
			{
				FN->LogState();
			}
		}));
}

USelvaFirstNight* USelvaFirstNight::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<USelvaFirstNight>() : nullptr;
}

bool USelvaFirstNight::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
}

bool USelvaFirstNight::IsTickable() const
{
	const UWorld* World = GetWorld();
	return World && World->GetNetMode() != NM_Client && !IsTemplate();
}

TStatId USelvaFirstNight::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USelvaFirstNight, STATGROUP_Tickables);
}

const TCHAR* USelvaFirstNight::StageName(ESelvaFirstNightStage S)
{
	switch (S)
	{
	case ESelvaFirstNightStage::Watching: return TEXT("les silhouettes observent");
	case ESelvaFirstNightStage::Leaving: return TEXT("les silhouettes partent");
	case ESelvaFirstNightStage::Done: return TEXT("finie");
	default: return TEXT("en attente de la nuit 1");
	}
}

bool USelvaFirstNight::IsHoldingDirector(const UObject* WorldContext)
{
	const USelvaFirstNight* FN = Get(WorldContext);
	return FN && (FN->Stage == ESelvaFirstNightStage::Watching || FN->Stage == ESelvaFirstNightStage::Leaving);
}

bool USelvaFirstNight::IsEnabledHere() const
{
	if (bForced)
	{
		return true;
	}
	if (CVarFirstNight.GetValueOnGameThread() == 0 || USelvaEnemyDirector::bAutoSpawnOff)
	{
		return false;
	}
	const UWorld* World = GetWorld();
	return USelvaEnemyDirector::IsDirectorMap(World) && ASelvaCaveThreshold::IsSurfaceWorld(World);
}

bool USelvaFirstNight::IsFirstNightNow() const
{
	// Le jour change à l'aube : la nuit du jour 1 va du crépuscule du jour 1 à l'aube du jour 2.
	const ASelvaGameState* GS = ASelvaGameState::Get(this);
	return GS && GS->CurrentDay == 1 && GS->GetNightAlpha() >= FNNightStartAlpha;
}

void USelvaFirstNight::GetPlayerPawns(TArray<APawn*>& Out) const
{
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Pawn = It->Get() ? It->Get()->GetPawn() : nullptr;
		if (SelvaAI::IsLivingPlayerPawn(Pawn))
		{
			Out.Add(Pawn);
		}
	}
}

int32 USelvaFirstNight::WantedSquads() const
{
	TArray<APawn*> Players;
	GetPlayerPawns(Players);
	return Players.Num() >= 3 ? 2 : 1;
}

int32 USelvaFirstNight::LiveSquads() const
{
	int32 Count = 0;
	for (const USelvaSquad* Squad : WatchSquads)
	{
		Count += (Squad && !Squad->IsEmpty() && !Squad->IsLeavingForGood()) ? 1 : 0;
	}
	return Count;
}

void USelvaFirstNight::GetWatchers(TArray<ASelvaEnemyCharacter*>& Out) const
{
	for (TActorIterator<ASelvaEnemyCharacter> It(GetWorld()); It; ++It)
	{
		const ASelvaEnemyAIController* AI = Cast<ASelvaEnemyAIController>(It->GetController());
		const USelvaSquad* Squad = AI ? AI->GetSquad() : nullptr;
		if (!It->IsDead() && Squad && Squad->IsWatchOnly()
			&& WatchSquads.ContainsByPredicate([Squad](const TObjectPtr<USelvaSquad>& S) { return S.Get() == Squad; }))
		{
			Out.Add(*It);
		}
	}
}

void USelvaFirstNight::UpdateFocus()
{
	TArray<APawn*> Players;
	GetPlayerPawns(Players);
	if (Players.Num() == 0)
	{
		return;
	}
	FVector Center = FVector::ZeroVector;
	for (const APawn* P : Players)
	{
		Center += P->GetActorLocation();
	}
	Center /= Players.Num();

	// Le camp : le feu allumé le plus proche du groupe, s'il est près d'un joueur.
	FVector Fire;
	float Radius = 0.f;
	bool bFire = false;
	if (const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this))
	{
		if (Lights->FindNearestFire(Center, FNCampFireSearch * 2.f, Fire, Radius))
		{
			for (const APawn* P : Players)
			{
				bFire |= FVector::Dist2D(P->GetActorLocation(), Fire) < FNCampFireSearch;
			}
		}
	}
	const FVector NewFocus = bFire ? Fire : Center;
	if (bFire != bFocusIsFire || FVector::Dist2D(NewFocus, Focus) > 1500.f)
	{
		UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] camp observé : %s %s"), bFire ? TEXT("feu de camp") : TEXT("milieu du groupe"), *NewFocus.ToCompactString());
	}
	bFocusIsFire = bFire;
	Focus = NewFocus;
	for (USelvaSquad* Squad : WatchSquads)
	{
		if (Squad && !Squad->IsLeavingForGood())
		{
			Squad->SetWatchFocus(Focus);
		}
	}
}

bool USelvaFirstNight::SpawnWatchers()
{
	USelvaEnemyDirector* Director = USelvaEnemyDirector::Get(this);
	if (!Director)
	{
		return false;
	}
	TArray<APawn*> Players;
	GetPlayerPawns(Players);
	const int32 Wanted = Players.Num() >= 2 ? 3 : 2;
	const int32 Allowed = Director->GetSpawnAllowance(nullptr, Wanted);
	if (Allowed < 2)
	{
		UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] pas de place pour un groupe (%d actifs / %d)"), Director->GetActiveCount(), Director->GetBudget());
		return false;
	}
	FVector Point;
	if (!Director->FindHiddenSpawnPoint(Focus, FNSpawnMinDistance, FNSpawnMaxDistance, Point))
	{
		UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] aucun point caché à 35-50 m du camp, nouvel essai plus tard"));
		return false;
	}
	TArray<ASelvaEnemyCharacter*> Spawned;
	ASelvaEnemyCharacter::SpawnGroup(GetWorld(), Point, Allowed, nullptr, 100.f, 400.f, &Spawned);

	// SpawnGroup forme le groupe (directeur) ; on le passe en silhouettes tout de suite, avant leur première réflexion.
	USelvaSquad* Squad = nullptr;
	for (const ASelvaEnemyCharacter* Enemy : Spawned)
	{
		const ASelvaEnemyAIController* AI = Enemy ? Cast<ASelvaEnemyAIController>(Enemy->GetController()) : nullptr;
		if (AI && AI->GetSquad())
		{
			Squad = AI->GetSquad();
			break;
		}
	}
	if (!Squad)
	{
		// Un mutant seul chasserait : on n'en garde aucun.
		for (ASelvaEnemyCharacter* Enemy : Spawned)
		{
			if (Enemy)
			{
				Enemy->Destroy();
			}
		}
		UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] groupe incomplet (%d apparu(s)), retiré"), Spawned.Num());
		return false;
	}
	Squad->SetWatchOnly(Focus);
	WatchSquads.Add(Squad);
	++SquadsSpawned;
	UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] %d silhouettes apparues hors de vue à %.0f m du camp (%s)"), Spawned.Num(),
		FVector::Dist2D(Point, Focus) / 100.f, *Squad->Describe());
	return true;
}

FName USelvaFirstNight::KnockKey() const
{
	const USelvaAudioSubsystem* Audio = USelvaAudioSubsystem::Get(this);
	return (Audio && Audio->Find(FNKnockSoundKey)) ? FNKnockSoundKey : FNKnockFallbackKey;
}

void USelvaFirstNight::TickSounds(float Step)
{
	NextSoundIn -= Step;
	if (NextSoundIn > 0.f)
	{
		return;
	}
	NextSoundIn = bFastForTest ? FMath::FRandRange(4.f, 6.f) : FMath::FRandRange(35.f, 80.f);
	TArray<ASelvaEnemyCharacter*> Watchers;
	GetWatchers(Watchers);
	if (Watchers.Num() == 0)
	{
		return;
	}
	const ASelvaEnemyCharacter* From = Watchers[FMath::RandRange(0, Watchers.Num() - 1)];
	FVector Where = From->GetActorLocation();

	// Près de G1, une fois sur deux, le bruit vient du noir de la grotte.
	TArray<APawn*> Players;
	GetPlayerPawns(Players);
	if (const ASelvaCavePortal* G1 = ASelvaCavePortal::Find(GetWorld(), TEXT("G1")))
	{
		bool bNearG1 = false;
		for (const APawn* P : Players)
		{
			bNearG1 |= FVector::Dist(P->GetActorLocation(), G1->GetActorLocation()) < FNG1SoundRadius;
		}
		if (bNearG1 && FMath::RandBool())
		{
			Where = G1->GetActorLocation();
		}
	}

	if (FMath::FRand() < 0.55f)
	{
		// Coups sur un tronc : un peu à côté, à hauteur d'homme.
		const FVector Side = FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector() * FMath::FRandRange(100.f, 300.f);
		const FName Key = KnockKey();
		SelvaSound::PlayAtAll(this, Key, Where + Side + FVector(0.f, 0.f, 60.f));
		UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] coups sur le bois (%s)"), *Key.ToString());
	}
	else
	{
		SelvaSound::PlayAtAll(this, FNWhisperKey, Where + FVector(0.f, 0.f, 60.f), nullptr, 0.8f);
		UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] chuchotement"));
	}
	++SoundsPlayed;

	// Une seule fois dans la nuit, au bout de 2 min : la forêt imite une voix (seulement si un joueur a accepté).
	if (!bVoiceDone && StageTime >= (bFastForTest ? 8.f : 120.f))
	{
		if (USelvaStolenVoiceSubsystem* Voices = USelvaStolenVoiceSubsystem::Get(this))
		{
			bVoiceDone = Voices->TryImitation(TEXT("première nuit"));
		}
		// Pas encore de voix enregistrée : on réessaie aux sons suivants, 5 fois au plus.
		bVoiceDone |= ++VoiceTries >= 5;
		if (bVoiceDone)
		{
			UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] imitation de voix : %s"), VoiceTries >= 5 ? TEXT("faite ou abandonnée (aucune voix gardée)") : TEXT("jouée"));
		}
	}
}

bool USelvaFirstNight::IsSeenByAnyPlayer(const AActor* Actor) const
{
	UWorld* World = GetWorld();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaFirstNightSeen), false, Actor);
	const FVector Point = Actor->GetActorLocation() + FVector(0.f, 0.f, 50.f);
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (!PC || !PC->GetPawn())
		{
			continue;
		}
		FVector Eye;
		FRotator Rot;
		PC->GetPlayerViewPoint(Eye, Rot);
		const bool bInFront = FVector::DotProduct((Point - Eye).GetSafeNormal(), Rot.Vector()) > FMath::Cos(FMath::DegreesToRadians(70.f));
		FHitResult Block;
		if (bInFront && !World->LineTraceSingleByChannel(Block, Eye, Point, ECC_WorldStatic, Params))
		{
			return true;
		}
	}
	return false;
}

void USelvaFirstNight::TickLeaving()
{
	TArray<ASelvaEnemyCharacter*> Watchers;
	GetWatchers(Watchers);
	TArray<APawn*> Players;
	GetPlayerPawns(Players);
	for (ASelvaEnemyCharacter* Enemy : Watchers)
	{
		float Nearest = 1.e9f;
		for (const APawn* P : Players)
		{
			Nearest = FMath::Min(Nearest, float(FVector::Dist2D(P->GetActorLocation(), Enemy->GetActorLocation())));
		}
		const bool bGone = (bFastForTest && StageTime > 6.f) || StageTime > FNLeaveMaxSeconds
			|| (Nearest > FNLeaveHiddenDistance && !IsSeenByAnyPlayer(Enemy));
		if (bGone)
		{
			UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] %s disparaît (à %.0f m du joueur le plus proche)"), *Enemy->GetName(), Nearest / 100.f);
			Enemy->Destroy();
		}
	}
	TArray<ASelvaEnemyCharacter*> Left;
	GetWatchers(Left);
	if (Left.Num() == 0)
	{
		Stage = ESelvaFirstNightStage::Done;
		StageTime = 0.f;
		WatchSquads.Reset();
		UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] finie : plus aucune silhouette (%d groupe(s), %d son(s))"), SquadsSpawned, SoundsPlayed);
	}
}

void USelvaFirstNight::Tick(float DeltaTime)
{
	ThinkLeft -= DeltaTime;
	if (ThinkLeft > 0.f)
	{
		return;
	}
	const float Step = FNThinkInterval - ThinkLeft;
	ThinkLeft = FNThinkInterval;
	StageTime += Step;

	switch (Stage)
	{
	case ESelvaFirstNightStage::Waiting:
	{
		if (!IsEnabledHere())
		{
			return;
		}
		const ASelvaGameState* GS = ASelvaGameState::Get(this);
		if (!GS)
		{
			return;
		}
		if (!bForced && GS->CurrentDay > 1)
		{
			// Partie reprise après la première nuit (ou nuit passée à dormir) : rien à faire.
			Stage = ESelvaFirstNightStage::Done;
			UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] déjà passée (jour %d)"), GS->CurrentDay);
			return;
		}
		TArray<APawn*> Players;
		GetPlayerPawns(Players);
		if (Players.Num() == 0 || (!bForced && !IsFirstNightNow()))
		{
			return;
		}
		Stage = ESelvaFirstNightStage::Watching;
		StageTime = 0.f;
		NextSpawnIn = bFastForTest ? 2.f : FMath::FRandRange(20.f, 60.f);
		NextSoundIn = bFastForTest ? 5.f : FMath::FRandRange(45.f, 90.f);
		UpdateFocus();
		UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] la nuit tombe : des silhouettes vont observer le camp (%s)"), bForced ? TEXT("forcée") : TEXT("nuit du jour 1"));
		break;
	}

	case ESelvaFirstNightStage::Watching:
		UpdateFocus();
		if (!bForced && !IsFirstNightNow())
		{
			ForceLeave(TEXT("l'aube"));
			break;
		}
		NextSpawnIn -= Step;
		if (NextSpawnIn <= 0.f)
		{
			// Au plus 2 groupes de plus que voulu dans la nuit (s'ils se font tuer).
			if (LiveSquads() < WantedSquads() && SquadsSpawned < WantedSquads() + 2)
			{
				NextSpawnIn = SpawnWatchers() ? (bFastForTest ? 3.f : FMath::FRandRange(60.f, 120.f)) : 10.f;
			}
			else
			{
				NextSpawnIn = 10.f;
			}
		}
		TickSounds(Step);
		break;

	case ESelvaFirstNightStage::Leaving:
		TickLeaving();
		break;

	case ESelvaFirstNightStage::Done:
		break;
	}
}

void USelvaFirstNight::ForceStart()
{
	Reset();
	bForced = true;
	ThinkLeft = 0.f;
	UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] lancée à la main"));
}

void USelvaFirstNight::ForceLeave(const TCHAR* Why)
{
	if (Stage != ESelvaFirstNightStage::Watching)
	{
		return;
	}
	for (USelvaSquad* Squad : WatchSquads)
	{
		if (Squad)
		{
			Squad->LeaveForGood();
		}
	}
	Stage = ESelvaFirstNightStage::Leaving;
	StageTime = 0.f;
	UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] %s : les silhouettes partent"), Why);
}

void USelvaFirstNight::Reset()
{
	TArray<ASelvaEnemyCharacter*> Watchers;
	GetWatchers(Watchers);
	for (ASelvaEnemyCharacter* Enemy : Watchers)
	{
		Enemy->Destroy();
	}
	WatchSquads.Reset();
	Stage = ESelvaFirstNightStage::Waiting;
	bForced = false;
	bVoiceDone = false;
	StageTime = 0.f;
	NextSpawnIn = 0.f;
	NextSoundIn = 0.f;
	SquadsSpawned = 0;
	SoundsPlayed = 0;
	VoiceTries = 0;
}

void USelvaFirstNight::LogState() const
{
	TArray<ASelvaEnemyCharacter*> Watchers;
	GetWatchers(Watchers);
	UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] %s (%.0f s), camp %s %s, %d silhouette(s), %d groupe(s) apparus, %d son(s), voix %s, active ici %d"),
		StageName(Stage), StageTime, bFocusIsFire ? TEXT("feu") : TEXT("groupe"), *Focus.ToCompactString(), Watchers.Num(), SquadsSpawned,
		SoundsPlayed, bVoiceDone ? TEXT("faite") : TEXT("pas encore"), IsEnabledHere() ? 1 : 0);
	for (const USelvaSquad* Squad : WatchSquads)
	{
		if (Squad)
		{
			UE_LOG(LogSelva, Log, TEXT("[PremiereNuit]   %s, %d repli(s)"), *Squad->Describe(), Squad->GetWatchRetreats());
		}
	}
}
