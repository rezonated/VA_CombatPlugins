// Copyright (c) 2026 Vanan Andreas.

#include "Graph/VA_GraphAsset.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifies/VA_AnimNotify_ComboEvent.h"
#include "Animation/AnimNotifyStates/VA_AnimNotifyState_Tags.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_GraphNodeInfoBase.h"
#include "Graph/VA_GraphTransitionNodeInfo.h"
#include "Graph/VA_GraphValidation.h"
#include "InputMappingContext.h"
#include "Misc/DataValidation.h"
#include "VA_ComboSequencerTags.h"

#if WITH_EDITOR
FVA_OnGraphAssetPreSave UVA_GraphAsset::OnPreSave;

#define LOCTEXT_NAMESPACE "VA_GraphAsset"
#endif

#if !WITH_EDITORONLY_DATA
static_assert(sizeof(FVA_GraphNode) == 16, "FVA_GraphNode is expected to stay 16 bytes in game builds.");
#endif

namespace VA_GraphAssetPrivate
{
	// Earliest start of a TransitionWindow notify state open in [RangeStart, RangeEnd), clamped to RangeStart, or -1 when there is none.
	// A window that opened before RangeStart and is still open counts as opening at RangeStart.
	float FindFirstWindowStart(const UAnimMontage& Montage, float RangeStart, float RangeEnd)
	{
		float WindowStart = -1.f;
		for (const FAnimNotifyEvent& NotifyEvent : Montage.Notifies)
		{
			const UVA_AnimNotifyState_Tags* TagsNotify = Cast<UVA_AnimNotifyState_Tags>(NotifyEvent.NotifyStateClass);
			if (!TagsNotify || !TagsNotify->Tags.HasTagExact(VA_ComboSequencerTags::State_TransitionWindow))
			{
				continue;
			}

			const float TriggerTime = NotifyEvent.GetTriggerTime();
			if (TriggerTime < RangeEnd && NotifyEvent.GetEndTriggerTime() > RangeStart)
			{
				const float OpenTime = FMath::Max(TriggerTime, RangeStart);
				WindowStart = WindowStart < 0.f ? OpenTime : FMath::Min(WindowStart, OpenTime);
			}
		}

		return WindowStart;
	}

	// Earliest time in [RangeStart, RangeEnd), clamped to RangeStart, at which a notify raises EventTag or a child of it: a
	// VA_AnimNotify_ComboEvent that sends a matching tag, or a VA_AnimNotifyState_Tags open in the range that adds one. -1 when there is none.
	float FindFirstEventNotify(const UAnimMontage& Montage, const FGameplayTag& EventTag, float RangeStart, float RangeEnd)
	{
		float EventStart = -1.f;
		for (const FAnimNotifyEvent& NotifyEvent : Montage.Notifies)
		{
			const float TriggerTime = NotifyEvent.GetTriggerTime();
			float RaiseTime = -1.f;
			if (const UVA_AnimNotify_ComboEvent* EventNotify = Cast<UVA_AnimNotify_ComboEvent>(NotifyEvent.Notify))
			{
				RaiseTime = EventNotify->EventTag.MatchesTag(EventTag) && TriggerTime >= RangeStart && TriggerTime < RangeEnd ? TriggerTime : -1.f;
			}
			else if (const UVA_AnimNotifyState_Tags* TagsNotify = Cast<UVA_AnimNotifyState_Tags>(NotifyEvent.NotifyStateClass))
			{
				const bool bOpenInRange = TriggerTime < RangeEnd && NotifyEvent.GetEndTriggerTime() > RangeStart;
				RaiseTime = bOpenInRange && TagsNotify->Tags.HasTag(EventTag) ? FMath::Max(TriggerTime, RangeStart) : -1.f;
			}

			if (RaiseTime >= 0.f)
			{
				EventStart = EventStart < 0.f ? RaiseTime : FMath::Min(EventStart, RaiseTime);
			}
		}

		return EventStart;
	}

