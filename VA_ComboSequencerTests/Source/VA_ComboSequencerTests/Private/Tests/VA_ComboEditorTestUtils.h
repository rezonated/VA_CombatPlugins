// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Graph/VA_NodeTransitionRule.h"
#include "VA_ComboGraphSaveChecks.h"
#include "VA_EdGraphSchemaAction_NewNode.h"

class FTokenizedMessage;
class FVA_GraphAssetEditorApp;
class UAnimMontage;
class UClass;
class UEdGraph;
class UEdGraphNode;
class UEdGraphPin;
class UInputAction;
class UInputMappingContext;
class USkeletalMesh;
class UVA_EdGraphNode;
class UVA_EdGraphStartNode;
class UVA_GraphAsset;

// Helpers of the editor tests, defined in VA_ComboEditorTests.cpp
namespace VA_ComboEditorTests
{
	// An unsaved asset in its own /Temp package, so undo, breakpoints and asset editors treat it as a real asset
	UVA_GraphAsset* NewTestAsset();

	UEdGraph* NewEditorGraph(UVA_GraphAsset& Asset);

	// Through the palette action, as the context menu places nodes
	template <typename NodeType> NodeType* AddNode(UEdGraph& Graph, const FVector2f& Location = FVector2f::ZeroVector)
	{
		FVA_EdGraphSchemaAction_NewNode Action(NodeType::StaticClass(), FText(), FText(), FText(), 0);
		return Cast<NodeType>(Action.PerformAction(&Graph, nullptr, Location, false));
	}

	UVA_EdGraphStartNode* FindStartNode(const UEdGraph& Graph);
	TArray<UEdGraphPin*> GetOutputs(const UEdGraphNode& Node);
	bool Connect(UEdGraphPin* Output, UEdGraphNode& TargetNode);
	void ResetUndoBuffer();

	// Opens the asset editor for an asset and returns it, nullptr when it does not open
	FVA_GraphAssetEditorApp* OpenEditor(UVA_GraphAsset& Asset);
	FVA_GraphAssetEditorApp* FindEditor(const UVA_GraphAsset& Asset);
	void CloseEditors(UVA_GraphAsset& Asset);

	UInputAction* LoadInputAction(const TCHAR* AssetName);
	UInputMappingContext* LoadMappingContext(const TCHAR* AssetName);
	FVA_NodeTransitionRule MakeRule(UInputAction* Action, bool bWindowInterrupt = false);

	// A rule of Action with HoldTime, which interrupts without a window when it has a hold time, else waits for the node end
	FVA_NodeTransitionRule MakeHold(UInputAction* Action, float HoldTime);

	// The template mannequin's anim blueprint, which has an idle and a DefaultSlot node
	UClass* LoadPreviewAnimClass();

	// A combo node named Name with Montage and Rules, with one output pin per rule
	UVA_EdGraphNode* AddComboNode(UEdGraph& Graph, const TCHAR* Name, UAnimMontage* Montage, TArray<FVA_NodeTransitionRule> Rules, float X = 300.f);
	UVA_EdGraphNode* FindNamedNode(const UEdGraph* Graph, const TCHAR* Name);

	// A skeletal mesh on a new skeleton that no test montage fits
	USkeletalMesh* NewMeshOnOwnSkeleton();

	// The output pin a combo node's rule chip is keyed by
	const UEdGraphPin* FindChipPin(const FVA_GraphAssetEditorApp& App, const TCHAR* NodeName, int32 RuleIndex);
	const FNotificationButtonInfo* FindToastButton(const FVA_ComboGraphSaveChecks::FToastRecord& Toast, const TCHAR* Label);

	// The messages of the Combo Graph message log's current page
	TArray<TSharedRef<FTokenizedMessage>> GetComboGraphListing();
} // namespace VA_ComboEditorTests
