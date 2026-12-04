// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboPreviewPlan.h"

#include "Animation/AnimMontage.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_NodeTransitionRule.h"
#include "VA_ComboGraphPresentation.h"

#define LOCTEXT_NAMESPACE "VA_ComboPreviewPlan"

namespace VA_ComboPreviewPlanPrivate
{
	// Pause between the end of the last montage and a looping restart
	constexpr float RestartPause = 0.5f;

	// Search steps before FindPath gives up, so selecting a large graph stays responsive
	constexpr int32 MaxSearchSteps = 4096;

	bool IsComboNode(const FVA_GraphValidationInput& Graph, int32 NodeIndex)
	{
		return Graph.Nodes.IsValidIndex(NodeIndex) && Graph.Nodes[NodeIndex].NodeType == EVA_GraphNodeType::ComboNode
			&& Cast<UVA_GraphNodeInfo>(Graph.Nodes[NodeIndex].NodeInfo);
	}

	int32 GetOutput(const FVA_GraphValidationInput& Graph, int32 NodeIndex, int32 OutputIndex)
	{
		const FVA_GraphNode& Node = Graph.Nodes[NodeIndex];
		const int32 EdgeIndex = Node.FirstOutput + OutputIndex;
		const int32 Target = OutputIndex < Node.NumOutputs && Graph.OutputTargets.IsValidIndex(EdgeIndex) ? Graph.OutputTargets[EdgeIndex] : INDEX_NONE;
		return Graph.Nodes.IsValidIndex(Target) ? Target : INDEX_NONE;
	}

	// The combo node an output leads to through transition-node hops, INDEX_NONE for End, an open output or a loop of transition nodes
	int32 ResolveTarget(const FVA_GraphValidationInput& Graph, int32 NodeIndex, int32 OutputIndex)
	{
		int32 Target = GetOutput(Graph, NodeIndex, OutputIndex);
		for (int32 Hops = 0; Target != INDEX_NONE && Graph.Nodes[Target].NodeType == EVA_GraphNodeType::TransitionNode && Hops < Graph.Nodes.Num(); ++Hops)
		{
			Target = GetOutput(Graph, Target, 0);
		}
		return IsComboNode(Graph, Target) ? Target : INDEX_NONE;
	}

	// Links from Start to every node along any output, MAX_int32 for nodes Start does not reach
	void GetDistancesFromStart(const FVA_GraphValidationInput& Graph, TArray<int32>& OutDistances)
	{
		OutDistances.Init(MAX_int32, Graph.Nodes.Num());
		if (!Graph.Nodes.IsValidIndex(Graph.StartNodeIndex))
		{
			return;
		}

		TArray<int32, TInlineAllocator<32>> Queue;
		OutDistances[Graph.StartNodeIndex] = 0;
		Queue.Add(Graph.StartNodeIndex);
		for (int32 Head = 0; Head < Queue.Num(); ++Head)
		{
			const int32 NodeIndex = Queue[Head];
			for (int32 OutputIndex = 0; OutputIndex < Graph.Nodes[NodeIndex].NumOutputs; ++OutputIndex)
			{
				const int32 Target = GetOutput(Graph, NodeIndex, OutputIndex);
				if (Target != INDEX_NONE && OutDistances[Target] == MAX_int32)
				{
					OutDistances[Target] = OutDistances[NodeIndex] + 1;
					Queue.Add(Target);
				}
			}
		}
	}

	// The first rule of From that leads to To
	struct FLink
	{
		int32 From = INDEX_NONE;
		int32 To = INDEX_NONE;
		int32 Rule = INDEX_NONE;
	};

	// Depth-first search for a path through every selected node. Links are in node and rule order, so the first path found prefers earlier rules.
	struct FPathSearch
	{
		TConstArrayView<FLink> Links;
		int32 NumNodes = 0;
		int32 Steps = 0;
		TArray<int32, TInlineAllocator<8>> Nodes;
		TArray<int32, TInlineAllocator<8>> Rules;
		TArray<int32, TInlineAllocator<8>> Longest;

