// Selva - PlayerController.

#include "SelvaPlayerController.h"
#include "SelvaGpsComponent.h"
#include "SelvaAudio.h"
#include "SelvaSkillsComponent.h"

#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "InputKeyEventArgs.h"
#include "SelvaHUD.h"
#include "SelvaSaveGame.h"
#include "Kismet/GameplayStatics.h"
#include "Selva.h"
#include "SelvaCharacter.h"
#include "SelvaCompanionCommandComponent.h"
#include "SelvaCompanionSubsystem.h"
#include "SelvaCraftingComponent.h"
#include "SelvaGameState.h"
#include "SelvaGraphicsSubsystem.h"
#include "SelvaInventoryComponent.h"
#include "SelvaMapData.h"
#include "SelvaMapSettings.h"
#include "SelvaPlayerState.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaSaveSubsystem.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "Misc/Paths.h"
#include "Misc/App.h"
#include "SelvaVoice.h"

ASelvaPlayerController::ASelvaPlayerController()
{
	CompanionCommand = CreateDefaultSubobject<USelvaCompanionCommandComponent>(TEXT("CompanionCommand"));
}

void ASelvaPlayerController::BeginPlay()
{
	Super::BeginPlay();

	// Jeu à la première personne : la souris pilote la caméra, pas un curseur.
	if (IsLocalController())
	{
		SetInputMode(FInputModeGameOnly());
		bShowMouseCursor = false;
	}
}

void ASelvaPlayerController::PawnLeavingGame()
{
	// Garde sa fiche (position, survie, couchage) pour la prochaine sauvegarde, avant que ses affaires tombent.
	if (USelvaSaveSubsystem* SaveSystem = USelvaSaveSubsystem::Get(this))
	{
		SaveSystem->OnPlayerLeaving(this);
	}
	if (ASelvaCharacter* SelvaPawn = Cast<ASelvaCharacter>(GetPawn()))
	{
		SelvaPawn->DropAllCarriedLogs();
	}
	// Son survivant reste dans l'équipe : un compagnon IA reprend le pion, là où il est.
	if (USelvaCompanionSubsystem* Companions = USelvaCompanionSubsystem::Get(this))
	{
		Companions->ReleaseToCompanion(this);
	}
	Super::PawnLeavingGame();
}

void ASelvaPlayerController::HostGame()
{
	const FString MapName = UGameplayStatics::GetCurrentLevelName(this, /*bRemovePrefixString*/ true);
	UE_LOG(LogSelva, Log, TEXT("HostGame : ouverture de %s en listen server"), *MapName);
	UGameplayStatics::OpenLevel(this, FName(*MapName), /*bAbsolute*/ true, TEXT("listen"));
}

