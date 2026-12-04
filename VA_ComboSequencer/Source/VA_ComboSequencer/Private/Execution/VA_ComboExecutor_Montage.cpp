// Copyright (c) 2026 Vanan Andreas.

#include "Execution/VA_ComboExecutor_Montage.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Net/VA_ComboStep.h"
#include "VA_ComboProfiling.h"

DECLARE_CYCLE_STAT(TEXT("Montage PlayStep"), STAT_VA_Combo_MontagePlayStep, STATGROUP_VA_Combo);
DECLARE_CYCLE_STAT(TEXT("Montage BlendingOut"), STAT_VA_Combo_MontageBlendingOut, STATGROUP_VA_Combo);

void UVA_ComboExecutor_Montage::Deinitialize()
{
	EndActiveNode();

	Super::Deinitialize();
}

EVA_NodeExecuteResult UVA_ComboExecutor_Montage::ExecuteNode(const FVA_ComboStep& Step)
{
	return PlayStep(Step, GetComponent()->GetOwnerRole() == ROLE_Authority);
}

void UVA_ComboExecutor_Montage::PlayRemoteStep(const FVA_ComboStep& Step)
{
	PlayStep(Step, true);
}

void UVA_ComboExecutor_Montage::InterruptNode(float BlendOutTime)
{
	if (!bNodeActive)
	{
		return;
	}

	const uint8 StepId = ActiveStepId;
	EndActiveNode(BlendOutTime);

	GetComponent()->HandleNodeFinished(StepId, true);
}

EVA_NodeExecuteResult UVA_ComboExecutor_Montage::PlayStep(const FVA_ComboStep& Step, bool bAuthority)
{
	VA_COMBO_SCOPE(MontagePlayStep);

	// The rule that entered the node picks the montage's start section and blend-in time. The node it replaces blends out over the same time,
	// as Montage_Play stops the montages of its group with the new montage's blend-in.
	const FVA_NodeTransitionRule* EntryRule = GetComponent()->GetStepEntryRule(Step);
	const float BlendInTime = EntryRule ? EntryRule->GetEntryBlendInTime() : -1.f;
	EndActiveNode(BlendInTime);

	const UVA_GraphNodeInfo* NodeInfo = Step.GraphAsset ? Cast<UVA_GraphNodeInfo>(Step.GraphAsset->GetNodeInfo(Step.Data.CurrentNodeIndex)) : nullptr;
	ACharacter* Character = GetComponent()->GetOwnerCharacter();
	if (!NodeInfo || !Character)
	{
		return EVA_NodeExecuteResult::Failed;
	}

	UAnimMontage* Montage = NodeInfo->Montage;
	if (!Montage)
	{
		return EVA_NodeExecuteResult::CompletedImmediately;
	}

	UAnimInstance* AnimInstance = GetAnimInstance();
	if (!AnimInstance)
	{
		return EVA_NodeExecuteResult::Failed;
	}

	Playback.Begin(*Character, *NodeInfo, Step.Target, Step.Data, bAuthority);

	FAlphaBlendArgs BlendIn(Montage->BlendIn);
	if (BlendInTime >= 0.f)
	{
		BlendIn.BlendTime = BlendInTime;
	}
	const float StartPosition = UVA_GraphAsset::GetSectionStartTime(Montage, EntryRule ? EntryRule->StartSection : NAME_None);
	if (AnimInstance->Montage_PlayWithBlendIn(Montage, BlendIn, NodeInfo->Speed, EMontagePlayReturnType::MontageLength, StartPosition) <= 0.f)
	{
		Playback.End();
		return EVA_NodeExecuteResult::Failed;
	}

	FOnMontageBlendingOutStarted BlendingOutDelegate =
		FOnMontageBlendingOutStarted::CreateUObject(this, &UVA_ComboExecutor_Montage::HandleMontageBlendingOut, Step.Data.StepId);
	AnimInstance->Montage_SetBlendingOutDelegate(BlendingOutDelegate, Montage);

	ActiveMontage = Montage;
	ActiveStepId = Step.Data.StepId;
	bNodeActive = true;

	return EVA_NodeExecuteResult::Started;
}

void UVA_ComboExecutor_Montage::HandleMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, uint8 StepId)
{
	VA_COMBO_SCOPE(MontageBlendingOut);

	if (!bNodeActive || StepId != ActiveStepId)
	{
		return;
	}

	bNodeActive = false;
	ActiveMontage.Reset();
	Playback.End();

	GetComponent()->HandleNodeFinished(StepId, bInterrupted);
}

UAnimInstance* UVA_ComboExecutor_Montage::GetAnimInstance() const
{
	const ACharacter* Character = GetComponent()->GetOwnerCharacter();
	const USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
	return Mesh ? Mesh->GetAnimInstance() : nullptr;
}

void UVA_ComboExecutor_Montage::EndActiveNode(float BlendOutTime)
{
	if (!bNodeActive)
	{
		return;
	}

	bNodeActive = false;

	UAnimMontage* Montage = ActiveMontage.Get();
	ActiveMontage.Reset();

	if (UAnimInstance* AnimInstance = Montage ? GetAnimInstance() : nullptr)
	{
		// Unbind first so the stopped instance does not report back
		if (FOnMontageBlendingOutStarted* BlendingOutDelegate = AnimInstance->Montage_GetBlendingOutDelegate(Montage))
		{
			BlendingOutDelegate->Unbind();
		}

		if (AnimInstance->Montage_IsPlaying(Montage))
		{
			AnimInstance->Montage_Stop(BlendOutTime >= 0.f ? BlendOutTime : Montage->GetDefaultBlendOutTime(), Montage);
		}
	}

	Playback.End();
}
