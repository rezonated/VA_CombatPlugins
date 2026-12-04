// Copyright (c) 2026 Vanan Andreas.

#include "Abilities/VA_ComboAbility.h"

#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/VA_ComboAbilityLibrary.h"
#include "Animation/AnimMontage.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "VA_ComboSequencerGASTags.h"

UVA_ComboAbility::UVA_ComboAbility()
{
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

	FGameplayTagContainer AssetTags;
	AssetTags.AddTag(VA_ComboSequencerGASTags::Ability_Attack);
	AssetTags.AddTag(VA_ComboSequencerGASTags::Ability_ComboStep);
	SetAssetTags(AssetTags);

	ActivationOwnedTags.AddTag(VA_ComboSequencerGASTags::State_Attacking);
}

bool UVA_ComboAbility::ShouldAbilityRespondToEvent(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayEventData* Payload) const
{
	return ActorInfo && Payload && UVA_ComboAbilityLibrary::ValidateComboEvent(this, *ActorInfo, *Payload)
		&& Super::ShouldAbilityRespondToEvent(ActorInfo, Payload);
}

void UVA_ComboAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	const UVA_GraphNodeInfo* NodeInfo = TriggerEventData ? UVA_ComboAbilityLibrary::GetComboNodeInfo(*TriggerEventData) : nullptr;
	UAnimMontage* Montage = NodeInfo ? GetMontageToPlay() : nullptr;
	if (!Montage)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
		return;
	}

	UAbilityTask_PlayMontageAndWait* MontageTask =
		UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, Montage, NodeInfo->Speed, GetMontageSectionName());
	MontageTask->OnCompleted.AddDynamic(this, &UVA_ComboAbility::HandleMontageEnded);
	MontageTask->OnBlendOut.AddDynamic(this, &UVA_ComboAbility::HandleMontageEnded);
	MontageTask->OnInterrupted.AddDynamic(this, &UVA_ComboAbility::HandleMontageInterrupted);
	// The task fires OnCancelled when the montage fails to play
	MontageTask->OnCancelled.AddDynamic(this, &UVA_ComboAbility::HandleMontageInterrupted);

	// UAbilitySystemComponent::PlayMontage has no blend-in parameter and plays with the montage's own Blend In, so the entry rule's time is set on
	// the montage while the task starts it, on the game thread, and restored at once. Simulated proxies blend in with the montage's own time.
	FName StartSection;
	float BlendInTime = -1.f;
	UVA_ComboAbilityLibrary::GetComboNodeEntry(this, *TriggerEventData, StartSection, BlendInTime);
	const FAlphaBlend MontageBlendIn = Montage->BlendIn;
	if (BlendInTime >= 0.f)
	{
		Montage->BlendIn.SetBlendTime(BlendInTime);
	}
	MontageTask->ReadyForActivation();
	Montage->BlendIn = MontageBlendIn;
}

void UVA_ComboAbility::CancelAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateCancelAbility)
{
	// A cancel queued under a scope lock runs later through a virtual call, so it re-enters here and the guard holds
	TGuardValue<bool> CancelGuard(bCancelling, true);
	Super::CancelAbility(Handle, ActorInfo, ActivationInfo, bReplicateCancelAbility);
}

UAnimMontage* UVA_ComboAbility::GetMontageToPlay_Implementation() const
{
	const UVA_GraphNodeInfo* NodeInfo = UVA_ComboAbilityLibrary::GetComboNodeInfo(CurrentEventData);
	return NodeInfo ? NodeInfo->Montage.Get() : nullptr;
}

FName UVA_ComboAbility::GetMontageSectionName_Implementation() const
{
	FName StartSection;
	float BlendInTime = -1.f;
	UVA_ComboAbilityLibrary::GetComboNodeEntry(this, CurrentEventData, StartSection, BlendInTime);
	return StartSection;
}

void UVA_ComboAbility::HandleMontageEnded()
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UVA_ComboAbility::HandleMontageInterrupted()
{
	// The cancel in progress already replicates, a second CancelAbility would send another reliable cancel RPC
	if (bCancelling)
	{
		return;
	}

	CancelAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true);
}
