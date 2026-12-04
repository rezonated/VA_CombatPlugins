// Copyright (c) 2026 Vanan Andreas.

#include "Graph/VA_GraphValidation.h"

#if WITH_EDITOR

#include "Algo/Count.h"
#include "Animation/AnimBlueprintGeneratedClass.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifies/VA_AnimNotify_ComboEvent.h"
#include "Animation/AnimNotifyStates/VA_AnimNotifyState_Tags.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/SkeletalMesh.h"
#include "EnhancedActionKeyMapping.h"
#include "Graph/TransitionValidators/VA_TransitionValidator.h"
#include "Graph/VA_ComboHitWindows.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_GraphTransitionNodeInfo.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Payloads/VA_ComboPayload.h"
#include "UObject/Package.h"
#include "VA_ComboSequencerTags.h"

#define LOCTEXT_NAMESPACE "VA_GraphValidation"

namespace VA_GraphValidationPrivate
{
	using FActionKeys = TMap<const UInputAction*, TArray<FKey, TInlineAllocator<4>>>;

	// UVA_GraphAsset::GetOutputTarget over the input's arrays
	int32 GetOutputTarget(const FVA_GraphValidationInput& Input, int32 NodeIndex, int32 OutputIndex)
	{
		if (!Input.Nodes.IsValidIndex(NodeIndex) || OutputIndex < 0 || OutputIndex >= Input.Nodes[NodeIndex].NumOutputs)
		{
			return INDEX_NONE;
		}

		const int32 EdgeIndex = Input.Nodes[NodeIndex].FirstOutput + OutputIndex;
		const int32 Target = Input.OutputTargets.IsValidIndex(EdgeIndex) ? Input.OutputTargets[EdgeIndex] : INDEX_NONE;
		return Input.Nodes.IsValidIndex(Target) ? Target : INDEX_NONE;
	}

	// The info of a transition node that links to another combo asset, nullptr for other nodes
	const UVA_GraphTransitionNodeInfo* GetLinkInfo(const FVA_GraphNode& Node)
	{
		const UVA_GraphTransitionNodeInfo* Info =
			Node.NodeType == EVA_GraphNodeType::TransitionNode ? Cast<UVA_GraphTransitionNodeInfo>(Node.NodeInfo) : nullptr;
		return Info && Info->TargetGraph ? Info : nullptr;
	}

	// UVA_GraphAsset::GetLinkTarget, except that a link to Input.Asset enters Input. OutAsset gets the entered asset, nullptr for Input.
	int32 GetLinkTarget(const FVA_GraphValidationInput& Input, const UVA_GraphTransitionNodeInfo& Info, const UVA_GraphAsset*& OutAsset)
	{
		if (Info.TargetGraph.Get() != Input.Asset)
		{
			OutAsset = Info.TargetGraph.Get();
			return UVA_GraphAsset::GetLinkTarget(Info);
		}

		OutAsset = nullptr;
		if (!Info.TargetNodeGuid.IsValid())
		{
			return GetOutputTarget(Input, Input.StartNodeIndex, 0);
		}
		return Input.Nodes.IndexOfByPredicate([&Info](const FVA_GraphNode& Node) { return Node.NodeInfo && Node.NodeInfo->NodeGuid == Info.TargetNodeGuid; });
	}

	// Where a way through transition nodes ends
	struct FChainEnd
	{
		// The asset of NodeIndex, nullptr for Input
		const UVA_GraphAsset* Asset = nullptr;

		// The first node that is not a transition node, INDEX_NONE when a target is missing or the way is too long
		int32 NodeIndex = INDEX_NONE;

		// The last transition node of Input passed, INDEX_NONE without one
		int32 LastHop = INDEX_NONE;

		bool bPassedLink = false;

		// The way passes more than UVA_GraphAsset::MaxTransitionChain transition nodes, as a loop does
		bool bTooLong = false;
	};

	// Follows NodeIndex of Input through transition nodes as UVA_GraphAsset::FollowTransitions does. Without bFollowLinks a link ends the way.
	FChainEnd FollowChain(const FVA_GraphValidationInput& Input, int32 NodeIndex, bool bFollowLinks)
	{
		FChainEnd End;
		End.NodeIndex = NodeIndex;
		for (int32 Passed = 0;; ++Passed)
		{
			const FVA_GraphNode* Node = VA_GraphValidation::GetNode(Input, End.Asset, End.NodeIndex);
			if (!Node || Node->NodeType != EVA_GraphNodeType::TransitionNode)
			{
				End.NodeIndex = Node ? End.NodeIndex : INDEX_NONE;
				return End;
			}
			if (Passed == UVA_GraphAsset::MaxTransitionChain)
			{
				End.NodeIndex = INDEX_NONE;
				End.LastHop = INDEX_NONE;
				End.bTooLong = true;
				return End;
			}

			End.LastHop = End.Asset ? End.LastHop : End.NodeIndex;
			const UVA_GraphTransitionNodeInfo* LinkInfo = GetLinkInfo(*Node);
			if (!LinkInfo)
			{
				End.NodeIndex = End.Asset ? End.Asset->GetOutputTarget(End.NodeIndex, 0) : GetOutputTarget(Input, End.NodeIndex, 0);
			}
			else if (bFollowLinks)
			{
				End.bPassedLink = true;
				End.NodeIndex = GetLinkTarget(Input, *LinkInfo, End.Asset);
			}
			else
			{
				End.NodeIndex = INDEX_NONE;
				return End;
			}
		}
	}

