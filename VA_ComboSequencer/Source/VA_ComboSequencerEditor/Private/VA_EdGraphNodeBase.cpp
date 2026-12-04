// Copyright (c) 2026 Vanan Andreas.

#include "VA_EdGraphNodeBase.h"

#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "Framework/Commands/UIAction.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_GraphNodeInfoBase.h"
#include "ScopedTransaction.h"
#include "Textures/SlateIcon.h"
#include "ToolMenuSection.h"
#include "VA_ComboBreakpointSettings.h"
#include "VA_ComboGraphPresentation.h"
#include "VA_ComboSequencerEditorStyle.h"

#define LOCTEXT_NAMESPACE "VA_EdGraphNodeBase"

const FName UVA_EdGraphNodeBase::InputPinCategory(TEXT("Inputs"));
const FName UVA_EdGraphNodeBase::OutputPinCategory(TEXT("Outputs"));
const FName UVA_EdGraphNodeBase::ComboPinSubCategory(TEXT("ComboPin"));
const FName UVA_EdGraphNodeBase::StartPinSubCategory(TEXT("StartPin"));
const FName UVA_EdGraphNodeBase::EndPinSubCategory(TEXT("EndPin"));
const FName UVA_EdGraphNodeBase::TransitionPinSubCategory(TEXT("TransitionNodePin"));

void UVA_EdGraphNodeBase::PostPlacedNewNode()
{
	Super::PostPlacedNewNode();

	InitNodeInfo();
}

void UVA_EdGraphNodeBase::PostPasteNode()
{
	Super::PostPasteNode();

	// A pasted node starts as a new node: a new editor guid, its own node info copy with a new guid, and no breakpoint
	CreateNewGuid();
	if (NodeInfo)
	{
		if (NodeInfo->GetOuter() != this)
		{
			NodeInfo = DuplicateObject(NodeInfo.Get(), this);
		}
		NodeInfo->SetFlags(RF_Transactional);
		NodeInfo->NodeGuid = FGuid::NewGuid();
	}

	bHasBreakpoint = false;
	bDebugIsCurrentNode = false;
}

void UVA_EdGraphNodeBase::InitNodeInfo()
{
	const UClass* NodeInfoClass = GetNodeInfoClass();
	NodeInfo = NodeInfoClass ? NewObject<UVA_GraphNodeInfoBase>(this, NodeInfoClass, NAME_None, RF_Transactional) : nullptr;
	if (NodeInfo)
	{
		NodeInfo->NodeGuid = FGuid::NewGuid();
	}
}

void UVA_EdGraphNodeBase::SetNodeInfo(UVA_GraphNodeInfoBase* InNodeInfo)
{
	NodeInfo = InNodeInfo;
	if (NodeInfo)
	{
		NodeInfo->SetFlags(RF_Transactional);
	}
}

const FVA_ComboNodePresentation& UVA_EdGraphNodeBase::GetPresentation() const
{
	if (!Presentation)
	{
		Presentation = MakeShared<FVA_ComboNodePresentation>(
			VA_ComboGraphPresentation::MakeNodePresentation(Cast<UVA_GraphNodeInfo>(NodeInfo), TConstArrayView<FVA_GraphIssue>()));
	}
	return *Presentation;
}

UEdGraphPin* UVA_EdGraphNodeBase::GetInputPin() const
{
	for (UEdGraphPin* Pin : Pins)
	{
		if (Pin && Pin->Direction == EGPD_Input)
		{
			return Pin;
		}
	}

	return nullptr;
}

UVA_GraphAsset* UVA_EdGraphNodeBase::GetGraphAsset() const
{
	const UEdGraph* Graph = GetGraph();
	return Graph ? Cast<UVA_GraphAsset>(Graph->GetOuter()) : nullptr;
}

void UVA_EdGraphNodeBase::ToggleBreakpoint()
{
	const UVA_GraphAsset* Asset = GetGraphAsset();
	if (!Asset || !NodeInfo)
	{
		return;
	}

	UVA_ComboBreakpointSettings* Settings = UVA_ComboBreakpointSettings::Get();
	Settings->ToggleBreakpoint(*Asset, NodeInfo->NodeGuid);
	bHasBreakpoint = Settings->HasBreakpoint(*Asset, NodeInfo->NodeGuid);

	GetGraph()->NotifyGraphChanged();
}

void UVA_EdGraphNodeBase::RemoveBreakpoint()
{
	const UVA_GraphAsset* Asset = GetGraphAsset();
	if (bHasBreakpoint && Asset && NodeInfo)
	{
		UVA_ComboBreakpointSettings::Get()->RemoveBreakpoint(*Asset, NodeInfo->NodeGuid);
	}

	bHasBreakpoint = false;
}

UEdGraphPin* UVA_EdGraphNodeBase::CreateGraphPin(EEdGraphPinDirection Direction, FName PinSubCategory, FName PinName)
{
	return CreatePin(Direction, Direction == EGPD_Input ? InputPinCategory : OutputPinCategory, PinSubCategory, PinName);
}

void UVA_EdGraphNodeBase::AddDeleteNodeMenuEntry(FToolMenuSection& Section) const
{
	TWeakObjectPtr<UVA_EdGraphNodeBase> WeakNode = const_cast<UVA_EdGraphNodeBase*>(this);
	Section.AddMenuEntry(TEXT("DeleteEntry"), LOCTEXT("DeleteNode", "Delete Node"), LOCTEXT("DeleteNodeTooltip", "Deletes the node"),
		FSlateIcon(FVA_ComboSequencerEditorStyle::StyleSetName, FVA_ComboSequencerEditorStyle::NodeDeleteNodeIcon),
		FUIAction(FExecuteAction::CreateLambda(
			[WeakNode]()
			{
				UVA_EdGraphNodeBase* Node = WeakNode.Get();
				UEdGraph* Graph = Node ? Node->GetGraph() : nullptr;
				if (!Graph)
				{
					return;
				}

				const FScopedTransaction Transaction(LOCTEXT("DeleteNodeTransaction", "Delete Node"));
				Node->RemoveBreakpoint();
				Graph->Modify();
				Node->Modify();
				Node->DestroyNode();
			})));
}

#undef LOCTEXT_NAMESPACE
