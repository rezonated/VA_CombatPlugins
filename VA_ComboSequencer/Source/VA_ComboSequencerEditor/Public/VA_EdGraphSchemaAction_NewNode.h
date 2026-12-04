// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraphSchema.h"
#include "Templates/SubclassOf.h"
#include "VA_EdGraphNodeBase.h"
#include "VA_EdGraphSchemaAction_NewNode.generated.h"

// Places a new node of NodeClass and connects it to the pin the user dragged from
USTRUCT()
struct VA_COMBOSEQUENCEREDITOR_API FVA_EdGraphSchemaAction_NewNode : public FEdGraphSchemaAction
{
	GENERATED_BODY()

	FVA_EdGraphSchemaAction_NewNode() = default;

	FVA_EdGraphSchemaAction_NewNode(TSubclassOf<UVA_EdGraphNodeBase> InNodeClass, FText InNodeCategory, FText InMenuDesc, FText InToolTip, int32 InGrouping)
		: FEdGraphSchemaAction(MoveTemp(InNodeCategory), MoveTemp(InMenuDesc), MoveTemp(InToolTip), InGrouping)
		, NodeClass(InNodeClass)
	{
	}

	//~ Begin FEdGraphSchemaAction interface
	virtual UEdGraphNode* PerformAction(UEdGraph* ParentGraph, UEdGraphPin* FromPin, const FVector2f& Location, bool bSelectNewNode = true) override;
	//~ End FEdGraphSchemaAction interface

	UPROPERTY()
	TSubclassOf<UVA_EdGraphNodeBase> NodeClass;
};
