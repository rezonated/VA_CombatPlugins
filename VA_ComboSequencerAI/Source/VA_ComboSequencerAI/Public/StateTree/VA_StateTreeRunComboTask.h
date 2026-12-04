// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "StateTreeTaskBase.h"
#include "VA_StateTreeRunComboTask.generated.h"

class AActor;
class UVA_ComboComponent;
class UVA_GraphAsset;

USTRUCT()
struct VA_COMBOSEQUENCERAI_API FVA_StateTreeRunComboTaskInstanceData
{
	GENERATED_BODY()

	// The pawn that runs the combo, or the controller that possesses it
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	// The graph to run. When empty, the first registered combo asset with ComboTag runs.
	UPROPERTY(EditAnywhere, Category = "Parameter")
	TObjectPtr<UVA_GraphAsset> ComboAsset = nullptr;

	UPROPERTY(EditAnywhere, Category = "Parameter")
	FGameplayTag ComboTag;

	// Becomes the combo's current target when set
	UPROPERTY(EditAnywhere, Category = "Parameter")
	TObjectPtr<AActor> Target = nullptr;

	// The component whose run the task waits for, and the binding to the run's end
	TWeakObjectPtr<UVA_ComboComponent> Combo;
	FDelegateHandle FinishedHandle;
};

// Starts a combo graph on the actor's VA_ComboComponent and succeeds when the run ends. Fails when no run starts. Leaving the state before
// the run ends stops the graph. AI runs combos on authority, so the tree runs there.
USTRUCT(meta = (DisplayName = "Run Combo", Category = "Combo"))
struct VA_COMBOSEQUENCERAI_API FVA_StateTreeRunComboTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FVA_StateTreeRunComboTaskInstanceData;

	FVA_StateTreeRunComboTask();

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};
