// Copyright (c) 2026 Vanan Andreas.

#include "Abilities/VA_ComboAbilityLibrary.h"

#include "Abilities/GameplayAbility.h"
#include "Abilities/GameplayAbilityTypes.h"
#include "ActorComponents/VA_ComboComponent.h"
#include "Execution/VA_ComboExecutor_Ability.h"
#include "GameFramework/Actor.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Net/VA_ComboAbilityTargetData.h"

bool UVA_ComboAbilityLibrary::ValidateComboEvent(const UGameplayAbility* Ability, const FGameplayAbilityActorInfo& ActorInfo, const FGameplayEventData& Payload)
{
	const FVA_ComboAbilityTargetData* StepData = FVA_ComboAbilityTargetData::Find(Payload.TargetData);
	if (!StepData || !ActorInfo.IsNetAuthority())
	{
		return true;
	}

	const AActor* Avatar = ActorInfo.AvatarActor.Get();
	UVA_ComboComponent* Component = Avatar ? Avatar->FindComponentByClass<UVA_ComboComponent>() : nullptr;
	if (!Component)
	{
		// A combo step with nothing to validate it against
		return false;
	}

	if (Component->IsDriver())
	{
		return true;
	}

	// GAS ends these activations after this check without an activated or failed callback, which would leave the block lifted.
	// An honest client ends the previous node with a reliable RPC before it sends the next step, so its server instance is not active.
	if (Ability && Ability->GetInstancingPolicy() == EGameplayAbilityInstancingPolicy::InstancedPerActor
		&& (Ability->IsActive() || Ability->HasAnyFlags(RF_ClassDefaultObject)))
	{
		Component->OnServerStepRejected.Broadcast(StepData->Step,
			Ability->HasAnyFlags(RF_ClassDefaultObject) ? TEXT("the instanced ability has no instance") : TEXT("the ability instance is still active"));
		return false;
	}

	UVA_ComboExecutor_Ability* Executor = Cast<UVA_ComboExecutor_Ability>(Component->GetExecutor());

	const TCHAR* RejectReason = nullptr;
	if (!Component->ValidateStep(StepData->Step, &RejectReason))
	{
		Component->OnServerStepRejected.Broadcast(StepData->Step, RejectReason);

		// The guard then blocks the activation as intended, which the executor must not report as a class without this validation
		if (Executor)
		{
			Executor->NoteRejectedStep();
		}
		return false;
	}

	// Instanced-per-execution abilities answer on their CDO, so the class identifies the activation that follows
	if (Executor)
	{
		Executor->StashValidatedStep(Ability ? Ability->GetClass() : nullptr, StepData->Step);
	}

	return true;
}

void UVA_ComboAbilityLibrary::GetComboNodeEntry(
	const UGameplayAbility* Ability, const FGameplayEventData& EventData, FName& OutStartSection, float& OutBlendInTime)
{
	OutStartSection = NAME_None;
	OutBlendInTime = -1.f;

	const FVA_ComboAbilityTargetData* StepData = FVA_ComboAbilityTargetData::Find(EventData.TargetData);
	const AActor* Avatar = Ability ? Ability->GetAvatarActorFromActorInfo() : nullptr;
	const UVA_ComboComponent* Component = Avatar ? Avatar->FindComponentByClass<UVA_ComboComponent>() : nullptr;
	if (const FVA_NodeTransitionRule* EntryRule = StepData && Component ? Component->GetStepEntryRule(StepData->Step) : nullptr)
	{
		OutStartSection = EntryRule->StartSection;
		OutBlendInTime = EntryRule->GetEntryBlendInTime();
	}
}

UVA_GraphNodeInfo* UVA_ComboAbilityLibrary::GetComboNodeInfo(const FGameplayEventData& EventData)
{
	const FVA_ComboAbilityTargetData* StepData = FVA_ComboAbilityTargetData::Find(EventData.TargetData);
	const UVA_GraphAsset* Asset = StepData ? StepData->Step.GraphAsset.Get() : nullptr;
	return Asset ? Cast<UVA_GraphNodeInfo>(Asset->GetNodeInfo(StepData->Step.Data.CurrentNodeIndex)) : nullptr;
}
