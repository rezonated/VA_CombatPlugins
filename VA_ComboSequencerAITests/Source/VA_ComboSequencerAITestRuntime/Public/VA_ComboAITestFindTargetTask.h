// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "StateTreeTaskBase.h"
#include "VA_ComboAITestFindTargetTask.generated.h"

class AActor;

USTRUCT()
struct VA_COMBOSEQUENCERAITESTRUNTIME_API FVA_ComboAITestFindTargetTaskInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	UPROPERTY(EditAnywhere, Category = "Output")
	TObjectPtr<AActor> Target = nullptr;
};

// Outputs a combo test character other than the context actor, a player's first, as a game's own targeting task would. The compiler rejects
// level actors in a tree's data, so the Run Combo task's Target arrives through a binding to this output. Runs until its state ends.
USTRUCT(meta = (Hidden))
struct VA_COMBOSEQUENCERAITESTRUNTIME_API FVA_ComboAITestFindTargetTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FVA_ComboAITestFindTargetTaskInstanceData;

	FVA_ComboAITestFindTargetTask() { bShouldCallTick = false; }

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};
