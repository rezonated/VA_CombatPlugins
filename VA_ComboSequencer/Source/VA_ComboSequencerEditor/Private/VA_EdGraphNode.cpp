// Copyright (c) 2026 Vanan Andreas.

#include "VA_EdGraphNode.h"

#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "Execution/VA_ComboExecutor.h"
#include "Execution/VA_ComboNodeExecutionSettings.h"
#include "Framework/Commands/UIAction.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Textures/SlateIcon.h"
#include "ToolMenu.h"
#include "UObject/UObjectHash.h"
#include "VA_ComboGraphNode.h"
#include "VA_ComboSequencerEditorStyle.h"

#define LOCTEXT_NAMESPACE "VA_EdGraphNode"

namespace VA_EdGraphNodePrivate
{
	// Settings class of the executor the runtime would pick, with the same class filter as UVA_ComboComponent.
	// CanExecuteFor needs a component instance, so priority alone decides here.
	TSubclassOf<UVA_ComboNodeExecutionSettings> FindExecutionSettingsClass()
	{
		TArray<UClass*> ExecutorClasses;
		GetDerivedClasses(UVA_ComboExecutor::StaticClass(), ExecutorClasses, true);

		const UVA_ComboExecutor* BestExecutor = nullptr;
		for (const UClass* ExecutorClass : ExecutorClasses)
		{
			if (ExecutorClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
			{
				continue;
			}

			const FString ClassName = ExecutorClass->GetName();
			if (ClassName.StartsWith(TEXT("SKEL_")) || ClassName.StartsWith(TEXT("REINST_")))
			{
				continue;
			}

			const UVA_ComboExecutor* Executor = ExecutorClass->GetDefaultObject<UVA_ComboExecutor>();
			if (Executor && (!BestExecutor || Executor->GetPriority() > BestExecutor->GetPriority()))
			{
				BestExecutor = Executor;
			}
		}

		return BestExecutor ? BestExecutor->GetNodeSettingsClass() : nullptr;
	}

	FName GetOutputPinName(int32 TransitionIndex)
	{
		return FName(*FString::Printf(TEXT("Out%d"), TransitionIndex));
	}
} // namespace VA_EdGraphNodePrivate

void UVA_EdGraphNode::AllocateDefaultPins()
{
	CreateGraphPin(EGPD_Input, ComboPinSubCategory, TEXT("In"));
	SyncPinsWithTransitions();
}

void UVA_EdGraphNode::ReconstructNode()
{
	SyncPinsWithTransitions();
}

void UVA_EdGraphNode::PostPlacedNewNode()
{
	Super::PostPlacedNewNode();

	if (UVA_GraphNodeInfo* Info = GetComboNodeInfo())
	{
		Info->Transitions.AddDefaulted();
	}
}

FText UVA_EdGraphNode::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	const UVA_GraphNodeInfo* Info = GetComboNodeInfo();
	return Info && !Info->NodeName.IsNone() ? FText::FromName(Info->NodeName) : LOCTEXT("ComboNodeTitle", "Combo Node");
}

