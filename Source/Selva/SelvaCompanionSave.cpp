// Selva - sauvegarde des compagnons IA (partie de USelvaCompanionSubsystem).
//
// Chaque compagnon est sauvé comme un joueur (FSelvaSavedPlayer : position, survie, sac, bûches à
// bras, gilet et essence, usure des armes, objet en main) avec son survivant et son ordre. Au
// chargement (ou à l'arrivée par un passage de grotte), il réapparaît avec tout cela ; si un humain
// tient déjà ce survivant, l'humain reçoit ses affaires. Un joueur qui revient dans une partie
// chargée et prend la place d'un compagnon retrouve sa fiche et reçoit en plus ce que portait le
// compagnon (USelvaCompanionSubsystem::TakeOverCompanion).
//
// Test : « Selva companion savetest » (voir StartSaveTest).

#include "SelvaCompanionSubsystem.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"
#include "Selva.h"
#include "SelvaCharacter.h"
#include "SelvaCombatComponent.h"
#include "SelvaCompanionAIController.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaLog.h"
#include "SelvaPlayerState.h"
#include "SelvaSaveGame.h"
#include "SelvaSaveSubsystem.h"
#include "SelvaSurvivalComponent.h"

namespace SelvaCompanionSave
{
	/** Test « companion savetest » : survit au rechargement de la carte. */
	struct FTest
	{
		int32 Stage = 0;
		int32 Passed = 0;
		int32 Failed = 0;
		TArray<FSelvaSavedCompanion> Expected;
	};
	static FTest SaveTest;

	static const TCHAR* SaveTestSlot = TEXT("SelvaCompanions");

	void SaveTestCheck(bool bOk, const FString& What)
	{
		UE_LOG(LogSelva, Log, TEXT("[Test] companion savetest %s : %s"), bOk ? TEXT("OK") : TEXT("ÉCHEC"), *What);
		(bOk ? SaveTest.Passed : SaveTest.Failed) += 1;
	}

	APlayerController* FindHostController(const UWorld* World)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (It->Get() && It->Get()->IsLocalController() && It->Get()->GetPawn())
			{
				return It->Get();
			}
		}
		return nullptr;
	}

	APlayerController* FindHumanHolding(const UWorld* World, FName SurvivorId)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* PC = It->Get();
			const ASelvaPlayerState* PS = PC ? PC->GetPlayerState<ASelvaPlayerState>() : nullptr;
			if (PS && PC->GetPawn() && PS->GetSurvivorId() == SurvivorId)
			{
				return PC;
			}
		}
		return nullptr;
	}
}

void USelvaCompanionSubsystem::CaptureForSave(const USelvaSaveSubsystem& SaveSystem, TArray<FSelvaSavedCompanion>& Out) const
{
	TArray<ASelvaCompanionAIController*> Companions;
	GetCompanions(Companions);
	for (ASelvaCompanionAIController* Companion : Companions)
	{
		if (!Companion || !Companion->GetCharacter() || Companion->GetSurvivorId().IsNone())
		{
			continue;
		}
		FSelvaSavedCompanion& Saved = Out.AddDefaulted_GetRef();
		Saved.SurvivorId = Companion->GetSurvivorId();
		Saved.Body = SaveSystem.CapturePlayer(Companion);
		Saved.Body.bHost = false; // son contrôleur, local sur l'hôte, passerait pour l'hôte
		Saved.Body.PlayerKey.Reset();
		Saved.Body.PlayerName = Saved.SurvivorId.ToString();
		Saved.Order = static_cast<uint8>(Companion->GetOrder());
		Saved.OrderPoint = Companion->GetOrderPoint();
	}
}

