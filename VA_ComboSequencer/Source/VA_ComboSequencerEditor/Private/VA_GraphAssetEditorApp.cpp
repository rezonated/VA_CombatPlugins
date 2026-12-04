// Copyright (c) 2026 Vanan Andreas.

#include "VA_GraphAssetEditorApp.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Algo/AllOf.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphUtilities.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/Commands/UICommandList.h"
#include "Framework/MetaData/DriverMetaData.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/MultiBox/MultiBoxExtender.h"
#include "GameFramework/Actor.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_GraphTransitionNodeInfo.h"
#include "HAL/PlatformApplicationMisc.h"
#include "IDetailsView.h"
#include "InputMappingContext.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/DebuggerCommands.h"
#include "Net/VA_ComboStep.h"
#include "PropertyPath.h"
#include "SGraphPanel.h"
#include "SVA_ComboFrameDataTable.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"
#include "VA_ComboBreakpointSettings.h"
#include "VA_ComboDebugCommands.h"
#include "VA_ComboEditorSettings.h"
#include "VA_ComboFrameData.h"
#include "VA_ComboGraphJson.h"
#include "VA_ComboGraphPresentation.h"
#include "VA_ComboGraphSaveChecks.h"
#include "VA_ComboPreviewPlan.h"
#include "VA_ComboPreviewScene.h"
#include "VA_ComboSequencerEditorLog.h"
#include "VA_EdGraphEndNode.h"
#include "VA_EdGraphNode.h"
#include "VA_EdGraphSchema.h"
#include "VA_EdGraphStartNode.h"
#include "VA_EdGraphTransitionNode.h"
#include "VA_GraphAssetAppMode.h"
#include "Widgets/Input/SSegmentedControl.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VA_GraphAssetEditorApp"

const FName FVA_GraphAssetEditorApp::ToolkitName(TEXT("VA_GraphAssetEditorApp"));

namespace VA_GraphAssetEditorAppPrivate
{
	UClass* GetEdNodeClass(EVA_GraphNodeType NodeType)
	{
		switch (NodeType)
		{
			case EVA_GraphNodeType::StartNode:
				return UVA_EdGraphStartNode::StaticClass();
			case EVA_GraphNodeType::ComboNode:
				return UVA_EdGraphNode::StaticClass();
			case EVA_GraphNodeType::TransitionNode:
				return UVA_EdGraphTransitionNode::StaticClass();
			case EVA_GraphNodeType::EndNode:
				return UVA_EdGraphEndNode::StaticClass();
			default:
				return nullptr;
		}
	}

	// First PIE world in creation order
	const UWorld* GetFirstPIEWorld()
	{
		if (GEditor)
		{
			for (const FWorldContext& Context : GEditor->GetWorldContexts())
			{
				if (Context.WorldType == EWorldType::PIE && Context.World())
				{
					return Context.World();
				}
			}
		}

		return nullptr;
	}
} // namespace VA_GraphAssetEditorAppPrivate

void FVA_GraphAssetEditorApp::InitEditor(const EToolkitMode::Type Mode, const TSharedPtr<IToolkitHost>& InitToolkitHost, UVA_GraphAsset* InAsset)
{
	WorkingAsset = InAsset;
	WorkingAsset->SetPreSaveListener([this]() { UpdateWorkingAssetFromGraph(); });

	WorkingGraph = FBlueprintEditorUtils::CreateNewGraph(WorkingAsset, NAME_None, UEdGraph::StaticClass(), UVA_EdGraphSchema::StaticClass());
	WorkingGraph->SetFlags(RF_Transactional);
	FVA_ComboChipCache::Register(*WorkingGraph, ChipCache);

	UVA_ComboBreakpointSettings::Get()->RemoveStaleBreakpoints(*WorkingAsset);
	UpdateEditorGraphFromWorkingAsset();

	BindGraphCommands();
	BindDebugCommands();

	const TSharedPtr<FExtender> JsonExtender = MakeShared<FExtender>();
	JsonExtender->AddToolBarExtension(
		TEXT("Asset"), EExtensionHook::After, GetToolkitCommands(), FToolBarExtensionDelegate::CreateSP(this, &FVA_GraphAssetEditorApp::FillJsonToolbar));
	AddToolbarExtender(JsonExtender);

	const TSharedPtr<FExtender> DebugExtender = MakeShared<FExtender>();
	DebugExtender->AddToolBarExtension(
		TEXT("Asset"), EExtensionHook::After, GetToolkitCommands(), FToolBarExtensionDelegate::CreateSP(this, &FVA_GraphAssetEditorApp::FillDebugToolbar));
	AddToolbarExtender(DebugExtender);

	const TSharedPtr<FExtender> TransportExtender = MakeShared<FExtender>();
	TransportExtender->AddToolBarExtension(TEXT("Debug"), EExtensionHook::After, FPlayWorldCommands::GlobalPlayWorldActions,
		FToolBarExtensionDelegate::CreateSP(this, &FVA_GraphAssetEditorApp::FillTransportToolbar));
	AddToolbarExtender(TransportExtender);

	InitAssetEditor(Mode, InitToolkitHost, ToolkitName, FTabManager::FLayout::NullLayout, true, true, WorkingAsset.Get());

	AddApplicationMode(FVA_GraphAssetAppMode::ModeName, MakeShared<FVA_GraphAssetAppMode>(SharedThis(this)));
	SetCurrentMode(FVA_GraphAssetAppMode::ModeName);

	DebugNodeChangedHandle = UVA_ComboComponent::OnDebugNodeChanged.AddSP(this, &FVA_GraphAssetEditorApp::HandleDebugNodeChanged);
	EndPIEHandle = FEditorDelegates::EndPIE.AddSP(this, &FVA_GraphAssetEditorApp::HandleEndPIE);
	ObjectModifiedHandle = FCoreUObjectDelegates::OnObjectModified.AddSP(this, &FVA_GraphAssetEditorApp::HandleObjectModified);
	ObjectPropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddSP(this, &FVA_GraphAssetEditorApp::HandleObjectPropertyChanged);
	KeyDisplayChangedHandle = UVA_ComboEditorSettings::OnKeyDisplayChanged.AddSP(this, &FVA_GraphAssetEditorApp::RebuildChips);
	RequestValidation();

	// The editor can open while PIE already runs this asset, for example from a breakpoint
	RefreshDebugHighlight();

	if (GEditor)
	{
		GEditor->RegisterForUndo(this);
	}
}

FName FVA_GraphAssetEditorApp::GetToolkitFName() const
{
	return ToolkitName;
}

FText FVA_GraphAssetEditorApp::GetBaseToolkitName() const
{
	return LOCTEXT("ToolkitName", "Combo Asset Editor");
}

FString FVA_GraphAssetEditorApp::GetWorldCentricTabPrefix() const
{
	return TEXT("ComboAsset");
}

FLinearColor FVA_GraphAssetEditorApp::GetWorldCentricTabColorScale() const
{
	return FLinearColor(0.3f, 0.2f, 0.5f, 0.5f);
}

void FVA_GraphAssetEditorApp::OnClose()
{
	if (GEditor)
	{
		GEditor->UnregisterForUndo(this);
	}

	UVA_ComboComponent::OnDebugNodeChanged.Remove(DebugNodeChangedHandle);
	FEditorDelegates::EndPIE.Remove(EndPIEHandle);
	FCoreUObjectDelegates::OnObjectModified.Remove(ObjectModifiedHandle);
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(ObjectPropertyChangedHandle);
	UVA_ComboEditorSettings::OnKeyDisplayChanged.Remove(KeyDisplayChangedHandle);
	if (WorkingGraph)
	{
		FVA_ComboChipCache::Unregister(*WorkingGraph);
	}
	if (ValidationTickHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(ValidationTickHandle);
		ValidationTickHandle.Reset();
	}
	if (PlaygroundRestartHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(PlaygroundRestartHandle);
		PlaygroundRestartHandle.Reset();
	}
	if (PreviewScene)
	{
		PreviewScene->StopPlayground();
		PreviewScene->Stop();
	}

	if (WorkingAsset)
	{
		// Every graph edit calls Modify on an object in the asset package, so a clean package already matches the graph
		if (WorkingAsset->GetPackage()->IsDirty())
		{
			UpdateWorkingAssetFromGraph();
		}

		WorkingAsset->SetPreSaveListener(nullptr);
	}

	FWorkflowCentricApplication::OnClose();
}

bool FVA_GraphAssetEditorApp::MatchesContext(
	const FTransactionContext& InContext, const TArray<TPair<UObject*, FTransactionObjectEvent>>& TransactionObjectContexts) const
{
	for (const TPair<UObject*, FTransactionObjectEvent>& ObjectContext : TransactionObjectContexts)
	{
		const UObject* Object = ObjectContext.Key;
		if (Object && (Object == WorkingAsset || Object->IsIn(WorkingAsset)))
		{
			return true;
		}
	}

	return false;
}