		bool Extend()
		{
			if (Nodes.Num() > Longest.Num())
			{
				Longest = Nodes;
			}
			if (Nodes.Num() == NumNodes)
			{
				return true;
			}
			// shortcut: a selection whose path needs more search steps reports a break, raise MaxSearchSteps if real graphs hit it
			if (++Steps > MaxSearchSteps)
			{
				return false;
			}

			const int32 Last = Nodes.Last();
			for (const FLink& Link : Links)
			{
				if (Link.From == Last && !Nodes.Contains(Link.To))
				{
					Nodes.Add(Link.To);
					Rules.Add(Link.Rule);
					if (Extend())
					{
						return true;
					}
					Nodes.Pop(EAllowShrinking::No);
					Rules.Pop(EAllowShrinking::No);
				}
			}
			return false;
		}
	};

	FText MakeTransitionText(const FText& From, const FText& To, const FVA_ComboPreviewStep& Step)
	{
		FFormatNamedArguments Args;
		Args.Add(TEXT("From"), From);
		Args.Add(TEXT("To"), To);
		Args.Add(TEXT("Rule"), Step.RuleIndex + 1);
		Args.Add(TEXT("Time"), FText::AsNumber(Step.NextStartTime, &FNumberFormattingOptions().SetMinimumFractionalDigits(2).SetMaximumFractionalDigits(2)));

		switch (Step.Timing)
		{
			case EVA_ComboPreviewTiming::Window:
				Args.Add(TEXT("When"), LOCTEXT("WindowTiming", "window open"));
				break;
			case EVA_ComboPreviewTiming::Event:
				Args.Add(TEXT("When"), LOCTEXT("EventTiming", "combo event"));
				break;
			case EVA_ComboPreviewTiming::Release:
				Args.Add(TEXT("When"), LOCTEXT("ReleaseTiming", "release"));
				break;
			default:
				Args.Add(TEXT("When"), LOCTEXT("BlendOutTiming", "blend-out start"));
				break;
		}

		if (Step.HoldTime > 0.f)
		{
			Args.Add(TEXT("Hold"), FText::FromString(VA_ComboGraphPresentation::FormatHoldTime(Step.HoldTime)));
			return FText::Format(LOCTEXT("ChargedTransition", "{From} \u2192 {To}, transition {Rule}: {When} at {Time} s (assumes hold {Hold}s)"), Args);
		}
		return Step.bEstimated
				 ? FText::Format(LOCTEXT("EstimatedTransition", "{From} \u2192 {To}, transition {Rule}: {When} at {Time} s (estimated press)"), Args)
				 : FText::Format(LOCTEXT("Transition", "{From} \u2192 {To}, transition {Rule}: {When} at {Time} s"), Args);
	}
} // namespace VA_ComboPreviewPlanPrivate

