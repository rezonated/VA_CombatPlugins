// Copyright (c) 2026 Vanan Andreas.

#include "ActorComponents/VA_ComboComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "CQTest.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "Editor.h"
#include "Engine/GameViewportClient.h"
#include "FileHelpers.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MetaData/DriverIdMetaData.h"
#include "Framework/Commands/UICommandList.h"
#include "GameFramework/PlayerController.h"
#include "GraphEditor.h"
#include "Graph/VA_ComboHitWindows.h"
#include "Graph/VA_ComboInputConditions.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_GraphTransitionNodeInfo.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "IAutomationDriver.h"
#include "IAutomationDriverModule.h"
#include "IDetailsView.h"
#include "IDriverElement.h"
#include "IDriverSequence.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "Kismet2/DebuggerCommands.h"
#include "LocateBy.h"
#include "MessageLogModule.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "SGraphNode.h"
#include "SGraphPanel.h"
#include "SGraphPin.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UnrealClient.h"
#include "VA_ComboBreakpointSettings.h"
#include "VA_ComboDebugCommands.h"
#include "VA_ComboEditorSettings.h"
#include "VA_ComboEditorTestUtils.h"
#include "VA_ComboGraphPresentation.h"
#include "VA_ComboGraphSaveChecks.h"
#include "VA_ComboNodeTooltip.h"
#include "VA_ComboPreviewCharacter.h"
#include "VA_ComboPreviewScene.h"
#include "VA_ComboSequencerTags.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestGameMode.h"
#include "VA_ComboTestPIE.h"
#include "VA_ComboTestScreenshot.h"
#include "VA_ComboTestWorld.h"
#include "VA_EdGraphEndNode.h"
#include "VA_EdGraphNode.h"
#include "VA_EdGraphNodeBase.h"
#include "VA_EdGraphStartNode.h"
#include "VA_EdGraphTransitionNode.h"
#include "VA_GraphAssetEditorApp.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#if WITH_GAMEPLAY_DEBUGGER_MENU
#include "GameplayDebuggerCategory.h"
#include "GameplayDebuggerCategoryReplicator.h"
#include "GameplayDebuggerPlayerManager.h"
#endif

// The UI state catalog for the designer: one capture per state of the combo graph editor in <project>/Saved/Design/Catalog. RunComboTests.ps1
// -Suite Catalog runs it in a windowed editor and adds the page and the mockups. Not part of the normal suites.
namespace VA_ComboCatalogTests
{
	using namespace VA_ComboTests;
	using namespace VA_ComboEditorTests;

	constexpr EAutomationTestFlags CatalogTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// Slate application scale of every capture: 100 %, as most users see the editor
	constexpr float CaptureScale = 1.f;

	// The issue pulse of VA_ComboGraphPresentation::PaintNodeFrame: its period, the frames of a strip, and the peak every other capture shows
	constexpr double PulsePeriod = 1.6;
	constexpr int32 PulseFrames = 8;
	constexpr double PulsePeak = 0.8;

	// Graph units around a captured node, enough for its pins, badge, breakpoint dot, paused arrow and glow
	constexpr float NodeMargin = 36.f;

	FString CatalogFile(const TCHAR* Name)
	{
		return FPaths::ProjectSavedDir() / TEXT("Design") / TEXT("Catalog") / FString(Name) + TEXT(".png");
	}

	// Frames side by side, 8 px apart
	bool SaveStrip(const TArray<TArray<FColor>>& Frames, const FIntPoint& FrameSize, const FString& Filename)
	{
		constexpr int32 Gap = 8;
		const FIntPoint Size(Frames.Num() * (FrameSize.X + Gap) - Gap, FrameSize.Y);
		TArray<FColor> Pixels;
		Pixels.Init(FColor(0x0a, 0x0a, 0x0a), Size.X * Size.Y);
		for (int32 FrameIndex = 0; FrameIndex < Frames.Num(); ++FrameIndex)
		{
			if (Frames[FrameIndex].Num() != FrameSize.X * FrameSize.Y)
			{
				return false;
			}
			for (int32 Y = 0; Y < FrameSize.Y; ++Y)
			{
				FMemory::Memcpy(&Pixels[Y * Size.X + FrameIndex * (FrameSize.X + Gap)], &Frames[FrameIndex][Y * FrameSize.X], FrameSize.X * sizeof(FColor));
			}
		}
		return SavePng(Filename, Pixels, Size);
	}

	// A transient copy of Source named Name, with only the notifies Keep accepts
	UAnimMontage* CopyMontage(const TCHAR* SourceName, const TCHAR* Name, TFunctionRef<bool(const FAnimNotifyEvent&)> Keep)
	{
		UAnimMontage* Source = LoadMontage(SourceName);
		if (!Source)
		{
			return nullptr;
		}

		// The node shows the montage's name, so a copy keeps Name and is reused while an earlier case's copy still exists
		if (UAnimMontage* Existing = FindObject<UAnimMontage>(GetTransientPackage(), Name))
		{
			return Existing;
		}

		UAnimMontage* Copy = DuplicateObject<UAnimMontage>(Source, GetTransientPackage(), Name);
		Copy->Notifies.RemoveAll([&Keep](const FAnimNotifyEvent& Event) { return !Keep(Event); });
		return Copy;
	}

	// The window is a notify state, the combo event a plain notify
	bool IsWindow(const FAnimNotifyEvent& Event)
	{
		return Event.NotifyStateClass != nullptr;
	}

	bool IsEvent(const FAnimNotifyEvent& Event)
	{
		return Event.Notify != nullptr;
	}

	FVA_NodeTransitionRule InterruptRule(UInputAction* Action)
	{
		FVA_NodeTransitionRule Rule;
		Rule.InputAction = Action;
		Rule.bTransitionInterrupts = true;
		Rule.bInterruptRequiresTransitionWindow = false;
		return Rule;
	}

	FVA_NodeTransitionRule EventRule()
	{
		FVA_NodeTransitionRule Rule;
		Rule.GameplayEvent = VA_ComboSequencerTestTags::Event_Hit;
		Rule.bTransitionInterrupts = true;
		Rule.bInterruptRequiresTransitionWindow = false;
		return Rule;
	}

	FVA_NodeTransitionRule WithTag(FVA_NodeTransitionRule Rule, bool bMustHave)
	{
		(bMustHave ? Rule.OwnerMustHaveTags : Rule.OwnerMustNotHaveTags).AddTag(VA_ComboSequencerTestTags::State_Allowed);
		return Rule;
	}

	void Place(UEdGraphNode& Node, int32 X, int32 Y)
	{
		Node.NodePosX = X;
		Node.NodePosY = Y;
	}

	template <typename NodeType> NodeType* AddNamedNode(UEdGraph& Graph, const TCHAR* Name, int32 X, int32 Y)
	{
		NodeType* Node = AddNode<NodeType>(Graph);
		Node->GetNodeInfo()->NodeName = Name;
		Place(*Node, X, Y);
		return Node;
	}

	UVA_EdGraphNode* AddPlacedComboNode(UEdGraph& Graph, const TCHAR* Name, UAnimMontage* Montage, TArray<FVA_NodeTransitionRule> Rules, int32 X, int32 Y)
	{
		UVA_EdGraphNode* Node = AddComboNode(Graph, Name, Montage, MoveTemp(Rules));
		Place(*Node, X, Y);
		return Node;
	}

	// Links every output of From to To
	void ConnectAll(const UEdGraphNode& From, UEdGraphNode& To)
	{
		for (UEdGraphPin* Output : GetOutputs(From))
		{
			Connect(Output, To);
		}
	}

	// The first widget of the type under Root, Root included, depth first
	TSharedPtr<SWidget> FindWidgetOfType(const TSharedRef<SWidget>& Root, FName Type)
	{
		if (Root->GetType() == Type)
		{
			return Root;
		}

		FChildren* Children = Root->GetChildren();
		for (int32 ChildIndex = 0; Children && ChildIndex < Children->Num(); ++ChildIndex)
		{
			if (TSharedPtr<SWidget> Found = FindWidgetOfType(Children->GetChildAt(ChildIndex), Type))
			{
				return Found;
			}
		}
		return nullptr;
	}

	TSharedPtr<SWidget> FindDriverWidget(const TSharedRef<SWidget>& Root, FName Id)
	{
		const TSharedPtr<FDriverIdMetaData> MetaData = Root->GetMetaData<FDriverIdMetaData>();
		if (MetaData && MetaData->Id == Id)
		{
			return Root;
		}

		FChildren* Children = Root->GetChildren();
		for (int32 ChildIndex = 0; Children && ChildIndex < Children->Num(); ++ChildIndex)
		{
			if (TSharedPtr<SWidget> Found = FindDriverWidget(Children->GetChildAt(ChildIndex), Id))
			{
				return Found;
			}
		}
		return nullptr;
	}

