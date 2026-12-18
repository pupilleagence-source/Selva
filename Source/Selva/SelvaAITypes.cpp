// Selva - types communs de l'IA ennemie.

#include "SelvaAITypes.h"
#include "SelvaDownedComponent.h"

#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "Perception/AISense_Hearing.h"
#include "SelvaCharacter.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaWildlifeSubsystem.h"

UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaAI_State_Idle, "Selva.AI.State.Idle", "Ennemi à l'arrêt (geste d'ancienne vie)");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaAI_State_Wander, "Selva.AI.State.Wander", "Ennemi qui rôde");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaAI_State_Alert, "Selva.AI.State.Alert", "Ennemi qui vient de repérer une cible et crie");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaAI_State_Hunt, "Selva.AI.State.Hunt", "Ennemi qui chasse");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaAI_State_Search, "Selva.AI.State.Search", "Ennemi qui cherche une cible perdue");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaAI_State_Strike, "Selva.AI.State.Strike", "Ennemi qui frappe");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaAI_State_Stagger, "Selva.AI.State.Stagger", "Ennemi sonné par un coup");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaAI_State_Dead, "Selva.AI.State.Dead", "Ennemi mort");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaAI_State_Frozen, "Selva.AI.State.Frozen", "Ennemi figé (lumière ou regard)");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaAI_State_Lured, "Selva.AI.State.Lured", "Ennemi attiré par une lampe");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaAI_State_Recoil, "Selva.AI.State.Recoil", "Ennemi qui recule devant une torche");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaAI_State_Prowl, "Selva.AI.State.Prowl", "Ennemi qui rôde au bord d'un feu");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaAI_State_Rush, "Selva.AI.State.Rush", "Souriant qui fonce");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaAI_State_Stalk, "Selva.AI.State.Stalk", "Ennemi qui observe ou encercle avec son groupe");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaAI_State_Retreat, "Selva.AI.State.Retreat", "Ennemi qui se replie avec son groupe");

UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaNoise_Footstep, "Selva.Noise.Footstep", "Bruit de pas");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaNoise_Impact, "Selva.Noise.Impact", "Coup porté (hache, arbre)");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaNoise_Cry, "Selva.Noise.Cry", "Cri d'alerte d'un mutant");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaNoise_Cough, "Selva.Noise.Cough", "Toux d'un joueur dans les spores");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_SelvaNoise_Voice, "Selva.Noise.Voice", "Voix d'un joueur au micro");

namespace SelvaAI
{
	FName NoiseName(const FGameplayTag& Tag)
	{
		return Tag.GetTagName();
	}

	void ReportNoise(AActor* Instigator, const FVector& Location, float Loudness, const FGameplayTag& Tag, float MaxRange)
	{
		if (!Instigator || !Instigator->HasAuthority())
		{
			return;
		}
		UAISense_Hearing::ReportNoiseEvent(Instigator, Location, Loudness, Instigator, MaxRange, NoiseName(Tag));
		// La faune entend aussi les coups, cris et tirs (pas les pas : ils sont émis en continu par joueur).
		if (Tag != TAG_SelvaNoise_Footstep)
		{
			if (USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(Instigator))
			{
				Wildlife->OnNoise(Instigator, Location, Loudness, MaxRange);
			}
		}
	}

	bool IsSurvivorPawn(const AActor* Actor)
	{
		// Joueur humain, ou survivant tenu par un compagnon IA (même pion ASelvaCharacter).
		const APawn* Pawn = Cast<APawn>(Actor);
		return IsValid(Pawn) && (Pawn->IsPlayerControlled() || (Pawn->IsA<ASelvaCharacter>() && Pawn->GetController() != nullptr));
	}

	bool IsLivingPlayerPawn(const AActor* Actor)
	{
		const APawn* Pawn = Cast<APawn>(Actor);
		if (!IsSurvivorPawn(Pawn))
		{
			return false;
		}
		if (const ASelvaCharacter* Character = Cast<ASelvaCharacter>(Pawn))
		{
			if (const USelvaSurvivalComponent* Survival = Character->GetSurvival())
			{
				return !Survival->IsDead();
			}
		}
		return true;
	}

	bool IsDownedPlayer(const AActor* Actor)
	{
		const USelvaDownedComponent* Downed = IsLivingPlayerPawn(Actor) ? Actor->FindComponentByClass<USelvaDownedComponent>() : nullptr;
		return Downed && Downed->IsDowned();
	}

	float GetNightAggression(const UObject* WorldContext)
	{
		const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
		AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
		if (!GameState)
		{
			return 1.f;
		}
		static const FName FunctionName(TEXT("GetNightAggressionMultiplier"));
		UFunction* Function = GameState->FindFunction(FunctionName);
		if (!Function || Function->ParmsSize != sizeof(float) || Function->NumParms != 1)
		{
			return 1.f;
		}
		float Result = 1.f;
		GameState->ProcessEvent(Function, &Result);
		return FMath::Max(1.f, Result);
	}
}