FVA_ComboPreviewPath VA_ComboPreviewPlan::FindPath(const FVA_GraphValidationInput& Graph, TConstArrayView<int32> SelectedNodes)
{
	using namespace VA_ComboPreviewPlanPrivate;

	FVA_ComboPreviewPath Path;

	TArray<int32, TInlineAllocator<8>> Selected;
	for (const int32 NodeIndex : SelectedNodes)
	{
		if (IsComboNode(Graph, NodeIndex))
		{
			Selected.AddUnique(NodeIndex);
		}
	}
	if (Selected.IsEmpty())
	{
		return Path;
	}
	Selected.Sort();

	TArray<FLink, TInlineAllocator<16>> Links;
	for (const int32 From : Selected)
	{
		for (int32 Rule = 0; Rule < Graph.Nodes[From].NumOutputs; ++Rule)
		{
			const int32 To = ResolveTarget(Graph, From, Rule);
			if (To != From && Selected.Contains(To) && !Links.ContainsByPredicate([From, To](const FLink& Link) { return Link.From == From && Link.To == To; }))
			{
				Links.Add({From, To, Rule});
			}
		}
	}

	// The path starts at a node that no other selected node leads to. In a cycle every node has one, so it starts at the node nearest Start.
	// Selected is sorted, so a tie goes to the lower index.
	const auto IsRoot = [&Links](int32 NodeIndex)
	{
		return !Links.ContainsByPredicate([NodeIndex](const FLink& Link) { return Link.To == NodeIndex; });
	};
	Path.bCycle = !Selected.ContainsByPredicate(IsRoot);

	TArray<int32> Distances;
	GetDistancesFromStart(Graph, Distances);
	int32 First = INDEX_NONE;
	for (const int32 NodeIndex : Selected)
	{
		if ((Path.bCycle || IsRoot(NodeIndex)) && (First == INDEX_NONE || Distances[NodeIndex] < Distances[First]))
		{
			First = NodeIndex;
		}
	}

	FPathSearch Search;
	Search.Links = Links;
	Search.NumNodes = Selected.Num();
	Search.Nodes.Add(First);
	if (Search.Extend())
	{
		Path.Nodes = Search.Nodes;
		Path.Rules = Search.Rules;
		return Path;
	}

	// The break lies between the end of the longest path found and a selected node off it. A node linked to the path is on a second branch.
	const TArray<int32, TInlineAllocator<8>>& Longest = Search.Longest;
	const auto IsLinkedToPath = [&Links, &Longest](int32 NodeIndex)
	{
		return Links.ContainsByPredicate([NodeIndex, &Longest](const FLink& Link)
			{ return (Link.From == NodeIndex && Longest.Contains(Link.To)) || (Link.To == NodeIndex && Longest.Contains(Link.From)); });
	};

	int32 Missing = INDEX_NONE;
	for (const int32 NodeIndex : Selected)
	{
		if (!Longest.Contains(NodeIndex))
		{
			if (IsLinkedToPath(NodeIndex))
			{
				Missing = NodeIndex;
				break;
			}
			Missing = Missing == INDEX_NONE ? NodeIndex : Missing;
		}
	}

	Path.Break = IsLinkedToPath(Missing) ? EVA_ComboPreviewBreak::Branch : EVA_ComboPreviewBreak::Gap;
	Path.BreakFrom = Longest.Last();
	Path.BreakTo = Missing;
	return Path;
}

int32 VA_ComboPreviewPlan::FindSkeletonMisfit(const FVA_GraphValidationInput& Graph, TConstArrayView<int32> Nodes, const USkeletalMesh& Mesh)
{
	for (const int32 NodeIndex : Nodes)
	{
		const UVA_GraphNodeInfo* Info = Graph.Nodes.IsValidIndex(NodeIndex) ? Cast<UVA_GraphNodeInfo>(Graph.Nodes[NodeIndex].NodeInfo) : nullptr;
		if (Info && Info->Montage && !VA_GraphValidation::FitsPreviewMesh(*Info->Montage, Mesh))
		{
			return NodeIndex;
		}
	}
	return INDEX_NONE;
}

