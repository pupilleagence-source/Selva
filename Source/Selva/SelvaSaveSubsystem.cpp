// Selva - sauvegarde et chargement de partie.

#include "SelvaSaveSubsystem.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Selva.h"
#include "SelvaBuildCatalog.h"
#include "SelvaBuildSite.h"
#include "SelvaCampfireComponent.h"
#include "SelvaCaveActors.h"
#include "SelvaCharacter.h"
#include "SelvaCombatComponent.h"
#include "SelvaCompanionSubsystem.h"
#include "SelvaEquipmentComponent.h"
#include "SelvaFoliageCut.h"
#include "SelvaGameState.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaLog.h"
#include "SelvaRock.h"
#include "Engine/StaticMesh.h"
#include "SelvaPlayerState.h"
#include "SelvaSled.h"
#include "SelvaStructureRecipe.h"
#include "SelvaSkillsComponent.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaTree.h"
#include "SelvaZipline.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "TimerManager.h"
#include "SelvaForestMemory.h"

namespace SelvaSaveLocal
{
	const TCHAR* FilePrefix = TEXT("Selva_");
	const TCHAR* AutoSuffix = TEXT("_auto");

	FString FileName(const FString& Slot) { return FString(FilePrefix) + Slot; }

	FString BaseSlot(const FString& Slot)
	{
		return Slot.EndsWith(AutoSuffix) ? Slot.LeftChop(FCString::Strlen(AutoSuffix)) : Slot;
	}

	FSelvaSavedStack ToSaved(const FSelvaItemStack& Stack, float Now)
	{
		FSelvaSavedStack Saved;
		Saved.ItemId = Stack.ItemId;
		Saved.Count = Stack.Count;
		Saved.SpoilIn = Stack.SpoilAt > 0.f ? FMath::Max(0.01f, Stack.SpoilAt - Now) : 0.f;
		return Saved;
	}

	FSelvaItemStack FromSaved(const FSelvaSavedStack& Saved, float Now)
	{
		FSelvaItemStack Stack;
		Stack.ItemId = Saved.ItemId;
		Stack.Count = Saved.Count;
		Stack.SpoilAt = Saved.SpoilIn > 0.f ? Now + Saved.SpoilIn : 0.f;
		return Stack;
	}

	template <typename T>
	void CollectActors(UWorld* World, TArray<T*>& Out, bool bExactClass)
	{
		for (TActorIterator<T> It(World); It; ++It)
		{
			if (IsValid(*It) && !It->IsActorBeingDestroyed() && (!bExactClass || It->GetClass() == T::StaticClass()))
			{
				Out.Add(*It);
			}
		}
	}

	/** Roche portée -> sauvegarde (seules l'allure et l'échelle comptent). */
	FSelvaSavedRock ToSavedRock(const FSelvaHeldRock& Rock)
	{
		FSelvaSavedRock Saved;
		Saved.Mesh = FSoftObjectPath(Rock.Mesh.Get());
		Saved.Transform = FTransform(FQuat::Identity, FVector::ZeroVector, Rock.Scale);
		return Saved;
	}

	FSelvaHeldRock FromSavedRock(const FSelvaSavedRock& Saved)
	{
		FSelvaHeldRock Rock;
		Rock.Mesh = Saved.Mesh.IsNull() ? nullptr : Cast<UStaticMesh>(Saved.Mesh.TryLoad());
		Rock.Scale = Saved.Transform.GetScale3D();
		return Rock;
	}

	/** Les mêmes objets en même nombre (ordre indifférent), échéances de pourriture à 5 s près. */
	bool SameStacks(const TArray<FSelvaSavedStack>& A, const TArray<FSelvaSavedStack>& B, FString& OutWhy)
	{
		TMap<FName, int32> CountA, CountB;
		TMap<FName, float> SpoilA, SpoilB;
		for (const FSelvaSavedStack& S : A) { CountA.FindOrAdd(S.ItemId) += S.Count; SpoilA.FindOrAdd(S.ItemId) = S.SpoilIn; }
		for (const FSelvaSavedStack& S : B) { CountB.FindOrAdd(S.ItemId) += S.Count; SpoilB.FindOrAdd(S.ItemId) = S.SpoilIn; }
		for (const TPair<FName, int32>& Pair : CountA)
		{
			const int32* Other = CountB.Find(Pair.Key);
			if (!Other || *Other != Pair.Value)
			{
				OutWhy = FString::Printf(TEXT("%s x%d attendu, x%d trouvé"), *Pair.Key.ToString(), Pair.Value, Other ? *Other : 0);
				return false;
			}
			if (FMath::Abs(SpoilA[Pair.Key] - SpoilB[Pair.Key]) > 5.f)
			{
				OutWhy = FString::Printf(TEXT("%s pourrit dans %.0f s au lieu de %.0f s"), *Pair.Key.ToString(), SpoilB[Pair.Key], SpoilA[Pair.Key]);
				return false;
			}
		}
		if (CountB.Num() != CountA.Num())
		{
			OutWhy = FString::Printf(TEXT("%d sortes d'objets au lieu de %d"), CountB.Num(), CountA.Num());
			return false;
		}
		return true;
	}

	FString StacksText(const TArray<FSelvaSavedStack>& Stacks)
	{
		FString Text;
		for (const FSelvaSavedStack& S : Stacks)
		{
			Text += FString::Printf(TEXT("%s%s x%d"), Text.IsEmpty() ? TEXT("") : TEXT(", "), *S.ItemId.ToString(), S.Count);
		}
		return Text.IsEmpty() ? TEXT("rien") : Text;
	}
}

using namespace SelvaSaveLocal;

// Ce qui survit au voyage du serveur entre deux cartes (le sous-système, lui, est recréé avec le monde).
namespace SelvaTravel
{
	/** Cartes quittées par un passage, telles qu'on les a laissées (USelvaSaveGame en octets). */
	TMap<FString, TArray<uint8>> MapStates;
	/** Joueurs, horloge, emplacement : emportés par le voyage en cours. */
	TArray<uint8> Carry;
	bool bCarry = false;

	/** Test « savetest portal » / « savetest g1haut » : 1 = aller en cours, 2 = retour en cours. */
	struct FTest
	{
		int32 Stage = 0;
		int32 Fails = 0;
		int32 Structures = 0;
		double Hours = 0.0;
		/** Carte de départ : le retour doit y mener. */
		FString StartMap;
		/** Passage du retour (g1haut : G1_Haut) ; vide = celui qui mène à la carte de départ. */
		FName Back;
	} Test;

	TArray<uint8> ToBytes(USelvaSaveGame* Save)
	{
		TArray<uint8> Bytes;
		if (Save)
		{
			UGameplayStatics::SaveGameToMemory(Save, Bytes);
		}
		return Bytes;
	}

	USelvaSaveGame* FromBytes(const TArray<uint8>& Bytes)
	{
		return Bytes.IsEmpty() ? nullptr : Cast<USelvaSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
	}

	const FSelvaSavedPlayer* FindRecord(const TArray<FSelvaSavedPlayer>& Records, const FSelvaSavedPlayer& Who)
	{
		if (Who.bHost)
		{
			return Records.FindByPredicate([](const FSelvaSavedPlayer& R) { return R.bHost; });
		}
		const FSelvaSavedPlayer* Found = Who.PlayerKey.IsEmpty() ? nullptr
			: Records.FindByPredicate([&](const FSelvaSavedPlayer& R) { return !R.bHost && R.PlayerKey == Who.PlayerKey; });
		return Found ? Found : Records.FindByPredicate([&](const FSelvaSavedPlayer& R) { return !R.bHost && R.PlayerName == Who.PlayerName; });
	}

	void TestCheck(bool bOk, const FString& What)
	{
		UE_LOG(LogSelva, Log, TEXT("[SaveTest] %s -> %s"), *What, bOk ? TEXT("OK") : TEXT("ECHEC"));
		Test.Fails += bOk ? 0 : 1;
	}

	/** Test : l'hôte est arrivé devant le portail du passage emprunté (option SelvaPortal), sur cette carte. */
	void TestCheckArrival(UWorld* World)
	{
		const AGameModeBase* GM = World ? World->GetAuthGameMode() : nullptr;
		const FString Name = GM ? UGameplayStatics::ParseOption(GM->OptionsString, TEXT("SelvaPortal")) : FString();
		const ASelvaCavePortal* Portal = Name.IsEmpty() ? nullptr : ASelvaCavePortal::Find(World, FName(*Name));
		const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		const float Dist = (Portal && Pawn) ? FVector::Dist2D(Pawn->GetActorLocation(), Portal->GetArrivalTransform(0).GetLocation()) : -1.f;
		TestCheck(Portal && Pawn && Dist < 300.f, FString::Printf(TEXT("arrivée sur %s devant le passage %s (%.0f cm)"),
			*UWorld::RemovePIEPrefix(World ? World->GetOutermost()->GetName() : FString()), *Name, Dist));
	}
}

// ---------------------------------------------------------------------------------------
// Cycle de vie
// ---------------------------------------------------------------------------------------

USelvaSaveSubsystem* USelvaSaveSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	return World ? World->GetSubsystem<USelvaSaveSubsystem>() : nullptr;
}

bool USelvaSaveSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void USelvaSaveSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AutosaveTimer);
	}
	Super::Deinitialize();
}

bool USelvaSaveSubsystem::IsServer() const
{
	const UWorld* World = GetWorld();
	return World && World->GetNetMode() != NM_Client;
}

// ---------------------------------------------------------------------------------------
// Emplacements
// ---------------------------------------------------------------------------------------

FString USelvaSaveSubsystem::SanitizeSlotName(const FString& SlotName)
{
	FString Clean;
	for (const TCHAR Char : SlotName)
	{
		if ((FChar::IsAlnum(Char) && Char < 128) || Char == TEXT('_') || Char == TEXT('-'))
		{
			Clean.AppendChar(Char);
		}
	}
	return Clean.Left(32);
}

bool USelvaSaveSubsystem::DoesSaveExist(const FString& SlotName)
{
	const FString Clean = SanitizeSlotName(SlotName);
	return !Clean.IsEmpty() && UGameplayStatics::DoesSaveGameExist(FileName(Clean), 0);
}

bool USelvaSaveSubsystem::DeleteSave(const FString& SlotName)
{
	const FString Clean = SanitizeSlotName(SlotName);
	return !Clean.IsEmpty() && UGameplayStatics::DeleteGameInSlot(FileName(Clean), 0);
}

USelvaSaveGame* USelvaSaveSubsystem::LoadSaveFile(const FString& SlotName)
{
	const FString Clean = SanitizeSlotName(SlotName);
	if (Clean.IsEmpty() || !UGameplayStatics::DoesSaveGameExist(FileName(Clean), 0))
	{
		return nullptr;
	}
	USelvaSaveGame* Save = Cast<USelvaSaveGame>(UGameplayStatics::LoadGameFromSlot(FileName(Clean), 0));
	if (!Save)
	{
		UE_LOG(LogSelva, Warning, TEXT("[Sauvegarde] %s : fichier illisible"), *Clean);
		return nullptr;
	}
	if (Save->SaveVersion > USelvaSaveGame::CurrentVersion)
	{
		UE_LOG(LogSelva, Warning, TEXT("[Sauvegarde] %s : version %d plus récente que le jeu (%d), chargée au mieux"),
			*Clean, Save->SaveVersion, USelvaSaveGame::CurrentVersion);
	}
	Save->SlotName = Clean; // le nom du fichier fait foi (fichier copié ou renommé à la main)
	return Save;
}

void USelvaSaveSubsystem::GetSaveSlots(TArray<FSelvaSaveSlotInfo>& OutSlots)
{
	OutSlots.Reset();
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("SaveGames");
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Dir / (FString(FilePrefix) + TEXT("*.sav"))), true, false);
	for (const FString& File : Files)
	{
		const FString Slot = FPaths::GetBaseFilename(File).RightChop(FCString::Strlen(FilePrefix));
		if (const USelvaSaveGame* Save = LoadSaveFile(Slot))
		{
			OutSlots.Add(Save->MakeInfo());
		}
	}
	OutSlots.Sort([](const FSelvaSaveSlotInfo& A, const FSelvaSaveSlotInfo& B) { return A.SavedAt > B.SavedAt; });
}