	// Seconds the montage plays from StartPosition, before the play rate, along UVA_GraphAsset::VisitPlayedRanges. FindInRange returns the
	// earliest time it looks for in a played range [RangeStart, RangeEnd), or -1, and OutFoundTime, when given, gets the play time to the first
	// one found, or -1.
	float MeasureSectionChain(
		const UAnimMontage& Montage, float StartPosition, float* OutFoundTime, TFunctionRef<float(float RangeStart, float RangeEnd)> FindInRange)
	{
		if (OutFoundTime)
		{
			*OutFoundTime = -1.f;
		}

		return UVA_GraphAsset::VisitPlayedRanges(Montage, StartPosition,
			[OutFoundTime, FindInRange](float RangeStart, float RangeEnd, float PlayedBefore)
			{
				if (OutFoundTime && *OutFoundTime < 0.f)
				{
					const float FoundTime = FindInRange(RangeStart, RangeEnd);
					if (FoundTime >= 0.f)
					{
						*OutFoundTime = PlayedBefore + FoundTime - RangeStart;
					}
				}
			});
	}

	float MeasureSectionChain(const UAnimMontage& Montage, float StartPosition)
	{
		return MeasureSectionChain(Montage, StartPosition, nullptr, [](float, float) { return -1.f; });
	}
} // namespace VA_GraphAssetPrivate

int32 UVA_GraphAsset::GetOutputTarget(int32 NodeIndex, int32 OutputIndex) const
{
	const FVA_GraphNode* Node = GetNode(NodeIndex);
	if (!Node || OutputIndex < 0 || OutputIndex >= Node->NumOutputs)
	{
		return INDEX_NONE;
	}

	const int32 EdgeIndex = Node->FirstOutput + OutputIndex;
	if (!OutputTargets.IsValidIndex(EdgeIndex))
	{
		return INDEX_NONE;
	}

	const int32 Target = OutputTargets[EdgeIndex];
	return Nodes.IsValidIndex(Target) ? Target : INDEX_NONE;
}

UVA_GraphAsset* UVA_GraphAsset::GetLinkedGraph(int32 NodeIndex) const
{
	const FVA_GraphNode* Node = GetNode(NodeIndex);
	const UVA_GraphTransitionNodeInfo* Info =
		Node && Node->NodeType == EVA_GraphNodeType::TransitionNode ? Cast<UVA_GraphTransitionNodeInfo>(Node->NodeInfo) : nullptr;
	return Info ? Info->TargetGraph.Get() : nullptr;
}

int32 UVA_GraphAsset::GetTransitionTarget(int32 NodeIndex) const
{
	const FVA_GraphNode* Node = GetNode(NodeIndex);
	const UVA_GraphTransitionNodeInfo* Info =
		Node && Node->NodeType == EVA_GraphNodeType::TransitionNode ? Cast<UVA_GraphTransitionNodeInfo>(Node->NodeInfo) : nullptr;
	return Info && Info->TargetGraph ? GetLinkTarget(*Info) : GetOutputTarget(NodeIndex, 0);
}

int32 UVA_GraphAsset::GetLinkTarget(const UVA_GraphTransitionNodeInfo& Info)
{
	const UVA_GraphAsset* Graph = Info.TargetGraph;
	if (!Graph)
	{
		return INDEX_NONE;
	}
	return Info.TargetNodeGuid.IsValid() ? Graph->FindNodeIndexByGuid(Info.TargetNodeGuid) : Graph->GetOutputTarget(Graph->StartNodeIndex, 0);
}

int32 UVA_GraphAsset::FollowTransitions(int32 NodeIndex, const UVA_GraphAsset*& OutAsset, bool& bOutPassedLink) const
{
	OutAsset = this;
	bOutPassedLink = false;
	for (int32 Passed = 0;; ++Passed)
	{
		const FVA_GraphNode* Node = OutAsset->GetNode(NodeIndex);
		if (!Node || Node->NodeType != EVA_GraphNodeType::TransitionNode)
		{
			return Node ? NodeIndex : INDEX_NONE;
		}
		if (Passed == MaxTransitionChain)
		{
			return INDEX_NONE;
		}

		const UVA_GraphAsset* Linked = OutAsset->GetLinkedGraph(NodeIndex);
		NodeIndex = OutAsset->GetTransitionTarget(NodeIndex);
		bOutPassedLink |= Linked != nullptr;
		OutAsset = Linked ? Linked : OutAsset;
	}
}

int32 UVA_GraphAsset::FindNodeIndexByGuid(const FGuid& Guid) const
{
	if (!Guid.IsValid())
	{
		return INDEX_NONE;
	}

	if (NodeGuids.Num() == Nodes.Num())
	{
		return NodeGuids.IndexOfByKey(Guid);
	}

	for (int32 NodeIndex = 0; NodeIndex < Nodes.Num(); ++NodeIndex)
	{
		if (Nodes[NodeIndex].NodeInfo && Nodes[NodeIndex].NodeInfo->NodeGuid == Guid)
		{
			return NodeIndex;
		}
	}

	return INDEX_NONE;
}

