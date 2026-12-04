// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "StateTreeTaskBase.h"
#include "VA_ComboAITestHoldTask.generated.h"

// The StateTree compiler needs instance data on every task
USTRUCT()
struct FVA_ComboAITestHoldTaskInstanceData
{
	GENERATED_BODY()
};

// Keeps its state running until a transition leaves it. The base task's EnterState and Tick return Running.
USTRUCT(meta = (Hidden))
struct FVA_ComboAITestHoldTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FVA_ComboAITestHoldTaskInstanceData;

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
};