	// GetNodeLabel for a node of Input, GetLinkedNodeLabel for a node of another asset
	FText GetChainNodeLabel(const FVA_GraphValidationInput& Input, const UVA_GraphAsset* Asset, int32 NodeIndex)
	{
		return Asset ? VA_GraphValidation::GetLinkedNodeLabel(*Asset, NodeIndex) : VA_GraphValidation::GetNodeLabel(Input.Nodes, NodeIndex);
	}

	bool HasTrigger(const FVA_NodeTransitionRule& Rule)
	{
		return Rule.InputAction || Rule.GameplayEvent.IsValid();
	}

	bool HasConditions(const FVA_NodeTransitionRule& Rule)
	{
		return !Rule.OwnerMustHaveTags.IsEmpty() || !Rule.OwnerMustNotHaveTags.IsEmpty()
			|| Rule.TransitionValidators.ContainsByPredicate([](const TObjectPtr<UVA_TransitionValidator>& Validator) { return Validator != nullptr; });
	}

	// AI is excused from input actions (UVA_ComboComponent::ValidateTransition), so such a rule passes for AI whenever it is checked. CheckShadowing
	// asks this only of earlier rules whose direction and modifier hold wherever the later rule's do.
	bool AlwaysPassesForAI(const FVA_NodeTransitionRule& Rule)
	{
		return !HasConditions(Rule) && !Rule.GameplayEvent.IsValid();
	}

	// True when every movement direction and modifier state that passes Rule's direction and modifier conditions also passes Earlier's. Neutral is
	// the same in both direction spaces.
	bool CoversInputConditions(const FVA_NodeTransitionRule& Earlier, const FVA_NodeTransitionRule& Rule)
	{
		const bool bSameDirection =
			Earlier.Direction == Rule.Direction && (Rule.Direction == EVA_ComboInputDirection::Neutral || Earlier.DirectionSpace == Rule.DirectionSpace);
		const bool bDirectionCovered = Earlier.Direction == EVA_ComboInputDirection::Any || bSameDirection;
		return bDirectionCovered && (!Earlier.ModifierAction || Earlier.ModifierAction == Rule.ModifierAction);
	}

	void AddIssue(TArray<FVA_GraphIssue>& Issues, int32 NodeIndex, int32 RuleIndex, EVA_GraphIssueSeverity Severity, FText Message)
	{
		FVA_GraphIssue& Issue = Issues.AddDefaulted_GetRef();
		Issue.Message = MoveTemp(Message);
		Issue.NodeIndex = NodeIndex;
		Issue.RuleIndex = RuleIndex;
		Issue.Severity = Severity;
	}

	FText HoldSeconds(float Value)
	{
		const FNumberFormattingOptions Options = FNumberFormattingOptions().SetMinimumFractionalDigits(1).SetMaximumFractionalDigits(2);
		return FText::AsNumber(Value, &Options);
	}

	// A press or an event resolves to the first rule with that trigger whose conditions pass when the transition is applied
	// (UVA_ComboComponent::FindPendingRule), also after the interrupt it caused. At a natural node end the first rule that passes ValidateTransition
	// is taken (ProceedAfterNode), so an earlier rule without trigger and conditions wins over later rules that cannot interrupt. Only rules without
	// tag or validator conditions shadow later ones, and only when their direction and modifier pass wherever the later rule's do. A charged
	// action resolves at release to the highest level reached, by rule order within a level and without its TriggerEvent
	// (UVA_ComboComponent::ResolveChargeRule), so only an earlier rule at the same hold time shadows it.
	void CheckShadowing(TConstArrayView<FVA_NodeTransitionRule> Rules, int32 NodeIndex, int32 RuleIndex, TArray<FVA_GraphIssue>& OutIssues)
	{
		const FVA_NodeTransitionRule& Rule = Rules[RuleIndex];
		const bool bCharged = VA_GraphValidation::IsChargedAction(Rules, Rule.InputAction);
		int32 AutoShadow = INDEX_NONE;
		int32 InputShadow = INDEX_NONE;
		int32 EventShadow = INDEX_NONE;
		bool bEarlierAlwaysPassesForAI = false;
		for (int32 EarlierIndex = 0; EarlierIndex < RuleIndex; ++EarlierIndex)
		{
			const FVA_NodeTransitionRule& Earlier = Rules[EarlierIndex];
			if (HasConditions(Earlier) || !CoversInputConditions(Earlier, Rule))
			{
				continue;
			}
			if (AutoShadow == INDEX_NONE && !HasTrigger(Earlier))
			{
				AutoShadow = EarlierIndex;
			}
			if (InputShadow == INDEX_NONE && Rule.InputAction && Earlier.InputAction == Rule.InputAction
				&& (bCharged ? Earlier.HoldTime == Rule.HoldTime : Earlier.TriggerEvent == Rule.TriggerEvent))
			{
				InputShadow = EarlierIndex;
			}
			if (EventShadow == INDEX_NONE && Rule.GameplayEvent.IsValid() && Earlier.GameplayEvent.IsValid()
				&& Rule.GameplayEvent.MatchesTag(Earlier.GameplayEvent))
			{
				EventShadow = EarlierIndex;
			}
			bEarlierAlwaysPassesForAI |= AlwaysPassesForAI(Earlier);
		}

		const bool bCanInterrupt = Rule.bTransitionInterrupts && HasTrigger(Rule);
		if (AutoShadow != INDEX_NONE && !bCanInterrupt)
		{
			const FText Message =
				VA_ComboInputConditions::HasInputConditions(Rules[AutoShadow])
					? LOCTEXT("ShadowedByAutoWithInput", "Transition {0} is never taken. Transition {1} has no input, event or tag condition, and its "
														 "direction and modifier hold whenever those of transition {0} do, so it is taken first when "
														 "the node ends.")
					: LOCTEXT("ShadowedByAuto",
						  "Transition {0} is never taken. Transition {1} has no input, event or condition, so it is taken first when the node ends.");
			AddIssue(OutIssues, NodeIndex, RuleIndex, EVA_GraphIssueSeverity::Error, FText::Format(Message, RuleIndex + 1, AutoShadow + 1));
			return;
		}

		const bool bInputShadowed = !Rule.InputAction || InputShadow != INDEX_NONE;
		const bool bEventShadowed = !Rule.GameplayEvent.IsValid() || EventShadow != INDEX_NONE;
		if (!HasTrigger(Rule) || !bInputShadowed || !bEventShadowed)
		{
			return;
		}

		const int32 ShadowIndex = InputShadow != INDEX_NONE ? InputShadow : EventShadow;

		// AI passes an input-only rule without a press, but not an earlier rule that also has an event. AI holds no modifier.
		const bool bAIOnly = Rule.InputAction && !Rule.GameplayEvent.IsValid() && !Rule.ModifierAction && !bEarlierAlwaysPassesForAI;
		if (bAIOnly)
		{
			AddIssue(OutIssues, NodeIndex, RuleIndex, EVA_GraphIssueSeverity::Warning,
				FText::Format(
					LOCTEXT("ShadowedForPlayers", "Players never take transition {0}. Transition {1} matches the same input first. Only AI can take it."),
					RuleIndex + 1, ShadowIndex + 1));
		}
		else
		{
			const FText Message =
				VA_ComboInputConditions::HasInputConditions(Rules[ShadowIndex])
					? LOCTEXT("ShadowedWithInput", "Transition {0} is never taken. Transition {1} has the same input or event and no tag condition, and its "
												   "direction and modifier hold whenever those of transition {0} do, so it is taken first.")
					: LOCTEXT("Shadowed", "Transition {0} is never taken. Transition {1} has the same input or event and no conditions, so it is taken first.");
			AddIssue(OutIssues, NodeIndex, RuleIndex, EVA_GraphIssueSeverity::Error, FText::Format(Message, RuleIndex + 1, ShadowIndex + 1));
		}
	}

