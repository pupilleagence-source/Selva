// Selva - GameMode coop.

#include "SelvaGameMode.h"
#include "SelvaItemPickup.h"

#include "Selva.h"
#include "SelvaCave.h"
#include "SelvaCaveActors.h"
#include "SelvaForage.h"
#include "SelvaWildlife.h"
#include "SelvaCharacter.h"
#include "SelvaEnemyArchetype.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaLightSubsystem.h"
#include "SelvaPlayerLightComponent.h"
#include "SelvaWatchSubsystem.h"
#include "SelvaEnemyDirector.h"
#include "SelvaForestMemory.h"
#include "SelvaCaptureSubsystem.h"
#include "SelvaCaptureCamp.h"
#include "SelvaDownedComponent.h"
#include "SelvaGameState.h"
#include "SelvaHealthComponent.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "SelvaHUD.h"
#include "SelvaInventoryComponent.h"
#include "SelvaSurvivalComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "SelvaPlayerController.h"
#include "SelvaPlayerState.h"
#include "SelvaSaveSubsystem.h"
#include "SelvaCompanionSubsystem.h"
#include "TimerManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

ASelvaGameMode::ASelvaGameMode()
{
	DefaultPawnClass = ASelvaCharacter::StaticClass();
	PlayerControllerClass = ASelvaPlayerController::StaticClass();
	PlayerStateClass = ASelvaPlayerState::StaticClass();
	GameStateClass = ASelvaGameState::StaticClass();
	HUDClass = ASelvaHUD::StaticClass();
}

void ASelvaGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);

	// Refuse la connexion si la partie est pleine. Un ErrorMessage non vide rejette le client.
	if (ErrorMessage.IsEmpty() && GetConnectedPlayerCount() >= MaxPlayers)
	{
		ErrorMessage = FString::Printf(TEXT("Partie pleine (%d joueurs maximum)."), MaxPlayers);
		UE_LOG(LogSelva, Warning, TEXT("Connexion refusée depuis %s : %s"), *Address, *ErrorMessage);
	}
}

void ASelvaGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);
	// Chargement d'une partie : option d'URL SelvaLoad=<emplacement> (posée par Selva load) ou -SelvaLoad= au lancement.
	if (USelvaSaveSubsystem* SaveSystem = USelvaSaveSubsystem::Get(this))
	{
		SaveSystem->InitFromOptions(Options);
	}
}

void ASelvaGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (USelvaSaveSubsystem* SaveSystem = USelvaSaveSubsystem::Get(this))
	{
		SaveSystem->OnGameEnding(EndPlayReason); // sauvegarde auto quand l'hôte quitte le jeu
	}
	Super::EndPlay(EndPlayReason);
}

