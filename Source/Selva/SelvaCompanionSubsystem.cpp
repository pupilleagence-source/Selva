// Selva - compagnons IA : places, passage de main, ordres et test automatisé (voir l'en-tête).

#include "SelvaCompanionSubsystem.h"

#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "TimerManager.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaBodyAnimInstance.h"
#include "SelvaBuildCatalog.h"
#include "SelvaBuildSite.h"
#include "SelvaCharacter.h"
#include "SelvaCompanionAIController.h"
#include "SelvaCompanionSettings.h"
#include "SelvaDownedComponent.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaGameMode.h"
#include "SelvaHealthComponent.h"
#include "SelvaItemPickup.h"
#include "SelvaLog.h"
#include "SelvaPlayerState.h"
#include "SelvaResources.h"
#include "SelvaSaveSubsystem.h"
#include "SelvaScatter.h"
#include "SelvaStructureRecipe.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaTree.h"
#include "SelvaWildlifeSubsystem.h"

namespace
{
	bool IsServerWorld(const UWorld* World)
	{
		return World && World->IsGameWorld() && World->GetNetMode() != NM_Client;
	}

	/** Point au sol libre pour un pion près de Spot (nullopt si rien trouvé). */
	bool FindStandSpot(UWorld* World, const FVector& Spot, float Radius, float HalfHeight, const AActor* Ignore, FVector& Out)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaCompanionSpot), false, Ignore);
		for (int32 Index = 0; Index < 17; ++Index)
		{
			const FVector Point = Index == 0 ? Spot : Spot + FRotator(0.f, 45.f * Index, 0.f).Vector() * (Index < 9 ? 160.f : 320.f);
			FHitResult Ground;
			if (!World->LineTraceSingleByChannel(Ground, Point + FVector(0.f, 0.f, 500.f), Point - FVector(0.f, 0.f, 2000.f), ECC_WorldStatic, Params))
			{
				continue;
			}
			const FVector Candidate = Ground.ImpactPoint + FVector(0.f, 0.f, HalfHeight + 5.f);
			if (!World->OverlapBlockingTestByChannel(Candidate, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(Radius, HalfHeight), Params))
			{
				Out = Candidate;
				return true;
			}
		}
		return false;
	}

	ASelvaCharacter* GetHumanPawn(const UWorld* World, bool bHostOnly)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* PC = It->Get();
			if (PC && (!bHostOnly || PC->IsLocalController()))
			{
				if (ASelvaCharacter* Pawn = Cast<ASelvaCharacter>(PC->GetPawn()))
				{
					return Pawn;
				}
			}
		}
		return nullptr;
	}

	/** Bûches portées : passent d'un PlayerState à l'autre (elles suivent le pion). */
	void MoveLogs(ASelvaPlayerState* From, ASelvaPlayerState* To)
	{
		const int32 Logs = From ? From->GetLogCount() : 0;
		if (Logs > 0 && To && From->TrySpendLogs(Logs))
		{
			const int32 Added = To->AddLogs(Logs);
			if (Added < Logs)
			{
				From->AddLogs(Logs - Added);
			}
		}
	}
}

USelvaCompanionSubsystem* USelvaCompanionSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<USelvaCompanionSubsystem>() : nullptr;
}

bool USelvaCompanionSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
}

void USelvaCompanionSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RefillHandle);
		World->GetTimerManager().ClearTimer(TestTimer);
	}
	Super::Deinitialize();
}

// ---------------------------------------------------------------------------------------
// Places
// ---------------------------------------------------------------------------------------

void USelvaCompanionSubsystem::StartGame()
{
	UWorld* World = GetWorld();
	if (!IsServerWorld(World) || bStarted)
	{
		return;
	}
	bStarted = true;
	// Lancements scriptés (tests, captures) : pas de compagnons imprévus, sauf demande explicite.
	FString Scripted;
	bAutoFill = !FParse::Value(FCommandLine::Get(), TEXT("ExecCmds="), Scripted);
	if (FParse::Param(FCommandLine::Get(), TEXT("SelvaNoCompanions")))
	{
		bAutoFill = false;
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("SelvaCompanions")))
	{
		bAutoFill = true;
	}
	UE_LOG(LogSelva, Log, TEXT("[Compagnon] places libres tenues par des compagnons IA : %s"), bAutoFill ? TEXT("oui") : TEXT("non (lancement scripté)"));
	if (bAutoFill)
	{
		// Le temps que l'hôte ait son pion (et qu'une partie chargée soit restaurée).
		World->GetTimerManager().SetTimer(RefillHandle, FTimerDelegate::CreateUObject(this, &USelvaCompanionSubsystem::EnsureSlots), 2.f, false);
	}
}

void USelvaCompanionSubsystem::RequestRefill()
{
	UWorld* World = GetWorld();
	if (IsServerWorld(World) && bStarted && bAutoFill && !World->bIsTearingDown) // pas avant StartGame (arrivée de l'hôte)
	{
		World->GetTimerManager().SetTimer(RefillHandle, FTimerDelegate::CreateUObject(this, &USelvaCompanionSubsystem::EnsureSlots), 0.5f, false);
	}
}

void USelvaCompanionSubsystem::SetAutoFill(bool bEnable)
{
	bAutoFill = bEnable;
	if (bAutoFill)
	{
		RequestRefill();
	}
}

int32 USelvaCompanionSubsystem::GetMaxSurvivors() const
{
	const ASelvaGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<ASelvaGameMode>() : nullptr;
	return FMath::Clamp(GameMode ? GameMode->MaxPlayers : 4, 1, USelvaSurvivorProfile::GetRoster().Num());
}

void USelvaCompanionSubsystem::EnsureSlots()
{
	UWorld* World = GetWorld();
	if (!IsServerWorld(World) || World->bIsTearingDown)
	{
		return;
	}
	const ASelvaCharacter* Host = GetHumanPawn(World, false);
	if (!Host)
	{
		// Personne en jeu pour l'instant : on réessaie un peu plus tard.
		World->GetTimerManager().SetTimer(RefillHandle, FTimerDelegate::CreateUObject(this, &USelvaCompanionSubsystem::EnsureSlots), 1.f, false);
		return;
	}
	int32 Humans = 0;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		Humans += It->Get() ? 1 : 0;
	}
	const int32 Wanted = FMath::Max(0, GetMaxSurvivors() - Humans);
	TArray<ASelvaCompanionAIController*> Companions;
	GetCompanions(Companions);
	// Trop de compagnons (plus de joueurs que prévu) : le plus éloigné des joueurs s'en va.
	while (Companions.Num() > Wanted)
	{
		Companions.Sort([Host](const ASelvaCompanionAIController& A, const ASelvaCompanionAIController& B)
		{
			return FVector::DistSquared(A.GetPawn()->GetActorLocation(), Host->GetActorLocation()) > FVector::DistSquared(B.GetPawn()->GetActorLocation(), Host->GetActorLocation());
		});
		RemoveCompanion(Companions[0]);
		Companions.RemoveAt(0);
	}
	for (int32 Missing = Wanted - Companions.Num(); Missing > 0; --Missing)
	{
		if (!SpawnCompanion(NAME_None))
		{
			break;
		}
	}
}

