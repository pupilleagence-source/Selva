// Selva - première nuit : des Enracinés observent le camp sans attaquer (voir SelvaFirstNight.h).

#include "SelvaFirstNight.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaAudio.h"
#include "SelvaBuildSite.h"
#include "SelvaCaveActors.h"
#include "SelvaEnemyAIController.h"
#include "SelvaEnemyArchetype.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaEnemyDirector.h"
#include "SelvaGameState.h"
#include "SelvaLightSubsystem.h"
#include "SelvaSquad.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaStructureRecipe.h"

bool USelvaFirstNight::bFastForTest = false;
const FName USelvaFirstNight::GiftTag(TEXT("SelvaPremiereNuitDepot"));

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
	const FName FNCrackKey(TEXT("Amb.Craquement"));
	/** Voix qui montent de la bouche de G1 (scénario : « des coups et des voix sortent des bouches de grotte »). */
	const FName FNCaveVoiceKey(TEXT("Mutant.Chuchote"));
	/** Fiche des silhouettes : des Enracinés (humains), pas des mutants. */
	const FName FNWatcherType(TEXT("enracine"));
	/** Objets laissés à l'aube : près des couchages à 40 m du camp au plus (2 au plus), sinon près du feu. */
	constexpr float FNBedSearch = 4000.f;
	constexpr int32 FNMaxBedsGifted = 2;
	/** Objet du camp déplacé à l'aube : un objet au sol à moins de 15 m du camp, posé 3 à 6 m plus loin. */
	constexpr float FNMoveSearch = 1500.f;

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
	ASelvaEnemyCharacter::SpawnGroup(GetWorld(), Point, Allowed, USelvaEnemyArchetype::GetBuiltIn(FNWatcherType), 100.f, 400.f, &Spawned);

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
		// Seul, un Enraciné chasserait (cerveau commun des ennemis) : on n'en garde aucun.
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
	return (Audio && Audio->Find(FNKnockSoundKey)) ? FNKnockSoundKey : FNCrackKey;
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

	// Près de G1, une fois sur deux, ce sont des coups ou des voix qui montent du noir de la grotte.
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
			const bool bKnock = FMath::FRand() < 0.6f;
			const FName Key = bKnock ? KnockKey() : FNCaveVoiceKey;
			SelvaSound::PlayAtAll(this, Key, G1->GetActorLocation() + FVector(0.f, 0.f, 60.f), nullptr, bKnock ? 1.f : 0.7f);
			UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] %s depuis la bouche de G1 (%s)"), bKnock ? TEXT("coups") : TEXT("voix"), *Key.ToString());
			++SoundsPlayed;
			return;
		}
	}

	// Les Enracinés ne disent rien : seulement une branche qui craque sous un pied, un peu à côté de l'un d'eux.
	const FVector Side = FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector() * FMath::FRandRange(100.f, 300.f);
	SelvaSound::PlayAtAll(this, FNCrackKey, Where + Side + FVector(0.f, 0.f, 20.f), nullptr, 0.8f);
	UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] une branche craque près de %s"), *From->GetName());
	++SoundsPlayed;
}

bool USelvaFirstNight::GroundPoint(const FVector& Near, FVector& Out) const
{
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaFirstNightGround), false);
	if (GetWorld()->LineTraceSingleByChannel(Hit, Near + FVector(0.f, 0.f, 200.f), Near - FVector(0.f, 0.f, 500.f), ECC_WorldStatic, Params))
	{
		Out = Hit.ImpactPoint;
		return true;
	}
	return false;
}

