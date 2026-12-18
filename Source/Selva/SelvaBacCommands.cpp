// Selva - commandes console du bac à sable (hors build final). Elles agissent sur l'hôte.
//
//   Bac aide                        : liste des commandes (journal et écran)
//   Bac ouvrir [coop]               : ouvre le bac à sable (coop : en hôte, les invités peuvent rejoindre)
//   Bac dieu [0|1]                  : aucun dégât, besoins toujours pleins (joueurs et compagnons) ; actif au lancement
//   Bac vol [0|1]                   : vol libre sans collision, Espace monte, Ctrl descend, Maj accélère
//   Bac vague [N=5] [type=greffe]   : N mutants à 15-25 m (types : greffe, veilleur, souriant, entrelacs, souche...)
//   Bac animal <espèce> [N=1]       : animaux à 8 m devant (capybara, pecari, daguet, tapir, caiman, jaguar, singe, serpent)
//   Bac zone <nom>                  : téléporte (depart, objets, construction, plans, faune, mutants)
//   Bac kit                         : armes, munitions et soins dans le sac (dans la limite du poids)
//   Bac jour | nuit | temps         : midi fixe, minuit fixe, ou reprise du cycle
//   Bac calme [0|1]                 : fige toutes les IA ennemies (Selva.AI.Freeze)
//   Bac tuer                        : tue tous les mutants
//   Bac reset                       : remet tout le contenu à neuf
//   Bac test                        : vérification automatique (résultats « [Bac] » au journal)

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Components/CapsuleComponent.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"

#include "Selva.h"
#include "SelvaBacGameMode.h"
#include "SelvaCharacter.h"
#include "SelvaEnemyArchetype.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaGameState.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"

