// Copyright (c) 2026 Vanan Andreas.

#include "VA_EdGraphSchemaAction_NewNode.h"

#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "ScopedTransaction.h"

#define LOCTEXT_NAMESPACE "VA_EdGraphSchemaAction_NewNode"

UEdGraphNode* FVA_EdGraphSchemaAction_NewNode::PerformAction(UEdGraph* ParentGraph, UEdGraphPin* FromPin, const FVector2f& Location, bool bSelectNewNode)
{
	if (!ParentGraph || !NodeClass)
	{
		return nullptr;
	}

	const FScopedTransaction Transaction(LOCTEXT("AddNode", "Add Combo Graph Node"));
	ParentGraph->Modify();
	if (FromPin)
	{
		FromPin->Modify();
	}

	FGraphNodeCreator<UVA_EdGraphNodeBase> NodeCreator(*ParentGraph);
	UVA_EdGraphNodeBase* Node = NodeCreator.CreateUserInvokedNode(bSelectNewNode, NodeClass);
	Node->NodePosX = static_cast<int32>(Location.X);
	Node->NodePosY = static_cast<int32>(Location.Y);
	NodeCreator.Finalize();

	if (UEdGraphPin* InputPin = FromPin ? Node->GetInputPin() : nullptr)
	{
		ParentGraph->GetSchema()->TryCreateConnection(FromPin, InputPin);
	}

	return Node;
}

#undef LOCTEXT_NAMESPACE