void UVA_EdGraphNode::GetNodeContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const
{
	TWeakObjectPtr<UVA_EdGraphNode> WeakNode = const_cast<UVA_EdGraphNode*>(this);

	FToolMenuSection& Section = Menu->AddSection(TEXT("VA_ComboNodeActions"), LOCTEXT("ComboNodeActions", "Combo Node Actions"));
	Section.AddMenuEntry(TEXT("AddPinEntry"), LOCTEXT("AddTransition", "Add Transition"), LOCTEXT("AddTransitionTooltip", "Creates a new transition"),
		FSlateIcon(FVA_ComboSequencerEditorStyle::StyleSetName, FVA_ComboSequencerEditorStyle::NodeAddPinIcon),
		FUIAction(FExecuteAction::CreateLambda(
			[WeakNode]()
			{
				if (UVA_EdGraphNode* Node = WeakNode.Get())
				{
					Node->AddTransition();
				}
			})));

	Section.AddMenuEntry(TEXT("DeletePinEntry"), LOCTEXT("DeleteTransition", "Delete Transition"),
		LOCTEXT("DeleteTransitionTooltip", "Deletes the last transition"),
		FSlateIcon(FVA_ComboSequencerEditorStyle::StyleSetName, FVA_ComboSequencerEditorStyle::NodeDeletePinIcon),
		FUIAction(FExecuteAction::CreateLambda(
			[WeakNode]()
			{
				if (UVA_EdGraphNode* Node = WeakNode.Get())
				{
					Node->RemoveLastTransition();
				}
			})));

	AddDeleteNodeMenuEntry(Section);

	FToolMenuSection& BreakpointSection = Menu->AddSection(TEXT("VA_ComboNodeBreakpoints"), LOCTEXT("Breakpoints", "Breakpoints"));
	BreakpointSection.AddMenuEntry(TEXT("ToggleBreakpoint"),
		bHasBreakpoint ? LOCTEXT("RemoveBreakpoint", "Remove Breakpoint") : LOCTEXT("AddBreakpoint", "Add Breakpoint"),
		LOCTEXT("ToggleBreakpointTooltip", "Pause PIE when this node starts"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(),
			bHasBreakpoint ? TEXT("BTEditor.DebuggerOverlay.Breakpoint.Disabled") : TEXT("BTEditor.DebuggerOverlay.Breakpoint.Enabled")),
		FUIAction(FExecuteAction::CreateLambda(
			[WeakNode]()
			{
				if (UVA_EdGraphNode* Node = WeakNode.Get())
				{
					Node->ToggleBreakpoint();
				}
			})));
}

TSubclassOf<UVA_GraphNodeInfoBase> UVA_EdGraphNode::GetNodeInfoClass() const
{
	return UVA_GraphNodeInfo::StaticClass();
}

void UVA_EdGraphNode::InitNodeInfo()
{
	Super::InitNodeInfo();

	UVA_GraphNodeInfo* Info = GetComboNodeInfo();
	const UClass* SettingsClass = VA_EdGraphNodePrivate::FindExecutionSettingsClass();
	if (Info && SettingsClass && !SettingsClass->HasAnyClassFlags(CLASS_Abstract))
	{
		Info->ExecutionSettings = NewObject<UVA_ComboNodeExecutionSettings>(Info, SettingsClass, NAME_None, RF_Transactional);
	}
}