FVA_ComboPreviewStep VA_ComboPreviewPlan::MakeStep(
	const UVA_GraphNodeInfo& Info, const FVA_NodeTransitionRule* NextRule, const FVA_NodeTransitionRule* EntryRule)
{
	using namespace VA_ComboPreviewPlanPrivate;

	FVA_ComboPreviewStep Step;
	UAnimMontage* Montage = Info.Montage;
	Step.Montage = Montage;
	Step.Speed = Info.Speed;
	Step.PlayRate = UVA_GraphAsset::GetNodePlayRate(Info);

	// UVA_ComboExecutor_Montage::PlayStep starts the montage at the entry rule's section and blends it in over the rule's time
	Step.StartPosition = UVA_GraphAsset::GetSectionStartTime(Montage, EntryRule ? EntryRule->StartSection : NAME_None);
	Step.BlendInTime = EntryRule ? EntryRule->GetEntryBlendInTime() : -1.f;
	const int32 StartSectionIndex = Montage ? Montage->GetSectionIndexFromPosition(Step.StartPosition) : INDEX_NONE;
	Step.StartSection = StartSectionIndex != INDEX_NONE ? Montage->GetSectionName(StartSectionIndex) : NAME_None;

	// A charged rule resolves at the release, after which the runtime takes it at its usual time (UVA_ComboComponent::ResolveDriverCharge)
	if (NextRule && NextRule->InputAction && NextRule->HoldTime > 0.f)
	{
		const bool bWindow =
			NextRule->bTransitionInterrupts && NextRule->bInterruptRequiresTransitionWindow && Montage && VA_GraphValidation::HasWindowNotify(*Montage);
		const float Earliest = NextRule->bTransitionInterrupts
								 ? UVA_GraphAsset::ComputeEarliestTransitionTime(Montage, *NextRule, Step.PlayRate, Step.StartPosition)
								 : UVA_GraphAsset::GetBlendOutStartTime(Montage, Step.PlayRate, Step.StartPosition);
		Step.HoldTime = NextRule->HoldTime;
		Step.NextStartTime = FMath::Max(NextRule->HoldTime, Earliest);
		Step.Timing = NextRule->HoldTime >= Earliest ? EVA_ComboPreviewTiming::Release
					: bWindow                        ? EVA_ComboPreviewTiming::Window
													 : EVA_ComboPreviewTiming::BlendOut;
		return Step;
	}

	if (!NextRule || !NextRule->bTransitionInterrupts)
	{
		Step.NextStartTime = UVA_GraphAsset::GetBlendOutStartTime(Montage, Step.PlayRate, Step.StartPosition);
		return Step;
	}

	if (NextRule->bInterruptRequiresTransitionWindow)
	{
		// Without a window the runtime takes the rule when the node ends, which the helper gives as the blend-out start. A rule taken only on its
		// event waits for the event's notify when that comes after the window opens.
		Step.NextStartTime = UVA_GraphAsset::ComputeEarliestTransitionTime(Montage, *NextRule, Step.PlayRate, Step.StartPosition);
		const float EventTime =
			NextRule->InputAction ? -1.f : UVA_GraphAsset::GetEventNotifyTime(Montage, NextRule->GameplayEvent, Step.PlayRate, Step.StartPosition);
		Step.Timing = EventTime >= 0.f && EventTime >= Step.NextStartTime      ? EVA_ComboPreviewTiming::Event
					: Montage && VA_GraphValidation::HasWindowNotify(*Montage) ? EVA_ComboPreviewTiming::Window
																			   : EVA_ComboPreviewTiming::BlendOut;
		return Step;
	}

	// Without an event notify the runtime's earliest time for this rule is 0, which would skip the node, so the preview takes a time a player
	// would plausibly press at
	Step.bEstimated = true;
	const float EventTime = UVA_GraphAsset::GetEventNotifyTime(Montage, NextRule->GameplayEvent, Step.PlayRate, Step.StartPosition);
	if (EventTime >= 0.f)
	{
		Step.Timing = EVA_ComboPreviewTiming::Event;
		Step.NextStartTime = EventTime;
	}
	else if (Montage && VA_GraphValidation::HasWindowNotify(*Montage))
	{
		FVA_NodeTransitionRule WindowRule;
		WindowRule.bTransitionInterrupts = true;
		WindowRule.bInterruptRequiresTransitionWindow = true;
		Step.Timing = EVA_ComboPreviewTiming::Window;
		Step.NextStartTime = UVA_GraphAsset::ComputeEarliestTransitionTime(Montage, WindowRule, Step.PlayRate, Step.StartPosition);
	}
	else
	{
		Step.NextStartTime = UVA_GraphAsset::GetBlendOutStartTime(Montage, Step.PlayRate, Step.StartPosition);
	}
	return Step;
}