void FVA_GraphAssetEditorApp::PostUndo(bool bSuccess)
{
	RefreshGraphEditor();
	RequestValidation();
	RequestPlaygroundRestart();
}

void FVA_GraphAssetEditorApp::PostRedo(bool bSuccess)
{
	RefreshGraphEditor();
	RequestValidation();
	RequestPlaygroundRestart();
}

void FVA_GraphAssetEditorApp::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(WorkingAsset);
	Collector.AddReferencedObject(WorkingGraph);
}

FString FVA_GraphAssetEditorApp::GetReferencerName() const
{
	return TEXT("FVA_GraphAssetEditorApp");
}

void FVA_GraphAssetEditorApp::UpdateWorkingAssetFromGraph()
{
	if (WorkingAsset && WorkingGraph)
	{
		WriteGraphToAsset(*WorkingGraph, *WorkingAsset);
	}
}

void FVA_GraphAssetEditorApp::WriteGraphToAsset(const UEdGraph& Graph, UVA_GraphAsset& Asset)
{
	FFlatGraph Flat;
	FText Error;
	if (!FlattenGraph(Graph, Flat, Error))
	{
		UE_LOG(LogVA_ComboSequencerEditor, Error, TEXT("%s: %s The asset was not updated."), *Asset.GetPathName(), *Error.ToString());
		return;
	}

	for (FVA_GraphNode& Node : Flat.Nodes)
	{
		Node.NodeInfo = Node.NodeInfo ? DuplicateObject(Node.NodeInfo.Get(), &Asset) : nullptr;
	}

	Asset.Nodes = MoveTemp(Flat.Nodes);
	Asset.OutputTargets = MoveTemp(Flat.OutputTargets);
	Asset.StartNodeIndex = Flat.StartNodeIndex;
	Asset.RebuildLookups();
}

bool FVA_GraphAssetEditorApp::FlattenGraph(const UEdGraph& Graph, FFlatGraph& Out, FText& OutError)
{
	Out.Nodes.Reset();
	Out.OutputTargets.Reset();
	Out.EdNodes.Reset();
	Out.StartNodeIndex = INDEX_NONE;

	// Indices follow the editor graph order, which loading keeps, so an unchanged graph writes the same arrays
	TMap<const UEdGraphNode*, int32> NodeIndices;
	NodeIndices.Reserve(Graph.Nodes.Num());
	for (UEdGraphNode* Node : Graph.Nodes)
	{
		if (UVA_EdGraphNodeBase* EdNode = Cast<UVA_EdGraphNodeBase>(Node))
		{
			NodeIndices.Add(EdNode, Out.EdNodes.Add(EdNode));
		}
	}

	const int32 NumNodes = Out.EdNodes.Num();
	if (NumNodes > FVA_ComboStepData::MaxNodeIndex + 1)
	{
		OutError =
			FText::Format(LOCTEXT("TooManyNodes", "The graph has {0} nodes, combo steps address at most {1}."), NumNodes, FVA_ComboStepData::MaxNodeIndex + 1);
		return false;
	}

	Out.Nodes.Reserve(NumNodes);
	Out.OutputTargets.Reserve(NumNodes * 2);

	TArray<const UEdGraphPin*, TInlineAllocator<16>> OutputPins;
	for (int32 NodeIndex = 0; NodeIndex < NumNodes; ++NodeIndex)
	{
		UVA_EdGraphNodeBase* EdNode = Out.EdNodes[NodeIndex];
		UVA_GraphNodeInfoBase* EdNodeInfo = EdNode->GetNodeInfo();
		const EVA_GraphNodeType NodeType = EdNode->GetGraphNodeType();

		// Combo nodes have one output per transition in rule order. A transition node's output 0 is resolved from its guid below.
		int32 NumOutputs = 0;
		if (NodeType == EVA_GraphNodeType::ComboNode)
		{
			const UVA_GraphNodeInfo* ComboInfo = Cast<UVA_GraphNodeInfo>(EdNodeInfo);
			NumOutputs = ComboInfo ? ComboInfo->Transitions.Num() : 0;
		}
		else if (NodeType == EVA_GraphNodeType::StartNode || NodeType == EVA_GraphNodeType::TransitionNode)
		{
			NumOutputs = 1;
		}

		if (NumOutputs > FVA_ComboStepData::MaxTransitionIndex + 1 || Out.OutputTargets.Num() + NumOutputs > MAX_int16)
		{
			OutError = FText::Format(LOCTEXT("TooManyTransitions", "Node {0} has {1} transitions, combo steps address at most {2}."),
				EdNode->GetNodeTitle(ENodeTitleType::ListView), NumOutputs, FVA_ComboStepData::MaxTransitionIndex + 1);
			return false;
		}

		FVA_GraphNode& Node = Out.Nodes.AddDefaulted_GetRef();
		Node.NodeInfo = EdNodeInfo;
		Node.FirstOutput = static_cast<int16>(Out.OutputTargets.Num());
		Node.NumOutputs = static_cast<uint8>(NumOutputs);
		Node.NodeType = NodeType;
		Node.Position = FVector2D(EdNode->NodePosX, EdNode->NodePosY);

		OutputPins.Reset();
		for (const UEdGraphPin* Pin : EdNode->Pins)
		{
			if (Pin->Direction == EGPD_Output)
			{
				OutputPins.Add(Pin);
			}
		}

		for (int32 OutputIndex = 0; OutputIndex < NumOutputs; ++OutputIndex)
		{
			const UEdGraphPin* LinkedPin =
				OutputPins.IsValidIndex(OutputIndex) && !OutputPins[OutputIndex]->LinkedTo.IsEmpty() ? OutputPins[OutputIndex]->LinkedTo[0] : nullptr;
			const int32* TargetIndex = LinkedPin ? NodeIndices.Find(LinkedPin->GetOwningNode()) : nullptr;
			Out.OutputTargets.Add(static_cast<int16>(TargetIndex ? *TargetIndex : INDEX_NONE));
		}

		if (NodeType == EVA_GraphNodeType::StartNode && Out.StartNodeIndex == INDEX_NONE)
		{
			Out.StartNodeIndex = static_cast<int16>(NodeIndex);
		}
	}

	// A transition node's target is the first node whose node info has its target guid. A link to a combo asset keeps output 0 unconnected, and
	// UVA_GraphAsset::GetTransitionTarget finds the node it enters.
	for (const FVA_GraphNode& Node : Out.Nodes)
	{
		const UVA_GraphTransitionNodeInfo* TransitionInfo =
			Node.NodeType == EVA_GraphNodeType::TransitionNode ? Cast<UVA_GraphTransitionNodeInfo>(Node.NodeInfo) : nullptr;
		if (TransitionInfo && !TransitionInfo->TargetGraph)
		{
			const FGuid& TargetGuid = TransitionInfo->TargetNodeGuid;
			const int32 TargetIndex = TargetGuid.IsValid() ? Out.Nodes.IndexOfByPredicate([&TargetGuid](const FVA_GraphNode& Other)
																 { return Other.NodeInfo && Other.NodeInfo->NodeGuid == TargetGuid; })
														   : INDEX_NONE;
			Out.OutputTargets[Node.FirstOutput] = static_cast<int16>(TargetIndex);
		}
	}

	return true;
}

void FVA_GraphAssetEditorApp::UpdateEditorGraphFromWorkingAsset()
{
	BuildGraphFromAsset(*WorkingAsset, *WorkingGraph);
}

void FVA_GraphAssetEditorApp::RebuildGraphFromAsset()
{
	if (!WorkingAsset || !WorkingGraph)
	{
		return;
	}

	if (WorkingGraphUi)
	{
		WorkingGraphUi->ClearSelectionSet();
	}

	// Breakpoints stay, they follow the node guids
	WorkingGraph->Modify();
	for (UEdGraphNode* Node : TArray<UEdGraphNode*>(WorkingGraph->Nodes))
	{
		Node->Modify();
		Node->DestroyNode();
	}
	UpdateEditorGraphFromWorkingAsset();

	RefreshGraphEditor();
	RequestValidation();
	RequestPlaygroundRestart();
}

