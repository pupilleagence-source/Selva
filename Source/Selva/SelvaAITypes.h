// Selva - types communs de l'IA ennemie (lot 1 : socle ; lot 2 : lumière, feu, regard).
//
// Toute l'IA tourne sur l'hôte (serveur d'écoute). Les clients ne reçoivent que :
//   - le mouvement répliqué du personnage (UCharacterMovementComponent),
//   - un état court (Gameplay Tag « Selva.AI.State.* ») pour choisir l'animation,
//   - un compteur d'attaques (pour jouer le coup), la vie et la mort.
// Voir specs/ennemis-ia-lot1.md pour l'intégration en jeu et les tests.

#pragma once

#include "CoreMinimal.h"
#include "GenericTeamAgentInterface.h"
#include "NativeGameplayTags.h"

// États courts répliqués (animation et sons côté client).
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaAI_State_Idle);    // Selva.AI.State.Idle : geste d'ancienne vie, à l'arrêt
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaAI_State_Wander);  // Selva.AI.State.Wander : rôde au pas
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaAI_State_Alert);   // Selva.AI.State.Alert : cri sec, alerte les autres
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaAI_State_Hunt);    // Selva.AI.State.Hunt : chasse en courant
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaAI_State_Search);  // Selva.AI.State.Search : va voir où la cible a disparu
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaAI_State_Strike);  // Selva.AI.State.Strike : frappe
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaAI_State_Stagger); // Selva.AI.State.Stagger : sonné par un coup
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaAI_State_Dead);    // Selva.AI.State.Dead
// Lot 2 : lumière, feu, regard.
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaAI_State_Frozen);  // Selva.AI.State.Frozen : figé (Veilleur dans le faisceau, Souriant regardé)
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaAI_State_Lured);   // Selva.AI.State.Lured : attiré par une lampe au loin
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaAI_State_Recoil);  // Selva.AI.State.Recoil : recule devant une torche
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaAI_State_Prowl);   // Selva.AI.State.Prowl : rôde au bord de la lueur d'un feu
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaAI_State_Rush);    // Selva.AI.State.Rush : Souriant qui fonce
// Lot 3 : groupes.
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaAI_State_Stalk);   // Selva.AI.State.Stalk : observe ou encercle la proie avec son groupe
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaAI_State_Retreat); // Selva.AI.State.Retreat : repli du groupe

// Bruits étiquetés envoyés à la perception (ouïe).
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaNoise_Footstep);
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaNoise_Impact);
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaNoise_Cry);
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaNoise_Cough);
SELVA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_SelvaNoise_Voice);   // voix d'un joueur au micro (lot 6)

/** Résultat d'une étape de comportement (indépendant de StateTree, utilisé aussi par le cerveau natif). */
enum class ESelvaAIStep : uint8
{
	Running,
	Succeeded,
	Failed
};

namespace SelvaAI
{
	/** Équipes : les joueurs n'ont pas d'équipe (neutres), les mutants sont tous dans la même. */
	inline const FGenericTeamId MutantTeam(1);

	/** Nom des bruits (FName attendu par la perception). */
	SELVA_API FName NoiseName(const FGameplayTag& Tag);

	/** Envoie un bruit à la perception des ennemis (serveur uniquement, ignoré ailleurs). */
	SELVA_API void ReportNoise(AActor* Instigator, const FVector& Location, float Loudness, const FGameplayTag& Tag, float MaxRange = 0.f);

	/** Un survivant : pion d'un joueur, ou personnage Selva tenu par un compagnon IA. */
	SELVA_API bool IsSurvivorPawn(const AActor* Actor);
	/** Un survivant vivant (joueur ou compagnon IA, pas mort) : proie des mutants. */
	SELVA_API bool IsLivingPlayerPawn(const AActor* Actor);
	/** Joueur vivant mais à terre (lot 4) : on le traîne, on ne le frappe plus. */
	SELVA_API bool IsDownedPlayer(const AActor* Actor);

	/**
	 * Agressivité de nuit : 1 le jour, plus la nuit (ASelvaGameState::GetNightAggressionMultiplier,
	 * lu par réflexion pour ne pas dépendre de la branche du cycle jour-nuit). 1 si absent.
	 */
	SELVA_API float GetNightAggression(const UObject* WorldContext);
}