FVA_ComboPreviewPlan VA_ComboPreviewPlan::MakePlan(const FVA_GraphValidationInput& Graph, TConstArrayView<int32> SelectedNodes)
{
	using namespace VA_ComboPreviewPlanPrivate;

	FVA_ComboPreviewPlan Plan;
	const FVA_ComboPreviewPath Path = FindPath(Graph, SelectedNodes);
	if (Path.Break != EVA_ComboPreviewBreak::None)
	{
		Plan.Error = FText::Format(LOCTEXT("NotOnePath", "{0} and {1} are not on one path"), VA_GraphValidation::GetNodeLabel(Graph.Nodes, Path.BreakFrom),
			VA_GraphValidation::GetNodeLabel(Graph.Nodes, Path.BreakTo));
		Plan.ErrorDetail = Path.Break == EVA_ComboPreviewBreak::Gap ? LOCTEXT("GapDetail", "No selected rule links them. Nothing plays.")
																	: LOCTEXT("BranchDetail", "They are on different branches. Nothing plays.");
		return Plan;
	}
	if (Path.Nodes.IsEmpty())
	{
		return Plan;
	}

	Plan.Mesh = VA_GraphValidation::GetPreviewMesh(Graph);
	if (!Plan.Mesh)
	{
		Plan.Error = LOCTEXT("NoPreviewMesh", "No preview mesh");
		Plan.ErrorDetail = LOCTEXT("NoPreviewMeshDetail", "Set Preview Mesh on the combo asset. Nothing plays.");
		return Plan;
	}

	const int32 Misfit = FindSkeletonMisfit(Graph, Path.Nodes, *Plan.Mesh);
	if (Misfit != INDEX_NONE)
	{
		const UAnimMontage* Montage = CastChecked<UVA_GraphNodeInfo>(Graph.Nodes[Misfit].NodeInfo)->Montage;
		Plan.Error = FText::Format(LOCTEXT("SkeletonMisfit", "{0}: montage {1} does not fit preview mesh {2}"),
			VA_GraphValidation::GetNodeLabel(Graph.Nodes, Misfit), FText::FromName(Montage->GetFName()), FText::FromName(Plan.Mesh->GetFName()));
		Plan.ErrorDetail = FText::Format(
			LOCTEXT("SkeletonMisfitDetail", "The montage uses skeleton {0}. Nothing plays."), FText::FromName(Montage->GetSkeleton()->GetFName()));
		return Plan;
	}

	const int32 NumSteps = Path.Nodes.Num();
	Plan.Steps.Reserve(NumSteps);
	TArray<FText> TransitionLines;
	const FVA_NodeTransitionRule* EntryRule = nullptr;
	for (int32 StepIndex = 0; StepIndex < NumSteps; ++StepIndex)
	{
		const int32 NodeIndex = Path.Nodes[StepIndex];
		const UVA_GraphNodeInfo& Info = *CastChecked<UVA_GraphNodeInfo>(Graph.Nodes[NodeIndex].NodeInfo);
		const bool bLast = StepIndex == NumSteps - 1;

		const FVA_NodeTransitionRule* NextRule = bLast ? nullptr : &Info.Transitions[Path.Rules[StepIndex]];
		FVA_ComboPreviewStep& Step = Plan.Steps.Add_GetRef(MakeStep(Info, NextRule, EntryRule));
		EntryRule = NextRule;
		Step.NodeIndex = NodeIndex;
		Step.RuleIndex = bLast ? INDEX_NONE : Path.Rules[StepIndex];

		const FText Label = VA_GraphValidation::GetNodeLabel(Graph.Nodes, NodeIndex);
		Step.StatusText = FText::Format(LOCTEXT("Status", "{0} ({1} of {2})"), Label, StepIndex + 1, NumSteps);
		if (!bLast)
		{
			Step.TransitionText = MakeTransitionText(Label, VA_GraphValidation::GetNodeLabel(Graph.Nodes, Path.Nodes[StepIndex + 1]), Step);
			TransitionLines.Add(Step.TransitionText);
		}
	}
	Plan.TransitionsText = FText::Join(FText::FromString(TEXT("\n")), TransitionLines);

	const FVA_ComboPreviewStep& LastStep = Plan.Steps.Last();
	Plan.RestartTime = LastStep.NextStartTime + (LastStep.Montage ? LastStep.Montage->BlendOut.GetBlendTime() : 0.f) + RestartPause;
	return Plan;
}

#undef LOCTEXT_NAMESPACE