void FVA_GraphAssetEditorApp::BuildGraphFromAsset(const UVA_GraphAsset& Asset, UEdGraph& Graph)
{
	const int32 NumNodes = Asset.Nodes.Num();
	if (NumNodes == 0)
	{
		Graph.GetSchema()->CreateDefaultNodesForGraph(Graph);
		return;
	}

	const UVA_ComboBreakpointSettings* BreakpointSettings = UVA_ComboBreakpointSettings::Get();

	TArray<UVA_EdGraphNodeBase*> EdNodes;
	EdNodes.Init(nullptr, NumNodes);
	for (int32 NodeIndex = 0; NodeIndex < NumNodes; ++NodeIndex)
	{
		const FVA_GraphNode& Node = Asset.Nodes[NodeIndex];
		UClass* EdNodeClass = VA_GraphAssetEditorAppPrivate::GetEdNodeClass(Node.NodeType);
		if (!EdNodeClass)
		{
			UE_LOG(LogVA_ComboSequencerEditor, Error, TEXT("Node %d of %s has an unknown type and was skipped."), NodeIndex, *Asset.GetPathName());
			continue;
		}

		UVA_EdGraphNodeBase* EdNode = NewObject<UVA_EdGraphNodeBase>(&Graph, EdNodeClass, NAME_None, RF_Transactional);
		EdNode->CreateNewGuid();
		EdNode->NodePosX = static_cast<int32>(Node.Position.X);
		EdNode->NodePosY = static_cast<int32>(Node.Position.Y);

		// A node info of another class than the node type expects is replaced by a new one
		const UClass* NodeInfoClass = EdNode->GetNodeInfoClass();
		if (Node.NodeInfo && NodeInfoClass && Node.NodeInfo->IsA(NodeInfoClass))
		{
			EdNode->SetNodeInfo(DuplicateObject(Node.NodeInfo.Get(), EdNode));
		}
		else
		{
			EdNode->InitNodeInfo();
		}

		if (const UVA_GraphNodeInfoBase* EdNodeInfo = EdNode->GetNodeInfo())
		{
			EdNode->bHasBreakpoint = BreakpointSettings->HasBreakpoint(Asset, EdNodeInfo->NodeGuid);
		}

		EdNode->AllocateDefaultPins();
		Graph.AddNode(EdNode, false, false);
		EdNodes[NodeIndex] = EdNode;
	}

	// Links are added directly instead of through MakeLinkTo, whose Modify would mark the package dirty on open
	for (int32 NodeIndex = 0; NodeIndex < NumNodes; ++NodeIndex)
	{
		if (!EdNodes[NodeIndex])
		{
			continue;
		}

		int32 OutputIndex = 0;
		for (UEdGraphPin* Pin : EdNodes[NodeIndex]->Pins)
		{
			if (Pin->Direction != EGPD_Output)
			{
				continue;
			}

			const int32 TargetIndex = Asset.GetOutputTarget(NodeIndex, OutputIndex++);
			UEdGraphPin* TargetPin = EdNodes.IsValidIndex(TargetIndex) && EdNodes[TargetIndex] ? EdNodes[TargetIndex]->GetInputPin() : nullptr;
			if (TargetPin)
			{
				Pin->LinkedTo.Add(TargetPin);
				TargetPin->LinkedTo.Add(Pin);
			}
		}
	}
}

void FVA_GraphAssetEditorApp::SetSelectedNodeDetailView(const TSharedRef<IDetailsView>& DetailsView)
{
	SelectedNodeDetailView = DetailsView;
	DetailsView->OnFinishedChangingProperties().AddSP(this, &FVA_GraphAssetEditorApp::OnNodeDetailViewPropertiesUpdated);
}

void FVA_GraphAssetEditorApp::OnGraphSelectionChanged(const FGraphPanelSelectionSet& Selection)
{
	SelectedRuleIndex = INDEX_NONE;
	ChipCache->SelectedPin = nullptr;

	if (SelectedNodeDetailView)
	{
		const UVA_EdGraphNodeBase* SelectedNode = GetSelectedNode(Selection);
		SelectedNodeDetailView->SetObject(SelectedNode ? SelectedNode->GetNodeInfo() : nullptr);
	}

	PreviewSelection(Selection);
}

TSharedRef<FVA_ComboPreviewScene> FVA_GraphAssetEditorApp::GetOrCreatePreviewScene()
{
	if (!PreviewScene)
	{
		PreviewScene = MakeShared<FVA_ComboPreviewScene>();
		PreviewScene->SetPromptProvider(
			[WeakApp = TWeakPtr<FVA_GraphAssetEditorApp>(StaticCastSharedRef<FVA_GraphAssetEditorApp>(AsShared()))](const FGuid& NodeGuid)
			{
				const TSharedPtr<FVA_GraphAssetEditorApp> App = WeakApp.Pin();
				return App ? App->MakePlaygroundPrompt(NodeGuid) : FText::GetEmpty();
			});
	}
	return PreviewScene.ToSharedRef();
}

void FVA_GraphAssetEditorApp::PreviewSelection(const FGraphPanelSelectionSet& Selection)
{
	// Nothing plays and no toast shows while the Preview tab is closed or the input playground runs
	if (!PreviewScene || !PreviewViewport.IsValid() || !WorkingGraph || !WorkingAsset || PreviewScene->IsPlaygroundActive())
	{
		return;
	}

	FText Error;
	if (!FlattenGraph(*WorkingGraph, PreviewGraph, Error))
	{
		PreviewScene->Play(FVA_ComboPreviewPlan());
		return;
	}

	TArray<int32, TInlineAllocator<16>> SelectedNodes;
	for (UObject* Object : Selection)
	{
		const int32 NodeIndex = PreviewGraph.EdNodes.IndexOfByKey(Cast<UVA_EdGraphNodeBase>(Object));
		if (NodeIndex != INDEX_NONE)
		{
			SelectedNodes.Add(NodeIndex);
		}
	}

	FVA_GraphValidationInput Input;
	Input.Nodes = PreviewGraph.Nodes;
	Input.OutputTargets = PreviewGraph.OutputTargets;
	Input.StartNodeIndex = PreviewGraph.StartNodeIndex;
	Input.PreviewMesh = WorkingAsset->PreviewMesh;

	FVA_ComboPreviewPlan Plan = VA_ComboPreviewPlan::MakePlan(Input, SelectedNodes);
	PreviewScene->SetAnimClass(WorkingAsset->PreviewAnimClass);
	if (Plan.Error.IsEmpty())
	{
		PreviewScene->Play(MoveTemp(Plan));
		return;
	}

	FNotificationInfo Info(Plan.Error);
	Info.SubText = Plan.ErrorDetail;
	PreviewScene->Play(MoveTemp(Plan));
	Info.ExpireDuration = 8.f;
	Info.bUseThrobber = false;
	Info.DefaultState = SNotificationItem::CS_Fail;
	Info.WidthOverride = 480.f;
	FVA_ComboGraphSaveChecks::ShowToast(Info);
}

void FVA_GraphAssetEditorApp::ReplayPreview()
{
	if (PreviewScene && PreviewScene->IsPlaygroundActive())
	{
		StartPlayground();
	}
	else if (WorkingGraphUi)
	{
		PreviewSelection(WorkingGraphUi->GetSelectedNodes());
	}
}

void FVA_GraphAssetEditorApp::TogglePlayground()
{
	if (PreviewScene && PreviewScene->IsPlaygroundActive())
	{
		PreviewScene->StopPlayground();
		ReplayPreview();
	}
	else if (StartPlayground())
	{
		PreviewScene->SetCaptureInput(true);
	}
}

void FVA_GraphAssetEditorApp::RequestPlaygroundRestart()
{
	if (!PreviewScene || !PreviewScene->IsPlaygroundActive())
	{
		return;
	}

	PlaygroundRestartTime = FPlatformTime::Seconds() + PlaygroundRestartDelay;
	if (!PlaygroundRestartHandle.IsValid())
	{
		PlaygroundRestartHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &FVA_GraphAssetEditorApp::HandlePlaygroundRestartTick));
	}
}

bool FVA_GraphAssetEditorApp::HandlePlaygroundRestartTick(float DeltaTime)
{
	if (FPlatformTime::Seconds() < PlaygroundRestartTime)
	{
		return true;
	}

	PlaygroundRestartHandle.Reset();
	if (PreviewScene && PreviewScene->IsPlaygroundActive())
	{
		StartPlayground();
	}
	return false;
}

