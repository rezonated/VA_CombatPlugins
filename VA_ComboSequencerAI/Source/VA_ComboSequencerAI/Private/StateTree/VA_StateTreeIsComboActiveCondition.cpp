// Copyright (c) 2026 Vanan Andreas.

#include "StateTree/VA_StateTreeIsComboActiveCondition.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "StateTreeExecutionContext.h"
#include "VA_ComboAIUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VA_StateTreeIsComboActiveCondition)

bool FVA_StateTreeIsComboActiveCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const UVA_ComboComponent* Combo = VA_ComboAI::FindComboComponent(Context.GetInstanceData(*this).Actor);
	return bInvert != (Combo && Combo->IsGraphRunning());
}