void ASelvaPlayerController::Selva(const FString& Command)
{
#if !UE_BUILD_SHIPPING
	// « graphics [bas | moyen | haut | auto | next | state] » : qualité graphique (tests).
	if (Command.StartsWith(TEXT("graphics")))
	{
		TArray<FString> GraphicsParts;
		Command.ParseIntoArrayWS(GraphicsParts);
		if (USelvaGraphicsSubsystem* Graphics = USelvaGraphicsSubsystem::Get(this))
		{
			const FString Verb = GraphicsParts.Num() > 1 ? GraphicsParts[1] : TEXT("state");
			if (Verb == TEXT("bas") || Verb == TEXT("leger") || Verb == TEXT("0")) { Graphics->ApplyPreset(ESelvaGraphicsPreset::Light); }
			else if (Verb == TEXT("moyen") || Verb == TEXT("1")) { Graphics->ApplyPreset(ESelvaGraphicsPreset::Medium); }
			else if (Verb == TEXT("haut") || Verb == TEXT("2")) { Graphics->ApplyPreset(ESelvaGraphicsPreset::High); }
			else if (Verb == TEXT("auto")) { Graphics->ApplyPreset(USelvaGraphicsSubsystem::DetectPreset()); }
			else if (Verb == TEXT("next")) { ChangeGraphicsPreset(+1); }
			UE_LOG(LogSelva, Log, TEXT("[Graphismes] état : %s%s"), *Graphics->DescribeState(), Graphics->WasAutoDetected() ? TEXT(" (choisi au premier lancement)") : TEXT(""));
		}
		return;
	}
	// « son ... » et « soundtest » : réglages et test du son (SelvaAudio).
	{
		TArray<FString> SoundParts;
		Command.ParseIntoArrayWS(SoundParts);
		if (SoundParts.Num() > 0 && (SoundParts[0] == TEXT("son") || SoundParts[0] == TEXT("soundtest")))
		{
			if (USelvaAudioSubsystem* Audio = USelvaAudioSubsystem::Get(this))
			{
				Audio->HandleCommand(SoundParts, this);
			}
			return;
		}
	}
	// « savemenu [open | close | pick N] » : pilote le menu de partie comme au clavier (tests).
	if (Command.StartsWith(TEXT("savemenu")))
	{
		TArray<FString> MenuParts;
		Command.ParseIntoArrayWS(MenuParts);
		const FString Verb = MenuParts.Num() > 1 ? MenuParts[1] : TEXT("open");
		if (Verb == TEXT("close"))
		{
			CloseSaveMenu();
		}
		else
		{
			OpenSaveMenu();
			if (Verb == TEXT("pick") && MenuParts.Num() > 2)
			{
				ActivateSaveMenuRow(FCString::Atoi(*MenuParts[2]), /*bForce*/ true);
			}
		}
		for (int32 Index = 0; Index < SaveMenuRows.Num(); ++Index)
		{
			UE_LOG(LogSelva, Log, TEXT("[Menu] %d : %s %s"), Index, *SaveMenuRows[Index].Label, *SaveMenuRows[Index].Detail);
		}
		UE_LOG(LogSelva, Log, TEXT("[Menu] ouvert %d, message « %s »"), bSaveMenuOpen, *SaveMenuMessage);
		return;
	}
	// « ui bag | craft | book | map | pause | close », « mark x y [icone] », « unmark id »,
	// « discover code | all », « mapview cx cy zoom », « bagfilter n », « bagselect n » : interface (tests, captures).
	{
		TArray<FString> UiParts;
		Command.ParseIntoArrayWS(UiParts);
		ASelvaHUD* UiHUD = Cast<ASelvaHUD>(GetHUD());
		const FString Verb = UiParts.Num() > 0 ? UiParts[0] : FString();
		if (Verb == TEXT("ui") && UiParts.Num() > 1)
		{
			const FString What = UiParts[1];
			CloseAllPanels();
			if (What == TEXT("bag")) { OpenBag(); }
			else if (What == TEXT("craft")) { if (ASelvaCharacter* P = Cast<ASelvaCharacter>(GetPawn())) { P->GetCrafting()->OpenMenu(); } }
			else if (What == TEXT("book")) { if (ASelvaCharacter* P = Cast<ASelvaCharacter>(GetPawn())) { if (!P->IsBookOpen()) { P->OpenBook(); } } }
			else if (What == TEXT("map")) { OpenMap(); }
			else if (What == TEXT("skills")) { OpenSkills(); }
			else if (What == TEXT("pause")) { OpenSaveMenu(); }
			else if (What == TEXT("help") && UiHUD) { UiHUD->ToggleHelp(); }
			UE_LOG(LogSelva, Log, TEXT("[UI] %s : sac %d carte %d pause %d"), *What, bBagOpen, bMapOpen, bSaveMenuOpen);
			return;
		}
		if (Verb == TEXT("mark") && UiParts.Num() >= 3)
		{
			const int32 Icon = UiParts.Num() > 3 ? FCString::Atoi(*UiParts[3]) : 0;
			Server_AddMapMarker(FVector2D(FCString::Atof(*UiParts[1]), FCString::Atof(*UiParts[2])), static_cast<ESelvaMarkerIcon>(FMath::Clamp(Icon, 0, 4)));
			return;
		}
		if (Verb == TEXT("unmark") && UiParts.Num() >= 2)
		{
			Server_RemoveMapMarker(FCString::Atoi(*UiParts[1]));
			return;
		}
		if (Verb == TEXT("discover") && UiParts.Num() >= 2)
		{
			if (ASelvaGameState* GS = ASelvaGameState::Get(this); GS && HasAuthority())
			{
				for (const FSelvaMapPoi& Poi : FSelvaMapData::Get().Pois)
				{
					if (UiParts[1] == TEXT("all") || Poi.Code == FName(*UiParts[1]))
					{
						GS->DiscoverPlace(Poi.Code, TEXT("test"));
					}
				}
			}
			return;
		}
		if (Verb == TEXT("mapview") && UiParts.Num() >= 4 && UiHUD)
		{
			UiHUD->SetMapView(FVector2D(FCString::Atof(*UiParts[1]), FCString::Atof(*UiParts[2])), FCString::Atof(*UiParts[3]));
			return;
		}
		if (Verb == TEXT("bagfilter") && UiParts.Num() >= 2 && UiHUD)
		{
			UiHUD->SetBagFilter(FMath::Clamp(FCString::Atoi(*UiParts[1]), 0, ASelvaHUD::GetBagFilterCount() - 1));
			return;
		}
		if (Verb == TEXT("bagselect") && UiParts.Num() >= 2)
		{
			if (USelvaInventoryComponent* Inventory = GetPawnInventory())
			{
				Inventory->SetSelectedSlot(FCString::Atoi(*UiParts[1]));
			}
			return;
		}
		if (Verb == TEXT("uishot") && UiParts.Num() >= 2)
		{
			// Capture avec l'interface (le HUD et ses panneaux) : Saved/Screenshots/<nom>.png.
			const FString File = FPaths::ProjectSavedDir() / TEXT("Screenshots") / (UiParts[1] + TEXT(".png"));
			FScreenshotRequest::RequestScreenshot(File, /*bShowUI*/ true, /*bAddFilenameSuffix*/ false);
			UE_LOG(LogSelva, Log, TEXT("[UI] capture demandée : %s"), *File);
			return;
		}
		if (Verb == TEXT("gps") && UiParts.Num() >= 2)
		{
			// « gps up | down | toggle | zoom z | state | set <nom> <valeurs> » : GPS tenu en main gauche (tests, captures).
			ASelvaCharacter* P = Cast<ASelvaCharacter>(GetPawn());
			USelvaGpsComponent* Gps = P ? P->GetGps() : nullptr;
			if (Gps)
			{
				if (UiParts[1] == TEXT("up")) { Gps->SetRaised(true); }
				else if (UiParts[1] == TEXT("down")) { Gps->SetRaised(false); }
				else if (UiParts[1] == TEXT("toggle")) { Gps->ToggleRaised(); }
				else if (UiParts[1] == TEXT("zoom") && UiParts.Num() >= 3) { Gps->SetScreenZoom(FCString::Atof(*UiParts[2])); }
				else if (UiParts[1] == TEXT("set") && UiParts.Num() >= 4)
				{
					TArray<FString> Args(UiParts);
					Args.RemoveAt(0, 2);
					if (!Gps->DebugSet(Args)) { UE_LOG(LogSelva, Warning, TEXT("[GPS] réglage inconnu : %s"), *Command); }
					Gps->DebugLog();
				}
				UE_LOG(LogSelva, Log, TEXT("[GPS] état : a un GPS %d, levé %d, geste %.2f, zoom %.2f, écran %d"), Gps->HasGps(), Gps->IsRaised(),
					Gps->GetRaiseAlpha(), Gps->GetScreenZoom(), Gps->GetScreenTexture() != nullptr);
			}
			return;
		}
		if (Verb == TEXT("mapstate"))
		{
			if (const ASelvaGameState* GS = ASelvaGameState::Get(this))
			{
				UE_LOG(LogSelva, Log, TEXT("[Carte] état : %d lieux découverts, %d marqueurs"), GS->DiscoveredPlaces.Num(), GS->MapMarkers.Num());
				for (const FSelvaMapMarker& Marker : GS->MapMarkers)
				{
					UE_LOG(LogSelva, Log, TEXT("[Carte]   marqueur %d (%.0f, %.0f) icône %d par %s"), Marker.Id, Marker.Pos.X, Marker.Pos.Y,
						static_cast<int32>(Marker.Icon), *ASelvaPlayerState::GetCharacterNameAt(Marker.OwnerIndex));
				}
			}
			return;
		}
	}
	// « after <secondes> <commande...> » est porté par le contrôleur : la suite d'un test survit
	// à la mort et à la réapparition du pion.
	TArray<FString> Parts;
	Command.ParseIntoArrayWS(Parts);
	if (Parts.Num() >= 3 && Parts[0] == TEXT("after"))
	{
		FString Rest = Parts[2];
		for (int32 Index = 3; Index < Parts.Num(); ++Index)
		{
			Rest += TEXT(" ") + Parts[Index];
		}
		FTimerHandle Handle;
		GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, Rest]() { Selva(Rest); }),
			FMath::Max(FCString::Atof(*Parts[1]), 0.05f), false);
		return;
	}
#endif
	if (ASelvaCharacter* SelvaPawn = Cast<ASelvaCharacter>(GetPawn()))
	{
		SelvaPawn->RunDebugString(Command);
	}
}

void ASelvaPlayerController::SelvaGiveLogs(int32 Count) { Selva(FString::Printf(TEXT("givelogs %d"), Count)); }
void ASelvaPlayerController::SelvaSpawnPlans(int32 Count) { Selva(FString::Printf(TEXT("spawnplans %d"), Count)); }
void ASelvaPlayerController::SelvaSpawnBuilt(int32 Count) { Selva(FString::Printf(TEXT("spawnbuilt %d"), Count)); }
void ASelvaPlayerController::SelvaPerf(float Seconds) { Selva(FString::Printf(TEXT("perf %f"), Seconds)); }