void USelvaFirstNight::LeaveSigns()
{
	UWorld* World = GetWorld();
	// 1. Couchages terminés autour du camp (les plus proches d'abord), sinon le feu ou le milieu du groupe.
	TArray<const ASelvaBuildSite*> Beds;
	for (TActorIterator<ASelvaBuildSite> It(World); It; ++It)
	{
		const ASelvaBuildSite* Site = *It;
		if (Site && !Site->IsPreview() && !Site->IsRemoved() && Site->IsComplete()
			&& Site->GetActiveFunction() == ESelvaStructureFunction::Bed
			&& FVector::Dist2D(Site->GetActorLocation(), Focus) < FNBedSearch)
		{
			Beds.Add(Site);
		}
	}
	Beds.Sort([this](const ASelvaBuildSite& A, const ASelvaBuildSite& B)
	{
		return FVector::DistSquared2D(A.GetActorLocation(), Focus) < FVector::DistSquared2D(B.GetActorLocation(), Focus);
	});
	TArray<FVector> Spots;
	for (int32 i = 0; i < Beds.Num() && i < FNMaxBedsGifted; ++i)
	{
		// À la tête du couchage, sur le côté : on le voit en se levant.
		Spots.Add(Beds[i]->GetActorLocation() + Beds[i]->GetActorRightVector() * 90.f);
	}
	if (Spots.Num() == 0)
	{
		Spots.Add(Focus + FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector() * 250.f);
	}

	// 2. Un bout de corde nouée et trois cailloux en ligne à côté : quelqu'un est venu (règle d'image des clans : ni os, ni plumes).
	for (const FVector& Spot : Spots)
	{
		FVector Ground;
		if (!GroundPoint(Spot, Ground))
		{
			continue;
		}
		const float Yaw = FMath::FRandRange(0.f, 360.f);
		const FVector Along = FRotator(0.f, Yaw, 0.f).Vector();
		if (ASelvaItemPickup* Rope = ASelvaItemPickup::SpawnPickup(World, SelvaItems::Ids::Rope, 1, Ground, Yaw))
		{
			Rope->Tags.Add(GiftTag);
			++GiftsLeft;
		}
		for (int32 k = 0; k < 3; ++k)
		{
			FVector PebbleGround;
			if (GroundPoint(Ground + FVector(0.f, 0.f, 50.f) + Along.RotateAngleAxis(90.f, FVector::UpVector) * 35.f + Along * (float(k - 1) * 18.f), PebbleGround))
			{
				if (ASelvaItemPickup* Pebble = ASelvaItemPickup::SpawnPickup(World, SelvaItems::Ids::Pebble, 1, PebbleGround, Yaw))
				{
					Pebble->Tags.Add(GiftTag);
					++GiftsLeft;
				}
			}
		}
	}

	// 3. Un objet du camp a bougé : un objet au sol près du camp, reposé 3 à 6 m plus loin.
	TArray<ASelvaItemPickup*> Loose;
	for (TActorIterator<ASelvaItemPickup> It(World); It; ++It)
	{
		ASelvaItemPickup* Item = *It;
		if (Item && !Item->IsBag() && !Item->ActorHasTag(GiftTag) && FVector::Dist2D(Item->GetActorLocation(), Focus) < FNMoveSearch)
		{
			Loose.Add(Item);
		}
	}
	if (Loose.Num() > 0)
	{
		ASelvaItemPickup* Item = Loose[FMath::RandRange(0, Loose.Num() - 1)];
		const FVector From = Item->GetActorLocation();
		FVector To;
		if (GroundPoint(From + FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector() * FMath::FRandRange(300.f, 600.f), To))
		{
			Item->SetActorLocation(To + FVector(0.f, 0.f, 5.f), false, nullptr, ETeleportType::TeleportPhysics);
			bMovedObject = true;
			UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] %s déplacé de %.1f m"), *Item->GetName(), FVector::Dist(From, To) / 100.f);
		}
	}
	UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] signes laissés : %d objet(s) près de %d %s, objet du camp déplacé : %s"),
		GiftsLeft, Spots.Num(), Beds.Num() > 0 ? TEXT("couchage(s)") : TEXT("feu / camp"), bMovedObject ? TEXT("oui") : TEXT("non (aucun objet au sol)"));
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
	if (SquadsSpawned > 0)
	{
		LeaveSigns();
	}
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
	bMovedObject = false;
	StageTime = 0.f;
	NextSpawnIn = 0.f;
	NextSoundIn = 0.f;
	SquadsSpawned = 0;
	SoundsPlayed = 0;
	GiftsLeft = 0;
}

void USelvaFirstNight::LogState() const
{
	TArray<ASelvaEnemyCharacter*> Watchers;
	GetWatchers(Watchers);
	UE_LOG(LogSelva, Log, TEXT("[PremiereNuit] %s (%.0f s), camp %s %s, %d silhouette(s), %d groupe(s) apparus, %d son(s), %d objet(s) laissé(s), objet déplacé %d, active ici %d"),
		StageName(Stage), StageTime, bFocusIsFire ? TEXT("feu") : TEXT("groupe"), *Focus.ToCompactString(), Watchers.Num(), SquadsSpawned,
		SoundsPlayed, GiftsLeft, bMovedObject ? 1 : 0, IsEnabledHere() ? 1 : 0);
	for (const USelvaSquad* Squad : WatchSquads)
	{
		if (Squad)
		{
			UE_LOG(LogSelva, Log, TEXT("[PremiereNuit]   %s, %d repli(s)"), *Squad->Describe(), Squad->GetWatchRetreats());
		}
	}
}