	TEST_CLASS_WITH_FLAGS_AND_TAGS(Catalog, "VA.ComboSequencer", CatalogTestFlags, TEXT("[UI]"))
	{
		// The asset a case creates, and the asset whose editor the captures read, which is CG_VA_Basic in the PIE case
		TStrongObjectPtr<UVA_GraphAsset> Asset;
		TWeakObjectPtr<UVA_GraphAsset> Edited;

		TSharedPtr<IAsyncAutomationDriver, ESPMode::ThreadSafe> Driver;
		EVA_ComboKeyDisplay SavedKeyDisplay = EVA_ComboKeyDisplay::Action;
		float SavedScale = 1.f;
		TSharedPtr<SWindow> ListingWindow;
		TArray<FString> Files;

		// The editor window this case maximized, restored afterwards
		TWeakPtr<SWindow> MaximizedWindow;

		// The PIE case's breakpoint, input and the key display context it swaps
		FGuid DebugBreakpointGuid;
		TUniquePtr<FComboInputActions> InputActions;
		TOptional<TObjectPtr<UInputMappingContext>> SavedDebugKeyContext;

		// The hit windows binding the Frame Data case replaces
		TOptional<FVA_ComboHitWindows::FGetHitWindows> SavedHitWindows;

		BEFORE_EACH()
		{
			IAutomationDriverModule::Get().Enable();
			Driver = IAutomationDriverModule::Get().CreateAsyncDriver();
			SavedKeyDisplay = UVA_ComboEditorSettings::Get()->KeyDisplay;
			UVA_ComboEditorSettings::Get()->SetKeyDisplay(EVA_ComboKeyDisplay::Action);
			SavedScale = FSlateApplication::Get().GetApplicationScale();
			FSlateApplication::Get().SetApplicationScale(CaptureScale);
			VA_ComboGraphPresentation::PulseTimeOverride = PulsePeak;
		}

		AFTER_EACH()
		{
			Driver.Reset();
			IAutomationDriverModule::Get().Disable();
			UVA_ComboEditorSettings::Get()->SetKeyDisplay(SavedKeyDisplay);
			FSlateApplication::Get().SetApplicationScale(SavedScale);
			VA_ComboGraphPresentation::PulseTimeOverride.Reset();
			InputActions.Reset();
			if (SavedHitWindows.IsSet())
			{
				FVA_ComboHitWindows::GetHitWindows = SavedHitWindows.GetValue();
				SavedHitWindows.Reset();
			}

			UVA_GraphAsset* EditedAsset = Edited.Get();
			if (EditedAsset && EditedAsset != Asset.Get())
			{
				if (SavedDebugKeyContext.IsSet())
				{
					EditedAsset->KeyDisplayMappingContext = SavedDebugKeyContext.GetValue();
				}
				CloseEditors(*EditedAsset);
				UVA_ComboBreakpointSettings* Settings = UVA_ComboBreakpointSettings::Get();
				if (Settings->HasBreakpoint(*EditedAsset, DebugBreakpointGuid))
				{
					Settings->ToggleBreakpoint(*EditedAsset, DebugBreakpointGuid);
				}
			}
			if (ListingWindow)
			{
				ListingWindow->RequestDestroyWindow();
			}
			if (const TSharedPtr<SNotificationItem> Toast = FVA_ComboGraphSaveChecks::GetLastToast().Item.Pin())
			{
				Toast->Fadeout();
			}
			FSlateApplication::Get().DismissAllMenus();
			if (const TSharedPtr<SWindow> Window = MaximizedWindow.Pin())
			{
				Window->Restore();
			}
			if (Asset)
			{
				CloseEditors(*Asset);
				Asset->ClearFlags(RF_Standalone);
			}
			for (const FString& File : Files)
			{
				IFileManager::Get().Delete(*File, false, true, true);
			}
			ResetUndoBuffer();
		}

		// Opens the asset editor for a new asset that Fill writes. Its activation input is IA_VA_TestAttack and its key display context IMC_VA_Test.
		void OpenAsset(TFunctionRef<void(UEdGraph&)> Fill)
		{
			Asset.Reset(NewTestAsset());
			Edited = Asset.Get();
			Asset->ActivationInput = LoadInputAction(TEXT("IA_VA_TestAttack"));
			Asset->KeyDisplayMappingContext = LoadMappingContext(TEXT("IMC_VA_Test"));
			UEdGraph* Graph = NewEditorGraph(*Asset);
			Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
			Fill(*Graph);
			FVA_GraphAssetEditorApp::WriteGraphToAsset(*Graph, *Asset);
			FVA_GraphAssetEditorApp* App = OpenEditor(*Asset);
			ASSERT_THAT(IsTrue(App && App->GetWorkingGraphUi(), TEXT("the asset editor opens")));
			MaximizeEditorWindow(*App);
			App->GetWorkingGraphUi()->ZoomToFit(false);

			// The montage thumbnails render in the shared pool over the next frames
			TestCommandBuilder.WaitDelay(TEXT("the graph and its thumbnails draw"), FTimespan::FromSeconds(1.5));
			MoveMouseAway();
		}

		// The saved window size varies between users, so every capture uses the maximized editor window
		void MaximizeEditorWindow(const FVA_GraphAssetEditorApp& App)
		{
			const TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(App.GetWorkingGraphUi().ToSharedRef());
			if (Window && !Window->IsWindowMaximized())
			{
				Window->Maximize();
				MaximizedWindow = Window;
			}
		}

		FVA_GraphAssetEditorApp* GetApp() const
		{
			const UVA_GraphAsset* EditedAsset = Edited.Get();
			return EditedAsset ? FindEditor(*EditedAsset) : nullptr;
		}

		UEdGraph* WorkingGraph() const
		{
			const FVA_GraphAssetEditorApp* App = GetApp();
			return App ? App->GetWorkingGraph() : nullptr;
		}

		TSharedPtr<SGraphEditor> GraphUi() const
		{
			const FVA_GraphAssetEditorApp* App = GetApp();
			return App ? App->GetWorkingGraphUi() : nullptr;
		}

		// "Start", or the node whose node info has this name
		UVA_EdGraphNodeBase* FindGraphNode(const FString& Name) const
		{
			const UEdGraph* Graph = WorkingGraph();
			for (int32 NodeIndex = 0; Graph && NodeIndex < Graph->Nodes.Num(); ++NodeIndex)
			{
				UVA_EdGraphNodeBase* Node = Cast<UVA_EdGraphNodeBase>(Graph->Nodes[NodeIndex]);
				const UVA_GraphNodeInfoBase* Info = Node ? Node->GetNodeInfo() : nullptr;
				const bool bStart = Cast<UVA_EdGraphStartNode>(Node) != nullptr;
				if (Node && (Name == TEXT("Start") ? bStart : !bStart && Info && Info->NodeName == FName(*Name)))
				{
					return Node;
				}
			}
			return nullptr;
		}

		TSharedPtr<SGraphNode> FindNodeWidget(const FString& Name) const
		{
			const TSharedPtr<SGraphEditor> Ui = GraphUi();
			const UEdGraphNode* Node = FindGraphNode(Name);
			return Ui && Node && Ui->GetGraphPanel() ? Ui->GetGraphPanel()->GetNodeWidgetFromGuid(Node->NodeGuid) : nullptr;
		}

		// The input pin, or output OutputIndex
		TSharedPtr<SGraphPin> FindPinWidget(const FString& NodeName, int32 OutputIndex) const
		{
			UVA_EdGraphNodeBase* Node = FindGraphNode(NodeName);
			const TSharedPtr<SGraphNode> Widget = FindNodeWidget(NodeName);
			if (!Node || !Widget)
			{
				return nullptr;
			}

			const TArray<UEdGraphPin*> Outputs = GetOutputs(*Node);
			UEdGraphPin* Pin = OutputIndex == INDEX_NONE ? Node->GetInputPin() : Outputs.IsValidIndex(OutputIndex) ? Outputs[OutputIndex] : nullptr;
			return Pin ? Widget->FindWidgetForPin(Pin) : nullptr;
		}

		// The output pin that keys the chip of a node's rule. Start's chip is on its only output.
		const UEdGraphPin* FindRulePin(const FString& NodeName, int32 RuleIndex) const
		{
			const FVA_GraphAssetEditorApp* App = GetApp();
			if (NodeName == TEXT("Start"))
			{
				const UEdGraphNode* Start = FindGraphNode(NodeName);
				const TArray<UEdGraphPin*> Outputs = Start ? GetOutputs(*Start) : TArray<UEdGraphPin*>();
				return Outputs.IsEmpty() ? nullptr : Outputs[0];
			}
			return App ? FindChipPin(*App, *NodeName, RuleIndex) : nullptr;
		}

		// The chip's rect as the last paint recorded it. Paint coordinates lack the window's position on the desktop, so the chip shows that far
		// lower on screen (see FindChipScreenRect).
		TOptional<FSlateRect> FindChipPaintRect(const FString& NodeName, int32 RuleIndex) const
		{
			const FVA_GraphAssetEditorApp* App = GetApp();
			const UEdGraphPin* Pin = FindRulePin(NodeName, RuleIndex);
			const FVA_ComboChipCache::FHit* Hit =
				App && Pin ? App->GetChipCache()->Hits.FindByPredicate([Pin](const FVA_ComboChipCache::FHit& Candidate) { return Candidate.Pin == Pin; })
						   : nullptr;
			return Hit ? TOptional<FSlateRect>(Hit->Rect) : TOptional<FSlateRect>();
		}

		// Where the chip shows on the desktop
		TOptional<FSlateRect> FindChipScreenRect(const FString& NodeName, int32 RuleIndex) const
		{
			const TOptional<FSlateRect> Rect = FindChipPaintRect(NodeName, RuleIndex);
			return Rect ? TOptional<FSlateRect>(Rect->OffsetBy(GetWindowPosition())) : TOptional<FSlateRect>();
		}

		FString ChipKeyText(const TCHAR* NodeName, int32 RuleIndex) const
		{
			const FVA_GraphAssetEditorApp* App = GetApp();
			const UEdGraphPin* Pin = FindRulePin(NodeName, RuleIndex);
			const FVA_ComboChipCache::FChip* Chip = App && Pin ? App->GetChipCache()->Chips.Find(Pin) : nullptr;
			return Chip ? Chip->Model.Key.Text : FString();
		}

		bool HasIssues(const TCHAR* NodeName) const
		{
			const UVA_EdGraphNodeBase* Node = FindGraphNode(NodeName);
			return Node && Node->GetPresentation().Summary.Count > 0;
		}

		// The widget's rect with Margin of its own layout units around it, in absolute coordinates
		static TOptional<FSlateRect> FindWidgetRect(const TSharedPtr<SWidget>& Widget, float Margin)
		{
			const TOptional<FGeometry> Geometry = Widget ? FindWidgetGeometry(Widget.ToSharedRef()) : TOptional<FGeometry>();
			return Geometry ? TOptional<FSlateRect>(Geometry->GetLayoutBoundingRect(FMargin(Margin))) : TOptional<FSlateRect>();
		}

		// The rect of the named nodes' widgets with Margin graph units around them, in absolute coordinates
		FSlateRect NodesRect(const TArray<FString>& Names, float Margin) const
		{
			FSlateRect Rect;
			bool bAny = false;
			for (const FString& Name : Names)
			{
				if (const TOptional<FSlateRect> NodeRect = FindWidgetRect(FindNodeWidget(Name), Margin))
				{
					Rect = bAny ? Rect.Expand(*NodeRect) : *NodeRect;
					bAny = true;
				}
			}
			return Rect;
		}

		// The graph editor's scale from graph units at zoom 1:1 to pixels
		float GetPixelScale() const
		{
			const TSharedPtr<SGraphEditor> Ui = GraphUi();
			return Ui ? Ui->GetTickSpaceGeometry().Scale : CaptureScale;
		}

		// Centres the view on the named nodes at zoom Zoom. The panel draws the new view in the next frames.
		void Focus(const TArray<FString>& Names, float Zoom = 1.f)
		{
			const TSharedPtr<SGraphEditor> Ui = GraphUi();
			ASSERT_THAT(IsTrue(Ui.IsValid(), TEXT("the graph editor is open")));

			FSlateRect Bounds;
			bool bAny = false;
			for (const FString& Name : Names)
			{
				const UEdGraphNode* Node = FindGraphNode(Name);
				const TSharedPtr<SGraphNode> Widget = FindNodeWidget(Name);
				if (Node && Widget)
				{
					const FVector2f Position(static_cast<float>(Node->NodePosX), static_cast<float>(Node->NodePosY));
					const FVector2f Size = Widget->GetDesiredSize();
					const FSlateRect NodeRect(Position, Position + Size);
					Bounds = bAny ? Bounds.Expand(NodeRect) : NodeRect;
					bAny = true;
				}
			}
			ASSERT_THAT(IsTrue(bAny, *FString::Printf(TEXT("%s is in the graph"), *FString::Join(Names, TEXT(", ")))));

			const FVector2f ViewSize = Ui->GetTickSpaceGeometry().GetLocalSize();
			Ui->SetViewLocation(Bounds.GetCenter2f() - ViewSize * 0.5f / Zoom, Zoom);
		}

		TArray<FString> AllNodeNames() const
		{
			TArray<FString> Names;
			const UEdGraph* Graph = WorkingGraph();
			for (int32 NodeIndex = 0; Graph && NodeIndex < Graph->Nodes.Num(); ++NodeIndex)
			{
				const UVA_EdGraphNodeBase* Node = Cast<UVA_EdGraphNodeBase>(Graph->Nodes[NodeIndex]);
				if (Cast<UVA_EdGraphStartNode>(Node))
				{
					Names.Add(TEXT("Start"));
				}
				else if (Node && Node->GetNodeInfo() && !Node->GetNodeInfo()->NodeName.IsNone())
				{
					Names.Add(Node->GetNodeInfo()->NodeName.ToString());
				}
			}
			return Names;
		}

		void SaveShot(const TSharedRef<SWidget>& Widget, const TCHAR* Name, const FSlateRect* Area = nullptr)
		{
			TArray<FColor> Pixels;
			FIntPoint Size;
			ASSERT_THAT(IsTrue(
				TakeWidgetScreenshot(Widget, Pixels, Size, Area) && SavePng(CatalogFile(Name), Pixels, Size), *FString::Printf(TEXT("%s renders"), Name)));
		}

		void SaveGraphArea(const FSlateRect& Area, const TCHAR* Name)
		{
			const TSharedPtr<SGraphEditor> Ui = GraphUi();
			ASSERT_THAT(IsTrue(Ui.IsValid(), TEXT("the graph editor is open")));
			SaveShot(Ui.ToSharedRef(), Name, &Area);
		}

		void SaveGraph(const TCHAR* Name)
		{
			const TSharedPtr<SGraphEditor> Ui = GraphUi();
			ASSERT_THAT(IsTrue(Ui.IsValid(), TEXT("the graph editor is open")));
			SaveShot(Ui.ToSharedRef(), Name);
		}

		// Queues: centre on the nodes, let the panel draw
		void QueueFocus(const TArray<FString>& Names, float Zoom = 1.f)
		{
			TestCommandBuilder.Then([this, Names, Zoom]() { Focus(Names, Zoom); }).WaitDelay(TEXT("the panel draws the view"), FTimespan::FromSeconds(0.4));
		}

		// Queues a capture of the named nodes with Margin graph units around them
		void ShotNodes(const TArray<FString>& Names, const TCHAR* Name, float Margin = NodeMargin)
		{
			QueueFocus(Names);
			TestCommandBuilder.Then([this, Names, Name, Margin]() { SaveGraphArea(NodesRect(Names, Margin), Name); });
		}

		// Queues a capture of a rule's chip, with the wire's two nodes in view
		void ShotChip(const FString& NodeName, int32 RuleIndex, const FString& TargetName, const TCHAR* Name, float Margin = 28.f)
		{
			QueueFocus({NodeName, TargetName});
			TestCommandBuilder.Then(
				[this, NodeName, RuleIndex, Name, Margin]()
				{
					const TOptional<FSlateRect> Rect = FindChipScreenRect(NodeName, RuleIndex);
					ASSERT_THAT(IsTrue(Rect.IsSet(), *FString::Printf(TEXT("%s's chip %d is painted"), *NodeName, RuleIndex)));
					SaveGraphArea(Rect->ExtendBy(FMargin(Margin * GetPixelScale())), Name);
				});
		}

		// Queues a capture of a node's pins: the input pin, or the listed outputs, with the output numbers
		void ShotPins(const FString& NodeName, const TArray<int32>& OutputIndices, const TCHAR* Name, float Margin = 24.f)
		{
			QueueFocus({NodeName});
			TestCommandBuilder.Then(
				[this, NodeName, OutputIndices, Name, Margin]()
				{
					FSlateRect Rect;
					for (int32 Index = 0; Index < OutputIndices.Num(); ++Index)
					{
						const TOptional<FSlateRect> PinRect = FindWidgetRect(FindPinWidget(NodeName, OutputIndices[Index]), Margin);
						ASSERT_THAT(IsTrue(PinRect.IsSet(), *FString::Printf(TEXT("%s has pin %d"), *NodeName, OutputIndices[Index])));
						Rect = Index == 0 ? *PinRect : Rect.Expand(*PinRect);
					}
					SaveGraphArea(Rect, Name);
				});
		}

		// Queues the eight frames of a node's issue pulse over one period, side by side
		void ShotPulseStrip(const FString& NodeName, const TCHAR* Name)
		{
			QueueFocus({NodeName});
			TestCommandBuilder.Then(
				[this, NodeName, Name]()
				{
					const TSharedPtr<SGraphEditor> Ui = GraphUi();
					ASSERT_THAT(IsTrue(Ui.IsValid()));
					const FSlateRect Area = NodesRect({NodeName}, NodeMargin);
					TArray<TArray<FColor>> Frames;
					FIntPoint FrameSize;
					for (int32 FrameIndex = 0; FrameIndex < PulseFrames; ++FrameIndex)
					{
						VA_ComboGraphPresentation::PulseTimeOverride = PulsePeriod * FrameIndex / PulseFrames;
						ASSERT_THAT(
							IsTrue(TakeWidgetScreenshot(Ui.ToSharedRef(), Frames.AddDefaulted_GetRef(), FrameSize, &Area), TEXT("a pulse frame renders")));
					}
					VA_ComboGraphPresentation::PulseTimeOverride = PulsePeak;
					ASSERT_THAT(IsTrue(SaveStrip(Frames, FrameSize, CatalogFile(Name)), *FString::Printf(TEXT("%s saves"), Name)));
				});
		}

		// A corner of the graph editor, Width by Height graph units
		void SaveGraphCorner(bool bTop, float Width, float Height, const TCHAR* Name)
		{
			const TSharedPtr<SGraphEditor> Ui = GraphUi();
			ASSERT_THAT(IsTrue(Ui.IsValid()));
			const FSlateRect Editor = Ui->GetTickSpaceGeometry().GetLayoutBoundingRect();
			const float Scale = GetPixelScale();
			const FSlateRect Area(Editor.Right - Width * Scale, bTop ? Editor.Top : Editor.Bottom - Height * Scale, Editor.Right,
				bTop ? Editor.Top + Height * Scale : Editor.Bottom);
			SaveGraphArea(Area, Name);
		}

		TSharedPtr<SWidget> FindKeyDisplayToggle() const
		{
			const TSharedPtr<SGraphEditor> Ui = GraphUi();
			const TSharedPtr<SWindow> Window = Ui ? FSlateApplication::Get().FindWidgetWindow(Ui.ToSharedRef()) : nullptr;
			return Window ? FindDriverWidget(Window.ToSharedRef(), TEXT("VA_ComboKeyDisplay")) : nullptr;
		}

		// The graph panel's wire tooltip while it is on screen
		TSharedPtr<SWidget> FindPanelToolTip() const
		{
			const TSharedPtr<SGraphEditor> Ui = GraphUi();
			const TSharedPtr<IToolTip> ToolTip = Ui && Ui->GetGraphPanel() ? Ui->GetGraphPanel()->GetToolTip() : nullptr;
			const TSharedPtr<SWidget> Widget = ToolTip && !ToolTip->IsEmpty() ? ToolTip->AsWidget().ToSharedPtr() : nullptr;
			return Widget && FindWidgetGeometry(Widget.ToSharedRef()) ? Widget : nullptr;
		}

		// The nearest widget of type Type at or above Widget
		static TSharedPtr<SWidget> FindAncestor(TSharedPtr<SWidget> Widget, const TCHAR* Type)
		{
			for (; Widget; Widget = Widget->GetParentWidget())
			{
				if (Widget->GetType() == FName(Type))
				{
					return Widget;
				}
			}
			return nullptr;
		}

		// The asset editor's toolbar: the multibox around the key display toggle
		TSharedPtr<SWidget> FindToolbar() const
		{
			return FindAncestor(FindKeyDisplayToggle(), TEXT("SMultiBoxWidget"));
		}

		// The text block that shows Text, in Root or below it
		static TSharedPtr<SWidget> FindTextWidget(const TSharedRef<SWidget>& Root, const FString& Text)
		{
			if (Root->GetType() == FName(TEXT("STextBlock")) && StaticCastSharedRef<STextBlock>(Root)->GetText().ToString() == Text)
			{
				return Root;
			}

			FChildren* Children = Root->GetChildren();
			for (int32 ChildIndex = 0; Children && ChildIndex < Children->Num(); ++ChildIndex)
			{
				if (TSharedPtr<SWidget> Found = FindTextWidget(Children->GetChildAt(ChildIndex), Text))
				{
					return Found;
				}
			}
			return nullptr;
		}

		// The text block that shows Text in any visible window, menu windows included
		static TSharedPtr<SWidget> FindTextOnScreen(const FString& Text)
		{
			TArray<TSharedRef<SWindow>> Windows;
			FSlateApplication::Get().GetAllVisibleWindowsOrdered(Windows);
			for (const TSharedRef<SWindow>& Window : Windows)
			{
				if (TSharedPtr<SWidget> Found = FindTextWidget(Window, Text))
				{
					return Found;
				}
			}
			return nullptr;
		}

		FVA_ComboPreviewScene* GetPreviewScene() const
		{
			const FVA_GraphAssetEditorApp* App = GetApp();
			return App ? App->GetPreviewScene().Get() : nullptr;
		}

		// The node the playground's combo runs, None between combos
		FName GetPlaygroundNode() const
		{
			const FVA_ComboPreviewScene* Scene = GetPreviewScene();
			const UVA_GraphAsset* PlayAsset = Scene ? Scene->GetPlaygroundAsset() : nullptr;
			const UVA_ComboComponent* Combo = Scene ? Scene->GetPlaygroundCombo() : nullptr;
			const UVA_GraphNodeInfoBase* Info =
				PlayAsset && Combo ? PlayAsset->GetNodeInfo(PlayAsset->FindNodeIndexByGuid(Combo->GetActiveNodeGuid())) : nullptr;
			return Info ? Info->NodeName : NAME_None;
		}

		void SaveToolbar(const TCHAR* Name)
		{
			const TSharedPtr<SWidget> Toolbar = FindToolbar();
			ASSERT_THAT(IsTrue(Toolbar.IsValid(), TEXT("the toolbar is found")));
			SaveShot(Toolbar.ToSharedRef(), Name);
		}

		// The "Show keys:" label and the toggle
		void SaveKeyToggle(const TCHAR* Name)
		{
			const TSharedPtr<SWidget> Toggle = FindKeyDisplayToggle();
			const TSharedPtr<SWidget> Group = Toggle ? Toggle->GetParentWidget() : nullptr;
			const TOptional<FSlateRect> Area = FindWidgetRect(Group, 4.f);
			ASSERT_THAT(IsTrue(Area.IsSet(), TEXT("the key display toggle is on screen")));
			const TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(Group.ToSharedRef());
			SaveShot(Window.ToSharedRef(), Name, &Area.GetValue());
		}

		FVector2f GetWindowPosition() const
		{
			const TSharedPtr<SGraphEditor> Ui = GraphUi();
			const TSharedPtr<SWindow> Window = Ui ? FSlateApplication::Get().FindWidgetWindow(Ui.ToSharedRef()) : nullptr;
			return Window ? FVector2f(Window->GetPositionInScreen()) : FVector2f::ZeroVector;
		}

		void SaveEditorWindow(const TCHAR* Name)
		{
			const TSharedPtr<SGraphEditor> Ui = GraphUi();
			const TSharedPtr<SWindow> Window = Ui ? FSlateApplication::Get().FindWidgetWindow(Ui.ToSharedRef()) : nullptr;
			ASSERT_THAT(IsTrue(Window.IsValid(), TEXT("the editor window is found")));
			SaveShot(Window.ToSharedRef(), Name);
		}

		void SaveLastToast(const TCHAR* Name)
		{
			const TSharedPtr<SNotificationItem> Item = FVA_ComboGraphSaveChecks::GetLastToast().Item.Pin();
			ASSERT_THAT(IsTrue(Item.IsValid(), TEXT("the toast is up")));
			SaveShot(Item.ToSharedRef(), Name);
		}

		void SavePreviewViewport(const TCHAR* Name)
		{
			const FVA_GraphAssetEditorApp* App = GetApp();
			const TSharedPtr<SWidget> Viewport = App ? App->GetPreviewViewport() : nullptr;
			ASSERT_THAT(IsTrue(Viewport.IsValid(), TEXT("the Preview tab is open")));
			SaveShot(Viewport.ToSharedRef(), Name);
		}

		void Drive(const TCHAR* Description, TFunction<TAsyncResult<bool>()> Action)
		{
			TestCommandBuilder.DoAsync<bool>(Description, MoveTemp(Action),
				[this, Description](bool bDone) { ASSERT_THAT(IsTrue(bDone, FString::Printf(TEXT("the driver performs: %s"), Description))); });
		}

		TSharedRef<IElementLocator, ESPMode::ThreadSafe> WidgetLocator(TFunction<TSharedPtr<SWidget>()> Find, const TCHAR* DebugName) const
		{
			return By::WidgetLambda(
				[Find = MoveTemp(Find)](TArray<TSharedRef<SWidget>>& OutWidgets)
				{
					if (const TSharedPtr<SWidget> Widget = Find())
					{
						OutWidgets.Add(Widget.ToSharedRef());
					}
				},
				DebugName);
		}

		TSharedRef<IElementLocator, ESPMode::ThreadSafe> GraphEditorLocator() const
		{
			return WidgetLocator([this]() { return StaticCastSharedPtr<SWidget>(GraphUi()); }, TEXT("VA_ComboGraphEditor"));
		}

		TSharedRef<IElementLocator, ESPMode::ThreadSafe> NodeLocator(const FString& Name) const
		{
			return WidgetLocator([this, Name]() { return StaticCastSharedPtr<SWidget>(FindNodeWidget(Name)); }, TEXT("VA_ComboCatalogNode"));
		}

		TSharedRef<IElementLocator, ESPMode::ThreadSafe> PinLocator(const FString& NodeName, int32 OutputIndex) const
		{
			return WidgetLocator(
				[this, NodeName, OutputIndex]() { return StaticCastSharedPtr<SWidget>(FindPinWidget(NodeName, OutputIndex)); }, TEXT("VA_ComboCatalogPin"));
		}

		static TSharedRef<IElementLocator, ESPMode::ThreadSafe> KeyDisplayLocator(const TCHAR* Text)
		{
			return By::TextFilter::Equals(By::Path(TEXT("#VA_ComboKeyDisplay//<STextBlock>")), Text);
		}

		static TSharedRef<IElementLocator, ESPMode::ThreadSafe> TextLocator(const TCHAR* Text)
		{
			return By::TextFilter::Equals(By::Path(TEXT("<STextBlock>")), Text);
		}

		TSharedRef<IElementLocator, ESPMode::ThreadSafe> PreviewViewportLocator() const
		{
			return WidgetLocator(
				[this]()
				{
					const FVA_GraphAssetEditorApp* App = GetApp();
					return App ? App->GetPreviewViewport() : nullptr;
				},
				TEXT("VA_ComboPreviewViewport"));
		}

		void Hover(const TCHAR* Description, TSharedRef<IElementLocator, ESPMode::ThreadSafe> Locator)
		{
			Drive(Description,
				[this, Locator]()
				{
					const TSharedRef<IAsyncDriverSequence, ESPMode::ThreadSafe> Sequence = Driver->CreateSequence();
					Sequence->Actions().MoveToElement(Locator);
					return Sequence->Perform();
				});
		}

		void Click(const TCHAR* Description, TSharedRef<IElementLocator, ESPMode::ThreadSafe> Locator)
		{
			Drive(Description, [this, Locator]() { return Driver->FindElement(Locator)->Click(); });
		}

		// The driver acts where a widget was last painted, so the node is brought into view first
		void ClickNode(const TCHAR* Name)
		{
			QueueFocus({Name});
			Click(TEXT("click the node"), NodeLocator(Name));
			TestCommandBuilder.Until(
				TEXT("the node is selected"), [this, Name]() { return GraphUi() && GraphUi()->GetSelectedNodes().Contains(FindGraphNode(Name)); });
			MoveMouseAway();
		}

		void HoverNode(const TCHAR* Name)
		{
			QueueFocus({Name});
			Hover(TEXT("hover the node"), NodeLocator(Name));
		}

		// The mouse to the graph editor's top left, away from every node, so no hover state or tooltip stays
		void MoveMouseAway()
		{
			Drive(TEXT("move the mouse away"),
				[this]()
				{
					const TSharedPtr<SGraphEditor> Ui = GraphUi();
					const FVector2f Size = Ui ? FVector2f(Ui->GetTickSpaceGeometry().GetAbsoluteSize()) : FVector2f(200.f);
					const TSharedRef<IAsyncDriverSequence, ESPMode::ThreadSafe> Sequence = Driver->CreateSequence();
					Sequence->Actions().MoveToElement(GraphEditorLocator(), FMath::RoundToInt(-0.5f * Size.X + 40.f), FMath::RoundToInt(-0.5f * Size.Y + 80.f));
					return Sequence->Perform();
				});
			TestCommandBuilder.WaitDelay(TEXT("the tooltip closes"), FTimespan::FromSeconds(0.5));
		}

		// Moves the mouse onto the chip where it shows, or clicks it there
		void DriveChip(const TCHAR* Description, const FString& NodeName, int32 RuleIndex, bool bClick)
		{
			Drive(Description,
				[this, NodeName, RuleIndex, bClick]()
				{
					const TSharedPtr<SGraphEditor> Ui = GraphUi();
					const TOptional<FSlateRect> Rect = FindChipScreenRect(NodeName, RuleIndex);
					const FVector2f EditorCenter =
						Ui ? FVector2f(Ui->GetTickSpaceGeometry().GetAbsolutePositionAtCoordinates(FVector2f(0.5f, 0.5f))) : FVector2f::ZeroVector;
					const FVector2f Offset = Rect.IsSet() ? Rect->GetCenter2f() - EditorCenter : FVector2f::ZeroVector;
					const TSharedRef<IAsyncDriverSequence, ESPMode::ThreadSafe> Sequence = Driver->CreateSequence();
					Sequence->Actions().MoveToElement(GraphEditorLocator(), FMath::RoundToInt(Offset.X), FMath::RoundToInt(Offset.Y));
					if (bClick)
					{
						Sequence->Actions().Click(EMouseButtons::Left);
					}
					return Sequence->Perform();
				});
		}

		// Start -> A -> End. A plays AM_VA_Test_A, with a window and a hit event, and its rule is a plain press.
		TEST_METHOD(NodeStates)
		{
			OpenAsset(
				[](UEdGraph& Graph)
				{
					UVA_EdGraphNode* A =
						AddPlacedComboNode(Graph, TEXT("A"), LoadMontage(TEXT("AM_VA_Test_A")), {MakeRule(LoadInputAction(TEXT("IA_VA_TestAttack")))}, 260, 0);
					UVA_EdGraphEndNode* End = AddNamedNode<UVA_EdGraphEndNode>(Graph, TEXT("End"), 720, 50);
					Place(*FindStartNode(Graph), 0, 40);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *A);
					ConnectAll(*A, *End);
				});

			ShotNodes({TEXT("A")}, TEXT("node_default"));
			ShotNodes({TEXT("Start")}, TEXT("start_linked"));
			ShotNodes({TEXT("End")}, TEXT("end"));
			ShotChip(TEXT("Start"), 0, TEXT("A"), TEXT("chip_start"));
			ShotChip(TEXT("A"), 0, TEXT("End"), TEXT("chip_action"));
			ShotPins(TEXT("A"), {INDEX_NONE}, TEXT("pin_linked_input"));
			ShotPins(TEXT("A"), {0}, TEXT("pin_linked"));
			ShotPins(TEXT("End"), {INDEX_NONE}, TEXT("wire_arrowhead"), 40.f);
			ShotNodes({TEXT("Start"), TEXT("A"), TEXT("End")}, TEXT("graph_small"));

			HoverNode(TEXT("A"));
			TestCommandBuilder.WaitDelay(TEXT("the hover draws"), FTimespan::FromSeconds(0.3))
				.Then([this]() { SaveGraphArea(NodesRect({TEXT("A")}, NodeMargin), TEXT("node_hovered")); });

			Hover(TEXT("hover A's output pin"), PinLocator(TEXT("A"), 0));
			TestCommandBuilder.WaitDelay(TEXT("the pin hover draws"), FTimespan::FromSeconds(0.3))
				.Then([this]() { SaveGraphArea(NodesRect({TEXT("A"), TEXT("End")}, NodeMargin), TEXT("pin_hovered")); });
			MoveMouseAway();

			ClickNode(TEXT("A"));
			ShotNodes({TEXT("A")}, TEXT("node_selected"));

			ClickNode(TEXT("Start"));
			ShotNodes({TEXT("Start")}, TEXT("start_selected"));

			// Transient, so no breakpoint is saved
			TestCommandBuilder.Then(
				[this]()
				{
					GraphUi()->ClearSelectionSet();
					FindGraphNode(TEXT("A"))->bHasBreakpoint = true;
				});
			ShotNodes({TEXT("A")}, TEXT("node_breakpoint"));
		}