void ASelvaPlayerController::JoinGame(const FString& Address)
{
	if (Address.IsEmpty())
	{
		UE_LOG(LogSelva, Warning, TEXT("JoinGame : adresse vide (ex. JoinGame 127.0.0.1)"));
		return;
	}
	UE_LOG(LogSelva, Log, TEXT("JoinGame : connexion à %s"), *Address);
	ClientTravel(Address, TRAVEL_Absolute);
}

// ---------------------------------------------------------------------------------------
// Menu de partie
// ---------------------------------------------------------------------------------------

void ASelvaPlayerController::RebuildSaveMenu()
{
	SaveMenuRows.Reset();
	SaveMenuPendingConfirm = INDEX_NONE;
	if (bConsentPrompt)
	{
		// Question de l'accord : deux choix seulement (Échap = refuser).
		SaveMenuRows.Add({ FSelvaSaveMenuRow::EAction::VoiceAccept, TEXT("J'accepte"), TEXT("les mutants pourront imiter ma voix"), FString(), false });
		SaveMenuRows.Add({ FSelvaSaveMenuRow::EAction::VoiceRefuse, TEXT("Je refuse"), TEXT("rien n'est gardé"), FString(), false });
		SaveMenuSelected = FMath::Clamp(SaveMenuSelected, 0, SaveMenuRows.Num() - 1);
		return;
	}
	// Voix volées : réglage et effacement, pour chaque joueur (hôte ou invité).
	auto AddVoiceRows = [this]()
	{
		const ASelvaCharacter* SelvaPawn = Cast<ASelvaCharacter>(GetPawn());
		const USelvaVoiceActivityComponent* Voice = SelvaPawn ? SelvaPawn->FindComponentByClass<USelvaVoiceActivityComponent>() : nullptr;
		if (Voice)
		{
			SaveMenuRows.Add({ FSelvaSaveMenuRow::EAction::VoiceToggle, Voice->IsConsenting() ? TEXT("Voix volées : oui") : TEXT("Voix volées : non"),
				TEXT("les mutants peuvent imiter votre voix"), FString(), false });
			SaveMenuRows.Add({ FSelvaSaveMenuRow::EAction::VoiceErase, TEXT("Effacer ma voix"), TEXT("retire vos extraits chez l'hôte"), FString(), true });
		}
	};
	USelvaSaveSubsystem* SaveSystem = USelvaSaveSubsystem::Get(this);
	if (!SaveSystem || !USelvaSaveSubsystem::IsHostController(this))
	{
		SaveMenuMessage = TEXT("Seul l'hôte peut sauvegarder ou charger la partie.");
		SaveMenuRows.Add({ FSelvaSaveMenuRow::EAction::Close, TEXT("Reprendre"), FString(), FString(), false });
		AddGraphicsMenuRow();
		AddVoiceRows();
		SaveMenuRows.Add({ FSelvaSaveMenuRow::EAction::Quit, TEXT("Quitter le jeu"), FString(), FString(), true });
		SaveMenuSelected = FMath::Clamp(SaveMenuSelected, 0, SaveMenuRows.Num() - 1);
		return;
	}
	const FString Current = SaveSystem->GetCurrentSlot();
	SaveMenuRows.Add({ FSelvaSaveMenuRow::EAction::Close, TEXT("Reprendre"), FString(), FString(), false });
	SaveMenuRows.Add({ FSelvaSaveMenuRow::EAction::Save, TEXT("Sauvegarder"),
		Current.IsEmpty() ? TEXT("nouvel emplacement") : Current, FString(), false });
	SaveMenuRows.Add({ FSelvaSaveMenuRow::EAction::NewGame, TEXT("Nouvelle partie"), TEXT("le monde repart de zéro"), FString(), true });

	TArray<FSelvaSaveSlotInfo> Slots;
	USelvaSaveSubsystem::GetSaveSlots(Slots);
	for (const FSelvaSaveSlotInfo& Info : Slots)
	{
		FString Detail = Info.Describe();
		Detail.RemoveFromStart(Info.SlotName);
		Detail.RemoveFromStart(TEXT(" "));
		SaveMenuRows.Add({ FSelvaSaveMenuRow::EAction::Load, TEXT("Charger ") + Info.SlotName, Detail, Info.SlotName, true });
	}
	if (Slots.IsEmpty())
	{
		SaveMenuRows.Add({ FSelvaSaveMenuRow::EAction::None, TEXT("Aucune sauvegarde"), TEXT("dormez sur un couchage ou choisissez Sauvegarder"), FString(), false });
	}
	AddGraphicsMenuRow();
	AddVoiceRows();
	SaveMenuRows.Add({ FSelvaSaveMenuRow::EAction::Quit, TEXT("Quitter le jeu"), TEXT("sans sauvegarder"), FString(), true });
	SaveMenuSelected = FMath::Clamp(SaveMenuSelected, 0, SaveMenuRows.Num() - 1);
}

void ASelvaPlayerController::AddGraphicsMenuRow()
{
	// Qualité graphique (réglage du poste, pas de la partie : l'hôte et les invités ont chacun la leur).
	if (const USelvaGraphicsSubsystem* Graphics = USelvaGraphicsSubsystem::Get(this))
	{
		SaveMenuRows.Add({ FSelvaSaveMenuRow::EAction::Graphics,
			TEXT("Qualité graphique : ") + USelvaGraphicsSubsystem::GetPresetName(Graphics->GetPreset()),
			USelvaGraphicsSubsystem::GetPresetDescription(Graphics->GetPreset()), FString(), false });
	}
}

void ASelvaPlayerController::ChangeGraphicsPreset(int32 Direction)
{
	USelvaGraphicsSubsystem* Graphics = USelvaGraphicsSubsystem::Get(this);
	if (!Graphics)
	{
		return;
	}
	Graphics->CyclePreset(Direction);
	const int32 Kept = SaveMenuSelected;
	RebuildSaveMenu();
	SaveMenuSelected = Kept;
	SaveMenuMessage = GIsEditor
		? TEXT("Dans l'éditeur, le réglage est retenu mais pas appliqué (il l'est en jeu).")
		: FString::Printf(TEXT("Qualité %s appliquée et enregistrée."), *USelvaGraphicsSubsystem::GetPresetName(Graphics->GetPreset()));
}

void ASelvaPlayerController::OpenSaveMenu()
{
	if (!IsLocalController())
	{
		return;
	}
	if (const ASelvaCharacter* SelvaPawn = Cast<ASelvaCharacter>(GetPawn()))
	{
		if (SelvaPawn->IsCraftMenuOpen() || SelvaPawn->IsBookOpen())
		{
			return; // un seul panneau à la fois : Échap ferme d'abord celui-là (géré par le personnage)
		}
	}
	if (!bSaveMenuOpen)
	{
		SaveMenuSelected = 0;
		SaveMenuMessage.Reset();
		bConsentPrompt = false;
	}
	if (!bSaveMenuOpen)
	{
		SelvaSound::Play2D(this, TEXT("UI.Ouvre"));
	}
	bSaveMenuOpen = true;
	RebuildSaveMenu();
	FlushPressedKeys();
	SetShowMouseCursor(true);
	FInputModeGameAndUI Mode;
	Mode.SetHideCursorDuringCapture(false);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::LockAlways);
	SetInputMode(Mode);
}

