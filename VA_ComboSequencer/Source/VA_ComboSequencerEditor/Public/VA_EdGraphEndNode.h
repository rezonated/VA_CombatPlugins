// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "VA_EdGraphNodeBase.h"
#include "VA_EdGraphEndNode.generated.h"

// Stops the graph when reached
UCLASS()
class VA_COMBOSEQUENCEREDITOR_API UVA_EdGraphEndNode : public UVA_EdGraphNodeBase
{
	GENERATED_BODY()

public:
	//~ Begin UEdGraphNode interface
	virtual void AllocateDefaultPins() override;
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override { return FLinearColor(FColor::Blue); }
	virtual void GetNodeContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const override;
	//~ End UEdGraphNode interface

	//~ Begin UVA_EdGraphNodeBase interface
	virtual EVA_GraphNodeType GetGraphNodeType() const override { return EVA_GraphNodeType::EndNode; }
	virtual TSubclassOf<UVA_GraphNodeInfoBase> GetNodeInfoClass() const override;
	//~ End UVA_EdGraphNodeBase interface
};