void ASelvaGameMode::BeginPlay()
{
	Super::BeginPlay();
	// Matériaux de fabrication au sol (lianes, noix de coco, os, tissu, pierres).
	ASelvaForage::EnsureInWorld(GetWorld());
	ASelvaWildlife::EnsureInWorld(GetWorld());
	if (USelvaSaveSubsystem* SaveSystem = USelvaSaveSubsystem::Get(this))
	{
		SaveSystem->OnGameStarted(); // restaure la partie chargée à l'image suivante, lance la sauvegarde auto
	}
	if (USelvaCompanionSubsystem* Companions = USelvaCompanionSubsystem::Get(this))
	{
		Companions->StartGame(); // places libres tenues par des compagnons IA (specs/compagnons-ia.md)
	}
	// Sur les cartes de partie normale (L_Ile), le directeur des mutants tourne sans option ;
	// -SelvaNoDirector le coupe (et la première nuit avec), par exemple pour les tests sur L_Ile.
	if (FParse::Param(FCommandLine::Get(), TEXT("SelvaNoDirector")))
	{
		USelvaEnemyDirector::bAutoSpawnOff = true;
	}
#if !UE_BUILD_SHIPPING
	// Test de l'IA en deux processus : -SelvaTestAI=N fait apparaître N mutants autour de l'hôte
	// 10 s après le lancement (le temps qu'un invité se connecte). Options du lot 2 :
	//   -SelvaTestAIType=veilleur|souriant  -SelvaTestFire=Rayon (feu fictif aux pieds de l'hôte)
	//   -SelvaTestLight=lamp|torch (tous les joueurs)  -SelvaTestMark (tous marqués par les Souriants)
	//   -SelvaTestAIFront (groupe droit devant l'hôte, à 15 m)  -SelvaTestAIDist=cm (distance d'apparition)
	// Lot 3 : -SelvaDirector (apparitions automatiques)  -SelvaDirectorFast (cycle de tension 4 fois
	//   plus court)  -SelvaTestPhase=calm|buildup|peak|relax (phase forcée et gardée au lancement)
	if (FParse::Param(FCommandLine::Get(), TEXT("SelvaDirector")))
	{
		USelvaEnemyDirector::bAutoSpawn = true;
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("SelvaDirectorFast")))
	{
		USelvaEnemyDirector::bFastCycle = true;
	}
	FString TestPhase;
	if (FParse::Value(FCommandLine::Get(), TEXT("SelvaTestPhase="), TestPhase))
	{
		if (USelvaEnemyDirector* Director = USelvaEnemyDirector::Get(this))
		{
			Director->ForcePhase(TestPhase == TEXT("buildup") ? ESelvaTensionPhase::BuildUp
				: TestPhase == TEXT("peak") ? ESelvaTensionPhase::Peak
				: TestPhase == TEXT("relax") ? ESelvaTensionPhase::Relax : ESelvaTensionPhase::Calm, true);
		}
	}

	// Lot 5 : -SelvaMemoryReset (efface la mémoire de la forêt au lancement)
	//   -SelvaTestMemFires=N (N feux de test de 22 s aux pieds de l'hôte, un toutes les 25 s, à partir de 12 s)
	if (FParse::Param(FCommandLine::Get(), TEXT("SelvaMemoryReset")))
	{
		if (USelvaForestMemory* Memory = USelvaForestMemory::Get(this))
		{
			Memory->Reset();
		}
	}
	int32 MemFires = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("SelvaTestMemFires="), MemFires) && MemFires > 0)
	{
		for (int32 i = 0; i < MemFires; ++i)
		{
			FTimerHandle FireHandle;
			GetWorldTimerManager().SetTimer(FireHandle, FTimerDelegate::CreateWeakLambda(this, [this, i]()
			{
				for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
				{
					const APawn* Pawn = It->Get() ? It->Get()->GetPawn() : nullptr;
					if (Pawn && It->Get()->IsLocalController())
					{
						// Chaque feu un peu décalé (un autre feu pour la mémoire), l'hôte toujours dans la lueur.
						const FVector Offset(FMath::Cos(i * 1.3f) * 150.f, FMath::Sin(i * 1.3f) * 150.f, 0.f);
						if (USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this))
						{
							Lights->AddTestFire(Pawn->GetActorLocation() + Offset, 600.f, 22.f);
						}
						break;
					}
				}
			}), 12.f + 25.f * i, false);
		}
	}

	// Lot 4 : -SelvaDownedTime=s (minute de relevé raccourcie)
	//   -SelvaTestCapture=revive : l'invité tombe à 40 s ; à 46 s l'hôte le rejoint et maintient H.
	//   -SelvaTestCapture=camp : l'hôte tombe à 14 s, personne ne le relève, réveil au camp, puis il
	//     s'évade tout seul (H pour le lien, H pour la porte, puis marche droit vers la sortie).
	float DownedTime = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("SelvaDownedTime="), DownedTime))
	{
		USelvaDownedComponent::TestDownedTime = DownedTime;
	}
	FString CaptureTest;
	if (FParse::Value(FCommandLine::Get(), TEXT("SelvaTestCapture="), CaptureTest))
	{
		StartCaptureTest(CaptureTest);
	}
	// Bestiaire : -SelvaTestBestiary=entrelacs (deux Entrelacs : coup, spores, lampe, torche)
	//   ou souche (enracinement, saisie, bras coupés de face, tronc de dos, Greffés réveillés).
	FString BestiaryTest;
	if (FParse::Value(FCommandLine::Get(), TEXT("SelvaTestBestiary="), BestiaryTest))
	{
		StartBestiaryTest(BestiaryTest);
	}

	int32 TestAI = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("SelvaTestAI="), TestAI) && TestAI > 0)
	{
		FTimerHandle AIHandle;
		GetWorldTimerManager().SetTimer(AIHandle, FTimerDelegate::CreateWeakLambda(this, [this, TestAI]()
		{
			FString Type;
			FParse::Value(FCommandLine::Get(), TEXT("SelvaTestAIType="), Type);
			float FireRadius = 0.f;
			FParse::Value(FCommandLine::Get(), TEXT("SelvaTestFire="), FireRadius);
			FString LightMode;
			FParse::Value(FCommandLine::Get(), TEXT("SelvaTestLight="), LightMode);
			if (FParse::Param(FCommandLine::Get(), TEXT("SelvaTestMark")))
			{
				USelvaWatchSubsystem::bMarkAllForTest = true;
			}
			bool bSpawned = false;
			for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
			{
				APawn* Pawn = It->Get() ? It->Get()->GetPawn() : nullptr;
				if (!Pawn)
				{
					continue;
				}
				if (!LightMode.IsEmpty())
				{
					if (USelvaPlayerLightComponent* Light = Pawn->FindComponentByClass<USelvaPlayerLightComponent>())
					{
						Light->RequestMode(LightMode == TEXT("torch") ? ESelvaPlayerLightMode::Torch : ESelvaPlayerLightMode::Flashlight);
					}
				}
				if (!bSpawned)
				{
					bSpawned = true;
					if (FireRadius > 0.f)
					{
						if (USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this))
						{
							Lights->AddTestFire(Pawn->GetActorLocation(), FireRadius);
						}
					}
					// -SelvaTestAIFront : le groupe apparaît droit devant l'hôte, à 15 m (test du faisceau).
					const bool bFront = FParse::Param(FCommandLine::Get(), TEXT("SelvaTestAIFront"));
					float TestDist = 1200.f; // -SelvaTestAIDist=3500 : plus loin que la vue (test de la lampe qui attire)
					FParse::Value(FCommandLine::Get(), TEXT("SelvaTestAIDist="), TestDist);
					const FVector Center = bFront ? Pawn->GetActorLocation() + Pawn->GetControlRotation().Vector().GetSafeNormal2D() * 1500.f : Pawn->GetActorLocation();
					ASelvaEnemyCharacter::SpawnGroup(GetWorld(), Center, TestAI,
						Type.IsEmpty() ? nullptr : USelvaEnemyArchetype::GetBuiltIn(FName(*Type)), bFront ? 100.f : TestDist, bFront ? 400.f : TestDist + 600.f);
				}
			}
		}), 10.f, false);
	}

	// Test « late join » en deux processus : -SelvaTestPlans=N crée N plans (avancement varié)
	// devant l'hôte 5 s après le lancement.
	int32 TestPlans = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("SelvaTestPlans="), TestPlans) && TestPlans > 0)
	{
		FTimerHandle Handle;
		GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, TestPlans]()
		{
			for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
			{
				if (ASelvaCharacter* Character = Cast<ASelvaCharacter>(It->Get() ? It->Get()->GetPawn() : nullptr))
				{
					Character->RunDebugString(FString::Printf(TEXT("spawnplans %d"), TestPlans));
					break;
				}
			}
		}), 5.f, false);
	}