FText FVA_GraphAssetEditorApp::MakePlaygroundPrompt(const FGuid& NodeGuid) const
{
	const TObjectPtr<UEdGraphNode>* Node =
		WorkingGraph ? WorkingGraph->Nodes.FindByPredicate(
						   [&NodeGuid](const UEdGraphNode* Candidate)
						   {
							   const UVA_EdGraphNodeBase* EdNode = Cast<UVA_EdGraphNodeBase>(Candidate);
							   const UVA_GraphNodeInfoBase* Info = EdNode ? EdNode->GetNodeInfo() : nullptr;
							   return NodeGuid.IsValid() ? Info && Info->NodeGuid == NodeGuid : Candidate && Candidate->IsA<UVA_EdGraphStartNode>();
						   })
					 : nullptr;
	if (!Node)
	{
		return FText::GetEmpty();
	}

	// One line per rule, except that the levels of a charged action share the line of its first rule after its key
	const UVA_EdGraphNode* ComboNode = Cast<UVA_EdGraphNode>(Node->Get());
	const UVA_GraphNodeInfo* Info = ComboNode ? ComboNode->GetComboNodeInfo() : nullptr;
	TArray<FString> Lines;
	TArray<TPair<const UInputAction*, int32>, TInlineAllocator<4>> ChargedLines;
	for (const UEdGraphPin* Pin : (*Node)->Pins)
	{
		const FVA_ComboChipCache::FChip* Chip = Pin->Direction == EGPD_Output ? ChipCache->Chips.Find(Pin) : nullptr;
		const UEdGraphNode* Target = Chip && !Pin->LinkedTo.IsEmpty() ? Pin->LinkedTo[0]->GetOwningNode() : nullptr;
		if (!Target)
		{
			continue;
		}

		const FString TargetTitle = Target->GetNodeTitle(ENodeTitleType::ListView).ToString();
		const UInputAction* Action = Info && Info->Transitions.IsValidIndex(Chip->RuleIndex) ? Info->Transitions[Chip->RuleIndex].InputAction.Get() : nullptr;
		if (!VA_GraphValidation::IsChargedAction(
				Info ? TConstArrayView<FVA_NodeTransitionRule>(Info->Transitions) : TConstArrayView<FVA_NodeTransitionRule>(), Action))
		{
			Lines.Add(FString::Printf(TEXT("%s -> %s"), *FVA_ComboChipCache::MakeText(*Chip), *TargetTitle));
			continue;
		}

		const TPair<const UInputAction*, int32>* Shared = ChargedLines.FindByPredicate([Action](const auto& Entry) { return Entry.Key == Action; });
		if (Shared)
		{
			Lines[Shared->Value] += FString::Printf(TEXT(", %s -> %s"), *FVA_ComboChipCache::MakeText(*Chip, false), *TargetTitle);
		}
		else
		{
			ChargedLines.Emplace(Action, Lines.Add(FString::Printf(TEXT("%s -> %s"), *FVA_ComboChipCache::MakeText(*Chip), *TargetTitle)));
		}
	}
	return FText::FromString(FString::Join(Lines, TEXT("\n")));
}

bool FVA_GraphAssetEditorApp::StartPlayground()
{
	if (!PreviewScene || !WorkingGraph || !WorkingAsset)
	{
		return false;
	}

	// A transient copy of the editor graph, so nothing the playground does reaches the asset, its package or a running game
	UVA_GraphAsset* PlayAsset = NewObject<UVA_GraphAsset>(GetTransientPackage(), NAME_None, RF_Transient);
	PlayAsset->ComboName = WorkingAsset->ComboName;
	PlayAsset->Tag = WorkingAsset->Tag;
	PlayAsset->Priority = WorkingAsset->Priority;
	PlayAsset->InputMappingContext = WorkingAsset->InputMappingContext;
	PlayAsset->ActivationInput = WorkingAsset->ActivationInput;
	PlayAsset->PreviewMesh = WorkingAsset->PreviewMesh;
	PlayAsset->KeyDisplayMappingContext = WorkingAsset->KeyDisplayMappingContext;
	WriteGraphToAsset(*WorkingGraph, *PlayAsset);

	FVA_GraphValidationInput Input;
	Input.Nodes = PlayAsset->Nodes;
	Input.OutputTargets = PlayAsset->OutputTargets;
	Input.StartNodeIndex = PlayAsset->StartNodeIndex;
	Input.PreviewMesh = PlayAsset->PreviewMesh;
	USkeletalMesh* Mesh = VA_GraphValidation::GetPreviewMesh(Input);
	PreviewScene->SetAnimClass(WorkingAsset->PreviewAnimClass);

	TArray<int32, TInlineAllocator<16>> ComboNodes;
	for (int32 NodeIndex = 0; NodeIndex < PlayAsset->Nodes.Num(); ++NodeIndex)
	{
		ComboNodes.Add(NodeIndex);
	}
	const int32 Misfit = Mesh ? VA_ComboPreviewPlan::FindSkeletonMisfit(Input, ComboNodes, *Mesh) : INDEX_NONE;

	if (Mesh && Misfit == INDEX_NONE && PreviewScene->StartPlayground(*PlayAsset, *Mesh))
	{
		return true;
	}

	FNotificationInfo Info(LOCTEXT("PlaygroundRefused", "The input playground cannot start"));
	Info.SubText = !Mesh                ? LOCTEXT("PlaygroundNoMesh", "Set Preview Mesh on the combo asset.")
				 : Misfit != INDEX_NONE ? FText::Format(LOCTEXT("PlaygroundMisfit", "{0}: the montage does not fit preview mesh {1}."),
											  VA_GraphValidation::GetNodeLabel(PlayAsset->Nodes, Misfit), FText::FromName(Mesh->GetFName()))
										: LOCTEXT("PlaygroundNoMontage", "No combo node has a montage.");
	Info.ExpireDuration = 8.f;
	Info.bUseThrobber = false;
	Info.DefaultState = SNotificationItem::CS_Fail;
	Info.WidthOverride = 480.f;
	FVA_ComboGraphSaveChecks::ShowToast(Info);
	return false;
}

void FVA_GraphAssetEditorApp::OnNodeDetailViewPropertiesUpdated(const FPropertyChangedEvent& Event)
{
	if (!WorkingGraphUi)
	{
		return;
	}

	if (UVA_EdGraphNodeBase* SelectedNode = GetSelectedNode(WorkingGraphUi->GetSelectedNodes()))
	{
		SelectedNode->OnPropertiesChanged(Event);
	}

	WorkingGraphUi->NotifyGraphChanged();
}

UVA_EdGraphNodeBase* FVA_GraphAssetEditorApp::GetSelectedNode(const FGraphPanelSelectionSet& Selection) const
{
	for (UObject* Object : Selection)
	{
		if (UVA_EdGraphNodeBase* Node = Cast<UVA_EdGraphNodeBase>(Object))
		{
			return Node;
		}
	}

	return nullptr;
}

void FVA_GraphAssetEditorApp::FillJsonToolbar(FToolBarBuilder& Builder)
{
	Builder.BeginSection(TEXT("Json"));
	Builder.AddComboButton(FUIAction(), FOnGetContent::CreateSP(this, &FVA_GraphAssetEditorApp::GenerateJsonMenu), LOCTEXT("JsonMenu", "JSON"),
		LOCTEXT("JsonMenuTooltip", "Export, import, copy and paste the combo graph as JSON"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("Icons.Export")));
	Builder.EndSection();
}

TSharedRef<SWidget> FVA_GraphAssetEditorApp::GenerateJsonMenu()
{
	const TWeakObjectPtr<UVA_GraphAsset> Asset = WorkingAsset.Get();
	auto WithAsset = [Asset](TFunction<void(UVA_GraphAsset&)> Action)
	{
		return FUIAction(FExecuteAction::CreateLambda(
			[Asset, Action]()
			{
				if (UVA_GraphAsset* Target = Asset.Get())
				{
					Action(*Target);
				}
			}));
	};

	const FName AppStyle = FAppStyle::GetAppStyleSetName();
	FMenuBuilder MenuBuilder(true, nullptr);
	MenuBuilder.AddMenuEntry(LOCTEXT("ExportJson", "Export JSON..."), LOCTEXT("ExportJsonTooltip", "Write the combo graph to a JSON file"),
		FSlateIcon(AppStyle, TEXT("Icons.Export")), WithAsset([](UVA_GraphAsset& Target) { VA_ComboGraphJson::ExportToFilesWithDialog({&Target}); }));
	MenuBuilder.AddMenuEntry(LOCTEXT("ImportJson", "Import JSON..."), LOCTEXT("ImportJsonTooltip", "Replace the combo graph with a JSON file"),
		FSlateIcon(AppStyle, TEXT("Icons.Import")), WithAsset([](UVA_GraphAsset& Target) { VA_ComboGraphJson::ImportFromFileWithDialog(Target); }));
	MenuBuilder.AddMenuEntry(LOCTEXT("CopyJson", "Copy as JSON"), LOCTEXT("CopyJsonTooltip", "Copy the combo graph to the clipboard as JSON"),
		FSlateIcon(AppStyle, TEXT("Icons.Clipboard")), WithAsset([](UVA_GraphAsset& Target) { VA_ComboGraphJson::CopyToClipboard(Target); }));
	MenuBuilder.AddMenuEntry(LOCTEXT("PasteJson", "Paste JSON"), LOCTEXT("PasteJsonTooltip", "Replace the combo graph with the JSON on the clipboard"),
		FSlateIcon(AppStyle, TEXT("Icons.Clipboard")), WithAsset([](UVA_GraphAsset& Target) { VA_ComboGraphJson::PasteFromClipboard(Target); }));
	return MenuBuilder.MakeWidget();
}

