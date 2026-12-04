// Copyright (c) 2026 Vanan Andreas.

#include "VA_EdGraphStartNode.h"

#include "EdGraph/EdGraphPin.h"

#define LOCTEXT_NAMESPACE "VA_EdGraphStartNode"

void UVA_EdGraphStartNode::AllocateDefaultPins()
{
	CreateGraphPin(EGPD_Output, StartPinSubCategory, TEXT("Start"));
}

FText UVA_EdGraphStartNode::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("StartNodeTitle", "Start");
}

#undef LOCTEXT_NAMESPACE