void USelvaCompanionSubsystem::RestoreFromSave(const TArray<FSelvaSavedCompanion>& Saved)
{
	UWorld* World = GetWorld();
	USelvaSaveSubsystem* SaveSystem = USelvaSaveSubsystem::Get(this);
	if (!World || World->GetNetMode() == NM_Client || !SaveSystem)
	{
		return;
	}
	const bool bKeepPositions = SaveSystem->IsKeepingPositions(); // passage de grotte : autre carte
	APlayerController* Host = SelvaCompanionSave::FindHostController(World);
	APawn* HostPawn = Host ? Host->GetPawn() : nullptr;
	for (const FSelvaSavedCompanion& Record : Saved)
	{
		if (!USelvaSurvivorProfile::GetBuiltIn(Record.SurvivorId))
		{
			continue;
		}
		// Un humain incarne déjà ce survivant : il reçoit ses affaires.
		if (APlayerController* Human = SelvaCompanionSave::FindHumanHolding(World, Record.SurvivorId))
		{
			SaveSystem->GiveBelongings(Human, Record.Body);
			continue;
		}
		ASelvaCompanionAIController* Companion = FindCompanion(Record.SurvivorId);
		if (!Companion)
		{
			const FVector Near = Record.Body.Location;
			Companion = SpawnCompanion(Record.SurvivorId, !bKeepPositions && Record.Body.bHasPosition ? &Near : nullptr);
		}
		if (!Companion)
		{
			// Plus de place (ou personne près de qui le poser) : ses affaires vont à l'hôte plutôt que d'être perdues.
			UE_LOG(LogSelva, Warning, TEXT("[Compagnon] %s ne peut pas réapparaître"), *Record.SurvivorId.ToString());
			if (Host)
			{
				SaveSystem->GiveBelongings(Host, Record.Body);
			}
			continue;
		}
		SaveSystem->ApplyPlayer(Companion, Record.Body);

		// L'ordre : les points n'ont de sens que sur la même carte ; un plan n'est pas retrouvé (Libre aide aux plans).
		ESelvaCompanionOrder Order = Record.Order < static_cast<uint8>(ESelvaCompanionOrder::Count)
			? static_cast<ESelvaCompanionOrder>(Record.Order) : ESelvaCompanionOrder::Follow;
		const bool bNeedsPoint = Order == ESelvaCompanionOrder::Wait || Order == ESelvaCompanionOrder::MoveTo || Order == ESelvaCompanionOrder::Gather;
		if (bKeepPositions && bNeedsPoint)
		{
			Order = ESelvaCompanionOrder::Follow;
		}
		else if (Order == ESelvaCompanionOrder::Build)
		{
			Order = ESelvaCompanionOrder::Free;
		}
		Companion->SetOrder(Order, HostPawn, Order == ESelvaCompanionOrder::Wait || !bNeedsPoint ? FVector::ZeroVector : Record.OrderPoint, nullptr);
		UE_LOG(LogSelva, Log, TEXT("[Compagnon] %s revient de la sauvegarde (%s)"), *Record.SurvivorId.ToString(), *Companion->Describe());
	}

	if (SelvaCompanionSave::SaveTest.Stage == 1)
	{
		VerifySaveTest(Saved);
	}
}

// ---------------------------------------------------------------------------------------
// Test « companion savetest »
// ---------------------------------------------------------------------------------------