	void CheckKeys(TConstArrayView<FVA_NodeTransitionRule> Rules, int32 NodeIndex, int32 RuleIndex, const FActionKeys& ActionKeys,
		const UInputMappingContext& KeyMappingContext, TArray<FVA_GraphIssue>& OutIssues)
	{
		const UInputAction* Modifier = Rules[RuleIndex].ModifierAction;
		if (Modifier && !ActionKeys.Contains(Modifier))
		{
			AddIssue(OutIssues, NodeIndex, RuleIndex, EVA_GraphIssueSeverity::Warning,
				FText::Format(LOCTEXT("NoModifierKey", "Transition {0}: modifier action {1} has no key in {2}, so players cannot hold it."), RuleIndex + 1,
					FText::FromName(Modifier->GetFName()), FText::FromName(KeyMappingContext.GetFName())));
		}

		const UInputAction* Action = Rules[RuleIndex].InputAction;
		if (!Action)
		{
			return;
		}

		const TArray<FKey, TInlineAllocator<4>>* Keys = ActionKeys.Find(Action);
		if (!Keys)
		{
			AddIssue(OutIssues, NodeIndex, RuleIndex, EVA_GraphIssueSeverity::Warning,
				FText::Format(LOCTEXT("NoKey", "Transition {0}: action {1} has no key in {2}."), RuleIndex + 1, FText::FromName(Action->GetFName()),
					FText::FromName(KeyMappingContext.GetFName())));
			return;
		}

		for (int32 EarlierIndex = 0; EarlierIndex < RuleIndex; ++EarlierIndex)
		{
			const UInputAction* EarlierAction = Rules[EarlierIndex].InputAction;
			const TArray<FKey, TInlineAllocator<4>>* EarlierKeys = EarlierAction && EarlierAction != Action ? ActionKeys.Find(EarlierAction) : nullptr;
			const FKey* SharedKey = EarlierKeys ? Keys->FindByPredicate([EarlierKeys](const FKey& Key) { return EarlierKeys->Contains(Key); }) : nullptr;
			if (SharedKey)
			{
				AddIssue(OutIssues, NodeIndex, RuleIndex, EVA_GraphIssueSeverity::Warning,
					FText::Format(LOCTEXT("SharedKey", "Transitions {0} and {1} use different actions that share the key {2}."), EarlierIndex + 1,
						RuleIndex + 1, SharedKey->GetDisplayName()));
			}
		}
	}

