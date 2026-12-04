// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "VA_EdGraphNodeBase.h"
#include "VA_EdGraphTransitionNode.generated.h"

// Jumps to the node named by its node info's TargetNodeGuid. The target is resolved into the asset when it is saved. With a TargetGraph the node
// links to that combo asset instead, and the runtime finds the node there.
UCLASS()
class VA_COMBOSEQUENCEREDITOR_API UVA_EdGraphTransitionNode : public UVA_EdGraphNodeBase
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
	virtual EVA_GraphNodeType GetGraphNodeType() const override { return EVA_GraphNodeType::TransitionNode; }
	virtual TSubclassOf<UVA_GraphNodeInfoBase> GetNodeInfoClass() const override;
	//~ End UVA_EdGraphNodeBase interface
};
