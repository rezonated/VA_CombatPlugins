// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboTestAbilities.h"

#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/VA_ComboAbilityLibrary.h"
#include "Animation/AnimMontage.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Net/VA_ComboAbilityTargetData.h"
#include "VA_ComboSequencerGASTags.h"

UVA_ComboTestPlainAbility::UVA_ComboTestPlainAbility()
{
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	SetAssetTags(FGameplayTagContainer(VA_ComboSequencerGASTags::Ability_ComboStep));
}

bool UVA_ComboTestPlainAbility::ShouldAbilityRespondToEvent(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayEventData* Payload) const
{
	if (bValidateComboEvent && (!ActorInfo || !Payload || !UVA_ComboAbilityLibrary::ValidateComboEvent(this, *ActorInfo, *Payload)))
	{
		return false;
	}
	return Super::ShouldAbilityRespondToEvent(ActorInfo, Payload);
}

const FVA_ComboStep* UVA_ComboTestPlainAbility::GetCurrentEventStep() const
{
	const FVA_ComboAbilityTargetData* StepData = FVA_ComboAbilityTargetData::Find(CurrentEventData.TargetData);
	return StepData ? &StepData->Step : nullptr;
}

void UVA_ComboTestPlainAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	if (const FVA_ComboStep* Step = GetCurrentEventStep())
	{
		ActivationSteps.Add(*Step);
	}

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	const UVA_GraphNodeInfo* NodeInfo = TriggerEventData ? UVA_ComboAbilityLibrary::GetComboNodeInfo(*TriggerEventData) : nullptr;
	UAnimMontage* Montage = NodeInfo ? ChooseMontage(*NodeInfo) : nullptr;
	if (!Montage)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
		return;
	}

	UAbilityTask_PlayMontageAndWait* MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, Montage, NodeInfo->Speed);
	MontageTask->OnCompleted.AddDynamic(this, &UVA_ComboTestPlainAbility::HandleMontageEnded);
	MontageTask->OnBlendOut.AddDynamic(this, &UVA_ComboTestPlainAbility::HandleMontageEnded);
	MontageTask->OnInterrupted.AddDynamic(this, &UVA_ComboTestPlainAbility::HandleMontageInterrupted);
	MontageTask->OnCancelled.AddDynamic(this, &UVA_ComboTestPlainAbility::HandleMontageInterrupted);
	MontageTask->ReadyForActivation();
}

UAnimMontage* UVA_ComboTestPlainAbility::ChooseMontage(const UVA_GraphNodeInfo& NodeInfo) const
{
	return NodeInfo.Montage;
}

void UVA_ComboTestPlainAbility::CancelAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateCancelAbility)
{
	TGuardValue<bool> CancelGuard(bCancelling, true);
	Super::CancelAbility(Handle, ActorInfo, ActivationInfo, bReplicateCancelAbility);
}

void UVA_ComboTestPlainAbility::HandleMontageEnded()
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UVA_ComboTestPlainAbility::HandleMontageInterrupted()
{
	if (!bCancelling)
	{
		CancelAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true);
	}
}

UVA_ComboTestPlainAbility_NoGuardTag::UVA_ComboTestPlainAbility_NoGuardTag()
{
	SetAssetTags(FGameplayTagContainer());
}

UVA_ComboTestPlainAbility_NoValidation::UVA_ComboTestPlainAbility_NoValidation()
{
	bValidateComboEvent = false;
}

UVA_ComboTestPlainAbility_Unguarded::UVA_ComboTestPlainAbility_Unguarded()
{
	bValidateComboEvent = false;
}

UAnimMontage* UVA_ComboTestPlainAbility_PlaysB::ChooseMontage(const UVA_GraphNodeInfo& NodeInfo) const
{
	return LoadObject<UAnimMontage>(nullptr, TEXT("/VA_ComboSequencerTests/Generated/AM_VA_Test_B.AM_VA_Test_B"));
}

bool UVA_ComboTestAbility_ServerCommitFails::CommitAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, FGameplayTagContainer* OptionalRelevantTags)
{
	if (ActorInfo && ActorInfo->IsNetAuthority())
	{
		return false;
	}
	return Super::CommitAbility(Handle, ActorInfo, ActivationInfo, OptionalRelevantTags);
}

FName UVA_ComboTestAbility_SectionS2::GetMontageSectionName_Implementation() const
{
	return TEXT("S2");
}