FString USelvaSaveSubsystem::MakeNewSlotName() const
{
	for (int32 Index = 1; Index < 1000; ++Index)
	{
		const FString Name = FString::Printf(TEXT("Partie%d"), Index);
		if (!DoesSaveExist(Name) && !DoesSaveExist(Name + AutoSuffix))
		{
			return Name;
		}
	}
	return FString::Printf(TEXT("Partie_%s"), *FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")));
}

FString USelvaSaveSubsystem::GetAutosaveSlot() const
{
	return CurrentSlot + AutoSuffix;
}

// ---------------------------------------------------------------------------------------
// Sauvegarder
// ---------------------------------------------------------------------------------------

bool USelvaSaveSubsystem::SaveGame(const FString& SlotName, const FString& Reason)
{
	if (!IsServer())
	{
		return false;
	}
	FString Slot = SanitizeSlotName(SlotName);
	if (Slot.IsEmpty())
	{
		if (CurrentSlot.IsEmpty())
		{
			CurrentSlot = MakeNewSlotName();
		}
		Slot = CurrentSlot;
	}
	else if (!Slot.EndsWith(AutoSuffix))
	{
		CurrentSlot = Slot; // « enregistrer sous » : la partie continue dans cet emplacement
	}
	const bool bOk = WriteSave(Capture(), Slot, Reason);
	NotifyPlayers(bOk ? FString::Printf(TEXT("Partie sauvegardée (%s)"), *Slot) : TEXT("Échec de la sauvegarde"));
	return bOk;
}

bool USelvaSaveSubsystem::Autosave(const FString& Reason)
{
	if (!IsServer() || !bWorldApplied)
	{
		return false;
	}
	const UWorld* World = GetWorld();
	if (!World || World->GetNumPlayerControllers() == 0)
	{
		return false; // personne en jeu : rien de neuf à garder
	}
	if (CurrentSlot.IsEmpty())
	{
		CurrentSlot = MakeNewSlotName();
	}
	const bool bOk = WriteSave(Capture(), GetAutosaveSlot(), Reason);
	if (bOk && Reason != TEXT("quitter"))
	{
		NotifyPlayers(TEXT("Sauvegarde automatique"));
	}
	return bOk;
}

bool USelvaSaveSubsystem::WriteSave(USelvaSaveGame* Save, const FString& SlotName, const FString& Reason)
{
	if (!Save || SlotName.IsEmpty())
	{
		return false;
	}
	Save->SlotName = SlotName;
	Save->Reason = Reason;
	Save->SavedAt = FDateTime::Now();
	const double Start = FPlatformTime::Seconds();
	const bool bOk = UGameplayStatics::SaveGameToSlot(Save, FileName(SlotName), 0);
	UE_LOG(LogSelva, Log, TEXT("[Sauvegarde] %s %s (%s) en %.1f ms : %d construction(s), %d arbre(s) abattu(s), %d bûche(s), %d objet(s), %d sac(s), %d joueur(s)"),
		*SlotName, bOk ? TEXT("écrite") : TEXT("ÉCHEC"), *Reason, (FPlatformTime::Seconds() - Start) * 1000.0,
		Save->Structures.Num(), Save->FelledTrees.Num(), Save->Logs.Num(), Save->Pickups.Num(), Save->Bags.Num(), Save->Players.Num());
	return bOk;
}

void USelvaSaveSubsystem::NotifyPlayers(const FString& Text) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (ASelvaCharacter* Character = It->Get() ? Cast<ASelvaCharacter>(It->Get()->GetPawn()) : nullptr)
		{
			Character->Client_ShowNotice(Text);
		}
	}
}

// ---------------------------------------------------------------------------------------
// Charger
// ---------------------------------------------------------------------------------------

bool USelvaSaveSubsystem::LoadGame(const FString& SlotName, bool bVerify)
{
	UWorld* World = GetWorld();
	if (!IsServer() || !World)
	{
		return false;
	}
	FString Slot = SanitizeSlotName(SlotName);
	if (Slot.IsEmpty())
	{
		TArray<FSelvaSaveSlotInfo> Slots;
		GetSaveSlots(Slots);
		Slot = Slots.Num() > 0 ? Slots[0].SlotName : FString();
	}
	const USelvaSaveGame* Save = LoadSaveFile(Slot);
	if (!Save || Save->MapPath.IsEmpty())
	{
		UE_LOG(LogSelva, Warning, TEXT("[Sauvegarde] chargement impossible : emplacement « %s » introuvable"), *SlotName);
		NotifyPlayers(TEXT("Sauvegarde introuvable"));
		return false;
	}
	// La carte est rechargée : les arbres abattus depuis reviennent, puis la sauvegarde s'applique
	// sur une carte neuve. Les invités suivent l'hôte (voyage du serveur) et retrouvent leurs affaires.
	FString URL = Save->MapPath + TEXT("?SelvaLoad=") + Slot;
	if (bVerify)
	{
		URL += TEXT("?SelvaVerify=1");
	}
	if (World->GetNetMode() == NM_ListenServer)
	{
		URL += TEXT("?listen");
	}
	UE_LOG(LogSelva, Log, TEXT("[Sauvegarde] chargement de %s : %s"), *Slot, *URL);
	NotifyPlayers(FString::Printf(TEXT("Chargement de %s..."), *Slot));
	World->GetTimerManager().ClearTimer(AutosaveTimer);
	return World->ServerTravel(URL, /*bAbsolute*/ true);
}

bool USelvaSaveSubsystem::StartNewGame()
{
	UWorld* World = GetWorld();
	if (!IsServer() || !World)
	{
		return false;
	}
	// Même carte, sans sauvegarde : le monde repart de zéro, une nouvelle partie prendra un nouvel emplacement.
	FString URL = UWorld::RemovePIEPrefix(World->GetOutermost()->GetName());
	if (World->GetNetMode() == NM_ListenServer)
	{
		URL += TEXT("?listen");
	}
	UE_LOG(LogSelva, Log, TEXT("[Sauvegarde] nouvelle partie : %s"), *URL);
	SelvaTravel::MapStates.Reset();
	World->GetTimerManager().ClearTimer(AutosaveTimer);
	return World->ServerTravel(URL, /*bAbsolute*/ true);
}

void USelvaSaveSubsystem::InitFromOptions(const FString& Options)
{
	if (!IsServer())
	{
		return;
	}
	// Arrivée par un passage de grotte : on reprend ce que le voyage emporte (un voyage interrompu est oublié).
	if (UGameplayStatics::HasOption(Options, TEXT("SelvaPortal")) && SelvaTravel::bCarry)
	{
		CarriedSave = SelvaTravel::FromBytes(SelvaTravel::Carry);
	}
	SelvaTravel::bCarry = false;
	SelvaTravel::Carry.Reset();
	if (CarriedSave)
	{
		CurrentSlot = BaseSlot(CarriedSave->SlotName);
		PlayTimeAtLoad = CarriedSave->PlayTimeSeconds;
		bVerifyAfterLoad = SelvaTravel::Test.Stage > 0;
		return;
	}

	FString Slot = UGameplayStatics::ParseOption(Options, TEXT("SelvaLoad"));
	bVerifyAfterLoad = UGameplayStatics::HasOption(Options, TEXT("SelvaVerify"));
	static bool bCommandLineUsed = false;
	if (Slot.IsEmpty() && !bCommandLineUsed)
	{
		// -SelvaLoad=<emplacement> (ou latest) au lancement : une seule fois par processus.
		bCommandLineUsed = true;
		FParse::Value(FCommandLine::Get(), TEXT("SelvaLoad="), Slot);
		bVerifyAfterLoad |= FParse::Param(FCommandLine::Get(), TEXT("SelvaVerify"));
	}
	if (Slot.IsEmpty())
	{
		return;
	}
	if (Slot == TEXT("latest"))
	{
		TArray<FSelvaSaveSlotInfo> Slots;
		GetSaveSlots(Slots);
		Slot = Slots.Num() > 0 ? Slots[0].SlotName : FString();
	}
	LoadedSave = LoadSaveFile(Slot);
	if (!LoadedSave)
	{
		UE_LOG(LogSelva, Warning, TEXT("[Sauvegarde] « %s » introuvable : nouvelle partie"), *Slot);
		return;
	}
	PendingLoadSlot = LoadedSave->SlotName;
	CurrentSlot = BaseSlot(PendingLoadSlot);
	PlayTimeAtLoad = LoadedSave->PlayTimeSeconds;
}

double USelvaSaveSubsystem::GetPlayTimeSeconds() const
{
	// Avant le début de la partie (chargement), seul le temps des sauvegardes précédentes compte.
	return SessionStartRealTime > 0.0 ? PlayTimeAtLoad + (FPlatformTime::Seconds() - SessionStartRealTime) : PlayTimeAtLoad;
}

void USelvaSaveSubsystem::OnGameStarted()
{
	SessionStartRealTime = FPlatformTime::Seconds();
	UWorld* World = GetWorld();
	if (!IsServer() || !World)
	{
		return;
	}
	if (CarriedSave)
	{
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateUObject(this, &USelvaSaveSubsystem::ApplyPortalArrival));
	}
	else if (LoadedSave)
	{
		const FString CurrentMap = UWorld::RemovePIEPrefix(World->GetOutermost()->GetName());
		if (!LoadedSave->MapPath.IsEmpty() && LoadedSave->MapPath != CurrentMap)
		{
			// Lancé avec -SelvaLoad sur une autre carte : on part vers celle de la sauvegarde.
			const FString Slot = PendingLoadSlot;
			const bool bVerify = bVerifyAfterLoad;
			LoadedSave = nullptr;
			World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, Slot, bVerify]() { LoadGame(Slot, bVerify); }));
			return;
		}
		// À l'image suivante : tous les acteurs ont commencé à jouer (horloge, composants des pions).
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateUObject(this, &USelvaSaveSubsystem::ApplyPendingLoad));
	}
	else
	{
		// Nouvelle partie : les cartes visitées par une partie précédente (même processus, éditeur) sont oubliées.
		SelvaTravel::MapStates.Reset();
		bWorldApplied = true;
	}
	StartAutosaveTimer();
}

void USelvaSaveSubsystem::PrepareTravel()
{
	UWorld* World = GetWorld();
	if (!IsServer() || !World)
	{
		return;
	}
	USelvaSaveGame* State = Capture();
	State->OtherMaps.Reset(); // les autres cartes restent dans SelvaTravel::MapStates
	SelvaTravel::MapStates.Add(State->MapPath, SelvaTravel::ToBytes(State));
	SelvaTravel::Carry = SelvaTravel::ToBytes(State);
	SelvaTravel::bCarry = !SelvaTravel::Carry.IsEmpty();
	World->GetTimerManager().ClearTimer(AutosaveTimer);
	UE_LOG(LogSelva, Log, TEXT("[Sauvegarde] passage : %s gardée en mémoire (%d construction(s)), %d joueur(s) emporté(s), jour %d"),
		*State->MapPath, State->Structures.Num(), State->Players.Num(), State->Day);
}

void USelvaSaveSubsystem::CancelTravel()
{
	SelvaTravel::bCarry = false;
	SelvaTravel::Carry.Reset();
	StartAutosaveTimer();
}

void USelvaSaveSubsystem::ApplyPortalArrival()
{
	UWorld* World = GetWorld();
	if (!CarriedSave || !World)
	{
		bWorldApplied = true;
		return;
	}
	// La carte telle qu'on l'a laissée (constructions, arbres, objets, grottes), puis l'horloge qui a continué.
	const FString CurrentMap = UWorld::RemovePIEPrefix(World->GetOutermost()->GetName());
	const TArray<uint8>* Bytes = SelvaTravel::MapStates.Find(CurrentMap);
	const USelvaSaveGame* MapState = Bytes ? SelvaTravel::FromBytes(*Bytes) : nullptr;
	if (MapState)
	{
		ApplyWorld(MapState);
	}
	ASelvaGameState* GS = World->GetGameState<ASelvaGameState>();
	if (GS)
	{
		GS->RestoreClock(CarriedSave->TotalGameHours, CarriedSave->CycleSeconds, CarriedSave->bClockPaused);
		GS->RestoreMap(CarriedSave->DiscoveredPlaces, CarriedSave->MapMarkers); // la carte GPS suit le groupe
	}

	// Chaque joueur garde inventaire, survie et bûches ; couchage et point de passage : ceux de cette carte.
	PendingPlayers.Reset();
	for (FSelvaSavedPlayer Record : CarriedSave->Players)
	{
		const FSelvaSavedPlayer* Here = MapState ? SelvaTravel::FindRecord(MapState->Players, Record) : nullptr;
		Record.bHasRestPoint = Here && Here->bHasRestPoint;
		Record.RestPoint = Here ? Here->RestPoint : FVector::ZeroVector;
		Record.bHasCaveCheckpoint = Here && Here->bHasCaveCheckpoint;
		Record.CaveCheckpoint = Here ? Here->CaveCheckpoint : FTransform::Identity;
		PendingPlayers.Add(Record);
	}
	bKeepPlayerPositions = true;
	bWorldApplied = true;
	UE_LOG(LogSelva, Log, TEXT("[Sauvegarde] passage : arrivée sur %s (%s), %d fiche(s) de joueur en attente"),
		*CurrentMap, MapState ? TEXT("carte retrouvée telle qu'on l'a laissée") : TEXT("première visite"), PendingPlayers.Num());

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (It->Get() && It->Get()->GetPawn())
		{
			OnPlayerSpawned(It->Get());
		}
	}
	// Les compagnons suivent le groupe par le passage (posés près de l'hôte, avec leurs affaires).
	if (USelvaCompanionSubsystem* Companions = USelvaCompanionSubsystem::Get(World))
	{
		Companions->RestoreFromSave(CarriedSave->Companions);
	}

	// Test « savetest portal » : aller, puis retour par le passage de cette carte, puis vérification de la carte de départ.
	if (SelvaTravel::Test.Stage > 0 && GS)
	{
		SelvaTravel::TestCheck(GS->GetTotalGameHours() >= SelvaTravel::Test.Hours - 0.01,
			FString::Printf(TEXT("passage : horloge continue (%.2f h, au départ %.2f h)"), GS->GetTotalGameHours(), SelvaTravel::Test.Hours));
		if (SelvaTravel::Test.Stage == 1)
		{
			SelvaTravel::Test.Stage = 2;
			World->GetTimerManager().SetTimer(AutosaveTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				SelvaTravel::TestCheckArrival(GetWorld());
				// Retour : le passage demandé (g1haut), sinon celui qui mène à la carte de départ.
				ASelvaCavePortal* Back = nullptr;
				for (TActorIterator<ASelvaCavePortal> It(GetWorld()); It && !Back; ++It)
				{
					const bool bWanted = SelvaTravel::Test.Back.IsNone() ? It->TargetMap == SelvaTravel::Test.StartMap : It->PortalName == SelvaTravel::Test.Back;
					Back = bWanted ? *It : nullptr;
				}
				SelvaTravel::TestCheck(Back != nullptr, FString::Printf(TEXT("passage de retour %s vers %s trouvé"),
					*SelvaTravel::Test.Back.ToString(), *SelvaTravel::Test.StartMap));
				SelvaTravel::TestCheck(Back && Back->TargetMap == SelvaTravel::Test.StartMap, FString::Printf(TEXT("le retour mène à %s (%s)"),
					*SelvaTravel::Test.StartMap, Back ? *Back->TargetMap : TEXT("aucun")));
				if (Back)
				{
					Back->Travel();
				}
				else
				{
					UE_LOG(LogSelva, Log, TEXT("[SaveTest] passage aller-retour terminé : %d échec(s)"), SelvaTravel::Test.Fails);
					SelvaTravel::Test = SelvaTravel::FTest();
				}
			}), 3.f, false);
			return; // pas de sauvegarde auto pendant le test
		}
		SelvaTravel::TestCheckArrival(World);
		const int32 Structures = Capture()->Structures.Num();
		SelvaTravel::TestCheck(MapState && Structures == SelvaTravel::Test.Structures,
			FString::Printf(TEXT("retour : carte de départ retrouvée (%d construction(s), attendu %d)"), Structures, SelvaTravel::Test.Structures));
		UE_LOG(LogSelva, Log, TEXT("[SaveTest] passage aller-retour terminé : %d échec(s)"), SelvaTravel::Test.Fails);
		SelvaTravel::Test = SelvaTravel::FTest();
		bVerifyAfterLoad = false;
	}
}