namespace
{
	UWorld* FindBacHostWorld()
	{
		if (!GEngine)
		{
			return nullptr;
		}
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (World && (Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game) && World->GetNetMode() != NM_Client)
			{
				return World;
			}
		}
		return nullptr;
	}

	APlayerController* FindLocalPC(UWorld* World)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (It->Get() && It->Get()->IsLocalController())
			{
				return It->Get();
			}
		}
		return nullptr;
	}

	void Say(const FString& Text, const FColor& Color = FColor(255, 230, 150))
	{
		UE_LOG(LogSelva, Log, TEXT("[Bac] %s"), *Text);
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 6.f, Color, Text);
		}
	}

	bool ParseOn(const TArray<FString>& Args, int32 Index, bool bCurrent)
	{
		return Args.IsValidIndex(Index) ? FCString::Atoi(*Args[Index]) != 0 : !bCurrent;
	}

	// --- Vol libre : montée et descente au clavier (le déplacement normal ne va qu'à l'horizontale) ----
	bool bFlyTickerOn = false;
	FTSTicker::FDelegateHandle FlyTicker;

	bool TickFly(float DeltaTime)
	{
		UWorld* World = FindBacHostWorld();
		APlayerController* PC = World ? FindLocalPC(World) : nullptr;
		ACharacter* Pawn = PC ? Cast<ACharacter>(PC->GetPawn()) : nullptr;
		if (!Pawn || Pawn->GetCharacterMovement()->MovementMode != MOVE_Flying)
		{
			return true;
		}
		const bool bFast = PC->IsInputKeyDown(EKeys::LeftShift);
		Pawn->GetCharacterMovement()->MaxFlySpeed = bFast ? 4000.f : 1500.f;
		Pawn->GetCharacterMovement()->MaxAcceleration = 8000.f;
		Pawn->GetCharacterMovement()->BrakingDecelerationFlying = 6000.f;
		if (PC->IsInputKeyDown(EKeys::SpaceBar))
		{
			Pawn->AddMovementInput(FVector::UpVector, 1.f);
		}
		if (PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::C))
		{
			Pawn->AddMovementInput(FVector::UpVector, -1.f);
		}
		return true;
	}

	void SetFly(ACharacter* Pawn, bool bOn)
	{
		Pawn->GetCharacterMovement()->SetMovementMode(bOn ? MOVE_Flying : MOVE_Falling);
		Pawn->SetActorEnableCollision(!bOn);
		if (bOn && !bFlyTickerOn)
		{
			FlyTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&TickFly));
			bFlyTickerOn = true;
		}
	}

	bool ParseSpecies(const FString& Name, ESelvaAnimalSpecies& Out)
	{
		struct FAlias { const TCHAR* Name; ESelvaAnimalSpecies Species; };
		static const FAlias Aliases[] = {
			{ TEXT("capybara"), ESelvaAnimalSpecies::Capybara }, { TEXT("pecari"), ESelvaAnimalSpecies::Peccary },
			{ TEXT("daguet"), ESelvaAnimalSpecies::Deer }, { TEXT("cerf"), ESelvaAnimalSpecies::Deer },
			{ TEXT("tapir"), ESelvaAnimalSpecies::Tapir }, { TEXT("caiman"), ESelvaAnimalSpecies::Caiman },
			{ TEXT("jaguar"), ESelvaAnimalSpecies::Jaguar }, { TEXT("singe"), ESelvaAnimalSpecies::Monkey },
			{ TEXT("serpent"), ESelvaAnimalSpecies::Snake }, { TEXT("ferdelance"), ESelvaAnimalSpecies::Snake } };
		for (const FAlias& Alias : Aliases)
		{
			if (Name.Equals(Alias.Name, ESearchCase::IgnoreCase))
			{
				Out = Alias.Species;
				return true;
			}
		}
		return false;
	}

	FVector Ahead(const APawn* Pawn, float Distance)
	{
		const FRotator Yaw(0.f, Pawn->GetControlRotation().Yaw, 0.f);
		const FVector Flat = Pawn->GetActorLocation() + Yaw.Vector() * Distance;
		return FVector(Flat.X, Flat.Y, 0.f);
	}

	const TCHAR* HelpText =
		TEXT("Bac aide | Bac ouvrir [coop] | Bac dieu [0|1] | Bac vol [0|1] (Espace monte, Ctrl descend, Maj vite)\n")
		TEXT("Bac vague [N] [type] | Bac animal <espece> [N] | Bac zone depart|objets|construction|plans|faune|mutants\n")
		TEXT("Bac kit | Bac jour | Bac nuit | Bac temps | Bac calme [0|1] | Bac tuer | Bac reset | Bac test");

	void RunBac(const TArray<FString>& Args)
	{
		const FString Verb = Args.Num() > 0 ? Args[0].ToLower() : TEXT("aide");
		if (Verb == TEXT("aide") || Verb == TEXT("help"))
		{
			Say(HelpText);
			TArray<FName> Mutants;
			SelvaBac::GetMutantIds(Mutants);
			FString Types;
			for (const FName& Id : Mutants)
			{
				Types += Id.ToString() + TEXT(" ");
			}
			Say(FString::Printf(TEXT("Types de mutants : %s"), *Types));
			return;
		}
		UWorld* World = FindBacHostWorld();
		if (!World)
		{
			Say(TEXT("aucune partie hôte en cours"), FColor::Red);
			return;
		}
		APlayerController* PC = FindLocalPC(World);
		ASelvaCharacter* Pawn = PC ? Cast<ASelvaCharacter>(PC->GetPawn()) : nullptr;
		ASelvaBacGameMode* Bac = World->GetAuthGameMode<ASelvaBacGameMode>();

		if (Verb == TEXT("ouvrir") || Verb == TEXT("open"))
		{
			const bool bCoop = Args.Num() > 1 && Args[1].Equals(TEXT("coop"), ESearchCase::IgnoreCase);
			const FString URL = SelvaBac::MakeTravelURL(bCoop || World->GetNetMode() == NM_ListenServer);
			Say(FString::Printf(TEXT("ouverture du bac à sable : %s"), *URL));
			if (World->GetNetMode() == NM_ListenServer)
			{
				World->ServerTravel(URL, true); // les invités suivent
			}
			else
			{
				GEngine->SetClientTravel(World, *URL, TRAVEL_Absolute);
			}
			return;
		}
		if (Verb == TEXT("dieu") || Verb == TEXT("god"))
		{
			if (!Bac)
			{
				Say(TEXT("le mode dieu n'existe que dans le bac à sable (Bac ouvrir)"), FColor::Red);
				return;
			}
			Bac->SetGodMode(ParseOn(Args, 1, Bac->bGodMode));
			Say(Bac->bGodMode ? TEXT("mode dieu activé (aucun dégât, besoins pleins)") : TEXT("mode dieu coupé"));
			return;
		}
		if (Verb == TEXT("calme") || Verb == TEXT("freeze"))
		{
			GEngine->Exec(World, *FString::Printf(TEXT("Selva.AI.Freeze %s"), Args.Num() > 1 ? *Args[1] : TEXT("")));
			return;
		}
		if (Verb == TEXT("tuer") || Verb == TEXT("kill"))
		{
			int32 Killed = 0;
			for (TActorIterator<ASelvaEnemyCharacter> It(World); It; ++It)
			{
				UGameplayStatics::ApplyDamage(*It, 100000.f, PC, Pawn, nullptr);
				++Killed;
			}
			Say(FString::Printf(TEXT("%d mutant(s) tué(s)"), Killed));
			return;
		}
		if (Verb == TEXT("jour") || Verb == TEXT("nuit") || Verb == TEXT("temps"))
		{
			if (ASelvaGameState* GS = World->GetGameState<ASelvaGameState>())
			{
				if (Verb == TEXT("temps"))
				{
					GS->SetClockPaused(false);
					Say(TEXT("le cycle jour-nuit reprend"));
				}
				else
				{
					GS->SkipToHour(Verb == TEXT("jour") ? 12.f : 23.5f);
					GS->SetClockPaused(true);
					Say(Verb == TEXT("jour") ? TEXT("midi (heure figée)") : TEXT("nuit (heure figée)"));
				}
			}
			return;
		}
		if (Verb == TEXT("reset"))
		{
			if (!Bac)
			{
				Say(TEXT("Bac reset ne marche que dans le bac à sable"), FColor::Red);
				return;
			}
			Bac->ClearContent();
			Bac->Populate();
			Say(TEXT("contenu remis à neuf"));
			return;
		}
		if (Verb == TEXT("test"))
		{
			if (Bac)
			{
				const int32 Fails = Bac->RunSelfTest();
				Say(FString::Printf(TEXT("test terminé : %d échec(s), détails au journal"), Fails), Fails ? FColor::Red : FColor::Green);
			}
			return;
		}
		if (!Pawn)
		{
			Say(TEXT("pas de personnage hôte"), FColor::Red);
			return;
		}
		if (Verb == TEXT("vol") || Verb == TEXT("fly"))
		{
			const bool bOn = ParseOn(Args, 1, Pawn->GetCharacterMovement()->MovementMode == MOVE_Flying);
			SetFly(Pawn, bOn);
			Say(bOn ? TEXT("vol libre : Espace monte, Ctrl descend, Maj accélère") : TEXT("vol coupé"));
			return;
		}
		if (Verb == TEXT("zone") || Verb == TEXT("tp"))
		{
			FVector Target;
			if (!Bac || Args.Num() < 2 || !Bac->FindZone(Args[1], Target))
			{
				Say(TEXT("zones : depart, objets, construction, plans, faune, mutants"), FColor::Red);
				return;
			}
			Pawn->TeleportTo(Target + FVector(0.f, 0.f, Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 10.f), Pawn->GetActorRotation());
			Say(FString::Printf(TEXT("zone %s"), *Args[1]));
			return;
		}
		if (Verb == TEXT("vague") || Verb == TEXT("wave"))
		{
			const int32 Count = Args.Num() > 1 ? FMath::Clamp(FCString::Atoi(*Args[1]), 1, 20) : 5;
			const FName Type = Args.Num() > 2 ? FName(*Args[2].ToLower()) : FName(TEXT("greffe"));
			USelvaEnemyArchetype* Arch = USelvaEnemyArchetype::GetBuiltIn(Type);
			if (!Arch)
			{
				Say(FString::Printf(TEXT("type de mutant inconnu : %s (Bac aide)"), *Type.ToString()), FColor::Red);
				return;
			}
			const int32 Spawned = ASelvaEnemyCharacter::SpawnGroup(World, Pawn->GetActorLocation(), Count, Arch, 1500.f, 2500.f);
			Say(FString::Printf(TEXT("vague : %d %s à 15-25 m"), Spawned, *Type.ToString()));
			return;
		}
		if (Verb == TEXT("animal"))
		{
			ESelvaAnimalSpecies Species;
			if (Args.Num() < 2 || !ParseSpecies(Args[1], Species))
			{
				Say(TEXT("espèces : capybara, pecari, daguet, tapir, caiman, jaguar, singe, serpent"), FColor::Red);
				return;
			}
			const int32 Count = Args.Num() > 2 ? FMath::Clamp(FCString::Atoi(*Args[2]), 1, 10) : 1;
			int32 Spawned = 0;
			for (int32 i = 0; i < Count; ++i)
			{
				const FVector At = Ahead(Pawn, 800.f) + FVector(0.f, (i - (Count - 1) * 0.5f) * 250.f, 0.f);
				Spawned += ASelvaAnimal::SpawnAnimal(World, Species, At, Pawn->GetActorRotation().Yaw + 180.f) ? 1 : 0;
			}
			Say(FString::Printf(TEXT("%d %s à 8 m"), Spawned, *Args[1]));
			return;
		}
		if (Verb == TEXT("kit"))
		{
			USelvaInventoryComponent* Inventory = Pawn->GetInventory();
			struct FKit { const TCHAR* Id; int32 Count; };
			static const FKit Kit[] = {
				{ TEXT("Spear"), 1 }, { TEXT("Bow"), 1 }, { TEXT("Arrow"), 40 }, { TEXT("Famas"), 1 }, { TEXT("RifleAmmo"), 150 },
				{ TEXT("PistolAmmo"), 50 }, { TEXT("Torch"), 1 }, { TEXT("Meds"), 5 }, { TEXT("Bandage"), 5 },
				{ TEXT("CookedMeat"), 4 }, { TEXT("WaterBottle"), 2 }, { TEXT("Rope"), 3 } };
			FString Given;
			for (const FKit& Entry : Kit)
			{
				const int32 Added = Inventory ? Inventory->AddItem(FName(Entry.Id), Entry.Count) : 0;
				if (Added > 0)
				{
					Given += FString::Printf(TEXT("%s x%d  "), Entry.Id, Added);
				}
			}
			Say(FString::Printf(TEXT("kit : %s"), Given.IsEmpty() ? TEXT("rien (sac plein ?)") : *Given));
			return;
		}
		Say(FString::Printf(TEXT("commande inconnue « %s ». %s"), *Verb, HelpText), FColor::Red);
	}

	FAutoConsoleCommand BacCmd(TEXT("Bac"),
		TEXT("Bac à sable de test : Bac aide | ouvrir [coop] | dieu | vol | vague [N] [type] | animal <espece> [N] | zone <nom> | kit | jour | nuit | temps | calme | tuer | reset | test"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&RunBac));
}

#endif // !UE_BUILD_SHIPPING