#endif
}

void ASelvaGameMode::PostLogin(APlayerController* NewPlayer)
{
	Super::PostLogin(NewPlayer);
#if !UE_BUILD_SHIPPING
	// Test de déconnexion : -SelvaTestLogs donne 2 bûches à chaque invité qui arrive.
	if (NewPlayer && !NewPlayer->IsLocalController() && FParse::Param(FCommandLine::Get(), TEXT("SelvaTestLogs")))
	{
		if (ASelvaPlayerState* TestPS = NewPlayer->GetPlayerState<ASelvaPlayerState>())
		{
			TestPS->AddLogs(2);
		}
	}
#endif

	// Personnage : le premier libre (Elio, Allan, Leny, Ronnie), dans l'ordre d'arrivée.
	if (ASelvaPlayerState* NewPS = NewPlayer ? NewPlayer->GetPlayerState<ASelvaPlayerState>() : nullptr; NewPS && NewPS->CharacterIndex < 0)
	{
		TSet<int32> Taken;
		if (const AGameStateBase* State = GetGameState<AGameStateBase>())
		{
			for (const APlayerState* Other : State->PlayerArray)
			{
				if (const ASelvaPlayerState* OtherPS = Cast<ASelvaPlayerState>(Other); OtherPS && OtherPS != NewPS && OtherPS->CharacterIndex >= 0)
				{
					Taken.Add(OtherPS->CharacterIndex);
				}
			}
		}
		for (int32 Index = 0; Index < 4; ++Index)
		{
			if (!Taken.Contains(Index))
			{
				NewPS->CharacterIndex = Index;
				break;
			}
		}
		NewPS->ForceNetUpdate();
		UE_LOG(LogSelva, Log, TEXT("%s joue %s"), *GetNameSafe(NewPlayer), *NewPS->GetCharacterName());
	}

	// En listen server, le contrôleur local du serveur est celui de l'hôte.
	if (NewPlayer && NewPlayer->IsLocalController())
	{
		if (ASelvaPlayerState* SelvaPS = NewPlayer->GetPlayerState<ASelvaPlayerState>())
		{
			SelvaPS->bIsHost = true;
		}
	}

	// Arrivée par un passage de grotte (?SelvaPortal=G1) : devant le portail de même nom, pas au départ de la carte.
	const FString PortalName = UGameplayStatics::ParseOption(OptionsString, TEXT("SelvaPortal"));
	if (!PortalName.IsEmpty() && NewPlayer && NewPlayer->GetPawn())
	{
		if (const ASelvaCavePortal* Portal = ASelvaCavePortal::Find(GetWorld(), FName(*PortalName)))
		{
			const FTransform Arrival = Portal->GetArrivalTransform(FMath::Max(0, GetConnectedPlayerCount() - 1));
			NewPlayer->GetPawn()->TeleportTo(Arrival.GetLocation(), Arrival.Rotator());
			NewPlayer->SetControlRotation(Arrival.Rotator());
			UE_LOG(LogSelva, Log, TEXT("[Grotte] %s arrive par le passage %s en %s"), *GetNameSafe(NewPlayer), *PortalName, *Arrival.GetLocation().ToCompactString());
		}
	}

	UE_LOG(LogSelva, Log, TEXT("Joueur connecté : %s (%d/%d)"), *GetNameSafe(NewPlayer), GetConnectedPlayerCount(), MaxPlayers);
}