void USelvaSaveSubsystem::StartAutosaveTimer()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AutosaveTimer);
		if (AutosaveInterval > 0.f && IsServer())
		{
			World->GetTimerManager().SetTimer(AutosaveTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { Autosave(TEXT("auto")); }),
				FMath::Max(10.f, AutosaveInterval), true);
		}
	}
}

void USelvaSaveSubsystem::ApplyPendingLoad()
{
	UWorld* World = GetWorld();
	if (!LoadedSave || !World)
	{
		bWorldApplied = true;
		return;
	}
	const double Start = FPlatformTime::Seconds();
	ApplyWorld(LoadedSave);
	PendingPlayers = LoadedSave->Players;
	SelvaTravel::MapStates.Reset();
	for (const FSelvaSavedMapState& Other : LoadedSave->OtherMaps)
	{
		if (Other.MapPath != LoadedSave->MapPath)
		{
			SelvaTravel::MapStates.Add(Other.MapPath, Other.Data);
		}
	}
	bWorldApplied = true;
	UE_LOG(LogSelva, Log, TEXT("[Sauvegarde] %s chargée en %.1f ms (%s, jour %d) ; %d fiche(s) de joueur en attente"),
		*PendingLoadSlot, (FPlatformTime::Seconds() - Start) * 1000.0, *LoadedSave->SavedAt.ToString(TEXT("%d/%m %H:%M")), LoadedSave->Day, PendingPlayers.Num());

	if (bVerifyAfterLoad)
	{
		const TArray<FString> Diffs = CompareWorld(LoadedSave, Capture());
		for (const FString& Diff : Diffs)
		{
			UE_LOG(LogSelva, Log, TEXT("[SaveTest] écart après chargement : %s"), *Diff);
		}
		UE_LOG(LogSelva, Log, TEXT("[SaveTest] monde rechargé depuis le fichier -> %s"), Diffs.IsEmpty() ? TEXT("OK") : TEXT("ECHEC"));
	}

	// Joueurs déjà là (l'hôte) ; les autres à leur arrivée (OnPlayerSpawned).
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (It->Get() && It->Get()->GetPawn())
		{
			OnPlayerSpawned(It->Get());
		}
	}
	// Puis les compagnons (après l'hôte : s'il tient un de leurs survivants, il reçoit ses affaires).
	if (USelvaCompanionSubsystem* Companions = USelvaCompanionSubsystem::Get(World))
	{
		Companions->RestoreFromSave(LoadedSave->Companions);
	}
	NotifyPlayers(FString::Printf(TEXT("Partie chargée (%s)"), *PendingLoadSlot));
}

// ---------------------------------------------------------------------------------------
// Joueurs
// ---------------------------------------------------------------------------------------

FString USelvaSaveSubsystem::GetPlayerKey(const AController* Controller)
{
	const APlayerState* PS = Controller ? Controller->GetPlayerState<APlayerState>() : nullptr;
	return PS && PS->GetUniqueId().IsValid() ? PS->GetUniqueId().ToString() : FString();
}

bool USelvaSaveSubsystem::IsHostController(const AController* Controller)
{
	// Hôte : le joueur local du serveur (listen server ou partie solo).
	return Controller && Controller->IsLocalController() && Controller->GetNetMode() != NM_Client;
}

bool USelvaSaveSubsystem::HasPendingRecord(const AController* Controller) const
{
	return FindPendingRecord(Controller) != INDEX_NONE;
}

bool USelvaSaveSubsystem::TakePendingRecord(AController* Controller, FSelvaSavedPlayer& OutRecord)
{
	const int32 Found = FindPendingRecord(Controller);
	if (Found == INDEX_NONE)
	{
		return false;
	}
	OutRecord = PendingPlayers[Found];
	PendingPlayers.RemoveAt(Found);
	return true;
}

int32 USelvaSaveSubsystem::FindPendingRecord(const AController* Controller) const
{
	const APlayerState* PS = Controller ? Controller->GetPlayerState<APlayerState>() : nullptr;
	if (!PS || PendingPlayers.IsEmpty() || !Cast<APlayerController>(Controller))
	{
		return INDEX_NONE;
	}
	const bool bHost = IsHostController(Controller);
	const FString Key = GetPlayerKey(Controller);
	const FString Name = PS->GetPlayerName();
	int32 Found = INDEX_NONE;
	if (bHost)
	{
		Found = PendingPlayers.IndexOfByPredicate([](const FSelvaSavedPlayer& R) { return R.bHost; });
	}
	if (Found == INDEX_NONE && !Key.IsEmpty())
	{
		Found = PendingPlayers.IndexOfByPredicate([&](const FSelvaSavedPlayer& R) { return R.bHost == bHost && R.PlayerKey == Key; });
	}
	if (Found == INDEX_NONE && !Name.IsEmpty())
	{
		Found = PendingPlayers.IndexOfByPredicate([&](const FSelvaSavedPlayer& R) { return R.bHost == bHost && R.PlayerName == Name; });
	}
	return Found;
}

FSelvaSavedPlayer USelvaSaveSubsystem::CapturePlayer(AController* Controller) const
{
	FSelvaSavedPlayer Record;
	const ASelvaPlayerState* PS = Controller ? Controller->GetPlayerState<ASelvaPlayerState>() : nullptr;
	if (!PS)
	{
		return Record;
	}
	Record.PlayerKey = GetPlayerKey(Controller);
	Record.PlayerName = PS->GetPlayerName();
	Record.bHost = IsHostController(Controller);
	Record.CarriedLogs = PS->GetLogCount();
	for (const FSelvaHeldRock& Rock : PS->GetHeldRocks())
	{
		Record.CarriedRocks.Add(ToSavedRock(Rock));
	}
	Record.bHasRestPoint = PS->bHasRestPoint;
	Record.RestPoint = PS->RestPoint;
	Record.bHasCaveCheckpoint = PS->bHasCaveCheckpoint;
	Record.CaveCheckpoint = PS->CaveCheckpoint;
	// Expérience et compétences : portées par le PlayerState, gardées même mort.
	if (const USelvaSkillsComponent* Skills = PS->GetSkills())
	{
		Record.Xp = Skills->GetXp();
		for (int32 i = 0; i < USelvaSkillsComponent::NumSkills; ++i)
		{
			Record.SkillRanks.Add(Skills->GetRank(static_cast<ESelvaSkill>(i)));
		}
	}

	const ASelvaCharacter* Character = Cast<ASelvaCharacter>(Controller->GetPawn());
	const USelvaSurvivalComponent* Survival = Character ? Character->FindComponentByClass<USelvaSurvivalComponent>() : nullptr;
	const USelvaInventoryComponent* Inventory = Character ? Character->GetInventory() : nullptr;
	if (Character && Survival && !Survival->IsDead())
	{
		Record.bHasPosition = true;
		Record.Location = Character->GetActorLocation();
		Record.Rotation = FRotator(0.f, Controller->GetControlRotation().Yaw, 0.f);
		Record.Health = Survival->GetHealth();
		Record.Hunger = Survival->GetHunger();
		Record.Thirst = Survival->GetThirst();
		Record.Stamina = Survival->GetStamina();
		Record.Rest = Survival->GetRest();
		const float Now = Character->GetWorld()->GetTimeSeconds();
		if (Inventory)
		{
			for (const FSelvaItemStack& Stack : Inventory->GetSlots())
			{
				Record.Inventory.Add(ToSaved(Stack, Now));
			}
		}
	}
	// Usure des armes et objet en main.
	if (const USelvaCombatComponent* Combat = Character && Record.bHasPosition ? Character->GetCombat() : nullptr)
	{
		for (const FSelvaWeaponWear& Wear : Combat->GetWeaponWear())
		{
			Record.WeaponWear.Add({ Wear.ItemId, Wear.Used });
		}
		Record.EquippedItem = Combat->GetEquippedId();
	}
	// Gilet, plaques et essence (gardés à la mort, comme le gilet).
	if (USelvaEquipmentComponent* Equipment = Character ? Character->GetEquipment() : nullptr)
	{
		FMemoryWriter Writer(Record.Equipment, /*bIsPersistent*/ true);
		Equipment->SerializeForSave(Writer);
	}
	// Mort (ou sans pion) : ses affaires sont dans son sac ; il repartira de son couchage, en forme.
	return Record;
}

void USelvaSaveSubsystem::ApplyPlayer(AController* Controller, const FSelvaSavedPlayer& Record)
{
	ASelvaPlayerState* PS = Controller ? Controller->GetPlayerState<ASelvaPlayerState>() : nullptr;
	ASelvaCharacter* Character = Controller ? Cast<ASelvaCharacter>(Controller->GetPawn()) : nullptr;
	// Compétences d'abord : la vie et l'endurance max en dépendent.
	if (USelvaSkillsComponent* Skills = PS ? PS->GetSkills() : nullptr)
	{
		Skills->RestoreFromSave(Record.Xp, Record.SkillRanks);
	}
	if (!PS || !Character)
	{
		return;
	}
	PS->bHasRestPoint = Record.bHasRestPoint;
	PS->RestPoint = Record.RestPoint;
	PS->bHasCaveCheckpoint = Record.bHasCaveCheckpoint;
	PS->CaveCheckpoint = Record.CaveCheckpoint;
	PS->TryConsumeResource(ESelvaResource::Rock, PS->GetRockCount());
	PS->TrySpendLogs(PS->GetLogCount());
	PS->AddLogs(Record.CarriedLogs);
	for (const FSelvaSavedRock& Rock : Record.CarriedRocks)
	{
		PS->AddRock(FromSavedRock(Rock));
	}

	// Position : là où il était, sinon (mort à la sauvegarde) à son couchage.
	const bool bMove = !bKeepPlayerPositions && (Record.bHasPosition || Record.bHasRestPoint);
	if (bMove)
	{
		const FVector Where = Record.bHasPosition ? Record.Location : Record.RestPoint;
		const FRotator Facing(0.f, Record.Rotation.Yaw, 0.f);
		if (!Character->TeleportTo(Where, Facing))
		{
			Character->SetActorLocationAndRotation(Where, Facing, false, nullptr, ETeleportType::TeleportPhysics);
		}
		Controller->SetControlRotation(Facing);
		if (APlayerController* PC = Cast<APlayerController>(Controller))
		{
			PC->ClientSetRotation(Facing, true);
		}
	}

	const float Now = Character->GetWorld()->GetTimeSeconds();
	if (USelvaSurvivalComponent* Survival = Character->FindComponentByClass<USelvaSurvivalComponent>())
	{
		if (Record.bHasPosition)
		{
			Survival->RestoreFromSave(Record.Health, Record.Hunger, Record.Thirst, Record.Stamina, Record.Rest);
		}
		else
		{
			Survival->ResetStats();
		}
	}
	if (USelvaInventoryComponent* Inventory = Character->GetInventory())
	{
		TArray<FSelvaItemStack> Stacks;
		for (const FSelvaSavedStack& Saved : Record.Inventory)
		{
			Stacks.Add(FromSaved(Saved, Now));
		}
		Inventory->RestoreFromSave(Stacks);
	}
	if (USelvaEquipmentComponent* Equipment = Character->GetEquipment(); Equipment && Record.Equipment.Num() > 0)
	{
		FMemoryReader Reader(Record.Equipment, /*bIsPersistent*/ true);
		Equipment->SerializeForSave(Reader);
	}
	// Après le sac : l'usure d'une arme absente serait oubliée.
	if (USelvaCombatComponent* Combat = Character->GetCombat())
	{
		TArray<FSelvaWeaponWear> Wears;
		for (const FSelvaSavedWear& Saved : Record.WeaponWear)
		{
			FSelvaWeaponWear& Wear = Wears.AddDefaulted_GetRef();
			Wear.ItemId = Saved.ItemId;
			Wear.Used = Saved.Used;
		}
		Combat->RestoreWeaponWear(Wears);
		Combat->ServerEquip(Record.EquippedItem);
	}
	UE_LOG(LogSelva, Log, TEXT("[Sauvegarde] %s retrouve sa partie%s : %s, %d bûche(s), couchage %s"),
		*Record.PlayerName, Record.bHost ? TEXT(" (hôte)") : TEXT(""), *StacksText(Record.Inventory), Record.CarriedLogs,
		Record.bHasRestPoint ? *Record.RestPoint.ToCompactString() : TEXT("aucun"));
}

