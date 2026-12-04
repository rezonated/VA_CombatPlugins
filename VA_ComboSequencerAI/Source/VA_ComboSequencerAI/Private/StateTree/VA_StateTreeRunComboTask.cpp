// Copyright (c) 2026 Vanan Andreas.

#include "StateTree/VA_StateTreeRunComboTask.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "StateTreeAsyncExecutionContext.h"
#include "StateTreeExecutionContext.h"
#include "VA_ComboAIUtils.h"
#include "VA_ComboSequencerLog.h"
#include "VisualLogger/VisualLogger.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VA_StateTreeRunComboTask)

FVA_StateTreeRunComboTask::FVA_StateTreeRunComboTask()
{
	bShouldCallTick = false;
}

EStateTreeRunStatus FVA_StateTreeRunComboTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	UVA_ComboComponent* Combo = VA_ComboAI::FindComboComponent(Data.Actor);
	if (!Combo)
	{
		UE_VLOG(Context.GetOwner(), LogVA_ComboSequencer, Warning, TEXT("Run Combo: the actor has no VA_ComboComponent"));
		return EStateTreeRunStatus::Failed;
	}

	if (!VA_ComboAI::StartCombo(*Combo, Data.ComboAsset, Data.ComboTag, Data.Target))
	{
		return EStateTreeRunStatus::Failed;
	}

	// A run whose nodes all completed at once has already ended
	if (!Combo->IsGraphRunning())
	{
		return EStateTreeRunStatus::Succeeded;
	}

	Data.Combo = Combo;
	Data.FinishedHandle = Combo->OnComboGraphFinishedNative.AddLambda(
		[WeakContext = Context.MakeWeakExecutionContext()]()
		{
			// The lambda removes its own binding below, which frees the lambda, so it reads its captures before that
			const FStateTreeStrongExecutionContext StrongContext = WeakContext.MakeStrongExecutionContext();
			FInstanceDataType* WaitingData = StrongContext.GetInstanceDataPtr<FInstanceDataType>();
			if (!WaitingData)
			{
				return;
			}

			if (UVA_ComboComponent* FinishedCombo = WaitingData->Combo.Get())
			{
				FinishedCombo->OnComboGraphFinishedNative.Remove(WaitingData->FinishedHandle);
			}
			WaitingData->Combo.Reset();
			WaitingData->FinishedHandle.Reset();
			StrongContext.FinishTask(EStateTreeFinishTaskType::Succeeded);
		});
	return EStateTreeRunStatus::Running;
}

void FVA_StateTreeRunComboTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	// Combo is still set when the state ends before the run does. Unbound before the stop, so the run's end does not finish the task.
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (UVA_ComboComponent* Combo = Data.Combo.Get())
	{
		Combo->OnComboGraphFinishedNative.Remove(Data.FinishedHandle);
		Combo->StopGraph();
	}
	Data.Combo.Reset();
	Data.FinishedHandle.Reset();
}