void UVA_EdGraphNode::SyncPinsWithTransitions()
{
	UVA_GraphNodeInfo* Info = GetComboNodeInfo();
	const int32 NumTransitions = Info ? Info->Transitions.Num() : 0;

	// Every rule needs an id of its own. Duplicate and paste copy the id, so a repeated id is replaced on the later rule.
	bool bModifiedInfo = false;
	for (int32 RuleIndex = 0; RuleIndex < NumTransitions; ++RuleIndex)
	{
		FGuid& EditorId = Info->Transitions[RuleIndex].EditorId;
		bool bNeedsNewId = !EditorId.IsValid();
		for (int32 EarlierIndex = 0; EarlierIndex < RuleIndex && !bNeedsNewId; ++EarlierIndex)
		{
			bNeedsNewId = Info->Transitions[EarlierIndex].EditorId == EditorId;
		}

		if (bNeedsNewId)
		{
			if (!bModifiedInfo)
			{
				Info->Modify();
				bModifiedInfo = true;
			}
			EditorId = FGuid::NewGuid();
		}
	}

	// Each rule keeps the output pin whose PersistentGuid matches its id, so the pin's links follow the rule through any array edit
	TArray<UEdGraphPin*, TInlineAllocator<8>> UnmatchedOutputs;
	for (UEdGraphPin* Pin : Pins)
	{
		if (Pin->Direction == EGPD_Output)
		{
			UnmatchedOutputs.Add(Pin);
		}
	}

	TArray<UEdGraphPin*, TInlineAllocator<8>> RuleOutputs;
	RuleOutputs.Init(nullptr, NumTransitions);
	bool bPinsChanged = UnmatchedOutputs.Num() != NumTransitions;
	for (int32 RuleIndex = 0; RuleIndex < NumTransitions; ++RuleIndex)
	{
		const FGuid& EditorId = Info->Transitions[RuleIndex].EditorId;
		const int32 MatchIndex = UnmatchedOutputs.IndexOfByPredicate([&EditorId](const UEdGraphPin* Pin) { return Pin && Pin->PersistentGuid == EditorId; });
		bPinsChanged |= MatchIndex != RuleIndex;
		if (MatchIndex != INDEX_NONE)
		{
			RuleOutputs[RuleIndex] = UnmatchedOutputs[MatchIndex];
			UnmatchedOutputs[MatchIndex] = nullptr;
		}
	}

	if (bPinsChanged)
	{
		// Records the pins in an open transaction without marking the package dirty, so building the graph on open leaves it clean
		Modify(false);

		for (UEdGraphPin* Pin : UnmatchedOutputs)
		{
			if (Pin)
			{
				Pin->BreakAllPinLinks();
				RemovePin(Pin);
			}
		}

		for (int32 RuleIndex = 0; RuleIndex < NumTransitions; ++RuleIndex)
		{
			if (!RuleOutputs[RuleIndex])
			{
				RuleOutputs[RuleIndex] = CreateGraphPin(EGPD_Output, ComboPinSubCategory, NAME_None);
				RuleOutputs[RuleIndex]->PersistentGuid = Info->Transitions[RuleIndex].EditorId;
			}
		}

		// The other pins first in their order, then the outputs in rule order, which the asset save relies on
		TArray<UEdGraphPin*> OrderedPins;
		OrderedPins.Reserve(Pins.Num());
		for (UEdGraphPin* Pin : Pins)
		{
			if (Pin->Direction != EGPD_Output)
			{
				OrderedPins.Add(Pin);
			}
		}
		OrderedPins.Append(RuleOutputs);
		Pins = MoveTemp(OrderedPins);
	}

	int32 OutputIndex = 0;
	for (UEdGraphPin* Pin : Pins)
	{
		if (Pin->Direction == EGPD_Output)
		{
			Pin->PinName = VA_EdGraphNodePrivate::GetOutputPinName(OutputIndex++);
		}
	}

	if (const TSharedPtr<SVA_ComboGraphNode> NodeWidget = CachedNodeWidget.Pin())
	{
		NodeWidget->UpdateGraphNode();
	}
}

void UVA_EdGraphNode::OnPropertiesChanged(const FPropertyChangedEvent& Event)
{
	// Rule ids carry the links through every array edit, including moves, which have no array index in the event
	SyncPinsWithTransitions();
}

UVA_GraphNodeInfo* UVA_EdGraphNode::GetComboNodeInfo() const
{
	return Cast<UVA_GraphNodeInfo>(NodeInfo);
}

void UVA_EdGraphNode::AddTransition()
{
	UVA_GraphNodeInfo* Info = GetComboNodeInfo();
	if (!Info)
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("AddTransitionTransaction", "Add Transition"));
	Modify();
	Info->Modify();
	Info->Transitions.AddDefaulted();
	SyncPinsWithTransitions();
	GetGraph()->NotifyGraphChanged();
}

void UVA_EdGraphNode::RemoveLastTransition()
{
	UVA_GraphNodeInfo* Info = GetComboNodeInfo();
	if (!Info || Info->Transitions.IsEmpty())
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("DeleteTransitionTransaction", "Delete Transition"));
	Modify();
	Info->Modify();
	Info->Transitions.RemoveAt(Info->Transitions.Num() - 1);
	SyncPinsWithTransitions();
	GetGraph()->NotifyGraphChanged();
}

#undef LOCTEXT_NAMESPACE