	// UVA_ComboComponent::ExecuteCurrentNode stops the graph at a transition node without a target, and after a long chain of transition nodes
	void CheckTransitionNode(const FVA_GraphValidationInput& Input, int32 NodeIndex, TArray<FVA_GraphIssue>& OutIssues)
	{
		const UVA_GraphTransitionNodeInfo* LinkInfo = GetLinkInfo(Input.Nodes[NodeIndex]);
		const UVA_GraphAsset* LinkedAsset = nullptr;
		if ((LinkInfo ? GetLinkTarget(Input, *LinkInfo, LinkedAsset) : GetOutputTarget(Input, NodeIndex, 0)) != INDEX_NONE)
		{
			if (FollowChain(Input, NodeIndex, true).bTooLong)
			{
				AddIssue(OutIssues, NodeIndex, INDEX_NONE, EVA_GraphIssueSeverity::Error,
					FText::Format(LOCTEXT("TransitionLoop",
									  "From here the transition nodes and links loop, or pass more than {0} transition nodes in a row, so the combo stops."),
						UVA_GraphAsset::MaxTransitionChain));
			}
			return;
		}

		FText Message = LOCTEXT("NoTarget", "Its target node is not set or no longer exists, so the combo stops here.");
		if (LinkInfo)
		{
			const FText GraphName = FText::FromName(LinkInfo->TargetGraph->GetFName());
			Message =
				LinkInfo->TargetNodeGuid.IsValid()
					? FText::Format(LOCTEXT("LinkNodeMissing", "Its target node is not in {0}, so the combo stops here."), GraphName)
					: FText::Format(LOCTEXT("LinkStartWithoutLink", "It enters the first node of {0}, but Start in {0} has no link, so the combo stops here."),
						  GraphName);
		}
		AddIssue(OutIssues, NodeIndex, INDEX_NONE, EVA_GraphIssueSeverity::Error, MoveTemp(Message));
	}

	// The nodes of Input that links in other combo assets enter. The asset registry lists the packages that reference Input.Asset. Their combo
	// assets load, except while a package saves, which does not allow loading, so a save counts the links of loaded assets only.
	void GetLinkEntries(const FVA_GraphValidationInput& Input, TArray<int32, TInlineAllocator<8>>& OutEntries)
	{
		IAssetRegistry* AssetRegistry = Input.Asset ? IAssetRegistry::Get() : nullptr;
		if (!AssetRegistry)
		{
			return;
		}

		TArray<FName> Referencers;
		AssetRegistry->GetReferencers(Input.Asset->GetPackage()->GetFName(), Referencers);
		const bool bLoad = !UE::IsSavingPackage();
		TArray<FAssetData> ReferencerAssets;
		for (const FName Referencer : Referencers)
		{
			ReferencerAssets.Reset();
			AssetRegistry->GetAssetsByPackageName(Referencer, ReferencerAssets);
			for (const FAssetData& AssetData : ReferencerAssets)
			{
				if (!AssetData.IsInstanceOf<UVA_GraphAsset>())
				{
					continue;
				}

				const UVA_GraphAsset* Linking = Cast<UVA_GraphAsset>(bLoad ? AssetData.GetAsset() : AssetData.FastGetAsset());
				if (!Linking || Linking == Input.Asset)
				{
					continue;
				}

				for (const FVA_GraphNode& Node : Linking->Nodes)
				{
					const UVA_GraphTransitionNodeInfo* LinkInfo = GetLinkInfo(Node);
					const UVA_GraphAsset* LinkedAsset = nullptr;
					const int32 Entry = LinkInfo && LinkInfo->TargetGraph.Get() == Input.Asset ? GetLinkTarget(Input, *LinkInfo, LinkedAsset) : INDEX_NONE;
					if (Entry != INDEX_NONE)
					{
						OutEntries.AddUnique(Entry);
					}
				}
			}
		}
	}