void ASelvaGameMode::Logout(AController* Exiting)
{
	// Les bûches portées tombent à la position du joueur qui part (rien n'est perdu). Normalement déjà
	// fait par ASelvaPlayerController::PawnLeavingGame ; ceci couvre les autres chemins.
	if (Exiting)
	{
		if (ASelvaCharacter* Character = Cast<ASelvaCharacter>(Exiting->GetPawn()))
		{
			Character->DropAllCarriedLogs();
		}
	}
	Super::Logout(Exiting);
	UE_LOG(LogSelva, Log, TEXT("Joueur déconnecté : %s"), *GetNameSafe(Exiting));
	if (USelvaCompanionSubsystem* Companions = USelvaCompanionSubsystem::Get(this); Companions && Cast<APlayerController>(Exiting))
	{
		Companions->RequestRefill(); // sa place revient à un compagnon
	}
}

int32 ASelvaGameMode::GetConnectedPlayerCount()
{
	// Joueurs humains connectés (hôte compris en listen server).
	return GetNumPlayers();
}

// ---------------------------------------------------------------------------------------
// Mort et réapparition
// ---------------------------------------------------------------------------------------

void ASelvaGameMode::SetPlayerDefaults(APawn* PlayerPawn)
{
	Super::SetPlayerDefaults(PlayerPawn);
	if (USelvaSurvivalComponent* Survival = PlayerPawn ? PlayerPawn->FindComponentByClass<USelvaSurvivalComponent>() : nullptr)
	{
		Survival->OnDeath.AddUniqueDynamic(this, &ASelvaGameMode::HandlePawnDeath);
	}
}

void ASelvaGameMode::FinishRestartPlayer(AController* NewPlayer, const FRotator& StartRotation)
{
	Super::FinishRestartPlayer(NewPlayer, StartRotation);

	// Le pion apparaît avant d'être possédé : une zone de grotte où il se trouve déjà n'a pas pu le
	// compter (pas encore de PlayerState). On recompte ici, sinon une seconde mort au même endroit
	// suivrait les règles de l'extérieur.
	ASelvaPlayerState* PS = NewPlayer ? NewPlayer->GetPlayerState<ASelvaPlayerState>() : nullptr;
	const APawn* NewPawn = NewPlayer ? NewPlayer->GetPawn() : nullptr;
	if (PS && NewPawn)
	{
		TArray<AActor*> Zones;
		NewPawn->GetOverlappingActors(Zones, ASelvaCaveZone::StaticClass());
		PS->CaveZoneCount = Zones.Num();
	}

	// Partie chargée : un joueur qui arrive (ou revient) retrouve sa position, sa survie et ses affaires.
	// (Pas un compagnon IA : son contrôleur, local sur l'hôte, passerait pour l'hôte.)
	if (USelvaSaveSubsystem* SaveSystem = USelvaSaveSubsystem::Get(this); SaveSystem && Cast<APlayerController>(NewPlayer))
	{
		SaveSystem->OnPlayerSpawned(NewPlayer);
	}
}

