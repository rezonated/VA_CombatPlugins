// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "VA_EdGraphNodeBase.h"
#include "VA_EdGraphStartNode.generated.h"

// Entry of the graph. It has one output and no node info. Every graph has exactly one.
UCLASS()
class VA_COMBOSEQUENCEREDITOR_API UVA_EdGraphStartNode : public UVA_EdGraphNodeBase
{
	GENERATED_BODY()

public:
	//~ Begin UEdGraphNode interface
	virtual void AllocateDefaultPins() override;
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override { return FLinearColor(FColor::Black); }
	virtual bool CanUserDeleteNode() const override { return false; }
	virtual bool CanDuplicateNode() const override { return false; }
	//~ End UEdGraphNode interface

	virtual EVA_GraphNodeType GetGraphNodeType() const override { return EVA_GraphNodeType::StartNode; }
};