int32 UVA_GraphAsset::FindNodeIndexByName(FName NodeName) const
{
	for (int32 NodeIndex = 0; NodeIndex < Nodes.Num(); ++NodeIndex)
	{
		if (Nodes[NodeIndex].NodeInfo && Nodes[NodeIndex].NodeInfo->NodeName == NodeName)
		{
			return NodeIndex;
		}
	}

	return INDEX_NONE;
}

UVA_GraphNodeInfoBase* UVA_GraphAsset::GetNodeInfo(int32 NodeIndex) const
{
	const FVA_GraphNode* Node = GetNode(NodeIndex);
	return Node ? Node->NodeInfo.Get() : nullptr;
}

FGuid UVA_GraphAsset::GetNodeGuid(int32 NodeIndex) const
{
	if (NodeGuids.Num() == Nodes.Num() && NodeGuids.IsValidIndex(NodeIndex))
	{
		return NodeGuids[NodeIndex];
	}

	const UVA_GraphNodeInfoBase* NodeInfo = GetNodeInfo(NodeIndex);
	return NodeInfo ? NodeInfo->NodeGuid : FGuid();
}

float UVA_GraphAsset::GetEarliestTransitionTime(int32 NodeIndex, int32 TransitionIndex) const
{
	const FVA_GraphNode* Node = GetNode(NodeIndex);
	if (!Node || TransitionIndex < 0 || TransitionIndex >= Node->NumOutputs)
	{
		return 0.f;
	}

	if (TransitionTimeCache.Num() != OutputTargets.Num())
	{
		BuildTransitionTimeCache();
	}

	const int32 EdgeIndex = Node->FirstOutput + TransitionIndex;
	return TransitionTimeCache.IsValidIndex(EdgeIndex) ? TransitionTimeCache[EdgeIndex] : 0.f;
}

float UVA_GraphAsset::ComputeEarliestTransitionTime(
	const UAnimMontage* Montage, const FVA_NodeTransitionRule& Rule, float EffectivePlayRate, float StartPosition)
{
	if (!Montage)
	{
		return 0.f;
	}

	float Earliest = 0.f;
	if (!Rule.bTransitionInterrupts)
	{
		Earliest = GetBlendOutStartTime(Montage, EffectivePlayRate, StartPosition);
	}
	else if (Rule.bInterruptRequiresTransitionWindow)
	{
		// Without a window in the played range the rule never interrupts, and the runtime takes it only when the node ends
		float WindowTime = -1.f;
		VA_GraphAssetPrivate::MeasureSectionChain(*Montage, StartPosition, &WindowTime,
			[Montage](float RangeStart, float RangeEnd) { return VA_GraphAssetPrivate::FindFirstWindowStart(*Montage, RangeStart, RangeEnd); });
		Earliest = WindowTime < 0.f ? GetBlendOutStartTime(Montage, EffectivePlayRate, StartPosition)
									: WindowTime / FMath::Max(EffectivePlayRate, UE_KINDA_SMALL_NUMBER);
	}

	// A rule taken only on its event waits for the notify that raises it
	if (!Rule.InputAction)
	{
		Earliest = FMath::Max(Earliest, GetEventNotifyTime(Montage, Rule.GameplayEvent, EffectivePlayRate, StartPosition));
	}
	return Earliest;
}

float UVA_GraphAsset::GetEventNotifyTime(const UAnimMontage* Montage, FGameplayTag EventTag, float EffectivePlayRate, float StartPosition)
{
	if (!Montage || !EventTag.IsValid())
	{
		return -1.f;
	}

	float EventTime = -1.f;
	VA_GraphAssetPrivate::MeasureSectionChain(*Montage, StartPosition, &EventTime, [Montage, &EventTag](float RangeStart, float RangeEnd)
		{ return VA_GraphAssetPrivate::FindFirstEventNotify(*Montage, EventTag, RangeStart, RangeEnd); });
	return EventTime < 0.f ? -1.f : EventTime / FMath::Max(EffectivePlayRate, UE_KINDA_SMALL_NUMBER);
}

