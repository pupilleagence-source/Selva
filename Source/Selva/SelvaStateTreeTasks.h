// Selva - tâches et conditions StateTree de l'IA ennemie (lot 1).
//
// Elles appellent les étapes de ASelvaEnemyAIController (les mêmes que le cerveau natif).
// StateTree minimal conseillé (schéma « StateTree AI Component », AIControllerClass = SelvaEnemyAIController) :
//   Racine
//     Rôder   : tâche « Selva Rôder »  ; transition vers Chasser si condition « Selva A une cible »
//     Chasser : tâche « Selva Chasser » ; Succeeded -> Frapper, Failed -> Rôder
//     Frapper : tâche « Selva Frapper » ; Completed -> Chasser
// Sans StateTree dans la fiche, le contrôleur fait exactement ce parcours en C++.
//
// Lot 2 : conditions « Selva Est regardé » (IsWatchedByPlayer, générique), « Selva Dans le faisceau »,
// « Selva Cible près du feu » ; tâches « Selva Figé » et « Selva Souriant ». Les réactions à la lampe,
// à la torche et au feu sont déjà dans les tâches Rôder et Chasser.

#pragma once

#include "CoreMinimal.h"
#include "Conditions/StateTreeAIConditionBase.h"
#include "Tasks/StateTreeAITask.h"
#include "SelvaSquad.h"
#include "SelvaStateTreeTasks.generated.h"

class AAIController;

USTRUCT()
struct FSelvaStateTreeAIInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Context)
	TObjectPtr<AAIController> AIController = nullptr;
};

/** Rôde au pas autour du point d'apparition, avec des pauses. Ne se termine jamais seule. */
USTRUCT(meta = (DisplayName = "Selva Rôder", Category = "Selva|IA"))
struct SELVA_API FSelvaTask_Wander : public FStateTreeAIActionTaskBase
{
	GENERATED_BODY()
	using FInstanceDataType = FSelvaStateTreeAIInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

/** Cri d'alerte au premier repérage, puis chasse. Succeeded : à portée et prêt à frapper ; Failed : cible perdue. */
USTRUCT(meta = (DisplayName = "Selva Chasser", Category = "Selva|IA"))
struct SELVA_API FSelvaTask_Hunt : public FStateTreeAIActionTaskBase
{
	GENERATED_BODY()
	using FInstanceDataType = FSelvaStateTreeAIInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

/** Un coup : élan, impact (si la cible est encore à portée et devant), retour. */
USTRUCT(meta = (DisplayName = "Selva Frapper", Category = "Selva|IA"))
struct SELVA_API FSelvaTask_Strike : public FStateTreeAIActionTaskBase
{
	GENERATED_BODY()
	using FInstanceDataType = FSelvaStateTreeAIInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
};

/** Vrai si l'ennemi connaît une cible (vue, entendue, ou signalée par un autre). */
USTRUCT(meta = (DisplayName = "Selva A une cible", Category = "Selva|IA"))
struct SELVA_API FSelvaCondition_HasTarget : public FStateTreeAIConditionBase
{
	GENERATED_BODY()
	using FInstanceDataType = FSelvaStateTreeAIInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bInvert = false;
};

/** Vrai si la cible est vue, à portée de coup et le délai entre deux coups écoulé. */
USTRUCT(meta = (DisplayName = "Selva Peut frapper", Category = "Selva|IA"))
struct SELVA_API FSelvaCondition_CanStrike : public FStateTreeAIConditionBase
{
	GENERATED_BODY()
	using FInstanceDataType = FSelvaStateTreeAIInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bInvert = false;
};

/** Reste figé (état Frozen). À combiner avec une condition (faisceau, regard) pour en sortir. */
USTRUCT(meta = (DisplayName = "Selva Figé", Category = "Selva|IA"))
struct SELVA_API FSelvaTask_Freeze : public FStateTreeAIActionTaskBase
{
	GENERATED_BODY()
	using FInstanceDataType = FSelvaStateTreeAIInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
};

/** Souriant : figé sous le regard, fonce vers le joueur marqué le plus proche sinon. Ne finit jamais. */
USTRUCT(meta = (DisplayName = "Selva Souriant", Category = "Selva|IA"))
struct SELVA_API FSelvaTask_Smiler : public FStateTreeAIActionTaskBase
{
	GENERATED_BODY()
	using FInstanceDataType = FSelvaStateTreeAIInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

/** Vrai si un joueur regarde ce mutant (champ de la caméra + trace, validé par l'hôte). */
USTRUCT(meta = (DisplayName = "Selva Est regardé", Category = "Selva|IA"))
struct SELVA_API FSelvaCondition_IsWatchedByPlayer : public FStateTreeAIConditionBase
{
	GENERATED_BODY()
	using FInstanceDataType = FSelvaStateTreeAIInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bInvert = false;
};

/** Vrai si le mutant est pris dans le faisceau d'une lampe. */
USTRUCT(meta = (DisplayName = "Selva Dans le faisceau", Category = "Selva|IA"))
struct SELVA_API FSelvaCondition_IsInBeam : public FStateTreeAIConditionBase
{
	GENERATED_BODY()
	using FInstanceDataType = FSelvaStateTreeAIInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bInvert = false;
};

/** Vrai si la cible se tient dans la lueur d'un feu de camp que ce type n'ose pas franchir. */
USTRUCT(meta = (DisplayName = "Selva Cible près du feu", Category = "Selva|IA"))
struct SELVA_API FSelvaCondition_TargetNearFire : public FStateTreeAIConditionBase
{
	GENERATED_BODY()
	using FInstanceDataType = FSelvaStateTreeAIInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bInvert = false;
};

/** Suit l'ordre du groupe (observer, encercler, se replier). Succeeded quand le groupe passe à l'attaque ou rôde. */
USTRUCT(meta = (DisplayName = "Selva Ordre du groupe", Category = "Selva|IA"))
struct SELVA_API FSelvaTask_SquadOrder : public FStateTreeAIActionTaskBase
{
	GENERATED_BODY()
	using FInstanceDataType = FSelvaStateTreeAIInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

/** Vrai si le groupe demande de tenir sa place (observer, encercler, se replier). */
USTRUCT(meta = (DisplayName = "Selva Ordre de groupe en cours", Category = "Selva|IA"))
struct SELVA_API FSelvaCondition_HasSquadOrder : public FStateTreeAIConditionBase
{
	GENERATED_BODY()
	using FInstanceDataType = FSelvaStateTreeAIInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bInvert = false;
};

/** Vrai si ce mutant tient ce rôle dans son groupe. */
USTRUCT(meta = (DisplayName = "Selva Rôle de groupe", Category = "Selva|IA"))
struct SELVA_API FSelvaCondition_SquadRoleIs : public FStateTreeAIConditionBase
{
	GENERATED_BODY()
	using FInstanceDataType = FSelvaStateTreeAIInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	UPROPERTY(EditAnywhere, Category = Parameter)
	ESelvaSquadRole Role = ESelvaSquadRole::Leader;

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bInvert = false;
};