void USelvaCompanionSubsystem::StartSaveTest(APawn* Caller)
{
#if !UE_BUILD_SHIPPING
	// 1. Deux compagnons (Allan, Leny) chargés d'affaires, blessés, avec un ordre chacun ; 2. sauvegarde
	//    « SelvaCompanions » et vrai rechargement de la carte ; 3. (VerifySaveTest) chacun retrouvé tel quel,
	//    puis le cas « un humain tient ce survivant » et celui d'un joueur qui revient prendre un compagnon.
	using namespace SelvaCompanionSave;
	UWorld* World = GetWorld();
	USelvaSaveSubsystem* SaveSystem = USelvaSaveSubsystem::Get(this);
	APlayerController* PC = Caller ? Cast<APlayerController>(Caller->GetController()) : nullptr;
	if (!World || !SaveSystem || !PC)
	{
		UE_LOG(LogSelva, Warning, TEXT("[Test] companion savetest : pas de joueur"));
		return;
	}
	SaveTest = FTest();
	UE_LOG(LogSelva, Log, TEXT("[Test] companion savetest : début"));
	bAutoFill = false;
	TArray<ASelvaCompanionAIController*> Existing;
	GetCompanions(Existing);
	for (ASelvaCompanionAIController* Companion : Existing)
	{
		RemoveCompanion(Companion);
	}
	const FVector Origin = Caller->GetActorLocation();
	const FVector Forward = FRotator(0.f, Caller->GetActorRotation().Yaw, 0.f).Vector();
	const FVector Right = FRotator(0.f, Caller->GetActorRotation().Yaw + 90.f, 0.f).Vector();
	const FVector AllanSpot = Origin + Forward * 500.f;
	const FVector LenySpot = Origin + Right * 500.f;
	ASelvaCompanionAIController* Allan = SpawnCompanion(TEXT("Allan"), &AllanSpot);
	ASelvaCompanionAIController* Leny = SpawnCompanion(TEXT("Leny"), &LenySpot);
	SaveTestCheck(Allan && Leny, TEXT("Allan et Leny ajoutés"));
	if (!Allan || !Leny)
	{
		return;
	}
	auto Load = [](ASelvaCompanionAIController* Companion, const TArray<FSelvaSavedStack>& Items, int32 Logs, float Health)
	{
		ASelvaCharacter* Pawn = Companion->GetCharacter();
		USelvaInventoryComponent* Inventory = Pawn->GetInventory();
		Inventory->RestoreFromSave({});
		for (const FSelvaSavedStack& Item : Items)
		{
			Inventory->AddItem(Item.ItemId, Item.Count);
		}
		ASelvaPlayerState* PS = Companion->GetSelvaPlayerState();
		PS->TrySpendLogs(PS->GetLogCount());
		PS->AddLogs(Logs);
		Pawn->GetSurvival()->RestoreFromSave(Health, 62.f, 48.f, 90.f);
	};
	Load(Allan, { { SelvaItems::Ids::Stone, 6, 0.f }, { SelvaItems::Ids::Spear, 1, 0.f }, { SelvaItems::Ids::RawMeat, 2, 0.f } }, 2, 70.f);
	Load(Leny, { { SelvaItems::Ids::Stick, 5, 0.f }, { SelvaItems::Ids::Club, 1, 0.f }, { SelvaItems::Ids::Berries, 3, 0.f } }, 1, 85.f);
	if (USelvaCombatComponent* Combat = Allan->GetCharacter()->GetCombat())
	{
		FSelvaWeaponWear Wear;
		Wear.ItemId = SelvaItems::Ids::Spear;
		Wear.Used = 3;
		Combat->RestoreWeaponWear({ Wear });
		Combat->ServerEquip(SelvaItems::Ids::Spear);
	}
	if (USelvaCombatComponent* Combat = Leny->GetCharacter()->GetCombat())
	{
		FSelvaWeaponWear Wear;
		Wear.ItemId = SelvaItems::Ids::Club;
		Wear.Used = 5;
		Combat->RestoreWeaponWear({ Wear });
	}
	Allan->SetOrder(ESelvaCompanionOrder::Wait, Caller, FVector::ZeroVector, nullptr);
	Leny->SetOrder(ESelvaCompanionOrder::MoveTo, Caller, Origin + Right * 900.f, nullptr);

	// Une seconde plus tard (le temps de se poser) : photo attendue, sauvegarde, rechargement.
	FTimerHandle Handle;
	World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		USelvaSaveSubsystem* Save = USelvaSaveSubsystem::Get(this);
		if (!Save)
		{
			return;
		}
		SaveTest.Expected.Reset();
		CaptureForSave(*Save, SaveTest.Expected);
		SaveTestCheck(SaveTest.Expected.Num() == 2, FString::Printf(TEXT("%d compagnon(s) dans la photo"), SaveTest.Expected.Num()));
		for (const FSelvaSavedCompanion& Saved : SaveTest.Expected)
		{
			UE_LOG(LogSelva, Log, TEXT("[Test] companion savetest : %s en %s, %.0f PV, %d bûche(s), en main %s, ordre %d"),
				*Saved.SurvivorId.ToString(), *Saved.Body.Location.ToCompactString(), Saved.Body.Health, Saved.Body.CarriedLogs,
				*Saved.Body.EquippedItem.ToString(), Saved.Order);
		}
		const bool bSaved = Save->SaveGame(SaveTestSlot, TEXT("test"));
		const USelvaSaveGame* File = USelvaSaveSubsystem::LoadSaveFile(SaveTestSlot);
		SaveTestCheck(bSaved && File && File->Companions.Num() == 2, FString::Printf(TEXT("fichier %s écrit avec %d compagnon(s)"), SaveTestSlot, File ? File->Companions.Num() : -1));
		SaveTest.Stage = 1;
		if (!Save->LoadGame(SaveTestSlot, /*bVerify*/ false))
		{
			SaveTestCheck(false, TEXT("rechargement lancé"));
			SaveTest.Stage = 0;
			UE_LOG(LogSelva, Log, TEXT("[Test] companion savetest terminé : %d OK, %d échec(s)"), SaveTest.Passed, SaveTest.Failed);
		}
	}), 1.f, false);