void ASelvaPlayerController::OpenConsentPrompt()
{
	if (!IsLocalController())
	{
		return;
	}
	if (bSaveMenuOpen && !bConsentPrompt)
	{
		CloseSaveMenu();
	}
	OpenSaveMenu();
	bConsentPrompt = true;
	SaveMenuSelected = 0;
	SaveMenuMessage = TEXT("Votre micro peut être enregistré par moments, gardé par l'hôte de la partie et rejoué, déformé, par des mutants. Vous pourrez changer d'avis ou effacer votre voix dans le menu Échap.");
	RebuildSaveMenu();
}

void ASelvaPlayerController::CloseSaveMenu()
{
	if (!bSaveMenuOpen)
	{
		return;
	}
	if (bConsentPrompt)
	{
		// Fermer la question sans répondre (Échap) : refusé, réglable plus tard.
		bConsentPrompt = false;
		if (ASelvaCharacter* SelvaPawn = Cast<ASelvaCharacter>(GetPawn()))
		{
			if (USelvaVoiceActivityComponent* Voice = SelvaPawn->FindComponentByClass<USelvaVoiceActivityComponent>())
			{
				if (Voice->NeedsConsentPrompt())
				{
					Voice->SetConsent(false);
				}
			}
		}
	}
	bSaveMenuOpen = false;
	SaveMenuPendingConfirm = INDEX_NONE;
	FlushPressedKeys();
	SetShowMouseCursor(false);
	SetInputMode(FInputModeGameOnly());
}

void ASelvaPlayerController::ActivateSaveMenuRow(int32 Index, bool bForce)
{
	if (!SaveMenuRows.IsValidIndex(Index))
	{
		return;
	}
	SaveMenuSelected = Index;
	const FSelvaSaveMenuRow Row = SaveMenuRows[Index];
	if (Row.bNeedsConfirm && !bForce && SaveMenuPendingConfirm != Index)
	{
		SaveMenuPendingConfirm = Index;
		SaveMenuMessage = Row.Action == FSelvaSaveMenuRow::EAction::VoiceErase
			? TEXT("Vos extraits de voix seront effacés chez l'hôte. Validez encore pour confirmer.")
			: TEXT("La partie en cours sera perdue si elle n'est pas sauvegardée. Validez encore pour confirmer.");
		return;
	}
	SaveMenuPendingConfirm = INDEX_NONE;
	USelvaSaveSubsystem* SaveSystem = USelvaSaveSubsystem::Get(this);
	ASelvaCharacter* VoicePawn = Cast<ASelvaCharacter>(GetPawn());
	USelvaVoiceActivityComponent* Voice = VoicePawn ? VoicePawn->FindComponentByClass<USelvaVoiceActivityComponent>() : nullptr;
	switch (Row.Action)
	{
	case FSelvaSaveMenuRow::EAction::VoiceAccept:
	case FSelvaSaveMenuRow::EAction::VoiceRefuse:
		if (Voice)
		{
			Voice->SetConsent(Row.Action == FSelvaSaveMenuRow::EAction::VoiceAccept);
		}
		CloseSaveMenu();
		break;
	case FSelvaSaveMenuRow::EAction::VoiceToggle:
		if (Voice)
		{
			Voice->SetConsent(!Voice->IsConsenting());
			RebuildSaveMenu();
			SaveMenuSelected = Index;
			SaveMenuMessage = Voice->IsConsenting() ? TEXT("Voix volées acceptées.") : TEXT("Voix volées refusées : vos extraits sont effacés chez l'hôte.");
		}
		break;
	case FSelvaSaveMenuRow::EAction::VoiceErase:
		if (Voice)
		{
			Voice->EraseMyVoice();
			SaveMenuMessage = TEXT("Votre voix est effacée chez l'hôte.");
		}
		break;
	case FSelvaSaveMenuRow::EAction::Close:
		CloseSaveMenu();
		break;
	case FSelvaSaveMenuRow::EAction::Save:
		if (SaveSystem && SaveSystem->SaveGame(FString(), TEXT("menu")))
		{
			RebuildSaveMenu();
			SaveMenuMessage = FString::Printf(TEXT("Partie sauvegardée dans %s."), *SaveSystem->GetCurrentSlot());
		}
		else
		{
			SaveMenuMessage = TEXT("La sauvegarde a échoué (voir le journal).");
		}
		break;
	case FSelvaSaveMenuRow::EAction::NewGame:
		if (SaveSystem && SaveSystem->StartNewGame())
		{
			SaveMenuMessage = TEXT("Nouvelle partie...");
			CloseSaveMenu();
		}
		break;
	case FSelvaSaveMenuRow::EAction::Load:
		if (SaveSystem && SaveSystem->LoadGame(Row.Slot))
		{
			SaveMenuMessage = FString::Printf(TEXT("Chargement de %s..."), *Row.Slot);
			CloseSaveMenu();
		}
		else
		{
			SaveMenuMessage = FString::Printf(TEXT("Impossible de charger %s."), *Row.Slot);
		}
		break;
	case FSelvaSaveMenuRow::EAction::Graphics:
		ChangeGraphicsPreset(+1);
		break;
	case FSelvaSaveMenuRow::EAction::Quit:
		ConsoleCommand(TEXT("quit"));
		break;
	default:
		break;
	}
}

bool ASelvaPlayerController::HandleSaveMenuKey(const FKey& Key)
{
	const int32 Count = SaveMenuRows.Num();
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_Special_Right || Key == EKeys::Gamepad_FaceButton_Right)
	{
		CloseSaveMenu();
	}
	else if ((Key == EKeys::Up || Key == EKeys::W || Key == EKeys::MouseScrollUp || Key == EKeys::Gamepad_DPad_Up) && Count > 0)
	{
		SaveMenuSelected = (SaveMenuSelected + Count - 1) % Count;
		SaveMenuPendingConfirm = INDEX_NONE;
	}
	else if ((Key == EKeys::Down || Key == EKeys::S || Key == EKeys::MouseScrollDown || Key == EKeys::Gamepad_DPad_Down) && Count > 0)
	{
		SaveMenuSelected = (SaveMenuSelected + 1) % Count;
		SaveMenuPendingConfirm = INDEX_NONE;
	}
	else if ((Key == EKeys::Left || Key == EKeys::Right || Key == EKeys::A || Key == EKeys::D || Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_DPad_Right)
		&& SaveMenuRows.IsValidIndex(SaveMenuSelected) && SaveMenuRows[SaveMenuSelected].Action == FSelvaSaveMenuRow::EAction::Graphics)
	{
		// Qualité graphique : Gauche / Droite passent au profil précédent / suivant.
		ChangeGraphicsPreset(Key == EKeys::Left || Key == EKeys::A || Key == EKeys::Gamepad_DPad_Left ? -1 : +1);
	}
	else if (Key == EKeys::Enter || Key == EKeys::SpaceBar || Key == EKeys::E || Key == EKeys::Gamepad_FaceButton_Bottom)
	{
		ActivateSaveMenuRow(SaveMenuSelected);
	}
	else if (Key == EKeys::LeftMouseButton)
	{
		float MouseX = 0.f, MouseY = 0.f;
		const ASelvaHUD* SelvaHUD = Cast<ASelvaHUD>(GetHUD());
		if (SelvaHUD && GetMousePosition(MouseX, MouseY))
		{
			const int32 Row = SelvaHUD->HitTestSaveMenu(FVector2D(MouseX, MouseY));
			if (Row != INDEX_NONE)
			{
				ActivateSaveMenuRow(Row);
			}
		}
	}
	return true;
}