void FVA_GraphAssetEditorApp::FillDebugToolbar(FToolBarBuilder& Builder)
{
	Builder.BeginSection(TEXT("Debug"));
	Builder.AddComboButton(FUIAction(), FOnGetContent::CreateSP(this, &FVA_GraphAssetEditorApp::GenerateDebugTargetMenu),
		TAttribute<FText>::CreateSP(this, &FVA_GraphAssetEditorApp::GetDebugTargetText),
		LOCTEXT("DebugTargetTooltip", "Combo component whose current node is highlighted"), FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("Debug")));

	const FVA_ComboDebugCommands& DebugCommands = FVA_ComboDebugCommands::Get();
	Builder.AddToolBarButton(DebugCommands.Resume);
	Builder.AddToolBarButton(DebugCommands.AdvanceFrame);
	Builder.AddToolBarButton(DebugCommands.StepToNextNode);
	Builder.EndSection();

	FillKeyDisplayToolbar(Builder);
}

void FVA_GraphAssetEditorApp::FillKeyDisplayToolbar(FToolBarBuilder& Builder)
{
	using FKeyDisplayControl = SSegmentedControl<EVA_ComboKeyDisplay>;

	Builder.BeginSection(TEXT("KeyDisplay"));
	// clang-format off
	Builder.AddWidget(
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(6.f, 0.f)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("ShowKeys", "Show keys:"))
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(FKeyDisplayControl)
			.AddMetaData(FDriverMetaData::Id(TEXT("VA_ComboKeyDisplay")))
			.Value_Lambda([]() { return UVA_ComboEditorSettings::Get()->KeyDisplay; })
			.OnValueChanged_Lambda([](EVA_ComboKeyDisplay KeyDisplay) { UVA_ComboEditorSettings::Get()->SetKeyDisplay(KeyDisplay); })
			+ FKeyDisplayControl::Slot(EVA_ComboKeyDisplay::Action)
			.Text(LOCTEXT("KeyDisplayAction", "Action"))
			.ToolTip(LOCTEXT("KeyDisplayActionTooltip", "Wire chips show the input action"))
			+ FKeyDisplayControl::Slot(EVA_ComboKeyDisplay::KeyboardMouse)
			.Text(LOCTEXT("KeyDisplayKeyboardMouse", "Keyboard and mouse"))
			.ToolTip(LOCTEXT("KeyDisplayKeyboardMouseTooltip", "Wire chips show the first keyboard or mouse key of the asset's key display mapping context"))
			+ FKeyDisplayControl::Slot(EVA_ComboKeyDisplay::Gamepad)
			.Text(LOCTEXT("KeyDisplayGamepad", "Gamepad"))
			.ToolTip(LOCTEXT("KeyDisplayGamepadTooltip", "Wire chips show the first gamepad key of the asset's key display mapping context"))
		]);
	// clang-format on
	Builder.EndSection();
}

void FVA_GraphAssetEditorApp::FillTransportToolbar(FToolBarBuilder& Builder)
{
	const FPlayWorldCommands& PlayWorldCommands = FPlayWorldCommands::Get();

	Builder.BeginSection(TEXT("Transport"));
	Builder.AddToolBarButton(PlayWorldCommands.RepeatLastPlay);
	Builder.AddToolBarButton(PlayWorldCommands.StopPlaySession);
	Builder.EndSection();
}

TSharedRef<SWidget> FVA_GraphAssetEditorApp::GenerateDebugTargetMenu()
{
	FMenuBuilder MenuBuilder(true, nullptr);
	MenuBuilder.AddMenuEntry(LOCTEXT("AutoDebugTarget", "Auto (first PIE world)"),
		LOCTEXT("AutoDebugTargetTooltip", "Highlight any combo component that runs this asset in the first PIE world"), FSlateIcon(),
		FUIAction(FExecuteAction::CreateSP(this, &FVA_GraphAssetEditorApp::SetDebugTarget, TWeakObjectPtr<UVA_ComboComponent>(), FText())));

	// Every PIE world, labelled from its net mode
	TMap<const UWorld*, FText> WorldLabels;
	int32 NumClients = 0;
	if (GEditor)
	{
		for (const FWorldContext& Context : GEditor->GetWorldContexts())
		{
			const UWorld* World = Context.World();
			if (Context.WorldType != EWorldType::PIE || !World)
			{
				continue;
			}

			switch (World->GetNetMode())
			{
				case NM_DedicatedServer:
				case NM_ListenServer:
					WorldLabels.Add(World, LOCTEXT("ServerWorld", "Server"));
					break;
				case NM_Client:
					WorldLabels.Add(World, FText::Format(LOCTEXT("ClientWorld", "Client {0}"), ++NumClients));
					break;
				default:
					WorldLabels.Add(World, LOCTEXT("StandaloneWorld", "Standalone"));
					break;
			}
		}
	}

	if (WorldLabels.IsEmpty())
	{
		MenuBuilder.AddMenuEntry(LOCTEXT("StartPIEFirst", "(start PIE first)"), FText(), FSlateIcon(), FUIAction());
		return MenuBuilder.MakeWidget();
	}

	for (TObjectIterator<UVA_ComboComponent> It; It; ++It)
	{
		UVA_ComboComponent* Component = *It;
		const FText* WorldLabel = Component->IsTemplate() ? nullptr : WorldLabels.Find(Component->GetWorld());
		const AActor* Owner = Component->GetOwner();
		if (!WorldLabel || !Owner)
		{
			continue;
		}

		const FText Label = FText::Format(LOCTEXT("DebugTargetEntry", "{0} ({1})"), FText::FromString(Owner->GetActorNameOrLabel()), *WorldLabel);
		MenuBuilder.AddMenuEntry(Label, FText(), FSlateIcon(),
			FUIAction(FExecuteAction::CreateSP(this, &FVA_GraphAssetEditorApp::SetDebugTarget, TWeakObjectPtr<UVA_ComboComponent>(Component), Label)));
	}

	return MenuBuilder.MakeWidget();
}

FText FVA_GraphAssetEditorApp::GetDebugTargetText() const
{
	return DebugTarget.IsValid() ? DebugTargetLabel : LOCTEXT("AutoDebugTargetLabel", "Auto");
}

void FVA_GraphAssetEditorApp::SetDebugTarget(TWeakObjectPtr<UVA_ComboComponent> Component, FText Label)
{
	DebugTarget = Component;
	DebugTargetLabel = MoveTemp(Label);
	RefreshDebugHighlight();
}

bool FVA_GraphAssetEditorApp::ShouldDebugComponent(const UVA_ComboComponent& Component) const
{
	if (const UVA_ComboComponent* Target = DebugTarget.Get())
	{
		return &Component == Target;
	}

	const UWorld* FirstPIEWorld = VA_GraphAssetEditorAppPrivate::GetFirstPIEWorld();
	return FirstPIEWorld && Component.GetWorld() == FirstPIEWorld;
}

void FVA_GraphAssetEditorApp::HandleDebugNodeChanged(const UVA_ComboComponent* Component, const UVA_GraphAsset* Asset, const FGuid& NodeGuid)
{
	if (!Component || !ShouldDebugComponent(*Component))
	{
		return;
	}

	if (bStepToNextNode)
	{
		bStepToNextNode = false;
		if (!FPlayWorldCommandCallbacks::HasPlayWorldAndPaused())
		{
			FPlayWorldCommandCallbacks::PausePlaySession_Clicked();
		}
	}

	if (Asset == WorkingAsset && NodeGuid.IsValid())
	{
		HighlightComponent = Component;
		SetHighlightedNode(NodeGuid);
	}
	else if (Component == HighlightComponent.Get())
	{
		// The highlighted component stopped its graph or started another asset
		HighlightComponent.Reset();
		SetHighlightedNode(FGuid());
	}
}

void FVA_GraphAssetEditorApp::HandleEndPIE(bool bIsSimulating)
{
	bStepToNextNode = false;
	DebugTarget.Reset();
	DebugTargetLabel = FText();
	HighlightComponent.Reset();
	SetHighlightedNode(FGuid());
}

void FVA_GraphAssetEditorApp::RefreshDebugHighlight()
{
	HighlightComponent.Reset();
	FGuid ActiveNodeGuid;

	if (WorkingAsset && GEditor && GEditor->PlayWorld)
	{
		for (TObjectIterator<UVA_ComboComponent> It; It; ++It)
		{
			const UVA_ComboComponent* Component = *It;
			if (Component->IsTemplate() || !ShouldDebugComponent(*Component))
			{
				continue;
			}

			const FGuid NodeGuid = Component->GetActiveNodeGuid();
			if (NodeGuid.IsValid() && WorkingAsset->FindNodeIndexByGuid(NodeGuid) != INDEX_NONE)
			{
				HighlightComponent = Component;
				ActiveNodeGuid = NodeGuid;
				break;
			}
		}
	}

	SetHighlightedNode(ActiveNodeGuid);
}

