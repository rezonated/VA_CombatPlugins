// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraph.h"
#include "EditorUndoClient.h"
#include "GraphEditor.h"
#include "Containers/Ticker.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphValidation.h"
#include "UObject/GCObject.h"
#include "VA_ComboChipCache.h"
#include "WorkflowOrientedApp/WorkflowCentricApplication.h"

class FToolBarBuilder;
class FUICommandList;
class FVA_ComboPreviewScene;
class IDetailsView;
class SVA_ComboFrameDataTable;
class UVA_ComboComponent;
class UVA_EdGraphNodeBase;
struct FPropertyChangedEvent;
struct FVA_ComboFrameDataRow;

// Asset editor of a UVA_GraphAsset. It edits a UEdGraph built from the asset's flattened node arrays and writes the arrays back on save and on close.
// The graph is outered to the asset for undo, but the asset does not reference it, so it is never saved.
class VA_COMBOSEQUENCEREDITOR_API FVA_GraphAssetEditorApp
	: public FWorkflowCentricApplication
	, public FEditorUndoClient
	, public FGCObject
{
public:
	static const FName ToolkitName;

	void InitEditor(EToolkitMode::Type Mode, const TSharedPtr<IToolkitHost>& InitToolkitHost, UVA_GraphAsset* InAsset);

	UVA_GraphAsset* GetWorkingAsset() const { return WorkingAsset; }
	UEdGraph* GetWorkingGraph() const { return WorkingGraph; }
	const TSharedPtr<FUICommandList>& GetGraphEditorCommands() const { return GraphEditorCommands; }

	void SetWorkingGraphUi(const TSharedPtr<SGraphEditor>& InWorkingGraphUi) { WorkingGraphUi = InWorkingGraphUi; }
	const TSharedPtr<SGraphEditor>& GetWorkingGraphUi() const { return WorkingGraphUi; }
	void SetSelectedNodeDetailView(const TSharedRef<IDetailsView>& DetailsView);
	const TSharedPtr<IDetailsView>& GetSelectedNodeDetailView() const { return SelectedNodeDetailView; }

	// Writes the asset's flattened node arrays from an editor graph, as saving does
	static void WriteGraphToAsset(const UEdGraph& Graph, UVA_GraphAsset& Asset);

	// Fills an empty editor graph from the asset's node arrays, as opening the editor does
	static void BuildGraphFromAsset(const UVA_GraphAsset& Asset, UEdGraph& Graph);

	// Writes the editor graph into the working asset, as saving does
	void UpdateWorkingAssetFromGraph();

	// Replaces the editor graph with one built from the working asset, inside the caller's transaction. A JSON import calls it.
	void RebuildGraphFromAsset();

	void OnGraphSelectionChanged(const FGraphPanelSelectionSet& Selection);

	// The toolbar's debug target menu: Auto, then one entry per combo component in a PIE world
	TSharedRef<SWidget> GenerateDebugTargetMenu();

	// Corner, PIE and empty-graph texts of the graph editor
	FGraphAppearanceInfo GetGraphAppearance() const;

	// Selects and centres the editor node whose node info has NodeGuid, and returns it. Returns nullptr when no node has the guid.
	UEdGraphNode* FocusNode(const FGuid& NodeGuid);

	// Selects a combo node and highlights its Transitions[RuleIndex] in Details, as a click on the rule's wire chip does
	void SelectRule(UEdGraphNode& Node, int32 RuleIndex);

	// The rule the last chip click or SelectRule chose, INDEX_NONE once the selection changed
	int32 GetSelectedRuleIndex() const { return SelectedRuleIndex; }

	// The Frame Data tab's rows, rebuilt after each live validation
	const TArray<TSharedPtr<FVA_ComboFrameDataRow>>& GetFrameDataRows() const { return FrameDataRows; }

	// The Frame Data tab's table, which gets the rows after each live validation
	void SetFrameDataTable(const TSharedRef<SVA_ComboFrameDataTable>& InFrameDataTable);

	// Selects the row's node, and on a rule row its rule, as a click on the row does
	void SelectFrameDataRow(const FVA_ComboFrameDataRow& Row);

	// The graph panel's left click: a click on a wire chip selects its rule
	FReply HandleGraphClicked(const FGeometry& Geometry, const FPointerEvent& MouseEvent);

	// A double click on a transition node that links to another combo asset opens that asset at the node the link enters
	void HandleNodeDoubleClicked(UEdGraphNode* Node);

	// The wire chips the connection drawing policy paints, rebuilt after each live validation and key display change
	const TSharedRef<FVA_ComboChipCache>& GetChipCache() const { return ChipCache; }

	// The Preview tab's scene, created with the tab. Null before the tab opens.
	const TSharedPtr<FVA_ComboPreviewScene>& GetPreviewScene() const { return PreviewScene; }
	TSharedRef<FVA_ComboPreviewScene> GetOrCreatePreviewScene();

	// The Preview tab's viewport, null while the tab is closed
	void SetPreviewViewport(const TSharedRef<SWidget>& InPreviewViewport) { PreviewViewport = InPreviewViewport; }
	TSharedPtr<SWidget> GetPreviewViewport() const { return PreviewViewport.Pin(); }

	// Plays the selected combo nodes in the Preview tab, or shows a toast when they form no path or a montage does not fit the preview mesh.
	// A selection change calls it.
	void PreviewSelection(const FGraphPanelSelectionSet& Selection);

	// PreviewSelection with the graph's current selection, or a restart of the input playground while it runs
	void ReplayPreview();

	// Starts the Preview tab's input playground on a transient copy of the asset written from the editor graph and captures the viewport's input,
	// or stops it. A selection change does not play while the playground runs. A graph change restarts it once the edits pause.
	void TogglePlayground();
	bool StartPlayground();

	// The input playground restarts this long after the last graph change
	static constexpr double PlaygroundRestartDelay = 0.5;

	// The playground's key prompt: the node's chips in rule order with their targets, the levels of a charged action on one line. The Start
	// node's chip for an invalid guid.
	FText MakePlaygroundPrompt(const FGuid& NodeGuid) const;

	//~ Begin FAssetEditorToolkit interface
	virtual FName GetToolkitFName() const override;
	virtual FText GetBaseToolkitName() const override;
	virtual FString GetWorldCentricTabPrefix() const override;
	virtual FLinearColor GetWorldCentricTabColorScale() const override;
	virtual void OnClose() override;

	// Write the graph and validate it. Errors refuse the save and show a toast that offers Save anyway.
	virtual void SaveAsset_Execute() override;
	virtual void SaveAssetAs_Execute() override;
	//~ End FAssetEditorToolkit interface

	//~ Begin FEditorUndoClient interface
	virtual bool MatchesContext(
		const FTransactionContext& InContext, const TArray<TPair<UObject*, FTransactionObjectEvent>>& TransactionObjectContexts) const override;
	virtual void PostUndo(bool bSuccess) override;
	virtual void PostRedo(bool bSuccess) override;
	//~ End FEditorUndoClient interface

	//~ Begin FGCObject interface
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override;
	//~ End FGCObject interface

private:
	// The asset's array form of an editor graph. Node infos are the editor graph's own objects. EdNodes is parallel to Nodes.
	struct FFlatGraph
	{
		TArray<FVA_GraphNode> Nodes;
		TArray<int16> OutputTargets;
		TArray<UVA_EdGraphNodeBase*> EdNodes;
		int16 StartNodeIndex = INDEX_NONE;
	};

	// Graph conversion
	void UpdateEditorGraphFromWorkingAsset();

	// Fills Out with the arrays WriteGraphToAsset writes. Returns false with OutError when the graph does not fit in combo steps.
	static bool FlattenGraph(const UEdGraph& Graph, FFlatGraph& Out, FText& OutError);

	// Live validation, at most once per frame. It writes the editor nodes' error bubbles and never the asset.
	void RequestValidation();
	bool HandleValidationTick(float DeltaTime);
	void RunValidation();
	void HandleObjectModified(UObject* Object);
	void HandleObjectPropertyChanged(UObject* Object, FPropertyChangedEvent& Event);

	// The wire chips, from the node presentations of the last live validation and the key display setting
	void RebuildChips();
	void FillKeyDisplayToolbar(FToolBarBuilder& Builder);

	// Input playground
	void RequestPlaygroundRestart();
	bool HandlePlaygroundRestartTick(float DeltaTime);

	// Save checks
	bool ValidateForSave(bool bSaveAs);
	void SaveAnyway(bool bSaveAs);

	// Details
	void OnNodeDetailViewPropertiesUpdated(const FPropertyChangedEvent& Event);
	UVA_EdGraphNodeBase* GetSelectedNode(const FGraphPanelSelectionSet& Selection) const;

	// The JSON menu: export and import a file, copy and paste through the clipboard
	void FillJsonToolbar(FToolBarBuilder& Builder);
	TSharedRef<SWidget> GenerateJsonMenu();

	// PIE debugging
	void FillDebugToolbar(FToolBarBuilder& Builder);
	void FillTransportToolbar(FToolBarBuilder& Builder);
	FText GetDebugTargetText() const;
	void SetDebugTarget(TWeakObjectPtr<UVA_ComboComponent> Component, FText Label);
	bool ShouldDebugComponent(const UVA_ComboComponent& Component) const;
	void HandleDebugNodeChanged(const UVA_ComboComponent* Component, const UVA_GraphAsset* Asset, const FGuid& NodeGuid);
	void HandleEndPIE(bool bIsSimulating);
	void RefreshDebugHighlight();
	void SetHighlightedNode(const FGuid& NodeGuid);
	void BindDebugCommands();
	void ResumePlaySession();
	void StepToNextNode();

	// Graph commands
	void BindGraphCommands();
	void SelectAllNodes();
	bool CanSelectAllNodes() const;
	void DeleteSelectedNodes();
	void CopySelectedNodes();
	void CutSelectedNodes();
	void PasteNodes();
	bool CanPasteNodes() const;
	void DuplicateNodes();
	bool HasSelectedNodes() const;
	void RefreshGraphEditor();

	TObjectPtr<UVA_GraphAsset> WorkingAsset = nullptr;
	TObjectPtr<UEdGraph> WorkingGraph = nullptr;
	TSharedPtr<SGraphEditor> WorkingGraphUi;
	TSharedPtr<IDetailsView> SelectedNodeDetailView;
	TSharedPtr<FUICommandList> GraphEditorCommands;

	// Component picked in the debug target menu. Unset means any component in the first PIE world.
	TWeakObjectPtr<UVA_ComboComponent> DebugTarget;
	FText DebugTargetLabel;

	// Component whose current node is highlighted
	TWeakObjectPtr<const UVA_ComboComponent> HighlightComponent;

	FDelegateHandle DebugNodeChangedHandle;
	FDelegateHandle EndPIEHandle;

	FDelegateHandle ObjectModifiedHandle;
	FDelegateHandle ObjectPropertyChangedHandle;
	FDelegateHandle KeyDisplayChangedHandle;
	FTSTicker::FDelegateHandle ValidationTickHandle;

	// Reused by every live validation
	FFlatGraph LiveGraph;
	TArray<FVA_GraphIssue> LiveIssues;

	// Objects outside the asset that the last validation read: montages, the key mapping context and the preview mesh. Only compared, never read.
	TSet<const UObject*> LiveReferences;

	TSharedRef<FVA_ComboChipCache> ChipCache = MakeShared<FVA_ComboChipCache>();
	int32 SelectedRuleIndex = INDEX_NONE;

	TArray<TSharedPtr<FVA_ComboFrameDataRow>> FrameDataRows;
	TWeakPtr<SVA_ComboFrameDataTable> FrameDataTable;

	// Reused by every PreviewSelection
	FFlatGraph PreviewGraph;
	TSharedPtr<FVA_ComboPreviewScene> PreviewScene;
	TWeakPtr<SWidget> PreviewViewport;
	FTSTicker::FDelegateHandle PlaygroundRestartHandle;
	double PlaygroundRestartTime = 0.0;

	// Set by Step to Next Node until the debug target reports its next node change, which pauses PIE
	bool bStepToNextNode = false;
};
