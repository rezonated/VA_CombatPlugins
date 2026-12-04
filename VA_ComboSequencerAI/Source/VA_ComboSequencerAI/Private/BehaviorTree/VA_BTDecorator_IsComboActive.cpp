// Copyright (c) 2026 Vanan Andreas.

#include "BehaviorTree/VA_BTDecorator_IsComboActive.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "VA_ComboAIUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VA_BTDecorator_IsComboActive)

namespace
{
	// Per behavior tree component: the combo component the decorator listens to while it is relevant, and the result it last saw
	struct FIsComboActiveMemory
	{
		TWeakObjectPtr<UVA_ComboComponent> Combo;
		FDelegateHandle StepStartedHandle;
		FDelegateHandle FinishedHandle;
		bool bLastRawResult = false;
	};

	void StopListening(FIsComboActiveMemory& Memory)
	{
		if (UVA_ComboComponent* Combo = Memory.Combo.Get())
		{
			Combo->OnStepStarted.Remove(Memory.StepStartedHandle);
			Combo->OnComboGraphFinishedNative.Remove(Memory.FinishedHandle);
		}
		Memory.Combo.Reset();
		Memory.StepStartedHandle.Reset();
		Memory.FinishedHandle.Reset();
	}
} // namespace

UVA_BTDecorator_IsComboActive::UVA_BTDecorator_IsComboActive(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	NodeName = TEXT("Is Combo Active");
	INIT_DECORATOR_NODE_NOTIFY_FLAGS();
}

bool UVA_BTDecorator_IsComboActive::CalculateRawConditionValue(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) const
{
	const UVA_ComboComponent* Combo = VA_ComboAI::FindComboComponent(OwnerComp.GetOwner());
	return Combo && Combo->IsGraphRunning();
}

void UVA_BTDecorator_IsComboActive::OnBecomeRelevant(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	FIsComboActiveMemory* Memory = CastInstanceNodeMemory<FIsComboActiveMemory>(NodeMemory);
	StopListening(*Memory);

	UVA_ComboComponent* Combo = VA_ComboAI::FindComboComponent(OwnerComp.GetOwner());
	Memory->bLastRawResult = Combo && Combo->IsGraphRunning();
	if (!Combo)
	{
		return;
	}

	// A run starts with its first node's step, and a run that started a node ends with the finished event
	Memory->Combo = Combo;
	Memory->StepStartedHandle =
		Combo->OnStepStarted.AddWeakLambda(&OwnerComp, [this, &OwnerComp](const UVA_ComboComponent&, const FVA_ComboStep&) { Recheck(OwnerComp); });
	Memory->FinishedHandle = Combo->OnComboGraphFinishedNative.AddWeakLambda(&OwnerComp, [this, &OwnerComp]() { Recheck(OwnerComp); });
}

void UVA_BTDecorator_IsComboActive::OnCeaseRelevant(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	StopListening(*CastInstanceNodeMemory<FIsComboActiveMemory>(NodeMemory));
}

void UVA_BTDecorator_IsComboActive::Recheck(UBehaviorTreeComponent& OwnerComp) const
{
	const int32 InstanceIndex = OwnerComp.FindInstanceContainingNode(this);
	if (InstanceIndex == INDEX_NONE)
	{
		return;
	}

	FIsComboActiveMemory* Memory =
		CastInstanceNodeMemory<FIsComboActiveMemory>(OwnerComp.GetNodeMemory(const_cast<UVA_BTDecorator_IsComboActive*>(this), InstanceIndex));
	const UVA_ComboComponent* Combo = Memory->Combo.Get();
	const bool bResult = Combo && Combo->IsGraphRunning();
	if (bResult != Memory->bLastRawResult)
	{
		Memory->bLastRawResult = bResult;
		ConditionalFlowAbort(OwnerComp, EBTDecoratorAbortRequest::ConditionResultChanged);
	}
}

uint16 UVA_BTDecorator_IsComboActive::GetInstanceMemorySize() const
{
	return sizeof(FIsComboActiveMemory);
}

void UVA_BTDecorator_IsComboActive::InitializeMemory(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTMemoryInit::Type InitType) const
{
	InitializeNodeMemory<FIsComboActiveMemory>(NodeMemory, InitType);
}

void UVA_BTDecorator_IsComboActive::CleanupMemory(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTMemoryClear::Type CleanupType) const
{
	StopListening(*CastInstanceNodeMemory<FIsComboActiveMemory>(NodeMemory));
	CleanupNodeMemory<FIsComboActiveMemory>(NodeMemory, CleanupType);
}