bool ASelvaPlayerController::InputKey(const FInputKeyEventArgs& Params)
{
	if (bSaveMenuOpen)
	{
		// Menu ouvert : il prend tout, le personnage ne bouge pas et ne regarde pas.
		if (Params.Event == IE_Pressed)
		{
			HandleSaveMenuKey(Params.Key);
		}
		else if (Params.Event == IE_Axis && Params.Key == EKeys::MouseY)
		{
			// Survol : la ligne sous la souris devient la ligne choisie.
			float MouseX = 0.f, MouseY = 0.f;
			const ASelvaHUD* SelvaHUD = Cast<ASelvaHUD>(GetHUD());
			const int32 Row = SelvaHUD && GetMousePosition(MouseX, MouseY) ? SelvaHUD->HitTestSaveMenu(FVector2D(MouseX, MouseY)) : INDEX_NONE;
			if (Row != INDEX_NONE && Row != SaveMenuSelected)
			{
				SaveMenuSelected = Row;
				SaveMenuPendingConfirm = INDEX_NONE;
			}
		}
		return true;
	}
	// Menu d'ordres aux compagnons (O) : il prend ses touches (Échap le ferme avant le menu de partie).
	// Pas par-dessus un panneau (sac, carte, fabrication, livre) : il se ferme quand l'un s'ouvre.
	if (CompanionCommand && CompanionCommand->IsMenuOpen() && IsAnyPanelOpen())
	{
		CompanionCommand->CloseMenu();
	}
	if (Params.Event == IE_Pressed && CompanionCommand && !IsAnyPanelOpen() && CompanionCommand->HandleKey(Params.Key))
	{
		return true;
	}
	if (bMapOpen)
	{
		HandleMapKey(Params);
		return true; // carte ouverte : le personnage ne bouge pas et ne regarde pas
	}
	if (bSkillsOpen)
	{
		if (Params.Event == IE_Pressed)
		{
			HandleSkillsKey(Params.Key);
		}
		return true; // panneau ouvert : le personnage ne bouge pas et ne regarde pas
	}
	if (bBagOpen)
	{
		if (Params.Event == IE_Pressed)
		{
			HandleBagKey(Params.Key);
		}
		return true;
	}

	ASelvaCharacter* SelvaPawn = Cast<ASelvaCharacter>(GetPawn());
	ASelvaHUD* SelvaHUD = Cast<ASelvaHUD>(GetHUD());
	USelvaGpsComponent* Gps = SelvaPawn ? SelvaPawn->GetGps() : nullptr;
	// M relâchée vite : baisse le GPS (s'il n'a pas été levé par ce même appui).
	if (Params.Event == IE_Released && Params.Key == EKeys::M && bGpsKeyDown)
	{
		bGpsKeyDown = false;
		if (Gps && !bGpsRaisedByPress && !bGpsHoldOpenedMap)
		{
			Gps->SetRaised(false);
		}
		return true;
	}
	// GPS levé : la molette zoome son écran (sauf en construction, où elle tourne la pièce).
	if (Params.Event == IE_Pressed && Gps && Gps->IsRaised() && (Params.Key == EKeys::MouseScrollUp || Params.Key == EKeys::MouseScrollDown)
		&& !(SelvaPawn && SelvaPawn->IsInBuildMode()))
	{
		Gps->ZoomStep(Params.Key == EKeys::MouseScrollUp ? 1 : -1);
		return true;
	}
	if (Params.Event != IE_Pressed)
	{
		return Super::InputKey(Params);
	}
	const FKey Key = Params.Key;
	if (Key == EKeys::F1)
	{
		if (SelvaHUD)
		{
			SelvaHUD->ToggleHelp();
		}
		return true;
	}

	// Fabrication ouverte (gérée par le personnage) : I / Tab ou l'onglet « Sac » passent au sac, Échap ferme.
	if (SelvaPawn && SelvaPawn->IsCraftMenuOpen())
	{
		bool bToBag = Key == EKeys::I || Key == EKeys::Tab;
		if (Key == EKeys::LeftMouseButton && SelvaHUD)
		{
			float MouseX = 0.f, MouseY = 0.f;
			bToBag = GetMousePosition(MouseX, MouseY) && SelvaHUD->HitTestUI(FVector2D(MouseX, MouseY)).Type == ESelvaUIHit::TabBag;
		}
		if (bToBag)
		{
			OpenBag();
			return true;
		}
		if (Key == EKeys::Escape || Key == EKeys::Gamepad_Special_Right)
		{
			SelvaPawn->GetCrafting()->CloseMenu();
			return true;
		}
		if (Key == EKeys::M)
		{
			OpenMap();
			return true;
		}
		return Super::InputKey(Params);
	}
	if (SelvaPawn && SelvaPawn->IsBookOpen() && (Key == EKeys::Escape || Key == EKeys::Gamepad_Special_Right))
	{
		SelvaPawn->CloseBook();
		return true;
	}
	// Document lu en plein écran (croquis) : Échap le referme.
	if (USelvaInventoryComponent* Reading = GetPawnInventory(); Reading && Reading->IsReading() && (Key == EKeys::Escape || Key == EKeys::Gamepad_Special_Right))
	{
		Reading->CloseRead();
		return true;
	}

	if (Key == EKeys::Escape || Key == EKeys::Gamepad_Special_Right)
	{
		if (!SelvaPawn || !SelvaPawn->IsBookOpen())
		{
			OpenSaveMenu();
			return true;
		}
	}
	else if (Key == EKeys::K)
	{
		OpenSkills();
		return true;
	}
	else if (Key == EKeys::M)
	{
		// GPS tenu en main gauche : appui court = lever / baisser, appui maintenu = carte détaillée.
		// Sans GPS, la carte de mémoire s'ouvre comme avant.
		if (Gps && Gps->HasGps())
		{
			bGpsKeyDown = true;
			bGpsHoldOpenedMap = false;
			GpsKeyDownTime = GetWorld()->GetRealTimeSeconds();
			bGpsRaisedByPress = !Gps->IsRaised();
			if (bGpsRaisedByPress)
			{
				Gps->SetRaised(true);
			}
		}
		else
		{
			OpenMap();
		}
		return true;
	}
	else if (Key == EKeys::I || Key == EKeys::Tab)
	{
		USelvaInventoryComponent* Inventory = GetPawnInventory();
		if (Inventory && Inventory->IsInspecting())
		{
			Inventory->ToggleInspect(); // I pendant l'examen : on repose l'objet
			return true;
		}
		OpenBag();
		return true;
	}
	return Super::InputKey(Params);
}