void FVA_GraphAssetEditorApp::SetHighlightedNode(const FGuid& NodeGuid)
{
	if (!WorkingGraph)
	{
		return;
	}

	bool bChanged = false;
	for (UEdGraphNode* Node : WorkingGraph->Nodes)
	{
		if (UVA_EdGraphNodeBase* EdNode = Cast<UVA_EdGraphNodeBase>(Node))
		{
			const UVA_GraphNodeInfoBase* EdNodeInfo = EdNode->GetNodeInfo();
			const bool bIsCurrent = NodeGuid.IsValid() && EdNodeInfo && EdNodeInfo->NodeGuid == NodeGuid;
			bChanged |= EdNode->bDebugIsCurrentNode != bIsCurrent;
			EdNode->bDebugIsCurrentNode = bIsCurrent;

			// The node widget reads the montage position from this component for its playhead
			EdNode->DebugComponent = bIsCurrent ? HighlightComponent : nullptr;
		}
	}

	if (bChanged && WorkingGraphUi)
	{
		WorkingGraphUi->NotifyGraphChanged();
	}
}

void FVA_GraphAssetEditorApp::BindDebugCommands()
{
	const FVA_ComboDebugCommands& DebugCommands = FVA_ComboDebugCommands::Get();
	const FCanExecuteAction HasPlayWorld = FCanExecuteAction::CreateStatic(&FPlayWorldCommandCallbacks::HasPlayWorld);
	const FCanExecuteAction IsPaused = FCanExecuteAction::CreateStatic(&FPlayWorldCommandCallbacks::HasPlayWorldAndPaused);

	const TSharedRef<FUICommandList> Commands = GetToolkitCommands();
	Commands->MapAction(DebugCommands.Resume, FExecuteAction::CreateSP(this, &FVA_GraphAssetEditorApp::ResumePlaySession), IsPaused);
	Commands->MapAction(DebugCommands.AdvanceFrame, FExecuteAction::CreateStatic(&FPlayWorldCommandCallbacks::SingleFrameAdvance_Clicked), IsPaused);
	Commands->MapAction(DebugCommands.StepToNextNode, FExecuteAction::CreateSP(this, &FVA_GraphAssetEditorApp::StepToNextNode), HasPlayWorld);
}

void FVA_GraphAssetEditorApp::ResumePlaySession()
{
	bStepToNextNode = false;
	FPlayWorldCommandCallbacks::ResumePlaySession_Clicked();
}

void FVA_GraphAssetEditorApp::StepToNextNode()
{
	bStepToNextNode = true;
	FPlayWorldCommandCallbacks::ResumePlaySession_Clicked();
}

FGraphAppearanceInfo FVA_GraphAssetEditorApp::GetGraphAppearance() const
{
	FGraphAppearanceInfo Appearance;
	Appearance.CornerText = LOCTEXT("GraphCornerText", "COMBO GRAPH");
	Appearance.PIENotifyText = LOCTEXT("GraphPIENotifyText", "SIMULATING");

	// Every graph keeps its Start node, so a graph with nothing else counts as empty
	if (!WorkingGraph || Algo::AllOf(WorkingGraph->Nodes, [](const UEdGraphNode* Node) { return Cast<UVA_EdGraphStartNode>(Node) != nullptr; }))
	{
		Appearance.InstructionText = LOCTEXT("GraphInstructionText", "Right-click to add a combo node");
	}

	return Appearance;
}

void FVA_GraphAssetEditorApp::BindGraphCommands()
{
	GraphEditorCommands = MakeShared<FUICommandList>();

	const FGenericCommands& GenericCommands = FGenericCommands::Get();
	GraphEditorCommands->MapAction(GenericCommands.SelectAll, FExecuteAction::CreateSP(this, &FVA_GraphAssetEditorApp::SelectAllNodes),
		FCanExecuteAction::CreateSP(this, &FVA_GraphAssetEditorApp::CanSelectAllNodes));
	GraphEditorCommands->MapAction(GenericCommands.Delete, FExecuteAction::CreateSP(this, &FVA_GraphAssetEditorApp::DeleteSelectedNodes),
		FCanExecuteAction::CreateSP(this, &FVA_GraphAssetEditorApp::HasSelectedNodes));
	GraphEditorCommands->MapAction(GenericCommands.Copy, FExecuteAction::CreateSP(this, &FVA_GraphAssetEditorApp::CopySelectedNodes),
		FCanExecuteAction::CreateSP(this, &FVA_GraphAssetEditorApp::HasSelectedNodes));
	GraphEditorCommands->MapAction(GenericCommands.Cut, FExecuteAction::CreateSP(this, &FVA_GraphAssetEditorApp::CutSelectedNodes),
		FCanExecuteAction::CreateSP(this, &FVA_GraphAssetEditorApp::HasSelectedNodes));
	GraphEditorCommands->MapAction(GenericCommands.Paste, FExecuteAction::CreateSP(this, &FVA_GraphAssetEditorApp::PasteNodes),
		FCanExecuteAction::CreateSP(this, &FVA_GraphAssetEditorApp::CanPasteNodes));
	GraphEditorCommands->MapAction(GenericCommands.Duplicate, FExecuteAction::CreateSP(this, &FVA_GraphAssetEditorApp::DuplicateNodes),
		FCanExecuteAction::CreateSP(this, &FVA_GraphAssetEditorApp::HasSelectedNodes));

	// The editor's global transaction buffer
	GraphEditorCommands->MapAction(GenericCommands.Undo, FExecuteAction::CreateLambda([]() { GEditor->UndoTransaction(); }),
		FCanExecuteAction::CreateLambda([]() { return GEditor && GEditor->Trans && GEditor->Trans->CanUndo(); }));
	GraphEditorCommands->MapAction(GenericCommands.Redo, FExecuteAction::CreateLambda([]() { GEditor->RedoTransaction(); }),
		FCanExecuteAction::CreateLambda([]() { return GEditor && GEditor->Trans && GEditor->Trans->CanRedo(); }));
}

void FVA_GraphAssetEditorApp::SelectAllNodes()
{
	if (WorkingGraphUi)
	{
		WorkingGraphUi->SelectAllNodes();
	}
}

bool FVA_GraphAssetEditorApp::CanSelectAllNodes() const
{
	return WorkingGraphUi.IsValid();
}

bool FVA_GraphAssetEditorApp::HasSelectedNodes() const
{
	return WorkingGraphUi && !WorkingGraphUi->GetSelectedNodes().IsEmpty();
}

void FVA_GraphAssetEditorApp::DeleteSelectedNodes()
{
	if (!WorkingGraphUi || !WorkingGraph)
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("DeleteNodes", "Delete Nodes"));
	WorkingGraph->Modify();

	TArray<UEdGraphNode*> NodesToDelete;
	for (UObject* Object : WorkingGraphUi->GetSelectedNodes())
	{
		UEdGraphNode* Node = Cast<UEdGraphNode>(Object);
		if (Node && Node->CanUserDeleteNode())
		{
			NodesToDelete.Add(Node);
		}
	}

	WorkingGraphUi->ClearSelectionSet();

	for (UEdGraphNode* Node : NodesToDelete)
	{
		if (UVA_EdGraphNodeBase* EdNode = Cast<UVA_EdGraphNodeBase>(Node))
		{
			EdNode->RemoveBreakpoint();
		}

		Node->Modify();
		Node->DestroyNode();
	}

	WorkingGraphUi->NotifyGraphChanged();
}

void FVA_GraphAssetEditorApp::CopySelectedNodes()
{
	if (!WorkingGraphUi)
	{
		return;
	}

	TSet<UObject*> NodesToCopy;
	for (UObject* Object : WorkingGraphUi->GetSelectedNodes())
	{
		const UEdGraphNode* Node = Cast<UEdGraphNode>(Object);
		if (Node && Node->CanDuplicateNode())
		{
			NodesToCopy.Add(Object);
		}
	}

	FString ExportedText;
	FEdGraphUtilities::ExportNodesToText(NodesToCopy, ExportedText);
	FPlatformApplicationMisc::ClipboardCopy(*ExportedText);
}

void FVA_GraphAssetEditorApp::CutSelectedNodes()
{
	CopySelectedNodes();
	DeleteSelectedNodes();
}

bool FVA_GraphAssetEditorApp::CanPasteNodes() const
{
	FString ClipboardText;
	FPlatformApplicationMisc::ClipboardPaste(ClipboardText);
	return WorkingGraph && FEdGraphUtilities::CanImportNodesFromText(WorkingGraph, ClipboardText);
}