void ASelvaGameMode::HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer)
{
	// Une place tenue par un compagnon IA : le nouveau joueur prend son pion (position, vie, sac),
	// sinon il apparaît comme d'habitude. Dans les deux cas il incarne un des quatre survivants.
	USelvaCompanionSubsystem* Companions = USelvaCompanionSubsystem::Get(this);
	if (!(Companions && NewPlayer && Companions->TakeOverCompanion(NewPlayer)))
	{
		Super::HandleStartingNewPlayer_Implementation(NewPlayer);
	}
	if (Companions && NewPlayer)
	{
		Companions->AssignSurvivor(NewPlayer->GetPlayerState<ASelvaPlayerState>());
		Companions->RequestRefill();
	}
}

void ASelvaGameMode::StartCaptureTest(const FString& Mode)
{
#if !UE_BUILD_SHIPPING
	auto FindPlayer = [this](bool bHost) -> APawn*
	{
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		{
			if (It->Get() && It->Get()->GetPawn() && It->Get()->IsLocalController() == bHost)
			{
				return It->Get()->GetPawn();
			}
		}
		return nullptr;
	};
	auto Hurt = [](APawn* Pawn)
	{
		if (const ASelvaCharacter* Character = Cast<ASelvaCharacter>(Pawn))
		{
			if (USelvaSurvivalComponent* Survival = Character->GetSurvival())
			{
				Survival->ApplyDamage(1.e6f);
			}
		}
	};
	FTimerHandle DownHandle;
	GetWorldTimerManager().SetTimer(DownHandle, FTimerDelegate::CreateWeakLambda(this, [FindPlayer, Hurt, Mode]()
	{
		Hurt(FindPlayer(Mode != TEXT("revive")));
	}), Mode == TEXT("revive") ? 40.f : 14.f, false);

	if (Mode == TEXT("camp"))
	{
		USelvaCaptureSubsystem::bEnabled = true; // séquence scénarisée
	}
	if (Mode == TEXT("revive"))
	{
		FTimerHandle HelpHandle;
		GetWorldTimerManager().SetTimer(HelpHandle, FTimerDelegate::CreateWeakLambda(this, [FindPlayer]()
		{
			APawn* Host = FindPlayer(true);
			APawn* Client = FindPlayer(false);
			if (Host && Client)
			{
				Host->SetActorLocation(Client->GetActorLocation() + FVector(120.f, 0.f, 20.f), false, nullptr, ETeleportType::TeleportPhysics);
				UE_LOG(LogSelva, Log, TEXT("[Test] L'hôte rejoint %s et maintient H"), *Client->GetName());
				if (USelvaDownedComponent* Downed = Host->FindComponentByClass<USelvaDownedComponent>())
				{
					Downed->SetHelpHeld(true);
				}
			}
		}), 46.f, false);
		return;
	}

	// Évasion automatique de l'hôte : H tant qu'il est ligoté ou que la porte est fermée, puis marche.
	GetWorldTimerManager().SetTimer(CaptureTestHandle, FTimerDelegate::CreateWeakLambda(this, [this, FindPlayer]()
	{
		APawn* Host = FindPlayer(true);
		USelvaDownedComponent* Downed = Host ? Host->FindComponentByClass<USelvaDownedComponent>() : nullptr;
		ASelvaCaptureCamp* Camp = Downed ? Downed->CaptureCamp.Get() : nullptr;
		if (!Camp || Downed->CaptureStartTime < 0.0)
		{
			return;
		}
		if (Downed->GetPlight() == ESelvaPlayerPlight::Bound)
		{
			Downed->SetHelpHeld(true);
			return;
		}
		static double NextLog = 0.0;
		if (GetWorld()->GetTimeSeconds() > NextLog)
		{
			NextLog = GetWorld()->GetTimeSeconds() + 2.0;
			UE_LOG(LogSelva, Log, TEXT("[Test] évasion : porte à %.0f cm, vitesse %.0f, vitesse max %.0f, porte %s, dans le camp %d"),
				FVector::Dist2D(Camp->GetDoorLocation(), Host->GetActorLocation()), Host->GetVelocity().Size2D(),
				Cast<ACharacter>(Host)->GetCharacterMovement()->MaxWalkSpeed, Camp->IsDoorOpen() ? TEXT("ouverte") : TEXT("fermée"),
				Camp->IsInsideCamp(Host->GetActorLocation()) ? 1 : 0);
			// Note : en test sans écran, l'hôte avance par petits pas balayés (le mouvement par
			// entrée n'est pas joué sur ce pion), ce qui suffit pour suivre le déroulé.
		}
		if (!Camp->IsDoorOpen())
		{
			// Devant la porte, de l'intérieur.
			const FVector ToDoor = Camp->GetDoorLocation() - Host->GetActorLocation();
			if (ToDoor.Size2D() > 120.f)
			{
				Host->AddActorWorldOffset(ToDoor.GetSafeNormal2D() * 15.f, true); // 3 m/s, contre les murs
			}
			Downed->SetHelpHeld(true);
			return;
		}
		Downed->SetHelpHeld(false);
		if (Camp->IsInsideCamp(Host->GetActorLocation()))
		{
			Host->AddActorWorldOffset(Camp->GetActorForwardVector() * 20.f, true); // 4 m/s
		}
		else
		{
			Downed->CaptureStartTime = -1.0;
			GetWorldTimerManager().ClearTimer(CaptureTestHandle);
		}
	}), 0.05f, true, 20.f);
#endif
}

