// Selva - directeur des ennemis (lot 3).

#include "SelvaEnemyDirector.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaEnemyArchetype.h"
#include "SelvaCaveActors.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaFirstNight.h"

bool USelvaEnemyDirector::bAutoSpawn = false;
bool USelvaEnemyDirector::bAutoSpawnOff = false;
bool USelvaEnemyDirector::bFastCycle = false;

namespace
{
	constexpr float SquadTickInterval = 0.25f;

	TAutoConsoleVariable<FString> CVarDirectorMaps(TEXT("Selva.AI.DirectorCartes"), TEXT("L_Ile"),
		TEXT("Cartes de partie normale où le directeur fait apparaître des mutants sans option de lancement (noms courts séparés par des virgules). Lu au premier passage du directeur sur la carte."));
}

bool USelvaEnemyDirector::IsDirectorMap(const UWorld* World)
{
	if (!World)
	{
		return false;
	}
	const FString Map = UWorld::RemovePIEPrefix(World->GetMapName());
	TArray<FString> Maps;
	CVarDirectorMaps.GetValueOnGameThread().ParseIntoArray(Maps, TEXT(","), true);
	for (const FString& Entry : Maps)
	{
		if (Map.Equals(Entry.TrimStartAndEnd(), ESearchCase::IgnoreCase))
		{
			return true;
		}
	}
	return false;
}

bool USelvaEnemyDirector::IsAutoSpawnActive() const
{
	if (bAutoSpawnOff)
	{
		return false;
	}
	if (bAutoSpawn)
	{
		return true;
	}
	if (DirectorMapCache < 0)
	{
		DirectorMapCache = IsDirectorMap(GetWorld()) ? 1 : 0;
		UE_LOG(LogSelva, Log, TEXT("[Directeur] carte %s : apparitions automatiques %s"), *UWorld::RemovePIEPrefix(GetWorld()->GetMapName()),
			DirectorMapCache ? TEXT("actives (partie normale)") : TEXT("coupées (Selva.AI.Director 1 pour les forcer)"));
	}
	return DirectorMapCache == 1;
}

USelvaEnemyDirector* USelvaEnemyDirector::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<USelvaEnemyDirector>() : nullptr;
}

bool USelvaEnemyDirector::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
}

bool USelvaEnemyDirector::IsTickable() const
{
	const UWorld* World = GetWorld();
	return World && World->GetNetMode() != NM_Client && !IsTemplate();
}

TStatId USelvaEnemyDirector::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USelvaEnemyDirector, STATGROUP_Tickables);
}

const TCHAR* USelvaEnemyDirector::PhaseName(ESelvaTensionPhase P)
{
	switch (P)
	{
	case ESelvaTensionPhase::BuildUp: return TEXT("montée");
	case ESelvaTensionPhase::Peak: return TEXT("pic");
	case ESelvaTensionPhase::Relax: return TEXT("détente");
	default: return TEXT("calme");
	}
}

int32 USelvaEnemyDirector::GetPlayerCount() const
{
	int32 Count = 0;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		Count += (It->Get() && It->Get()->GetPawn()) ? 1 : 0;
	}
	return FMath::Max(1, Count);
}

int32 USelvaEnemyDirector::GetActiveCount() const
{
	int32 Count = 0;
	for (TActorIterator<ASelvaEnemyCharacter> It(GetWorld()); It; ++It)
	{
		Count += It->IsDead() ? 0 : 1;
	}
	return Count;
}

int32 USelvaEnemyDirector::GetBudget() const
{
	return FMath::Clamp(6 + FMath::Max(0, GetPlayerCount() - 2), 6, 8);
}

bool USelvaEnemyDirector::IsImpressiveTokenFree(const ASelvaEnemyCharacter* Ignore) const
{
	for (TActorIterator<ASelvaEnemyCharacter> It(GetWorld()); It; ++It)
	{
		if (*It != Ignore && !It->IsDead() && It->IsImpressive())
		{
			return false;
		}
	}
	return true;
}

int32 USelvaEnemyDirector::GetSpawnAllowance(const USelvaEnemyArchetype* Archetype, int32 Wanted) const
{
	int32 Allowed = FMath::Max(0, GetBudget() - GetActiveCount());
	if (Archetype && Archetype->bImpressive)
	{
		Allowed = IsImpressiveTokenFree() ? FMath::Min(Allowed, 1) : 0;
	}
	return FMath::Min(Allowed, Wanted);
}