void FVA_GraphAssetEditorApp::PasteNodes()
{
	if (!WorkingGraph || !WorkingGraphUi)
	{
		return;
	}

	FString ClipboardText;
	FPlatformApplicationMisc::ClipboardPaste(ClipboardText);
	if (ClipboardText.IsEmpty())
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("PasteNodes", "Paste Nodes"));
	WorkingGraph->Modify();
	WorkingGraphUi->ClearSelectionSet();

	// Calls PostPasteNode, which gives each node new guids and its own node info
	TSet<UEdGraphNode*> PastedNodes;
	FEdGraphUtilities::ImportNodesFromText(WorkingGraph, ClipboardText, PastedNodes);
	if (PastedNodes.IsEmpty())
	{
		return;
	}

	// Moves the pasted nodes so their average position lands at the paste location
	FIntPoint PositionSum(0, 0);
	for (const UEdGraphNode* Node : PastedNodes)
	{
		PositionSum += FIntPoint(Node->NodePosX, Node->NodePosY);
	}

	const FVector2f PasteLocation = WorkingGraphUi->GetPasteLocation2f();
	const FIntPoint Offset(
		FMath::RoundToInt(PasteLocation.X) - PositionSum.X / PastedNodes.Num(), FMath::RoundToInt(PasteLocation.Y) - PositionSum.Y / PastedNodes.Num());

	for (UEdGraphNode* Node : PastedNodes)
	{
		Node->Modify();
		Node->NodePosX += Offset.X;
		Node->NodePosY += Offset.Y;
		Node->SnapToGrid(16);
		WorkingGraphUi->SetNodeSelection(Node, true);
	}

	WorkingGraphUi->NotifyGraphChanged();
}

void FVA_GraphAssetEditorApp::DuplicateNodes()
{
	CopySelectedNodes();
	PasteNodes();
}

void FVA_GraphAssetEditorApp::RefreshGraphEditor()
{
	if (WorkingGraph)
	{
		for (UEdGraphNode* Node : WorkingGraph->Nodes)
		{
			if (Node)
			{
				Node->ReconstructNode();
			}
		}

		WorkingGraph->NotifyGraphChanged();
	}

	if (WorkingGraphUi)
	{
		WorkingGraphUi->ClearSelectionSet();
		WorkingGraphUi->NotifyGraphChanged();
	}
}

UEdGraphNode* FVA_GraphAssetEditorApp::FocusNode(const FGuid& NodeGuid)
{
	if (!WorkingGraph || !WorkingGraphUi || !NodeGuid.IsValid())
	{
		return nullptr;
	}

	for (UEdGraphNode* Node : WorkingGraph->Nodes)
	{
		const UVA_EdGraphNodeBase* EdNode = Cast<UVA_EdGraphNodeBase>(Node);
		if (EdNode && EdNode->GetNodeInfo() && EdNode->GetNodeInfo()->NodeGuid == NodeGuid)
		{
			// JumpToNode would select on the panel's next tick, which a hidden panel does not get
			WorkingGraphUi->ClearSelectionSet();
			WorkingGraphUi->SetNodeSelection(Node, true);
			WorkingGraphUi->JumpToNode(Node, false, false);
			return Node;
		}
	}
	return nullptr;
}

void FVA_GraphAssetEditorApp::HandleNodeDoubleClicked(UEdGraphNode* Node)
{
	const UVA_EdGraphNodeBase* EdNode = Cast<UVA_EdGraphNodeBase>(Node);
	const UVA_GraphTransitionNodeInfo* LinkInfo = EdNode ? Cast<UVA_GraphTransitionNodeInfo>(EdNode->GetNodeInfo()) : nullptr;
	const UVA_GraphAsset* LinkedAsset = LinkInfo ? LinkInfo->TargetGraph.Get() : nullptr;
	if (!LinkedAsset)
	{
		return;
	}

	// Without a guid the link enters the asset's first node
	const UVA_GraphNodeInfoBase* EnteredInfo = LinkedAsset->GetNodeInfo(UVA_GraphAsset::GetLinkTarget(*LinkInfo));
	const FGuid EnteredGuid = LinkInfo->TargetNodeGuid.IsValid() ? LinkInfo->TargetNodeGuid : EnteredInfo ? EnteredInfo->NodeGuid : FGuid();
	FVA_ComboGraphSaveChecks::FocusNode(FSoftObjectPath(LinkedAsset), EnteredGuid);
}

void FVA_GraphAssetEditorApp::SetFrameDataTable(const TSharedRef<SVA_ComboFrameDataTable>& InFrameDataTable)
{
	FrameDataTable = InFrameDataTable;
	InFrameDataTable->SetRows(FrameDataRows);
}

void FVA_GraphAssetEditorApp::SelectFrameDataRow(const FVA_ComboFrameDataRow& Row)
{
	UEdGraphNode* Node = FocusNode(Row.NodeGuid);
	if (Node && Row.RuleIndex != INDEX_NONE)
	{
		SelectRule(*Node, Row.RuleIndex);
	}
}

void FVA_GraphAssetEditorApp::SelectRule(UEdGraphNode& Node, int32 RuleIndex)
{
	if (!WorkingGraphUi)
	{
		return;
	}

	// Selecting the node fills Details with its node info and clears the previous rule
	WorkingGraphUi->ClearSelectionSet();
	WorkingGraphUi->SetNodeSelection(&Node, true);

	const UVA_EdGraphNode* ComboNode = Cast<UVA_EdGraphNode>(&Node);
	const UVA_GraphNodeInfo* Info = ComboNode ? ComboNode->GetComboNodeInfo() : nullptr;
	if (!Info || !Info->Transitions.IsValidIndex(RuleIndex))
	{
		return;
	}

	SelectedRuleIndex = RuleIndex;
	for (const TPair<const UEdGraphPin*, FVA_ComboChipCache::FChip>& Pair : ChipCache->Chips)
	{
		if (Pair.Value.Node.Get() == &Node && Pair.Value.RuleIndex == RuleIndex)
		{
			ChipCache->SelectedPin = Pair.Key;
		}
	}

	if (SelectedNodeDetailView)
	{
		// The detail tree names an array element by the array property, then the inner property with the element index
		FArrayProperty* TransitionsProperty =
			CastFieldChecked<FArrayProperty>(UVA_GraphNodeInfo::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UVA_GraphNodeInfo, Transitions)));
		FPropertyPath Path;
		Path.AddProperty(FPropertyInfo(TransitionsProperty));
		Path.AddProperty(FPropertyInfo(TransitionsProperty->Inner, RuleIndex));
		SelectedNodeDetailView->HighlightProperty(Path);
	}
}

FReply FVA_GraphAssetEditorApp::HandleGraphClicked(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	// Geometry is the graph panel's in desktop space. The chip rects are in its paint space, which is relative to the window, so the click
	// goes there through the panel's local space, as the hover does.
	const SGraphPanel* Panel = WorkingGraphUi ? WorkingGraphUi->GetGraphPanel() : nullptr;
	const FVector2f PaintPosition =
		Panel ? Panel->GetPaintSpaceGeometry().LocalToAbsolute(Geometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition())) : FVector2f::ZeroVector;

	// The chip's pin is only a key here, so a pin rebuilt since the last validation is never read
	const UEdGraphPin* Pin = Panel && MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton ? ChipCache->FindPinAt(PaintPosition) : nullptr;
	const FVA_ComboChipCache::FChip* Chip = Pin ? ChipCache->Chips.Find(Pin) : nullptr;
	UEdGraphNode* Node = Chip ? Chip->Node.Get() : nullptr;
	if (!Node || Chip->RuleIndex == INDEX_NONE)
	{
		return FReply::Unhandled();
	}

	SelectRule(*Node, Chip->RuleIndex);
	return FReply::Handled();
}

void FVA_GraphAssetEditorApp::SaveAsset_Execute()
{
	if (ValidateForSave(false))
	{
		FWorkflowCentricApplication::SaveAsset_Execute();
	}
}

void FVA_GraphAssetEditorApp::SaveAssetAs_Execute()
{
	if (ValidateForSave(true))
	{
		FWorkflowCentricApplication::SaveAssetAs_Execute();
	}
}

bool FVA_GraphAssetEditorApp::ValidateForSave(bool bSaveAs)
{
	if (!WorkingAsset)
	{
		return true;
	}

	UpdateWorkingAssetFromGraph();

	TArray<FVA_GraphIssue> Issues;
	VA_GraphValidation::Validate(*WorkingAsset, Issues);
	if (VA_GraphValidation::CountErrors(Issues) == 0)
	{
		return true;
	}

	FVA_ComboGraphSaveChecks::ReportIssues(*WorkingAsset, Issues);
	FVA_ComboGraphSaveChecks::ShowSaveRefused(*WorkingAsset, Issues, FSimpleDelegate::CreateSP(this, &FVA_GraphAssetEditorApp::SaveAnyway, bSaveAs));
	return false;
}

void FVA_GraphAssetEditorApp::SaveAnyway(bool bSaveAs)
{
	FVA_ComboGraphSaveChecks::SaveAnyway(
		[this, bSaveAs]()
		{
			if (bSaveAs)
			{
				FWorkflowCentricApplication::SaveAssetAs_Execute();
			}
			else
			{
				FWorkflowCentricApplication::SaveAsset_Execute();
			}
		});
}

