// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "VA_EdGraphNodeBase.h"
#include "VA_EdGraphNode.generated.h"

class SVA_ComboGraphNode;
class UVA_GraphNodeInfo;

// Combo node. Output pin i belongs to transition i of its node info.
UCLASS()
class VA_COMBOSEQUENCEREDITOR_API UVA_EdGraphNode : public UVA_EdGraphNodeBase
{
	GENERATED_BODY()

public:
	//~ Begin UEdGraphNode interface
	virtual void AllocateDefaultPins() override;
	virtual void ReconstructNode() override;
	virtual void PostPlacedNewNode() override;
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override { return FLinearColor(FColor::Green); }
	virtual void GetNodeContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const override;
	//~ End UEdGraphNode interface

	//~ Begin UVA_EdGraphNodeBase interface
	virtual EVA_GraphNodeType GetGraphNodeType() const override { return EVA_GraphNodeType::ComboNode; }
	virtual TSubclassOf<UVA_GraphNodeInfoBase> GetNodeInfoClass() const override;
	virtual void InitNodeInfo() override;
	virtual void OnPropertiesChanged(const FPropertyChangedEvent& Event) override;
	//~ End UVA_EdGraphNodeBase interface

	// Gives every transition rule a unique EditorId and keeps one output pin per rule, matched by PersistentGuid, in rule order and named Out0..OutN-1
	void SyncPinsWithTransitions();

	UVA_GraphNodeInfo* GetComboNodeInfo() const;

	// The node context menu's Add Transition and Delete Transition, each in its own transaction
	void AddTransition();
	void RemoveLastTransition();

	TWeakPtr<SVA_ComboGraphNode> CachedNodeWidget;
};