		// E has an error, a window rule on a montage without a window, and a warning, an unconnected rule. W has a warning: no montage.
		TEST_METHOD(IssuePulse)
		{
			OpenAsset(
				[](UEdGraph& Graph)
				{
					UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
					UAnimMontage* NoWindow = CopyMontage(TEXT("AM_VA_Test_C"), TEXT("AM_VA_NoWindow"), [](const FAnimNotifyEvent&) { return false; });
					UVA_EdGraphNode* E = AddPlacedComboNode(Graph, TEXT("E"), NoWindow, {MakeRule(Attack, true), FVA_NodeTransitionRule()}, 260, 0);
					UVA_EdGraphNode* W = AddPlacedComboNode(Graph, TEXT("W"), nullptr, {FVA_NodeTransitionRule()}, 720, 0);
					UVA_EdGraphEndNode* End = AddNamedNode<UVA_EdGraphEndNode>(Graph, TEXT("End"), 1140, 40);
					Place(*FindStartNode(Graph), 0, 40);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *E);
					Connect(GetOutputs(*E)[0], *W);
					ConnectAll(*W, *End);
				});

			TestCommandBuilder.Until(TEXT("the live check marks E and W"), [this]() { return HasIssues(TEXT("E")) && HasIssues(TEXT("W")); });
			ShotPulseStrip(TEXT("E"), TEXT("node_pulse_error_strip"));
			ShotPulseStrip(TEXT("W"), TEXT("node_pulse_warning_strip"));
			ShotNodes({TEXT("W")}, TEXT("node_no_montage"));
			ShotChip(TEXT("E"), 0, TEXT("W"), TEXT("chip_issue_error"));
			ShotPins(TEXT("E"), {1}, TEXT("pin_unlinked"));