	void CheckComboNode(const FVA_GraphValidationInput& Input, int32 NodeIndex, const UVA_GraphNodeInfo& Info, const USkeletalMesh* PreviewMesh,
		const FActionKeys& ActionKeys, TArray<FVA_GraphIssue>& OutIssues)
	{
		const UAnimMontage* Montage = Info.Montage;
		if (!Montage)
		{
			AddIssue(OutIssues, NodeIndex, INDEX_NONE, EVA_GraphIssueSeverity::Warning, LOCTEXT("NoMontage", "No montage is set."));
		}
		else if (PreviewMesh && !VA_GraphValidation::FitsPreviewMesh(*Montage, *PreviewMesh))
		{
			AddIssue(OutIssues, NodeIndex, INDEX_NONE, EVA_GraphIssueSeverity::Warning,
				FText::Format(LOCTEXT("SkeletonMismatch", "Montage {0} uses skeleton {1}, which does not fit preview mesh {2}."),
					FText::FromName(Montage->GetFName()), FText::FromName(Montage->GetSkeleton()->GetFName()), FText::FromName(PreviewMesh->GetFName())));
		}

		// A payload whose class is gone, for example from a disabled plugin, loads as null and does nothing
		for (int32 PayloadIndex = 0; PayloadIndex < Info.Payloads.Num(); ++PayloadIndex)
		{
			if (!Info.Payloads[PayloadIndex])
			{
				AddIssue(OutIssues, NodeIndex, INDEX_NONE, EVA_GraphIssueSeverity::Warning,
					FText::Format(
						LOCTEXT("EmptyPayload", "Payload {0} is empty or its class did not load, for example from a disabled plugin. It does nothing."),
						PayloadIndex + 1));
			}
		}

		// An event marker sets the earliest time the server accepts the follow-up of its event (UVA_GraphAsset::GetEventNotifyTime). A hit window
		// that raises the same event can hit before the marker, and the server rejects that follow-up once the timing credit runs out.
		TArray<FVA_ComboHitWindow> HitWindows;
		FVA_ComboHitWindows::Get(Montage, HitWindows);
		TArray<FGameplayTag, TInlineAllocator<2>> MarkedEvents;
		for (const FVA_ComboHitWindow& HitWindow : HitWindows)
		{
			const FGameplayTag Event = HitWindow.EventTag;
			const bool bMarked = Event.IsValid() && !MarkedEvents.Contains(Event)
							  && Montage->Notifies.ContainsByPredicate(
								  [&Event](const FAnimNotifyEvent& NotifyEvent)
								  {
									  const UVA_AnimNotify_ComboEvent* Marker = Cast<UVA_AnimNotify_ComboEvent>(NotifyEvent.Notify);
									  return Marker && Marker->EventTag.IsValid() && (Marker->EventTag.MatchesTag(Event) || Event.MatchesTag(Marker->EventTag));
								  });
			if (bMarked)
			{
				MarkedEvents.Add(Event);
				AddIssue(OutIssues, NodeIndex, INDEX_NONE, EVA_GraphIssueSeverity::Warning,
					FText::Format(LOCTEXT("MarkerAndHitWindow",
									  "Montage {0} raises event {1} from an event marker and from a hit window. The server times the follow-up from the "
									  "marker, so a hit before the marker can get the follow-up rejected. Remove one of the two."),
						FText::FromName(Montage->GetFName()), FText::FromName(Event.GetTagName())));
			}
		}

		const bool bMontageHasWindow = Montage && VA_GraphValidation::HasWindowNotify(*Montage);

		// A held press resolves at the node end at the latest, and counts from ChargePressLead before the node started
		const float NodeLength = Montage ? UVA_GraphAsset::GetBlendOutStartTime(Montage, UVA_GraphAsset::GetNodePlayRate(Info)) : 0.f;
		const TConstArrayView<FVA_NodeTransitionRule> Rules = Info.Transitions;
		TArray<int32, TInlineAllocator<8>> LastHops;
		for (int32 RuleIndex = 0; RuleIndex < Rules.Num(); ++RuleIndex)
		{
			const FVA_NodeTransitionRule& Rule = Rules[RuleIndex];

			// The node the rule enters, also through links to other combo assets
			const FChainEnd Entered = FollowChain(Input, GetOutputTarget(Input, NodeIndex, RuleIndex), true);
			const FVA_GraphNode* TargetNode = VA_GraphValidation::GetNode(Input, Entered.Asset, Entered.NodeIndex);
			const bool bEntersComboNode = TargetNode && TargetNode->NodeType == EVA_GraphNodeType::ComboNode;

			// A step through a link names the rule it took, so only a way without a link can be ambiguous
			const int32 LastHop = Entered.bPassedLink ? INDEX_NONE : Entered.LastHop;
			LastHops.Add(LastHop);

			// The executor starts the next node's montage at the rule's section, and at the montage start when the montage has no such section
			const UVA_GraphNodeInfo* TargetInfo = bEntersComboNode ? Cast<UVA_GraphNodeInfo>(TargetNode->NodeInfo) : nullptr;
			const UAnimMontage* TargetMontage = TargetInfo ? TargetInfo->Montage.Get() : nullptr;
			if (!Rule.StartSection.IsNone() && TargetMontage && TargetMontage->GetSectionIndex(Rule.StartSection) == INDEX_NONE)
			{
				AddIssue(OutIssues, NodeIndex, RuleIndex, EVA_GraphIssueSeverity::Error,
					FText::Format(LOCTEXT("MissingStartSection",
									  "Transition {0} starts {1} at section {2}, which montage {3} does not have. {1} starts at the montage start."),
						RuleIndex + 1, GetChainNodeLabel(Input, Entered.Asset, Entered.NodeIndex), FText::FromName(Rule.StartSection),
						FText::FromName(TargetMontage->GetFName())));
			}

			// A step through a transition node does not name its rule. The server takes the first rule of the node that reaches the step's last
			// transition node and passes its conditions (UVA_ComboComponent::ResolveStepOrigin), and starts the next node as that rule says.
			for (int32 EarlierIndex = 0; bEntersComboNode && LastHop != INDEX_NONE && EarlierIndex < RuleIndex; ++EarlierIndex)
			{
				const FVA_NodeTransitionRule& Earlier = Rules[EarlierIndex];
				if (LastHops[EarlierIndex] == LastHop
					&& (Earlier.StartSection != Rule.StartSection || Earlier.GetEntryBlendInTime() != Rule.GetEntryBlendInTime()))
				{
					AddIssue(OutIssues, NodeIndex, RuleIndex, EVA_GraphIssueSeverity::Warning,
						FText::Format(
							LOCTEXT("TransitionNodeEntryDiffers",
								"Transitions {0} and {1} both pass through {2} but start {3} with a different section or blend-in. A step through a "
								"transition node does not say which rule it took, so online the server uses the first of them whose conditions pass."),
							EarlierIndex + 1, RuleIndex + 1, VA_GraphValidation::GetNodeLabel(Input.Nodes, LastHop),
							GetChainNodeLabel(Input, Entered.Asset, Entered.NodeIndex)));
					break;
				}
			}

			if (Rule.HoldTime > 0.f && !Rule.InputAction)
			{
				AddIssue(OutIssues, NodeIndex, RuleIndex, EVA_GraphIssueSeverity::Error,
					FText::Format(LOCTEXT("HoldWithoutInput", "Transition {0} has a {1} s hold time but no input action, so nothing can be held."),
						RuleIndex + 1, HoldSeconds(Rule.HoldTime)));
			}
			else if (Montage && Rule.HoldTime > NodeLength + Info.ChargePressLead)
			{
				AddIssue(OutIssues, NodeIndex, RuleIndex, EVA_GraphIssueSeverity::Warning,
					FText::Format(LOCTEXT("UnreachableLevel",
									  "Transition {0} is never reached. Its {1} s hold is longer than the {2} s the node plays plus its {3} s press lead."),
						RuleIndex + 1, HoldSeconds(Rule.HoldTime), HoldSeconds(NodeLength), HoldSeconds(Info.ChargePressLead)));
			}

			// Only a press or an event can interrupt (UVA_ComboComponent::ApplyPendingTransition)
			if (Montage && !bMontageHasWindow && HasTrigger(Rule) && Rule.bTransitionInterrupts && Rule.bInterruptRequiresTransitionWindow)
			{
				AddIssue(OutIssues, NodeIndex, RuleIndex, EVA_GraphIssueSeverity::Error,
					FText::Format(
						LOCTEXT("NoWindow",
							"Transition {0} waits for a transition window, but montage {1} has no TransitionWindow notify. It never interrupts the node."),
						RuleIndex + 1, FText::FromName(Montage->GetFName())));
			}
			else if (!HasTrigger(Rule) && Rule.bTransitionInterrupts)
			{
				AddIssue(OutIssues, NodeIndex, RuleIndex, EVA_GraphIssueSeverity::Error,
					FText::Format(
						LOCTEXT("InterruptWithoutTrigger", "Transition {0} has no input or event, so it never interrupts and waits for the node to end."),
						RuleIndex + 1));
			}

			CheckShadowing(Rules, NodeIndex, RuleIndex, OutIssues);

			// A taken rule without a target stops the graph (UVA_ComboComponent::ProceedAfterNode)
			if (GetOutputTarget(Input, NodeIndex, RuleIndex) == INDEX_NONE)
			{
				if (HasTrigger(Rule))
				{
					AddIssue(OutIssues, NodeIndex, RuleIndex, EVA_GraphIssueSeverity::Error,
						FText::Format(LOCTEXT("UnconnectedTrigger", "Transition {0} is not connected. Its input or event ends the combo."), RuleIndex + 1));
				}
				else
				{
					AddIssue(OutIssues, NodeIndex, RuleIndex, EVA_GraphIssueSeverity::Warning,
						FText::Format(LOCTEXT("UnconnectedAuto", "Transition {0} is not connected. The combo ends when it is taken."), RuleIndex + 1));
				}
			}

			if (Input.KeyMappingContext)
			{
				CheckKeys(Rules, NodeIndex, RuleIndex, ActionKeys, *Input.KeyMappingContext, OutIssues);
			}
		}
	}
} // namespace VA_GraphValidationPrivate