FString USelvaSaveSubsystem::GiveBelongings(AController* To, const FSelvaSavedPlayer& From) const
{
	ASelvaCharacter* Character = To ? Cast<ASelvaCharacter>(To->GetPawn()) : nullptr;
	ASelvaPlayerState* PS = To ? To->GetPlayerState<ASelvaPlayerState>() : nullptr;
	USelvaInventoryComponent* Inventory = Character ? Character->GetInventory() : nullptr;
	if (!IsServer() || !Character || !PS || !Inventory)
	{
		return FString();
	}
	const float Now = Character->GetWorld()->GetTimeSeconds();
	const FVector Forward = FRotator(0.f, Character->GetActorRotation().Yaw, 0.f).Vector();
	TArray<FSelvaSavedStack> Given;
	int32 Dropped = 0;
	for (const FSelvaSavedStack& Saved : From.Inventory)
	{
		const USelvaItemDefinition* Def = SelvaItems::Find(Saved.ItemId);
		if (!Def || Saved.Count <= 0 || (Def->bStarterGear && Inventory->CountOf(Saved.ItemId) > 0))
		{
			continue; // inconnu, ou équipement de départ qu'il a déjà
		}
		const FSelvaItemStack Stack = FromSaved(Saved, Now);
		const int32 Added = Inventory->AddItem(Stack.ItemId, Stack.Count, Stack.SpoilAt > 0.f ? Stack.SpoilAt : -1.f);
		if (Added > 0)
		{
			Given.Add({ Saved.ItemId, Added, Saved.SpoilIn });
		}
		if (Added < Stack.Count)
		{
			// Sac plein : le reste tombe à ses pieds.
			if (ASelvaItemPickup* Pickup = ASelvaItemPickup::SpawnPickup(Character->GetWorld(), Stack.ItemId, Stack.Count - Added,
				Character->GetActorLocation() + FRotator(0.f, 40.f * Dropped, 0.f).RotateVector(Forward) * 90.f, Character->GetActorRotation().Yaw))
			{
				Pickup->SpoilAt = Stack.SpoilAt;
			}
			++Dropped;
		}
	}
	// Bûches à bras : dans la limite, le reste au sol.
	const int32 Logs = FMath::Max(0, From.CarriedLogs);
	const int32 LogsAdded = Logs > 0 ? PS->AddLogs(Logs) : 0;
	if (LogsAdded < Logs)
	{
		Character->DropLogsOnGround(Logs - LogsAdded);
	}
	// Roches à bras : de même (mains prises ou pleines : au sol, devant lui).
	for (int32 Index = 0; Index < From.CarriedRocks.Num(); ++Index)
	{
		const FSelvaHeldRock Rock = FromSavedRock(From.CarriedRocks[Index]);
		if (!PS->AddRock(Rock))
		{
			const float Angle = Character->GetActorRotation().Yaw + 30.f * Index - 15.f;
			ASelvaRock::SpawnRock(Character->GetWorld(), Character->GetActorLocation() + FRotator(0.f, Angle, 0.f).Vector() * 100.f, Angle, Rock, Character);
			++Dropped;
		}
	}
	// Usure des armes qu'il n'avait pas encore.
	if (USelvaCombatComponent* Combat = Character->GetCombat())
	{
		TArray<FSelvaWeaponWear> Wears = Combat->GetWeaponWear();
		for (const FSelvaSavedWear& Saved : From.WeaponWear)
		{
			if (!Wears.ContainsByPredicate([&](const FSelvaWeaponWear& W) { return W.ItemId == Saved.ItemId; }))
			{
				FSelvaWeaponWear& Wear = Wears.AddDefaulted_GetRef();
				Wear.ItemId = Saved.ItemId;
				Wear.Used = Saved.Used;
			}
		}
		Combat->RestoreWeaponWear(Wears);
	}
	const FString Summary = FString::Printf(TEXT("%s, %d bûche(s)%s"), *StacksText(Given), Logs,
		Dropped + (Logs - LogsAdded) > 0 ? TEXT(" (une partie au sol)") : TEXT(""));
	UE_LOG(LogSelva, Log, TEXT("[Sauvegarde] %s reçoit les affaires de %s : %s"), *PS->GetPlayerName(), *From.PlayerName, *Summary);
	return Summary;
}

void USelvaSaveSubsystem::OnPlayerSpawned(AController* Controller)
{
	if (!IsServer() || !bWorldApplied || !Controller)
	{
		return; // l'hôte apparu avant la restauration du monde est traité par ApplyPendingLoad
	}
	FSelvaSavedPlayer Record;
	if (!TakePendingRecord(Controller, Record))
	{
		return;
	}
	ApplyPlayer(Controller, Record);
	if (bVerifyAfterLoad)
	{
		const FSelvaSavedPlayer Actual = CapturePlayer(Controller);
		FSelvaSavedPlayer Expected = Record;
		if (bKeepPlayerPositions)
		{
			Expected.Location = Actual.Location; // arrivée par un passage : devant le portail
		}
		const TArray<FString> Diffs = ComparePlayer(Expected, Actual);
		SelvaTravel::Test.Fails += SelvaTravel::Test.Stage > 0 && !Diffs.IsEmpty() ? 1 : 0;
		for (const FString& Diff : Diffs)
		{
			UE_LOG(LogSelva, Log, TEXT("[SaveTest] écart joueur %s : %s"), *Record.PlayerName, *Diff);
		}
		UE_LOG(LogSelva, Log, TEXT("[SaveTest] joueur %s%s retrouvé (%s) -> %s"), *Record.PlayerName, Record.bHost ? TEXT(" (hôte)") : TEXT(""),
			*StacksText(Record.Inventory), Diffs.IsEmpty() ? TEXT("OK") : TEXT("ECHEC"));
	}
}

void USelvaSaveSubsystem::OnPlayerLeaving(AController* Controller)
{
	if (!IsServer() || !bWorldApplied || !Controller || IsHostController(Controller))
	{
		return;
	}
	const FString Key = GetPlayerKey(Controller);
	const APlayerState* PS = Controller->GetPlayerState<APlayerState>();
	const FString Name = PS ? PS->GetPlayerName() : FString();
	const bool bHasPending = PendingPlayers.ContainsByPredicate([&](const FSelvaSavedPlayer& R)
	{
		return !R.bHost && ((!Key.IsEmpty() && R.PlayerKey == Key) || (!Name.IsEmpty() && R.PlayerName == Name));
	});
	if (bHasPending)
	{
		return; // jamais apparu depuis le chargement : sa fiche d'origine reste en attente
	}
	FSelvaSavedPlayer Record = CapturePlayer(Controller);
	// Ses affaires et ses bûches tombent au sol à son départ (règle existante) : la fiche n'en garde rien.
	Record.Inventory.Reset();
	Record.CarriedLogs = 0;
	PendingPlayers.Add(Record);
	UE_LOG(LogSelva, Log, TEXT("[Sauvegarde] %s part : fiche gardée (position, survie, couchage)"), *Record.PlayerName);
}

void USelvaSaveSubsystem::OnPlayerRested(AController* Controller)
{
	if (IsServer() && bWorldApplied)
	{
		SaveGame(FString(), TEXT("repos"));
	}
}

void USelvaSaveSubsystem::NoteTreeFelled(const ASelvaTree* Tree)
{
	if (IsServer() && Tree && Tree->IsNetStartupActor())
	{
		FelledTrees.Add(Tree->GetFName());
	}
}

void USelvaSaveSubsystem::OnGameEnding(EEndPlayReason::Type Reason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AutosaveTimer);
	}
	// Seulement quand on quitte le jeu : pas en changeant de carte (un chargement relirait sinon une sauvegarde
	// auto tout juste écrasée), ni à l'arrêt d'une partie dans l'éditeur.
	if (Reason == EEndPlayReason::Quit && bAutosaveOnQuit)
	{
		Autosave(TEXT("quitter"));
	}
}

// ---------------------------------------------------------------------------------------
// Capture et restauration du monde
// ---------------------------------------------------------------------------------------