void ASelvaGameMode::StartBestiaryTest(const FString& Type)
{
#if !UE_BUILD_SHIPPING
	struct FStep
	{
		float Time;
		TFunction<void(APawn* Host, APlayerController* PC, ASelvaEnemyCharacter* Enemy)> Run;
	};
	auto Nearest = [this](const APawn* Host, FName Id) -> ASelvaEnemyCharacter*
	{
		ASelvaEnemyCharacter* Best = nullptr;
		float BestDist = TNumericLimits<float>::Max();
		for (TActorIterator<ASelvaEnemyCharacter> It(GetWorld()); It; ++It)
		{
			const float Dist = FVector::Dist(It->GetActorLocation(), Host->GetActorLocation());
			if (!It->IsDead() && It->GetArchetype()->BuiltInId == Id && Dist < BestDist)
			{
				BestDist = Dist;
				Best = *It;
			}
		}
		return Best;
	};
	auto Place = [](APawn* Host, APlayerController* PC, const ASelvaEnemyCharacter* Enemy, float Dist, bool bFront)
	{
		const FVector Dir = Enemy->GetActorForwardVector() * (bFront ? 1.f : -1.f);
		const FVector Spot = Enemy->GetActorLocation() + Dir * Dist;
		Host->SetActorLocation(FVector(Spot.X, Spot.Y, Host->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
		PC->SetControlRotation((Enemy->GetActorLocation() - Host->GetActorLocation()).Rotation());
	};
	auto Hit = [](APawn* Host, APlayerController* PC, ASelvaEnemyCharacter* Enemy, const TCHAR* What)
	{
		const float Before = Enemy->GetHealth() ? Enemy->GetHealth()->GetHealth() : 0.f;
		UGameplayStatics::ApplyDamage(Enemy, 10.f, PC, Host, nullptr);
		UE_LOG(LogSelva, Log, TEXT("[Test] coup %s sur %s : vie %.0f -> %.0f, bras %d"), What, *Enemy->GetName(), Before,
			Enemy->GetHealth() ? Enemy->GetHealth()->GetHealth() : 0.f, Enemy->GetArmsLeft());
	};
	auto SetLight = [](APawn* Host, ESelvaPlayerLightMode Mode)
	{
		if (USelvaPlayerLightComponent* Light = Host->FindComponentByClass<USelvaPlayerLightComponent>())
		{
			Light->RequestMode(Mode);
		}
	};
	const FName Id(*Type);
	TArray<FStep> Steps;
	Steps.Add({ 10.f, [this, Id](APawn* Host, APlayerController*, ASelvaEnemyCharacter*)
	{
		const int32 Count = Id == TEXT("souche") ? 1 : 2; // les Entrelacs chassent par deux
		const FVector Center = Host->GetActorLocation() + Host->GetActorForwardVector() * 900.f;
		const int32 N = ASelvaEnemyCharacter::SpawnGroup(GetWorld(), Center, Count, USelvaEnemyArchetype::GetBuiltIn(Id), 50.f, 250.f);
		UE_LOG(LogSelva, Log, TEXT("[Test] %d %s apparu(s) à 9 m devant l'hôte"), N, *Id.ToString());
	} });
	if (Id == TEXT("entrelacs"))
	{
		Steps.Add({ 16.f, [Place, Hit](APawn* Host, APlayerController* PC, ASelvaEnemyCharacter* E) { Place(Host, PC, E, 150.f, true); Hit(Host, PC, E, TEXT("à mains nues")); } });
		Steps.Add({ 21.f, [Place, SetLight](APawn* Host, APlayerController* PC, ASelvaEnemyCharacter* E) { Place(Host, PC, E, 600.f, true); SetLight(Host, ESelvaPlayerLightMode::Flashlight); } });
		Steps.Add({ 22.f, [](APawn* Host, APlayerController* PC, ASelvaEnemyCharacter* E) { PC->SetControlRotation((E->GetActorLocation() - Host->GetActorLocation()).Rotation()); } });
		Steps.Add({ 27.f, [Place, SetLight](APawn* Host, APlayerController* PC, ASelvaEnemyCharacter* E) { SetLight(Host, ESelvaPlayerLightMode::Torch); Place(Host, PC, E, 180.f, true); } });
		Steps.Add({ 33.f, [Place, Hit](APawn* Host, APlayerController* PC, ASelvaEnemyCharacter* E) { Place(Host, PC, E, 150.f, true); Hit(Host, PC, E, TEXT("à la torche")); } });
		Steps.Add({ 39.f, [Place, Hit, SetLight](APawn* Host, APlayerController* PC, ASelvaEnemyCharacter* E) { SetLight(Host, ESelvaPlayerLightMode::Off); Place(Host, PC, E, 150.f, true); Hit(Host, PC, E, TEXT("après brûlure")); } });
	}
	else
	{
		Steps.Add({ 14.f, [Place](APawn* Host, APlayerController* PC, ASelvaEnemyCharacter* E) { Place(Host, PC, E, 300.f, true); } });
		Steps.Add({ 24.f, [this](APawn* Host, APlayerController*, ASelvaEnemyCharacter* E)
		{
			// Trois Greffés endormis plus loin (sans cible), que les spores doivent réveiller.
			const int32 N = ASelvaEnemyCharacter::SpawnGroup(GetWorld(), E->GetActorLocation(), 3, nullptr, 1800.f, 2200.f);
			UE_LOG(LogSelva, Log, TEXT("[Test] %d Greffés à 18-22 m de la Souche"), N);
		} });
		for (int32 I = 0; I < 3; ++I)
		{
			Steps.Add({ 26.f + 1.5f * I, [Place, Hit](APawn* Host, APlayerController* PC, ASelvaEnemyCharacter* E) { Place(Host, PC, E, 250.f, true); Hit(Host, PC, E, TEXT("de face")); } });
		}
		Steps.Add({ 31.f, [Place, Hit](APawn* Host, APlayerController* PC, ASelvaEnemyCharacter* E) { Place(Host, PC, E, 250.f, false); Hit(Host, PC, E, TEXT("de dos")); } });
		Steps.Add({ 32.f, [Place](APawn* Host, APlayerController* PC, ASelvaEnemyCharacter* E) { Place(Host, PC, E, 2500.f, false); } });
	}
	for (const FStep& Step : Steps)
	{
		FTimerHandle Handle;
		GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, Step, Nearest, Id]()
		{
			for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
			{
				APlayerController* PC = It->Get();
				APawn* Host = PC && PC->IsLocalController() ? PC->GetPawn() : nullptr;
				if (Host)
				{
					ASelvaEnemyCharacter* Enemy = Nearest(Host, Id);
					if (Enemy || Step.Time <= 10.f)
					{
						Step.Run(Host, PC, Enemy);
					}
					return;
				}
			}
		}), Step.Time, false);
	}