void VA_GraphValidation::Validate(const FVA_GraphValidationInput& Input, TArray<FVA_GraphIssue>& OutIssues)
{
	using namespace VA_GraphValidationPrivate;

	OutIssues.Reset();

	FActionKeys ActionKeys;
	if (Input.KeyMappingContext)
	{
		for (const FEnhancedActionKeyMapping& Mapping : Input.KeyMappingContext->GetMappings())
		{
			if (Mapping.Action && Mapping.Key.IsValid())
			{
				ActionKeys.FindOrAdd(Mapping.Action).AddUnique(Mapping.Key);
			}
		}
	}

	const USkeletalMesh* PreviewMesh = GetPreviewMesh(Input);

	// The step carries one held bit per modifier action, in node and rule order (UVA_GraphAsset::GetModifierActions)
	TArray<const UInputAction*, TInlineAllocator<UVA_GraphAsset::MaxModifierActions>> ModifierActions;

	// Nodes reachable from Start and from the nodes that links in other combo assets enter, through rule outputs, transition-node targets and
	// links to this asset
	const int32 NumNodes = Input.Nodes.Num();
	TBitArray<> Reached(false, NumNodes);
	TArray<int32, TInlineAllocator<64>> Pending;
	auto Reach = [&Reached, &Pending](int32 NodeIndex)
	{
		if (NodeIndex != INDEX_NONE && !Reached[NodeIndex])
		{
			Reached[NodeIndex] = true;
			Pending.Add(NodeIndex);
		}
	};

	Reach(Input.Nodes.IsValidIndex(Input.StartNodeIndex) ? Input.StartNodeIndex : INDEX_NONE);
	TArray<int32, TInlineAllocator<8>> LinkEntries;
	GetLinkEntries(Input, LinkEntries);
	for (const int32 Entry : LinkEntries)
	{
		Reach(Entry);
	}
	while (!Pending.IsEmpty())
	{
		const int32 NodeIndex = Pending.Pop(EAllowShrinking::No);
		for (int32 OutputIndex = 0; OutputIndex < Input.Nodes[NodeIndex].NumOutputs; ++OutputIndex)
		{
			Reach(GetOutputTarget(Input, NodeIndex, OutputIndex));
		}

		const UVA_GraphTransitionNodeInfo* LinkInfo = GetLinkInfo(Input.Nodes[NodeIndex]);
		const UVA_GraphAsset* LinkedAsset = nullptr;
		const int32 LinkTarget = LinkInfo ? GetLinkTarget(Input, *LinkInfo, LinkedAsset) : INDEX_NONE;
		Reach(LinkedAsset ? INDEX_NONE : LinkTarget);
	}

	for (int32 NodeIndex = 0; NodeIndex < NumNodes; ++NodeIndex)
	{
		const FVA_GraphNode& Node = Input.Nodes[NodeIndex];
		if (Node.NodeType != EVA_GraphNodeType::StartNode && !Reached[NodeIndex])
		{
			AddIssue(OutIssues, NodeIndex, INDEX_NONE, EVA_GraphIssueSeverity::Warning, LOCTEXT("Unreachable", "No path from Start reaches this node."));
		}

		// UVA_ComboComponent::StartGraph does not run a graph whose Start has no link
		if (Node.NodeType == EVA_GraphNodeType::StartNode && NumNodes > 1 && GetOutputTarget(Input, NodeIndex, 0) == INDEX_NONE)
		{
			AddIssue(OutIssues, NodeIndex, INDEX_NONE, EVA_GraphIssueSeverity::Warning,
				LOCTEXT("StartWithoutLink", "Start has no link, so the combo never starts."));
		}

		// An asset-wide issue, on Start so it stays in node order
		if (Node.NodeType == EVA_GraphNodeType::StartNode && Input.PreviewAnimClass && PreviewMesh && !FitsPreviewMesh(*Input.PreviewAnimClass, *PreviewMesh))
		{
			AddIssue(OutIssues, NodeIndex, INDEX_NONE, EVA_GraphIssueSeverity::Warning,
				FText::Format(LOCTEXT("AnimClassMismatch", "Preview Anim Class {0} does not fit preview mesh {1}, so the Preview tab plays without it."),
					FText::FromName(Input.PreviewAnimClass->GetFName()), FText::FromName(PreviewMesh->GetFName())));
		}

		if (Node.NodeType == EVA_GraphNodeType::TransitionNode)
		{
			CheckTransitionNode(Input, NodeIndex, OutIssues);
		}

		const UVA_GraphNodeInfo* Info = Node.NodeType == EVA_GraphNodeType::ComboNode ? Cast<UVA_GraphNodeInfo>(Node.NodeInfo) : nullptr;
		if (Info)
		{
			CheckComboNode(Input, NodeIndex, *Info, PreviewMesh, ActionKeys, OutIssues);

			for (int32 RuleIndex = 0; RuleIndex < Info->Transitions.Num(); ++RuleIndex)
			{
				const UInputAction* Modifier = Info->Transitions[RuleIndex].ModifierAction;
				if (!Modifier || ModifierActions.Contains(Modifier))
				{
					continue;
				}

				ModifierActions.Add(Modifier);
				if (ModifierActions.Num() > UVA_GraphAsset::MaxModifierActions)
				{
					AddIssue(OutIssues, NodeIndex, RuleIndex, EVA_GraphIssueSeverity::Error,
						FText::Format(LOCTEXT("TooManyModifiers",
										  "Transition {0} uses modifier action {1}, and the asset's other rules already use {2} others. A combo step carries "
										  "at most {2}, so this transition never passes."),
							RuleIndex + 1, FText::FromName(Modifier->GetFName()), UVA_GraphAsset::MaxModifierActions));
				}
			}
		}
	}
}