USelvaSaveGame* USelvaSaveSubsystem::Capture(UObject* Outer)
{
	USelvaSaveGame* Save = NewObject<USelvaSaveGame>(Outer ? Outer : static_cast<UObject*>(GetTransientPackage()));
	UWorld* World = GetWorld();
	if (!World)
	{
		return Save;
	}
	const float Now = World->GetTimeSeconds();
	Save->SlotName = CurrentSlot;
	Save->MapPath = UWorld::RemovePIEPrefix(World->GetOutermost()->GetName());
	Save->PlayTimeSeconds = PlayTimeAtLoad + (FPlatformTime::Seconds() - SessionStartRealTime);
	for (const TPair<FString, TArray<uint8>>& Other : SelvaTravel::MapStates)
	{
		if (Other.Key != Save->MapPath)
		{
			Save->OtherMaps.Add({ Other.Key, Other.Value });
		}
	}

	if (const USelvaForestMemory* Memory = USelvaForestMemory::Get(World))
	{
		Save->ForestMemoryLevels = Memory->GetLevelsSnapshot();
	}
	if (const ASelvaGameState* GS = World->GetGameState<ASelvaGameState>())
	{
		Save->TotalGameHours = GS->GetTotalGameHours();
		Save->CycleSeconds = GS->GetCycleSeconds();
		Save->bClockPaused = GS->IsClockPaused();
		Save->Day = GS->CurrentDay;
		Save->TimeOfDay = GS->GetTimeOfDay();
		Save->DiscoveredPlaces = GS->DiscoveredPlaces;
		Save->MapMarkers = GS->MapMarkers;
	}

	// Constructions.
	TArray<ASelvaBuildSite*> Sites;
	CollectActors(World, Sites, false);
	for (const ASelvaBuildSite* Site : Sites)
	{
		if (Site->IsPreview() || Site->IsRemoved() || Site->GetRecipeId().IsNone())
		{
			continue;
		}
		FSelvaSavedStructure& Saved = Save->Structures.AddDefaulted_GetRef();
		Saved.RecipeId = Site->GetRecipeId();
		Saved.Location = Site->GetActorLocation();
		Saved.Yaw = Site->GetActorRotation().Yaw;
		Saved.PiecesBuilt = Site->GetPiecesBuilt();
		Saved.UnitsInCurrentPiece = Site->GetUnitsInCurrentPiece();
		Saved.StoredUnits = Site->GetStoredUnits();
		Saved.bDoorOpen = Site->IsDoorOpen();
		for (UActorComponent* Component : Site->GetComponents())
		{
			if (ISelvaSaveable* Saveable = Cast<ISelvaSaveable>(Component))
			{
				FSelvaSavedComponent& Data = Saved.Components.AddDefaulted_GetRef();
				Data.ComponentClass = Component->GetClass()->GetFName();
				FMemoryWriter Writer(Data.Data, /*bIsPersistent*/ true);
				Saveable->SerializeForSave(Writer);
			}
		}
	}

	// Arbres de la carte : abattus (y compris en pleine chute, avec leurs bûches à venir) et entamés.
	TSet<FName> Felled = FelledTrees;
	TArray<ASelvaTree*> Trees;
	CollectActors(World, Trees, false);
	for (const ASelvaTree* Tree : Trees)
	{
		if (!Tree->IsNetStartupActor())
		{
			continue;
		}
		if (Tree->IsFelled())
		{
			if (!Felled.Contains(Tree->GetFName()))
			{
				Felled.Add(Tree->GetFName());
				for (int32 Index = 0; Index < Tree->LogsOnFell; ++Index)
				{
					FSelvaSavedLog& Log = Save->Logs.AddDefaulted_GetRef();
					Log.LogClass = FSoftClassPath(Tree->LogClass ? Tree->LogClass.Get() : ASelvaLog::StaticClass());
					Log.Transform = FTransform(FRotator(0.f, 90.f * Index, 0.f), Tree->GetActorLocation() + FVector(120.f * (Index + 1), 0.f, 30.f));
				}
			}
		}
		else if (Tree->GetHealth() < Tree->GetMaxHealth() - 0.01f)
		{
			Save->DamagedTrees.Add({ Tree->GetFName(), Tree->GetHealth() });
		}
	}
	Save->FelledTrees = Felled.Array();
	Save->FelledTrees.Sort(FNameLexicalLess());

	// Végétation coupée (un arbre remplaçant encore debout n'y est pas : il repoussera).
	if (const USelvaFoliageSubsystem* Foliage = USelvaFoliageSubsystem::Get(World))
	{
		Foliage->GetPermanentCuts(Save->FoliageCuts);
	}

	// Bûches, objets et sacs au sol.
	TArray<ASelvaLog*> Logs;
	CollectActors(World, Logs, false);
	for (const ASelvaLog* Log : Logs)
	{
		Save->Logs.Add({ FSoftClassPath(Log->GetClass()), Log->GetActorTransform() });
	}
	TArray<ASelvaRock*> Rocks;
	CollectActors(World, Rocks, false);
	for (const ASelvaRock* Rock : Rocks)
	{
		FSelvaSavedRock& Saved = Save->Rocks.AddDefaulted_GetRef();
		Saved.Mesh = FSoftObjectPath(Rock->RockMesh.Get());
		Saved.Transform = Rock->GetActorTransform();
	}
	TArray<ASelvaItemPickup*> Pickups;
	CollectActors(World, Pickups, true);
	for (const ASelvaItemPickup* Pickup : Pickups)
	{
		if (!Pickup->IsEmpty() && !Pickup->GetItemId().IsNone())
		{
			FSelvaItemStack Stack;
			Stack.ItemId = Pickup->GetItemId();
			Stack.Count = Pickup->GetCount();
			Stack.SpoilAt = Pickup->SpoilAt;
			Save->Pickups.Add({ ToSaved(Stack, Now), Pickup->GetActorLocation(), static_cast<float>(Pickup->GetActorRotation().Yaw), Pickup->Tags });
		}
	}
	TArray<ASelvaItemBag*> Bags;
	CollectActors(World, Bags, true);
	for (const ASelvaItemBag* Bag : Bags)
	{
		FSelvaSavedBag& Saved = Save->Bags.AddDefaulted_GetRef();
		Saved.OwnerName = Bag->GetOwnerName();
		Saved.Location = Bag->GetActorLocation();
		for (const FSelvaItemStack& Stack : Bag->GetContents())
		{
			Saved.Contents.Add(ToSaved(Stack, Now));
		}
	}

	// Traîneaux et tyroliennes (le gibier chargé n'est pas gardé, comme les animaux).
	for (TActorIterator<ASelvaSled> It(World); It; ++It)
	{
		if (IsValid(*It) && !It->IsActorBeingDestroyed())
		{
			FSelvaSavedGear& Gear = Save->Gear.AddDefaulted_GetRef();
			Gear.Kind = TEXT("Sled");
			Gear.A = It->GetActorLocation();
			Gear.Yaw = It->GetActorRotation().Yaw;
			Gear.Logs = It->GetLogCount();
		}
	}
	for (TActorIterator<ASelvaZipline> It(World); It; ++It)
	{
		if (IsValid(*It) && !It->IsActorBeingDestroyed() && !It->IsFixedRoute())
		{
			FSelvaSavedGear& Gear = Save->Gear.AddDefaulted_GetRef();
			Gear.Kind = TEXT("Zipline");
			Gear.A = It->GetPointA();
			Gear.B = It->GetPointB();
		}
	}

	// Acteurs de la carte qui ont leur propre état (verrous, seuils, barricades de grotte...).
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		ISelvaSaveable* Saveable = Cast<ISelvaSaveable>(*It);
		if (Saveable && It->IsNetStartupActor() && IsValid(*It) && !It->IsActorBeingDestroyed())
		{
			FSelvaSavedActorState& State = Save->LevelActors.AddDefaulted_GetRef();
			State.ActorName = It->GetFName();
			State.ActorClass = It->GetClass()->GetFName();
			FMemoryWriter Writer(State.Data, /*bIsPersistent*/ true);
			Saveable->SerializeForSave(Writer);
		}
	}

	// Joueurs connectés, puis fiches des absents (partis, ou pas encore revenus depuis le chargement).
	TArray<FSelvaSavedPlayer> Remaining = PendingPlayers;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		AController* Controller = It->Get();
		if (!Controller || !Controller->GetPlayerState<ASelvaPlayerState>())
		{
			continue;
		}
		Save->Players.Add(CapturePlayer(Controller));
		const FSelvaSavedPlayer& Live = Save->Players.Last();
		// Une fiche en attente du même joueur (connecté mais pas encore apparu) ne double pas : la connexion fait foi
		// si le pion existe, sinon la fiche d'origine reste.
		const int32 Index = Remaining.IndexOfByPredicate([&](const FSelvaSavedPlayer& R)
		{
			return R.bHost == Live.bHost && (R.bHost || (!Live.PlayerKey.IsEmpty() && R.PlayerKey == Live.PlayerKey) || R.PlayerName == Live.PlayerName);
		});
		if (Index != INDEX_NONE)
		{
			if (!Controller->GetPawn())
			{
				Save->Players.Last() = Remaining[Index];
			}
			Remaining.RemoveAt(Index);
		}
	}
	Save->Players.Append(Remaining);

	// Compagnons IA : leur corps et leur ordre.
	if (const USelvaCompanionSubsystem* Companions = USelvaCompanionSubsystem::Get(World))
	{
		Companions->CaptureForSave(*this, Save->Companions);
	}
	return Save;
}

void USelvaSaveSubsystem::ApplyWorld(const USelvaSaveGame* Save)
{
	UWorld* World = GetWorld();
	if (!Save || !World || !IsServer())
	{
		return;
	}
	const float Now = World->GetTimeSeconds();

	if (USelvaForestMemory* Memory = USelvaForestMemory::Get(World); Memory && Save->ForestMemoryLevels.Num() > 0)
	{
		Memory->OnGameLoaded(Save->ForestMemoryLevels); // au plus une réponse gagnée par rechargement
	}
	if (ASelvaGameState* GS = World->GetGameState<ASelvaGameState>())
	{
		GS->RestoreClock(Save->TotalGameHours, Save->CycleSeconds, Save->bClockPaused);
		GS->RestoreMap(Save->DiscoveredPlaces, Save->MapMarkers);
	}

	// Constructions : celles de la carte sont remplacées par celles de la sauvegarde.
	TArray<ASelvaBuildSite*> OldSites;
	CollectActors(World, OldSites, false);
	for (ASelvaBuildSite* Site : OldSites)
	{
		if (!Site->IsPreview())
		{
			Site->Destroy();
		}
	}
	for (const FSelvaSavedStructure& Saved : Save->Structures)
	{
		USelvaStructureRecipe* Recipe = SelvaBuild::Find(Saved.RecipeId);
		if (!Recipe)
		{
			UE_LOG(LogSelva, Warning, TEXT("[Sauvegarde] recette %s inconnue : construction ignorée"), *Saved.RecipeId.ToString());
			continue;
		}
		ASelvaBuildSite* Site = ASelvaBuildSite::SpawnSite(World, Recipe, Saved.Location, Saved.Yaw, nullptr);
		if (!Site)
		{
			continue;
		}
		Site->RestoreFromSave(Saved.PiecesBuilt, Saved.UnitsInCurrentPiece, Saved.StoredUnits, Saved.bDoorOpen);
		for (const FSelvaSavedComponent& Data : Saved.Components)
		{
			for (UActorComponent* Component : Site->GetComponents())
			{
				ISelvaSaveable* Saveable = Cast<ISelvaSaveable>(Component);
				if (Saveable && Component->GetClass()->GetFName() == Data.ComponentClass)
				{
					FMemoryReader Reader(Data.Data, /*bIsPersistent*/ true);
					Saveable->SerializeForSave(Reader);
					break;
				}
			}
		}
	}

	// Arbres de la carte.
	FelledTrees.Reset();
	FelledTrees.Append(Save->FelledTrees);
	TMap<FName, float> Damaged;
	for (const FSelvaSavedTree& Tree : Save->DamagedTrees)
	{
		Damaged.Add(Tree.Name, Tree.Health);
	}
	TArray<ASelvaTree*> Trees;
	CollectActors(World, Trees, false);
	int32 Removed = 0;
	for (ASelvaTree* Tree : Trees)
	{
		if (!Tree->IsNetStartupActor())
		{
			continue;
		}
		if (FelledTrees.Contains(Tree->GetFName()))
		{
			Tree->Destroy(); // sans bûches : elles sont dans la sauvegarde (ramassées ou au sol)
			++Removed;
		}
		else if (const float* Health = Damaged.Find(Tree->GetFName()))
		{
			Tree->SetHealthFromSave(*Health);
		}
	}

	// Végétation coupée.
	if (USelvaFoliageSubsystem* Foliage = USelvaFoliageSubsystem::Get(World))
	{
		Foliage->RestoreCuts(Save->FoliageCuts);
	}

	// Bûches, objets et sacs au sol : ceux de la carte sont remplacés.
	TArray<ASelvaLog*> OldLogs;
	CollectActors(World, OldLogs, false);
	for (ASelvaLog* Log : OldLogs)
	{
		Log->Destroy();
	}
	// Roches : une sauvegarde d'avant les roches (version 1) laisse celles de la carte en place.
	if (Save->SaveVersion >= 2)
	{
		TArray<ASelvaRock*> OldRocks;
		CollectActors(World, OldRocks, false);
		for (ASelvaRock* Rock : OldRocks)
		{
			Rock->Destroy();
		}
		for (const FSelvaSavedRock& Saved : Save->Rocks)
		{
			FActorSpawnParameters RockParams;
			RockParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			RockParams.bDeferConstruction = true;
			if (ASelvaRock* Rock = World->SpawnActor<ASelvaRock>(ASelvaRock::StaticClass(), Saved.Transform, RockParams))
			{
				Rock->RockMesh = Saved.Mesh.IsNull() ? nullptr : Cast<UStaticMesh>(Saved.Mesh.TryLoad());
				Rock->FinishSpawning(Saved.Transform);
			}
		}
	}
	TArray<ASelvaItemPickup*> OldPickups;
	CollectActors(World, OldPickups, true);
	for (ASelvaItemPickup* Pickup : OldPickups)
	{
		Pickup->Destroy();
	}
	TArray<ASelvaItemBag*> OldBags;
	CollectActors(World, OldBags, true);
	for (ASelvaItemBag* Bag : OldBags)
	{
		Bag->Destroy();
	}

	FActorSpawnParameters LogParams;
	LogParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (const FSelvaSavedLog& Saved : Save->Logs)
	{
		UClass* SavedLogClass = Saved.LogClass.TryLoadClass<ASelvaLog>();
		World->SpawnActor<ASelvaLog>(SavedLogClass ? SavedLogClass : ASelvaLog::StaticClass(), Saved.Transform, LogParams);
	}
	for (const FSelvaSavedPickup& Saved : Save->Pickups)
	{
		if (!SelvaItems::Find(Saved.Stack.ItemId))
		{
			continue;
		}
		if (ASelvaItemPickup* Pickup = ASelvaItemPickup::SpawnPickup(World, Saved.Stack.ItemId, Saved.Stack.Count, Saved.Location, Saved.Yaw))
		{
			Pickup->SpoilAt = FromSaved(Saved.Stack, Now).SpoilAt;
			Pickup->Tags.Append(Saved.Tags);
		}
	}
	for (const FSelvaSavedBag& Saved : Save->Bags)
	{
		TArray<FSelvaItemStack> Contents;
		for (const FSelvaSavedStack& Stack : Saved.Contents)
		{
			if (SelvaItems::Find(Stack.ItemId))
			{
				Contents.Add(FromSaved(Stack, Now));
			}
		}
		if (Contents.Num() > 0)
		{
			ASelvaItemBag::SpawnBag(World, MoveTemp(Contents), Saved.Location, Saved.OwnerName);
		}
	}
	// Traîneaux et tyroliennes : ceux de la partie en cours sont remplacés.
	TArray<AActor*> OldGear;
	for (TActorIterator<ASelvaSled> It(World); It; ++It)
	{
		It->ServerRelease();
		OldGear.Add(*It);
	}
	for (TActorIterator<ASelvaZipline> It(World); It; ++It)
	{
		if (!It->IsFixedRoute()) // celles de la carte restent
		{
			OldGear.Add(*It);
		}
	}
	for (AActor* Old : OldGear)
	{
		Old->Destroy();
	}
	for (const FSelvaSavedGear& Gear : Save->Gear)
	{
		if (Gear.Kind == TEXT("Sled"))
		{
			if (ASelvaSled* Sled = World->SpawnActor<ASelvaSled>(ASelvaSled::StaticClass(), Gear.A, FRotator(0.f, Gear.Yaw, 0.f), LogParams))
			{
				Sled->ServerSetLogs(Gear.Logs);
			}
		}
		else if (Gear.Kind == TEXT("Zipline"))
		{
			ASelvaZipline::SpawnZipline(World, Gear.A, Gear.B, nullptr);
		}
	}

	// Acteurs de la carte (verrous, seuils, barricades...), retrouvés par leur nom.
	TMap<FName, const FSelvaSavedActorState*> States;
	for (const FSelvaSavedActorState& State : Save->LevelActors)
	{
		States.Add(State.ActorName, &State);
	}
	int32 ActorsRestored = 0;
	for (TActorIterator<AActor> It(World); It && States.Num() > 0; ++It)
	{
		ISelvaSaveable* Saveable = Cast<ISelvaSaveable>(*It);
		const FSelvaSavedActorState* const* State = Saveable && It->IsNetStartupActor() ? States.Find(It->GetFName()) : nullptr;
		if (State && (*State)->ActorClass == It->GetClass()->GetFName())
		{
			FMemoryReader Reader((*State)->Data, /*bIsPersistent*/ true);
			Saveable->SerializeForSave(Reader);
			++ActorsRestored;
		}
	}

	UE_LOG(LogSelva, Log, TEXT("[Sauvegarde] monde restauré : %d construction(s), %d arbre(s) retiré(s), %d entamé(s), %d bûche(s), %d objet(s), %d sac(s), %d acteur(s) de la carte"),
		Save->Structures.Num(), Removed, Save->DamagedTrees.Num(), Save->Logs.Num(), Save->Pickups.Num(), Save->Bags.Num(), ActorsRestored);
}