#endif
}

void ASelvaGameMode::HandlePawnDeath(AActor* DeadActor)
{
	ASelvaCharacter* Character = Cast<ASelvaCharacter>(DeadActor);
	AController* Controller = Character ? Character->GetController() : nullptr;
	if (!Character || !Controller)
	{
		return;
	}
	const ASelvaPlayerState* PS = Controller->GetPlayerState<ASelvaPlayerState>();

	// Le sac : à côté du point de passage dans une grotte ; en surface, caché dans le camp de capture
	// (lot 4), sinon sur le lieu de la mort.
	const bool bCave = PS && PS->IsInCave() && PS->bHasCaveCheckpoint;
	FVector BagSpot = Character->GetActorLocation();
	if (USelvaCaptureSubsystem* Capture = USelvaCaptureSubsystem::Get(this))
	{
		Capture->PrepareDeath(Character, Controller, bCave, BagSpot);
	}
	if (bCave)
	{
		BagSpot = PS->CaveCheckpoint.GetLocation() + PS->CaveCheckpoint.GetRotation().GetRightVector() * 120.f;
	}
	if (USelvaInventoryComponent* Inventory = Character->GetInventory())
	{
		ASelvaItemBag* Bag = Inventory->DropIntoBag(BagSpot, PS ? PS->GetPlayerName() : FString());
		// Repère GPS du sac (répliqué au propriétaire) ; il s'efface quand le sac est vidé.
		if (ASelvaPlayerState* BagPS = Controller->GetPlayerState<ASelvaPlayerState>(); BagPS && Bag)
		{
			Bag->OwnerState = BagPS;
			BagPS->DeathBag = Bag;
			BagPS->DeathBagLocation = Bag->GetActorLocation();
			BagPS->bHasDeathBag = true;
			BagPS->ForceNetUpdate();
		}
	}
	Character->DropAllCarriedLogs(); // bûches au sol (l'équipement de départ reste)
	Character->GetCharacterMovement()->DisableMovement();
	UE_LOG(LogSelva, Log, TEXT("%s mort : sac en %s, réapparition dans %.0f s"), *GetNameSafe(Controller), *BagSpot.ToCompactString(), RespawnDelay);

	// Écran de mort : compte à rebours et lieu de réapparition (même ordre que RespawnPlayer).
	if (ASelvaPlayerState* DeadPS = Controller->GetPlayerState<ASelvaPlayerState>())
	{
		const AGameStateBase* State = GetGameState<AGameStateBase>();
		DeadPS->RespawnServerTime = (State ? State->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds()) + RespawnDelay;
		DeadPS->RespawnWhere = bCave ? TEXT("au dernier point de passage de la grotte")
			: DeadPS->bHasRestPoint ? TEXT("à ton dernier abri") : TEXT("au point de départ, sur la plage");
		DeadPS->ForceNetUpdate();
	}
	FTimerHandle Handle;
	GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateUObject(this, &ASelvaGameMode::RespawnPlayer, TWeakObjectPtr<AController>(Controller)), RespawnDelay, false);
}

