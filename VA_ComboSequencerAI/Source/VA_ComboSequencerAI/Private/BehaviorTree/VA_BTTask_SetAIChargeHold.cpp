// Copyright (c) 2026 Vanan Andreas.

#include "BehaviorTree/VA_BTTask_SetAIChargeHold.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "InputAction.h"
#include "VA_ComboAIUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VA_BTTask_SetAIChargeHold)

UVA_BTTask_SetAIChargeHold::UVA_BTTask_SetAIChargeHold(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	NodeName = TEXT("Set AI Charge Hold");
}

EBTNodeResult::Type UVA_BTTask_SetAIChargeHold::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	UVA_ComboComponent* Combo = VA_ComboAI::FindComboComponent(OwnerComp.GetOwner());
	if (!Combo || !Action)
	{
		return EBTNodeResult::Failed;
	}

	if (bClear)
	{
		Combo->ClearAIChargeHold(Action);
	}
	else
	{
		Combo->SetAIChargeHold(Action, Seconds);
	}
	return EBTNodeResult::Succeeded;
}

FString UVA_BTTask_SetAIChargeHold::GetStaticDescription() const
{
	return bClear ? FString::Printf(TEXT("%s: clear %s"), *Super::GetStaticDescription(), *GetNameSafe(Action))
				  : FString::Printf(TEXT("%s: %s for %.2f s"), *Super::GetStaticDescription(), *GetNameSafe(Action), Seconds);
}