// ---------------------------------------------------------------------------------------
// Comparaison (tests)
// ---------------------------------------------------------------------------------------

TArray<FString> USelvaSaveSubsystem::CompareWorld(const USelvaSaveGame* Expected, const USelvaSaveGame* Actual)
{
	TArray<FString> Diffs;
	if (!Expected || !Actual)
	{
		Diffs.Add(TEXT("sauvegarde absente"));
		return Diffs;
	}
	if (FMath::Abs(Expected->TotalGameHours - Actual->TotalGameHours) > 0.05 || FMath::Abs(Expected->CycleSeconds - Actual->CycleSeconds) > 0.5f
		|| Expected->bClockPaused != Actual->bClockPaused)
	{
		Diffs.Add(FString::Printf(TEXT("horloge %.2f h / %.0f s au lieu de %.2f h / %.0f s"), Actual->TotalGameHours, Actual->CycleSeconds,
			Expected->TotalGameHours, Expected->CycleSeconds));
	}

	// Constructions.
	if (Expected->Structures.Num() != Actual->Structures.Num())
	{
		Diffs.Add(FString::Printf(TEXT("%d construction(s) au lieu de %d"), Actual->Structures.Num(), Expected->Structures.Num()));
	}
	TArray<bool> Used;
	Used.Init(false, Actual->Structures.Num());
	for (const FSelvaSavedStructure& E : Expected->Structures)
	{
		int32 Match = INDEX_NONE;
		for (int32 i = 0; i < Actual->Structures.Num(); ++i)
		{
			const FSelvaSavedStructure& A = Actual->Structures[i];
			if (!Used[i] && A.RecipeId == E.RecipeId && FVector::Dist(A.Location, E.Location) < 10.f && FMath::Abs(FRotator::NormalizeAxis(A.Yaw - E.Yaw)) < 1.f)
			{
				Match = i;
				break;
			}
		}
		if (Match == INDEX_NONE)
		{
			Diffs.Add(FString::Printf(TEXT("construction %s en %s absente"), *E.RecipeId.ToString(), *E.Location.ToCompactString()));
			continue;
		}
		Used[Match] = true;
		const FSelvaSavedStructure& A = Actual->Structures[Match];
		if (A.PiecesBuilt != E.PiecesBuilt || A.UnitsInCurrentPiece != E.UnitsInCurrentPiece || A.StoredUnits != E.StoredUnits || A.bDoorOpen != E.bDoorOpen
			|| A.Components.Num() != E.Components.Num())
		{
			Diffs.Add(FString::Printf(TEXT("construction %s : pièces %d+%d, rangé %d, porte %d au lieu de %d+%d, %d, %d"), *E.RecipeId.ToString(),
				A.PiecesBuilt, A.UnitsInCurrentPiece, A.StoredUnits, A.bDoorOpen, E.PiecesBuilt, E.UnitsInCurrentPiece, E.StoredUnits, E.bDoorOpen));
		}
	}

	// Arbres.
	if (TSet<FName>(Expected->FelledTrees).Difference(TSet<FName>(Actual->FelledTrees)).Num() > 0
		|| Expected->FelledTrees.Num() != Actual->FelledTrees.Num())
	{
		Diffs.Add(FString::Printf(TEXT("%d arbre(s) abattu(s) au lieu de %d"), Actual->FelledTrees.Num(), Expected->FelledTrees.Num()));
	}
	for (const FSelvaSavedTree& E : Expected->DamagedTrees)
	{
		const FSelvaSavedTree* A = Actual->DamagedTrees.FindByPredicate([&](const FSelvaSavedTree& T) { return T.Name == E.Name; });
		if (!A || FMath::Abs(A->Health - E.Health) > 0.5f)
		{
			Diffs.Add(FString::Printf(TEXT("arbre %s : vie %.0f au lieu de %.0f"), *E.Name.ToString(), A ? A->Health : -1.f, E.Health));
		}
	}

	// Bûches.
	if (Expected->Logs.Num() != Actual->Logs.Num())
	{
		Diffs.Add(FString::Printf(TEXT("%d bûche(s) au sol au lieu de %d"), Actual->Logs.Num(), Expected->Logs.Num()));
	}
	else
	{
		Used.Init(false, Actual->Logs.Num());
		for (const FSelvaSavedLog& E : Expected->Logs)
		{
			int32 Match = INDEX_NONE;
			for (int32 i = 0; i < Actual->Logs.Num() && Match == INDEX_NONE; ++i)
			{
				if (!Used[i] && FVector::Dist(Actual->Logs[i].Transform.GetLocation(), E.Transform.GetLocation()) < 100.f)
				{
					Match = i;
				}
			}
			if (Match == INDEX_NONE)
			{
				Diffs.Add(FString::Printf(TEXT("bûche en %s absente"), *E.Transform.GetLocation().ToCompactString()));
			}
			else
			{
				Used[Match] = true;
			}
		}
	}

	// Végétation coupée.
	if (TSet<FSelvaCutFoliage>(Expected->FoliageCuts).Difference(TSet<FSelvaCutFoliage>(Actual->FoliageCuts)).Num() > 0
		|| Expected->FoliageCuts.Num() != Actual->FoliageCuts.Num())
	{
		Diffs.Add(FString::Printf(TEXT("%d plante(s) coupée(s) au lieu de %d"), Actual->FoliageCuts.Num(), Expected->FoliageCuts.Num()));
	}

	// Roches.
	if (Expected->Rocks.Num() != Actual->Rocks.Num())
	{
		Diffs.Add(FString::Printf(TEXT("%d roche(s) au sol au lieu de %d"), Actual->Rocks.Num(), Expected->Rocks.Num()));
	}

	// Objets au sol.
	if (Expected->Pickups.Num() != Actual->Pickups.Num())
	{
		Diffs.Add(FString::Printf(TEXT("%d objet(s) au sol au lieu de %d"), Actual->Pickups.Num(), Expected->Pickups.Num()));
	}
	Used.Init(false, Actual->Pickups.Num());
	for (const FSelvaSavedPickup& E : Expected->Pickups)
	{
		int32 Match = INDEX_NONE;
		for (int32 i = 0; i < Actual->Pickups.Num() && Match == INDEX_NONE; ++i)
		{
			const FSelvaSavedPickup& A = Actual->Pickups[i];
			if (!Used[i] && A.Stack.ItemId == E.Stack.ItemId && A.Stack.Count == E.Stack.Count && FVector::Dist(A.Location, E.Location) < 60.f
				&& FMath::Abs(A.Stack.SpoilIn - E.Stack.SpoilIn) <= 5.f && A.Tags.Contains(TEXT("SelvaForage")) == E.Tags.Contains(TEXT("SelvaForage")))
			{
				Match = i;
			}
		}
		if (Match == INDEX_NONE)
		{
			Diffs.Add(FString::Printf(TEXT("objet %s x%d en %s absent"), *E.Stack.ItemId.ToString(), E.Stack.Count, *E.Location.ToCompactString()));
		}
		else
		{
			Used[Match] = true;
		}
	}

	// Acteurs de la carte : même état, octet pour octet.
	for (const FSelvaSavedActorState& E : Expected->LevelActors)
	{
		const FSelvaSavedActorState* A = Actual->LevelActors.FindByPredicate([&](const FSelvaSavedActorState& S) { return S.ActorName == E.ActorName; });
		if (!A || A->Data != E.Data)
		{
			Diffs.Add(FString::Printf(TEXT("acteur %s : état %s"), *E.ActorName.ToString(), A ? TEXT("différent") : TEXT("absent")));
		}
	}

	// Sacs.
	if (Expected->Bags.Num() != Actual->Bags.Num())
	{
		Diffs.Add(FString::Printf(TEXT("%d sac(s) au lieu de %d"), Actual->Bags.Num(), Expected->Bags.Num()));
	}
	for (const FSelvaSavedBag& E : Expected->Bags)
	{
		const FSelvaSavedBag* A = Actual->Bags.FindByPredicate([&](const FSelvaSavedBag& B)
		{
			return B.OwnerName == E.OwnerName && FVector::Dist(B.Location, E.Location) < 60.f;
		});
		FString Why;
		if (!A)
		{
			Diffs.Add(FString::Printf(TEXT("sac de %s en %s absent"), *E.OwnerName, *E.Location.ToCompactString()));
		}
		else if (!SameStacks(E.Contents, A->Contents, Why))
		{
			Diffs.Add(FString::Printf(TEXT("sac de %s : %s"), *E.OwnerName, *Why));
		}
	}
	return Diffs;
}

TArray<FString> USelvaSaveSubsystem::ComparePlayer(const FSelvaSavedPlayer& Expected, const FSelvaSavedPlayer& Actual)
{
	TArray<FString> Diffs;
	if (Expected.bHasPosition && FVector::Dist2D(Expected.Location, Actual.Location) > 60.f)
	{
		Diffs.Add(FString::Printf(TEXT("position %s au lieu de %s"), *Actual.Location.ToCompactString(), *Expected.Location.ToCompactString()));
	}
	if (Expected.bHasPosition && (FMath::Abs(Expected.Health - Actual.Health) > 2.f || FMath::Abs(Expected.Hunger - Actual.Hunger) > 2.f
		|| FMath::Abs(Expected.Thirst - Actual.Thirst) > 2.f || FMath::Abs(Expected.Stamina - Actual.Stamina) > 25.f))
	{
		Diffs.Add(FString::Printf(TEXT("survie %.0f/%.0f/%.0f/%.0f au lieu de %.0f/%.0f/%.0f/%.0f"), Actual.Health, Actual.Hunger, Actual.Thirst, Actual.Stamina,
			Expected.Health, Expected.Hunger, Expected.Thirst, Expected.Stamina));
	}
	if (Expected.bHasPosition && FMath::Abs(Expected.Rest - Actual.Rest) > 2.f)
	{
		Diffs.Add(FString::Printf(TEXT("sommeil %.0f au lieu de %.0f"), Actual.Rest, Expected.Rest));
	}
	if (Expected.Xp != Actual.Xp || Expected.SkillRanks != Actual.SkillRanks)
	{
		Diffs.Add(FString::Printf(TEXT("compétences %d XP au lieu de %d"), Actual.Xp, Expected.Xp));
	}
	if (Expected.CarriedLogs != Actual.CarriedLogs)
	{
		Diffs.Add(FString::Printf(TEXT("%d bûche(s) portée(s) au lieu de %d"), Actual.CarriedLogs, Expected.CarriedLogs));
	}
	if (Expected.bHasRestPoint != Actual.bHasRestPoint || FVector::Dist(Expected.RestPoint, Actual.RestPoint) > 1.f)
	{
		Diffs.Add(FString::Printf(TEXT("couchage %s au lieu de %s"), *Actual.RestPoint.ToCompactString(), *Expected.RestPoint.ToCompactString()));
	}
	if (Expected.bHasCaveCheckpoint != Actual.bHasCaveCheckpoint)
	{
		Diffs.Add(TEXT("point de passage de grotte perdu"));
	}
	FString Why;
	if (Expected.bHasPosition && !SameStacks(Expected.Inventory, Actual.Inventory, Why))
	{
		Diffs.Add(FString::Printf(TEXT("inventaire : %s"), *Why));
	}
	if (Expected.bHasPosition)
	{
		for (const FSelvaSavedWear& Wear : Expected.WeaponWear)
		{
			const FSelvaSavedWear* Found = Actual.WeaponWear.FindByPredicate([&](const FSelvaSavedWear& W) { return W.ItemId == Wear.ItemId; });
			if (!Found || Found->Used != Wear.Used)
			{
				Diffs.Add(FString::Printf(TEXT("usure de %s : %d au lieu de %d"), *Wear.ItemId.ToString(), Found ? Found->Used : 0, Wear.Used));
			}
		}
		if (Expected.EquippedItem != Actual.EquippedItem)
		{
			Diffs.Add(FString::Printf(TEXT("en main : %s au lieu de %s"), *Actual.EquippedItem.ToString(), *Expected.EquippedItem.ToString()));
		}
	}
	return Diffs;
}

// ---------------------------------------------------------------------------------------
// Commandes de test (Selva ...), hôte seulement
// ---------------------------------------------------------------------------------------

