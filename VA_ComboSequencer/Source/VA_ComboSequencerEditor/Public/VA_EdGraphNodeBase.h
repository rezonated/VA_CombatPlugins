// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraphNode.h"
#include "Graph/VA_GraphNodeType.h"
#include "Templates/SubclassOf.h"
#include "VA_EdGraphNodeBase.generated.h"

class UGraphNodeContextMenuContext;
class UToolMenu;
class UVA_ComboComponent;
class UVA_GraphAsset;
class UVA_GraphNodeInfoBase;
struct FPropertyChangedEvent;
struct FToolMenuSection;
struct FVA_ComboNodePresentation;

// Editor node of a combo graph. It owns an editor copy of its node info, which the asset editor writes into the UVA_GraphAsset on save.
UCLASS(Abstract)
class VA_COMBOSEQUENCEREDITOR_API UVA_EdGraphNodeBase : public UEdGraphNode
{
	GENERATED_BODY()

public:
	static const FName InputPinCategory;
	static const FName OutputPinCategory;
	static const FName ComboPinSubCategory;
	static const FName StartPinSubCategory;
	static const FName EndPinSubCategory;
	static const FName TransitionPinSubCategory;

	//~ Begin UEdGraphNode interface
	virtual void PostPlacedNewNode() override;
	virtual void PostPasteNode() override;
	//~ End UEdGraphNode interface

	virtual EVA_GraphNodeType GetGraphNodeType() const { return EVA_GraphNodeType::Unknown; }

	// Node info class of this node type, nullptr for nodes without node info
	virtual TSubclassOf<UVA_GraphNodeInfoBase> GetNodeInfoClass() const { return nullptr; }

	// Creates a new node info with a new guid
	virtual void InitNodeInfo();

	// Called after the node info was edited in the details panel
	virtual void OnPropertiesChanged(const FPropertyChangedEvent& Event) {}

	void SetNodeInfo(UVA_GraphNodeInfoBase* InNodeInfo);
	UVA_GraphNodeInfoBase* GetNodeInfo() const { return NodeInfo; }

	UEdGraphPin* GetInputPin() const;
	UVA_GraphAsset* GetGraphAsset() const;

	void ToggleBreakpoint();
	void RemoveBreakpoint();

	// Not saved. Breakpoints live in UVA_ComboBreakpointSettings.
	UPROPERTY(Transient)
	bool bHasBreakpoint = false;

	// Set while the debugged combo component runs this node
	UPROPERTY(Transient)
	bool bDebugIsCurrentNode = false;

	// The component that runs this node in PIE, for the playhead
	TWeakObjectPtr<const UVA_ComboComponent> DebugComponent;

	// What the node widget shows. The asset editor rebuilds it after each live validation. Built from the node alone until then.
	const FVA_ComboNodePresentation& GetPresentation() const;
	void SetPresentation(TSharedPtr<const FVA_ComboNodePresentation> InPresentation) { Presentation = MoveTemp(InPresentation); }

protected:
	UEdGraphPin* CreateGraphPin(EEdGraphPinDirection Direction, FName PinSubCategory, FName PinName);
	void AddDeleteNodeMenuEntry(FToolMenuSection& Section) const;

	UPROPERTY()
	TObjectPtr<UVA_GraphNodeInfoBase> NodeInfo = nullptr;

private:
	mutable TSharedPtr<const FVA_ComboNodePresentation> Presentation;
};