USelvaSquad* USelvaEnemyDirector::CreateSquad(const TArray<ASelvaEnemyCharacter*>& Members)
{
	TArray<ASelvaEnemyCharacter*> Valid;
	for (ASelvaEnemyCharacter* Enemy : Members)
	{
		const USelvaEnemyArchetype* A = Enemy ? Enemy->GetArchetype() : nullptr;
		// Les « impressionnants » et le Souriant chassent seuls.
		if (A && !A->bImpressive && A->Behavior != ESelvaEnemyBehavior::Smiler && Enemy->GetController())
		{
			Valid.Add(Enemy);
		}
	}
	if (Valid.Num() < 2)
	{
		return nullptr;
	}
	USelvaSquad* Squad = NewObject<USelvaSquad>(this);
	Squads.Add(Squad);
	Squad->Init(NextSquadId++, Valid);
	return Squad;
}

void USelvaEnemyDirector::NotifyPlayerDamaged(float Amount)
{
	// Rapporté au nombre de joueurs : à 4, chacun peut encaisser un peu plus avant la détente.
	Tension = FMath::Clamp(Tension + Amount / 100.f * (2.f / FMath::Max(2, GetPlayerCount())), 0.f, 1.5f);
}

void USelvaEnemyDirector::SetPhase(ESelvaTensionPhase NewPhase, const TCHAR* Why)
{
	if (Phase == NewPhase)
	{
		return;
	}
	UE_LOG(LogSelva, Log, TEXT("[Directeur] %s -> %s (%s, tension %.2f, %d actifs / %d)"), PhaseName(Phase), PhaseName(NewPhase), Why,
		Tension, GetActiveCount(), GetBudget());
	Phase = NewPhase;
	PhaseTime = 0.f;
	if (NewPhase == ESelvaTensionPhase::Calm)
	{
		Tension = 0.f;
	}
}

void USelvaEnemyDirector::ForcePhase(ESelvaTensionPhase NewPhase, bool bHold)
{
	bPhaseHeld = bHold;
	SetPhase(NewPhase, TEXT("forcé"));
}

void USelvaEnemyDirector::ForceAllSquads(ESelvaSquadTactic Tactic)
{
	for (USelvaSquad* Squad : Squads)
	{
		if (Squad && !Squad->IsEmpty())
		{
			Squad->ForceTactic(Tactic);
		}
	}
}

void USelvaEnemyDirector::TickCycle(float DeltaTime)
{
	PhaseTime += DeltaTime;
	if (bPhaseHeld)
	{
		return;
	}
	const int32 Players = GetPlayerCount();
	const float Coop = 1.f + 0.15f * FMath::Max(0, Players - 2);
	bool bAnySquadHunting = false;
	for (const USelvaSquad* Squad : Squads)
	{
		// Les silhouettes de la première nuit ne comptent pas : elles ne font monter aucune tension.
		bAnySquadHunting |= Squad && !Squad->IsWatchOnly() && !Squad->IsEmpty() && Squad->GetTarget() != nullptr;
	}

	switch (Phase)
	{
	case ESelvaTensionPhase::Calm:
		Tension = FMath::Max(0.f, Tension - DeltaTime * 0.02f);
		if (bAnySquadHunting && PhaseTime >= CalmMin * Scale())
		{
			SetPhase(ESelvaTensionPhase::BuildUp, TEXT("proie repérée"));
		}
		break;
	case ESelvaTensionPhase::BuildUp:
		if (!bAnySquadHunting && PhaseTime > 10.f * Scale())
		{
			SetPhase(ESelvaTensionPhase::Calm, TEXT("plus de proie"));
		}
		else if (PhaseTime >= BuildUpDuration * Scale())
		{
			SetPhase(ESelvaTensionPhase::Peak, TEXT("montée terminée"));
		}
		break;
	case ESelvaTensionPhase::Peak:
		if (Tension >= 1.f)
		{
			SetPhase(ESelvaTensionPhase::Relax, TEXT("joueurs trop éprouvés"));
		}
		else if (PhaseTime >= PeakDuration * Coop * Scale())
		{
			SetPhase(ESelvaTensionPhase::Relax, TEXT("pic terminé"));
		}
		break;
	case ESelvaTensionPhase::Relax:
		if (PhaseTime >= RelaxDuration * Scale())
		{
			SetPhase(ESelvaTensionPhase::Calm, TEXT("détente terminée"));
		}
		break;
	}
}