			ClickNode(TEXT("W"));
			ShotNodes({TEXT("W")}, TEXT("node_selected_issue"));
		}

		// Speed tags, flag chips, the timeline marks and long names, in a chain from Start
		TEST_METHOD(NodeVariants)
		{
			OpenAsset(
				[](UEdGraph& Graph)
				{
					const auto Keep = [](const FAnimNotifyEvent&)
					{
						return true;
					};
					UVA_EdGraphNode* Slow = AddPlacedComboNode(Graph, TEXT("Slow"), LoadMontage(TEXT("AM_VA_Test_A")), {FVA_NodeTransitionRule()}, 260, 0);
					UVA_EdGraphNode* Fast = AddPlacedComboNode(Graph, TEXT("Fast"), LoadMontage(TEXT("AM_VA_Test_B")), {FVA_NodeTransitionRule()}, 720, 0);
					UVA_EdGraphNode* Flags = AddPlacedComboNode(Graph, TEXT("Flags"), LoadMontage(TEXT("AM_VA_Test_C")), {FVA_NodeTransitionRule()}, 1180, 0);
					UVA_EdGraphNode* WindowOnly = AddPlacedComboNode(
						Graph, TEXT("Window only"), CopyMontage(TEXT("AM_VA_Test_A"), TEXT("AM_VA_WindowOnly"), IsWindow), {FVA_NodeTransitionRule()}, 1640, 0);
					UVA_EdGraphNode* EventsOnly = AddPlacedComboNode(
						Graph, TEXT("Events only"), CopyMontage(TEXT("AM_VA_Test_A"), TEXT("AM_VA_EventsOnly"), IsEvent), {FVA_NodeTransitionRule()}, 2100, 0);
					UVA_EdGraphNode* BlendOutOnly = AddPlacedComboNode(Graph, TEXT("Blend-out only"),
						CopyMontage(TEXT("AM_VA_Test_A"), TEXT("AM_VA_NoNotifies"), [](const FAnimNotifyEvent&) { return false; }), {FVA_NodeTransitionRule()},
						2560, 0);
					UVA_EdGraphNode* Long = AddPlacedComboNode(Graph, TEXT("Heavy Overhead Slam Into Ground Finisher"),
						CopyMontage(TEXT("AM_VA_Test_B"), TEXT("AM_Heavy_Overhead_Slam_Into_Ground_Finisher_02"), Keep), {FVA_NodeTransitionRule()}, 3020, 0);
					UVA_EdGraphEndNode* End = AddNamedNode<UVA_EdGraphEndNode>(Graph, TEXT("End"), 3480, 40);

					Slow->GetComboNodeInfo()->Speed = 0.5f;
					Fast->GetComboNodeInfo()->Speed = 1.75f;
					UVA_GraphNodeInfo* FlagsInfo = Flags->GetComboNodeInfo();
					FlagsInfo->MovementModeFilter = {MOVE_Walking, MOVE_Falling};
					FlagsInfo->bRequiresTarget = true;
					FlagsInfo->TargetSelectionWeights.WarpMaxDistance = 300.f;

					Place(*FindStartNode(Graph), 0, 40);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *Slow);
					const TArray<UEdGraphNode*> Chain = {Slow, Fast, Flags, WindowOnly, EventsOnly, BlendOutOnly, Long, End};
					for (int32 Index = 0; Index + 1 < Chain.Num(); ++Index)
					{
						ConnectAll(*Chain[Index], *Chain[Index + 1]);
					}
				});

			ShotNodes({TEXT("Slow")}, TEXT("node_speed_slow"));
			ShotNodes({TEXT("Fast")}, TEXT("node_speed_fast"));
			ShotNodes({TEXT("Flags")}, TEXT("node_flags"));
			ShotNodes({TEXT("Window only")}, TEXT("node_timeline_window"));
			ShotNodes({TEXT("Events only")}, TEXT("node_timeline_events"));
			ShotNodes({TEXT("Blend-out only")}, TEXT("node_timeline_blendout"));
			ShotNodes({TEXT("Heavy Overhead Slam Into Ground Finisher")}, TEXT("node_long_names"));
		}

		// Nodes with 1, 3, 8 and 0 rules, every rule linked and none shadowing another
		TEST_METHOD(OutputCounts)
		{
			OpenAsset(
				[](UEdGraph& Graph)
				{
					UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
					UInputAction* Alt = LoadInputAction(TEXT("IA_VA_TestAlt"));
					UVA_EdGraphNode* One = AddPlacedComboNode(Graph, TEXT("One"), LoadMontage(TEXT("AM_VA_Test_A")), {FVA_NodeTransitionRule()}, 260, 0);
					UVA_EdGraphNode* Three = AddPlacedComboNode(Graph, TEXT("Three"), LoadMontage(TEXT("AM_VA_Test_B")),
						{MakeRule(Attack, true), InterruptRule(Alt), FVA_NodeTransitionRule()}, 720, 0);
					UVA_EdGraphNode* Eight = AddPlacedComboNode(Graph, TEXT("Eight"), LoadMontage(TEXT("AM_VA_Test_C")),
						{WithTag(MakeRule(Attack, true), true), WithTag(MakeRule(Attack, true), false), WithTag(InterruptRule(Alt), true), InterruptRule(Alt),
							WithTag(EventRule(), true), EventRule(), MakeRule(Attack), FVA_NodeTransitionRule()},
						1180, 0);
					UVA_EdGraphNode* None = AddPlacedComboNode(Graph, TEXT("Zero"), LoadMontage(TEXT("AM_VA_Test_A")), {}, 1640, 0);
					Place(*FindStartNode(Graph), 0, 40);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *One);
					ConnectAll(*One, *Three);
					ConnectAll(*Three, *Eight);
					ConnectAll(*Eight, *None);
				});

			TestCommandBuilder.Then([this]() { ASSERT_THAT(IsFalse(HasIssues(TEXT("Eight")) || HasIssues(TEXT("Three")), TEXT("the rules have no issues"))); });
			ShotNodes({TEXT("Zero")}, TEXT("node_outputs_0"));
			ShotNodes({TEXT("One")}, TEXT("node_outputs_1"));
			ShotNodes({TEXT("Three")}, TEXT("node_outputs_3"));
			ShotNodes({TEXT("Eight")}, TEXT("node_outputs_8"));
			ShotNodes({TEXT("Eight"), TEXT("Zero")}, TEXT("node_outputs_8_wires"));
			ShotPins(TEXT("Three"), {0, 1, 2}, TEXT("pin_numbers"), 30.f);
		}

		// Transition nodes with and without a target, and the End node
		TEST_METHOD(Terminals)
		{
			OpenAsset(
				[](UEdGraph& Graph)
				{
					UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
					UInputAction* Alt = LoadInputAction(TEXT("IA_VA_TestAlt"));
					UVA_EdGraphNode* A = AddPlacedComboNode(
						Graph, TEXT("A"), LoadMontage(TEXT("AM_VA_Test_A")), {MakeRule(Attack), InterruptRule(Alt), FVA_NodeTransitionRule()}, 260, 100);
					UVA_EdGraphTransitionNode* Hop = AddNamedNode<UVA_EdGraphTransitionNode>(Graph, TEXT("Hop"), 760, 0);
					UVA_EdGraphTransitionNode* Lost = AddNamedNode<UVA_EdGraphTransitionNode>(Graph, TEXT("Lost"), 760, 200);
					UVA_EdGraphEndNode* End = AddNamedNode<UVA_EdGraphEndNode>(Graph, TEXT("End"), 760, 380);
					CastChecked<UVA_GraphTransitionNodeInfo>(Hop->GetNodeInfo())->TargetNodeGuid = A->GetNodeInfo()->NodeGuid;
					Place(*FindStartNode(Graph), 0, 140);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *A);
					const TArray<UEdGraphPin*> Outputs = GetOutputs(*A);
					Connect(Outputs[0], *Hop);
					Connect(Outputs[1], *Lost);
					Connect(Outputs[2], *End);
				});

			TestCommandBuilder.Until(TEXT("the live check marks Lost"), [this]() { return HasIssues(TEXT("Lost")); });
			ShotNodes({TEXT("Hop")}, TEXT("transition_target"));
			ShotNodes({TEXT("Lost")}, TEXT("transition_no_target"));

			ClickNode(TEXT("Hop"));
			ShotNodes({TEXT("Hop")}, TEXT("transition_selected"));
		}

		// Transition nodes that link to another graph: Finisher enters CG_VA_LinkTarget at its first node, Spin at its node F2
		TEST_METHOD(Links)
		{
			UVA_GraphAsset* LinkTarget = LoadGraph(TEXT("CG_VA_LinkTarget"));
			ASSERT_THAT(IsNotNull(LinkTarget));
			const int32 F2 = FindNode(*LinkTarget, TEXT("F2"));
			ASSERT_THAT(IsTrue(F2 != INDEX_NONE, TEXT("CG_VA_LinkTarget has F2")));
			const FGuid F2Guid = LinkTarget->GetNodeGuid(F2);

			OpenAsset(
				[LinkTarget, F2Guid](UEdGraph& Graph)
				{
					UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
					UInputAction* Alt = LoadInputAction(TEXT("IA_VA_TestAlt"));
					UVA_EdGraphNode* A =
						AddPlacedComboNode(Graph, TEXT("A"), LoadMontage(TEXT("AM_VA_Test_A")), {MakeRule(Attack, true), InterruptRule(Alt)}, 260, 100);
					UVA_EdGraphTransitionNode* First = AddNamedNode<UVA_EdGraphTransitionNode>(Graph, TEXT("Finisher"), 760, 0);
					UVA_EdGraphTransitionNode* Named = AddNamedNode<UVA_EdGraphTransitionNode>(Graph, TEXT("Spin"), 760, 200);
					CastChecked<UVA_GraphTransitionNodeInfo>(First->GetNodeInfo())->TargetGraph = LinkTarget;
					UVA_GraphTransitionNodeInfo* NamedInfo = CastChecked<UVA_GraphTransitionNodeInfo>(Named->GetNodeInfo());
					NamedInfo->TargetGraph = LinkTarget;
					NamedInfo->TargetNodeGuid = F2Guid;
					Place(*FindStartNode(Graph), 0, 140);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *A);
					const TArray<UEdGraphPin*> Outputs = GetOutputs(*A);
					Connect(Outputs[0], *First);
					Connect(Outputs[1], *Named);
				});

			ShotNodes({TEXT("Finisher")}, TEXT("transition_link"));
			ShotNodes({TEXT("Spin")}, TEXT("transition_link_node"));

			HoverNode(TEXT("A"));
			TestCommandBuilder
				.Until(TEXT("A's tooltip opens"),
					[]()
					{
						const TSharedPtr<SVA_ComboNodeTooltip> Tooltip = SVA_ComboNodeTooltip::GetLastOpened().Pin();
						return Tooltip && Tooltip->GetNode() && Tooltip->GetNode()->GetComboNodeInfo()->NodeName == FName(TEXT("A"));
					})
				.WaitDelay(TEXT("the tooltip draws"), FTimespan::FromSeconds(0.5))
				.Then(
					[this]()
					{
						const TSharedPtr<SVA_ComboNodeTooltip> Tooltip = SVA_ComboNodeTooltip::GetLastOpened().Pin();
						ASSERT_THAT(IsTrue(Tooltip.IsValid()));
						SaveShot(Tooltip.ToSharedRef(), TEXT("tooltip_links"));
					});
			MoveMouseAway();
		}

		// Start without a link, with a node that nothing reaches
		TEST_METHOD(StartWithoutLink)
		{
			OpenAsset(
				[](UEdGraph& Graph)
				{
					AddPlacedComboNode(Graph, TEXT("A"), LoadMontage(TEXT("AM_VA_Test_A")), {FVA_NodeTransitionRule()}, 300, 0);
					Place(*FindStartNode(Graph), 0, 40);
				});

			TestCommandBuilder.Until(TEXT("the live check marks Start"), [this]() { return HasIssues(TEXT("Start")); });
			ShotNodes({TEXT("Start")}, TEXT("start_unlinked"));
		}

		// Only Start: the instruction text
		TEST_METHOD(EmptyGraph)
		{
			OpenAsset([](UEdGraph&) {});
			TestCommandBuilder.Then([this]() { SaveGraph(TEXT("graph_empty")); });
		}

		// Hub's rules: a window press, an interrupting press, an event and auto. Captured in the three key modes, hovered and clicked.
		TEST_METHOD(Chips)
		{
			OpenAsset(
				[](UEdGraph& Graph)
				{
					UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
					UInputAction* Alt = LoadInputAction(TEXT("IA_VA_TestAlt"));
					UVA_EdGraphNode* Hub = AddPlacedComboNode(Graph, TEXT("Hub"), LoadMontage(TEXT("AM_VA_Test_A")),
						{MakeRule(Attack, true), InterruptRule(Alt), EventRule(), FVA_NodeTransitionRule()}, 260, 260);
					const TCHAR* Montages[] = {TEXT("AM_VA_Test_A"), TEXT("AM_VA_Test_B"), TEXT("AM_VA_Test_C"), TEXT("AM_VA_Test_B")};
					const TCHAR* Names[] = {TEXT("T1"), TEXT("T2"), TEXT("T3"), TEXT("T4")};
					UVA_EdGraphEndNode* End = AddNamedNode<UVA_EdGraphEndNode>(Graph, TEXT("End"), 1240, 300);
					const TArray<UEdGraphPin*> Outputs = GetOutputs(*Hub);
					for (int32 Index = 0; Index < 4; ++Index)
					{
						UVA_EdGraphNode* Target =
							AddPlacedComboNode(Graph, Names[Index], LoadMontage(Montages[Index]), {FVA_NodeTransitionRule()}, 780, Index * 190 - 30);
						Connect(Outputs[Index], *Target);
						ConnectAll(*Target, *End);
					}
					Place(*FindStartNode(Graph), 0, 300);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *Hub);
				});

			TestCommandBuilder.Until(TEXT("the chips show actions"), [this]() { return ChipKeyText(TEXT("Hub"), 0) == TEXT("VA_TestAttack"); });
			ShotChip(TEXT("Hub"), 0, TEXT("T1"), TEXT("chip_window"));
			ShotChip(TEXT("Hub"), 1, TEXT("T2"), TEXT("chip_interrupt"));
			ShotChip(TEXT("Hub"), 2, TEXT("T3"), TEXT("chip_event"));
			ShotChip(TEXT("Hub"), 3, TEXT("T4"), TEXT("chip_auto"));
			TestCommandBuilder.Then([this]() { SaveKeyToggle(TEXT("toolbar_keys_action")); });

			Click(TEXT("click Keyboard and mouse"), KeyDisplayLocator(TEXT("Keyboard and mouse")));
			TestCommandBuilder.Until(TEXT("the chips show keyboard keys"), [this]() { return ChipKeyText(TEXT("Hub"), 1) == TEXT("K"); });
			ShotChip(TEXT("Hub"), 0, TEXT("T1"), TEXT("chip_more_keys"));
			ShotChip(TEXT("Hub"), 1, TEXT("T2"), TEXT("chip_keyboard"));
			TestCommandBuilder.Then([this]() { SaveKeyToggle(TEXT("toolbar_keys_kbm")); });

			Click(TEXT("click Gamepad"), KeyDisplayLocator(TEXT("Gamepad")));
			TestCommandBuilder.Until(TEXT("the chips show gamepad keys"), [this]() { return ChipKeyText(TEXT("Hub"), 0) == TEXT("A"); });
			ShotChip(TEXT("Hub"), 0, TEXT("T1"), TEXT("chip_gamepad"));
			ShotChip(TEXT("Hub"), 1, TEXT("T2"), TEXT("chip_no_key"));
			TestCommandBuilder.Then([this]() { SaveKeyToggle(TEXT("toolbar_keys_gamepad")); });

			Click(TEXT("click Action"), KeyDisplayLocator(TEXT("Action")));
			TestCommandBuilder.Until(TEXT("the chips show actions again"), [this]() { return ChipKeyText(TEXT("Hub"), 0) == TEXT("VA_TestAttack"); });
			MoveMouseAway();
			QueueFocus({TEXT("Hub"), TEXT("T1")});

			DriveChip(TEXT("hover Hub's first chip"), TEXT("Hub"), 0, false);
			TestCommandBuilder.WaitDelay(TEXT("the hover draws"), FTimespan::FromSeconds(0.5))
				.Then(
					[this]()
					{
						const TOptional<FSlateRect> Rect = FindChipScreenRect(TEXT("Hub"), 0);
						ASSERT_THAT(IsTrue(Rect.IsSet()));
						SaveGraphArea(Rect->ExtendBy(FMargin(28.f * GetPixelScale())), TEXT("chip_hovered"));
					})
				.Until(TEXT("the chip tooltip opens"), [this]() { return FindPanelToolTip().IsValid(); })
				.WaitDelay(TEXT("the tooltip draws"), FTimespan::FromSeconds(0.5))
				.Then(
					[this]()
					{
						const TSharedPtr<SWidget> ToolTip = FindPanelToolTip();
						ASSERT_THAT(IsTrue(ToolTip.IsValid()));
						SaveShot(ToolTip.ToSharedRef(), TEXT("chip_tooltip"));
					});

			DriveChip(TEXT("click Hub's first chip"), TEXT("Hub"), 0, true);
			TestCommandBuilder.Until(TEXT("the click selects the rule"), [this]() { return GetApp() && GetApp()->GetSelectedRuleIndex() == 0; });
			MoveMouseAway();
			TestCommandBuilder.WaitDelay(TEXT("Details highlights the rule"), FTimespan::FromSeconds(0.5))
				.Then(
					[this]()
					{
						const TOptional<FSlateRect> Rect = FindChipScreenRect(TEXT("Hub"), 0);
						ASSERT_THAT(IsTrue(Rect.IsSet()));
						SaveGraphArea(Rect->ExtendBy(FMargin(28.f * GetPixelScale())), TEXT("chip_selected"));
						const TSharedPtr<IDetailsView> Details = GetApp()->GetSelectedNodeDetailView();
						ASSERT_THAT(IsTrue(Details.IsValid()));
						SaveShot(Details.ToSharedRef(), TEXT("details_rule"));
						SaveEditorWindow(TEXT("editor_window"));
					});
		}

		// Attack rules with input conditions: forward relative to the camera, back relative to the target, left while holding Alt, and any
		// direction while holding Alt. No rule's conditions hold wherever a later rule's do, so none is shadowed.
		TEST_METHOD(ConditionChips)
		{
			OpenAsset(
				[](UEdGraph& Graph)
				{
					UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
					UInputAction* Alt = LoadInputAction(TEXT("IA_VA_TestAlt"));
					FVA_NodeTransitionRule Forward = MakeRule(Attack, true);
					Forward.Direction = EVA_ComboInputDirection::Forward;
					FVA_NodeTransitionRule Back = MakeRule(Attack, true);
					Back.Direction = EVA_ComboInputDirection::Back;
					Back.DirectionSpace = EVA_ComboDirectionSpace::Target;
					FVA_NodeTransitionRule LeftHeld = MakeRule(Attack, true);
					LeftHeld.Direction = EVA_ComboInputDirection::Left;
					LeftHeld.ModifierAction = Alt;
					FVA_NodeTransitionRule Held = MakeRule(Attack, true);
					Held.ModifierAction = Alt;

					UVA_EdGraphNode* Hub = AddPlacedComboNode(Graph, TEXT("Hub"), LoadMontage(TEXT("AM_VA_Test_A")), {Forward, Back, LeftHeld, Held}, 260, 260);
					const TCHAR* Montages[] = {TEXT("AM_VA_Test_A"), TEXT("AM_VA_Test_B"), TEXT("AM_VA_Test_C"), TEXT("AM_VA_Test_B")};
					const TCHAR* Names[] = {TEXT("T1"), TEXT("T2"), TEXT("T3"), TEXT("T4")};
					UVA_EdGraphEndNode* End = AddNamedNode<UVA_EdGraphEndNode>(Graph, TEXT("End"), 1240, 300);
					const TArray<UEdGraphPin*> Outputs = GetOutputs(*Hub);
					for (int32 Index = 0; Index < 4; ++Index)
					{
						UVA_EdGraphNode* Target =
							AddPlacedComboNode(Graph, Names[Index], LoadMontage(Montages[Index]), {FVA_NodeTransitionRule()}, 780, Index * 190 - 30);
						Connect(Outputs[Index], *Target);
						ConnectAll(*Target, *End);
					}
					Place(*FindStartNode(Graph), 0, 300);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *Hub);
				});

			TestCommandBuilder.Until(TEXT("the chips show actions"), [this]() { return ChipKeyText(TEXT("Hub"), 0) == TEXT("VA_TestAttack"); });
			ShotChip(TEXT("Hub"), 0, TEXT("T1"), TEXT("chip_direction"));
			ShotChip(TEXT("Hub"), 1, TEXT("T2"), TEXT("chip_direction_target"));
			ShotChip(TEXT("Hub"), 2, TEXT("T3"), TEXT("chip_direction_modifier"));
			ShotChip(TEXT("Hub"), 3, TEXT("T4"), TEXT("chip_modifier"));

			MoveMouseAway();
			QueueFocus({TEXT("Hub"), TEXT("T3")});
			DriveChip(TEXT("hover Hub's third chip"), TEXT("Hub"), 2, false);
			TestCommandBuilder.Until(TEXT("the chip tooltip opens"), [this]() { return FindPanelToolTip().IsValid(); })
				.WaitDelay(TEXT("the tooltip draws"), FTimespan::FromSeconds(0.5))
				.Then(
					[this]()
					{
						const TSharedPtr<SWidget> ToolTip = FindPanelToolTip();
						ASSERT_THAT(IsTrue(ToolTip.IsValid()));
						SaveShot(ToolTip.ToSharedRef(), TEXT("chip_conditions_tooltip"));
					});
			MoveMouseAway();
		}

		// A's rule uses an action that the key display context does not map, a warning
		TEST_METHOD(ChipWarning)
		{
			OpenAsset(
				[this](UEdGraph& Graph)
				{
					UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
					UInputMappingContext* AttackOnly = NewObject<UInputMappingContext>(
						GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UInputMappingContext::StaticClass(), TEXT("IMC_VA_AttackOnly")));
					AttackOnly->MapKey(Attack, EKeys::LeftMouseButton);
					Asset->KeyDisplayMappingContext = AttackOnly;

					UVA_EdGraphNode* A = AddPlacedComboNode(
						Graph, TEXT("A"), LoadMontage(TEXT("AM_VA_Test_A")), {InterruptRule(LoadInputAction(TEXT("IA_VA_TestAlt")))}, 260, 0);
					UVA_EdGraphNode* B = AddPlacedComboNode(Graph, TEXT("B"), LoadMontage(TEXT("AM_VA_Test_B")), {FVA_NodeTransitionRule()}, 720, 0);
					Place(*FindStartNode(Graph), 0, 40);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *A);
					ConnectAll(*A, *B);
				});

			TestCommandBuilder.Until(TEXT("the live check marks A"), [this]() { return HasIssues(TEXT("A")); });
			ShotChip(TEXT("A"), 0, TEXT("B"), TEXT("chip_issue_warning"));
		}

		// B sits 40 units right of A, too close for the chip on the wire
		TEST_METHOD(ShortWire)
		{
			OpenAsset(
				[](UEdGraph& Graph)
				{
					UVA_EdGraphNode* A =
						AddPlacedComboNode(Graph, TEXT("A"), LoadMontage(TEXT("AM_VA_Test_A")), {MakeRule(LoadInputAction(TEXT("IA_VA_TestAttack")))}, 260, 0);
					UVA_EdGraphNode* B = AddPlacedComboNode(Graph, TEXT("B"), LoadMontage(TEXT("AM_VA_Test_B")), {FVA_NodeTransitionRule()}, 536, 0);
					UVA_EdGraphEndNode* End = AddNamedNode<UVA_EdGraphEndNode>(Graph, TEXT("End"), 940, 40);
					Place(*FindStartNode(Graph), 0, 40);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *A);
					ConnectAll(*A, *B);
					ConnectAll(*B, *End);
				});

			ShotNodes({TEXT("A"), TEXT("B")}, TEXT("chip_raised"), 50.f);
		}

		// Full has every optional field set, Minimal has defaults only, Problems has an error and a warning
		TEST_METHOD(Tooltips)
		{
			OpenAsset(
				[](UEdGraph& Graph)
				{
					UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
					UInputAction* Alt = LoadInputAction(TEXT("IA_VA_TestAlt"));
					UAnimMontage* NoWindow = CopyMontage(TEXT("AM_VA_Test_C"), TEXT("AM_VA_NoWindow"), [](const FAnimNotifyEvent&) { return false; });
					UVA_EdGraphNode* Full = AddPlacedComboNode(Graph, TEXT("Full"), LoadMontage(TEXT("AM_VA_Test_C")),
						{WithTag(MakeRule(Attack, true), true), InterruptRule(Alt), EventRule(), FVA_NodeTransitionRule()}, 260, 200);
					UVA_EdGraphNode* Minimal =
						AddPlacedComboNode(Graph, TEXT("Minimal"), LoadMontage(TEXT("AM_VA_Test_A")), {FVA_NodeTransitionRule()}, 760, 0);
					UVA_EdGraphNode* Problems =
						AddPlacedComboNode(Graph, TEXT("Problems"), NoWindow, {MakeRule(Attack, true), FVA_NodeTransitionRule()}, 760, 220);
					UVA_EdGraphTransitionNode* Hop = AddNamedNode<UVA_EdGraphTransitionNode>(Graph, TEXT("Hop"), 760, 440);
					UVA_EdGraphEndNode* End = AddNamedNode<UVA_EdGraphEndNode>(Graph, TEXT("End"), 1220, 240);
					CastChecked<UVA_GraphTransitionNodeInfo>(Hop->GetNodeInfo())->TargetNodeGuid = Full->GetNodeInfo()->NodeGuid;

					UVA_GraphNodeInfo* Info = Full->GetComboNodeInfo();
					Info->Speed = 1.25f;
					Info->MovementModeFilter = {MOVE_Walking, MOVE_Falling};
					Info->MovementMode = MOVE_Flying;
					Info->MovementModeOnEnd = MOVE_Walking;
					Info->bRequiresTarget = true;
					Info->TargetSelectionWeights.WarpMaxDistance = 300.f;
					Info->WarpTargetComputation.OffsetFromTarget = 80.f;
					Info->CollisionChannelsToIgnore = {ECC_Pawn};
					Info->TargetCollisionChannelsToIgnore = {ECC_Pawn};

					Place(*FindStartNode(Graph), 0, 240);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *Full);
					const TArray<UEdGraphPin*> Outputs = GetOutputs(*Full);
					Connect(Outputs[0], *Minimal);
					Connect(Outputs[1], *Problems);
					Connect(Outputs[2], *Hop);
					Connect(Outputs[3], *End);
					ConnectAll(*Minimal, *End);
					Connect(GetOutputs(*Problems)[0], *End);
				});

			TestCommandBuilder.Until(TEXT("the live check marks Problems"), [this]() { return HasIssues(TEXT("Problems")); })
				.Then([this]() { FindGraphNode(TEXT("Full"))->bHasBreakpoint = true; });

			for (const TCHAR* NodeName : {TEXT("Full"), TEXT("Minimal"), TEXT("Problems")})
			{
				HoverNode(NodeName);
				TestCommandBuilder
					.Until(TEXT("the node tooltip opens"),
						[NodeName]()
						{
							const TSharedPtr<SVA_ComboNodeTooltip> Tooltip = SVA_ComboNodeTooltip::GetLastOpened().Pin();
							return Tooltip && Tooltip->GetNode() && Tooltip->GetNode()->GetComboNodeInfo()->NodeName == FName(NodeName);
						})
					.WaitDelay(TEXT("the tooltip draws"), FTimespan::FromSeconds(0.5))
					.Then(
						[this, NodeName]()
						{
							const TSharedPtr<SVA_ComboNodeTooltip> Tooltip = SVA_ComboNodeTooltip::GetLastOpened().Pin();
							ASSERT_THAT(IsTrue(Tooltip.IsValid()));
							const FString Name = FString(TEXT("tooltip_")) + FString(NodeName).ToLower();
							SaveShot(Tooltip.ToSharedRef(), *Name);
						});
				MoveMouseAway();
			}
		}

		// A graph like the mockup VA_ComboNodeStyle_A1Wire. Heavy has an error, Charged Spin a warning.
		void FillSample(UEdGraph & Graph)
		{
			UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
			UInputAction* Alt = LoadInputAction(TEXT("IA_VA_TestAlt"));
			UAnimMontage* NoWindow = CopyMontage(TEXT("AM_VA_Test_C"), TEXT("AM_VA_Heavy"), [](const FAnimNotifyEvent&) { return false; });

			UVA_EdGraphNode* Light1 = AddPlacedComboNode(
				Graph, TEXT("Light 1"), LoadMontage(TEXT("AM_VA_Test_A")), {MakeRule(Attack, true), InterruptRule(Alt), EventRule()}, 220, 200);
			UVA_EdGraphNode* Light2 = AddPlacedComboNode(Graph, TEXT("Light 2"), LoadMontage(TEXT("AM_VA_Test_B")), {MakeRule(Attack, true)}, 640, 0);
			UVA_EdGraphNode* Heavy = AddPlacedComboNode(Graph, TEXT("Heavy"), NoWindow, {MakeRule(Attack, true), FVA_NodeTransitionRule()}, 640, 200);
			UVA_EdGraphNode* Spin =
				AddPlacedComboNode(Graph, TEXT("Charged Spin"), LoadMontage(TEXT("AM_VA_Test_C")), {EventRule(), FVA_NodeTransitionRule()}, 640, 400);
			UVA_EdGraphNode* Finisher = AddPlacedComboNode(Graph, TEXT("Finisher"), LoadMontage(TEXT("AM_VA_Test_C")), {FVA_NodeTransitionRule()}, 1060, 0);
			UVA_EdGraphTransitionNode* Jump = AddNamedNode<UVA_EdGraphTransitionNode>(Graph, TEXT("Jump"), 1060, 270);
			UVA_EdGraphEndNode* End = AddNamedNode<UVA_EdGraphEndNode>(Graph, TEXT("End"), 1360, 320);
			Heavy->GetComboNodeInfo()->Speed = 0.9f;
			Heavy->GetComboNodeInfo()->MovementModeFilter.Add(MOVE_Walking);
			Finisher->GetComboNodeInfo()->bRequiresTarget = true;
			CastChecked<UVA_GraphTransitionNodeInfo>(Jump->GetNodeInfo())->TargetNodeGuid = Light1->GetNodeInfo()->NodeGuid;

			Place(*FindStartNode(Graph), 0, 260);
			Connect(GetOutputs(*FindStartNode(Graph))[0], *Light1);
			const TArray<UEdGraphPin*> Light1Outputs = GetOutputs(*Light1);
			Connect(Light1Outputs[0], *Light2);
			Connect(Light1Outputs[1], *Heavy);
			Connect(Light1Outputs[2], *Spin);
			Connect(GetOutputs(*Light2)[0], *Finisher);
			Connect(GetOutputs(*Heavy)[0], *Finisher);
			Connect(GetOutputs(*Heavy)[1], *Jump);
			Connect(GetOutputs(*Spin)[0], *End);
			Connect(GetOutputs(*Finisher)[0], *End);
		}

		// The charge sample of the mockup VA_ComboNodeStyle_A1Wire. Light 1's tap goes to Light 2 in the window, its 0.5 s hold to Heavy and its
		// 1.0 s hold to Charged Spin, both at Light 1's end. Light 1's press lead is not the default, so its tooltip has the Charge row.
		void FillChargeSample(UEdGraph & Graph)
		{
			UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
			FVA_NodeTransitionRule Half = MakeHold(Attack, 0.5f);
			Half.bTransitionInterrupts = false;
			FVA_NodeTransitionRule Full = MakeHold(Attack, 1.f);
			Full.bTransitionInterrupts = false;

			UVA_EdGraphNode* Light1 =
				AddPlacedComboNode(Graph, TEXT("Light 1"), LoadMontage(TEXT("AM_VA_Test_Sections")), {MakeRule(Attack, true), Half, Full}, 220, 200);
			UVA_EdGraphNode* Light2 = AddPlacedComboNode(Graph, TEXT("Light 2"), LoadMontage(TEXT("AM_VA_Test_B")), {MakeRule(Attack, true)}, 640, 0);
			UVA_EdGraphNode* Heavy = AddPlacedComboNode(Graph, TEXT("Heavy"), LoadMontage(TEXT("AM_VA_Test_A")), {FVA_NodeTransitionRule()}, 640, 200);
			UVA_EdGraphNode* Spin = AddPlacedComboNode(Graph, TEXT("Charged Spin"), LoadMontage(TEXT("AM_VA_Test_C")), {EventRule()}, 640, 400);
			UVA_EdGraphNode* Finisher = AddPlacedComboNode(Graph, TEXT("Finisher"), LoadMontage(TEXT("AM_VA_Test_C")), {FVA_NodeTransitionRule()}, 1060, 0);
			UVA_EdGraphEndNode* End = AddNamedNode<UVA_EdGraphEndNode>(Graph, TEXT("End"), 1360, 260);
			Light1->GetComboNodeInfo()->ChargePressLead = 0.3f;

			Place(*FindStartNode(Graph), 0, 230);
			Connect(GetOutputs(*FindStartNode(Graph))[0], *Light1);
			const TArray<UEdGraphPin*> Light1Outputs = GetOutputs(*Light1);
			Connect(Light1Outputs[0], *Light2);
			Connect(Light1Outputs[1], *Heavy);
			Connect(Light1Outputs[2], *Spin);
			Connect(GetOutputs(*Light2)[0], *Finisher);
			Connect(GetOutputs(*Heavy)[0], *End);
			Connect(GetOutputs(*Spin)[0], *End);
			Connect(GetOutputs(*Finisher)[0], *End);
		}

		// The sample graph: the whole view, the corner text and four zoom levels
		TEST_METHOD(WholeGraph)
		{
			OpenAsset([this](UEdGraph& Graph) { FillSample(Graph); });

			TestCommandBuilder.Until(TEXT("the live check marks Heavy"), [this]() { return HasIssues(TEXT("Heavy")); })
				.Then(
					[this]()
					{
						SaveGraph(TEXT("graph_sample"));
						SaveGraphCorner(false, 620.f, 110.f, TEXT("graph_corner_text"));
					});

			const TPair<float, const TCHAR*> Zooms[] = {
				{  1.f, TEXT("graph_zoom_100")},
				{ 0.5f,  TEXT("graph_zoom_50")},
				{0.25f,  TEXT("graph_zoom_25")},
				{0.15f,  TEXT("graph_zoom_15")},
			};
			for (const TPair<float, const TCHAR*>& Zoom : Zooms)
			{
				TestCommandBuilder.Then([this, Zoom]() { Focus(AllNodeNames(), Zoom.Key); })
					.WaitDelay(TEXT("the panel draws the zoom"), FTimespan::FromSeconds(1.0))
					.Then([this, Zoom]() { SaveGraph(Zoom.Value); });
			}
		}

		// The Frame Data tab under the graph. A buffers presses for 0.2 s and has a hit window from 0.3 to 0.6 s, as a hit detection plugin such as
		// VA_ComboSequencerTracer reports it. A's press rule enters B at its section S2 with a 0.05 s blend.
		TEST_METHOD(FrameData)
		{
			SavedHitWindows = FVA_ComboHitWindows::GetHitWindows;
			FVA_ComboHitWindows::GetHitWindows.BindLambda(
				[](const UAnimMontage& Montage, TArray<FVA_ComboHitWindow>& OutWindows)
				{
					if (Montage.GetFName() == FName(TEXT("AM_VA_Test_A")))
					{
						OutWindows.Add({0.3f, 0.6f, VA_ComboSequencerTestTags::Event_Hit});
					}
				});

			OpenAsset(
				[](UEdGraph& Graph)
				{
					FVA_NodeTransitionRule IntoSection = MakeRule(LoadInputAction(TEXT("IA_VA_TestAttack")), true);
					IntoSection.StartSection = TEXT("S2");
					IntoSection.bOverrideBlendIn = true;
					IntoSection.BlendInTime = 0.05f;
					UVA_EdGraphNode* A =
						AddPlacedComboNode(Graph, TEXT("A"), LoadMontage(TEXT("AM_VA_Test_A")), {IntoSection, FVA_NodeTransitionRule()}, 260, 0);
					UVA_EdGraphNode* B = AddPlacedComboNode(Graph, TEXT("B"), LoadMontage(TEXT("AM_VA_Test_Sections")), {FVA_NodeTransitionRule()}, 720, 0);
					UVA_EdGraphEndNode* End = AddNamedNode<UVA_EdGraphEndNode>(Graph, TEXT("End"), 1160, 40);
					A->GetComboNodeInfo()->InputBufferTime = 0.2f;
					Place(*FindStartNode(Graph), 0, 40);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *A);
					const TArray<UEdGraphPin*> Outputs = GetOutputs(*A);
					Connect(Outputs[0], *B);
					Connect(Outputs[1], *End);
					ConnectAll(*B, *End);
				});

			TestCommandBuilder.Until(TEXT("the Frame Data tab has the rows"), [this]() { return GetApp() && GetApp()->GetFrameDataRows().Num() >= 5; })
				.WaitDelay(TEXT("the table draws"), FTimespan::FromSeconds(0.5))
				.Then(
					[this]()
					{
						const TSharedPtr<SGraphEditor> Ui = GraphUi();
						const TSharedPtr<SWindow> Window = Ui ? FSlateApplication::Get().FindWidgetWindow(Ui.ToSharedRef()) : nullptr;
						const TSharedPtr<SWidget> Table = Window ? FindWidgetOfType(Window.ToSharedRef(), TEXT("SVA_ComboFrameDataTable")) : nullptr;
						ASSERT_THAT(IsTrue(Table.IsValid(), TEXT("the Frame Data table is found")));
						SaveShot(Table.ToSharedRef(), TEXT("frame_data"));
					});
		}

		// The sample graph's Preview tab: idle, playing a path, and refusing two nodes on different branches
		TEST_METHOD(PreviewTab)
		{
			OpenAsset([this](UEdGraph& Graph) { FillSample(Graph); });

			TestCommandBuilder.Then([this]() { SavePreviewViewport(TEXT("preview_idle")); })
				.Then(
					[this]()
					{
						for (const TCHAR* Name : {TEXT("Light 1"), TEXT("Light 2"), TEXT("Finisher")})
						{
							GraphUi()->SetNodeSelection(FindGraphNode(Name), true);
						}
					})
				.Until(TEXT("Light 2 plays"),
					[this]()
					{
						const FVA_ComboPreviewScene* Scene = GetApp() ? GetApp()->GetPreviewScene().Get() : nullptr;
						if (!Scene || Scene->GetStepIndex() != 1)
						{
							return false;
						}
						SavePreviewViewport(TEXT("preview_playing"));
						return true;
					})
				.Then(
					[this]()
					{
						GraphUi()->ClearSelectionSet();
						GraphUi()->SetNodeSelection(FindGraphNode(TEXT("Light 2")), true);
						GraphUi()->SetNodeSelection(FindGraphNode(TEXT("Heavy")), true);
					})
				.WaitDelay(TEXT("the toast slides in"), FTimespan::FromSeconds(1.0))
				.Then(
					[this]()
					{
						SaveLastToast(TEXT("toast_preview_path"));
						SavePreviewViewport(TEXT("preview_error"));
					});
		}

		// A preview mesh on a skeleton no montage uses
		TEST_METHOD(PreviewSkeletonToast)
		{
			OpenAsset(
				[this](UEdGraph& Graph)
				{
					Asset->PreviewMesh = NewMeshOnOwnSkeleton();
					UVA_EdGraphNode* A = AddPlacedComboNode(Graph, TEXT("A"), LoadMontage(TEXT("AM_VA_Test_A")), {FVA_NodeTransitionRule()}, 300, 0);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *A);
				});

			TestCommandBuilder.Then([this]() { GraphUi()->SetNodeSelection(FindGraphNode(TEXT("A")), true); })
				.WaitDelay(TEXT("the toast slides in"), FTimespan::FromSeconds(1.0))
				.Then([this]() { SaveLastToast(TEXT("toast_preview_skeleton")); });
		}

		// No preview mesh set, and no montage to take one from
		TEST_METHOD(PreviewNoMeshToast)
		{
			OpenAsset(
				[](UEdGraph& Graph)
				{
					UVA_EdGraphNode* A = AddPlacedComboNode(Graph, TEXT("A"), nullptr, {FVA_NodeTransitionRule()}, 300, 0);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *A);
				});

			TestCommandBuilder.Then([this]() { GraphUi()->SetNodeSelection(FindGraphNode(TEXT("A")), true); })
				.WaitDelay(TEXT("the toast slides in"), FTimespan::FromSeconds(1.0))
				.Then([this]() { SaveLastToast(TEXT("toast_preview_no_mesh")); });
		}

		// The combo editor refuses to save a graph with an error, the Message Log lists it, and another save path saves it with a toast
		TEST_METHOD(Saving)
		{
			OpenAsset(
				[](UEdGraph& Graph)
				{
					UVA_EdGraphNode* A = AddPlacedComboNode(Graph, TEXT("A"), LoadMontage(TEXT("AM_VA_Test_A")), {FVA_NodeTransitionRule()}, 300, 0);
					UVA_EdGraphEndNode* End = AddNamedNode<UVA_EdGraphEndNode>(Graph, TEXT("End"), 700, 40);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *A);
					ConnectAll(*A, *End);
				});

			TestCommandBuilder
				.Then(
					[this]()
					{
						Files.Add(FPackageName::LongPackageNameToFilename(Asset->GetPackage()->GetName(), FPackageName::GetAssetPackageExtension()));

						// The base toolkit's Save cancels under -unattended (FileHelpers.cpp:4664)
						TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
						GetApp()->SaveAsset_Execute();
						ASSERT_THAT(IsTrue(IFileManager::Get().FileExists(*Files.Last()), TEXT("the first save writes the file")));
						AddNode<UVA_EdGraphTransitionNode>(*WorkingGraph(), FVector2f(300.f, 250.f));
					})
				.Until(TEXT("the live check finds the error"),
					[this]()
					{
						const UEdGraph* Graph = WorkingGraph();
						return Graph
							&& Graph->Nodes.ContainsByPredicate(
								[](const UEdGraphNode* Node)
								{
									return Cast<UVA_EdGraphTransitionNode>(Node) && CastChecked<UVA_EdGraphNodeBase>(Node)->GetPresentation().Summary.bHasError;
								});
					})
				.Then(
					[this]()
					{
						GetApp()->SaveAsset_Execute();
						FMessageLogModule& MessageLogModule = FModuleManager::LoadModuleChecked<FMessageLogModule>(TEXT("MessageLog"));
						ListingWindow =
							SNew(SWindow)
								.Title(FText::FromString(TEXT("Combo Graph")))
								.ClientSize(FVector2D(
									900.0, 300.0))[MessageLogModule.CreateLogListingWidget(MessageLogModule.GetLogListing(FVA_ComboGraphSaveChecks::LogName))];
						FSlateApplication::Get().AddWindow(ListingWindow.ToSharedRef());
					})
				.WaitDelay(TEXT("the toast and the listing draw"), FTimespan::FromSeconds(1.5))
				.Then(
					[this]()
					{
						SaveLastToast(TEXT("toast_save_refused"));
						SaveShot(ListingWindow.ToSharedRef(), TEXT("message_log"));
						const FVA_ComboGraphSaveChecks::FToastRecord Toast = FVA_ComboGraphSaveChecks::GetLastToast();
						if (const FNotificationButtonInfo* Dismiss = FindToastButton(Toast, TEXT("Dismiss")))
						{
							Dismiss->Callback.Execute();
						}

						const int32 NumToasts = FVA_ComboGraphSaveChecks::GetNumToasts();
						ASSERT_THAT(IsTrue(UEditorLoadingAndSavingUtils::SavePackages({Asset->GetPackage()}, false), TEXT("another save path saves")));
						ASSERT_THAT(AreEqual(NumToasts + 1, FVA_ComboGraphSaveChecks::GetNumToasts(), TEXT("it shows the saved-with-errors toast")));
					})
				.WaitDelay(TEXT("the toast slides in"), FTimespan::FromSeconds(1.0))
				.Then([this]() { SaveLastToast(TEXT("toast_saved_with_errors")); });
		}

		// The charge sample: the whole graph, Light 1's three labels in the three key modes, the 0.5 s label's tooltip with the charge levels,
		// and Light 1's node tooltip with the levels and the Charge row
		TEST_METHOD(ChargeChips)
		{
			OpenAsset([this](UEdGraph& Graph) { FillChargeSample(Graph); });

			const TArray<FString> AllNodes = {
				TEXT("Start"), TEXT("Light 1"), TEXT("Light 2"), TEXT("Heavy"), TEXT("Charged Spin"), TEXT("Finisher"), TEXT("End")};
			TestCommandBuilder.Until(TEXT("the chips show actions"), [this]() { return ChipKeyText(TEXT("Light 1"), 1) == TEXT("VA_TestAttack"); });
			ShotNodes(AllNodes, TEXT("graph_charge"), 48.f);
			ShotChip(TEXT("Light 1"), 0, TEXT("Light 2"), TEXT("chip_charge_tap_action"));
			ShotChip(TEXT("Light 1"), 1, TEXT("Heavy"), TEXT("chip_charge_half_action"));
			ShotChip(TEXT("Light 1"), 2, TEXT("Charged Spin"), TEXT("chip_charge_full_action"));

			Click(TEXT("click Keyboard and mouse"), KeyDisplayLocator(TEXT("Keyboard and mouse")));
			TestCommandBuilder.Until(TEXT("the chips show keyboard keys"), [this]() { return ChipKeyText(TEXT("Light 1"), 1) == TEXT("LMB"); });
			ShotChip(TEXT("Light 1"), 0, TEXT("Light 2"), TEXT("chip_charge_tap_kbm"));
			ShotChip(TEXT("Light 1"), 1, TEXT("Heavy"), TEXT("chip_charge_half_kbm"));
			ShotChip(TEXT("Light 1"), 2, TEXT("Charged Spin"), TEXT("chip_charge_full_kbm"));

			Click(TEXT("click Gamepad"), KeyDisplayLocator(TEXT("Gamepad")));
			TestCommandBuilder.Until(TEXT("the chips show gamepad keys"), [this]() { return ChipKeyText(TEXT("Light 1"), 1) == TEXT("A"); });
			ShotChip(TEXT("Light 1"), 0, TEXT("Light 2"), TEXT("chip_charge_tap_gamepad"));
			ShotChip(TEXT("Light 1"), 1, TEXT("Heavy"), TEXT("chip_charge_half_gamepad"));
			ShotChip(TEXT("Light 1"), 2, TEXT("Charged Spin"), TEXT("chip_charge_full_gamepad"));

			Click(TEXT("click Action"), KeyDisplayLocator(TEXT("Action")));
			TestCommandBuilder.Until(TEXT("the chips show actions again"), [this]() { return ChipKeyText(TEXT("Light 1"), 1) == TEXT("VA_TestAttack"); });
			MoveMouseAway();
			QueueFocus({TEXT("Light 1"), TEXT("Heavy")});
			DriveChip(TEXT("hover Light 1's 0.5 s label"), TEXT("Light 1"), 1, false);
			TestCommandBuilder.Until(TEXT("the label tooltip opens"), [this]() { return FindPanelToolTip().IsValid(); })
				.WaitDelay(TEXT("the tooltip draws"), FTimespan::FromSeconds(0.5))
				.Then(
					[this]()
					{
						const TSharedPtr<SWidget> ToolTip = FindPanelToolTip();
						ASSERT_THAT(IsTrue(ToolTip.IsValid(), TEXT("the label tooltip stays open")));
						SaveShot(ToolTip.ToSharedRef(), TEXT("chip_charge_tooltip"));
					});
			MoveMouseAway();

			HoverNode(TEXT("Light 1"));
			TestCommandBuilder
				.Until(TEXT("Light 1's tooltip opens"),
					[]()
					{
						const TSharedPtr<SVA_ComboNodeTooltip> Tooltip = SVA_ComboNodeTooltip::GetLastOpened().Pin();
						return Tooltip && Tooltip->GetNode() && Tooltip->GetNode()->GetComboNodeInfo()->NodeName == FName(TEXT("Light 1"));
					})
				.WaitDelay(TEXT("the tooltip draws"), FTimespan::FromSeconds(0.5))
				.Then(
					[this]()
					{
						const TSharedPtr<SVA_ComboNodeTooltip> Tooltip = SVA_ComboNodeTooltip::GetLastOpened().Pin();
						ASSERT_THAT(IsTrue(Tooltip.IsValid()));
						SaveShot(Tooltip.ToSharedRef(), TEXT("tooltip_charge"));
					});
			MoveMouseAway();
		}

		// Hold rules with problems. Hold's 0.5 s hold has an event and no input action, an error. Long's 1.0 s hold is longer than the node plays
		// plus its press lead, a warning.
		TEST_METHOD(ChargeIssues)
		{
			OpenAsset(
				[](UEdGraph& Graph)
				{
					UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
					FVA_NodeTransitionRule EventHold;
					EventHold.GameplayEvent = VA_ComboSequencerTestTags::Event_Hit;
					EventHold.HoldTime = 0.5f;
					UVA_EdGraphNode* Hold = AddPlacedComboNode(Graph, TEXT("Hold"), LoadMontage(TEXT("AM_VA_Test_Sections")), {EventHold}, 260, 0);
					UVA_EdGraphNode* B = AddPlacedComboNode(Graph, TEXT("B"), LoadMontage(TEXT("AM_VA_Test_B")), {FVA_NodeTransitionRule()}, 720, 0);
					UVA_EdGraphNode* Long =
						AddPlacedComboNode(Graph, TEXT("Long"), LoadMontage(TEXT("AM_VA_Test_A")), {MakeHold(Attack, 0.f), MakeHold(Attack, 1.f)}, 1180, 0);
					UVA_EdGraphEndNode* End = AddNamedNode<UVA_EdGraphEndNode>(Graph, TEXT("End"), 1720, 40);
					Place(*FindStartNode(Graph), 0, 40);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *Hold);
					ConnectAll(*Hold, *B);
					ConnectAll(*B, *Long);
					ConnectAll(*Long, *End);
				});

			TestCommandBuilder.Until(TEXT("the live check marks Hold and Long"), [this]() { return HasIssues(TEXT("Hold")) && HasIssues(TEXT("Long")); });
			ShotNodes({TEXT("Hold"), TEXT("B")}, TEXT("node_hold_no_input"), 60.f);
			ShotNodes({TEXT("Long"), TEXT("End")}, TEXT("node_charge_unreachable"), 60.f);
		}

		// A Preview Anim Class whose skeleton does not fit the preview mesh: a warning on Start
		TEST_METHOD(StartAnimClassWarning)
		{
			OpenAsset(
				[this](UEdGraph& Graph)
				{
					Asset->PreviewMesh = NewMeshOnOwnSkeleton();
					Asset->PreviewAnimClass = LoadPreviewAnimClass();
					UVA_EdGraphNode* A = AddPlacedComboNode(Graph, TEXT("A"), LoadMontage(TEXT("AM_VA_Test_A")), {FVA_NodeTransitionRule()}, 260, 0);
					UVA_EdGraphEndNode* End = AddNamedNode<UVA_EdGraphEndNode>(Graph, TEXT("End"), 720, 40);
					Place(*FindStartNode(Graph), 0, 40);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *A);
					ConnectAll(*A, *End);
				});

			TestCommandBuilder.Until(TEXT("the live check marks Start"), [this]() { return HasIssues(TEXT("Start")); });
			ShotNodes({TEXT("Start")}, TEXT("start_anim_class"));
		}

		// The toolbar's JSON menu, open, with its button when both share a window
		TEST_METHOD(JsonMenu)
		{
			OpenAsset(
				[](UEdGraph& Graph)
				{
					UVA_EdGraphNode* A = AddPlacedComboNode(Graph, TEXT("A"), LoadMontage(TEXT("AM_VA_Test_A")), {FVA_NodeTransitionRule()}, 260, 0);
					UVA_EdGraphEndNode* End = AddNamedNode<UVA_EdGraphEndNode>(Graph, TEXT("End"), 720, 40);
					Place(*FindStartNode(Graph), 0, 40);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *A);
					ConnectAll(*A, *End);
				});

			Click(TEXT("open the JSON menu"), TextLocator(TEXT("JSON")));
			TestCommandBuilder.Until(TEXT("the menu opens"), []() { return FindTextOnScreen(TEXT("Paste JSON")).IsValid(); })
				.WaitDelay(TEXT("the menu draws"), FTimespan::FromSeconds(0.5))
				.Then(
					[this]()
					{
						const TSharedPtr<SWidget> Menu = FindAncestor(FindTextOnScreen(TEXT("Paste JSON")), TEXT("SMultiBoxWidget"));
						const TSharedPtr<SWindow> MenuWindow = Menu ? FSlateApplication::Get().FindWidgetWindow(Menu.ToSharedRef()) : nullptr;
						TOptional<FSlateRect> Area = FindWidgetRect(Menu, 6.f);
						ASSERT_THAT(IsTrue(MenuWindow.IsValid() && Area.IsSet(), TEXT("the menu is on screen")));

						const TSharedPtr<SWidget> Label = FindTextOnScreen(TEXT("JSON"));
						const TSharedPtr<SWidget> Button = FindAncestor(Label, TEXT("SComboButton"));
						const TOptional<FSlateRect> ButtonArea = FindWidgetRect(Button ? Button : Label, 6.f);
						if (ButtonArea && FSlateApplication::Get().FindWidgetWindow((Button ? Button : Label).ToSharedRef()) == MenuWindow)
						{
							Area = Area->Expand(*ButtonArea);
						}
						SaveShot(MenuWindow.ToSharedRef(), TEXT("toolbar_json_menu"), &Area.GetValue());
					});
		}

		// The charge sample's Preview tab with the mannequin's anim blueprint: the idle pose after Heavy finishes, then Light 1 into Heavy, which
		// assumes the 0.5 s hold
		TEST_METHOD(PreviewCharge)
		{
			OpenAsset(
				[this](UEdGraph& Graph)
				{
					FillChargeSample(Graph);
					Asset->PreviewAnimClass = LoadPreviewAnimClass();
				});

			TestCommandBuilder
				.Then(
					[this]()
					{
						GetPreviewScene()->SetLoop(false);
						GraphUi()->SetNodeSelection(FindGraphNode(TEXT("Heavy")), true);
					})
				.Until(
					TEXT("Heavy finishes"), [this]() { return GetPreviewScene()->GetStatusText().ToString() == TEXT("Finished"); },
					FTimespan::FromSeconds(10.0))
				.WaitDelay(TEXT("the idle blends in"), FTimespan::FromSeconds(1.0))
				.Then(
					[this]()
					{
						SavePreviewViewport(TEXT("preview_anim_class_idle"));
						GetPreviewScene()->SetLoop(true);
						GraphUi()->ClearSelectionSet();
						GraphUi()->SetNodeSelection(FindGraphNode(TEXT("Light 1")), true);
						GraphUi()->SetNodeSelection(FindGraphNode(TEXT("Heavy")), true);
					})
				.Until(TEXT("Heavy plays after the hold"),
					[this]()
					{
						const FVA_ComboPreviewScene* Scene = GetPreviewScene();
						if (!Scene || Scene->GetStepIndex() != 1)
						{
							return false;
						}
						SavePreviewViewport(TEXT("preview_charge_hold"));
						return true;
					})
				.Then(
					[this]()
					{
						const FString Transitions = GetPreviewScene()->GetTransitionsText().ToString();
						ASSERT_THAT(IsTrue(Transitions.Contains(TEXT("(assumes hold 0.5s)")), *Transitions));
					});
		}

		// The input playground with the mannequin's anim blueprint: the idle pose beside the target dummy, the key prompt, the camera following a
		// root motion walk, a node that requires a target running against the dummy, and the dummy turned off
		TEST_METHOD(Playground)
		{
			UVA_ComboEditorSettings::Get()->SetKeyDisplay(EVA_ComboKeyDisplay::KeyboardMouse);
			OpenAsset(
				[this](UEdGraph& Graph)
				{
					UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
					Asset->PreviewAnimClass = LoadPreviewAnimClass();
					Asset->InputMappingContext = LoadMappingContext(TEXT("IMC_VA_Test"));

					// Half speed, so the walk's window stays open long enough for a driven click
					UVA_EdGraphNode* Walk =
						AddPlacedComboNode(Graph, TEXT("Walk"), LoadMontage(TEXT("AM_VA_Test_RootMotion")), {MakeRule(Attack, true)}, 260, 0);
					Walk->GetComboNodeInfo()->Speed = 0.5f;
					UVA_EdGraphNode* Strike = AddPlacedComboNode(Graph, TEXT("Strike"), LoadMontage(TEXT("AM_VA_Test_A")), {FVA_NodeTransitionRule()}, 720, 0);
					Strike->GetComboNodeInfo()->bRequiresTarget = true;
					UVA_EdGraphEndNode* End = AddNamedNode<UVA_EdGraphEndNode>(Graph, TEXT("End"), 1180, 40);
					Place(*FindStartNode(Graph), 0, 40);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *Walk);
					ConnectAll(*Walk, *Strike);
					ConnectAll(*Strike, *End);
				});

			Click(TEXT("click Input"), By::Id(TEXT("VA_ComboPreviewInput")));
			TestCommandBuilder.Until(TEXT("the playground starts"), [this]() { return GetPreviewScene() && GetPreviewScene()->IsPlaygroundActive(); })
				.WaitDelay(TEXT("the idle settles"), FTimespan::FromSeconds(1.5))
				.Then([this]() { SavePreviewViewport(TEXT("playground_idle")); });

			Click(TEXT("click the viewport"), PreviewViewportLocator());
			TestCommandBuilder.Until(TEXT("the click starts Walk"), [this]() { return GetPlaygroundNode() == FName(TEXT("Walk")); })
				.WaitDelay(TEXT("the walk starts"), FTimespan::FromSeconds(0.2))
				.Then(
					[this]()
					{
						SavePreviewViewport(TEXT("playground_prompt"));
						const TSharedPtr<SWidget> Viewport = GetApp()->GetPreviewViewport();
						ASSERT_THAT(IsTrue(TakeWidgetScreenshot(Viewport.ToSharedRef(), FirstFrame, FirstFrameSize), TEXT("the first walk frame renders")));
						FirstLocation = GetPreviewScene()->GetPlaygroundCharacter()->GetActorLocation();
					})
				.WaitDelay(TEXT("the character walks"), FTimespan::FromSeconds(0.8))
				.Then(
					[this]()
					{
						const double Moved = FVector::Dist(GetPreviewScene()->GetPlaygroundCharacter()->GetActorLocation(), FirstLocation);
						ASSERT_THAT(IsTrue(Moved > 30.0, FString::Printf(TEXT("root motion moves the character, %.1f cm"), Moved)));
						TArray<TArray<FColor>> Frames = {FirstFrame};
						FIntPoint SecondFrameSize;
						const TSharedPtr<SWidget> Viewport = GetApp()->GetPreviewViewport();
						ASSERT_THAT(
							IsTrue(TakeWidgetScreenshot(Viewport.ToSharedRef(), Frames.AddDefaulted_GetRef(), SecondFrameSize)
									   && SecondFrameSize == FirstFrameSize && SaveStrip(Frames, FirstFrameSize, CatalogFile(TEXT("playground_camera"))),
								TEXT("the two walk frames render")));
					})
				.Until(TEXT("the walk's window opens"),
					[this]()
					{
						const UVA_ComboComponent* Combo = GetPreviewScene()->GetPlaygroundCombo();
						return Combo && Combo->HasOwnerTag(VA_ComboSequencerTags::State_TransitionWindow);
					});

			Click(TEXT("click the viewport in the window"), PreviewViewportLocator());
			TestCommandBuilder.Until(TEXT("the click moves to Strike"), [this]() { return GetPlaygroundNode() == FName(TEXT("Strike")); })
				.WaitDelay(TEXT("the strike plays"), FTimespan::FromSeconds(0.3))
				.Then(
					[this]()
					{
						const FVA_ComboPreviewScene* Scene = GetPreviewScene();
						ASSERT_THAT(IsTrue(Scene->GetTargetDummy() && Scene->GetPlaygroundCombo()->GetCurrentTarget() == Scene->GetTargetDummy(),
							TEXT("Strike runs against the dummy")));
						SavePreviewViewport(TEXT("playground_target"));
					})
				.Until(
					TEXT("the combo ends"), [this]() { return GetPlaygroundNode().IsNone(); }, FTimespan::FromSeconds(10.0))
				.Then([this]() { GetPreviewScene()->SetTargetDummy(false); })
				.WaitDelay(TEXT("the viewport draws without the dummy"), FTimespan::FromSeconds(0.5))
				.Then(
					[this]()
					{
						ASSERT_THAT(IsNull(GetPreviewScene()->GetTargetDummy(), TEXT("the dummy is gone")));
						SavePreviewViewport(TEXT("playground_no_target"));
					});
		}

		// A real hold in the playground: the mouse button held in the viewport until the overlay shows the 0.5 s level, then released
		TEST_METHOD(PlaygroundCharge)
		{
			OpenAsset(
				[this](UEdGraph& Graph)
				{
					UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
					Asset->PreviewAnimClass = LoadPreviewAnimClass();
					Asset->InputMappingContext = LoadMappingContext(TEXT("IMC_VA_Test"));

					UVA_EdGraphNode* A = AddPlacedComboNode(Graph, TEXT("A"), LoadMontage(TEXT("AM_VA_Test_Sections")),
						{MakeHold(Attack, 0.f), MakeHold(Attack, 0.5f), MakeHold(Attack, 1.f)}, 260, 200);
					UVA_EdGraphNode* B = AddPlacedComboNode(Graph, TEXT("B"), LoadMontage(TEXT("AM_VA_Test_B")), {FVA_NodeTransitionRule()}, 720, 0);
					UVA_EdGraphNode* C = AddPlacedComboNode(Graph, TEXT("C"), LoadMontage(TEXT("AM_VA_Test_C")), {FVA_NodeTransitionRule()}, 720, 200);
					UVA_EdGraphNode* D = AddPlacedComboNode(Graph, TEXT("D"), LoadMontage(TEXT("AM_VA_Test_B")), {FVA_NodeTransitionRule()}, 720, 400);
					UVA_EdGraphEndNode* End = AddNamedNode<UVA_EdGraphEndNode>(Graph, TEXT("End"), 1180, 240);
					Place(*FindStartNode(Graph), 0, 240);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *A);
					const TArray<UEdGraphPin*> Outputs = GetOutputs(*A);
					Connect(Outputs[0], *B);
					Connect(Outputs[1], *C);
					Connect(Outputs[2], *D);
					for (UVA_EdGraphNode* Node : {B, C, D})
					{
						ConnectAll(*Node, *End);
					}
				});

			Click(TEXT("click Input"), By::Id(TEXT("VA_ComboPreviewInput")));
			TestCommandBuilder.Until(TEXT("the playground starts"), [this]() { return GetPreviewScene() && GetPreviewScene()->IsPlaygroundActive(); })
				.WaitDelay(TEXT("the idle settles"), FTimespan::FromSeconds(1.0));
			Drive(TEXT("press the mouse button in the viewport"),
				[this]()
				{
					const TSharedRef<IAsyncDriverSequence, ESPMode::ThreadSafe> Sequence = Driver->CreateSequence();
					Sequence->Actions().MoveToElement(PreviewViewportLocator()).Press(EMouseButtons::Left);
					return Sequence->Perform();
				});
			TestCommandBuilder
				.Until(TEXT("the overlay shows the 0.5 s level"),
					[this]() { return GetPreviewScene()->GetChargeText().ToString() == TEXT("Charging: hold 0.5s reached"); })
				.Then([this]() { SavePreviewViewport(TEXT("playground_charging")); });
			Drive(TEXT("release the mouse button"),
				[this]()
				{
					const TSharedRef<IAsyncDriverSequence, ESPMode::ThreadSafe> Sequence = Driver->CreateSequence();
					Sequence->Actions().Release(EMouseButtons::Left);
					return Sequence->Perform();
				});
			TestCommandBuilder.Until(TEXT("the release takes the 0.5 s rule"), [this]() { return GetPlaygroundNode() == FName(TEXT("C")); });
		}

		// Playground's first walk frame and where the character stood
		TArray<FColor> FirstFrame;
		FIntPoint FirstFrameSize = FIntPoint::ZeroValue;
		FVector FirstLocation = FVector::ZeroVector;

		// Points CG_VA_Basic's key display at Context, which the live check reads. Null restores the saved context.
		void SetDebugKeyContext(UInputMappingContext * Context)
		{
			UVA_GraphAsset* Basic = Edited.Get();
			ASSERT_THAT(IsTrue(Basic && SavedDebugKeyContext.IsSet()));
			Basic->KeyDisplayMappingContext = Context ? Context : SavedDebugKeyContext.GetValue().Get();
			FPropertyChangedEvent Event(
				FindFProperty<FProperty>(UVA_GraphAsset::StaticClass(), GET_MEMBER_NAME_CHECKED(UVA_GraphAsset, KeyDisplayMappingContext)));
			FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(Basic, Event);
		}

		// Queues the same capture with a warning on Node: an empty key display context leaves its press without a key
		void ShotWithKeyWarning(const TCHAR* NodeName, const TCHAR* Name)
		{
			TestCommandBuilder.Then([this]() { SetDebugKeyContext(NewObject<UInputMappingContext>(GetTransientPackage())); })
				.Until(TEXT("the live check marks the node"), [this, NodeName]() { return HasIssues(NodeName); });
			ShotNodes({NodeName}, Name);
			TestCommandBuilder.Then([this]() { SetDebugKeyContext(nullptr); })
				.Until(TEXT("the warning clears"), [this, NodeName]() { return !HasIssues(NodeName); });
		}

		// A breakpoint pauses PIE on CG_VA_Basic's A. Step to Next Node pauses on B, which then shows the running glow and the playhead.
		TEST_METHOD(PIE)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			const FGuid GuidA = Basic->GetNodeGuid(FindNode(*Basic, TEXT("A")));
			UVA_ComboBreakpointSettings* Settings = UVA_ComboBreakpointSettings::Get();
			ASSERT_THAT(IsFalse(Settings->HasBreakpoint(*Basic, GuidA), TEXT("no breakpoint on A from an earlier run")));
			Edited = Basic;
			DebugBreakpointGuid = GuidA;
			SavedDebugKeyContext = Basic->KeyDisplayMappingContext;
			Settings->ToggleBreakpoint(*Basic, GuidA);
			FVA_GraphAssetEditorApp* App = OpenEditor(*Basic);
			ASSERT_THAT(IsTrue(App && App->GetWorkingGraphUi()));
			MaximizeEditorWindow(*App);
			App->GetWorkingGraphUi()->ZoomToFit(false);

			TestCommandBuilder.WaitDelay(TEXT("the graph draws"), FTimespan::FromSeconds(1.5));
			MoveMouseAway();
			TestCommandBuilder.Then([this]() { SaveToolbar(TEXT("toolbar_debug_off")); });
			StartStandalonePIE(TestCommandBuilder, AVA_ComboTestGameMode::StaticClass());
			TestCommandBuilder
				.Then(
					[this]()
					{
						AVA_ComboTestCharacter* Pawn = GetLocalCharacter(GetPIEWorld());
						ASSERT_THAT(IsNotNull(Pawn));
						InputActions = MakeUnique<FComboInputActions>(Pawn);
						InputActions->PressAttack();
					})
				.Until(TEXT("the breakpoint on A pauses PIE"), []() { return GetPIEWorld() && GetPIEWorld()->bDebugPauseExecution; })
				.WaitDelay(TEXT("the graph draws the pause"), FTimespan::FromSeconds(1.0))
				.Then(
					[this]()
					{
						SaveGraph(TEXT("graph_pie"));
						SaveGraphCorner(true, 600.f, 110.f, TEXT("graph_simulating"));
						SaveToolbar(TEXT("toolbar_debug_on"));
					});
			ShotNodes({TEXT("A")}, TEXT("node_pie_paused"));
			ShotWithKeyWarning(TEXT("A"), TEXT("node_paused_issue"));

			TestCommandBuilder.Then(
				[this]()
				{
					ASSERT_THAT(IsTrue(GetApp()->GetToolkitCommands()->ExecuteAction(FVA_ComboDebugCommands::Get().StepToNextNode.ToSharedRef())));
					InputActions->PressAttack();
				});
			TestCommandBuilder.Until(TEXT("the step pauses PIE on B"), []() { return GetPIEWorld() && GetPIEWorld()->bDebugPauseExecution; });

			// A few frames into B, so the playhead leaves the strip's start
			for (int32 FrameIndex = 0; FrameIndex < 12; ++FrameIndex)
			{
				TestCommandBuilder.Then([]() { FPlayWorldCommandCallbacks::SingleFrameAdvance_Clicked(); })
					.WaitDelay(TEXT("the frame runs"), FTimespan::FromSeconds(0.05));
			}

			TestCommandBuilder.WaitDelay(TEXT("the graph draws the running node"), FTimespan::FromSeconds(1.0));
			ShotNodes({TEXT("B")}, TEXT("node_pie_running"));
			ShotNodes({TEXT("A"), TEXT("B")}, TEXT("wire_running"));
			ShotWithKeyWarning(TEXT("B"), TEXT("node_running_issue"));

			TestCommandBuilder
				.Then(
					[]()
					{
						FPlayWorldCommandCallbacks::ResumePlaySession_Clicked();
						GEditor->RequestEndPlayMap();
					})
				.Until(TEXT("PIE ends"), []() { return GetPIEWorld() == nullptr; }, FTimespan::FromSeconds(30.0));
		}