bool USelvaSaveSubsystem::HandleDebugCommand(ASelvaCharacter* Caller, const TArray<FString>& Parts)
{
	static const TSet<FString> Commands = { TEXT("save"), TEXT("load"), TEXT("saves"), TEXT("delsave"), TEXT("autosave"), TEXT("saveverify"), TEXT("savetest") };
	if (Parts.IsEmpty() || !Commands.Contains(Parts[0]) || !Caller)
	{
		return false;
	}
	if (!IsServer() || !IsHostController(Caller->GetController()))
	{
		UE_LOG(LogSelva, Warning, TEXT("[Sauvegarde] « %s » refusé : seul l'hôte sauvegarde et charge"), *Parts[0]);
		return true;
	}
	const FString Arg = Parts.Num() > 1 ? Parts[1] : FString();
	if (Parts[0] == TEXT("save"))
	{
		SaveGame(Arg, TEXT("manuelle"));
	}
	else if (Parts[0] == TEXT("load"))
	{
		// « load » : la plus récente ; « load Partie2 [verify] ».
		const bool bVerify = Parts.Contains(TEXT("verify"));
		LoadGame(Arg == TEXT("verify") ? FString() : Arg, bVerify);
	}
	else if (Parts[0] == TEXT("saves"))
	{
		TArray<FSelvaSaveSlotInfo> Slots;
		GetSaveSlots(Slots);
		UE_LOG(LogSelva, Log, TEXT("[Sauvegarde] %d sauvegarde(s), partie en cours : %s"), Slots.Num(), CurrentSlot.IsEmpty() ? TEXT("jamais sauvegardée") : *CurrentSlot);
		for (const FSelvaSaveSlotInfo& Info : Slots)
		{
			UE_LOG(LogSelva, Log, TEXT("[Sauvegarde]   %s"), *Info.Describe());
		}
	}
	else if (Parts[0] == TEXT("delsave"))
	{
		UE_LOG(LogSelva, Log, TEXT("[Sauvegarde] suppression de %s : %s"), *Arg, DeleteSave(Arg) ? TEXT("faite") : TEXT("introuvable"));
	}
	else if (Parts[0] == TEXT("autosave"))
	{
		// « autosave now » ou « autosave 300 » (intervalle en s, 0 = jamais).
		if (Arg == TEXT("now"))
		{
			Autosave(TEXT("auto"));
		}
		else if (!Arg.IsEmpty())
		{
			AutosaveInterval = FMath::Max(0.f, FCString::Atof(*Arg));
			StartAutosaveTimer();
			UE_LOG(LogSelva, Log, TEXT("[Sauvegarde] sauvegarde auto toutes les %.0f s"), AutosaveInterval);
		}
	}
	else if (Parts[0] == TEXT("saveverify"))
	{
		// Compare le monde et les joueurs présents au fichier (sans rien changer).
		const USelvaSaveGame* Save = LoadSaveFile(Arg.IsEmpty() ? CurrentSlot : Arg);
		USelvaSaveGame* Now = Capture();
		TArray<FString> Diffs = CompareWorld(Save, Now);
		for (const FSelvaSavedPlayer& Expected : Save ? Save->Players : TArray<FSelvaSavedPlayer>())
		{
			const FSelvaSavedPlayer* Actual = Now->Players.FindByPredicate([&](const FSelvaSavedPlayer& P)
			{
				return P.bHost == Expected.bHost && (P.bHost || P.PlayerKey == Expected.PlayerKey || P.PlayerName == Expected.PlayerName);
			});
			for (const FString& Diff : Actual ? ComparePlayer(Expected, *Actual) : TArray<FString>{ TEXT("absent") })
			{
				Diffs.Add(FString::Printf(TEXT("joueur %s : %s"), *Expected.PlayerName, *Diff));
			}
		}
		for (const FString& Diff : Diffs)
		{
			UE_LOG(LogSelva, Log, TEXT("[SaveTest] écart : %s"), *Diff);
		}
		UE_LOG(LogSelva, Log, TEXT("[SaveTest] vérification de %s -> %s"), *Arg, Diffs.IsEmpty() ? TEXT("OK") : TEXT("ECHEC"));
	}
	else if (Parts[0] == TEXT("savetest"))
	{
		RunSelfTest(Caller, Arg);
	}
	return true;
}