void VA_GraphValidation::Validate(const UVA_GraphAsset& Asset, TArray<FVA_GraphIssue>& OutIssues)
{
	FVA_GraphValidationInput Input;
	Input.Asset = &Asset;
	Input.Nodes = Asset.Nodes;
	Input.OutputTargets = Asset.OutputTargets;
	Input.StartNodeIndex = Asset.StartNodeIndex;
	Input.KeyMappingContext = Asset.GetKeyDisplayMappingContext();
	Input.PreviewMesh = Asset.PreviewMesh;
	Input.PreviewAnimClass = Asset.PreviewAnimClass;
	Validate(Input, OutIssues);
}

bool VA_GraphValidation::FitsPreviewMesh(const UClass& AnimClass, const USkeletalMesh& PreviewMesh)
{
	const UAnimBlueprintGeneratedClass* Generated = Cast<UAnimBlueprintGeneratedClass>(&AnimClass);
	const USkeleton* TargetSkeleton = Generated ? Generated->TargetSkeleton.Get() : nullptr;
	return !TargetSkeleton || TargetSkeleton->IsCompatibleForEditor(PreviewMesh.GetSkeleton());
}

bool VA_GraphValidation::IsChargedAction(TConstArrayView<FVA_NodeTransitionRule> Rules, const UInputAction* Action)
{
	return Action && Rules.ContainsByPredicate([Action](const FVA_NodeTransitionRule& Rule) { return Rule.InputAction == Action && Rule.HoldTime > 0.f; });
}

void VA_GraphValidation::GetHoldTimes(
	TConstArrayView<FVA_NodeTransitionRule> Rules, const UInputAction* Action, TArray<float, TInlineAllocator<4>>& OutHoldTimes)
{
	OutHoldTimes.Reset();
	for (const FVA_NodeTransitionRule& Rule : Rules)
	{
		if (Action && Rule.InputAction == Action && Rule.HoldTime > 0.f)
		{
			OutHoldTimes.AddUnique(Rule.HoldTime);
		}
	}
	OutHoldTimes.Sort();
}