float UVA_GraphAsset::GetBlendOutStartTime(const UAnimMontage* Montage, float EffectivePlayRate, float StartPosition)
{
	if (!Montage)
	{
		return 0.f;
	}

	const float PlayTime = VA_GraphAssetPrivate::MeasureSectionChain(*Montage, StartPosition) / FMath::Max(EffectivePlayRate, UE_KINDA_SMALL_NUMBER);

	// Without auto blend-out the montage holds its last pose until something stops it, so the chain's play time is only an upper bound
	if (!Montage->bEnableAutoBlendOut)
	{
		return PlayTime;
	}

	// The engine starts the blend-out when the play time left in the chain's last section drops to the trigger time (AnimMontage.cpp:2619-2637)
	const float TriggerTime = Montage->BlendOutTriggerTime >= 0.f ? Montage->BlendOutTriggerTime : Montage->GetDefaultBlendOutTime();
	return FMath::Max(0.f, PlayTime - TriggerTime);
}

float UVA_GraphAsset::GetNodePlayRate(const UVA_GraphNodeInfo& NodeInfo)
{
	const float RateScale = NodeInfo.Montage ? NodeInfo.Montage->RateScale : 1.f;
	return FMath::Max(NodeInfo.Speed * RateScale, UE_KINDA_SMALL_NUMBER);
}

float UVA_GraphAsset::VisitPlayedRanges(
	const UAnimMontage& Montage, float StartPosition, TFunctionRef<void(float RangeStart, float RangeEnd, float PlayedBefore)> Visit)
{
	TArray<int32, TInlineAllocator<8>> PlayedSections;
	int32 SectionIndex = Montage.GetSectionIndexFromPosition(StartPosition);
	float RangeStart = StartPosition;
	float Played = 0.f;
	while (true)
	{
		float SectionStart = 0.f;
		float RangeEnd = Montage.GetPlayLength();
		if (SectionIndex != INDEX_NONE)
		{
			Montage.GetSectionStartAndEndTime(SectionIndex, SectionStart, RangeEnd);
			PlayedSections.Add(SectionIndex);
		}

		Visit(RangeStart, RangeEnd, Played);
		Played += FMath::Max(0.f, RangeEnd - RangeStart);

		const FName NextSectionName = SectionIndex != INDEX_NONE ? Montage.CompositeSections[SectionIndex].NextSectionName : NAME_None;
		const int32 NextIndex = NextSectionName.IsNone() ? INDEX_NONE : Montage.GetSectionIndex(NextSectionName);
		if (NextIndex == INDEX_NONE || PlayedSections.Contains(NextIndex))
		{
			return Played;
		}

		SectionIndex = NextIndex;
		RangeStart = Montage.CompositeSections[NextIndex].GetTime();
	}
}

float UVA_GraphAsset::GetSectionStartTime(const UAnimMontage* Montage, FName Section)
{
	const int32 SectionIndex = Montage && !Section.IsNone() ? Montage->GetSectionIndex(Section) : INDEX_NONE;
	return SectionIndex != INDEX_NONE ? Montage->CompositeSections[SectionIndex].GetTime() : 0.f;
}

float UVA_GraphAsset::GetPlayedPosition(const UAnimMontage& Montage, float StartPosition, float MontageSeconds)
{
	float Position = -1.f;
	VisitPlayedRanges(Montage, StartPosition,
		[MontageSeconds, &Position](float RangeStart, float RangeEnd, float PlayedBefore)
		{
			if (Position < 0.f && MontageSeconds < PlayedBefore + (RangeEnd - RangeStart))
			{
				Position = RangeStart + FMath::Max(0.f, MontageSeconds - PlayedBefore);
			}
		});
	return Position;
}

void UVA_GraphAsset::BuildTransitionTimeCache() const
{
	TransitionTimeCache.Reset(OutputTargets.Num());
	TransitionTimeCache.SetNumZeroed(OutputTargets.Num());

	for (const FVA_GraphNode& Node : Nodes)
	{
		const UVA_GraphNodeInfo* NodeInfo = Cast<UVA_GraphNodeInfo>(Node.NodeInfo);
		if (Node.NodeType != EVA_GraphNodeType::ComboNode || !NodeInfo || !NodeInfo->Montage)
		{
			continue;
		}

		const int32 NumRules = FMath::Min<int32>(Node.NumOutputs, NodeInfo->Transitions.Num());
		for (int32 TransitionIndex = 0; TransitionIndex < NumRules; ++TransitionIndex)
		{
			const int32 EdgeIndex = Node.FirstOutput + TransitionIndex;
			if (TransitionTimeCache.IsValidIndex(EdgeIndex))
			{
				TransitionTimeCache[EdgeIndex] =
					ComputeEarliestTransitionTime(NodeInfo->Montage, NodeInfo->Transitions[TransitionIndex], GetNodePlayRate(*NodeInfo));
			}
		}
	}
}

