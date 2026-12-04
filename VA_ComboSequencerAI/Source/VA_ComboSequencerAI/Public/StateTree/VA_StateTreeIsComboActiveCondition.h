// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "StateTreeConditionBase.h"
#include "VA_StateTreeIsComboActiveCondition.generated.h"

class AActor;

USTRUCT()
struct VA_COMBOSEQUENCERAI_API FVA_StateTreeIsComboActiveConditionInstanceData
{
	GENERATED_BODY()

	// The pawn that runs combos, or the controller that possesses it
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;
};

// Passes while the actor's VA_ComboComponent runs a combo graph, or while it runs none when bInvert is set
USTRUCT(meta = (DisplayName = "Is Combo Active", Category = "Combo"))
struct VA_COMBOSEQUENCERAI_API FVA_StateTreeIsComboActiveCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FVA_StateTreeIsComboActiveConditionInstanceData;

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	UPROPERTY(EditAnywhere, Category = "Parameter")
	bool bInvert = false;
};