void FVA_GraphAssetEditorApp::RequestValidation()
{
	if (!ValidationTickHandle.IsValid())
	{
		ValidationTickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &FVA_GraphAssetEditorApp::HandleValidationTick));
	}
}

bool FVA_GraphAssetEditorApp::HandleValidationTick(float DeltaTime)
{
	ValidationTickHandle.Reset();
	RunValidation();
	return false;
}

void FVA_GraphAssetEditorApp::RunValidation()
{
	FText FlattenError;
	if (!WorkingAsset || !WorkingGraph || !FlattenGraph(*WorkingGraph, LiveGraph, FlattenError))
	{
		return;
	}

	FVA_GraphValidationInput Input;
	Input.Asset = WorkingAsset;
	Input.Nodes = LiveGraph.Nodes;
	Input.OutputTargets = LiveGraph.OutputTargets;
	Input.StartNodeIndex = LiveGraph.StartNodeIndex;
	Input.KeyMappingContext = WorkingAsset->GetKeyDisplayMappingContext();
	Input.PreviewMesh = WorkingAsset->PreviewMesh;
	Input.PreviewAnimClass = WorkingAsset->PreviewAnimClass;
	VA_GraphValidation::Validate(Input, LiveIssues);

	LiveReferences.Reset();
	LiveReferences.Add(Input.KeyMappingContext);
	LiveReferences.Add(Input.PreviewMesh);
	for (const FVA_GraphNode& Node : LiveGraph.Nodes)
	{
		if (const UVA_GraphNodeInfo* ComboInfo = Cast<UVA_GraphNodeInfo>(Node.NodeInfo))
		{
			LiveReferences.Add(ComboInfo->Montage.Get());
		}
	}

	// The node's error state (worst severity, one line per issue) and its presentation, which the node widgets read. Issues come in node order.
	// Only nodes whose error state changed rebuild their widgets, so the panel keeps its layout and any pending zoom.
	int32 IssueIndex = 0;
	FString ErrorMsg;
	for (int32 NodeIndex = 0; NodeIndex < LiveGraph.EdNodes.Num(); ++NodeIndex)
	{
		const int32 FirstIssue = IssueIndex;
		int32 ErrorType = EMessageSeverity::Info;
		ErrorMsg.Reset();
		for (; IssueIndex < LiveIssues.Num() && LiveIssues[IssueIndex].NodeIndex == NodeIndex; ++IssueIndex)
		{
			const FVA_GraphIssue& Issue = LiveIssues[IssueIndex];
			ErrorType = FMath::Min<int32>(ErrorType, Issue.Severity == EVA_GraphIssueSeverity::Error ? EMessageSeverity::Error : EMessageSeverity::Warning);
			ErrorMsg += ErrorMsg.IsEmpty() ? Issue.Message.ToString() : TEXT("\n") + Issue.Message.ToString();
		}

		UVA_EdGraphNodeBase* EdNode = LiveGraph.EdNodes[NodeIndex];
		FVA_ComboNodePresentation Presentation = VA_ComboGraphPresentation::MakeNodePresentation(
			Cast<UVA_GraphNodeInfo>(EdNode->GetNodeInfo()), MakeArrayView(LiveIssues).Slice(FirstIssue, IssueIndex - FirstIssue));

		// A transition node shows its target's name, and a link to a combo asset the asset's name and the node it enters
		const FVA_GraphNode& FlatNode = LiveGraph.Nodes[NodeIndex];
		const UVA_GraphTransitionNodeInfo* TransitionInfo =
			FlatNode.NodeType == EVA_GraphNodeType::TransitionNode ? Cast<UVA_GraphTransitionNodeInfo>(FlatNode.NodeInfo) : nullptr;
		const int32 TargetIndex = TransitionInfo && FlatNode.NumOutputs > 0 ? LiveGraph.OutputTargets[FlatNode.FirstOutput] : INDEX_NONE;
		if (TransitionInfo && TransitionInfo->TargetGraph)
		{
			Presentation.Title = VA_GraphValidation::GetLinkLabel(Input, *TransitionInfo);
		}
		else if (LiveGraph.EdNodes.IsValidIndex(TargetIndex))
		{
			Presentation.Title = LiveGraph.EdNodes[TargetIndex]->GetNodeTitle(ENodeTitleType::ListView);
		}
		EdNode->SetPresentation(MakeShared<const FVA_ComboNodePresentation>(MoveTemp(Presentation)));

		const bool bHasMessage = !ErrorMsg.IsEmpty();
		if (EdNode->bHasCompilerMessage != bHasMessage || EdNode->ErrorType != ErrorType || EdNode->ErrorMsg != ErrorMsg)
		{
			EdNode->bHasCompilerMessage = bHasMessage;
			EdNode->ErrorType = ErrorType;
			EdNode->ErrorMsg = ErrorMsg;
			if (WorkingGraphUi)
			{
				WorkingGraphUi->RefreshNode(*EdNode);
			}
		}
	}

	RebuildChips();

	VA_ComboFrameData::MakeRows(Input, FrameDataRows);
	if (const TSharedPtr<SVA_ComboFrameDataTable> Table = FrameDataTable.Pin())
	{
		Table->SetRows(FrameDataRows);
	}
}

void FVA_GraphAssetEditorApp::RebuildChips()
{
	ChipCache->Chips.Reset();
	ChipCache->InvalidateShapes();
	if (!WorkingAsset || !WorkingGraph)
	{
		return;
	}

	const UInputMappingContext* KeyContext = WorkingAsset->GetKeyDisplayMappingContext();
	const EVA_ComboKeyDisplay KeyDisplay = UVA_ComboEditorSettings::Get()->KeyDisplay;
	for (UEdGraphNode* Node : WorkingGraph->Nodes)
	{
		if (Cast<UVA_EdGraphStartNode>(Node))
		{
			for (const UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin->Direction == EGPD_Output)
				{
					FVA_ComboChipCache::FChip Chip =
						FVA_ComboChipCache::MakeChip(VA_ComboGraphPresentation::MakeStartChipModel(WorkingAsset->ActivationInput, KeyContext, KeyDisplay));
					Chip.ToolTip = VA_ComboGraphPresentation::MakeMappingList(WorkingAsset->ActivationInput, KeyContext);
					Chip.Node = Node;
					ChipCache->Chips.Add(Pin, MoveTemp(Chip));
				}
			}
			continue;
		}

		const UVA_EdGraphNode* ComboNode = Cast<UVA_EdGraphNode>(Node);
		const UVA_GraphNodeInfo* Info = ComboNode ? ComboNode->GetComboNodeInfo() : nullptr;
		if (!Info)
		{
			continue;
		}

		// Output pin i is rule i. Issues are sorted errors first, so the first one of a rule is its worst.
		const TArray<FVA_GraphIssue>& Issues = ComboNode->GetPresentation().Issues;
		int32 RuleIndex = 0;
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin->Direction != EGPD_Output || !Info->Transitions.IsValidIndex(RuleIndex))
			{
				continue;
			}

			FVA_ComboChipModel Model = VA_ComboGraphPresentation::MakeChipModel(Info->Transitions, RuleIndex, KeyContext, KeyDisplay);
			if (const FVA_GraphIssue* Issue = Issues.FindByPredicate([RuleIndex](const FVA_GraphIssue& Candidate) { return Candidate.RuleIndex == RuleIndex; }))
			{
				Model.Issue = Issue->Severity;
			}

			FVA_ComboChipCache::FChip Chip = FVA_ComboChipCache::MakeChip(Model);
			Chip.ToolTip = VA_ComboGraphPresentation::MakeChipToolTip(Info->Transitions, RuleIndex, KeyContext);
			Chip.Node = Node;
			Chip.RuleIndex = RuleIndex;
			ChipCache->Chips.Add(Pin, MoveTemp(Chip));
			if (SelectedRuleIndex == RuleIndex && WorkingGraphUi && WorkingGraphUi->GetSelectedNodes().Contains(Node))
			{
				ChipCache->SelectedPin = Pin;
			}
			++RuleIndex;
		}
	}

	// The key prompt shows the chips' text
	if (PreviewScene)
	{
		PreviewScene->RefreshPrompt();
	}
}

void FVA_GraphAssetEditorApp::HandleObjectModified(UObject* Object)
{
	if (Object && (Object == WorkingAsset || Object->IsIn(WorkingAsset) || LiveReferences.Contains(Object)))
	{
		RequestValidation();
		RequestPlaygroundRestart();
	}
}

void FVA_GraphAssetEditorApp::HandleObjectPropertyChanged(UObject* Object, FPropertyChangedEvent& Event)
{
	HandleObjectModified(Object);
}

#undef LOCTEXT_NAMESPACE