bool USelvaEnemyDirector::FindHiddenSpawnPoint(const FVector& Around, float MinDistance, float MaxDistance, FVector& OutPoint) const
{
	UWorld* World = GetWorld();
	TArray<TPair<FVector, FVector>> Views; // œil, direction
	TArray<FVector> PlayerLocations;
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
		Views.Emplace(Eye, Rot.Vector());
		PlayerLocations.Add(PC->GetPawn()->GetActorLocation());
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaDirectorSpawn), false);
	for (int32 Attempt = 0; Attempt < 16; ++Attempt)
	{
		const FVector Flat = Around + FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector() * FMath::FRandRange(MinDistance, MaxDistance);
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, Flat + FVector(0.f, 0.f, 5000.f), Flat - FVector(0.f, 0.f, 5000.f), ECC_WorldStatic, Params)
			|| Hit.ImpactNormal.Z < 0.7f)
		{
			continue;
		}
		const FVector Point = Hit.ImpactPoint + FVector(0.f, 0.f, 100.f);
		bool bOk = true;
		for (const FVector& P : PlayerLocations)
		{
			bOk &= FVector::Dist2D(P, Point) >= MinDistance * 0.9f;
		}
		// Hors de la vue de chacun : derrière lui, ou caché par le décor.
		for (const TPair<FVector, FVector>& View : Views)
		{
			if (!bOk)
			{
				break;
			}
			const bool bInFront = FVector::DotProduct((Point - View.Key).GetSafeNormal(), View.Value) > FMath::Cos(FMath::DegreesToRadians(70.f));
			FHitResult Block;
			const bool bVisible = bInFront && !World->LineTraceSingleByChannel(Block, View.Key, Point, ECC_WorldStatic, Params);
			bOk &= !bVisible;
		}
		if (bOk)
		{
			OutPoint = Point;
			return true;
		}
	}
	return false;
}

void USelvaEnemyDirector::TickAutoSpawn(float DeltaTime)
{
	if (Phase != ESelvaTensionPhase::Calm && Phase != ESelvaTensionPhase::BuildUp)
	{
		return;
	}
	if (!IsAutoSpawnActive())
	{
		return;
	}
	// Première nuit : des silhouettes observent le camp, personne n'attaque (scénario de l'acte 1).
	if (USelvaFirstNight::IsHoldingDirector(this))
	{
		return;
	}
	// Lot 8 : en surface, personne avant le premier palier de sortie (15 h de jeu).
	if (ASelvaCaveThreshold::IsSurfaceWorld(GetWorld()) && ASelvaCaveThreshold::GetSurfaceTier(this) < 1)
	{
		return;
	}
	SpawnLeft -= DeltaTime;
	if (SpawnLeft > 0.f)
	{
		return;
	}
	SpawnLeft = SpawnInterval * Scale();
	const int32 Players = GetPlayerCount();
	const int32 Wanted = 3 + Players;
	const int32 Allowed = GetSpawnAllowance(nullptr, Wanted);
	if (Allowed < 2)
	{
		return; // budget plein : on attend des morts ou des départs
	}
	// Autour d'un joueur pris au hasard.
	TArray<APawn*> Pawns;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (It->Get() && SelvaAI::IsLivingPlayerPawn(It->Get()->GetPawn()))
		{
			Pawns.Add(It->Get()->GetPawn());
		}
	}
	if (Pawns.Num() == 0)
	{
		return;
	}
	const APawn* Around = Pawns[FMath::RandRange(0, Pawns.Num() - 1)];
	FVector Point;
	if (FindHiddenSpawnPoint(Around->GetActorLocation(), 4000.f, 6000.f, Point))
	{
		UE_LOG(LogSelva, Log, TEXT("[Directeur] groupe de %d hors de vue près de %s"), Allowed, *Around->GetName());
		ASelvaEnemyCharacter::SpawnGroup(GetWorld(), Point, Allowed, nullptr, 100.f, 500.f);
	}
}

void USelvaEnemyDirector::Tick(float DeltaTime)
{
	TickCycle(DeltaTime);
	TickAutoSpawn(DeltaTime);

	SquadTickLeft -= DeltaTime;
	if (SquadTickLeft <= 0.f)
	{
		const float Step = SquadTickInterval - SquadTickLeft;
		SquadTickLeft = SquadTickInterval;
		const int32 Players = GetPlayerCount();
		for (USelvaSquad* Squad : Squads)
		{
			if (Squad)
			{
				Squad->Tick(Step, Phase, Players);
			}
		}
		Squads.RemoveAll([](const USelvaSquad* Squad) { return !Squad || Squad->IsEmpty(); });
	}
}

void USelvaEnemyDirector::LogState() const
{
	UE_LOG(LogSelva, Log, TEXT("[Directeur] phase %s (%.0f s), tension %.2f, %d actifs / %d, apparitions auto %d, impressionnant libre %d"),
		PhaseName(Phase), PhaseTime, Tension, GetActiveCount(), GetBudget(), IsAutoSpawnActive() ? 1 : 0, IsImpressiveTokenFree() ? 1 : 0);
	for (const USelvaSquad* Squad : Squads)
	{
		if (Squad)
		{
			UE_LOG(LogSelva, Log, TEXT("[Directeur]   %s"), *Squad->Describe());
		}
	}
}