void ASelvaGameMode::RespawnPlayer(TWeakObjectPtr<AController> WeakController)
{
	AController* Controller = WeakController.Get();
	if (!Controller)
	{
		return;
	}
	ASelvaPlayerState* PS = Controller->GetPlayerState<ASelvaPlayerState>();
	const bool bCave = PS && PS->IsInCave() && PS->bHasCaveCheckpoint;
	if (APawn* OldPawn = Controller->GetPawn())
	{
		Controller->UnPossess();
		OldPawn->Destroy();
	}
	if (PS)
	{
		PS->RespawnServerTime = 0.f;
		PS->RespawnWhere.Reset();
		PS->CaveZoneCount = 0; // le nouveau pion recompte ses zones de grotte en y apparaissant
	}
	USelvaCaptureSubsystem* Capture = USelvaCaptureSubsystem::Get(this);
	FTransform CampSpot;
	// Un point de réapparition encombré (couchage contre un mur, pion posé dans le sol) ne doit
	// jamais laisser le joueur sans corps : on essaie un peu plus haut, puis autour, puis le départ.
	auto RestartNear = [this, Controller](const FTransform& Spot)
	{
		static const FVector Offsets[] = { FVector(0.f, 0.f, 0.f), FVector(0.f, 0.f, 100.f), FVector(150.f, 0.f, 100.f),
			FVector(-150.f, 0.f, 100.f), FVector(0.f, 150.f, 100.f), FVector(0.f, -150.f, 100.f), FVector(0.f, 0.f, 250.f) };
		for (const FVector& Offset : Offsets)
		{
			FTransform Try = Spot;
			Try.AddToTranslation(Offset);
			RestartPlayerAtTransform(Controller, Try);
			if (Controller->GetPawn())
			{
				return;
			}
		}
		UE_LOG(LogSelva, Warning, TEXT("Réapparition impossible en %s : point de départ"), *Spot.GetLocation().ToCompactString());
		RestartPlayer(Controller);
	};
	if (bCave)
	{
		RestartNear(PS->CaveCheckpoint);
	}
	else if (Capture && Capture->GetWakeTransform(Controller, CampSpot))
	{
		RestartNear(CampSpot); // réveil dans la cage du camp
	}
	else if (PS && PS->bHasRestPoint)
	{
		RestartNear(FTransform(PS->RestPoint));
	}
	else
	{
		RestartPlayer(Controller); // point de départ de la carte
	}
	if (Capture)
	{
		Capture->WakeUp(Controller, Controller->GetPawn()); // lien, liane, vie basse
	}
}