#if WITH_GAMEPLAY_DEBUGGER_MENU
		// The Gameplay Debugger in PIE with only the VA_Combo category on, debugging the local pawn while CG_VA_Basic plays A. The new map has no
		// light, so the debugger's lines show on black, in a window sized to them. The header centers its time, which overlaps its help text in a
		// window narrower than about 1750 px.
		TEST_METHOD(GameplayDebugger)
		{
			const float DPIScale = FPlatformApplicationMisc::GetDPIScaleFactorAtPoint(0.f, 0.f);
			const FIntPoint WindowSize(FMath::RoundToInt(1800.f * DPIScale), FMath::RoundToInt(150.f * DPIScale));
			struct FShot
			{
				FDelegateHandle Handle;
				bool bSaved = false;
			};
			const TSharedRef<FShot> Shot = MakeShared<FShot>();
			StartStandalonePIE(TestCommandBuilder, AVA_ComboTestGameMode::StaticClass(), WindowSize);
			TestCommandBuilder
				.Until(TEXT("the debugger has the player's replicator"),
					[]()
					{
						UWorld* World = GetPIEWorld();
						const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
						return Controller && AGameplayDebuggerPlayerManager::GetCurrent(World).GetReplicator(*Controller);
					})
				.Then(
					[this]()
					{
						UWorld* World = GetPIEWorld();
						AVA_ComboTestCharacter* Pawn = GetLocalCharacter(World);
						ASSERT_THAT(IsNotNull(Pawn));
						GEngine->Exec(World, TEXT("gdt.Enable"));
						GEngine->Exec(World, TEXT("gdt.SelectLocalPlayer"));
						AGameplayDebuggerCategoryReplicator* Replicator =
							AGameplayDebuggerPlayerManager::GetCurrent(World).GetReplicator(*World->GetFirstPlayerController());
						ASSERT_THAT(IsTrue(Replicator && Replicator->IsEnabled(), TEXT("the debugger is on")));
						bool bFound = false;
						for (int32 Index = 0; Index < Replicator->GetNumCategories(); ++Index)
						{
							const bool bCombo = Replicator->GetCategory(Index)->GetCategoryName() == FName(TEXT("VA_Combo"));
							Replicator->SetCategoryEnabled(Index, bCombo);
							bFound |= bCombo;
						}
						ASSERT_THAT(IsTrue(bFound, TEXT("the VA_Combo category is registered")));
						InputActions = MakeUnique<FComboInputActions>(Pawn);
						InputActions->PressAttack();
					})
				.WaitDelay(TEXT("the category collects and draws A"), FTimespan::FromSeconds(0.4))
				.Then(
					[Shot]()
					{
						// The debugger draws on the viewport's debug canvas, which a capture between frames misses. The engine's screenshot runs right
						// after the game viewport draws, and only a game viewport broadcasts OnScreenshotCaptured.
						Shot->Handle = UGameViewportClient::OnScreenshotCaptured().AddLambda([Shot](int32 Width, int32 Height, const TArray<FColor>& Colors)
							{ Shot->bSaved = SavePng(CatalogFile(TEXT("pie_gameplay_debugger")), Colors, FIntPoint(Width, Height)); });
						FScreenshotRequest::RequestScreenshot(true, true);
					})
				.Until(TEXT("the PIE viewport's screenshot is saved"), [Shot]() { return Shot->bSaved; })
				.Then(
					[]()
					{
						GEngine->Exec(GetPIEWorld(), TEXT("gdt.Enable 0"));
						GEditor->RequestEndPlayMap();
					})
				.Until(
					TEXT("PIE ends"), []() { return GetPIEWorld() == nullptr; }, FTimespan::FromSeconds(30.0))
				.OnTearDown(TEXT("Unbind the screenshot delegate"), [Shot]() { UGameViewportClient::OnScreenshotCaptured().Remove(Shot->Handle); });
		}
#endif
	};
} // namespace VA_ComboCatalogTests
