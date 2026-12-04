// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTDecorator.h"
#include "VA_BTDecorator_IsComboActive.generated.h"

// Passes while the controlled pawn's VA_ComboComponent runs a combo graph. While it is relevant it listens to the component it found when it
// became relevant, and with an observer abort mode it requests a new evaluation when a run starts or ends. It does not tick.
UCLASS(meta = (DisplayName = "Is Combo Active"))
class VA_COMBOSEQUENCERAI_API UVA_BTDecorator_IsComboActive : public UBTDecorator
{
	GENERATED_BODY()

public:
	UVA_BTDecorator_IsComboActive(const FObjectInitializer& ObjectInitializer);

	virtual uint16 GetInstanceMemorySize() const override;
	virtual void InitializeMemory(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTMemoryInit::Type InitType) const override;
	virtual void CleanupMemory(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTMemoryClear::Type CleanupType) const override;

protected:
	virtual bool CalculateRawConditionValue(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) const override;
	virtual void OnBecomeRelevant(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual void OnCeaseRelevant(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;

private:
	void Recheck(UBehaviorTreeComponent& OwnerComp) const;
};