// ---------------------------------------------------------------------------------------
// Sac et carte
// ---------------------------------------------------------------------------------------

USelvaInventoryComponent* ASelvaPlayerController::GetPawnInventory() const
{
	const ASelvaCharacter* SelvaPawn = Cast<ASelvaCharacter>(GetPawn());
	return SelvaPawn ? SelvaPawn->GetInventory() : nullptr;
}

bool ASelvaPlayerController::IsAnyPanelOpen() const
{
	const ASelvaCharacter* SelvaPawn = Cast<ASelvaCharacter>(GetPawn());
	return bSaveMenuOpen || bBagOpen || bMapOpen || bSkillsOpen || (SelvaPawn && (SelvaPawn->IsCraftMenuOpen() || SelvaPawn->IsBookOpen()));
}

void ASelvaPlayerController::ShowCursorMode(bool bShow)
{
	FlushPressedKeys();
	SetShowMouseCursor(bShow);
	if (bShow)
	{
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::LockAlways);
		SetInputMode(Mode);
	}
	else
	{
		SetInputMode(FInputModeGameOnly());
	}
}

void ASelvaPlayerController::CloseAllPanels()
{
	CloseSaveMenu();
	CloseBag();
	CloseMap();
	CloseSkills();
	if (ASelvaCharacter* SelvaPawn = Cast<ASelvaCharacter>(GetPawn()))
	{
		if (SelvaPawn->IsCraftMenuOpen())
		{
			SelvaPawn->GetCrafting()->CloseMenu();
		}
		if (SelvaPawn->IsBookOpen())
		{
			SelvaPawn->CloseBook();
		}
	}
}

void ASelvaPlayerController::OpenBag()
{
	if (!IsLocalController() || bWasDead)
	{
		return;
	}
	if (ASelvaCharacter* SelvaPawn = Cast<ASelvaCharacter>(GetPawn()))
	{
		if (SelvaPawn->IsCraftMenuOpen())
		{
			SelvaPawn->GetCrafting()->CloseMenu();
		}
		if (SelvaPawn->IsBookOpen())
		{
			SelvaPawn->CloseBook();
		}
		if (SelvaPawn->GetInventory() && SelvaPawn->GetInventory()->IsInspecting())
		{
			SelvaPawn->GetInventory()->ToggleInspect();
		}
	}
	else
	{
		return;
	}
	CloseSkills();
	CloseMap();
	if (!bBagOpen)
	{
		SelvaSound::Play2D(this, TEXT("Sac.Ouvre"));
	}
	bBagOpen = true;
	ShowCursorMode(true);
}

void ASelvaPlayerController::OpenSkills()
{
	if (!IsLocalController() || bWasDead || !GetPawn())
	{
		return;
	}
	if (ASelvaCharacter* SelvaPawn = Cast<ASelvaCharacter>(GetPawn()))
	{
		if (SelvaPawn->IsCraftMenuOpen())
		{
			SelvaPawn->GetCrafting()->CloseMenu();
		}
		if (SelvaPawn->IsBookOpen())
		{
			SelvaPawn->CloseBook();
		}
	}
	CloseBag();
	CloseMap();
	if (!bSkillsOpen)
	{
		SelvaSound::Play2D(this, TEXT("UI.Ouvre"));
	}
	bSkillsOpen = true;
	ShowCursorMode(true);
}

void ASelvaPlayerController::CloseSkills()
{
	if (!bSkillsOpen)
	{
		return;
	}
	bSkillsOpen = false;
	ShowCursorMode(false);
}

void ASelvaPlayerController::SpendSkillPoint(int32 Index)
{
	const ASelvaPlayerState* PS = GetPlayerState<ASelvaPlayerState>();
	USelvaSkillsComponent* Skills = PS ? PS->GetSkills() : nullptr;
	if (!Skills || Index < 0 || Index >= USelvaSkillsComponent::NumSkills)
	{
		return;
	}
	SkillSelected = Index;
	Skills->Server_SpendPoint(static_cast<ESelvaSkill>(Index));
}

bool ASelvaPlayerController::HandleSkillsKey(const FKey& Key)
{
	ASelvaHUD* SelvaHUD = Cast<ASelvaHUD>(GetHUD());
	const int32 Count = USelvaSkillsComponent::NumSkills;
	static const FKey NumberKeys[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six };
	for (int32 i = 0; i < Count && i < UE_ARRAY_COUNT(NumberKeys); ++i)
	{
		if (Key == NumberKeys[i])
		{
			SpendSkillPoint(i);
			return true;
		}
	}
	if (Key == EKeys::Escape || Key == EKeys::K || Key == EKeys::Gamepad_FaceButton_Right || Key == EKeys::Gamepad_Special_Right)
	{
		CloseSkills();
	}
	else if (Key == EKeys::I || Key == EKeys::Tab)
	{
		OpenBag();
	}
	else if (Key == EKeys::M)
	{
		OpenMap();
	}
	else if (Key == EKeys::F1 && SelvaHUD)
	{
		SelvaHUD->ToggleHelp();
	}
	else if (Key == EKeys::MouseScrollDown || Key == EKeys::Down || Key == EKeys::S || Key == EKeys::Gamepad_DPad_Down)
	{
		SkillSelected = (SkillSelected + 1) % Count;
	}
	else if (Key == EKeys::MouseScrollUp || Key == EKeys::Up || Key == EKeys::W || Key == EKeys::Z || Key == EKeys::Gamepad_DPad_Up)
	{
		SkillSelected = (SkillSelected + Count - 1) % Count;
	}
	else if (Key == EKeys::Enter || Key == EKeys::SpaceBar || Key == EKeys::Gamepad_FaceButton_Bottom)
	{
		SpendSkillPoint(SkillSelected);
	}
	else if (Key == EKeys::LeftMouseButton && SelvaHUD)
	{
		float MouseX = 0.f, MouseY = 0.f;
		const int32 Row = GetMousePosition(MouseX, MouseY) ? SelvaHUD->HitTestSkills(FVector2D(MouseX, MouseY)) : INDEX_NONE;
		if (Row != INDEX_NONE)
		{
			SpendSkillPoint(Row);
		}
	}
	return true;
}

void ASelvaPlayerController::CloseBag()
{
	if (!bBagOpen)
	{
		return;
	}
	bBagOpen = false;
	SelvaSound::Play2D(this, TEXT("Sac.Ferme"));
	ShowCursorMode(false);
}