void UVA_GraphAsset::BuildInputConditionCache() const
{
	ModifierActions.Reset();
	bHasInputConditions = false;
	for (const FVA_GraphNode& Node : Nodes)
	{
		const UVA_GraphNodeInfo* NodeInfo = Node.NodeType == EVA_GraphNodeType::ComboNode ? Cast<UVA_GraphNodeInfo>(Node.NodeInfo) : nullptr;
		if (!NodeInfo)
		{
			continue;
		}

		for (const FVA_NodeTransitionRule& Rule : NodeInfo->Transitions)
		{
			bHasInputConditions |= VA_ComboInputConditions::HasInputConditions(Rule);
			if (Rule.ModifierAction && ModifierActions.Num() < MaxModifierActions)
			{
				ModifierActions.AddUnique(Rule.ModifierAction);
			}
		}
	}
	bInputConditionCacheBuilt = true;
}

TConstArrayView<const UInputAction*> UVA_GraphAsset::GetModifierActions() const
{
	if (!bInputConditionCacheBuilt)
	{
		BuildInputConditionCache();
	}
	return ModifierActions;
}

int32 UVA_GraphAsset::GetModifierIndex(const UInputAction* Action) const
{
	return Action ? GetModifierActions().Find(Action) : INDEX_NONE;
}

bool UVA_GraphAsset::HasInputConditions() const
{
	if (!bInputConditionCacheBuilt)
	{
		BuildInputConditionCache();
	}
	return bHasInputConditions;
}

void UVA_GraphAsset::RebuildLookups()
{
	NodeGuids.Reset(Nodes.Num());
	for (const FVA_GraphNode& Node : Nodes)
	{
		NodeGuids.Add(Node.NodeInfo ? Node.NodeInfo->NodeGuid : FGuid());
	}

	TransitionTimeCache.Reset();
	bInputConditionCacheBuilt = false;
}

void UVA_GraphAsset::PreSave(FObjectPreSaveContext SaveContext)
{
	if (PreSaveListener)
	{
		PreSaveListener();
	}

	for (FVA_GraphNode& Node : Nodes)
	{
		if (Node.NodeInfo && !Node.NodeInfo->NodeGuid.IsValid())
		{
			Node.NodeInfo->NodeGuid = FGuid::NewGuid();
		}
	}

	RebuildLookups();

#if WITH_EDITOR
	OnPreSave.Broadcast(*this, SaveContext);
#endif

	Super::PreSave(SaveContext);
}

void UVA_GraphAsset::PostLoad()
{
	Super::PostLoad();

	RebuildLookups();
}

#if WITH_EDITORONLY_DATA
UInputMappingContext* UVA_GraphAsset::GetKeyDisplayMappingContext() const
{
	return KeyDisplayMappingContext ? KeyDisplayMappingContext.Get() : InputMappingContext.Get();
}
#endif

#if WITH_EDITOR
EDataValidationResult UVA_GraphAsset::IsDataValid(FDataValidationContext& Context) const
{
	TArray<FVA_GraphIssue> Issues;
	VA_GraphValidation::Validate(*this, Issues);
	for (const FVA_GraphIssue& Issue : Issues)
	{
		const FText Text = FText::Format(LOCTEXT("IssueText", "{0}: {1}"), VA_GraphValidation::GetNodeLabel(Nodes, Issue.NodeIndex), Issue.Message);
		if (Issue.Severity == EVA_GraphIssueSeverity::Error)
		{
			Context.AddError(Text);
		}
		else
		{
			Context.AddWarning(Text);
		}
	}

	const EDataValidationResult Result = VA_GraphValidation::CountErrors(Issues) > 0 ? EDataValidationResult::Invalid : EDataValidationResult::Valid;
	return CombineDataValidationResults(Super::IsDataValid(Context), Result);
}

void UVA_GraphAsset::PostEditUndo()
{
	Super::PostEditUndo();

	// An undone JSON import restores the node arrays but not the transient lookups
	RebuildLookups();
}

#undef LOCTEXT_NAMESPACE
#endif
