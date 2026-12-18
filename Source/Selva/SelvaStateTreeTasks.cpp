// Selva - tâches et conditions StateTree de l'IA ennemie.

#include "SelvaStateTreeTasks.h"

#include "AIController.h"
#include "SelvaEnemyAIController.h"
#include "StateTreeExecutionContext.h"

namespace
{
	template <typename TNode>
	ASelvaEnemyAIController* GetSelvaAI(FStateTreeExecutionContext& Context, const TNode& Node)
	{
		return Cast<ASelvaEnemyAIController>(Context.GetInstanceData(Node).AIController);
	}

	EStateTreeRunStatus ToRunStatus(ESelvaAIStep Step)
	{
		switch (Step)
		{
		case ESelvaAIStep::Succeeded: return EStateTreeRunStatus::Succeeded;
		case ESelvaAIStep::Failed: return EStateTreeRunStatus::Failed;
		default: return EStateTreeRunStatus::Running;
		}
	}
}

// --- Rôder ----------------------------------------------------------------------------------

EStateTreeRunStatus FSelvaTask_Wander::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this);
	if (!AI)
	{
		return EStateTreeRunStatus::Failed;
	}
	AI->BeginWander();
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FSelvaTask_Wander::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this);
	return AI ? ToRunStatus(AI->TickWander(DeltaTime)) : EStateTreeRunStatus::Failed;
}

void FSelvaTask_Wander::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	if (ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this))
	{
		AI->EndStep();
	}
}

// --- Chasser --------------------------------------------------------------------------------

EStateTreeRunStatus FSelvaTask_Hunt::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this);
	if (!AI)
	{
		return EStateTreeRunStatus::Failed;
	}
	AI->BeginHunt();
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FSelvaTask_Hunt::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this);
	return AI ? ToRunStatus(AI->TickHunt(DeltaTime)) : EStateTreeRunStatus::Failed;
}

void FSelvaTask_Hunt::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	if (ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this))
	{
		AI->EndStep();
	}
}

// --- Frapper --------------------------------------------------------------------------------

EStateTreeRunStatus FSelvaTask_Strike::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this);
	if (!AI)
	{
		return EStateTreeRunStatus::Failed;
	}
	AI->BeginStrike();
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FSelvaTask_Strike::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this);
	return AI ? ToRunStatus(AI->TickStrike(DeltaTime)) : EStateTreeRunStatus::Failed;
}

// --- Conditions -----------------------------------------------------------------------------

bool FSelvaCondition_HasTarget::TestCondition(FStateTreeExecutionContext& Context) const
{
	const ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this);
	return (AI && AI->HasTarget()) != bInvert;
}

bool FSelvaCondition_CanStrike::TestCondition(FStateTreeExecutionContext& Context) const
{
	const ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this);
	return (AI && AI->IsTargetInStrikeRange() && AI->IsStrikeReady()) != bInvert;
}

// --- Lot 2 : figé, Souriant, regard, faisceau, feu --------------------------------------------

EStateTreeRunStatus FSelvaTask_Freeze::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this);
	if (!AI)
	{
		return EStateTreeRunStatus::Failed;
	}
	AI->BeginFreeze();
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FSelvaTask_Freeze::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this);
	return AI ? ToRunStatus(AI->TickFreeze(DeltaTime)) : EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FSelvaTask_Smiler::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this);
	if (!AI)
	{
		return EStateTreeRunStatus::Failed;
	}
	AI->BeginSmiler();
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FSelvaTask_Smiler::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this);
	return AI ? ToRunStatus(AI->TickSmiler(DeltaTime)) : EStateTreeRunStatus::Failed;
}

void FSelvaTask_Smiler::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	if (ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this))
	{
		AI->EndStep();
	}
}

bool FSelvaCondition_IsWatchedByPlayer::TestCondition(FStateTreeExecutionContext& Context) const
{
	const ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this);
	return (AI && AI->IsWatchedByPlayer()) != bInvert;
}

bool FSelvaCondition_IsInBeam::TestCondition(FStateTreeExecutionContext& Context) const
{
	const ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this);
	return (AI && AI->IsInLightBeam()) != bInvert;
}

bool FSelvaCondition_TargetNearFire::TestCondition(FStateTreeExecutionContext& Context) const
{
	const ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this);
	return (AI && AI->IsTargetInFireRefuge()) != bInvert;
}

// --- Lot 3 : groupe ------------------------------------------------------------------------

EStateTreeRunStatus FSelvaTask_SquadOrder::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this);
	return AI ? ToRunStatus(AI->TickSquadOrder(DeltaTime)) : EStateTreeRunStatus::Failed;
}

void FSelvaTask_SquadOrder::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	if (ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this))
	{
		AI->EndStep();
	}
}

bool FSelvaCondition_HasSquadOrder::TestCondition(FStateTreeExecutionContext& Context) const
{
	const ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this);
	return (AI && AI->HasSquadHoldOrder()) != bInvert;
}

bool FSelvaCondition_SquadRoleIs::TestCondition(FStateTreeExecutionContext& Context) const
{
	const ASelvaEnemyAIController* AI = GetSelvaAI(Context, *this);
	return (AI && AI->GetSquadRole() == Role) != bInvert;
}
