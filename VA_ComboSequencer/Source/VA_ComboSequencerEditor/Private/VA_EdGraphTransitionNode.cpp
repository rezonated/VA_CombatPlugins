// Copyright (c) 2026 Vanan Andreas.

#include "VA_EdGraphTransitionNode.h"

#include "EdGraph/EdGraphPin.h"
#include "Graph/VA_GraphTransitionNodeInfo.h"
#include "ToolMenu.h"

#define LOCTEXT_NAMESPACE "VA_EdGraphTransitionNode"

void UVA_EdGraphTransitionNode::AllocateDefaultPins()
{
	CreateGraphPin(EGPD_Input, TransitionPinSubCategory, TEXT("Enter"));
}

FText UVA_EdGraphTransitionNode::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("TransitionNodeTitle", "Transition Node");
}

void UVA_EdGraphTransitionNode::GetNodeContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const
{
	FToolMenuSection& Section = Menu->AddSection(TEXT("VA_TransitionNodeActions"), LOCTEXT("TransitionNodeActions", "Transition Node Actions"));
	AddDeleteNodeMenuEntry(Section);
}

TSubclassOf<UVA_GraphNodeInfoBase> UVA_EdGraphTransitionNode::GetNodeInfoClass() const
{
	return UVA_GraphTransitionNodeInfo::StaticClass();
}

#undef LOCTEXT_NAMESPACE
