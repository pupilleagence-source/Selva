// Selva - test du lot 6 (voix) : Selva mutanttest 6.
//
// Un Couronné à 18-20 m d'un hôte immobile et muet : il n'entend rien et ne bouge pas. L'hôte
// « parle » (niveau de micro injecté) : il s'arrête pour écouter, puis charge. Ensuite un extrait de
// voix part à l'hôte, et il est rejoué après le délai (raccourci à 3 s) ; refuser ou effacer sa voix
// la retire.

#include "SelvaMutantTestLots.h"

#include "Engine/DamageEvents.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaCharacter.h"
#include "SelvaPlayerController.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaEnemyDirector.h"
#include "SelvaForestMemory.h"
#include "SelvaVoice.h"

namespace SelvaMutantTests
{
	namespace
	{
		void SetVoiceLevel(float Level)
		{
			if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("Selva.Voice.DebugLevel")))
			{
				Var->Set(Level, ECVF_SetByCode);
			}
		}
	}

	void StartLot6(ASelvaCharacter* Caller)
	{
		TSharedRef<FRun> R = MakeShared<FRun>(Caller, TEXT("6"));
		UWorld* W = Caller->GetWorld();
		struct FState { TWeakObjectPtr<ASelvaEnemyCharacter> Crowned; float StartDist = 0.f; int32 Imitations = 0; FVector Start = FVector::ZeroVector; };
		TSharedRef<FState> S = MakeShared<FState>();
		auto Voice = [R]() { return R->Host()->FindComponentByClass<USelvaVoiceActivityComponent>(); };
		auto Voices = [W]() { return USelvaStolenVoiceSubsystem::Get(W); };
		auto Dist = [R, S]() { return S->Crowned.IsValid() ? float(FVector::Dist2D(S->Crowned->GetActorLocation(), R->Host()->GetActorLocation())) : -1.f; };

		R->At(0.5f, [R, S, W, Voice, Dist]()
		{
			KillAllEnemies(W);
			SetVoiceLevel(0.f);
			USelvaStolenVoiceSubsystem::CooldownOverride = 0.f;
			if (USelvaForestMemory* Memory = USelvaForestMemory::Get(W))
			{
				Memory->Reset();
			}
			if (USelvaEnemyDirector* Director = USelvaEnemyDirector::Get(W))
			{
				Director->ForcePhase(ESelvaTensionPhase::Calm, true);
			}
			R->Check(Voice() != nullptr, TEXT("le joueur porte le composant de voix"));
			S->Crowned = SpawnOne(W, R->Host()->GetActorLocation(), TEXT("couronne"), 1800.f, 2000.f);
			R->Check(S->Crowned.IsValid(), TEXT("un Couronné apparaît à 18-20 m"));
			S->StartDist = Dist();
			S->Start = S->Crowned.IsValid() ? S->Crowned->GetActorLocation() : FVector::ZeroVector;
		});
		R->At(6.f, [R, S, Dist]()
		{
			// Il rôde au hasard : sans bruit, il ne chasse pas et ne vient pas sur le joueur.
			R->Check(S->Crowned.IsValid() && S->Crowned->GetStateTag() != TAG_SelvaAI_State_Hunt && Dist() > 800.f,
				FString::Printf(TEXT("joueur muet et immobile : le Couronné ne le trouve pas (%.1f m)"), Dist() / 100.f));
			if (S->Crowned.IsValid())
			{
				S->Crowned->SetActorLocation(S->Start, false, nullptr, ETeleportType::TeleportPhysics); // remis à sa place pour la suite
			}
			SetVoiceLevel(0.8f); // le joueur parle fort au micro
		});
		R->At(7.f, [R, W, Voice]()
		{
			R->Check(Voice()->GetHostLevel() > 0.7f, TEXT("niveau du micro reçu par l'hôte"));
			SetVoiceLevel(0.f);
		});
		R->At(10.f, [R, S, W, Dist]()
		{
			const float D = Dist();
			R->Check(D >= 0.f && D < S->StartDist - 600.f, FString::Printf(TEXT("voix au micro : le Couronné charge (%.1f m -> %.1f m)"), S->StartDist / 100.f, D / 100.f));
			const USelvaForestMemory* Memory = USelvaForestMemory::Get(W);
			R->Check(Memory && Memory->GetCounter(ESelvaForestTactic::Voice) >= 1.f, TEXT("mémoire de la forêt : la voix est comptée (témoin)"));
		});
		R->At(14.f, [R, S, W]()
		{
			// Tuer le Couronné (il doit pouvoir mourir) avant les voix volées : pas d'imitation en combat.
			if (S->Crowned.IsValid())
			{
				S->Crowned->TakeDamage(1000.f, FDamageEvent(), R->PC.Get(), R->Host());
			}
			R->Check(!S->Crowned.IsValid() || S->Crowned->IsDead(), TEXT("le Couronné peut être tué"));
			KillAllEnemies(W);
		});
		// Voix volées.
		R->At(15.f, [R, Voice, Voices]()
		{
			const uint8 Enc = USelvaVoiceActivityComponent::EncodeMuLaw(12000);
			R->Check(FMath::Abs(USelvaVoiceActivityComponent::DecodeMuLaw(Enc) - 12000) < 600, TEXT("compression loi µ fidèle"));
			Voice()->SendTestClip(2.f);
		});
		R->At(16.f, [R, S, Voice, Voices]()
		{
			R->Check(Voices()->GetClipCount(R->Host()) == 1, TEXT("extrait de 2 s reçu et gardé par l'hôte"));
			R->Check(Voices()->GetImitationCount() == 0, TEXT("pas d'imitation avant le délai"));
			S->Imitations = Voice()->GetPlayedCount();
			USelvaStolenVoiceSubsystem::CooldownOverride = 3.f;
		});
		R->At(21.f, [R, S, Voice, Voices]()
		{
			R->Check(Voices()->GetImitationCount() >= 1 && Voice()->GetPlayedCount() > S->Imitations, TEXT("délai écoulé : la voix est rejouée au joueur, spatialisée"));
			USelvaStolenVoiceSubsystem::CooldownOverride = 0.f;
			Voice()->SetConsent(false);
		});
		R->At(21.5f, [R, Voice, Voices]()
		{
			R->Check(Voices()->GetClipCount(R->Host()) == 0, TEXT("refus : ses extraits sont effacés"));
			Voice()->SendTestClip(1.5f);
		});
		R->At(22.5f, [R, Voice, Voices]()
		{
			R->Check(Voices()->GetClipCount(R->Host()) == 0, TEXT("refus : aucun nouvel extrait gardé"));
			Voice()->SetConsent(true);
		});
		R->At(23.f, [R, Voice]()
		{
			Voice()->SendTestClip(1.5f);
		});
		R->At(24.f, [R, Voice, Voices]()
		{
			R->Check(Voices()->GetClipCount(R->Host()) == 1, TEXT("accord rendu : extrait gardé"));
			Voice()->EraseMyVoice();
		});
		R->At(24.5f, [R, Voice, Voices]()
		{
			R->Check(Voices()->GetClipCount(R->Host()) == 0, TEXT("« effacer ma voix » : plus rien chez l'hôte"));
			// Écran d'accord du premier lancement.
			Voice()->ResetConsentForTest();
			ASelvaPlayerController* PC = Cast<ASelvaPlayerController>(R->PC.Get());
			R->Check(PC && Voice()->NeedsConsentPrompt() && !Voice()->IsConsenting(), TEXT("premier lancement : question posée, rien n'est gardé d'ici là"));
			if (PC)
			{
				PC->OpenConsentPrompt();
				const TArray<FSelvaSaveMenuRow>& Rows = PC->GetSaveMenuRows();
				R->Check(PC->IsConsentPrompt() && Rows.Num() == 2 && Rows[0].Action == FSelvaSaveMenuRow::EAction::VoiceAccept
					&& Rows[1].Action == FSelvaSaveMenuRow::EAction::VoiceRefuse, TEXT("écran d'accord : accepter ou refuser"));
				PC->ActivateSaveMenuRow(1);
				R->Check(!PC->IsSaveMenuOpen() && !Voice()->NeedsConsentPrompt() && !Voice()->IsConsenting()
					&& USelvaVoiceSettings::LoadOrCreate()->bConsentAsked && !USelvaVoiceSettings::LoadOrCreate()->bConsent, TEXT("refus choisi à l'écran, gardé dans les réglages"));
				// Menu Échap : la ligne « Voix volées » et « Effacer ma voix ».
				PC->OpenSaveMenu();
				const int32 Toggle = PC->GetSaveMenuRows().IndexOfByPredicate([](const FSelvaSaveMenuRow& Row) { return Row.Action == FSelvaSaveMenuRow::EAction::VoiceToggle; });
				const int32 Erase = PC->GetSaveMenuRows().IndexOfByPredicate([](const FSelvaSaveMenuRow& Row) { return Row.Action == FSelvaSaveMenuRow::EAction::VoiceErase; });
				R->Check(Toggle != INDEX_NONE && Erase != INDEX_NONE, TEXT("menu Échap : « Voix volées » et « Effacer ma voix »"));
				PC->ActivateSaveMenuRow(Toggle);
				R->Check(Voice()->IsConsenting() && USelvaVoiceSettings::LoadOrCreate()->bConsent, TEXT("menu Échap : voix volées réactivées"));
				Voice()->SendTestClip(1.5f);
			}
		});
		R->At(26.f, [R, Voice, Voices]()
		{
			R->Check(Voices()->GetClipCount(R->Host()) == 1, TEXT("accord donné au menu : extrait gardé"));
			ASelvaPlayerController* PC = Cast<ASelvaPlayerController>(R->PC.Get());
			const int32 Erase = PC ? PC->GetSaveMenuRows().IndexOfByPredicate([](const FSelvaSaveMenuRow& Row) { return Row.Action == FSelvaSaveMenuRow::EAction::VoiceErase; }) : INDEX_NONE;
			if (PC && Erase != INDEX_NONE)
			{
				PC->ActivateSaveMenuRow(Erase);
				R->Check(PC->GetSaveMenuPendingConfirm() == Erase && Voices()->GetClipCount(R->Host()) == 1, TEXT("« Effacer ma voix » demande confirmation"));
				PC->ActivateSaveMenuRow(Erase);
			}
		});
		R->At(26.5f, [R, Voices]()
		{
			R->Check(Voices()->GetClipCount(R->Host()) == 0, TEXT("« Effacer ma voix » au menu : plus rien chez l'hôte"));
			if (ASelvaPlayerController* PC = Cast<ASelvaPlayerController>(R->PC.Get()))
			{
				PC->CloseSaveMenu();
			}
		});
		R->OnEnd = [W]()
		{
			SetVoiceLevel(-1.f);
			USelvaStolenVoiceSubsystem::CooldownOverride = 0.f;
			KillAllEnemies(W);
			if (USelvaForestMemory* Memory = USelvaForestMemory::Get(W))
			{
				Memory->Reset();
			}
			if (USelvaEnemyDirector* Director = USelvaEnemyDirector::Get(W))
			{
				Director->ForcePhase(ESelvaTensionPhase::Calm, false);
			}
		};
		R->Start();
	}
}
