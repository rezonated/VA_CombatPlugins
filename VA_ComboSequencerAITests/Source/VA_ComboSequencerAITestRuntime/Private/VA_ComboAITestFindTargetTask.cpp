// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboAITestFindTargetTask.h"

#include "EngineUtils.h"
#include "StateTreeExecutionContext.h"
#include "VA_ComboTestCharacter.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VA_ComboAITestFindTargetTask)

EStateTreeRunStatus FVA_ComboAITestFindTargetTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.Target = nullptr;
	if (const UWorld* World = Data.Actor ? Data.Actor->GetWorld() : nullptr)
	{
		for (TActorIterator<AVA_ComboTestCharacter> It(World); It; ++It)
		{
			if (*It == Data.Actor)
			{
				continue;
			}
			if (It->IsPlayerControlled())
			{
				Data.Target = *It;
				break;
			}
			if (!Data.Target)
			{
				Data.Target = *It;
			}
		}
	}
	return Data.Target ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
}