ASelvaCompanionAIController* USelvaCompanionSubsystem::SpawnCompanion(FName SurvivorId, const FVector* Near)
{
	UWorld* World = GetWorld();
	ASelvaGameMode* GameMode = World ? World->GetAuthGameMode<ASelvaGameMode>() : nullptr;
	if (!IsServerWorld(World) || !GameMode)
	{
		return nullptr;
	}
	TSet<FName> Taken;
	GetTakenSurvivors(Taken);
	if (SurvivorId.IsNone())
	{
		for (const FName& Candidate : USelvaSurvivorProfile::GetRoster())
		{
			if (!Taken.Contains(Candidate))
			{
				SurvivorId = Candidate;
				break;
			}
		}
	}
	if (SurvivorId.IsNone() || Taken.Contains(SurvivorId) || !USelvaSurvivorProfile::GetBuiltIn(SurvivorId))
	{
		UE_LOG(LogSelva, Log, TEXT("[Compagnon] aucun survivant libre (%s)"), *SurvivorId.ToString());
		return nullptr;
	}
	// Près de l'hôte (ou du point donné), derrière lui, sur un sol libre.
	const ASelvaCharacter* Host = GetHumanPawn(World, true);
	if (!Host)
	{
		Host = GetHumanPawn(World, false);
	}
	FVector Spot = Near ? *Near : FVector::ZeroVector;
	float Yaw = 0.f;
	if (!Near && Host)
	{
		const int32 Index = USelvaSurvivorProfile::GetRoster().IndexOfByKey(SurvivorId);
		Yaw = Host->GetActorRotation().Yaw;
		Spot = Host->GetActorLocation() + FRotator(0.f, Yaw + 150.f + 30.f * Index, 0.f).Vector() * 350.f;
	}
	else if (!Near)
	{
		return nullptr;
	}
	const ACharacter* DefaultCharacter = GetDefault<ASelvaCharacter>();
	const float Radius = DefaultCharacter->GetCapsuleComponent()->GetUnscaledCapsuleRadius();
	const float HalfHeight = DefaultCharacter->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
	FVector Stand;
	if (!FindStandSpot(World, Spot, Radius, HalfHeight, nullptr, Stand))
	{
		Stand = Spot + FVector(0.f, 0.f, HalfHeight + 50.f);
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASelvaCompanionAIController* Companion = World->SpawnActor<ASelvaCompanionAIController>(ASelvaCompanionAIController::StaticClass(), Stand, FRotator::ZeroRotator, Params);
	if (!Companion)
	{
		return nullptr;
	}
	Companion->SetSurvivor(SurvivorId);
	// Même chemin qu'un joueur : pion par défaut, réglages, mort et réapparition par le GameMode.
	GameMode->RestartPlayerAtTransform(Companion, FTransform(FRotator(0.f, Yaw, 0.f), Stand));
	if (!Companion->GetPawn())
	{
		UE_LOG(LogSelva, Warning, TEXT("[Compagnon] %s : pas de pion (apparition refusée en %s)"), *SurvivorId.ToString(), *Stand.ToCompactString());
		Companion->Destroy();
		return nullptr;
	}
	Companion->SetSurvivor(SurvivorId);
	Companion->SetOrder(ESelvaCompanionOrder::Follow, nullptr, FVector::ZeroVector, nullptr);
	UE_LOG(LogSelva, Log, TEXT("[Compagnon] %s rejoint l'équipe en %s"), *SurvivorId.ToString(), *Stand.ToCompactString());
	return Companion;
}

void USelvaCompanionSubsystem::RemoveCompanion(ASelvaCompanionAIController* Companion)
{
	if (!Companion)
	{
		return;
	}
	ReleaseClaims(Companion);
	UE_LOG(LogSelva, Log, TEXT("[Compagnon] %s quitte l'équipe"), *Companion->GetSurvivorId().ToString());
	if (ASelvaCharacter* Pawn = Companion->GetCharacter())
	{
		Pawn->DropAllCarriedLogs(); // rien n'est perdu
		Companion->UnPossess();
		Pawn->Destroy();
	}
	Companion->Destroy();
}

FName USelvaCompanionSubsystem::AssignSurvivor(ASelvaPlayerState* PS)
{
	if (!PS || !PS->HasAuthority())
	{
		return NAME_None;
	}
	TSet<FName> Taken;
	for (const APlayerState* Other : GetWorld()->GetGameState() ? GetWorld()->GetGameState()->PlayerArray : TArray<TObjectPtr<APlayerState>>())
	{
		const ASelvaPlayerState* SelvaOther = Cast<ASelvaPlayerState>(Other);
		if (SelvaOther && SelvaOther != PS && !SelvaOther->IsActorBeingDestroyed() && !SelvaOther->GetSurvivorId().IsNone())
		{
			Taken.Add(SelvaOther->GetSurvivorId());
		}
	}
	if (PS->GetSurvivorId().IsNone() || Taken.Contains(PS->GetSurvivorId()))
	{
		PS->SetSurvivorId(NAME_None);
		for (const FName& Candidate : USelvaSurvivorProfile::GetRoster())
		{
			if (!Taken.Contains(Candidate))
			{
				PS->SetSurvivorId(Candidate);
				break;
			}
		}
		if (PS->GetSurvivorId().IsNone())
		{
			PS->SetSurvivorId(USelvaSurvivorProfile::GetRoster()[0]); // plus de joueurs que de survivants
		}
		PS->ForceNetUpdate();
	}
	UE_LOG(LogSelva, Log, TEXT("[Compagnon] %s incarne %s"), *PS->GetPlayerName(), *PS->GetSurvivorId().ToString());
	return PS->GetSurvivorId();
}

bool USelvaCompanionSubsystem::TakeOverCompanion(APlayerController* PC, ASelvaCompanionAIController* Preferred)
{
	UWorld* World = GetWorld();
	if (!IsServerWorld(World) || !PC || PC->GetPawn())
	{
		return false;
	}
	ASelvaPlayerState* HumanPS = PC->GetPlayerState<ASelvaPlayerState>();
	TArray<ASelvaCompanionAIController*> Companions;
	GetCompanions(Companions);
	Companions.RemoveAll([](const ASelvaCompanionAIController* C)
	{
		const ASelvaCharacter* Pawn = C->GetCharacter();
		return !Pawn || !Pawn->GetSurvival() || Pawn->GetSurvival()->IsDead();
	});
	if (Companions.IsEmpty())
	{
		return false;
	}
	ASelvaCompanionAIController* Chosen = Preferred && Companions.Contains(Preferred) ? Preferred : nullptr;
	if (!Chosen && HumanPS && !HumanPS->GetSurvivorId().IsNone())
	{
		Chosen = FindCompanion(HumanPS->GetSurvivorId()); // son personnage d'avant (retour en partie)
		Chosen = Companions.Contains(Chosen) ? Chosen : nullptr;
	}
	if (!Chosen)
	{
		const TArray<FName>& Roster = USelvaSurvivorProfile::GetRoster();
		Companions.Sort([&Roster](const ASelvaCompanionAIController& A, const ASelvaCompanionAIController& B)
		{
			return Roster.IndexOfByKey(A.GetSurvivorId()) < Roster.IndexOfByKey(B.GetSurvivorId());
		});
		Chosen = Companions[0];
	}
	ASelvaCharacter* Pawn = Chosen->GetCharacter();
	const FName SurvivorId = Chosen->GetSurvivorId();
	// Partie chargée et fiche en attente pour ce joueur : sa fiche s'applique au pion (position, survie, sac),
	// puis il reçoit en plus ce que portait le compagnon (rien n'est perdu).
	USelvaSaveSubsystem* SaveSystem = USelvaSaveSubsystem::Get(this);
	const bool bHasRecord = SaveSystem && SaveSystem->HasPendingRecord(PC);
	ReleaseClaims(Chosen);
	MoveLogs(Chosen->GetSelvaPlayerState(), HumanPS); // les bûches restent avec le pion
	Chosen->UnPossess();
	Chosen->Destroy();
	if (HumanPS)
	{
		HumanPS->SetSurvivorId(SurvivorId);
		HumanPS->ForceNetUpdate();
	}
	PC->Possess(Pawn);
	PC->ClientSetRotation(Pawn->GetActorRotation(), true);
	UE_LOG(LogSelva, Log, TEXT("[Compagnon] %s prend la place de %s en %s"), *GetNameSafe(PC), *SurvivorId.ToString(), *Pawn->GetActorLocation().ToCompactString());
	// Partie chargée : sa fiche (position, survie, affaires) s'applique comme à une apparition.
	if (SaveSystem)
	{
		FSelvaSavedPlayer Body;
		if (bHasRecord)
		{
			Body = SaveSystem->CapturePlayer(PC);
			Body.PlayerName = SurvivorId.ToString();
		}
		SaveSystem->OnPlayerSpawned(PC);
		if (bHasRecord)
		{
			SaveSystem->GiveBelongings(PC, Body);
		}
	}
	return true;
}

bool USelvaCompanionSubsystem::ReleaseToCompanion(APlayerController* PC)
{
	UWorld* World = GetWorld();
	ASelvaCharacter* Pawn = PC ? Cast<ASelvaCharacter>(PC->GetPawn()) : nullptr;
	if (!IsServerWorld(World) || World->bIsTearingDown || !bAutoFill || !Pawn || !Pawn->GetSurvival() || Pawn->GetSurvival()->IsDead())
	{
		return false;
	}
	ASelvaPlayerState* HumanPS = PC->GetPlayerState<ASelvaPlayerState>();
	FName SurvivorId = HumanPS ? HumanPS->GetSurvivorId() : NAME_None;
	if (SurvivorId.IsNone() || FindCompanion(SurvivorId))
	{
		return false;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASelvaCompanionAIController* Companion = World->SpawnActor<ASelvaCompanionAIController>(ASelvaCompanionAIController::StaticClass(), Pawn->GetActorLocation(), Pawn->GetActorRotation(), Params);
	if (!Companion)
	{
		return false;
	}
	MoveLogs(HumanPS, Companion->GetSelvaPlayerState());
	if (HumanPS)
	{
		HumanPS->SetSurvivorId(NAME_None); // la place est rendue
	}
	PC->UnPossess();
	Companion->SetSurvivor(SurvivorId);
	Companion->Possess(Pawn);
	Companion->SetOrder(ESelvaCompanionOrder::Follow, nullptr, FVector::ZeroVector, nullptr);
	UE_LOG(LogSelva, Log, TEXT("[Compagnon] %s part : %s reprend sa place en %s"), *GetNameSafe(PC), *SurvivorId.ToString(), *Pawn->GetActorLocation().ToCompactString());
	return true;
}

bool USelvaCompanionSubsystem::SwapWithCompanion(APlayerController* PC, ASelvaCompanionAIController* Companion)
{
	ASelvaCharacter* HumanPawn = PC ? Cast<ASelvaCharacter>(PC->GetPawn()) : nullptr;
	ASelvaCharacter* CompanionPawn = Companion ? Companion->GetCharacter() : nullptr;
	ASelvaPlayerState* HumanPS = PC ? PC->GetPlayerState<ASelvaPlayerState>() : nullptr;
	ASelvaPlayerState* CompanionPS = Companion ? Companion->GetSelvaPlayerState() : nullptr;
	if (!IsServerWorld(GetWorld()) || !HumanPawn || !CompanionPawn || !HumanPS || !CompanionPS)
	{
		return false;
	}
	const FName HumanId = HumanPS->GetSurvivorId();
	const FName CompanionId = Companion->GetSurvivorId();
	// Les bûches suivent les pions : échange des compteurs.
	const int32 HumanLogs = HumanPS->GetLogCount();
	const int32 CompanionLogs = CompanionPS->GetLogCount();
	HumanPS->TrySpendLogs(HumanLogs);
	CompanionPS->TrySpendLogs(CompanionLogs);
	ReleaseClaims(Companion);
	Companion->UnPossess();
	PC->UnPossess();
	PC->Possess(CompanionPawn);
	PC->ClientSetRotation(CompanionPawn->GetActorRotation(), true);
	Companion->SetSurvivor(HumanId);
	Companion->Possess(HumanPawn);
	HumanPS->SetSurvivorId(CompanionId);
	HumanPS->ForceNetUpdate();
	HumanPS->AddLogs(CompanionLogs);
	CompanionPS->AddLogs(HumanLogs);
	Companion->SetOrder(ESelvaCompanionOrder::Follow, CompanionPawn, FVector::ZeroVector, nullptr);
	UE_LOG(LogSelva, Log, TEXT("[Compagnon] %s devient %s, son ancien pion passe à %s"), *GetNameSafe(PC), *CompanionId.ToString(), *HumanId.ToString());
	return true;
}

void USelvaCompanionSubsystem::GetCompanions(TArray<ASelvaCompanionAIController*>& Out) const
{
	Out.Reset();
	if (const UWorld* World = GetWorld())
	{
		for (TActorIterator<ASelvaCompanionAIController> It(World); It; ++It)
		{
			if (IsValid(*It) && !It->IsActorBeingDestroyed() && It->GetCharacter())
			{
				Out.Add(*It);
			}
		}
	}
}

ASelvaCompanionAIController* USelvaCompanionSubsystem::FindCompanion(FName SurvivorId) const
{
	TArray<ASelvaCompanionAIController*> All;
	GetCompanions(All);
	for (ASelvaCompanionAIController* Companion : All)
	{
		if (Companion->GetSurvivorId() == SurvivorId)
		{
			return Companion;
		}
	}
	return nullptr;
}

void USelvaCompanionSubsystem::GetTakenSurvivors(TSet<FName>& Out) const
{
	Out.Reset();
	const AGameStateBase* GameState = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	if (GameState)
	{
		for (const APlayerState* PS : GameState->PlayerArray)
		{
			const ASelvaPlayerState* SelvaPS = Cast<ASelvaPlayerState>(PS);
			if (SelvaPS && !SelvaPS->IsActorBeingDestroyed() && !SelvaPS->GetSurvivorId().IsNone())
			{
				Out.Add(SelvaPS->GetSurvivorId());
			}
		}
	}
	TArray<ASelvaCompanionAIController*> All;
	GetCompanions(All);
	for (const ASelvaCompanionAIController* Companion : All)
	{
		Out.Add(Companion->GetSurvivorId());
	}
}

// ---------------------------------------------------------------------------------------
// Ordres (validés par le serveur)
// ---------------------------------------------------------------------------------------

bool USelvaCompanionSubsystem::IssueOrder(APlayerController* Caller, ASelvaCharacter* CompanionPawn, uint8 OrderValue, const FVector& Point, AActor* Target, FString& OutMessage)
{
	UWorld* World = GetWorld();
	ASelvaCharacter* CallerPawn = Caller ? Cast<ASelvaCharacter>(Caller->GetPawn()) : nullptr;
	auto Refuse = [&](const FString& Why)
	{
		OutMessage = Why;
		UE_LOG(LogSelva, Log, TEXT("[Compagnon] ordre refusé (%s) : %s"), *GetNameSafe(Caller), *Why);
		return false;
	};
	if (!IsServerWorld(World) || !CallerPawn)
	{
		return Refuse(TEXT("pas de joueur"));
	}
	const USelvaDownedComponent* CallerDown = CallerPawn->FindComponentByClass<USelvaDownedComponent>();
	if (!CallerPawn->GetSurvival() || CallerPawn->GetSurvival()->IsDead() || (CallerDown && CallerDown->IsIncapacitated()))
	{
		return Refuse(TEXT("impossible de donner un ordre dans cet état"));
	}
	// Cadence : 5 ordres d'affilée au plus, puis 2 par seconde.
	const float Now = World->GetTimeSeconds();
	FOrderTokens& Tokens = OrderTokens.FindOrAdd(Caller);
	Tokens.Tokens = FMath::Min(5.f, Tokens.Tokens + (Now - Tokens.Time) * 2.f);
	Tokens.Time = Now;
	if (Tokens.Tokens < 1.f)
	{
		return Refuse(TEXT("trop d'ordres d'affilée"));
	}
	Tokens.Tokens -= 1.f;
	if (OrderValue >= static_cast<uint8>(ESelvaCompanionOrder::Count))
	{
		return Refuse(TEXT("ordre inconnu"));
	}
	const ESelvaCompanionOrder Order = static_cast<ESelvaCompanionOrder>(OrderValue);
	const FVector CallerLoc = CallerPawn->GetActorLocation();

	// Destinataires : le compagnon visé, ou tous ceux à portée de voix.
	TArray<ASelvaCompanionAIController*> Targets;
	if (CompanionPawn)
	{
		ASelvaCompanionAIController* Companion = ASelvaCompanionAIController::FromPawn(CompanionPawn);
		if (!Companion)
		{
			return Refuse(TEXT("ce n'est pas un compagnon"));
		}
		if (FVector::Dist(CompanionPawn->GetActorLocation(), CallerLoc) > OrderRange)
		{
			return Refuse(FString::Printf(TEXT("%s est trop loin pour t'entendre"), *Companion->GetSurvivorId().ToString()));
		}
		Targets.Add(Companion);
	}
	else
	{
		TArray<ASelvaCompanionAIController*> All;
		GetCompanions(All);
		for (ASelvaCompanionAIController* Companion : All)
		{
			if (FVector::Dist(Companion->GetPawn()->GetActorLocation(), CallerLoc) <= OrderRange)
			{
				Targets.Add(Companion);
			}
		}
		if (Targets.IsEmpty())
		{
			return Refuse(TEXT("aucun compagnon à portée"));
		}
	}

	// Point et cible selon l'ordre.
	FVector OrderPoint = FVector::ZeroVector;
	AActor* OrderTarget = nullptr;
	if (Order == ESelvaCompanionOrder::MoveTo || Order == ESelvaCompanionOrder::Gather)
	{
		OrderPoint = Point.IsNearlyZero() ? CallerLoc : Point;
		if (Order == ESelvaCompanionOrder::MoveTo && Point.IsNearlyZero())
		{
			return Refuse(TEXT("aucun point visé"));
		}
		if (FVector::Dist(OrderPoint, CallerLoc) > MaxPointDistance)
		{
			return Refuse(TEXT("point trop loin"));
		}
	}
	else if (Order == ESelvaCompanionOrder::Build)
	{
		ASelvaBuildSite* Site = Cast<ASelvaBuildSite>(Target);
		if (Target && !Site)
		{
			return Refuse(TEXT("ce n'est pas un plan"));
		}
		if (Site && (Site->IsPreview() || Site->IsRemoved() || Site->IsComplete() || FVector::Dist(Site->GetActorLocation(), CallerLoc) > MaxPointDistance))
		{
			return Refuse(TEXT("ce plan n'est pas à portée ou déjà terminé"));
		}
		if (!Site)
		{
			float BestDist = 4000.f;
			for (TActorIterator<ASelvaBuildSite> It(World); It; ++It)
			{
				ESelvaResource Needed;
				const float Dist = FVector::Dist(It->GetActorLocation(), CallerLoc);
				if (!It->IsPreview() && !It->IsRemoved() && !It->IsComplete() && It->GetNeededResource(Needed) && Dist < BestDist)
				{
					BestDist = Dist;
					Site = *It;
				}
			}
		}
		if (!Site)
		{
			return Refuse(TEXT("aucun plan à construire près de toi"));
		}
		OrderTarget = Site;
	}

	for (ASelvaCompanionAIController* Companion : Targets)
	{
		Companion->SetOrder(Order, CallerPawn, OrderPoint, OrderTarget);
	}
	OutMessage = FString::Printf(TEXT("%s : %s"), Targets.Num() == 1 ? *Targets[0]->GetSurvivorId().ToString()
		: *FString::Printf(TEXT("%d compagnons"), Targets.Num()), *SelvaCompanions::OrderName(Order));
	return true;
}

// ---------------------------------------------------------------------------------------
// Partage du travail
// ---------------------------------------------------------------------------------------

bool USelvaCompanionSubsystem::IsClaimedByOther(const AActor* Item, const AController* By) const
{
	const TWeakObjectPtr<AController>* Owner = Claims.Find(Item);
	return Owner && Owner->IsValid() && Owner->Get() != By && Owner->Get()->GetPawn();
}

void USelvaCompanionSubsystem::Claim(AActor* Item, AController* By)
{
	if (Item && By)
	{
		Claims.Add(Item, By);
	}
}

void USelvaCompanionSubsystem::ReleaseClaims(const AController* By)
{
	for (auto It = Claims.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || !It.Value().IsValid() || It.Value().Get() == By)
		{
			It.RemoveCurrent();
		}
	}
}

bool USelvaCompanionSubsystem::IsNearPile(const FVector& Point) const
{
	for (const FVector& Pile : Piles)
	{
		if (FVector::DistSquared2D(Pile, Point) < FMath::Square(300.f))
		{
			return true;
		}
	}
	return false;
}

// ---------------------------------------------------------------------------------------
// Commandes de test : Selva companion ... / Selva companiontest
// ---------------------------------------------------------------------------------------

void USelvaCompanionSubsystem::LogState() const
{
	TArray<ASelvaCompanionAIController*> All;
	GetCompanions(All);
	UE_LOG(LogSelva, Log, TEXT("[Compagnon] %d compagnon(s), remplissage auto %s, places %d"), All.Num(), bAutoFill ? TEXT("oui") : TEXT("non"), GetMaxSurvivors());
	for (const ASelvaCompanionAIController* Companion : All)
	{
		UE_LOG(LogSelva, Log, TEXT("[Compagnon]   %s"), *Companion->Describe());
	}
	if (const AGameStateBase* GameState = GetWorld()->GetGameState())
	{
		for (const APlayerState* PS : GameState->PlayerArray)
		{
			if (const ASelvaPlayerState* SelvaPS = Cast<ASelvaPlayerState>(PS); SelvaPS && !SelvaPS->IsABot())
			{
				UE_LOG(LogSelva, Log, TEXT("[Compagnon]   joueur %s : %s"), *SelvaPS->GetPlayerName(), *SelvaPS->GetSurvivorId().ToString());
			}
		}
	}
}

bool USelvaCompanionSubsystem::HandleDebugCommand(APawn* Caller, const TArray<FString>& Parts)
{
	if (Parts.IsEmpty() || !IsServerWorld(GetWorld()))
	{
		return false;
	}
	if (Parts[0] == TEXT("companiontest"))
	{
		StartTest(Caller);
		return true;
	}
	if (Parts[0] != TEXT("companion"))
	{
		return false;
	}
	APlayerController* PC = Caller ? Cast<APlayerController>(Caller->GetController()) : nullptr;
	const FString Verb = Parts.Num() > 1 ? Parts[1] : TEXT("state");
	TArray<ASelvaCompanionAIController*> Chosen;
	auto Select = [&](int32 Index)
	{
		GetCompanions(Chosen);
		if (Parts.IsValidIndex(Index) && Parts[Index] != TEXT("all"))
		{
			const FName Id = SelvaCompanions::ParseSurvivor(Parts[Index]);
			Chosen.RemoveAll([Id](const ASelvaCompanionAIController* C) { return C->GetSurvivorId() != Id; });
		}
	};
	if (Verb == TEXT("savetest"))
	{
		StartSaveTest(Caller);
	}
	else if (Verb == TEXT("spawn"))
	{
		const FName Id = Parts.Num() > 2 ? SelvaCompanions::ParseSurvivor(Parts[2]) : NAME_None;
		const FVector Near = Caller ? Caller->GetActorLocation() + Caller->GetActorForwardVector() * 300.f : FVector::ZeroVector;
		if (ASelvaCompanionAIController* Companion = SpawnCompanion(Id, Caller ? &Near : nullptr))
		{
			Companion->SetOrder(ESelvaCompanionOrder::Follow, Caller, FVector::ZeroVector, nullptr);
		}
	}
	else if (Verb == TEXT("order") && Parts.Num() >= 4)
	{
		ESelvaCompanionOrder Order;
		if (!SelvaCompanions::ParseOrder(Parts[3], Order))
		{
			UE_LOG(LogSelva, Log, TEXT("[Compagnon] ordre inconnu : %s (follow, wait, moveto, gather, build, defend, free)"), *Parts[3]);
			return true;
		}
		FVector Point = FVector::ZeroVector;
		if (Parts.Num() >= 7)
		{
			Point = FVector(FCString::Atof(*Parts[4]), FCString::Atof(*Parts[5]), FCString::Atof(*Parts[6]));
		}
		else if (Caller && (Order == ESelvaCompanionOrder::MoveTo || Order == ESelvaCompanionOrder::Gather))
		{
			Point = Caller->GetActorLocation() + Caller->GetActorForwardVector() * 800.f;
		}
		Select(2);
		const bool bAll = Parts[2] == TEXT("all");
		FString Message;
		if (bAll || Chosen.IsEmpty())
		{
			IssueOrder(PC, nullptr, static_cast<uint8>(Order), Point, nullptr, Message);
		}
		else
		{
			IssueOrder(PC, Chosen[0]->GetCharacter(), static_cast<uint8>(Order), Point, nullptr, Message);
		}
		UE_LOG(LogSelva, Log, TEXT("[Compagnon] %s"), *Message);
	}
	else if (Verb == TEXT("kill") || Verb == TEXT("down") || Verb == TEXT("remove") || Verb == TEXT("hurt"))
	{
		Select(2);
		for (ASelvaCompanionAIController* Companion : Chosen)
		{
			ASelvaCharacter* Pawn = Companion->GetCharacter();
			if (Verb == TEXT("remove"))
			{
				RemoveCompanion(Companion);
			}
			else if (Verb == TEXT("hurt") && Pawn->GetSurvival())
			{
				Pawn->GetSurvival()->ApplyDamage(Pawn->GetSurvival()->GetHealth() * 0.7f);
			}
			else if (USelvaDownedComponent* Down = Pawn->FindComponentByClass<USelvaDownedComponent>(); Verb == TEXT("down") && Down)
			{
				Pawn->GetSurvival()->ApplyDamage(1.e6f); // passe à terre (USelvaDownedComponent)
			}
			else if (Pawn->GetSurvival())
			{
				if (USelvaDownedComponent* Down2 = Pawn->FindComponentByClass<USelvaDownedComponent>())
				{
					Down2->bCanGoDown = false;
				}
				Pawn->GetSurvival()->ApplyDamage(1.e6f);
			}
		}
	}
	else if (Verb == TEXT("fill"))
	{
		const bool bWas = bAutoFill;
		bAutoFill = true;
		EnsureSlots();
		bAutoFill = bWas;
	}
	else if (Verb == TEXT("takeover") && PC)
	{
		Select(2);
		if (!Chosen.IsEmpty())
		{
			SwapWithCompanion(PC, Chosen[0]);
		}
	}
	else if (Verb == TEXT("autofill") && Parts.Num() >= 3)
	{
		SetAutoFill(FCString::Atoi(*Parts[2]) != 0);
	}
	LogState();
	return true;
}

// ---------------------------------------------------------------------------------------
// Test automatisé : Selva companiontest (sans écran, sur L_Sandbox)
// ---------------------------------------------------------------------------------------

void USelvaCompanionSubsystem::TestCheck(bool bOk, const FString& What)
{
	(bOk ? TestPassed : TestFailed)++;
	UE_LOG(LogSelva, Log, TEXT("[Test] companiontest %s : %s"), bOk ? TEXT("OK") : TEXT("ECHEC"), *What);
}

void USelvaCompanionSubsystem::HandleTestDamage(AActor* DamagedActor, float Damage, const UDamageType* DamageType, AController* InstigatedBy, AActor* DamageCauser)
{
	const APawn* CauserPawn = Cast<APawn>(DamageCauser);
	if (Damage > 0.f && (Cast<ASelvaCompanionAIController>(InstigatedBy) || ASelvaCompanionAIController::FromPawn(CauserPawn)))
	{
		TestFriendlyDamage += Damage;
		UE_LOG(LogSelva, Log, TEXT("[Test] tir ami : %s blesse %s (%.0f)"), *GetNameSafe(InstigatedBy), *GetNameSafe(DamagedActor), Damage);
	}
}

void USelvaCompanionSubsystem::StartTest(APawn* Caller)
{
#if !UE_BUILD_SHIPPING
	UWorld* World = GetWorld();
	TestPC = Caller ? Cast<APlayerController>(Caller->GetController()) : nullptr;
	if (!TestPC.IsValid())
	{
		UE_LOG(LogSelva, Warning, TEXT("[Test] companiontest : pas de joueur"));
		return;
	}
	TestPassed = 0;
	TestFailed = 0;
	TestSteps.Reset();
	TestIndex = 0;
	bTestStepStarted = false;
	OrderTokens.Reset();
	UE_LOG(LogSelva, Log, TEXT("[Test] companiontest : début"));
	// Pas de faune sauvage pendant le test : une harde qui charge ferait bouger les compagnons.
	if (USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(World))
	{
		Wildlife->SetSpawningEnabled(false);
		for (TActorIterator<ASelvaAnimal> It(World); It; ++It)
		{
			It->Destroy();
		}
	}

	auto Host = [this]() { return TestPC.IsValid() ? Cast<ASelvaCharacter>(TestPC->GetPawn()) : nullptr; };
	auto Companions = [this]()
	{
		TArray<ASelvaCompanionAIController*> All;
		GetCompanions(All);
		return All;
	};
	// Le sol sous un point. La visée descend de 20 m : elle traverse ce qui n'est pas le sol (houppiers et troncs de
	// la végétation dispersée, arbres, pions, objets mobiles) pour trouver le terrain. bOpen dit si la colonne était
	// dégagée : un point sous un houppier tombe souvent contre un tronc, injoignable pour les compagnons.
	auto Probe = [World](const FVector& Point, bool& bOpen) -> FVector
	{
		bOpen = true;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaCompanionTest), false);
		for (int32 Pass = 0; Pass < 8; ++Pass)
		{
			FHitResult Hit;
			if (!World->LineTraceSingleByChannel(Hit, Point + FVector(0.f, 0.f, 2000.f), Point - FVector(0.f, 0.f, 5000.f), ECC_WorldStatic, Params))
			{
				break;
			}
			const AActor* Actor = Hit.GetActor();
			const UPrimitiveComponent* Component = Hit.GetComponent();
			const bool bNotGround = !Actor || Actor->IsA<ASelvaScatter>() || Actor->IsA<ASelvaTree>() || Actor->IsA<APawn>()
				|| (Component && Component->Mobility == EComponentMobility::Movable);
			if (!bNotGround)
			{
				return Hit.ImpactPoint;
			}
			bOpen = false;
			if (Component)
			{
				Params.AddIgnoredComponent(Component);
			}
			else
			{
				Params.AddIgnoredActor(Actor);
			}
		}
		bOpen = false;
		return Point;
	};
	// Un point à Dist de Center, vers Yaw si la colonne y est dégagée, sinon le premier dégagé en tournant autour.
	auto OpenGround = [Probe](const FVector& Center, float Yaw, float Dist) -> FVector
	{
		FVector First = FVector::ZeroVector;
		for (int32 Try = 0; Try < 18; ++Try)
		{
			const float TryYaw = Yaw + (Try % 2 ? 1.f : -1.f) * 20.f * ((Try + 1) / 2);
			bool bOpen;
			const FVector Spot = Probe(Center + FRotator(0.f, TryYaw, 0.f).Vector() * Dist, bOpen);
			if (bOpen)
			{
				return Spot;
			}
			if (Try == 0)
			{
				First = Spot;
			}
		}
		return First;
	};
	auto MoveHost = [this, Host](const FVector& Offset)
	{
		ASelvaCharacter* H = Host();
		FVector Stand;
		const float HalfHeight = H->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		if (FindStandSpot(GetWorld(), H->GetActorLocation() + Offset, H->GetCapsuleComponent()->GetScaledCapsuleRadius(), HalfHeight, H, Stand))
		{
			H->SetActorLocation(Stand, false, nullptr, ETeleportType::TeleportPhysics);
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] l'hôte se déplace en %s"), *H->GetActorLocation().ToCompactString());
	};
	auto Elapsed = [this]() { return GetWorld()->GetTimeSeconds() - TestStepStart; };
	auto AllNear = [Host, Companions](float Range)
	{
		const ASelvaCharacter* H = Host();
		const TArray<ASelvaCompanionAIController*> All = Companions();
		if (!H || All.IsEmpty())
		{
			return false;
		}
		for (const ASelvaCompanionAIController* C : All)
		{
			if (FVector::Dist2D(C->GetPawn()->GetActorLocation(), H->GetActorLocation()) > Range)
			{
				return false;
			}
		}
		return true;
	};
	auto AllPlaced = [Companions]()
	{
		const TArray<ASelvaCompanionAIController*> All = Companions();
		for (const ASelvaCompanionAIController* C : All)
		{
			if (!C->IsAtFollowPlace())
			{
				return false;
			}
		}
		return !All.IsEmpty();
	};
	auto OrderAll = [this, Host](ESelvaCompanionOrder Order, const FVector& Point, AActor* Target)
	{
		OrderTokens.Reset();
		FString Message;
		const bool bOk = IssueOrder(TestPC.Get(), nullptr, static_cast<uint8>(Order), Point, Target, Message);
		UE_LOG(LogSelva, Log, TEXT("[Test] ordre %s -> %s (%s)"), *SelvaCompanions::OrderName(Order), bOk ? TEXT("accepté") : TEXT("refusé"), *Message);
		return bOk;
	};
	auto KillEnemies = [World]()
	{
		for (TActorIterator<ASelvaEnemyCharacter> It(World); It; ++It)
		{
			It->Destroy();
		}
	};

	// 0. Personne ne doit gêner : pas de mutants autour, l'hôte en pleine forme.
	TestSteps.Add({ TEXT("préparation"), 5.f, [this, Host, KillEnemies, Companions]()
	{
		KillEnemies();
		for (ASelvaCompanionAIController* C : Companions())
		{
			RemoveCompanion(C);
		}
		if (ASelvaCharacter* H = Host())
		{
			H->GetSurvival()->Heal(1000.f);
			H->GetSurvival()->Eat(100.f);
			H->GetSurvival()->Drink(100.f);
			for (ASelvaCharacter* Survivor : { H })
			{
				Survivor->OnTakeAnyDamage.AddUniqueDynamic(this, &USelvaCompanionSubsystem::HandleTestDamage);
			}
		}
	}, [Companions]() { return Companions().IsEmpty() ? 1 : 0; } });

	// 1. Places libres remplies par des compagnons, chacun un survivant différent.
	TestSteps.Add({ TEXT("places libres"), 8.f, [this]()
	{
		const bool bWas = bAutoFill;
		bAutoFill = true;
		EnsureSlots();
		bAutoFill = bWas;
	}, [this, Host, Companions]()
	{
		const TArray<ASelvaCompanionAIController*> All = Companions();
		const ASelvaPlayerState* HostPS = TestPC->GetPlayerState<ASelvaPlayerState>();
		TSet<FName> Ids;
		bool bBots = true;
		bool bTargets = true;
		for (ASelvaCompanionAIController* C : All)
		{
			Ids.Add(C->GetSurvivorId());
			bBots &= C->GetSelvaPlayerState() && C->GetSelvaPlayerState()->IsABot() && C->GetSelvaPlayerState()->GetSurvivorId() == C->GetSurvivorId();
			bTargets &= SelvaAI::IsLivingPlayerPawn(C->GetPawn());
			C->GetPawn()->OnTakeAnyDamage.AddUniqueDynamic(this, &USelvaCompanionSubsystem::HandleTestDamage);
		}
		const int32 Expected = GetMaxSurvivors() - 1;
		TestCheck(All.Num() == Expected, FString::Printf(TEXT("%d compagnon(s) pour %d place(s) libre(s)"), All.Num(), Expected));
		TestCheck(Ids.Num() == All.Num() && HostPS && !HostPS->GetSurvivorId().IsNone() && !Ids.Contains(HostPS->GetSurvivorId()),
			FString::Printf(TEXT("survivants distincts (hôte : %s)"), HostPS ? *HostPS->GetSurvivorId().ToString() : TEXT("?")));
		TestCheck(bBots, TEXT("PlayerState de robot, nom du survivant répliqué"));
		TestCheck(bTargets, TEXT("les compagnons sont des survivants (proies des mutants, pas de tir ami gratuit)"));
		return 1;
	} });

	// 2. Ordres validés par le serveur.
	TestSteps.Add({ TEXT("validation des ordres"), 5.f, nullptr, [this, Host, Companions]()
	{
		ASelvaCharacter* H = Host();
		const TArray<ASelvaCompanionAIController*> All = Companions();
		if (!H || All.IsEmpty())
		{
			return -1;
		}
		FString Message;
		OrderTokens.Reset();
		{ const bool bR = IssueOrder(TestPC.Get(), H, 0, FVector::ZeroVector, nullptr, Message); TestCheck(!bR, TEXT("ordre à soi-même refusé : ") + Message); }
		{ const bool bR = IssueOrder(TestPC.Get(), nullptr, 99, FVector::ZeroVector, nullptr, Message); TestCheck(!bR, TEXT("ordre inconnu refusé : ") + Message); }
		{ const bool bR = IssueOrder(TestPC.Get(), nullptr, static_cast<uint8>(ESelvaCompanionOrder::MoveTo), H->GetActorLocation() + FVector(10000.f, 0.f, 0.f), nullptr, Message);
		  TestCheck(!bR, TEXT("point trop loin refusé : ") + Message); }
		ASelvaCharacter* Far = Cast<ASelvaCharacter>(All[0]->GetPawn());
		const FVector Back = Far->GetActorLocation();
		Far->SetActorLocation(Back + FVector(0.f, OrderRange + 2000.f, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
		OrderTokens.Reset();
		{ const bool bR = IssueOrder(TestPC.Get(), Far, 0, FVector::ZeroVector, nullptr, Message); TestCheck(!bR, TEXT("compagnon hors de portée refusé : ") + Message); }
		Far->SetActorLocation(Back, false, nullptr, ETeleportType::TeleportPhysics);
		OrderTokens.Reset();
		{ const bool bR = IssueOrder(TestPC.Get(), nullptr, static_cast<uint8>(ESelvaCompanionOrder::Build), FVector::ZeroVector, H, Message);
		  TestCheck(!bR, TEXT("« construire » sur autre chose qu'un plan refusé : ") + Message); }
		OrderTokens.Reset();
		int32 Refused = 0;
		for (int32 Index = 0; Index < 10; ++Index)
		{
			Refused += IssueOrder(TestPC.Get(), nullptr, 0, FVector::ZeroVector, nullptr, Message) ? 0 : 1;
		}
		TestCheck(Refused >= 4, FString::Printf(TEXT("cadence : %d ordre(s) sur 10 refusé(s) d'affilée"), Refused));
		OrderTokens.Reset();
		{ const bool bR = IssueOrder(TestPC.Get(), All[0]->GetCharacter(), 0, FVector::ZeroVector, nullptr, Message);
		  TestCheck(bR && All[0]->GetOrder() == ESelvaCompanionOrder::Follow, TEXT("ordre valide accepté : ") + Message); }
		return 1;
	} });

	// 3. Suivre, puis rattrapage quand l'hôte est très loin.
	TestSteps.Add({ TEXT("suivre"), 30.f, [OrderAll, MoveHost]()
	{
		OrderAll(ESelvaCompanionOrder::Follow, FVector::ZeroVector, nullptr);
		MoveHost(FVector(1500.f, 0.f, 0.f));
	}, [this, AllNear, AllPlaced, Elapsed]()
	{
		const float Range = USelvaCompanionSettings::Get()->RelocateDistance + USelvaCompanionSettings::Get()->PlaceTolerance;
		if (AllPlaced() && AllNear(Range) && Elapsed() > 1.f)
		{
			TestCheck(true, FString::Printf(TEXT("suivre : tous à leur place, à moins de %.1f m de l'hôte, en %.1f s"), Range / 100.f, Elapsed()));
			return 1;
		}
		return 0;
	} });

	// 2 bis. Suivi par rayon : places à distance de l'hôte, distinctes ; pas de suivi pas à pas ; nouvelle place à 20 m.
	TestSteps.Add({ TEXT("rayon : places"), 25.f, nullptr, [this, Host, Companions, AllPlaced, Elapsed]()
	{
		if (!AllPlaced() || Elapsed() < 1.f)
		{
			return 0;
		}
		const ASelvaCharacter* H = Host();
		const TArray<ASelvaCompanionAIController*> All = Companions();
		float Sum = 0.f;
		float MinPair = TNumericLimits<float>::Max();
		for (int32 I = 0; I < All.Num(); ++I)
		{
			Sum += FVector::Dist2D(All[I]->GetPawn()->GetActorLocation(), H->GetActorLocation());
			for (int32 J = I + 1; J < All.Num(); ++J)
			{
				MinPair = FMath::Min(MinPair, FVector::Dist2D(All[I]->GetFollowPlace(), All[J]->GetFollowPlace()));
			}
		}
		const float Mean = All.Num() ? Sum / All.Num() : 0.f;
		TestCheck(Mean > 400.f, FString::Printf(TEXT("rayon : distance moyenne à l'hôte %.1f m (> 4 m)"), Mean / 100.f));
		TestCheck(All.Num() >= 3 && MinPair >= USelvaCompanionSettings::Get()->MinSpacing * 0.9f,
			FString::Printf(TEXT("rayon : %d places distinctes, %.1f m entre les plus proches"), All.Num(), MinPair / 100.f));
		return 1;
	} });
	TSharedRef<TMap<TWeakObjectPtr<ASelvaCompanionAIController>, FVector>> StillSpots = MakeShared<TMap<TWeakObjectPtr<ASelvaCompanionAIController>, FVector>>();
	TestSteps.Add({ TEXT("rayon : petit pas"), 10.f, [MoveHost, Companions, StillSpots]()
	{
		StillSpots->Reset();
		for (ASelvaCompanionAIController* C : Companions())
		{
			StillSpots->Add(C, C->GetPawn()->GetActorLocation());
		}
		MoveHost(FVector(300.f, 0.f, 0.f));
	}, [this, Host, StillSpots, Elapsed]()
	{
		if (Elapsed() < 5.f)
		{
			return 0;
		}
		for (const TPair<TWeakObjectPtr<ASelvaCompanionAIController>, FVector>& Pair : *StillSpots)
		{
			if (const ASelvaCompanionAIController* C = Pair.Key.Get(); C && C->GetPawn() && Host())
			{
				UE_LOG(LogSelva, Log, TEXT("[Test] rayon : %s à %.1f m de l'hôte, bougé de %.0f cm, %d place(s) prise(s)"), *C->GetSurvivorId().ToString(),
					FVector::Dist2D(C->GetPawn()->GetActorLocation(), Host()->GetActorLocation()) / 100.f, FVector::Dist2D(C->GetPawn()->GetActorLocation(), Pair.Value), C->StatRelocations);
			}
		}
		float MaxMoved = 0.f;
		for (const TPair<TWeakObjectPtr<ASelvaCompanionAIController>, FVector>& Pair : *StillSpots)
		{
			if (const ASelvaCompanionAIController* C = Pair.Key.Get(); C && C->GetPawn())
			{
				MaxMoved = FMath::Max(MaxMoved, FVector::Dist2D(C->GetPawn()->GetActorLocation(), Pair.Value));
			}
		}
		TestCheck(MaxMoved < 60.f && StillSpots->Num() > 0, FString::Printf(TEXT("rayon : l'hôte fait 3 m, les compagnons ne bougent pas (%.0f cm au plus en 5 s)"), MaxMoved));
		// À l'arrêt : vitesse nulle et pose d'attente pleine (pas la marche sur place du blend space).
		float MaxSpeed = 0.f;
		float MinIdle = 1.f;
		for (const TPair<TWeakObjectPtr<ASelvaCompanionAIController>, FVector>& Pair : *StillSpots)
		{
			if (const ASelvaCompanionAIController* C = Pair.Key.Get(); C && C->GetCharacter())
			{
				FSelvaBodyAnimSet Set;
				Set.Idle = const_cast<UAnimSequenceBase*>(C->GetCharacter()->GetIdleAnim());
				const float Speed = C->GetCharacter()->GetVelocity().Size2D();
				MaxSpeed = FMath::Max(MaxSpeed, Speed);
				MinIdle = FMath::Min(MinIdle, USelvaBodyAnimInstance::GetIdleWeight(Set, Speed));
			}
		}
		TestCheck(MaxSpeed < 5.f && MinIdle > 0.99f, FString::Printf(TEXT("rayon : à l'arrêt, vitesse %.1f cm/s au plus, pose d'attente %.0f %%"), MaxSpeed, MinIdle * 100.f));
		return 1;
	} });
	TSharedRef<int32> RelocBefore = MakeShared<int32>(0);
	TestSteps.Add({ TEXT("rayon : 20 m"), 30.f, [MoveHost, Companions, RelocBefore]()
	{
		*RelocBefore = 0;
		for (const ASelvaCompanionAIController* C : Companions())
		{
			*RelocBefore += C->StatRelocations;
		}
		MoveHost(FVector(2000.f, 0.f, 0.f));
	}, [this, Companions, AllNear, AllPlaced, RelocBefore, Elapsed]()
	{
		int32 Reloc = -*RelocBefore;
		const TArray<ASelvaCompanionAIController*> All = Companions();
		for (const ASelvaCompanionAIController* C : All)
		{
			Reloc += C->StatRelocations;
		}
		const float Range = USelvaCompanionSettings::Get()->RelocateDistance;
		if (Elapsed() > 1.f && AllPlaced() && AllNear(Range) && Reloc >= All.Num())
		{
			TestCheck(true, FString::Printf(TEXT("rayon : l'hôte fait 20 m, %d nouvelle(s) place(s), tous à leur place en %.1f s"), Reloc, Elapsed()));
			return 1;
		}
		return 0;
	} });
	TestSteps.Add({ TEXT("rattrapage"), 12.f, [MoveHost]()
	{
		MoveHost(FVector(0.f, 8000.f, 0.f));
	}, [this, AllNear, Companions, Elapsed]()
	{
		if (AllNear(1000.f) && Elapsed() > 0.5f)
		{
			int32 CatchUps = 0;
			for (const ASelvaCompanionAIController* C : Companions())
			{
				CatchUps += C->StatCatchUps > 0 ? 1 : 0;
			}
			TestCheck(CatchUps == Companions().Num(), FString::Printf(TEXT("rattrapage à 80 m : %d/%d en %.1f s"), CatchUps, Companions().Num(), Elapsed()));
			return 1;
		}
		return 0;
	} });

	// 4. Attendre : ils restent sur place quand l'hôte s'éloigne.
	TSharedRef<TMap<TWeakObjectPtr<ASelvaCompanionAIController>, FVector>> WaitSpots = MakeShared<TMap<TWeakObjectPtr<ASelvaCompanionAIController>, FVector>>();
	TestSteps.Add({ TEXT("attendre"), 8.f, [OrderAll, MoveHost, Companions, WaitSpots]()
	{
		OrderAll(ESelvaCompanionOrder::Wait, FVector::ZeroVector, nullptr);
		WaitSpots->Reset();
		for (ASelvaCompanionAIController* C : Companions())
		{
			WaitSpots->Add(C, C->GetPawn()->GetActorLocation());
		}
		MoveHost(FVector(-2000.f, 0.f, 0.f));
	}, [this, Elapsed, WaitSpots]()
	{
		if (Elapsed() < 5.f)
		{
			return 0;
		}
		float MaxMoved = 0.f;
		for (const auto& Pair : *WaitSpots)
		{
			if (const ASelvaCompanionAIController* C = Pair.Key.Get())
			{
				MaxMoved = FMath::Max(MaxMoved, FVector::Dist2D(C->GetPawn()->GetActorLocation(), Pair.Value));
			}
		}
		TestCheck(MaxMoved < 150.f && WaitSpots->Num() > 0, FString::Printf(TEXT("attendre : bougé de %.0f cm au plus en 5 s, hôte à 20 m"), MaxMoved));
		return 1;
	} });

	// 5. Aider à construire : ils ramassent ce qu'attend le plan et le déposent jusqu'au bout.
	TSharedRef<TWeakObjectPtr<ASelvaBuildSite>> TestSite = MakeShared<TWeakObjectPtr<ASelvaBuildSite>>();
	TSharedRef<int32> SiteCost = MakeShared<int32>(0);
	TestSteps.Add({ TEXT("construire"), 150.f, [this, Host, OpenGround, OrderAll, TestSite, SiteCost, World]()
	{
		ASelvaCharacter* H = Host();
		USelvaStructureRecipe* Best = nullptr;
		int32 BestCost = TNumericLimits<int32>::Max();
		for (USelvaStructureRecipe* Recipe : SelvaBuild::GetAll())
		{
			int32 Cost = 0;
			bool bSimple = true;
			for (const FSelvaResourceAmount& Amount : Recipe->GetTotalCost())
			{
				Cost += Amount.Count;
				bSimple &= Amount.Resource == ESelvaResource::Log || Amount.Resource == ESelvaResource::Stick || Amount.Resource == ESelvaResource::Stone;
			}
			// Un plan qui demande des bûches (le cas le plus lourd : portées à bras, deux à la fois).
			if (bSimple && Cost >= 3 && Recipe->GetTotalCost(ESelvaResource::Log) > 0 && Cost < BestCost)
			{
				BestCost = Cost;
				Best = Recipe;
			}
		}
		if (!Best || !H)
		{
			return;
		}
		*SiteCost = BestCost;
		const FVector SiteLoc = OpenGround(H->GetActorLocation(), H->GetActorRotation().Yaw, 900.f);
		*TestSite = ASelvaBuildSite::SpawnSite(World, Best, SiteLoc, H->GetActorRotation().Yaw, H);
		int32 Unit = 0;
		for (const FSelvaResourceAmount& Amount : Best->GetTotalCost())
		{
			for (int32 Index = 0; Index < Amount.Count; ++Index, ++Unit)
			{
				const FVector Spot = OpenGround(SiteLoc, 37.f * Unit, 700.f + 90.f * (Unit % 6));
				SelvaResources::SpawnOnGround(World, Amount.Resource, 1, Spot, 0.f);
			}
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] plan %s (%d ressources) en %s"), *Best->GetRecipeId().ToString(), BestCost, *SiteLoc.ToCompactString());
		OrderAll(ESelvaCompanionOrder::Build, FVector::ZeroVector, TestSite->Get());
	}, [this, TestSite, SiteCost, Companions, Elapsed]()
	{
		if (*SiteCost == 0)
		{
			TestCheck(false, TEXT("construire : aucune recette simple trouvée"));
			return -1;
		}
		const ASelvaBuildSite* Site = TestSite->Get();
		if (!Site || Site->IsComplete())
		{
			int32 Delivered = 0;
			int32 MaxLogs = 0;
			for (const ASelvaCompanionAIController* C : Companions())
			{
				Delivered += C->StatDelivered;
				MaxLogs = FMath::Max(MaxLogs, C->MaxLogsCarried);
			}
			TestCheck(Delivered >= *SiteCost, FString::Printf(TEXT("construire : plan terminé en %.0f s, %d/%d ressources déposées par les compagnons"), Elapsed(), Delivered, *SiteCost));
			TestCheck(MaxLogs <= ASelvaPlayerState::MaxCarriedLogs, FString::Printf(TEXT("règle des bûches respectée (%d portées au plus)"), MaxLogs));
			return 1;
		}
		return 0;
	} });

	// 6. Ramasser et rapporter au tas.
	TSharedRef<int32> DroppedBefore = MakeShared<int32>(0);
	TestSteps.Add({ TEXT("ramasser au tas"), 120.f, [Host, OpenGround, OrderAll, Companions, DroppedBefore, World]()
	{
		ASelvaCharacter* H = Host();
		const FVector Pile = OpenGround(H->GetActorLocation(), H->GetActorRotation().Yaw + 180.f, 500.f);
		for (int32 Index = 0; Index < 8; ++Index)
		{
			const FVector Spot = OpenGround(Pile, 45.f * Index, 800.f + 60.f * Index);
			SelvaResources::SpawnOnGround(World, Index % 2 ? ESelvaResource::Stone : ESelvaResource::Stick, 1, Spot, 0.f);
		}
		*DroppedBefore = 0;
		for (const ASelvaCompanionAIController* C : Companions())
		{
			*DroppedBefore += C->StatDropped;
		}
		OrderAll(ESelvaCompanionOrder::Gather, Pile, nullptr);
	}, [this, Companions, DroppedBefore, Elapsed]()
	{
		int32 Dropped = -*DroppedBefore;
		for (const ASelvaCompanionAIController* C : Companions())
		{
			Dropped += C->StatDropped;
		}
		if (Dropped >= 8)
		{
			TestCheck(true, FString::Printf(TEXT("ramasser : %d bâtons et pierres rapportés au tas en %.0f s"), Dropped, Elapsed()));
			return 1;
		}
		return 0;
	} });

	// 7. Défendre : ils engagent un mutant et le blessent, sans toucher l'hôte ni un autre compagnon.
	TSharedRef<TWeakObjectPtr<ASelvaEnemyCharacter>> TestEnemy = MakeShared<TWeakObjectPtr<ASelvaEnemyCharacter>>();
	TSharedRef<float> EnemyHealth = MakeShared<float>(0.f);
	TSharedRef<bool> bTargeted = MakeShared<bool>(false);
	TestSteps.Add({ TEXT("défendre"), 60.f, [this, Host, OrderAll, TestEnemy, EnemyHealth, bTargeted, World]()
	{
		ASelvaCharacter* H = Host();
		OrderAll(ESelvaCompanionOrder::Defend, FVector::ZeroVector, nullptr);
		TestFriendlyDamage = 0.f;
		*bTargeted = false;
		TArray<ASelvaEnemyCharacter*> Spawned;
		ASelvaEnemyCharacter::SpawnGroup(World, H->GetActorLocation(), 1, nullptr, 900.f, 1200.f, &Spawned);
		*TestEnemy = Spawned.IsEmpty() ? nullptr : Spawned[0];
		*EnemyHealth = Spawned.IsEmpty() || !Spawned[0]->GetHealth() ? 0.f : Spawned[0]->GetHealth()->GetHealth();
		UE_LOG(LogSelva, Log, TEXT("[Test] mutant %s à %.0f m de l'hôte"), *GetNameSafe(TestEnemy->Get()),
			TestEnemy->IsValid() ? FVector::Dist(TestEnemy->Get()->GetActorLocation(), H->GetActorLocation()) / 100.f : 0.f);
	}, [this, Companions, TestEnemy, EnemyHealth, bTargeted, Elapsed]()
	{
		ASelvaEnemyCharacter* Enemy = TestEnemy->Get();
		if (*EnemyHealth <= 0.f)
		{
			TestCheck(false, TEXT("défendre : pas de mutant de test"));
			return -1;
		}
		for (const ASelvaCompanionAIController* C : Companions())
		{
			*bTargeted |= Enemy && C->GetThreat() == Enemy;
		}
		const float Health = Enemy && Enemy->GetHealth() ? Enemy->GetHealth()->GetHealth() : 0.f;
		if (!Enemy || Enemy->IsDead() || Health < *EnemyHealth * 0.5f)
		{
			int32 Hits = 0;
			int32 HeldBack = 0;
			for (const ASelvaCompanionAIController* C : Companions())
			{
				Hits += C->StatHits;
				HeldBack += C->StatHeldBack;
			}
			TestCheck(*bTargeted, TEXT("défendre : le mutant est pris pour cible"));
			TestCheck(Hits > 0, FString::Printf(TEXT("défendre : %d coup(s) portés, vie du mutant %.0f -> %.0f en %.0f s"), Hits, *EnemyHealth, Health, Elapsed()));
			TestCheck(TestFriendlyDamage <= 0.f, FString::Printf(TEXT("pas de tir ami (%.0f dégâts entre survivants, %d coup(s) retenu(s))"), TestFriendlyDamage, HeldBack));
			return 1;
		}
		return 0;
	} });

	// 8. Relever l'hôte à terre (et ordres refusés tant qu'il est à terre).
	TSharedRef<float> RevivedAt = MakeShared<float>(-1.f);
	TestSteps.Add({ TEXT("relever"), 40.f, [this, Host, KillEnemies, OrderAll, RevivedAt]()
	{
		*RevivedAt = -1.f;
		KillEnemies();
		OrderAll(ESelvaCompanionOrder::Follow, FVector::ZeroVector, nullptr);
		ASelvaCharacter* H = Host();
		H->GetSurvival()->ApplyDamage(1.e6f);
		const USelvaDownedComponent* Down = H->FindComponentByClass<USelvaDownedComponent>();
		TestCheck(Down && Down->IsDowned(), TEXT("l'hôte est à terre"));
		FString Message;
		OrderTokens.Reset();
		{ const bool bR = IssueOrder(TestPC.Get(), nullptr, 0, FVector::ZeroVector, nullptr, Message); TestCheck(!bR, TEXT("ordre refusé à un joueur à terre : ") + Message); }
	}, [this, Host, Companions, Elapsed, RevivedAt]()
	{
		const ASelvaCharacter* H = Host();
		const USelvaDownedComponent* Down = H ? H->FindComponentByClass<USelvaDownedComponent>() : nullptr;
		if (Down && !Down->IsIncapacitated() && !H->GetSurvival()->IsDead())
		{
			int32 Revives = 0;
			for (const ASelvaCompanionAIController* C : Companions())
			{
				Revives += C->StatRevives;
			}
			// Le compagnon compte son relevage à son tick suivant : le test peut passer entre les deux.
			const float Now = GetWorld()->GetTimeSeconds();
			if (*RevivedAt < 0.f)
			{
				*RevivedAt = Now;
			}
			if (Revives == 0 && Now - *RevivedAt < 2.f)
			{
				return 0;
			}
			TestCheck(Revives > 0, FString::Printf(TEXT("relever : l'hôte est relevé par un compagnon en %.0f s"), Elapsed()));
			return 1;
		}
		return 0;
	} });

	// 9. Passage de main : un joueur prend le pion d'un compagnon et le rend.
	TestSteps.Add({ TEXT("passage de main"), 5.f, nullptr, [this, Host, Companions]()
	{
		ASelvaCharacter* OldPawn = Host();
		ASelvaPlayerState* HostPS = TestPC->GetPlayerState<ASelvaPlayerState>();
		TArray<ASelvaCompanionAIController*> All = Companions();
		if (!OldPawn || !HostPS || All.IsEmpty())
		{
			return -1;
		}
		const FName HostId = HostPS->GetSurvivorId();
		// Échange de pions avec le premier compagnon.
		ASelvaCompanionAIController* Mate = All[0];
		ASelvaCharacter* MatePawn = Mate->GetCharacter();
		const FName MateId = Mate->GetSurvivorId();
		HostPS->AddLogs(2);
		TestCheck(SwapWithCompanion(TestPC.Get(), Mate) && TestPC->GetPawn() == MatePawn && Mate->GetPawn() == OldPawn
			&& HostPS->GetSurvivorId() == MateId && Mate->GetSurvivorId() == HostId && Mate->GetSelvaPlayerState()->GetLogCount() == 2 && HostPS->GetLogCount() == 0,
			FString::Printf(TEXT("échange : l'hôte devient %s, %s garde l'ancien pion et ses 2 bûches"), *MateId.ToString(), *HostId.ToString()));
		TestCheck(SwapWithCompanion(TestPC.Get(), Mate) && TestPC->GetPawn() == OldPawn && HostPS->GetSurvivorId() == HostId && HostPS->GetLogCount() == 2,
			TEXT("échange inverse : chacun retrouve son pion"));
		// Départ : un compagnon reprend le pion et le personnage ; retour : le joueur le reprend.
		const bool bWas = bAutoFill;
		bAutoFill = true;
		const FVector Where = OldPawn->GetActorLocation();
		const bool bReleased = ReleaseToCompanion(TestPC.Get());
		ASelvaCompanionAIController* Keeper = FindCompanion(HostId);
		TestCheck(bReleased && !TestPC->GetPawn() && Keeper && Keeper->GetPawn() == OldPawn && Companions().Num() == All.Num() + 1
			&& Keeper->GetSelvaPlayerState()->GetLogCount() == 2,
			FString::Printf(TEXT("départ : %s reprend le pion (même place, bûches gardées), %d compagnons"), *HostId.ToString(), Companions().Num()));
		HostPS->SetSurvivorId(HostId); // un joueur qui revient demande son personnage
		const bool bTaken = TakeOverCompanion(TestPC.Get());
		TestCheck(bTaken && TestPC->GetPawn() == OldPawn && FVector::Dist(OldPawn->GetActorLocation(), Where) < 50.f && HostPS->GetLogCount() == 2
			&& Companions().Num() == All.Num() && !FindCompanion(HostId),
			TEXT("arrivée : le joueur prend le pion du compagnon (position et bûches gardées)"));
		bAutoFill = bWas;
		HostPS->TrySpendLogs(HostPS->GetLogCount());
		return 1;
	} });

	World->GetTimerManager().SetTimer(TestTimer, FTimerDelegate::CreateUObject(this, &USelvaCompanionSubsystem::TickTest), 0.1f, true);
#endif
}

void USelvaCompanionSubsystem::TickTest()
{
	UWorld* World = GetWorld();
	if (!TestSteps.IsValidIndex(TestIndex) || !TestPC.IsValid())
	{
		EndTest();
		return;
	}
	FTestStep& Step = TestSteps[TestIndex];
	if (!bTestStepStarted)
	{
		bTestStepStarted = true;
		TestStepStart = World->GetTimeSeconds();
		UE_LOG(LogSelva, Log, TEXT("[Test] companiontest : étape « %s »"), *Step.Name);
		if (Step.Start)
		{
			Step.Start();
		}
		return;
	}
	const int32 Result = Step.Poll ? Step.Poll() : 1;
	const bool bTimeout = Result == 0 && World->GetTimeSeconds() - TestStepStart > Step.Timeout;
	if (bTimeout)
	{
		TestCheck(false, FString::Printf(TEXT("étape « %s » : délai de %.0f s dépassé"), *Step.Name, Step.Timeout));
		LogState();
	}
	if (Result != 0 || bTimeout)
	{
		if (Result < 0)
		{
			LogState();
		}
		++TestIndex;
		bTestStepStarted = false;
	}
}

void USelvaCompanionSubsystem::EndTest()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TestTimer);
	}
	LogState();
	UE_LOG(LogSelva, Log, TEXT("[Test] companiontest terminé : %d OK, %d échec(s)"), TestPassed, TestFailed);
	TestSteps.Reset();
	TestIndex = INDEX_NONE;
}
