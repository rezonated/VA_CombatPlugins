// Copyright (c) 2026 Vanan Andreas.

#include "VA_EdGraphSchema.h"

#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "VA_ComboConnectionDrawingPolicy.h"
#include "VA_EdGraphEndNode.h"
#include "VA_EdGraphNode.h"
#include "VA_EdGraphSchemaAction_NewNode.h"
#include "VA_EdGraphStartNode.h"
#include "VA_EdGraphTransitionNode.h"

#define LOCTEXT_NAMESPACE "VA_EdGraphSchema"

void UVA_EdGraphSchema::GetGraphContextActions(FGraphContextMenuBuilder& ContextMenuBuilder) const
{
	const FText Category = LOCTEXT("NodesCategory", "Nodes");

	ContextMenuBuilder.AddAction(MakeShared<FVA_EdGraphSchemaAction_NewNode>(
		UVA_EdGraphNode::StaticClass(), Category, LOCTEXT("NewComboNode", "New Combo Node"), LOCTEXT("NewComboNodeTooltip", "Makes a new combo node"), 0));

	ContextMenuBuilder.AddAction(MakeShared<FVA_EdGraphSchemaAction_NewNode>(
		UVA_EdGraphEndNode::StaticClass(), Category, LOCTEXT("NewEndNode", "New End Node"), LOCTEXT("NewEndNodeTooltip", "Makes a new end node"), 0));

	ContextMenuBuilder.AddAction(MakeShared<FVA_EdGraphSchemaAction_NewNode>(UVA_EdGraphTransitionNode::StaticClass(), Category,
		LOCTEXT("NewTransitionNode", "New Transition Node"), LOCTEXT("NewTransitionNodeTooltip", "Makes a new transition node"), 0));
}

const FPinConnectionResponse UVA_EdGraphSchema::CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const
{
	if (!A || !B)
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, LOCTEXT("NeedTwoPins", "Need 2 pins"));
	}

	if (A->Direction == B->Direction)
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, LOCTEXT("InputToOutput", "Inputs can only connect to outputs"));
	}

	// An output is one transition with one target. An input accepts any number of transitions.
	return FPinConnectionResponse(A->Direction == EGPD_Output ? CONNECT_RESPONSE_BREAK_OTHERS_A : CONNECT_RESPONSE_BREAK_OTHERS_B, FText::GetEmpty());
}

void UVA_EdGraphSchema::CreateDefaultNodesForGraph(UEdGraph& Graph) const
{
	FGraphNodeCreator<UVA_EdGraphStartNode> NodeCreator(Graph);
	NodeCreator.CreateNode(false);
	NodeCreator.Finalize();
}

FConnectionDrawingPolicy* UVA_EdGraphSchema::CreateConnectionDrawingPolicy(int32 InBackLayerID, int32 InFrontLayerID, float InZoomFactor,
	const FSlateRect& InClippingRect, FSlateWindowElementList& InDrawElements, UEdGraph* InGraphObj) const
{
	return new FVA_ComboConnectionDrawingPolicy(InBackLayerID, InFrontLayerID, InZoomFactor, InClippingRect, InDrawElements, InGraphObj);
}

#undef LOCTEXT_NAMESPACE