void USelvaSaveSubsystem::RunSelfTest(ASelvaCharacter* Caller, const FString& Mode)
{
	// savetest        : prépare un monde varié, capture, aller-retour en mémoire et en fichier, dérange tout,
	//                   restaure sur place, compare. Résultats « [SaveTest] » au journal.
	// savetest travel : idem puis recharge vraiment la carte depuis le fichier SelvaTest et vérifie.
	// savetest coop   : donne des affaires à chaque invité connecté, sauvegarde SelvaCoop, recharge et vérifie
	//                   que chacun retrouve les siennes à sa reconnexion.
	UWorld* World = GetWorld();
	AController* Controller = Caller->GetController();
	ASelvaPlayerState* PS = Controller ? Controller->GetPlayerState<ASelvaPlayerState>() : nullptr;
	USelvaInventoryComponent* Inventory = Caller->GetInventory();
	USelvaSurvivalComponent* Survival = Caller->FindComponentByClass<USelvaSurvivalComponent>();
	ASelvaGameState* GS = World ? World->GetGameState<ASelvaGameState>() : nullptr;
	if (!World || !PS || !Inventory || !Survival || !GS)
	{
		UE_LOG(LogSelva, Warning, TEXT("[SaveTest] impossible : joueur ou partie incomplets"));
		return;
	}
	int32 Fails = 0;
	auto Check = [&Fails](bool bOk, const FString& What)
	{
		UE_LOG(LogSelva, Log, TEXT("[SaveTest] %s -> %s"), *What, bOk ? TEXT("OK") : TEXT("ECHEC"));
		Fails += bOk ? 0 : 1;
	};
	auto CheckDiffs = [&Check](const TArray<FString>& Diffs, const FString& What)
	{
		for (const FString& Diff : Diffs)
		{
			UE_LOG(LogSelva, Log, TEXT("[SaveTest]   écart : %s"), *Diff);
		}
		Check(Diffs.IsEmpty(), What);
	};
	auto GroundAt = [World, Caller](const FVector& Point)
	{
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaSaveTestGround), false, Caller);
		return World->LineTraceSingleByChannel(Hit, Point + FVector(0.f, 0.f, 3000.f), Point - FVector(0.f, 0.f, 3000.f), ECC_WorldStatic, Params)
			? Hit.ImpactPoint : Point;
	};

	if (Mode == TEXT("coop"))
	{
		int32 Guests = 0;
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* PC = It->Get();
			ASelvaCharacter* Guest = PC ? Cast<ASelvaCharacter>(PC->GetPawn()) : nullptr;
			ASelvaPlayerState* GuestPS = PC ? PC->GetPlayerState<ASelvaPlayerState>() : nullptr;
			if (!Guest || !GuestPS || IsHostController(PC) || !Guest->GetInventory())
			{
				continue;
			}
			++Guests;
			const FVector Spot = GroundAt(Caller->GetActorLocation() + FVector(400.f, 300.f * Guests, 0.f)) + FVector(0.f, 0.f, 100.f);
			Guest->TeleportTo(Spot, FRotator(0.f, 135.f, 0.f));
			Guest->GetInventory()->AddItem(SelvaItems::Ids::Stone, 7);
			Guest->GetInventory()->AddItem(SelvaItems::Ids::RawMeat, 2);
			GuestPS->TrySpendLogs(GuestPS->GetLogCount());
			GuestPS->AddLogs(1);
			GuestPS->bHasRestPoint = true;
			GuestPS->RestPoint = Spot + FVector(50.f, 0.f, 0.f);
			if (USelvaSurvivalComponent* GuestSurvival = Guest->FindComponentByClass<USelvaSurvivalComponent>())
			{
				GuestSurvival->RestoreFromSave(66.f, 50.f, 40.f, 90.f);
			}
			UE_LOG(LogSelva, Log, TEXT("[SaveTest] invité %s préparé : identifiant « %s »"), *GuestPS->GetPlayerName(), *GetPlayerKey(PC));
		}
		Check(Guests > 0, FString::Printf(TEXT("coop : %d invité(s) connecté(s)"), Guests));
		Inventory->AddItem(SelvaItems::Ids::Stick, 4);
		if (Guests > 0)
		{
			// Laisse le temps aux positions d'arriver, puis sauvegarde et recharge avec vérification.
			FTimerHandle Handle;
			World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				SaveGame(TEXT("SelvaCoop"), TEXT("test"));
				LoadGame(TEXT("SelvaCoop"), /*bVerify*/ true);
			}), 1.f, false);
		}
		return;
	}

	if (Mode == TEXT("portal") || Mode == TEXT("g1haut"))
	{
		// Sur une carte qui a un passage (L_Ile, L_Jungle) : affaires, survie, bûches, une construction et l'heure,
		// puis aller par le passage et retour par celui d'en face ; chaque arrivée est vérifiée (voir ApplyPortalArrival).
		// g1haut (sur L_Ile) : aller par le porche de G1, retour par la sortie haute (G1_Haut), arrivée sur le plateau.
		const bool bHaut = Mode == TEXT("g1haut");
		ASelvaCavePortal* Portal = bHaut ? ASelvaCavePortal::Find(World, TEXT("G1")) : nullptr;
		for (TActorIterator<ASelvaCavePortal> It(World); It && !Portal && !bHaut; ++It)
		{
			Portal = *It;
		}
		Check(Portal != nullptr, TEXT("passage de grotte dans la carte"));
		const FVector Origin = Caller->GetActorLocation();
		USelvaStructureRecipe* Recipe = SelvaBuild::Find(TEXT("Mur"));
		ASelvaBuildSite* Site = Recipe ? ASelvaBuildSite::SpawnSite(World, Recipe, GroundAt(Origin + Caller->GetActorForwardVector() * 600.f), 0.f, Caller) : nullptr;
		if (Site)
		{
			Site->DebugDeposit(3);
		}
		Inventory->RestoreFromSave({});
		Inventory->AddItem(SelvaItems::Ids::Stone, 5);
		Inventory->AddItem(SelvaItems::Ids::RawMeat, 2);
		Inventory->AddItem(SelvaItems::Ids::Berries, 4);
		PS->TrySpendLogs(PS->GetLogCount());
		PS->AddLogs(2);
		Survival->RestoreFromSave(80.f, 55.f, 44.f, 70.f);
		PS->bHasRestPoint = true;
		PS->RestPoint = Origin + FVector(0.f, 0.f, 100.f);
		SelvaTravel::Test = SelvaTravel::FTest();
		SelvaTravel::Test.Fails = Fails;
		SelvaTravel::Test.Structures = Capture()->Structures.Num();
		SelvaTravel::Test.Hours = GS->GetTotalGameHours();
		SelvaTravel::Test.StartMap = UWorld::RemovePIEPrefix(World->GetOutermost()->GetName());
		SelvaTravel::Test.Back = bHaut ? FName(TEXT("G1_Haut")) : NAME_None;
		Check(SelvaTravel::Test.Structures > 0, FString::Printf(TEXT("départ : %d construction(s)"), SelvaTravel::Test.Structures));
		if (Portal)
		{
			SelvaTravel::Test.Stage = 1;
			Portal->Travel();
		}
		return;
	}

	if (Mode == TEXT("cave") || Mode == TEXT("cavetravel"))
	{
		// Carte de grotte (L_Grotte_G1) : chaque verrou, seuil et barricade change d'état, capture, retour à
		// l'état d'origine, restauration, comparaison ; puis vrai rechargement (« cavetravel »).
		TArray<ASelvaGate*> Gates;
		TArray<ASelvaCaveThreshold*> Thresholds;
		TArray<ASelvaBarricadeSocket*> Barricades;
		CollectActors(World, Gates, false);
		CollectActors(World, Thresholds, false);
		CollectActors(World, Barricades, false);
		Check(Gates.Num() + Thresholds.Num() + Barricades.Num() > 0,
			FString::Printf(TEXT("grotte : %d verrou(s), %d seuil(s), %d barricade(s)"), Gates.Num(), Thresholds.Num(), Barricades.Num()));
		for (ASelvaGate* Gate : Gates) { Gate->SetOpen(!Gate->IsOpen()); }
		for (ASelvaCaveThreshold* Threshold : Thresholds) { Threshold->SetLifted(!Threshold->IsLifted()); }
		for (ASelvaBarricadeSocket* Barricade : Barricades) { Barricade->SetBuilt(!Barricade->IsBuilt()); }
		USelvaSaveGame* CaveSave = Capture();
		Check(CaveSave->LevelActors.Num() == Gates.Num() + Thresholds.Num() + Barricades.Num(), FString::Printf(TEXT("capture : %d acteur(s) de la carte"), CaveSave->LevelActors.Num()));
		for (ASelvaGate* Gate : Gates) { Gate->SetOpen(!Gate->IsOpen()); }
		for (ASelvaCaveThreshold* Threshold : Thresholds) { Threshold->SetLifted(!Threshold->IsLifted()); }
		for (ASelvaBarricadeSocket* Barricade : Barricades) { Barricade->SetBuilt(!Barricade->IsBuilt()); }
		ApplyWorld(CaveSave);
		CheckDiffs(CompareWorld(CaveSave, Capture()), TEXT("grotte restaurée sur place"));
		Check(WriteSave(CaveSave, TEXT("SelvaCave"), TEXT("test")), TEXT("fichier SelvaCave écrit"));
		UE_LOG(LogSelva, Log, TEXT("[SaveTest] terminé : %d échec(s)"), Fails);
		if (Mode == TEXT("cavetravel"))
		{
			LoadGame(TEXT("SelvaCave"), /*bVerify*/ true);
		}
		return;
	}

	// 1. Un monde varié autour du joueur.
	const FVector Origin = Caller->GetActorLocation();
	const FVector Forward = FRotator(0.f, Caller->GetActorRotation().Yaw, 0.f).Vector();
	const FVector Right = FRotator(0.f, Caller->GetActorRotation().Yaw + 90.f, 0.f).Vector();
	GS->SetCycleSeconds(1200.f);
	GS->SkipToHour(22.5f);
	const int32 DayBefore = GS->CurrentDay;

	Inventory->RestoreFromSave({});
	Inventory->AddItem(SelvaItems::Ids::Stone, 5);
	Inventory->AddItem(SelvaItems::Ids::Stick, 3);
	Inventory->AddItem(SelvaItems::Ids::RawMeat, 2);
	Inventory->AddItem(SelvaItems::Ids::Berries, 4);
	PS->TrySpendLogs(PS->GetLogCount());
	PS->AddLogs(2);
	Survival->RestoreFromSave(80.f, 55.f, 44.f, 70.f);
	PS->bHasRestPoint = true;
	PS->RestPoint = Origin + FVector(0.f, 0.f, 100.f);

	struct FTestSite { const TCHAR* Recipe; int32 Units; };
	const FTestSite TestSites[] = { { TEXT("Couchage"), -1 }, { TEXT("Mur"), 3 }, { TEXT("RatelierBuches"), -1 }, { TEXT("Porte"), -1 }, { TEXT("FeuDeCamp"), -1 }, { TEXT("Abri"), 2 } };
	int32 SiteIndex = 0;
	ASelvaBuildSite* FireSite = nullptr;
	for (const FTestSite& Test : TestSites)
	{
		USelvaStructureRecipe* Recipe = SelvaBuild::Find(Test.Recipe);
		const FVector Spot = GroundAt(Origin + Forward * (900.f + (SiteIndex / 3) * 600.f) + Right * ((SiteIndex % 3) - 1) * 600.f);
		++SiteIndex;
		ASelvaBuildSite* Site = Recipe ? ASelvaBuildSite::SpawnSite(World, Recipe, Spot, Caller->GetActorRotation().Yaw + 15.f * SiteIndex, Caller) : nullptr;
		Check(Site != nullptr, FString::Printf(TEXT("chantier %s posé"), Test.Recipe));
		if (!Site)
		{
			continue;
		}
		Site->Tags.Add(TEXT("SelvaSaveTest"));
		Site->DebugDeposit(Test.Units);
		if (Site->GetActiveFunction() == ESelvaStructureFunction::Storage)
		{
			for (int32 i = 0; i < 4; ++i) { Site->StoreUnit(); }
		}
		if (Site->GetActiveFunction() == ESelvaStructureFunction::Door)
		{
			Site->ToggleDoor();
		}
		if (Site->GetActiveFunction() == ESelvaStructureFunction::Fire && Site->GetCampfire())
		{
			Site->GetCampfire()->ServerAddFuel(120.f);
			Site->GetCampfire()->ServerPlaceItem(SelvaItems::Ids::RawMeat);
			Site->GetCampfire()->ServerLight();
			FireSite = Site;
		}
	}
	const float Now = World->GetTimeSeconds();
	if (ASelvaItemPickup* Meat = ASelvaItemPickup::SpawnPickup(World, SelvaItems::Ids::RawMeat, 1, Origin + Right * 250.f, 30.f))
	{
		Meat->SpoilAt = Now + 500.f;
	}
	ASelvaItemPickup::SpawnPickup(World, SelvaItems::Ids::Stone, 3, Origin - Right * 250.f, 0.f);
	TArray<FSelvaItemStack> BagContents;
	BagContents.Add({ SelvaItems::Ids::Stick, 2, 0.f });
	BagContents.Add({ SelvaItems::Ids::RawMeat, 1, Now + 300.f });
	ASelvaItemBag::SpawnBag(World, MoveTemp(BagContents), Origin - Forward * 300.f, TEXT("Testeur"));
	FActorSpawnParameters LogParams;
	LogParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	World->SpawnActor<ASelvaLog>(ASelvaLog::StaticClass(), GroundAt(Origin - Forward * 200.f + Right * 100.f) + FVector(0.f, 0.f, 20.f), FRotator(0.f, 40.f, 0.f), LogParams);

	// Deux arbres de la carte : l'un entamé, l'autre abattu (en pleine chute au moment de la capture).
	TArray<ASelvaTree*> Trees;
	CollectActors(World, Trees, false);
	Trees.RemoveAll([](const ASelvaTree* T) { return !T->IsNetStartupActor() || T->IsFelled() || T->GetHealth() < T->GetMaxHealth(); });
	Trees.Sort([Origin](const ASelvaTree& A, const ASelvaTree& B) { return FVector::DistSquared(A.GetActorLocation(), Origin) < FVector::DistSquared(B.GetActorLocation(), Origin); });
	FName ChoppedTree, FelledTree;
	if (Trees.Num() >= 2)
	{
		Trees[0]->ApplyChop(30.f, Origin);
		ChoppedTree = Trees[0]->GetFName();
		Trees[1]->ApplyChop(100000.f, Origin);
		FelledTree = Trees[1]->GetFName();
	}
	Check(Trees.Num() >= 2, FString::Printf(TEXT("arbres de la carte trouvés (%d)"), Trees.Num()));

	// 2. Capture.
	USelvaSaveGame* Saved = Capture();
	const FSelvaSavedPlayer* HostRecord = Saved->Players.FindByPredicate([](const FSelvaSavedPlayer& P) { return P.bHost; });
	Check(Saved->Structures.Num() >= SiteIndex, FString::Printf(TEXT("capture : %d construction(s)"), Saved->Structures.Num()));
	Check(Saved->FelledTrees.Contains(FelledTree), TEXT("capture : arbre en chute compté abattu"));
	Check(Saved->DamagedTrees.ContainsByPredicate([&](const FSelvaSavedTree& T) { return T.Name == ChoppedTree && FMath::IsNearlyEqual(T.Health, 70.f, 0.5f); }),
		TEXT("capture : arbre entamé (vie 70)"));
	Check(Saved->Logs.Num() >= 4, FString::Printf(TEXT("capture : %d bûche(s) au sol (dont celles de l'arbre en chute)"), Saved->Logs.Num()));
	Check(Saved->Bags.Num() >= 1 && Saved->Pickups.Num() >= 2, FString::Printf(TEXT("capture : %d objet(s), %d sac(s)"), Saved->Pickups.Num(), Saved->Bags.Num()));
	Check(HostRecord && HostRecord->CarriedLogs == 2 && HostRecord->bHasRestPoint && HostRecord->Inventory.Num() >= 4,
		FString::Printf(TEXT("capture : hôte (%s)"), HostRecord ? *StacksText(HostRecord->Inventory) : TEXT("absent")));
	const FSelvaSavedStack* Meat = HostRecord ? HostRecord->Inventory.FindByPredicate([](const FSelvaSavedStack& S) { return S.ItemId == SelvaItems::Ids::RawMeat; }) : nullptr;
	Check(Meat && Meat->SpoilIn > 1000.f && Meat->SpoilIn <= 1200.5f, FString::Printf(TEXT("capture : viande crue pourrit dans %.0f s (cycle 1200 s)"), Meat ? Meat->SpoilIn : -1.f));
	Check(Saved->Day == DayBefore && FMath::IsNearlyEqual(Saved->TimeOfDay, 22.5f, 0.05f), FString::Printf(TEXT("capture : jour %d à %.2f h"), Saved->Day, Saved->TimeOfDay));
	const float FuelBefore = FireSite && FireSite->GetCampfire() ? FireSite->GetCampfire()->GetFuelRemaining() : -1.f;
	Check(FireSite && FireSite->GetCampfire()->IsLit() && FireSite->GetCampfire()->GetSlots().Num() == 1,
		FString::Printf(TEXT("feu de camp allumé avec une viande (%.0f s de bois)"), FuelBefore));

	// 3. Aller-retour en mémoire, puis en fichier.
	TArray<uint8> Bytes;
	const bool bWritten = UGameplayStatics::SaveGameToMemory(Saved, Bytes);
	USelvaSaveGame* FromMemory = Cast<USelvaSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
	Check(bWritten && FromMemory, FString::Printf(TEXT("sérialisation : %d octets"), Bytes.Num()));
	CheckDiffs(CompareWorld(Saved, FromMemory), TEXT("aller-retour en mémoire : monde identique"));
	const FSelvaSavedPlayer* HostFromMemory = FromMemory ? FromMemory->Players.FindByPredicate([](const FSelvaSavedPlayer& P) { return P.bHost; }) : nullptr;
	CheckDiffs(HostRecord && HostFromMemory ? ComparePlayer(*HostRecord, *HostFromMemory) : TArray<FString>{ TEXT("hôte absent") }, TEXT("aller-retour en mémoire : hôte identique"));

	Check(WriteSave(Saved, TEXT("SelvaTest"), TEXT("test")), TEXT("fichier SelvaTest écrit"));
	TArray<FSelvaSaveSlotInfo> Slots;
	GetSaveSlots(Slots);
	Check(Slots.ContainsByPredicate([](const FSelvaSaveSlotInfo& S) { return S.SlotName == TEXT("SelvaTest"); }), TEXT("SelvaTest dans la liste des emplacements"));
	USelvaSaveGame* FromFile = LoadSaveFile(TEXT("SelvaTest"));
	CheckDiffs(CompareWorld(Saved, FromFile), TEXT("relu depuis le fichier : monde identique"));
	Check(SanitizeSlotName(TEXT("Ma partie/1!")) == TEXT("Mapartie1") && BaseSlot(TEXT("Partie3_auto")) == TEXT("Partie3"), TEXT("noms d'emplacement"));

	// 4. On dérange tout : constructions détruites, inventaire vidé, autre heure, objets en plus.
	TArray<ASelvaBuildSite*> Sites;
	CollectActors(World, Sites, false);
	for (ASelvaBuildSite* Site : Sites)
	{
		if (Site->ActorHasTag(TEXT("SelvaSaveTest")))
		{
			Site->Destroy();
		}
	}
	Inventory->RestoreFromSave({});
	PS->TrySpendLogs(PS->GetLogCount());
	Survival->ResetStats();
	PS->bHasRestPoint = false;
	GS->SetCycleSeconds(2400.f);
	GS->SkipToHour(10.f);
	ASelvaItemPickup::SpawnPickup(World, SelvaItems::Ids::Stone, 9, Origin + Forward * 150.f, 0.f);
	Caller->TeleportTo(Origin + Forward * 400.f, Caller->GetActorRotation());

	// 5. Restauration sur place, puis comparaison.
	ApplyWorld(FromFile);
	const FSelvaSavedPlayer* HostFromFile = FromFile ? FromFile->Players.FindByPredicate([](const FSelvaSavedPlayer& P) { return P.bHost; }) : nullptr;
	if (HostFromFile)
	{
		ApplyPlayer(Controller, *HostFromFile);
	}
	USelvaSaveGame* After = Capture();
	CheckDiffs(CompareWorld(Saved, After), TEXT("restauration sur place : monde identique"));
	const FSelvaSavedPlayer* HostAfter = After->Players.FindByPredicate([](const FSelvaSavedPlayer& P) { return P.bHost; });
	CheckDiffs(HostRecord && HostAfter ? ComparePlayer(*HostRecord, *HostAfter) : TArray<FString>{ TEXT("hôte absent") }, TEXT("restauration sur place : hôte identique"));
	Check(GS->CurrentDay == DayBefore && GS->IsNight(), FString::Printf(TEXT("horloge restaurée : %s"), *GS->GetClockText()));
	Check(!Trees.IsValidIndex(1) || !IsValid(Trees[1]) || Trees[1]->IsActorBeingDestroyed(), TEXT("arbre abattu retiré de la carte"));
	{
		const USelvaCampfireComponent* Fire = nullptr;
		TArray<ASelvaBuildSite*> NewSites;
		CollectActors(World, NewSites, false);
		for (const ASelvaBuildSite* Site : NewSites)
		{
			if (Site->GetActiveFunction() == ESelvaStructureFunction::Fire && Site->GetCampfire())
			{
				Fire = Site->GetCampfire();
			}
		}
		Check(Fire && Fire->IsLit() && Fire->GetSlots().Num() == 1 && Fire->GetSlots()[0].ItemId == SelvaItems::Ids::RawMeat
			&& FMath::IsNearlyEqual(Fire->GetFuelRemaining(), FuelBefore, 1.f),
			FString::Printf(TEXT("feu de camp restauré : allumé %d, %d morceau(x), %.0f s de bois"), Fire && Fire->IsLit(), Fire ? Fire->GetSlots().Num() : -1, Fire ? Fire->GetFuelRemaining() : -1.f));
	}

	UE_LOG(LogSelva, Log, TEXT("[SaveTest] terminé : %d échec(s)"), Fails);

	if (Mode == TEXT("travel"))
	{
		// Vrai rechargement : carte neuve, puis vérification automatique (voir ApplyPendingLoad).
		LoadGame(TEXT("SelvaTest"), /*bVerify*/ true);
	}
}