USkeletalMesh* VA_GraphValidation::GetPreviewMesh(const FVA_GraphValidationInput& Input)
{
	if (Input.PreviewMesh)
	{
		return Input.PreviewMesh;
	}

	for (const FVA_GraphNode& Node : Input.Nodes)
	{
		const UVA_GraphNodeInfo* Info = Node.NodeType == EVA_GraphNodeType::ComboNode ? Cast<UVA_GraphNodeInfo>(Node.NodeInfo) : nullptr;
		// The const getter loads the mesh without writing to the skeleton
		if (const USkeleton* Skeleton = Info && Info->Montage ? Info->Montage->GetSkeleton() : nullptr)
		{
			return Skeleton->GetPreviewMesh();
		}
	}

	return nullptr;
}

bool VA_GraphValidation::FitsPreviewMesh(const UAnimMontage& Montage, const USkeletalMesh& PreviewMesh)
{
	const USkeleton* MeshSkeleton = PreviewMesh.GetSkeleton();
	const USkeleton* MontageSkeleton = Montage.GetSkeleton();
	return !MeshSkeleton || !MontageSkeleton || MontageSkeleton == MeshSkeleton || MeshSkeleton->IsCompatibleForEditor(MontageSkeleton);
}

bool VA_GraphValidation::HasWindowNotify(const UAnimMontage& Montage)
{
	return Montage.Notifies.ContainsByPredicate(
		[](const FAnimNotifyEvent& NotifyEvent)
		{
			const UVA_AnimNotifyState_Tags* TagsNotify = Cast<UVA_AnimNotifyState_Tags>(NotifyEvent.NotifyStateClass);
			return TagsNotify && TagsNotify->Tags.HasTagExact(VA_ComboSequencerTags::State_TransitionWindow);
		});
}

int32 VA_GraphValidation::CountErrors(TConstArrayView<FVA_GraphIssue> Issues)
{
	return Algo::CountIf(Issues, [](const FVA_GraphIssue& Issue) { return Issue.Severity == EVA_GraphIssueSeverity::Error; });
}

int32 VA_GraphValidation::GetRuleTarget(
	const FVA_GraphValidationInput& Input, int32 NodeIndex, int32 RuleIndex, int32* OutLastHop, const UVA_GraphAsset** OutAsset)
{
	using namespace VA_GraphValidationPrivate;

	const FChainEnd End = FollowChain(Input, GetOutputTarget(Input, NodeIndex, RuleIndex), OutAsset != nullptr);
	if (OutLastHop)
	{
		*OutLastHop = End.LastHop;
	}
	if (OutAsset)
	{
		*OutAsset = End.Asset;
	}
	return End.NodeIndex;
}

const FVA_GraphNode* VA_GraphValidation::GetNode(const FVA_GraphValidationInput& Input, const UVA_GraphAsset* Asset, int32 NodeIndex)
{
	if (Asset)
	{
		return Asset->GetNode(NodeIndex);
	}
	return Input.Nodes.IsValidIndex(NodeIndex) ? &Input.Nodes[NodeIndex] : nullptr;
}

FText VA_GraphValidation::GetLinkedNodeLabel(const UVA_GraphAsset& Asset, int32 NodeIndex)
{
	return FText::Format(LOCTEXT("LinkedNodeLabel", "{0}: {1}"), FText::FromName(Asset.GetFName()), GetNodeLabel(Asset.Nodes, NodeIndex));
}

FText VA_GraphValidation::GetLinkLabel(const FVA_GraphValidationInput& Input, const UVA_GraphTransitionNodeInfo& Info)
{
	using namespace VA_GraphValidationPrivate;

	const UVA_GraphAsset* Graph = Info.TargetGraph.Get();
	if (!Graph)
	{
		return FText::GetEmpty();
	}

	const FText GraphName = FText::FromName(Graph->GetFName());
	if (!Info.TargetNodeGuid.IsValid())
	{
		return GraphName;
	}

	const UVA_GraphAsset* LinkedAsset = nullptr;
	const int32 Target = GetLinkTarget(Input, Info, LinkedAsset);
	if (Target == INDEX_NONE)
	{
		return FText::Format(LOCTEXT("MissingLinkLabel", "{0}: missing node"), GraphName);
	}

	const TConstArrayView<FVA_GraphNode> Nodes = LinkedAsset ? MakeConstArrayView(LinkedAsset->Nodes) : Input.Nodes;
	return FText::Format(LOCTEXT("LinkedNodeLabel", "{0}: {1}"), GraphName, GetNodeLabel(Nodes, Target));
}

FText VA_GraphValidation::GetNodeLabel(TConstArrayView<FVA_GraphNode> Nodes, int32 NodeIndex)
{
	if (!Nodes.IsValidIndex(NodeIndex))
	{
		return FText::GetEmpty();
	}

	const FVA_GraphNode& Node = Nodes[NodeIndex];
	if (Node.NodeInfo && !Node.NodeInfo->NodeName.IsNone())
	{
		return FText::FromName(Node.NodeInfo->NodeName);
	}

	switch (Node.NodeType)
	{
		case EVA_GraphNodeType::StartNode:
			return LOCTEXT("StartLabel", "Start");
		case EVA_GraphNodeType::ComboNode:
			return FText::Format(LOCTEXT("ComboLabel", "Combo node {0}"), NodeIndex);
		case EVA_GraphNodeType::TransitionNode:
			return FText::Format(LOCTEXT("TransitionLabel", "Transition node {0}"), NodeIndex);
		case EVA_GraphNodeType::EndNode:
			return FText::Format(LOCTEXT("EndLabel", "End node {0}"), NodeIndex);
		default:
			return FText::Format(LOCTEXT("NodeLabel", "Node {0}"), NodeIndex);
	}
}

#undef LOCTEXT_NAMESPACE

#endif
