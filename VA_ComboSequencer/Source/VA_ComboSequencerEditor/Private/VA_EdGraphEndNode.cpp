// Copyright (c) 2026 Vanan Andreas.

#include "VA_EdGraphEndNode.h"

#include "EdGraph/EdGraphPin.h"
#include "Graph/VA_GraphEndNodeInfo.h"
#include "ToolMenu.h"

#define LOCTEXT_NAMESPACE "VA_EdGraphEndNode"

void UVA_EdGraphEndNode::AllocateDefaultPins()
{
	CreateGraphPin(EGPD_Input, EndPinSubCategory, TEXT("Finish"));
}

FText UVA_EdGraphEndNode::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("EndNodeTitle", "End");
}

void UVA_EdGraphEndNode::GetNodeContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const
{
	FToolMenuSection& Section = Menu->AddSection(TEXT("VA_EndNodeActions"), LOCTEXT("EndNodeActions", "End Node Actions"));
	AddDeleteNodeMenuEntry(Section);
}

TSubclassOf<UVA_GraphNodeInfoBase> UVA_EdGraphEndNode::GetNodeInfoClass() const
{
	return UVA_GraphEndNodeInfo::StaticClass();
}

#undef LOCTEXT_NAMESPACE