void ASelvaPlayerController::OpenMap()
{
	if (!IsLocalController() || bWasDead)
	{
		return;
	}
	if (ASelvaCharacter* SelvaPawn = Cast<ASelvaCharacter>(GetPawn()))
	{
		if (SelvaPawn->IsCraftMenuOpen())
		{
			SelvaPawn->GetCrafting()->CloseMenu();
		}
		if (SelvaPawn->IsBookOpen())
		{
			SelvaPawn->CloseBook();
		}
	}
	CloseSkills();
	CloseBag();
	if (!bMapOpen)
	{
		SelvaSound::Play2D(this, TEXT("UI.Carte"));
	}
	bMapOpen = true;
	bMapDragging = false;
	if (ASelvaHUD* SelvaHUD = Cast<ASelvaHUD>(GetHUD()))
	{
		SelvaHUD->ResetMapView(); // ouverte : centrée sur soi
	}
	ShowCursorMode(true);
}

void ASelvaPlayerController::CloseMap()
{
	if (!bMapOpen)
	{
		return;
	}
	bMapOpen = false;
	bMapDragging = false;
	SelvaSound::Play2D(this, TEXT("UI.Carte"), 0.6f);
	ShowCursorMode(false);
}

void ASelvaPlayerController::BagUseSelected()
{
	if (USelvaInventoryComponent* Inventory = GetPawnInventory())
	{
		Inventory->RequestUseSelected();
	}
}

void ASelvaPlayerController::BagDropSelected()
{
	if (USelvaInventoryComponent* Inventory = GetPawnInventory())
	{
		Inventory->RequestDropSelected();
	}
}

void ASelvaPlayerController::BagSelectStep(int32 Delta)
{
	USelvaInventoryComponent* Inventory = GetPawnInventory();
	const ASelvaHUD* SelvaHUD = Cast<ASelvaHUD>(GetHUD());
	if (!Inventory || !SelvaHUD)
	{
		return;
	}
	TArray<int32> Visible;
	SelvaHUD->GetVisibleBagSlots(Inventory, Visible);
	if (Visible.IsEmpty())
	{
		return;
	}
	const int32 Current = Visible.Find(Inventory->GetSelectedSlot());
	const int32 Next = Current == INDEX_NONE ? 0 : (Current + Delta + Visible.Num()) % Visible.Num();
	Inventory->SetSelectedSlot(Visible[Next]);
}

bool ASelvaPlayerController::HandleBagKey(const FKey& Key)
{
	ASelvaCharacter* SelvaPawn = Cast<ASelvaCharacter>(GetPawn());
	ASelvaHUD* SelvaHUD = Cast<ASelvaHUD>(GetHUD());
	USelvaInventoryComponent* Inventory = GetPawnInventory();
	auto ToCraft = [this, SelvaPawn]()
	{
		CloseBag();
		if (SelvaPawn && SelvaPawn->GetCrafting())
		{
			SelvaPawn->GetCrafting()->OpenMenu();
		}
	};
	if (Key == EKeys::Escape || Key == EKeys::I || Key == EKeys::Tab || Key == EKeys::Gamepad_FaceButton_Right || Key == EKeys::Gamepad_Special_Right)
	{
		CloseBag();
	}
	else if (Key == EKeys::V)
	{
		ToCraft();
	}
	else if (Key == EKeys::M)
	{
		OpenMap();
	}
	else if (Key == EKeys::F1 && SelvaHUD)
	{
		SelvaHUD->ToggleHelp();
	}
	else if (Key == EKeys::Q || Key == EKeys::Enter)
	{
		BagUseSelected();
	}
	else if (Key == EKeys::X || Key == EKeys::Delete)
	{
		BagDropSelected();
	}
	else if (Key == EKeys::MouseScrollDown || Key == EKeys::Down || Key == EKeys::Right || Key == EKeys::Gamepad_DPad_Down)
	{
		BagSelectStep(1);
	}
	else if (Key == EKeys::MouseScrollUp || Key == EKeys::Up || Key == EKeys::Left || Key == EKeys::Gamepad_DPad_Up)
	{
		BagSelectStep(-1);
	}
	else if (Key == EKeys::LeftMouseButton && SelvaHUD && Inventory)
	{
		float MouseX = 0.f, MouseY = 0.f;
		if (!GetMousePosition(MouseX, MouseY))
		{
			return true;
		}
		const FSelvaUIHit Hit = SelvaHUD->HitTestUI(FVector2D(MouseX, MouseY));
		switch (Hit.Type)
		{
		case ESelvaUIHit::TabCraft:
			ToCraft();
			break;
		case ESelvaUIHit::Filter:
			SelvaHUD->SetBagFilter(Hit.Index);
			break;
		case ESelvaUIHit::Item:
			Inventory->SetSelectedSlot(Hit.Index);
			break;
		case ESelvaUIHit::ButtonUse:
			BagUseSelected();
			break;
		case ESelvaUIHit::ButtonDrop:
			BagDropSelected();
			break;
		case ESelvaUIHit::ButtonInspect:
			CloseBag();
			Inventory->ToggleInspect();
			break;
		default:
			break;
		}
	}
	else if (Key == EKeys::RightMouseButton && SelvaHUD && Inventory)
	{
		// Clic droit sur une tuile : choisir et utiliser d'un coup.
		float MouseX = 0.f, MouseY = 0.f;
		if (GetMousePosition(MouseX, MouseY))
		{
			const FSelvaUIHit Hit = SelvaHUD->HitTestUI(FVector2D(MouseX, MouseY));
			if (Hit.Type == ESelvaUIHit::Item)
			{
				Inventory->SetSelectedSlot(Hit.Index);
				BagUseSelected();
			}
		}
	}
	return true;
}

