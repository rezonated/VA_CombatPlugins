// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTTaskNode.h"
#include "VA_BTTask_SetAIChargeHold.generated.h"

class UInputAction;

// Sets how many seconds the controlled pawn's combos hold Action on its charged rules, or clears it, through
// UVA_ComboComponent::SetAIChargeHold. Succeeds at once. Fails without a combo component or an action.
UCLASS(meta = (DisplayName = "Set AI Charge Hold"))
class VA_COMBOSEQUENCERAI_API UVA_BTTask_SetAIChargeHold : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UVA_BTTask_SetAIChargeHold(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(EditAnywhere, Category = "Combo")
	TObjectPtr<const UInputAction> Action = nullptr;

	UPROPERTY(EditAnywhere, Category = "Combo", meta = (ClampMin = "0", Units = "s", EditCondition = "!bClear"))
	float Seconds = 0.f;

	// Clears Action's hold, so the combos take the node's rules in order again
	UPROPERTY(EditAnywhere, Category = "Combo")
	bool bClear = false;

	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual FString GetStaticDescription() const override;
};