#endif
}

void USelvaCompanionSubsystem::VerifySaveTest(const TArray<FSelvaSavedCompanion>& Saved)
{
#if !UE_BUILD_SHIPPING
	using namespace SelvaCompanionSave;
	SaveTest.Stage = 0;
	UWorld* World = GetWorld();
	USelvaSaveSubsystem* SaveSystem = USelvaSaveSubsystem::Get(this);
	APlayerController* Host = FindHostController(World);
	ASelvaCharacter* HostPawn = Host ? Cast<ASelvaCharacter>(Host->GetPawn()) : nullptr;
	ASelvaPlayerState* HostPS = Host ? Host->GetPlayerState<ASelvaPlayerState>() : nullptr;
	if (!SaveSystem || !HostPawn || !HostPS)
	{
		SaveTestCheck(false, TEXT("hôte présent après rechargement"));
		UE_LOG(LogSelva, Log, TEXT("[Test] companion savetest terminé : %d OK, %d échec(s)"), SaveTest.Passed, SaveTest.Failed);
		return;
	}
	SaveTestCheck(Saved.Num() == SaveTest.Expected.Num(), FString::Printf(TEXT("rechargé : %d compagnon(s) dans le fichier"), Saved.Num()));

	// 3a. Chacun retrouvé : position, survie, sac, bûches, usure, objet en main, ordre.
	for (const FSelvaSavedCompanion& Expected : SaveTest.Expected)
	{
		ASelvaCompanionAIController* Companion = FindCompanion(Expected.SurvivorId);
		if (!Companion || !Companion->GetCharacter())
		{
			SaveTestCheck(false, FString::Printf(TEXT("%s réapparu"), *Expected.SurvivorId.ToString()));
			continue;
		}
		FSelvaSavedPlayer Actual = SaveSystem->CapturePlayer(Companion);
		TArray<FString> Diffs = USelvaSaveSubsystem::ComparePlayer(Expected.Body, Actual);
		if (static_cast<uint8>(Companion->GetOrder()) != Expected.Order)
		{
			Diffs.Add(FString::Printf(TEXT("ordre %d au lieu de %d"), static_cast<int32>(Companion->GetOrder()), Expected.Order));
		}
		if (FVector::Dist2D(Companion->GetOrderPoint(), Expected.OrderPoint) > 100.f)
		{
			Diffs.Add(FString::Printf(TEXT("point d'ordre %s au lieu de %s"), *Companion->GetOrderPoint().ToCompactString(), *Expected.OrderPoint.ToCompactString()));
		}
		for (const FString& Diff : Diffs)
		{
			UE_LOG(LogSelva, Log, TEXT("[Test] companion savetest   écart %s : %s"), *Expected.SurvivorId.ToString(), *Diff);
		}
		SaveTestCheck(Diffs.IsEmpty(), FString::Printf(TEXT("%s retrouvé (%.0f PV, %d bûche(s), %d pile(s) au sac, en main %s, usure %d)"),
			*Expected.SurvivorId.ToString(), Actual.Health, Actual.CarriedLogs, Actual.Inventory.Num(), *Actual.EquippedItem.ToString(),
			Actual.WeaponWear.Num() > 0 ? Actual.WeaponWear[0].Used : 0));
	}

	// 3b. Un humain tient le survivant d'un compagnon sauvegardé : l'humain reçoit ses affaires, pas de doublon.
	const FSelvaSavedCompanion* AllanRecord = SaveTest.Expected.FindByPredicate([](const FSelvaSavedCompanion& C) { return C.SurvivorId == TEXT("Allan"); });
	USelvaInventoryComponent* HostInventory = HostPawn->GetInventory();
	if (AllanRecord && HostInventory)
	{
		HostPS->TrySpendLogs(HostPS->GetLogCount());
		const int32 StoneBefore = HostInventory->CountOf(SelvaItems::Ids::Stone);
		const int32 SpearBefore = HostInventory->CountOf(SelvaItems::Ids::Spear);
		const int32 AxeBefore = HostInventory->CountOf(SelvaItems::Ids::Axe);
		TArray<ASelvaCompanionAIController*> Before;
		GetCompanions(Before);
		FSelvaSavedCompanion Held = *AllanRecord;
		Held.SurvivorId = HostPS->GetSurvivorId();
		RestoreFromSave({ Held });
		TArray<ASelvaCompanionAIController*> After;
		GetCompanions(After);
		SaveTestCheck(HostInventory->CountOf(SelvaItems::Ids::Stone) == StoneBefore + 6 && HostInventory->CountOf(SelvaItems::Ids::Spear) == SpearBefore + 1
			&& HostInventory->CountOf(SelvaItems::Ids::Axe) == AxeBefore && HostPS->GetLogCount() == 2 && After.Num() == Before.Num(),
			FString::Printf(TEXT("survivant tenu par l'hôte (%s) : il reçoit les affaires (pierres %d -> %d, lance %d -> %d, hache %d, %d bûche(s)), aucun compagnon en plus"),
				*Held.SurvivorId.ToString(), StoneBefore, HostInventory->CountOf(SelvaItems::Ids::Stone), SpearBefore,
				HostInventory->CountOf(SelvaItems::Ids::Spear), HostInventory->CountOf(SelvaItems::Ids::Axe), HostPS->GetLogCount()));
	}

	// 3c. Un joueur revient (fiche en attente) et prend la place d'un compagnon : sa fiche s'applique et il
	//     reçoit en plus ce que portait le compagnon.
	if (HostInventory)
	{
		const int32 StoneBefore = HostInventory->CountOf(SelvaItems::Ids::Stone);
		const int32 BerriesBefore = HostInventory->CountOf(SelvaItems::Ids::Berries);
		const int32 LogsBefore = HostPS->GetLogCount();
		FSelvaSavedPlayer Record = SaveSystem->CapturePlayer(Host);
		Record.Inventory = { { SelvaItems::Ids::Berries, 9, 0.f } };
		Record.CarriedLogs = 0;
		Record.Health = 77.f;
		const bool bAutoFillBefore = bAutoFill;
		bAutoFill = true; // ReleaseToCompanion ne remplit que si le remplissage est actif
		const bool bReleased = ReleaseToCompanion(Host);
		bAutoFill = bAutoFillBefore;
		ASelvaCompanionAIController* Holder = bReleased ? ASelvaCompanionAIController::FromPawn(HostPawn) : nullptr;
		SaveSystem->AddPendingRecord(Record);
		const bool bHadRecord = SaveSystem->HasPendingRecord(Host);
		const bool bTaken = Holder && TakeOverCompanion(Host, Holder);
		const USelvaSurvivalComponent* Survival = HostPawn->GetSurvival();
		SaveTestCheck(bReleased && bHadRecord && bTaken && Host->GetPawn() == HostPawn && !SaveSystem->HasPendingRecord(Host)
			&& HostInventory->CountOf(SelvaItems::Ids::Berries) == 9 + BerriesBefore && HostInventory->CountOf(SelvaItems::Ids::Stone) == StoneBefore
			&& HostPS->GetLogCount() == LogsBefore && Survival && FMath::Abs(Survival->GetHealth() - 77.f) < 1.f,
			FString::Printf(TEXT("retour d'un joueur sur un compagnon : fiche appliquée (%.0f PV) et affaires du compagnon gardées (baies %d -> %d, pierres %d -> %d, bûches %d -> %d)"),
				Survival ? Survival->GetHealth() : -1.f, BerriesBefore, HostInventory->CountOf(SelvaItems::Ids::Berries), StoneBefore,
				HostInventory->CountOf(SelvaItems::Ids::Stone), LogsBefore, HostPS->GetLogCount()));
	}

	UE_LOG(LogSelva, Log, TEXT("[Test] companion savetest terminé : %d OK, %d échec(s)"), SaveTest.Passed, SaveTest.Failed);
	SaveTest.Expected.Reset();
#endif
}