bool ASelvaPlayerController::HandleMapKey(const FInputKeyEventArgs& Params)
{
	ASelvaHUD* SelvaHUD = Cast<ASelvaHUD>(GetHUD());
	if (!SelvaHUD)
	{
		CloseMap();
		return true;
	}
	const FKey Key = Params.Key;
	float MouseX = 0.f, MouseY = 0.f;
	const bool bMouse = GetMousePosition(MouseX, MouseY);
	const FVector2D Mouse(MouseX, MouseY);
	if (Params.Event == IE_Released && Key == EKeys::LeftMouseButton)
	{
		bMapDragging = false;
		return true;
	}
	if (Params.Event != IE_Pressed)
	{
		return true;
	}
	if (Key == EKeys::Escape || Key == EKeys::M || Key == EKeys::Gamepad_FaceButton_Right || Key == EKeys::Gamepad_Special_Right)
	{
		CloseMap();
	}
	else if (Key == EKeys::I || Key == EKeys::Tab)
	{
		OpenBag();
	}
	else if (Key == EKeys::MouseScrollUp || Key == EKeys::Add || Key == EKeys::Equals || Key == EKeys::Gamepad_RightShoulder)
	{
		SelvaHUD->MapZoomAt(Key == EKeys::MouseScrollUp && bMouse ? Mouse : SelvaHUD->MapMetersToScreen(SelvaHUD->GetMapCenter()), 1.25f);
	}
	else if (Key == EKeys::MouseScrollDown || Key == EKeys::Subtract || Key == EKeys::Hyphen || Key == EKeys::Gamepad_LeftShoulder)
	{
		SelvaHUD->MapZoomAt(Key == EKeys::MouseScrollDown && bMouse ? Mouse : SelvaHUD->MapMetersToScreen(SelvaHUD->GetMapCenter()), 1.f / 1.25f);
	}
	else if (Key == EKeys::SpaceBar || Key == EKeys::Gamepad_FaceButton_Top)
	{
		SelvaHUD->MapRecenter();
	}
	else if (Key == EKeys::One || Key == EKeys::Two || Key == EKeys::Three || Key == EKeys::Four || Key == EKeys::Five)
	{
		const int32 Index = Key == EKeys::One ? 0 : Key == EKeys::Two ? 1 : Key == EKeys::Three ? 2 : Key == EKeys::Four ? 3 : 4;
		SelvaHUD->SetMarkerIcon(static_cast<ESelvaMarkerIcon>(Index));
	}
	else if (Key == EKeys::F1)
	{
		SelvaHUD->ToggleHelp();
	}
	else if (Key == EKeys::LeftMouseButton && bMouse)
	{
		const FSelvaUIHit Hit = SelvaHUD->HitTestUI(Mouse);
		switch (Hit.Type)
		{
		case ESelvaUIHit::MarkerIcon:
			SelvaHUD->SetMarkerIcon(static_cast<ESelvaMarkerIcon>(Hit.Index));
			break;
		case ESelvaUIHit::MapRecenter:
			SelvaHUD->MapRecenter();
			break;
		case ESelvaUIHit::MapZoomIn:
			SelvaHUD->MapZoomAt(SelvaHUD->MapMetersToScreen(SelvaHUD->GetMapCenter()), 1.5f);
			break;
		case ESelvaUIHit::MapZoomOut:
			SelvaHUD->MapZoomAt(SelvaHUD->MapMetersToScreen(SelvaHUD->GetMapCenter()), 1.f / 1.5f);
			break;
		case ESelvaUIHit::MapView:
			bMapDragging = true;
			MapDragLast = Mouse;
			break;
		default:
			break;
		}
	}
	else if (Key == EKeys::RightMouseButton && bMouse)
	{
		// Clic droit : retire le marqueur sous la souris, sinon en pose un.
		FVector2D Meters;
		if (SelvaHUD->HitTestUI(Mouse).Type == ESelvaUIHit::MapView && SelvaHUD->MapScreenToMeters(Mouse, Meters))
		{
			if (const int32 Existing = SelvaHUD->FindMarkerNear(Mouse))
			{
				Server_RemoveMapMarker(Existing);
			}
			else
			{
				Server_AddMapMarker(Meters, SelvaHUD->GetMarkerIcon());
			}
		}
	}
	return true;
}

void ASelvaPlayerController::Server_AddMapMarker_Implementation(FVector2D MapPos, ESelvaMarkerIcon Icon)
{
	ASelvaGameState* GS = ASelvaGameState::Get(this);
	if (!GS || MapPos.ContainsNaN() || static_cast<uint8>(Icon) >= static_cast<uint8>(ESelvaMarkerIcon::Count))
	{
		return;
	}
	// Pas de marqueur à des kilomètres de l'île (valeurs absurdes d'un client).
	const FBox2D Bounds = FSelvaMapData::Get().Bounds;
	if (Bounds.bIsValid && !Bounds.ExpandBy(2000.f).IsInside(MapPos))
	{
		return;
	}
	const ASelvaPlayerState* PS = GetPlayerState<ASelvaPlayerState>();
	GS->AddMapMarker(MapPos, Icon, static_cast<int8>(PS ? PS->CharacterIndex : -1));
}

void ASelvaPlayerController::Server_RemoveMapMarker_Implementation(int32 MarkerId)
{
	if (ASelvaGameState* GS = ASelvaGameState::Get(this))
	{
		GS->RemoveMapMarker(MarkerId);
	}
}

void ASelvaPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	if (!IsLocalController())
	{
		return;
	}
	const ASelvaCharacter* SelvaPawn = Cast<ASelvaCharacter>(GetPawn());
	const ASelvaPlayerState* PS = GetPlayerState<ASelvaPlayerState>();
	const bool bDead = (SelvaPawn && SelvaPawn->GetSurvival() && SelvaPawn->GetSurvival()->IsDead()) || (PS && PS->RespawnServerTime > 0.f);
	// Premier lancement : la question des voix volées, à l'écran (pas en test sans surveillance).
	if (!bSaveMenuOpen && !bDead && SelvaPawn && !FApp::IsUnattended())
	{
		const USelvaVoiceActivityComponent* Voice = SelvaPawn->FindComponentByClass<USelvaVoiceActivityComponent>();
		if (Voice && Voice->NeedsConsentPrompt())
		{
			OpenConsentPrompt();
		}
	}
	if (bDead && !bWasDead)
	{
		CloseAllPanels();
	}
	// Sac de la dernière mort : sa vraie place (à côté du point de passage en grotte), effacé une fois vidé.
	if (ASelvaHUD* SelvaHUD = Cast<ASelvaHUD>(GetHUD()))
	{
		if (PS && PS->bHasDeathBag)
		{
			SelvaHUD->SetDeathBag(PS->DeathBagLocation);
		}
		else
		{
			SelvaHUD->ClearDeathBag();
		}
	}
	bWasDead = bDead;

	// M maintenue : la carte détaillée s'ouvre (pour poser des marqueurs), le GPS reste en main.
	if (bGpsKeyDown)
	{
		if (!IsInputKeyDown(EKeys::M))
		{
			bGpsKeyDown = false; // relâchée pendant un panneau : on oublie l'appui
		}
		else if (!bGpsHoldOpenedMap && !bMapOpen && GetWorld()->GetRealTimeSeconds() - GpsKeyDownTime >= GpsHoldTime)
		{
			bGpsHoldOpenedMap = true;
			OpenMap();
		}
	}

	// Carte : clic maintenu, la carte suit la souris.
	if (bMapOpen && bMapDragging)
	{
		float MouseX = 0.f, MouseY = 0.f;
		ASelvaHUD* SelvaHUD = Cast<ASelvaHUD>(GetHUD());
		if (SelvaHUD && GetMousePosition(MouseX, MouseY))
		{
			const FVector2D Mouse(MouseX, MouseY);
			SelvaHUD->MapPanPixels(Mouse - MapDragLast);
			MapDragLast = Mouse;
		}
		if (!IsInputKeyDown(EKeys::LeftMouseButton))
		{
			bMapDragging = false;
		}
	}
}
