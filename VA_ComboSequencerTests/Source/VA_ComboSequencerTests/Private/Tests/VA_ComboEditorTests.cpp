// Copyright (c) 2026 Vanan Andreas.

#include "ActorComponents/VA_ComboComponent.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/DebugSkelMeshComponent.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "CQTest.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedPlayerInput.h"
#include "Execution/VA_ComboExecutor_Montage.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "InputKeyEventArgs.h"
#include "UObject/UObjectHash.h"
#include "VA_ComboSequencerTags.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphUtilities.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/Commands/UICommandList.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "GraphEditor.h"
#include "IAutomationDriver.h"
#include "IAutomationDriverModule.h"
#include "IDriverElement.h"
#include "IDriverSequence.h"
#include "InputCoreTypes.h"
#include "LocateBy.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphEndNodeInfo.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_GraphTransitionNodeInfo.h"
#include "IDetailsView.h"
#include "Kismet2/DebuggerCommands.h"
#include "InputAction.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "NodeFactory.h"
#include "SGraphNode.h"
#include "SGraphPanel.h"
#include "Widgets/IToolTip.h"
#include "SGraphPin.h"
#include "ScopedTransaction.h"
#include "Styling/SlateStyleRegistry.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "VA_ComboBreakpointSettings.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "FileHelpers.h"
#include "Graph/VA_GraphValidation.h"
#include "HAL/FileManager.h"
#include "IMessageLogListing.h"
#include "InputMappingContext.h"
#include "Logging/TokenizedMessage.h"
#include "MessageLogModule.h"
#include "Misc/DataValidation.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Modules/ModuleManager.h"
#include "UObject/SavePackage.h"
#include "VA_ComboGraphSaveChecks.h"
#include "VA_ComboTestScreenshot.h"
#include "Widgets/SWindow.h"
#include "VA_ComboDebugCommands.h"
#include "VA_ComboChipCache.h"
#include "VA_ComboEditorSettings.h"
#include "VA_ComboFrameData.h"
#include "VA_ComboGraphPresentation.h"
#include "VA_ComboNodeTooltip.h"
#include "Animation/AnimInstance.h"
#include "EditorViewportClient.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "SEditorViewport.h"
#include "VA_ComboPreviewCharacter.h"
#include "VA_ComboPreviewPlan.h"
#include "VA_ComboPreviewScene.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_EdGraphEndNode.h"
#include "VA_EdGraphNode.h"
#include "VA_EdGraphSchema.h"
#include "VA_EdGraphSchemaAction_NewNode.h"
#include "VA_EdGraphStartNode.h"
#include "VA_EdGraphTransitionNode.h"
#include "VA_GraphAssetEditorApp.h"
#include "VA_GraphAssetFactory.h"
#include "VA_GraphAssetFrameDataTabFactory.h"
#include "VA_GraphAssetPreviewTabFactory.h"
#include "VA_GraphAssetPrimaryTabFactory.h"
#include "VA_GraphAssetPropertiesTabFactory.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestGameMode.h"
#include "VA_ComboTestPIE.h"
#include "VA_ComboTestWorld.h"
#include "VA_ComboEditorTestUtils.h"
#include "Widgets/Text/STextBlock.h"
#include "Dom/JsonObject.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "VA_ComboGraphJson.h"

namespace VA_ComboEditorTests
{
	using namespace VA_ComboTests;

	constexpr EAutomationTestFlags ComboTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// An unsaved asset in its own /Temp package, so undo, breakpoints and asset editors treat it as a real asset
	UVA_GraphAsset* NewTestAsset()
	{
		UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/VA_ComboSequencerTests/CG_Test_%s"), *FGuid::NewGuid().ToString()));
		return NewObject<UVA_GraphAsset>(Package, TEXT("CG_Test"), RF_Public | RF_Standalone | RF_Transactional);
	}

	UEdGraph* NewEditorGraph(UVA_GraphAsset& Asset)
	{
		UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(&Asset, NAME_None, UEdGraph::StaticClass(), UVA_EdGraphSchema::StaticClass());
		Graph->SetFlags(RF_Transactional);
		return Graph;
	}

	UVA_EdGraphStartNode* FindStartNode(const UEdGraph& Graph)
	{
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			if (UVA_EdGraphStartNode* StartNode = Cast<UVA_EdGraphStartNode>(Node))
			{
				return StartNode;
			}
		}
		return nullptr;
	}

	TArray<UEdGraphPin*> GetOutputs(const UEdGraphNode& Node)
	{
		TArray<UEdGraphPin*> Outputs;
		for (UEdGraphPin* Pin : Node.Pins)
		{
			if (Pin->Direction == EGPD_Output)
			{
				Outputs.Add(Pin);
			}
		}
		return Outputs;
	}

	const UEdGraphNode* GetLinkedNode(const UEdGraphPin* Pin)
	{
		return Pin && !Pin->LinkedTo.IsEmpty() ? Pin->LinkedTo[0]->GetOwningNode() : nullptr;
	}

	bool Connect(UEdGraphPin* Output, UEdGraphNode& TargetNode)
	{
		UVA_EdGraphNodeBase* Target = Cast<UVA_EdGraphNodeBase>(&TargetNode);
		return Output && Target && Output->GetSchema()->TryCreateConnection(Output, Target->GetInputPin());
	}

	void ResetUndoBuffer()
	{
		if (GEditor && GEditor->Trans)
		{
			GEditor->Trans->Reset(FText::FromString(TEXT("VA_ComboSequencerTests")));
		}
	}

	// Each rule has a valid id that no other rule of the node has, and output i is named Out<i> and carries rule i's id
	FString CheckRuleIds(const UVA_EdGraphNode& Node)
	{
		const UVA_GraphNodeInfo* Info = Node.GetComboNodeInfo();
		const TArray<UEdGraphPin*> Outputs = GetOutputs(Node);
		if (!Info || Info->Transitions.Num() != Outputs.Num())
		{
			return TEXT("one output per rule");
		}

		TSet<FGuid> Ids;
		for (int32 RuleIndex = 0; RuleIndex < Outputs.Num(); ++RuleIndex)
		{
			const FGuid& EditorId = Info->Transitions[RuleIndex].EditorId;
			if (!EditorId.IsValid() || Ids.Contains(EditorId))
			{
				return FString::Printf(TEXT("rule %d id is invalid or repeated"), RuleIndex);
			}
			Ids.Add(EditorId);
			if (Outputs[RuleIndex]->PersistentGuid != EditorId || Outputs[RuleIndex]->PinName != FName(*FString::Printf(TEXT("Out%d"), RuleIndex)))
			{
				return FString::Printf(TEXT("output %d does not carry rule %d"), RuleIndex, RuleIndex);
			}
		}
		return FString();
	}

	FProperty* GetTransitionsProperty()
	{
		return FindFProperty<FProperty>(UVA_GraphNodeInfo::StaticClass(), GET_MEMBER_NAME_CHECKED(UVA_GraphNodeInfo, Transitions));
	}

	// Opens the asset editor for an asset and returns it, nullptr when it does not open
	FVA_GraphAssetEditorApp* OpenEditor(UVA_GraphAsset& Asset)
	{
		UAssetEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		if (!Subsystem || !Subsystem->OpenEditorForAsset(&Asset))
		{
			return nullptr;
		}

		IAssetEditorInstance* Instance = Subsystem->FindEditorForAsset(&Asset, false);
		return Instance && Instance->GetEditorName() == FName(TEXT("VA_GraphAssetEditorApp")) ? static_cast<FVA_GraphAssetEditorApp*>(Instance) : nullptr;
	}

	FVA_GraphAssetEditorApp* FindEditor(const UVA_GraphAsset& Asset)
	{
		UAssetEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		IAssetEditorInstance* Instance = Subsystem ? Subsystem->FindEditorForAsset(const_cast<UVA_GraphAsset*>(&Asset), false) : nullptr;
		return Instance && Instance->GetEditorName() == FName(TEXT("VA_GraphAssetEditorApp")) ? static_cast<FVA_GraphAssetEditorApp*>(Instance) : nullptr;
	}

	void CloseEditors(UVA_GraphAsset& Asset)
	{
		if (UAssetEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr)
		{
			Subsystem->CloseAllEditorsForAsset(&Asset);
		}
	}

	// Start -> A -> End, written into the asset
	void FillAsset(UVA_GraphAsset& Asset)
	{
		UEdGraph* Graph = NewEditorGraph(Asset);
		Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
		UVA_EdGraphNode* A = AddNode<UVA_EdGraphNode>(*Graph, FVector2f(300.f, 0.f));
		UVA_EdGraphEndNode* End = AddNode<UVA_EdGraphEndNode>(*Graph, FVector2f(600.f, 0.f));
		A->GetComboNodeInfo()->NodeName = TEXT("A");
		Connect(GetOutputs(*FindStartNode(*Graph))[0], *A);
		Connect(GetOutputs(*A)[0], *End);
		FVA_GraphAssetEditorApp::WriteGraphToAsset(*Graph, Asset);
	}

	UVA_EdGraphNode* FindComboNode(const UEdGraph* Graph)
	{
		if (!Graph)
		{
			return nullptr;
		}

		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (UVA_EdGraphNode* ComboNode = Cast<UVA_EdGraphNode>(Node))
			{
				return ComboNode;
			}
		}
		return nullptr;
	}

	TEST_CLASS_WITH_FLAGS(Model, "VA.ComboSequencer.Editor", ComboTestFlags)
	{
		TStrongObjectPtr<UVA_GraphAsset> Asset;
		TStrongObjectPtr<UEdGraph> Graph;

		BEFORE_EACH()
		{
			Asset.Reset(NewTestAsset());
			Graph.Reset(NewEditorGraph(*Asset));
		}

		AFTER_EACH()
		{
			if (Asset)
			{
				CloseEditors(*Asset);
				UVA_ComboBreakpointSettings* Settings = UVA_ComboBreakpointSettings::Get();
				if (Settings->BreakpointMap.Remove(Asset->GetPathName()) > 0)
				{
					Settings->SaveConfig();
				}
				Asset->ClearFlags(RF_Standalone);
			}
			ResetUndoBuffer();
		}

		TEST_METHOD(DefaultStartNode)
		{
			Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
			int32 NumStartNodes = 0;
			for (const UEdGraphNode* Node : Graph->Nodes)
			{
				NumStartNodes += Cast<UVA_EdGraphStartNode>(Node) ? 1 : 0;
			}
			ASSERT_THAT(AreEqual(1, NumStartNodes));
			ASSERT_THAT(AreEqual(1, Graph->Nodes.Num()));
		}

		TEST_METHOD(PaletteActions)
		{
			FGraphContextMenuBuilder Builder(Graph.Get());
			Graph->GetSchema()->GetGraphContextActions(Builder);
			ASSERT_THAT(AreEqual(3, Builder.GetNumActions()));

			TSet<UClass*> NodeClasses;
			for (int32 ActionIndex = 0; ActionIndex < Builder.GetNumActions(); ++ActionIndex)
			{
				// The schema only adds this action type
				const FVA_EdGraphSchemaAction_NewNode* Action = static_cast<const FVA_EdGraphSchemaAction_NewNode*>(Builder.GetSchemaAction(ActionIndex).Get());
				NodeClasses.Add(Action ? Action->NodeClass.Get() : nullptr);
			}
			ASSERT_THAT(IsTrue(NodeClasses.Num() == 3 && NodeClasses.Contains(UVA_EdGraphNode::StaticClass())
							   && NodeClasses.Contains(UVA_EdGraphEndNode::StaticClass()) && NodeClasses.Contains(UVA_EdGraphTransitionNode::StaticClass())));
		}

		TEST_METHOD(ConnectionRules)
		{
			UVA_EdGraphNode* A = AddNode<UVA_EdGraphNode>(*Graph);
			UVA_EdGraphNode* B = AddNode<UVA_EdGraphNode>(*Graph);
			UVA_EdGraphEndNode* End = AddNode<UVA_EdGraphEndNode>(*Graph);
			ASSERT_THAT(IsTrue(A && B && End));
			const UEdGraphSchema* Schema = Graph->GetSchema();
			UEdGraphPin* OutA = GetOutputs(*A)[0];
			UEdGraphPin* OutB = GetOutputs(*B)[0];

			ASSERT_THAT(IsTrue(Schema->CanCreateConnection(OutA, B->GetInputPin()).Response != CONNECT_RESPONSE_DISALLOW, TEXT("output to input")));
			ASSERT_THAT(IsTrue(Schema->CanCreateConnection(A->GetInputPin(), B->GetInputPin()).Response == CONNECT_RESPONSE_DISALLOW, TEXT("two inputs")));
			ASSERT_THAT(IsTrue(Schema->CanCreateConnection(OutA, OutB).Response == CONNECT_RESPONSE_DISALLOW, TEXT("two outputs")));
			ASSERT_THAT(IsTrue(Schema->CanCreateConnection(OutA, A->GetInputPin()).Response != CONNECT_RESPONSE_DISALLOW, TEXT("a self link")));

			ASSERT_THAT(IsTrue(Connect(OutA, *B)));
			ASSERT_THAT(IsTrue(Connect(OutA, *End)));
			ASSERT_THAT(IsTrue(OutA->LinkedTo.Num() == 1 && GetLinkedNode(OutA) == End, TEXT("a second link from an output replaces the first")));

			ASSERT_THAT(IsTrue(Connect(OutB, *End)));
			ASSERT_THAT(AreEqual(2, End->GetInputPin()->LinkedTo.Num(), TEXT("an input keeps several links")));
		}

		TEST_METHOD(NodeInfoClasses)
		{
			UVA_EdGraphNode* Combo = AddNode<UVA_EdGraphNode>(*Graph);
			UVA_EdGraphEndNode* End = AddNode<UVA_EdGraphEndNode>(*Graph);
			UVA_EdGraphTransitionNode* Transition = AddNode<UVA_EdGraphTransitionNode>(*Graph);
			ASSERT_THAT(IsTrue(Combo && End && Transition));

			ASSERT_THAT(IsTrue(Cast<UVA_GraphNodeInfo>(Combo->GetNodeInfo()) != nullptr, TEXT("combo")));
			ASSERT_THAT(IsTrue(Cast<UVA_GraphEndNodeInfo>(End->GetNodeInfo()) != nullptr, TEXT("end")));
			ASSERT_THAT(IsTrue(Cast<UVA_GraphTransitionNodeInfo>(Transition->GetNodeInfo()) != nullptr, TEXT("transition")));
			for (const UVA_EdGraphNodeBase* Node : TArray<const UVA_EdGraphNodeBase*>({Combo, End, Transition}))
			{
				ASSERT_THAT(IsTrue(Node->GetNodeInfo()->NodeGuid.IsValid(), Node->GetClass()->GetName()));
			}
		}

		TEST_METHOD(PinsFollowTransitions)
		{
			UVA_EdGraphNode* Node = AddNode<UVA_EdGraphNode>(*Graph);
			ASSERT_THAT(IsNotNull(Node));
			UVA_GraphNodeInfo* Info = Node->GetComboNodeInfo();
			ASSERT_THAT(AreEqual(1, GetOutputs(*Node).Num(), TEXT("a placed combo node has one transition")));

			Node->AddTransition();
			ASSERT_THAT(AreEqual(2, GetOutputs(*Node).Num(), TEXT("AddTransition adds an output")));
			Node->AddTransition();
			ASSERT_THAT(AreEqual(FString(), CheckRuleIds(*Node)));

			UVA_EdGraphEndNode* Targets[3] = {AddNode<UVA_EdGraphEndNode>(*Graph), AddNode<UVA_EdGraphEndNode>(*Graph), AddNode<UVA_EdGraphEndNode>(*Graph)};
			for (int32 Index = 0; Index < 3; ++Index)
			{
				ASSERT_THAT(IsTrue(Connect(GetOutputs(*Node)[Index], *Targets[Index])));
			}

			const auto LinkedAt = [Node](int32 OutputIndex)
			{
				return GetLinkedNode(GetOutputs(*Node)[OutputIndex]);
			};
			const auto Notify = [Node](EPropertyChangeType::Type ChangeType)
			{
				FPropertyChangedEvent Event(GetTransitionsProperty(), ChangeType);
				Node->OnPropertiesChanged(Event);
			};

			// Remove rule 1 of 3: rules 0 and 2 keep their links on Out0 and Out1
			Info->Transitions.RemoveAt(1);
			Notify(EPropertyChangeType::ArrayRemove);
			ASSERT_THAT(AreEqual(FString(), CheckRuleIds(*Node), TEXT("after remove")));
			ASSERT_THAT(IsTrue(GetOutputs(*Node).Num() == 2 && LinkedAt(0) == Targets[0] && LinkedAt(1) == Targets[2], TEXT("remove keeps the links")));

			// Insert at 0 shifts the links right
			Info->Transitions.Insert(FVA_NodeTransitionRule(), 0);
			Notify(EPropertyChangeType::ArrayAdd);
			ASSERT_THAT(AreEqual(FString(), CheckRuleIds(*Node), TEXT("after insert")));
			ASSERT_THAT(IsTrue(LinkedAt(0) == nullptr && LinkedAt(1) == Targets[0] && LinkedAt(2) == Targets[2], TEXT("insert shifts the links")));

			// Move rule 2 to index 0 in one transaction
			{
				const FScopedTransaction Transaction(FText::FromString(TEXT("Move rule")));
				Node->Modify();
				Info->Modify();
				const FVA_NodeTransitionRule Moved = Info->Transitions[2];
				Info->Transitions.RemoveAt(2);
				Info->Transitions.Insert(Moved, 0);
				Notify(EPropertyChangeType::ArrayMove);
			}
			ASSERT_THAT(AreEqual(FString(), CheckRuleIds(*Node), TEXT("after move")));
			ASSERT_THAT(IsTrue(LinkedAt(0) == Targets[2] && LinkedAt(1) == nullptr && LinkedAt(2) == Targets[0], TEXT("move keeps each rule's link")));

			// Undo restores the pin order and links from before the move
			ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
			ASSERT_THAT(AreEqual(FString(), CheckRuleIds(*Node), TEXT("after undo")));
			ASSERT_THAT(IsTrue(LinkedAt(0) == nullptr && LinkedAt(1) == Targets[0] && LinkedAt(2) == Targets[2], TEXT("undo restores the links")));

			// Duplicate rule 1: UE inserts the copy before the original, so index 1 keeps the link and index 2 gets a new id and no link
			const FGuid DuplicatedId = Info->Transitions[1].EditorId;
			const FVA_NodeTransitionRule Copy = Info->Transitions[1];
			Info->Transitions.Insert(Copy, 1);
			Notify(EPropertyChangeType::Duplicate);
			ASSERT_THAT(AreEqual(FString(), CheckRuleIds(*Node), TEXT("after duplicate")));
			ASSERT_THAT(IsTrue(Info->Transitions[1].EditorId == DuplicatedId && Info->Transitions[2].EditorId != DuplicatedId));
			ASSERT_THAT(IsTrue(LinkedAt(1) == Targets[0] && LinkedAt(2) == nullptr, TEXT("duplicate links")));

			UVA_EdGraphStartNode* StartNode = AddNode<UVA_EdGraphStartNode>(*Graph);
			ASSERT_THAT(IsTrue(StartNode && !StartNode->CanUserDeleteNode(), TEXT("Start cannot be deleted")));
		}

		TEST_METHOD(RoundTrip)
		{
			UAnimMontage* Montage = VA_ComboTests::LoadMontage(TEXT("AM_VA_Test_A"));
			UInputAction* Attack = LoadObject<UInputAction>(nullptr, TEXT("/VA_ComboSequencerTests/Generated/IA_VA_TestAttack.IA_VA_TestAttack"));
			ASSERT_THAT(IsTrue(Montage && Attack));

			Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
			UVA_EdGraphStartNode* Start = FindStartNode(*Graph);
			UVA_EdGraphNode* A = AddNode<UVA_EdGraphNode>(*Graph, FVector2f(300.f, 0.f));
			UVA_EdGraphNode* B = AddNode<UVA_EdGraphNode>(*Graph, FVector2f(600.f, -150.f));
			UVA_EdGraphTransitionNode* H = AddNode<UVA_EdGraphTransitionNode>(*Graph, FVector2f(600.f, 150.f));
			UVA_EdGraphEndNode* End = AddNode<UVA_EdGraphEndNode>(*Graph, FVector2f(900.f, 0.f));
			ASSERT_THAT(IsTrue(Start && A && B && H && End));

			UVA_GraphNodeInfo* InfoA = A->GetComboNodeInfo();
			InfoA->NodeName = TEXT("A");
			InfoA->Montage = Montage;
			InfoA->Speed = 1.5f;
			A->AddTransition();
			FVA_NodeTransitionRule& Rule0 = InfoA->Transitions[0];
			Rule0.InputAction = Attack;
			Rule0.bTransitionInterrupts = true;
			Rule0.bInterruptRequiresTransitionWindow = false;
			Rule0.GameplayEvent = VA_ComboSequencerTestTags::Event;
			InfoA->Transitions[1].OwnerMustHaveTags.AddTag(VA_ComboSequencerTestTags::State_Allowed);

			UVA_GraphTransitionNodeInfo* InfoH = Cast<UVA_GraphTransitionNodeInfo>(H->GetNodeInfo());
			InfoH->TransitionType = EVA_TransitionNodeType::NamedNode;
			InfoH->TargetNodeGuid = B->GetNodeInfo()->NodeGuid;

			ASSERT_THAT(IsTrue(Connect(GetOutputs(*Start)[0], *A)));
			ASSERT_THAT(IsTrue(Connect(GetOutputs(*A)[0], *B)));
			ASSERT_THAT(IsTrue(Connect(GetOutputs(*A)[1], *H)));
			ASSERT_THAT(IsTrue(Connect(GetOutputs(*B)[0], *End)));

			FVA_GraphAssetEditorApp::WriteGraphToAsset(*Graph, *Asset);
			UEdGraph* Rebuilt = NewEditorGraph(*Asset);
			FVA_GraphAssetEditorApp::BuildGraphFromAsset(*Asset, *Rebuilt);

			ASSERT_THAT(AreEqual(Graph->Nodes.Num(), Rebuilt->Nodes.Num()));
			for (int32 NodeIndex = 0; NodeIndex < Graph->Nodes.Num(); ++NodeIndex)
			{
				const UVA_EdGraphNodeBase* Original = Cast<UVA_EdGraphNodeBase>(Graph->Nodes[NodeIndex]);
				const UVA_EdGraphNodeBase* Copy = Cast<UVA_EdGraphNodeBase>(Rebuilt->Nodes[NodeIndex]);
				const FString Context = FString::Printf(TEXT("node %d"), NodeIndex);
				ASSERT_THAT(IsTrue(Original && Copy && Original->GetClass() == Copy->GetClass(), Context + TEXT(" type")));
				ASSERT_THAT(IsTrue(Original->NodePosX == Copy->NodePosX && Original->NodePosY == Copy->NodePosY, Context + TEXT(" position")));

				const TArray<UEdGraphPin*> OriginalOutputs = GetOutputs(*Original);
				const TArray<UEdGraphPin*> CopyOutputs = GetOutputs(*Copy);
				ASSERT_THAT(AreEqual(OriginalOutputs.Num(), CopyOutputs.Num(), Context + TEXT(" outputs")));
				for (int32 OutputIndex = 0; OutputIndex < OriginalOutputs.Num(); ++OutputIndex)
				{
					const int32 OriginalTarget = Graph->Nodes.IndexOfByKey(GetLinkedNode(OriginalOutputs[OutputIndex]));
					const int32 CopyTarget = Rebuilt->Nodes.IndexOfByKey(GetLinkedNode(CopyOutputs[OutputIndex]));
					ASSERT_THAT(AreEqual(OriginalTarget, CopyTarget, Context + FString::Printf(TEXT(" output %d link"), OutputIndex)));
				}

				const UVA_GraphNodeInfo* OriginalInfo = Cast<UVA_GraphNodeInfo>(Original->GetNodeInfo());
				const UVA_GraphNodeInfo* CopyInfo = Cast<UVA_GraphNodeInfo>(Copy->GetNodeInfo());
				if (!OriginalInfo)
				{
					continue;
				}
				ASSERT_THAT(IsTrue(CopyInfo && CopyInfo->Montage == OriginalInfo->Montage && CopyInfo->Speed == OriginalInfo->Speed
									   && CopyInfo->NodeGuid == OriginalInfo->NodeGuid && CopyInfo->Transitions.Num() == OriginalInfo->Transitions.Num(),
					Context + TEXT(" node info")));
				for (int32 RuleIndex = 0; RuleIndex < OriginalInfo->Transitions.Num(); ++RuleIndex)
				{
					const FVA_NodeTransitionRule& OriginalRule = OriginalInfo->Transitions[RuleIndex];
					const FVA_NodeTransitionRule& CopyRule = CopyInfo->Transitions[RuleIndex];
					ASSERT_THAT(IsTrue(CopyRule.InputAction == OriginalRule.InputAction && CopyRule.GameplayEvent == OriginalRule.GameplayEvent
										   && CopyRule.bTransitionInterrupts == OriginalRule.bTransitionInterrupts
										   && CopyRule.bInterruptRequiresTransitionWindow == OriginalRule.bInterruptRequiresTransitionWindow
										   && CopyRule.OwnerMustHaveTags == OriginalRule.OwnerMustHaveTags && CopyRule.EditorId == OriginalRule.EditorId,
						Context + FString::Printf(TEXT(" rule %d"), RuleIndex)));
				}
			}

			const int32 HIndex = Graph->Nodes.IndexOfByKey(H);
			const int32 BIndex = Graph->Nodes.IndexOfByKey(B);
			ASSERT_THAT(AreEqual(BIndex, Asset->GetOutputTarget(HIndex, 0), TEXT("the transition node's output 0 is B")));
		}

		TEST_METHOD(UndoRedo)
		{
			ResetUndoBuffer();
			Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
			UVA_EdGraphStartNode* Start = FindStartNode(*Graph);
			const int32 NumBefore = Graph->Nodes.Num();

			UVA_EdGraphNode* Node = AddNode<UVA_EdGraphNode>(*Graph);
			ASSERT_THAT(IsTrue(Node && Graph->Nodes.Num() == NumBefore + 1));
			ASSERT_THAT(IsTrue(GEditor->UndoTransaction() && Graph->Nodes.Num() == NumBefore, TEXT("undo add")));
			ASSERT_THAT(IsTrue(GEditor->RedoTransaction() && Graph->Nodes.Contains(Node), TEXT("redo add")));

			UEdGraphPin* StartOutput = GetOutputs(*Start)[0];
			{
				const FScopedTransaction Transaction(FText::FromString(TEXT("Connect")));
				ASSERT_THAT(IsTrue(Connect(StartOutput, *Node)));
			}
			ASSERT_THAT(IsTrue(GEditor->UndoTransaction() && StartOutput->LinkedTo.IsEmpty(), TEXT("undo connect")));
			ASSERT_THAT(IsTrue(GEditor->RedoTransaction() && GetLinkedNode(StartOutput) == Node, TEXT("redo connect")));

			UVA_GraphNodeInfo* Info = Node->GetComboNodeInfo();
			{
				const FScopedTransaction Transaction(FText::FromString(TEXT("Edit")));
				Info->Modify();
				Info->Speed = 2.f;
			}
			ASSERT_THAT(IsTrue(GEditor->UndoTransaction() && Info->Speed == 1.f, TEXT("undo edit")));
			ASSERT_THAT(IsTrue(GEditor->RedoTransaction() && Info->Speed == 2.f, TEXT("redo edit")));

			{
				const FScopedTransaction Transaction(FText::FromString(TEXT("Delete")));
				Graph->Modify();
				Node->Modify();
				Node->DestroyNode();
			}
			ASSERT_THAT(IsTrue(!Graph->Nodes.Contains(Node), TEXT("delete")));
			ASSERT_THAT(IsTrue(GEditor->UndoTransaction() && Graph->Nodes.Contains(Node) && GetLinkedNode(StartOutput) == Node, TEXT("undo delete")));
			ASSERT_THAT(IsTrue(GEditor->RedoTransaction() && !Graph->Nodes.Contains(Node), TEXT("redo delete")));
		}

		TEST_METHOD(CopyPaste)
		{
			UVA_EdGraphNode* Combo = AddNode<UVA_EdGraphNode>(*Graph);
			UVA_EdGraphEndNode* End = AddNode<UVA_EdGraphEndNode>(*Graph);
			ASSERT_THAT(IsTrue(Combo && End));
			Combo->bHasBreakpoint = true;

			FString ExportedText;
			FEdGraphUtilities::ExportNodesToText(TSet<UObject*>({Combo, End}), ExportedText);
			TSet<UEdGraphNode*> Pasted;
			FEdGraphUtilities::ImportNodesFromText(Graph.Get(), ExportedText, Pasted);
			ASSERT_THAT(AreEqual(2, Pasted.Num()));

			const TArray<const UVA_EdGraphNodeBase*> Originals({Combo, End});
			for (const UEdGraphNode* PastedNode : Pasted)
			{
				const UVA_EdGraphNodeBase* Copy = Cast<UVA_EdGraphNodeBase>(PastedNode);
				ASSERT_THAT(IsNotNull(Copy));
				const UVA_EdGraphNodeBase* const* Original =
					Originals.FindByPredicate([Copy](const UVA_EdGraphNodeBase* Node) { return Node->GetClass() == Copy->GetClass(); });
				ASSERT_THAT(IsNotNull(Original));
				ASSERT_THAT(IsTrue(Copy->NodeGuid != (*Original)->NodeGuid, TEXT("a new editor guid")));
				ASSERT_THAT(IsTrue(Copy->GetNodeInfo() && Copy->GetNodeInfo() != (*Original)->GetNodeInfo(), TEXT("its own node info")));
				ASSERT_THAT(IsTrue(Copy->GetNodeInfo()->NodeGuid != (*Original)->GetNodeInfo()->NodeGuid, TEXT("a new node info guid")));
				ASSERT_THAT(IsFalse(Copy->bHasBreakpoint, TEXT("no breakpoint")));
			}
		}

		TEST_METHOD(Breakpoints)
		{
			FillAsset(*Asset);

			FVA_GraphAssetEditorApp* App = OpenEditor(*Asset);
			ASSERT_THAT(IsNotNull(App, TEXT("the asset editor opens")));
			UVA_EdGraphNode* Node = FindComboNode(App->GetWorkingGraph());
			ASSERT_THAT(IsNotNull(Node));
			const FGuid NodeGuid = Node->GetNodeInfo()->NodeGuid;

			// Toggle stores the node info guid under the asset path and saves the config
			Node->ToggleBreakpoint();
			UVA_ComboBreakpointSettings* Settings = UVA_ComboBreakpointSettings::Get();
			const FVA_BreakpointRecords* Records = Settings->BreakpointMap.Find(Asset->GetPathName());
			ASSERT_THAT(IsTrue(Node->bHasBreakpoint && Records && Records->NodeGuids.Contains(NodeGuid), TEXT("stored under the asset path")));
			UVA_ComboBreakpointSettings* Reloaded = NewObject<UVA_ComboBreakpointSettings>();
			Reloaded->LoadConfig();
			const FVA_BreakpointRecords* SavedRecords = Reloaded->BreakpointMap.Find(Asset->GetPathName());
			ASSERT_THAT(IsTrue(SavedRecords && SavedRecords->NodeGuids.Contains(NodeGuid), TEXT("saved to the config")));

			// Reopening the editor shows the breakpoint
			CloseEditors(*Asset);
			App = OpenEditor(*Asset);
			ASSERT_THAT(IsNotNull(App, TEXT("the asset editor reopens")));
			Node = FindComboNode(App->GetWorkingGraph());
			ASSERT_THAT(IsTrue(Node && Node->bHasBreakpoint, TEXT("the reopened node shows the breakpoint")));

			// Deleting the node through the editor's Delete command removes it
			ASSERT_THAT(IsTrue(App->GetWorkingGraphUi().IsValid()));
			App->GetWorkingGraphUi()->SetNodeSelection(Node, true);
			ASSERT_THAT(IsTrue(App->GetGraphEditorCommands()->ExecuteAction(FGenericCommands::Get().Delete.ToSharedRef())));
			ASSERT_THAT(IsFalse(Settings->HasBreakpoint(*Asset, NodeGuid), TEXT("deleting the node removes the breakpoint")));

			// A guid of no node in the asset is stale
			const FGuid StaleGuid = FGuid::NewGuid();
			Settings->ToggleBreakpoint(*Asset, StaleGuid);
			ASSERT_THAT(IsTrue(Settings->HasBreakpoint(*Asset, StaleGuid)));
			Settings->RemoveStaleBreakpoints(*Asset);
			ASSERT_THAT(IsFalse(Settings->HasBreakpoint(*Asset, StaleGuid), TEXT("RemoveStaleBreakpoints drops it")));
		}
	};

	// The editor node whose node info has NodeGuid shows as the current debug node
	bool IsHighlighted(const UVA_GraphAsset& Asset, const FGuid& NodeGuid)
	{
		const FVA_GraphAssetEditorApp* App = FindEditor(Asset);
		const UEdGraph* Graph = App ? App->GetWorkingGraph() : nullptr;
		return Graph
			&& Graph->Nodes.ContainsByPredicate(
				[&NodeGuid](const UEdGraphNode* Node)
				{
					const UVA_EdGraphNodeBase* EdNode = Cast<UVA_EdGraphNodeBase>(Node);
					return EdNode && EdNode->bDebugIsCurrentNode && EdNode->GetNodeInfo() && EdNode->GetNodeInfo()->NodeGuid == NodeGuid;
				});
	}

	bool HasTextBlock(const TSharedRef<SWidget>& Widget, const FString& Text)
	{
		if (Widget->GetType() == FName(TEXT("STextBlock")) && StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString().Contains(Text))
		{
			return true;
		}

		FChildren* Children = Widget->GetChildren();
		for (int32 ChildIndex = 0; Children && ChildIndex < Children->Num(); ++ChildIndex)
		{
			if (HasTextBlock(Children->GetChildAt(ChildIndex), Text))
			{
				return true;
			}
		}
		return false;
	}

	TEST_CLASS_WITH_FLAGS(Toolkit, "VA.ComboSequencer.Editor", ComboTestFlags)
	{
		TStrongObjectPtr<UVA_GraphAsset> Asset;

		// PIEDebug's generated asset, its breakpoint and its PIE pause count
		TWeakObjectPtr<UVA_GraphAsset> DebugAsset;
		FGuid DebugBreakpointGuid;
		FDelegateHandle PausePIEHandle;
		int32 NumPauses = 0;
		TUniquePtr<FComboInputActions> InputActions;

		AFTER_EACH()
		{
			if (Asset)
			{
				CloseEditors(*Asset);
				Asset->ClearFlags(RF_Standalone);
			}

			if (UVA_GraphAsset* Generated = DebugAsset.Get())
			{
				CloseEditors(*Generated);
				UVA_ComboBreakpointSettings* Settings = UVA_ComboBreakpointSettings::Get();
				if (Settings->HasBreakpoint(*Generated, DebugBreakpointGuid))
				{
					Settings->ToggleBreakpoint(*Generated, DebugBreakpointGuid);
				}
			}
			FEditorDelegates::PausePIE.Remove(PausePIEHandle);
			ResetUndoBuffer();
		}

		TEST_METHOD(FactoryAndOpen)
		{
			UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/VA_ComboSequencerTests/CG_Factory_%s"), *FGuid::NewGuid().ToString()));
			UVA_GraphAssetFactory* Factory = NewObject<UVA_GraphAssetFactory>();
			UObject* Created = Factory->FactoryCreateNew(
				UVA_GraphAsset::StaticClass(), Package, TEXT("CG_Factory"), RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn);
			ASSERT_THAT(IsTrue(Created && Created->IsA<UVA_GraphAsset>(), TEXT("the factory creates a combo asset")));
			Asset.Reset(CastChecked<UVA_GraphAsset>(Created));

			FVA_GraphAssetEditorApp* App = OpenEditor(*Asset);
			ASSERT_THAT(IsNotNull(App, TEXT("OpenEditorForAsset gives FVA_GraphAssetEditorApp")));
			const TSharedPtr<FTabManager> TabManager = App->GetTabManager();
			ASSERT_THAT(IsTrue(TabManager && TabManager->FindExistingLiveTab(FTabId(FVA_GraphAssetPrimaryTabFactory::TabId)).IsValid(), TEXT("graph tab")));
			ASSERT_THAT(IsTrue(TabManager->FindExistingLiveTab(FTabId(FVA_GraphAssetPropertiesTabFactory::TabId)).IsValid(), TEXT("properties tab")));
			ASSERT_THAT(IsTrue(TabManager->FindExistingLiveTab(FTabId(FVA_GraphAssetFrameDataTabFactory::TabId)).IsValid(), TEXT("frame data tab")));

			ASSERT_THAT(IsTrue(UVA_ComboComponent::OnDebugNodeChanged.IsBoundToObject(App) && FEditorDelegates::EndPIE.IsBoundToObject(App)));
			CloseEditors(*Asset);
			ASSERT_THAT(IsFalse(UVA_ComboComponent::OnDebugNodeChanged.IsBoundToObject(App), TEXT("closing unbinds the debug delegate")));
			ASSERT_THAT(IsFalse(FEditorDelegates::EndPIE.IsBoundToObject(App), TEXT("closing unbinds the PIE delegate")));

			// The session's start, its combo nodes and its end reach no delegate of the closed editor
			StartStandalonePIE(TestCommandBuilder, AVA_ComboTestGameMode::StaticClass());
			TestCommandBuilder
				.Then(TEXT("Run a combo"),
					[this]()
					{
						AVA_ComboTestCharacter* Pawn = GetLocalCharacter(GetPIEWorld());
						ASSERT_THAT(IsTrue(Pawn && Pawn->GetComboComponent()->TryStartGraph(LoadGraph(TEXT("CG_VA_Basic")))));
						GEditor->RequestEndPlayMap();
					})
				.Until(TEXT("PIE ends"), []() { return GetPIEWorld() == nullptr; }, FTimespan::FromSeconds(30.0));
		}

		TEST_METHOD(SelectionShowsNodeInfo)
		{
			Asset.Reset(NewTestAsset());
			FillAsset(*Asset);
			FVA_GraphAssetEditorApp* App = OpenEditor(*Asset);
			ASSERT_THAT(IsNotNull(App));
			UVA_EdGraphNode* Node = FindComboNode(App->GetWorkingGraph());
			ASSERT_THAT(IsTrue(Node && App->GetWorkingGraphUi().IsValid() && App->GetSelectedNodeDetailView().IsValid()));

			App->GetWorkingGraphUi()->SetNodeSelection(Node, true);
			const TArray<TWeakObjectPtr<UObject>>& Selected = App->GetSelectedNodeDetailView()->GetSelectedObjects();
			ASSERT_THAT(IsTrue(Selected.Num() == 1 && Selected[0].Get() == Node->GetNodeInfo(), TEXT("the details view shows the node info")));
		}

		TEST_METHOD(PreSaveWritesGraph)
		{
			Asset.Reset(NewTestAsset());
			FillAsset(*Asset);
			const int32 NumNodesBefore = Asset->Nodes.Num();
			FVA_GraphAssetEditorApp* App = OpenEditor(*Asset);
			ASSERT_THAT(IsNotNull(App));

			ASSERT_THAT(IsNotNull(AddNode<UVA_EdGraphNode>(*App->GetWorkingGraph(), FVector2f(300.f, 300.f))));
			ASSERT_THAT(AreEqual(NumNodesBefore, Asset->Nodes.Num(), TEXT("the edit is only in the editor graph")));

			FObjectSaveContextData SaveContextData;
			FObjectPreSaveContext PreSaveContext(SaveContextData);
			Asset->PreSave(PreSaveContext);
			ASSERT_THAT(AreEqual(NumNodesBefore + 1, Asset->Nodes.Num(), TEXT("PreSave writes the asset arrays")));
		}

		TEST_METHOD(Factories)
		{
			Asset.Reset(NewTestAsset());
			UEdGraph* Graph = NewEditorGraph(*Asset);
			Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
			UVA_EdGraphNode* Combo = AddNode<UVA_EdGraphNode>(*Graph);
			UVA_EdGraphEndNode* End = AddNode<UVA_EdGraphEndNode>(*Graph);
			UVA_EdGraphTransitionNode* Transition = AddNode<UVA_EdGraphTransitionNode>(*Graph);
			ASSERT_THAT(IsTrue(Combo && End && Transition));

			const TSharedPtr<SGraphNode> NodeWidget = FNodeFactory::CreateNodeWidget(Combo);
			ASSERT_THAT(IsTrue(NodeWidget && NodeWidget->GetType() == FName(TEXT("SVA_ComboGraphNode")), TEXT("the combo node widget")));

			TSet<FName> SubCategories;
			for (const UEdGraphNode* Node : Graph->Nodes)
			{
				for (UEdGraphPin* Pin : Node->Pins)
				{
					const TSharedPtr<SGraphPin> PinWidget = FNodeFactory::CreatePinWidget(Pin);
					ASSERT_THAT(IsTrue(PinWidget && PinWidget->GetType() == FName(TEXT("SVA_ComboGraphPin")), Pin->PinType.PinSubCategory.ToString()));
					SubCategories.Add(Pin->PinType.PinSubCategory);
				}
			}
			ASSERT_THAT(IsTrue(
				SubCategories.Contains(UVA_EdGraphNodeBase::ComboPinSubCategory) && SubCategories.Contains(UVA_EdGraphNodeBase::StartPinSubCategory)
					&& SubCategories.Contains(UVA_EdGraphNodeBase::EndPinSubCategory) && SubCategories.Contains(UVA_EdGraphNodeBase::TransitionPinSubCategory),
				TEXT("every pin subcategory was checked")));

			const ISlateStyle* Style = FSlateStyleRegistry::FindSlateStyle(TEXT("VA_ComboSequencerEditorStyle"));
			ASSERT_THAT(IsNotNull(Style));
			ASSERT_THAT(IsNotNull(Style->GetOptionalBrush(TEXT("ClassIcon.VA_GraphAsset"), nullptr, nullptr)));
			ASSERT_THAT(IsNotNull(Style->GetOptionalBrush(TEXT("ClassThumbnail.VA_GraphAsset"), nullptr, nullptr)));
		}

		TEST_METHOD(PIEDebug)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			const FGuid GuidA = Basic->GetNodeGuid(FindNode(*Basic, TEXT("A")));
			const FGuid GuidB = Basic->GetNodeGuid(FindNode(*Basic, TEXT("B")));
			UVA_ComboBreakpointSettings* Settings = UVA_ComboBreakpointSettings::Get();
			ASSERT_THAT(IsFalse(Settings->HasBreakpoint(*Basic, GuidB), TEXT("no breakpoint on B from an earlier run")));

			DebugAsset = Basic;
			DebugBreakpointGuid = GuidB;
			Settings->ToggleBreakpoint(*Basic, GuidB);
			ASSERT_THAT(IsNotNull(OpenEditor(*Basic)));
			PausePIEHandle = FEditorDelegates::PausePIE.AddLambda([this](bool) { ++NumPauses; });

			StartStandalonePIE(TestCommandBuilder, AVA_ComboTestGameMode::StaticClass());
			TestCommandBuilder
				.Then(
					[this, Basic]()
					{
						FVA_GraphAssetEditorApp* App = FindEditor(*Basic);
						AVA_ComboTestCharacter* Pawn = GetLocalCharacter(GetPIEWorld());
						ASSERT_THAT(IsTrue(App && Pawn));
						const FString Label = FString::Printf(TEXT("%s (Standalone)"), *Pawn->GetActorNameOrLabel());
						ASSERT_THAT(
							IsTrue(HasTextBlock(App->GenerateDebugTargetMenu(), Label), FString::Printf(TEXT("the debug-target menu lists %s"), *Label)));

						InputActions = MakeUnique<FComboInputActions>(Pawn);
						InputActions->PressAttack();
					})
				.Until(TEXT("the editor highlights A"), [Basic, GuidA]() { return IsHighlighted(*Basic, GuidA); })
				.Then([this]() { InputActions->PressAttack(); })
				.Until(TEXT("the breakpoint on B pauses PIE"), []() { return GetPIEWorld() && GetPIEWorld()->bDebugPauseExecution; })
				.Then(
					[this, Basic, GuidB]()
					{
						ASSERT_THAT(IsTrue(IsHighlighted(*Basic, GuidB), TEXT("the highlight follows the running node to B")));
						ASSERT_THAT(AreEqual(1, NumPauses, TEXT("the breakpoint pauses once")));
					})
				.Until(TEXT("a few paused frames"), [FramesLeft = 10]() mutable { return --FramesLeft <= 0; })
				.Then(
					[this]()
					{
						ASSERT_THAT(AreEqual(1, NumPauses, TEXT("the paused session does not pause again")));
						GEditor->RequestEndPlayMap();
					})
				.Until(TEXT("PIE ends"), []() { return GetPIEWorld() == nullptr; }, FTimespan::FromSeconds(30.0));
		}

		TEST_METHOD(CornerAndInstructionText)
		{
			Asset.Reset(NewTestAsset());
			FVA_GraphAssetEditorApp* App = OpenEditor(*Asset);
			ASSERT_THAT(IsTrue(App && App->GetWorkingGraphUi().IsValid()));
			const TSharedRef<SWidget> GraphEditor = App->GetWorkingGraphUi().ToSharedRef();

			ASSERT_THAT(IsTrue(HasTextBlock(GraphEditor, TEXT("COMBO GRAPH")), TEXT("corner text")));
			ASSERT_THAT(IsTrue(HasTextBlock(GraphEditor, TEXT("SIMULATING")), TEXT("PIE notify text")));
			ASSERT_THAT(
				IsTrue(HasTextBlock(GraphEditor, TEXT("Right-click to add a combo node")), TEXT("a graph with only its Start node shows the instruction")));

			ASSERT_THAT(IsNotNull(AddNode<UVA_EdGraphNode>(*App->GetWorkingGraph())));
			ASSERT_THAT(IsTrue(App->GetGraphAppearance().InstructionText.IsEmpty(), TEXT("a graph with a combo node has no instruction")));
		}

		TEST_METHOD(DebugCommands)
		{
			Asset.Reset(NewTestAsset());
			ASSERT_THAT(IsNotNull(OpenEditor(*Asset)));
			const FVA_ComboDebugCommands& Commands = FVA_ComboDebugCommands::Get();
			ASSERT_THAT(IsFalse(
				IsDebugCommandEnabled(Commands.Resume) || IsDebugCommandEnabled(Commands.AdvanceFrame) || IsDebugCommandEnabled(Commands.StepToNextNode),
				TEXT("no debug command is enabled without PIE")));

			StartStandalonePIE(TestCommandBuilder, AVA_ComboTestGameMode::StaticClass());
			TestCommandBuilder.Then(
				[this]()
				{
					const FVA_ComboDebugCommands& Commands = FVA_ComboDebugCommands::Get();
					ASSERT_THAT(IsFalse(IsPIEPaused()));
					ASSERT_THAT(IsTrue(IsDebugCommandEnabled(Commands.StepToNextNode), TEXT("Step to Next Node is enabled while PIE runs")));
					ASSERT_THAT(IsFalse(IsDebugCommandEnabled(Commands.Resume), TEXT("Resume needs a paused session")));
					ASSERT_THAT(IsFalse(IsDebugCommandEnabled(Commands.AdvanceFrame), TEXT("Advance One Frame needs a paused session")));

					FPlayWorldCommandCallbacks::PausePlaySession_Clicked();
					ASSERT_THAT(IsTrue(IsPIEPaused()));
					ASSERT_THAT(IsTrue(IsDebugCommandEnabled(Commands.Resume) && IsDebugCommandEnabled(Commands.AdvanceFrame)
										   && IsDebugCommandEnabled(Commands.StepToNextNode),
						TEXT("every debug command is enabled while PIE is paused")));
				});
		}

		TEST_METHOD(StepToNextNode)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			const FGuid GuidA = Basic->GetNodeGuid(FindNode(*Basic, TEXT("A")));
			const FGuid GuidB = Basic->GetNodeGuid(FindNode(*Basic, TEXT("B")));
			UVA_ComboBreakpointSettings* Settings = UVA_ComboBreakpointSettings::Get();
			ASSERT_THAT(IsFalse(Settings->HasBreakpoint(*Basic, GuidA), TEXT("no breakpoint on A from an earlier run")));

			DebugAsset = Basic;
			DebugBreakpointGuid = GuidA;
			Settings->ToggleBreakpoint(*Basic, GuidA);
			ASSERT_THAT(IsNotNull(OpenEditor(*Basic)));
			PausePIEHandle = FEditorDelegates::PausePIE.AddLambda([this](bool) { ++NumPauses; });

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
				.Until(TEXT("the breakpoint on A pauses PIE"), []() { return IsPIEPaused(); })
				.Then(
					[this, Basic, GuidA]()
					{
						ASSERT_THAT(IsTrue(IsHighlighted(*Basic, GuidA), TEXT("paused on A")));
						ASSERT_THAT(IsTrue(ExecuteDebugCommand(*Basic, FVA_ComboDebugCommands::Get().StepToNextNode)));
						ASSERT_THAT(IsFalse(IsPIEPaused(), TEXT("the step resumes")));

						// Before A's window, so B starts when the window opens
						InputActions->PressAttack();
					})
				.Until(TEXT("the step pauses PIE again"), []() { return IsPIEPaused(); })
				.Then(
					[this, Basic, GuidB]()
					{
						ASSERT_THAT(IsTrue(IsHighlighted(*Basic, GuidB), TEXT("the step pauses when B starts")));
						ASSERT_THAT(AreEqual(2, NumPauses, TEXT("the breakpoint and the step each pause once")));
						ASSERT_THAT(IsTrue(ExecuteDebugCommand(*Basic, FVA_ComboDebugCommands::Get().Resume)));
						ASSERT_THAT(IsFalse(IsPIEPaused(), TEXT("Resume clears the pause")));
						GEditor->RequestEndPlayMap();
					})
				.Until(TEXT("PIE ends"), []() { return GetPIEWorld() == nullptr; }, FTimespan::FromSeconds(30.0));
		}

		bool IsDebugCommandEnabled(const TSharedPtr<FUICommandInfo>& Command) const
		{
			const FVA_GraphAssetEditorApp* App = Asset ? FindEditor(*Asset) : nullptr;
			return App && App->GetToolkitCommands()->CanExecuteAction(Command.ToSharedRef());
		}

		static bool ExecuteDebugCommand(const UVA_GraphAsset& EditedAsset, const TSharedPtr<FUICommandInfo>& Command)
		{
			const FVA_GraphAssetEditorApp* App = FindEditor(EditedAsset);
			return App && App->GetToolkitCommands()->ExecuteAction(Command.ToSharedRef());
		}

		static bool IsPIEPaused()
		{
			return GetPIEWorld() && GetPIEWorld()->bDebugPauseExecution;
		}
	};

	UInputAction* LoadInputAction(const TCHAR* AssetName)
	{
		return LoadObject<UInputAction>(nullptr, *FString::Printf(TEXT("/VA_ComboSequencerTests/Generated/%s.%s"), AssetName, AssetName));
	}

	FVA_NodeTransitionRule MakeRule(UInputAction* Action, bool bWindowInterrupt)
	{
		FVA_NodeTransitionRule Rule;
		Rule.InputAction = Action;
		Rule.bTransitionInterrupts = bWindowInterrupt;
		Rule.bInterruptRequiresTransitionWindow = bWindowInterrupt;
		return Rule;
	}

	// A combo node named Name with Montage and Rules, with one output pin per rule
	UVA_EdGraphNode* AddComboNode(UEdGraph& Graph, const TCHAR* Name, UAnimMontage* Montage, TArray<FVA_NodeTransitionRule> Rules, float X)
	{
		UVA_EdGraphNode* Node = AddNode<UVA_EdGraphNode>(Graph, FVector2f(X, 0.f));
		UVA_GraphNodeInfo* Info = Node->GetComboNodeInfo();
		Info->NodeName = Name;
		Info->Montage = Montage;
		Info->Transitions = MoveTemp(Rules);
		Node->ReconstructNode();
		return Node;
	}

	UAnimMontage* CopyMontage(const UAnimMontage& Source)
	{
		return DuplicateObject(&Source, GetTransientPackage());
	}

	// A skeletal mesh on a new skeleton that no test montage fits
	USkeletalMesh* NewMeshOnOwnSkeleton()
	{
		USkeletalMesh* Mesh = NewObject<USkeletalMesh>(GetTransientPackage());
		Mesh->SetSkeleton(NewObject<USkeleton>(GetTransientPackage()));
		return Mesh;
	}

	bool HasIssue(const TArray<FVA_GraphIssue>& Issues, int32 NodeIndex, int32 RuleIndex, EVA_GraphIssueSeverity Severity, const TCHAR* Text = TEXT(""))
	{
		return Issues.ContainsByPredicate([=](const FVA_GraphIssue& Issue)
			{ return Issue.NodeIndex == NodeIndex && Issue.RuleIndex == RuleIndex && Issue.Severity == Severity && Issue.Message.ToString().Contains(Text); });
	}

	bool HasIssueText(const TArray<FVA_GraphIssue>& Issues, const TCHAR* Text)
	{
		return Issues.ContainsByPredicate([Text](const FVA_GraphIssue& Issue) { return Issue.Message.ToString().Contains(Text); });
	}

	// The template mannequin's anim blueprint, which has an idle and a DefaultSlot node
	UClass* LoadPreviewAnimClass()
	{
		return LoadObject<UClass>(nullptr, TEXT("/Game/Characters/Mannequins/Anims/Unarmed/ABP_Unarmed.ABP_Unarmed_C"));
	}

	// A rule of Action with HoldTime, which interrupts without a window when it has a hold time, else waits for the node end
	FVA_NodeTransitionRule MakeHold(UInputAction* Action, float HoldTime)
	{
		FVA_NodeTransitionRule Rule = MakeRule(Action);
		Rule.HoldTime = HoldTime;
		Rule.bTransitionInterrupts = HoldTime > 0.f;
		Rule.bInterruptRequiresTransitionWindow = false;
		return Rule;
	}

	TArray<TSharedRef<FTokenizedMessage>> GetComboGraphListing()
	{
		FMessageLogModule& MessageLogModule = FModuleManager::LoadModuleChecked<FMessageLogModule>(TEXT("MessageLog"));
		return MessageLogModule.GetLogListing(FVA_ComboGraphSaveChecks::LogName)->GetFilteredMessages();
	}

	const FNotificationButtonInfo* FindToastButton(const FVA_ComboGraphSaveChecks::FToastRecord& Toast, const TCHAR* Label)
	{
		return Toast.Buttons.FindByPredicate([Label](const FNotificationButtonInfo& Button) { return Button.Text.Get().ToString() == Label; });
	}

	TEST_CLASS_WITH_FLAGS(Validation, "VA.ComboSequencer.Editor", ComboTestFlags)
	{
		TStrongObjectPtr<UVA_GraphAsset> Asset;
		TStrongObjectPtr<UEdGraph> Graph;
		UVA_EdGraphStartNode* Start = nullptr;
		UVA_EdGraphEndNode* End = nullptr;
		UInputAction* Attack = nullptr;
		UInputAction* Alt = nullptr;
		UAnimMontage* MontageA = nullptr;
		UAnimMontage* MontageB = nullptr;

		BEFORE_EACH()
		{
			Asset.Reset(NewTestAsset());
			Graph.Reset(NewEditorGraph(*Asset));
			Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
			Start = FindStartNode(*Graph);
			End = AddNode<UVA_EdGraphEndNode>(*Graph, FVector2f(1200.f, 0.f));
			Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
			Alt = LoadInputAction(TEXT("IA_VA_TestAlt"));
			MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
			MontageB = LoadMontage(TEXT("AM_VA_Test_B"));
			ASSERT_THAT(IsTrue(Start && End && Attack && Alt && MontageA && MontageB));
		}

		AFTER_EACH()
		{
			if (Asset)
			{
				CloseEditors(*Asset);
				Asset->ClearFlags(RF_Standalone);
			}
			ResetUndoBuffer();
		}

		// Start to Node, and every output of Node to End
		void Wire(UVA_EdGraphNode & Node)
		{
			Connect(GetOutputs(*Start)[0], Node);
			for (UEdGraphPin* Output : GetOutputs(Node))
			{
				Connect(Output, *End);
			}
		}

		TArray<FVA_GraphIssue> Validate()
		{
			FVA_GraphAssetEditorApp::WriteGraphToAsset(*Graph, *Asset);
			TArray<FVA_GraphIssue> Issues;
			VA_GraphValidation::Validate(*Asset, Issues);
			return Issues;
		}

		// The flattened index, which follows the editor graph order
		int32 Index(const UVA_EdGraphNodeBase* Node) const
		{
			return Graph->Nodes.IndexOfByKey(Node);
		}

		TEST_METHOD(WindowRuleWithoutNotify)
		{
			UAnimMontage* NoWindow = CopyMontage(*MontageA);
			NoWindow->Notifies.Reset();
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), NoWindow, {MakeRule(Attack, true)});
			Wire(*A);
			ASSERT_THAT(
				IsTrue(HasIssue(Validate(), Index(A), 0, EVA_GraphIssueSeverity::Error, TEXT("TransitionWindow")), TEXT("the window rule never interrupts")));

			A->GetComboNodeInfo()->Montage = MontageA;
			ASSERT_THAT(AreEqual(0, VA_GraphValidation::CountErrors(Validate()), TEXT("a montage with a window notify")));
		}

		TEST_METHOD(TransitionNodeWithoutTarget)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {FVA_NodeTransitionRule()});
			UVA_EdGraphTransitionNode* Hop = AddNode<UVA_EdGraphTransitionNode>(*Graph, FVector2f(600.f, 0.f));
			Connect(GetOutputs(*Start)[0], *A);
			Connect(GetOutputs(*A)[0], *Hop);
			ASSERT_THAT(IsTrue(HasIssue(Validate(), Index(Hop), INDEX_NONE, EVA_GraphIssueSeverity::Error, TEXT("target node"))));

			Cast<UVA_GraphTransitionNodeInfo>(Hop->GetNodeInfo())->TargetNodeGuid = End->GetNodeInfo()->NodeGuid;
			ASSERT_THAT(AreEqual(0, VA_GraphValidation::CountErrors(Validate()), TEXT("a transition node with a target")));
		}

		// A transition node with a TargetGraph links to that graph: to the node its guid names, or without a guid to the graph's first node
		TEST_METHOD(LinkTargets)
		{
			UVA_GraphAsset* LinkTarget = LoadGraph(TEXT("CG_VA_LinkTarget"));
			UVA_GraphAsset* Unlinked = CopyGraph(TEXT("CG_VA_LinkTarget"));
			ASSERT_THAT(IsTrue(LinkTarget && Unlinked));
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {FVA_NodeTransitionRule()});
			UVA_EdGraphTransitionNode* Link = AddNode<UVA_EdGraphTransitionNode>(*Graph, FVector2f(600.f, 0.f));
			UVA_GraphTransitionNodeInfo* LinkInfo = Cast<UVA_GraphTransitionNodeInfo>(Link->GetNodeInfo());
			Connect(GetOutputs(*Start)[0], *A);
			Connect(GetOutputs(*A)[0], *Link);
			LinkInfo->TargetGraph = LinkTarget;
			ASSERT_THAT(AreEqual(0, VA_GraphValidation::CountErrors(Validate()), TEXT("a link to the first node")));

			LinkInfo->TargetNodeGuid = LinkTarget->GetNodeGuid(FindNode(*LinkTarget, TEXT("F2")));
			ASSERT_THAT(AreEqual(0, VA_GraphValidation::CountErrors(Validate()), TEXT("a link to F2")));

			LinkInfo->TargetNodeGuid = A->GetNodeInfo()->NodeGuid;
			ASSERT_THAT(IsTrue(HasIssue(Validate(), Index(Link), INDEX_NONE, EVA_GraphIssueSeverity::Error, TEXT("is not in CG_VA_LinkTarget")),
				TEXT("a guid of this graph")));

			// The first node of a graph whose Start has no link
			Unlinked->OutputTargets[Unlinked->Nodes[Unlinked->StartNodeIndex].FirstOutput] = INDEX_NONE;
			LinkInfo->TargetGraph = Unlinked;
			LinkInfo->TargetNodeGuid = FGuid();
			ASSERT_THAT(IsTrue(HasIssue(Validate(), Index(Link), INDEX_NONE, EVA_GraphIssueSeverity::Error, TEXT("but Start in"))));
		}

		// Transition nodes and links that lead to each other never reach a node, so the combo stops
		TEST_METHOD(TransitionLoop)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {FVA_NodeTransitionRule()});
			UVA_EdGraphTransitionNode* First = AddNode<UVA_EdGraphTransitionNode>(*Graph, FVector2f(600.f, 0.f));
			UVA_EdGraphTransitionNode* Second = AddNode<UVA_EdGraphTransitionNode>(*Graph, FVector2f(900.f, 0.f));
			UVA_GraphTransitionNodeInfo* SecondInfo = Cast<UVA_GraphTransitionNodeInfo>(Second->GetNodeInfo());
			Connect(GetOutputs(*Start)[0], *A);
			Connect(GetOutputs(*A)[0], *First);
			Cast<UVA_GraphTransitionNodeInfo>(First->GetNodeInfo())->TargetNodeGuid = Second->GetNodeInfo()->NodeGuid;
			SecondInfo->TargetNodeGuid = First->GetNodeInfo()->NodeGuid;
			ASSERT_THAT(IsTrue(HasIssue(Validate(), Index(First), INDEX_NONE, EVA_GraphIssueSeverity::Error, TEXT("transition nodes and links loop")),
				TEXT("two transition nodes")));

			// A link to this graph enters it as a jump does
			SecondInfo->TargetGraph = Asset.Get();
			ASSERT_THAT(IsTrue(HasIssue(Validate(), Index(Second), INDEX_NONE, EVA_GraphIssueSeverity::Error, TEXT("transition nodes and links loop")),
				TEXT("a link to this graph")));

			SecondInfo->TargetNodeGuid = End->GetNodeInfo()->NodeGuid;
			ASSERT_THAT(AreEqual(0, VA_GraphValidation::CountErrors(Validate()), TEXT("a link to End of this graph")));
		}

		// A node that only links from other graphs enter has a way in. The asset registry lists the graphs that link to an asset.
		TEST_METHOD(LinkEntriesAreReachable)
		{
			IAssetRegistry::GetChecked().WaitForCompletion();
			UVA_GraphAsset* LinkTarget = LoadGraph(TEXT("CG_VA_LinkTarget"));
			UVA_GraphAsset* Copy = CopyGraph(TEXT("CG_VA_LinkTarget"));
			ASSERT_THAT(IsTrue(LinkTarget && Copy));

			TArray<FVA_GraphIssue> Issues;
			VA_GraphValidation::Validate(*LinkTarget, Issues);
			ASSERT_THAT(IsFalse(HasIssue(Issues, FindNode(*LinkTarget, TEXT("F2")), INDEX_NONE, EVA_GraphIssueSeverity::Warning, TEXT("No path from Start")),
				TEXT("CG_VA_Link enters F2")));

			Issues.Reset();
			VA_GraphValidation::Validate(*Copy, Issues);
			ASSERT_THAT(IsTrue(HasIssue(Issues, FindNode(*Copy, TEXT("F2")), INDEX_NONE, EVA_GraphIssueSeverity::Warning, TEXT("No path from Start")),
				TEXT("no graph links to the copy")));
		}

		// A rule's StartSection must be a section of the montage of the node it enters, also through a link to another graph
		TEST_METHOD(LinkStartSection)
		{
			UVA_GraphAsset* LinkTarget = LoadGraph(TEXT("CG_VA_LinkTarget"));
			ASSERT_THAT(IsNotNull(LinkTarget));
			FVA_NodeTransitionRule ToLink = MakeRule(Attack, true);
			ToLink.StartSection = TEXT("S2");
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {ToLink});
			UVA_EdGraphTransitionNode* Link = AddNode<UVA_EdGraphTransitionNode>(*Graph, FVector2f(600.f, 0.f));
			Cast<UVA_GraphTransitionNodeInfo>(Link->GetNodeInfo())->TargetGraph = LinkTarget;
			Connect(GetOutputs(*Start)[0], *A);
			Connect(GetOutputs(*A)[0], *Link);
			ASSERT_THAT(IsTrue(HasIssue(Validate(), Index(A), 0, EVA_GraphIssueSeverity::Error, TEXT("starts CG_VA_LinkTarget: F1 at section S2"))));
		}

		// A rule's StartSection must be a section of the montage of the node it enters
		TEST_METHOD(MissingStartSection)
		{
			FVA_NodeTransitionRule ToB = MakeRule(Attack, true);
			ToB.StartSection = TEXT("S2");
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {ToB});
			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), MontageB, {FVA_NodeTransitionRule()}, 600.f);
			Connect(GetOutputs(*Start)[0], *A);
			Connect(GetOutputs(*A)[0], *B);
			Connect(GetOutputs(*B)[0], *End);
			ASSERT_THAT(IsTrue(HasIssue(Validate(), Index(A), 0, EVA_GraphIssueSeverity::Error, TEXT("at section S2, which montage AM_VA_Test_B"))));

			B->GetComboNodeInfo()->Montage = LoadMontage(TEXT("AM_VA_Test_Sections"));
			ASSERT_THAT(AreEqual(0, VA_GraphValidation::CountErrors(Validate()), TEXT("a montage with the section")));
		}

		// A step through a transition node does not name its rule, so rules into one transition node that start the next node differently warn
		TEST_METHOD(TransitionNodeEntryDiffers)
		{
			FVA_NodeTransitionRule Fast = MakeRule(Alt, true);
			Fast.bOverrideBlendIn = true;
			Fast.BlendInTime = 0.05f;
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {MakeRule(Attack, true), Fast});
			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), MontageB, {FVA_NodeTransitionRule()}, 900.f);
			UVA_EdGraphTransitionNode* Hop = AddNode<UVA_EdGraphTransitionNode>(*Graph, FVector2f(600.f, 0.f));
			Cast<UVA_GraphTransitionNodeInfo>(Hop->GetNodeInfo())->TargetNodeGuid = B->GetNodeInfo()->NodeGuid;
			Connect(GetOutputs(*Start)[0], *A);
			Connect(GetOutputs(*A)[0], *Hop);
			Connect(GetOutputs(*A)[1], *Hop);
			Connect(GetOutputs(*B)[0], *End);
			ASSERT_THAT(IsTrue(HasIssue(Validate(), Index(A), 1, EVA_GraphIssueSeverity::Warning, TEXT("Transitions 1 and 2 both pass through"))));

			A->GetComboNodeInfo()->Transitions[1].bOverrideBlendIn = false;
			ASSERT_THAT(IsFalse(HasIssue(Validate(), Index(A), 1, EVA_GraphIssueSeverity::Warning, TEXT("both pass through")), TEXT("the same entry")));
		}

		TEST_METHOD(ShadowedRule)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {MakeRule(Attack), MakeRule(Attack)});
			Wire(*A);
			ASSERT_THAT(IsTrue(HasIssue(Validate(), Index(A), 1, EVA_GraphIssueSeverity::Error, TEXT("never taken"))));
		}

		TEST_METHOD(NoShadowingErrorWithEarlierCondition)
		{
			FVA_NodeTransitionRule Guarded = MakeRule(Attack);
			Guarded.OwnerMustHaveTags.AddTag(VA_ComboSequencerTestTags::State_Allowed);
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {Guarded, MakeRule(Attack)});
			Wire(*A);
			const TArray<FVA_GraphIssue> Issues = Validate();
			ASSERT_THAT(IsFalse(HasIssue(Issues, Index(A), 1, EVA_GraphIssueSeverity::Error) || HasIssue(Issues, Index(A), 1, EVA_GraphIssueSeverity::Warning),
				TEXT("a press takes rule 2 when rule 1's condition fails")));
		}

		// An earlier rule on the same input shadows a later one only when its direction and modifier hold wherever the later rule's do.
		// A: [1 Back, 2 Back relative to the target, 3 Back with IA_VA_TestAlt held, 4 Forward, 5 any direction, 6 Back].
		TEST_METHOD(ShadowingWithInputConditions)
		{
			FVA_NodeTransitionRule Back = MakeRule(Attack);
			Back.Direction = EVA_ComboInputDirection::Back;
			FVA_NodeTransitionRule TargetBack = Back;
			TargetBack.DirectionSpace = EVA_ComboDirectionSpace::Target;
			FVA_NodeTransitionRule BackHeld = Back;
			BackHeld.ModifierAction = Alt;
			FVA_NodeTransitionRule Forward = MakeRule(Attack);
			Forward.Direction = EVA_ComboInputDirection::Forward;
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {Back, TargetBack, BackHeld, Forward, MakeRule(Attack), Back});
			Wire(*A);
			const TArray<FVA_GraphIssue> Issues = Validate();
			const int32 IndexA = Index(A);
			ASSERT_THAT(IsFalse(HasIssue(Issues, IndexA, 1, EVA_GraphIssueSeverity::Error) || HasIssue(Issues, IndexA, 1, EVA_GraphIssueSeverity::Warning),
				TEXT("Back relative to the camera does not cover Back relative to the target")));
			ASSERT_THAT(IsTrue(HasIssue(Issues, IndexA, 2, EVA_GraphIssueSeverity::Error,
								   TEXT("Transition 3 is never taken. Transition 1 has the same input or event and no tag condition, and its direction")),
				TEXT("Back covers Back with the modifier held, for AI too, which holds no modifier")));
			ASSERT_THAT(IsFalse(HasIssue(Issues, IndexA, 3, EVA_GraphIssueSeverity::Error), TEXT("Back does not cover Forward")));
			ASSERT_THAT(IsFalse(HasIssue(Issues, IndexA, 4, EVA_GraphIssueSeverity::Error), TEXT("no earlier rule holds in every direction")));
			ASSERT_THAT(
				IsTrue(HasIssue(Issues, IndexA, 5, EVA_GraphIssueSeverity::Error, TEXT("Transition 6 is never taken")), TEXT("the same direction again")));
		}

		// Neutral is the same in both spaces. A rule without trigger shadows a later rule that waits for the node end when its direction covers
		// the later rule's. A: [1 Neutral, 2 Neutral relative to the target], B: [1 no trigger with Back, 2 alt press with Back, 3 alt press].
		TEST_METHOD(ShadowingWithNeutralAndAuto)
		{
			FVA_NodeTransitionRule Neutral = MakeRule(Attack);
			Neutral.Direction = EVA_ComboInputDirection::Neutral;
			FVA_NodeTransitionRule TargetNeutral = Neutral;
			TargetNeutral.DirectionSpace = EVA_ComboDirectionSpace::Target;
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {Neutral, TargetNeutral});
			FVA_NodeTransitionRule AutoBack;
			AutoBack.Direction = EVA_ComboInputDirection::Back;
			FVA_NodeTransitionRule AltBack = MakeRule(Alt);
			AltBack.Direction = EVA_ComboInputDirection::Back;
			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), MontageB, {AutoBack, AltBack, MakeRule(Alt)}, 600.f);
			Connect(GetOutputs(*Start)[0], *A);
			Connect(GetOutputs(*A)[0], *B);
			Connect(GetOutputs(*A)[1], *End);
			for (UEdGraphPin* Output : GetOutputs(*B))
			{
				Connect(Output, *End);
			}

			const TArray<FVA_GraphIssue> Issues = Validate();
			ASSERT_THAT(IsTrue(HasIssue(Issues, Index(A), 1, EVA_GraphIssueSeverity::Error, TEXT("Transition 2 is never taken. Transition 1 ")),
				TEXT("Neutral relative to the camera covers Neutral relative to the target")));
			ASSERT_THAT(IsTrue(HasIssue(Issues, Index(B), 1, EVA_GraphIssueSeverity::Error,
								   TEXT("Transition 2 is never taken. Transition 1 has no input, event or tag condition, and its direction and modifier hold")),
				TEXT("the rule without trigger is taken first at the node end")));
			ASSERT_THAT(IsFalse(HasIssue(Issues, Index(B), 2, EVA_GraphIssueSeverity::Error), TEXT("a press in any direction is not covered")));
		}

		// A step carries 8 held modifier bits, so the first rule with a ninth distinct modifier action is an error
		TEST_METHOD(TooManyModifierActions)
		{
			TArray<FVA_NodeTransitionRule> Rules;
			for (int32 Index = 0; Index <= UVA_GraphAsset::MaxModifierActions; ++Index)
			{
				FVA_NodeTransitionRule& Rule = Rules.Add_GetRef(MakeRule(Attack));
				Rule.ModifierAction = NewObject<UInputAction>(GetTransientPackage());
			}
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, Rules);
			Wire(*A);
			const TArray<FVA_GraphIssue> Issues = Validate();
			ASSERT_THAT(IsTrue(HasIssue(Issues, Index(A), UVA_GraphAsset::MaxModifierActions, EVA_GraphIssueSeverity::Error, TEXT("at most 8"))));
			ASSERT_THAT(IsFalse(HasIssueText(Issues, TEXT("never taken")), TEXT("different modifiers shadow nothing")));
			ASSERT_THAT(AreEqual(1, VA_GraphValidation::CountErrors(Issues), TEXT("only the ninth")));
		}

		TEST_METHOD(ModifierWithoutKey)
		{
			UInputMappingContext* AttackOnly = NewObject<UInputMappingContext>(GetTransientPackage());
			AttackOnly->MapKey(Attack, EKeys::J);
			FVA_NodeTransitionRule Held = MakeRule(Attack);
			Held.ModifierAction = Alt;
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {Held});
			Wire(*A);
			Asset->KeyDisplayMappingContext = AttackOnly;
			ASSERT_THAT(IsTrue(HasIssue(Validate(), Index(A), 0, EVA_GraphIssueSeverity::Warning, TEXT("modifier action IA_VA_TestAlt has no key"))));

			AttackOnly->MapKey(Alt, EKeys::K);
			ASSERT_THAT(IsFalse(HasIssueText(Validate(), TEXT("has no key")), TEXT("a mapped modifier")));
		}

		TEST_METHOD(ShadowingFollowsRuntimeMatching)
		{
			FVA_NodeTransitionRule Started = MakeRule(Attack);
			Started.TriggerEvent = ETriggerEvent::Started;
			FVA_NodeTransitionRule Interrupting = MakeRule(Attack);
			Interrupting.bTransitionInterrupts = true;
			Interrupting.bInterruptRequiresTransitionWindow = false;
			FVA_NodeTransitionRule ParentEvent;
			ParentEvent.GameplayEvent = VA_ComboSequencerTestTags::Event;
			ParentEvent.OwnerMustHaveTags.AddTag(VA_ComboSequencerTestTags::State_Allowed);
			FVA_NodeTransitionRule ChildEvent;
			ChildEvent.GameplayEvent = VA_ComboSequencerTestTags::Event_Hit;
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {MakeRule(Attack), Started, Interrupting, ParentEvent, ChildEvent});
			Wire(*A);

			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), MontageB, {FVA_NodeTransitionRule(), MakeRule(Alt)}, 600.f);
			Connect(GetOutputs(*A)[0], *B);
			for (UEdGraphPin* Output : GetOutputs(*B))
			{
				Connect(Output, *End);
			}

			// Players never take C's rule 2, which the unconditional rule 1 with the same input takes first. AI passes an input-only rule without a
			// press, but not rule 1, which also waits for an event.
			FVA_NodeTransitionRule InputAndEvent = MakeRule(Attack);
			InputAndEvent.GameplayEvent = VA_ComboSequencerTestTags::Event_Hit;
			UVA_EdGraphNode* C = AddComboNode(*Graph, TEXT("C"), MontageA, {InputAndEvent, MakeRule(Attack)}, 900.f);
			Connect(GetOutputs(*B)[0], *C);
			for (UEdGraphPin* Output : GetOutputs(*C))
			{
				Connect(Output, *End);
			}

			const TArray<FVA_GraphIssue> Issues = Validate();
			const int32 IndexA = Index(A);
			ASSERT_THAT(IsFalse(HasIssue(Issues, IndexA, 1, EVA_GraphIssueSeverity::Error) || HasIssue(Issues, IndexA, 1, EVA_GraphIssueSeverity::Warning),
				TEXT("another trigger event is another trigger")));
			ASSERT_THAT(IsTrue(HasIssue(Issues, IndexA, 2, EVA_GraphIssueSeverity::Error, TEXT("never taken")), TEXT("timing flags are not matched")));
			ASSERT_THAT(IsFalse(HasIssue(Issues, IndexA, 4, EVA_GraphIssueSeverity::Error),
				TEXT("a child event after its parent event, which has a condition, so it shadows nothing")));
			ASSERT_THAT(IsTrue(HasIssue(Issues, Index(C), 1, EVA_GraphIssueSeverity::Warning, TEXT("Only AI"))));
			ASSERT_THAT(IsTrue(HasIssue(Issues, Index(B), 1, EVA_GraphIssueSeverity::Error, TEXT("taken first when the node ends")),
				TEXT("a rule that cannot interrupt, after a rule without trigger or condition")));
		}

		TEST_METHOD(UntriggeredRuleShadowsOnlyNodeEndRules)
		{
			FVA_NodeTransitionRule Interrupting = MakeRule(Attack);
			Interrupting.bTransitionInterrupts = true;
			Interrupting.bInterruptRequiresTransitionWindow = false;
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {FVA_NodeTransitionRule(), Interrupting, MakeRule(Alt)});
			Wire(*A);
			const TArray<FVA_GraphIssue> Issues = Validate();
			ASSERT_THAT(IsFalse(HasIssue(Issues, Index(A), 1, EVA_GraphIssueSeverity::Error), TEXT("a rule that interrupts is taken by its press")));
			ASSERT_THAT(IsTrue(HasIssue(Issues, Index(A), 2, EVA_GraphIssueSeverity::Error, TEXT("Transition 3 is never taken. Transition 1 ")),
				TEXT("a rule that waits for the node end")));
		}

		TEST_METHOD(InterruptWithoutTrigger)
		{
			FVA_NodeTransitionRule Interrupting;
			Interrupting.bTransitionInterrupts = true;
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {Interrupting});
			Wire(*A);
			ASSERT_THAT(IsTrue(HasIssue(Validate(), Index(A), 0, EVA_GraphIssueSeverity::Error, TEXT("never interrupts"))));
		}

		TEST_METHOD(StartWithoutLink)
		{
			// A new asset's graph has only its Start node
			UVA_GraphAsset* NewAsset = NewTestAsset();
			UEdGraph* NewGraph = NewEditorGraph(*NewAsset);
			NewGraph->GetSchema()->CreateDefaultNodesForGraph(*NewGraph);
			FVA_GraphAssetEditorApp::WriteGraphToAsset(*NewGraph, *NewAsset);
			TArray<FVA_GraphIssue> NewIssues;
			VA_GraphValidation::Validate(*NewAsset, NewIssues);
			NewAsset->ClearFlags(RF_Standalone);
			ASSERT_THAT(IsTrue(NewIssues.IsEmpty(), TEXT("a graph with only its Start node")));

			AddComboNode(*Graph, TEXT("A"), MontageA, {FVA_NodeTransitionRule()});
			const TArray<FVA_GraphIssue> Issues = Validate();
			ASSERT_THAT(IsTrue(HasIssue(Issues, Index(Start), INDEX_NONE, EVA_GraphIssueSeverity::Warning, TEXT("Start has no link"))));
			ASSERT_THAT(IsTrue(HasIssueText(Issues, TEXT("No path from Start")), TEXT("the unreachable warnings stay")));
		}

		TEST_METHOD(RuleNumbersStartAtOne)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {MakeRule(Attack), MakeRule(Attack)});
			Wire(*A);
			ASSERT_THAT(IsTrue(HasIssue(Validate(), Index(A), 1, EVA_GraphIssueSeverity::Error, TEXT("Transition 2 is never taken. Transition 1 "))));
		}

		TEST_METHOD(NoMontage)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), nullptr, {FVA_NodeTransitionRule()});
			Wire(*A);
			const TArray<FVA_GraphIssue> Issues = Validate();
			ASSERT_THAT(IsTrue(HasIssue(Issues, Index(A), INDEX_NONE, EVA_GraphIssueSeverity::Warning, TEXT("No montage"))));
			ASSERT_THAT(AreEqual(0, VA_GraphValidation::CountErrors(Issues)));
		}

		TEST_METHOD(UnconnectedRule)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {MakeRule(Attack), FVA_NodeTransitionRule()});
			Connect(GetOutputs(*Start)[0], *A);
			const TArray<FVA_GraphIssue> Issues = Validate();
			ASSERT_THAT(IsTrue(HasIssue(Issues, Index(A), 0, EVA_GraphIssueSeverity::Error, TEXT("not connected")), TEXT("its press ends the combo")));
			ASSERT_THAT(IsTrue(HasIssue(Issues, Index(A), 1, EVA_GraphIssueSeverity::Warning, TEXT("not connected")), TEXT("a rule without trigger")));
		}

		TEST_METHOD(UnreachableNode)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {FVA_NodeTransitionRule()});
			Wire(*A);
			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), MontageB, {FVA_NodeTransitionRule()}, 600.f);
			Connect(GetOutputs(*B)[0], *End);
			const TArray<FVA_GraphIssue> Issues = Validate();
			ASSERT_THAT(IsTrue(HasIssue(Issues, Index(B), INDEX_NONE, EVA_GraphIssueSeverity::Warning, TEXT("No path from Start"))));
			ASSERT_THAT(IsFalse(HasIssue(Issues, Index(A), INDEX_NONE, EVA_GraphIssueSeverity::Warning, TEXT("No path from Start"))));
		}

		// The charged test content: a tap and 0.5 s and 1.0 s holds of one action on A are levels, not shadowed rules
		TEST_METHOD(ChargeContentIsClean)
		{
			const UVA_GraphAsset* Charge = LoadGraph(TEXT("CG_VA_Charge"));
			ASSERT_THAT(IsNotNull(Charge));
			TArray<FVA_GraphIssue> Issues;
			VA_GraphValidation::Validate(*Charge, Issues);
			ASSERT_THAT(AreEqual(0, VA_GraphValidation::CountErrors(Issues), TEXT("no errors")));
			ASSERT_THAT(IsFalse(HasIssueText(Issues, TEXT("never taken")) || HasIssueText(Issues, TEXT("Players never take")), TEXT("no shadowing")));
		}

		// For a charged action only an earlier rule at the same hold time shadows, whatever the trigger event
		TEST_METHOD(ChargeShadowingByHoldTime)
		{
			FVA_NodeTransitionRule SameHold = MakeHold(Attack, 0.5f);
			SameHold.TriggerEvent = ETriggerEvent::Started;
			UVA_EdGraphNode* A =
				AddComboNode(*Graph, TEXT("A"), LoadMontage(TEXT("AM_VA_Test_Sections")), {MakeHold(Attack, 0.f), MakeHold(Attack, 0.5f), SameHold});
			Wire(*A);
			const TArray<FVA_GraphIssue> Issues = Validate();
			ASSERT_THAT(IsFalse(HasIssue(Issues, Index(A), 1, EVA_GraphIssueSeverity::Error), TEXT("a longer hold is its own level")));
			ASSERT_THAT(IsTrue(HasIssue(Issues, Index(A), 2, EVA_GraphIssueSeverity::Error, TEXT("Transition 3 is never taken. Transition 2")),
				TEXT("the same hold time shadows, the trigger event does not matter")));
		}

		TEST_METHOD(HoldWithoutInput)
		{
			FVA_NodeTransitionRule EventHold;
			EventHold.GameplayEvent = VA_ComboSequencerTestTags::Event_Hit;
			EventHold.HoldTime = 0.5f;
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), LoadMontage(TEXT("AM_VA_Test_Sections")), {EventHold});
			Wire(*A);
			ASSERT_THAT(
				IsTrue(HasIssue(Validate(), Index(A), 0, EVA_GraphIssueSeverity::Error, TEXT("Transition 1 has a 0.5 s hold time but no input action"))));
		}

		// A's montage blends out at 0.77 s, so with the default 0.2 s press lead a 1.0 s hold is never reached
		TEST_METHOD(UnreachableChargeLevel)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {MakeHold(Attack, 0.f), MakeHold(Attack, 1.f)});
			Wire(*A);
			ASSERT_THAT(IsTrue(HasIssue(Validate(), Index(A), 1, EVA_GraphIssueSeverity::Warning, TEXT("Transition 2 is never reached"))));

			A->GetComboNodeInfo()->ChargePressLead = 0.3f;
			ASSERT_THAT(IsFalse(HasIssueText(Validate(), TEXT("never reached")), TEXT("a longer press lead reaches it")));

			A->GetComboNodeInfo()->ChargePressLead = 0.2f;
			A->GetComboNodeInfo()->Speed = 0.5f;
			ASSERT_THAT(IsFalse(HasIssueText(Validate(), TEXT("never reached")), TEXT("so does half speed")));
		}

		TEST_METHOD(PreviewAnimClassMismatch)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {FVA_NodeTransitionRule()});
			Wire(*A);
			Asset->PreviewAnimClass = LoadPreviewAnimClass();
			ASSERT_THAT(IsNotNull(Asset->PreviewAnimClass.Get()));
			ASSERT_THAT(IsFalse(HasIssueText(Validate(), TEXT("Preview Anim Class")), TEXT("the mannequin class fits the montage skeleton's mesh")));

			Asset->PreviewMesh = NewMeshOnOwnSkeleton();
			ASSERT_THAT(IsTrue(HasIssue(Validate(), Index(Start), INDEX_NONE, EVA_GraphIssueSeverity::Warning, TEXT("Preview Anim Class ABP_Unarmed_C"))));
		}

		TEST_METHOD(ActionWithoutKey)
		{
			UInputMappingContext* AttackOnly = NewObject<UInputMappingContext>(GetTransientPackage());
			AttackOnly->MapKey(Attack, EKeys::J);
			UInputMappingContext* Both = NewObject<UInputMappingContext>(GetTransientPackage());
			Both->MapKey(Attack, EKeys::J);
			Both->MapKey(Alt, EKeys::K);
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {MakeRule(Attack), MakeRule(Alt)});
			Wire(*A);
			ASSERT_THAT(IsFalse(HasIssueText(Validate(), TEXT("has no key")), TEXT("no key checks without a context")));

			Asset->InputMappingContext = AttackOnly;
			TArray<FVA_GraphIssue> Issues = Validate();
			ASSERT_THAT(
				IsTrue(HasIssue(Issues, Index(A), 1, EVA_GraphIssueSeverity::Warning, TEXT("has no key")), TEXT("the runtime context is the fallback")));
			ASSERT_THAT(IsFalse(HasIssue(Issues, Index(A), 0, EVA_GraphIssueSeverity::Warning, TEXT("has no key"))));

			Asset->KeyDisplayMappingContext = Both;
			ASSERT_THAT(IsFalse(HasIssueText(Validate(), TEXT("has no key")), TEXT("the key display context comes first")));
		}

		TEST_METHOD(DifferentActionsShareKey)
		{
			UInputMappingContext* Shared = NewObject<UInputMappingContext>(GetTransientPackage());
			Shared->MapKey(Attack, EKeys::J);
			Shared->MapKey(Alt, EKeys::K);
			Shared->MapKey(Alt, EKeys::J);
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {MakeRule(Attack), MakeRule(Alt)});
			Wire(*A);
			Asset->KeyDisplayMappingContext = Shared;
			ASSERT_THAT(IsTrue(HasIssue(Validate(), Index(A), 1, EVA_GraphIssueSeverity::Warning, TEXT("share the key"))));

			UInputMappingContext* Separate = NewObject<UInputMappingContext>(GetTransientPackage());
			Separate->MapKey(Attack, EKeys::J);
			Separate->MapKey(Alt, EKeys::K);
			Asset->KeyDisplayMappingContext = Separate;
			ASSERT_THAT(IsFalse(HasIssueText(Validate(), TEXT("share the key"))));
		}

		TEST_METHOD(SkeletonMismatch)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {FVA_NodeTransitionRule()});
			Wire(*A);
			ASSERT_THAT(IsFalse(HasIssueText(Validate(), TEXT("does not fit")), TEXT("the default preview mesh fits the first montage")));

			Asset->PreviewMesh = NewMeshOnOwnSkeleton();
			ASSERT_THAT(IsTrue(HasIssue(Validate(), Index(A), INDEX_NONE, EVA_GraphIssueSeverity::Warning, TEXT("does not fit"))));
		}

		TEST_METHOD(NoSkeletonCheckWithoutPreviewMesh)
		{
			// The first montage's skeleton has no preview mesh, and the asset sets none
			USkeleton* OwnSkeleton = NewObject<USkeleton>(GetTransientPackage());
			UAnimMontage* OwnSkeletonMontage = CopyMontage(*MontageA);
			OwnSkeletonMontage->SetSkeleton(OwnSkeleton);
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), OwnSkeletonMontage, {FVA_NodeTransitionRule()});
			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), MontageB, {FVA_NodeTransitionRule()}, 600.f);
			Connect(GetOutputs(*Start)[0], *A);
			Connect(GetOutputs(*A)[0], *B);
			Connect(GetOutputs(*B)[0], *End);
			ASSERT_THAT(IsFalse(HasIssueText(Validate(), TEXT("does not fit")), TEXT("no skeleton check without a preview mesh")));

			// That skeleton's preview mesh becomes the default
			USkeletalMesh* Mesh = NewObject<USkeletalMesh>(GetTransientPackage());
			Mesh->SetSkeleton(OwnSkeleton);
			OwnSkeleton->SetPreviewMesh(Mesh, false);
			const TArray<FVA_GraphIssue> Issues = Validate();
			ASSERT_THAT(IsTrue(HasIssue(Issues, Index(B), INDEX_NONE, EVA_GraphIssueSeverity::Warning, TEXT("does not fit"))));
			ASSERT_THAT(IsFalse(HasIssue(Issues, Index(A), INDEX_NONE, EVA_GraphIssueSeverity::Warning, TEXT("does not fit"))));
		}

		TEST_METHOD(IsDataValidReportsSeverities)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), nullptr, {FVA_NodeTransitionRule()});
			Wire(*A);
			FVA_GraphAssetEditorApp::WriteGraphToAsset(*Graph, *Asset);
			{
				FDataValidationContext Context;
				ASSERT_THAT(IsTrue(Asset->IsDataValid(Context) == EDataValidationResult::Valid, TEXT("warnings alone are valid")));
				ASSERT_THAT(IsTrue(Context.GetNumErrors() == 0 && Context.GetNumWarnings() == 1));
				ASSERT_THAT(IsTrue(Context.GetIssues()[0].Message.ToString().Contains(TEXT("A: No montage"))));
			}

			AddNode<UVA_EdGraphTransitionNode>(*Graph, FVector2f(600.f, 300.f));
			FVA_GraphAssetEditorApp::WriteGraphToAsset(*Graph, *Asset);
			{
				FDataValidationContext Context;
				ASSERT_THAT(IsTrue(Asset->IsDataValid(Context) == EDataValidationResult::Invalid, TEXT("errors make it invalid")));
				ASSERT_THAT(IsTrue(Context.GetNumErrors() == 1 && Context.GetNumWarnings() == 2));
				ASSERT_THAT(IsTrue(Context.GetIssues().ContainsByPredicate([](const FDataValidationContext::FIssue& Issue)
					{ return Issue.Severity == EMessageSeverity::Error && Issue.Message.ToString().Contains(TEXT("Transition node")); })));
			}
		}

		// Opens the editor on the asset that Graph describes, with a clean package
		FVA_GraphAssetEditorApp* OpenWritten()
		{
			FVA_GraphAssetEditorApp::WriteGraphToAsset(*Graph, *Asset);
			Asset->GetPackage()->SetDirtyFlag(false);
			return OpenEditor(*Asset);
		}

		UVA_EdGraphNode* FindLiveNode(const TCHAR* Name) const
		{
			const FVA_GraphAssetEditorApp* App = Asset ? FindEditor(*Asset) : nullptr;
			const UEdGraph* LiveGraph = App ? App->GetWorkingGraph() : nullptr;
			if (!LiveGraph)
			{
				return nullptr;
			}

			for (UEdGraphNode* Node : LiveGraph->Nodes)
			{
				UVA_EdGraphNode* ComboNode = Cast<UVA_EdGraphNode>(Node);
				if (ComboNode && ComboNode->GetComboNodeInfo()->NodeName == FName(Name))
				{
					return ComboNode;
				}
			}
			return nullptr;
		}

		bool LiveMessageContains(const TCHAR* Name, const TCHAR* Text) const
		{
			const UVA_EdGraphNode* Node = FindLiveNode(Name);
			return Node && Node->bHasCompilerMessage && Node->ErrorMsg.Contains(Text);
		}

		TEST_METHOD(LivePropertyChange)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), nullptr, {FVA_NodeTransitionRule()});
			Wire(*A);
			ASSERT_THAT(IsNotNull(OpenWritten()));

			TestCommandBuilder.Until(TEXT("the live check flags the missing montage"), [this]() { return LiveMessageContains(TEXT("A"), TEXT("No montage")); })
				.Then(
					[this]()
					{
						UVA_EdGraphNode* Node = FindLiveNode(TEXT("A"));
						ASSERT_THAT(IsTrue(Node->ErrorType == EMessageSeverity::Warning));
						ASSERT_THAT(IsFalse(Asset->GetPackage()->IsDirty(), TEXT("the live check leaves the package clean")));
						const TSharedPtr<SGraphNode> NodeWidget = FNodeFactory::CreateNodeWidget(Node);
						ASSERT_THAT(
							IsTrue(NodeWidget && HasTextBlock(NodeWidget.ToSharedRef(), TEXT("1 ISSUE")), TEXT("the combo node widget shows the badge")));
						ASSERT_THAT(IsFalse(HasTextBlock(NodeWidget.ToSharedRef(), TEXT("WARNING!")), TEXT("the badge replaces the stock bubble")));

						UVA_GraphNodeInfo* Info = Node->GetComboNodeInfo();
						Info->Modify();
						Info->Montage = MontageA;
						FPropertyChangedEvent Event(
							FindFProperty<FProperty>(UVA_GraphNodeInfo::StaticClass(), GET_MEMBER_NAME_CHECKED(UVA_GraphNodeInfo, Montage)));
						Info->PostEditChangeProperty(Event);
					})
				.Until(TEXT("the property change clears it"),
					[this]()
					{
						const UVA_EdGraphNode* Node = FindLiveNode(TEXT("A"));
						return Node && !Node->bHasCompilerMessage && Node->ErrorMsg.IsEmpty() && Node->GetPresentation().Summary.Count == 0;
					});
		}

		TEST_METHOD(LiveWindowNotify)
		{
			UAnimMontage* NoWindow = CopyMontage(*MontageA);
			NoWindow->Notifies.Reset();
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), NoWindow, {MakeRule(Attack, true)});
			Wire(*A);
			ASSERT_THAT(IsNotNull(OpenWritten()));

			TestCommandBuilder
				.Until(TEXT("the window error shows"), [this]()
					{ return LiveMessageContains(TEXT("A"), TEXT("TransitionWindow")) && FindLiveNode(TEXT("A"))->ErrorType == EMessageSeverity::Error; })
				.Then(
					[this, NoWindow]()
					{
						NoWindow->Notifies = MontageA->Notifies;
						NoWindow->PostEditChange();
					})
				.Until(TEXT("the added window notify clears it"), [this]() { return !LiveMessageContains(TEXT("A"), TEXT("TransitionWindow")); });
		}

		TEST_METHOD(LivePreviewMesh)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {FVA_NodeTransitionRule()});
			Wire(*A);
			ASSERT_THAT(IsNotNull(OpenWritten()));

			TestCommandBuilder.WaitDelay(TEXT("the first live check runs"), FTimespan::FromSeconds(0.2))
				.Then(
					[this]()
					{
						ASSERT_THAT(IsFalse(LiveMessageContains(TEXT("A"), TEXT("does not fit"))));
						Asset->Modify();
						Asset->PreviewMesh = NewMeshOnOwnSkeleton();
						FPropertyChangedEvent Event(
							FindFProperty<FProperty>(UVA_GraphAsset::StaticClass(), GET_MEMBER_NAME_CHECKED(UVA_GraphAsset, PreviewMesh)));
						Asset->PostEditChangeProperty(Event);
					})
				.Until(TEXT("the skeleton check runs again"), [this]() { return LiveMessageContains(TEXT("A"), TEXT("does not fit")); });
		}
	};

	TEST_CLASS_WITH_FLAGS(Save, "VA.ComboSequencer.Editor", ComboTestFlags)
	{
		TStrongObjectPtr<UVA_GraphAsset> Asset;
		TArray<FString> Files;

		AFTER_EACH()
		{
			if (const TSharedPtr<SNotificationItem> Toast = FVA_ComboGraphSaveChecks::GetLastToast().Item.Pin())
			{
				Toast->Fadeout();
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

		FString GetFilename() const
		{
			return FPackageName::LongPackageNameToFilename(Asset->GetPackage()->GetName(), FPackageName::GetAssetPackageExtension());
		}

		// Opens the editor on a new asset, Start -> A -> End, and saves it there. A has no montage, which is only a warning.
		FVA_GraphAssetEditorApp* OpenSavedAsset()
		{
			Asset.Reset(NewTestAsset());
			FillAsset(*Asset);
			Files.Add(GetFilename());
			FVA_GraphAssetEditorApp* App = OpenEditor(*Asset);
			if (App)
			{
				SaveInEditor(*App);
			}
			return App;
		}

		// The editor's Save, through the path that -unattended takes. The base toolkit's Save cancels under -unattended (FileHelpers.cpp:4664).
		static void SaveInEditor(FVA_GraphAssetEditorApp & App)
		{
			TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
			App.SaveAsset_Execute();
		}

		static void ClickToastButton(const FVA_ComboGraphSaveChecks::FToastRecord& Toast, const TCHAR* Label)
		{
			TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
			FindToastButton(Toast, Label)->Callback.Execute();
		}

		// A transition node without a target, which is an error
		static UVA_EdGraphTransitionNode* AddError(FVA_GraphAssetEditorApp & App)
		{
			return AddNode<UVA_EdGraphTransitionNode>(*App.GetWorkingGraph(), FVector2f(300.f, 300.f));
		}

		static FString HashFile(const FString& Filename)
		{
			return LexToString(FMD5Hash::HashFile(*Filename));
		}

		static bool ListingHasError(const TCHAR* Text)
		{
			return GetComboGraphListing().ContainsByPredicate([Text](const TSharedRef<FTokenizedMessage>& Message)
				{ return Message->GetSeverity() == EMessageSeverity::Error && Message->ToText().ToString().Contains(Text); });
		}

		TEST_METHOD(WarningsSave)
		{
			const int32 NumToasts = FVA_ComboGraphSaveChecks::GetNumToasts();
			ASSERT_THAT(IsNotNull(OpenSavedAsset()));
			ASSERT_THAT(IsTrue(IFileManager::Get().FileExists(*GetFilename()), TEXT("the editor saved the file")));
			ASSERT_THAT(IsFalse(Asset->GetPackage()->IsDirty()));
			ASSERT_THAT(AreEqual(NumToasts, FVA_ComboGraphSaveChecks::GetNumToasts(), TEXT("warnings raise no toast")));
		}

		TEST_METHOD(ErrorsRefuseSave)
		{
			FVA_GraphAssetEditorApp* App = OpenSavedAsset();
			ASSERT_THAT(IsNotNull(App));
			const FString HashBefore = HashFile(GetFilename());
			const int32 NumToasts = FVA_ComboGraphSaveChecks::GetNumToasts();

			AddError(*App);
			SaveInEditor(*App);
			ASSERT_THAT(IsTrue(Asset->GetPackage()->IsDirty(), TEXT("the package stays dirty")));
			ASSERT_THAT(AreEqual(HashBefore, HashFile(GetFilename()), TEXT("the file is unchanged")));
			ASSERT_THAT(IsTrue(ListingHasError(TEXT("target node")), TEXT("the listing has the error")));

			const FVA_ComboGraphSaveChecks::FToastRecord Toast = FVA_ComboGraphSaveChecks::GetLastToast();
			ASSERT_THAT(AreEqual(NumToasts + 1, FVA_ComboGraphSaveChecks::GetNumToasts()));
			ASSERT_THAT(IsTrue(Toast.Text.ToString().Contains(Asset->GetName()) && Toast.Text.ToString().Contains(TEXT("was not saved"))));
			ASSERT_THAT(IsTrue(Toast.SubText.ToString().Contains(TEXT("Transition node")) && Toast.SubText.ToString().Contains(TEXT("target node"))));
			ASSERT_THAT(
				IsTrue(FindToastButton(Toast, TEXT("Show errors")) && FindToastButton(Toast, TEXT("Save anyway")) && FindToastButton(Toast, TEXT("Dismiss"))));
			FindToastButton(Toast, TEXT("Dismiss"))->Callback.Execute();

			App->SaveAssetAs_Execute();
			ASSERT_THAT(AreEqual(NumToasts + 2, FVA_ComboGraphSaveChecks::GetNumToasts(), TEXT("Save As refuses too")));
			ASSERT_THAT(IsTrue(Asset->GetPackage()->IsDirty()));
		}

		TEST_METHOD(SaveAnywaySaves)
		{
			FVA_GraphAssetEditorApp* App = OpenSavedAsset();
			ASSERT_THAT(IsNotNull(App));
			const FString HashBefore = HashFile(GetFilename());
			AddError(*App);
			SaveInEditor(*App);
			const FVA_ComboGraphSaveChecks::FToastRecord Toast = FVA_ComboGraphSaveChecks::GetLastToast();
			const int32 NumToasts = FVA_ComboGraphSaveChecks::GetNumToasts();
			ASSERT_THAT(IsNotNull(FindToastButton(Toast, TEXT("Save anyway"))));

			ClickToastButton(Toast, TEXT("Save anyway"));
			ASSERT_THAT(IsFalse(Asset->GetPackage()->IsDirty(), TEXT("Save anyway saves")));
			ASSERT_THAT(AreNotEqual(HashBefore, HashFile(GetFilename()), TEXT("the file has the new graph")));
			ASSERT_THAT(AreEqual(NumToasts, FVA_ComboGraphSaveChecks::GetNumToasts(), TEXT("no second toast")));
		}

		TEST_METHOD(OtherSavePathsSaveAndReport)
		{
			FVA_GraphAssetEditorApp* App = OpenSavedAsset();
			ASSERT_THAT(IsNotNull(App));
			const FString HashBefore = HashFile(GetFilename());
			const int32 NumToasts = FVA_ComboGraphSaveChecks::GetNumToasts();
			AddError(*App);

			ASSERT_THAT(IsTrue(UEditorLoadingAndSavingUtils::SavePackages({Asset->GetPackage()}, false)));
			ASSERT_THAT(AreNotEqual(HashBefore, HashFile(GetFilename()), TEXT("the save is not blocked")));
			ASSERT_THAT(IsTrue(ListingHasError(TEXT("target node")), TEXT("the listing has the error the editor just wrote")));

			const FVA_ComboGraphSaveChecks::FToastRecord& Toast = FVA_ComboGraphSaveChecks::GetLastToast();
			ASSERT_THAT(AreEqual(NumToasts + 1, FVA_ComboGraphSaveChecks::GetNumToasts()));
			ASSERT_THAT(AreEqual(FString::Printf(TEXT("%s saved with 1 error"), *Asset->GetName()), Toast.Text.ToString()));
			ASSERT_THAT(IsNotNull(FindToastButton(Toast, TEXT("Show errors"))));
		}

		TEST_METHOD(AutosaveRaisesNoToast)
		{
			FVA_GraphAssetEditorApp* App = OpenSavedAsset();
			ASSERT_THAT(IsNotNull(App));
			const int32 NumToasts = FVA_ComboGraphSaveChecks::GetNumToasts();
			AddError(*App);

			const FString AutosaveFile =
				FPaths::ProjectSavedDir() / FString::Printf(TEXT("VA_ComboSequencerTests/Autosave_%s.uasset"), *FGuid::NewGuid().ToString());
			Files.Add(AutosaveFile);
			FSavePackageArgs SaveArgs;
			SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
			SaveArgs.SaveFlags = SAVE_FromAutosave;
			ASSERT_THAT(IsTrue(UPackage::SavePackage(Asset->GetPackage(), Asset.Get(), *AutosaveFile, SaveArgs), TEXT("the autosave is not refused")));
			ASSERT_THAT(AreEqual(NumToasts, FVA_ComboGraphSaveChecks::GetNumToasts(), TEXT("an autosave raises no toast")));
		}

		TEST_METHOD(ListingOpensNode)
		{
			FVA_GraphAssetEditorApp* App = OpenSavedAsset();
			ASSERT_THAT(IsNotNull(App));
			const FGuid HopGuid = AddError(*App)->GetNodeInfo()->NodeGuid;
			SaveInEditor(*App);
			CloseEditors(*Asset);
			ASSERT_THAT(IsNull(FindEditor(*Asset)));

			TSharedPtr<IMessageToken> Link;
			for (const TSharedRef<FTokenizedMessage>& Message : GetComboGraphListing())
			{
				for (const TSharedRef<IMessageToken>& Token : Message->GetMessageTokens())
				{
					if (Message->GetSeverity() == EMessageSeverity::Error && Token->GetOnMessageTokenActivated().IsBound())
					{
						Link = Token;
					}
				}
			}
			ASSERT_THAT(IsTrue(Link.IsValid(), TEXT("the error names its node as a link")));
			Link->GetOnMessageTokenActivated().Execute(Link.ToSharedRef());

			const FVA_GraphAssetEditorApp* Reopened = FindEditor(*Asset);
			ASSERT_THAT(IsTrue(Reopened && Reopened->GetWorkingGraphUi(), TEXT("the link opens the asset editor")));
			const FGraphPanelSelectionSet Selection = Reopened->GetWorkingGraphUi()->GetSelectedNodes();
			const UVA_EdGraphNodeBase* Selected = Selection.Num() == 1 ? Cast<UVA_EdGraphNodeBase>(*Selection.CreateConstIterator()) : nullptr;
			ASSERT_THAT(IsTrue(Selected && Selected->GetNodeInfo()->NodeGuid == HopGuid, TEXT("and selects the node")));
		}
	};

	// Drives the asset editor through Slate input with the async automation driver
	UInputMappingContext* LoadMappingContext(const TCHAR* AssetName)
	{
		return LoadObject<UInputMappingContext>(nullptr, *FString::Printf(TEXT("/VA_ComboSequencerTests/Generated/%s.%s"), AssetName, AssetName));
	}

	// The chip of a combo node's rule, and the output pin it is keyed by
	const UEdGraphPin* FindChipPin(const FVA_GraphAssetEditorApp& App, const TCHAR* NodeName, int32 RuleIndex)
	{
		for (const TPair<const UEdGraphPin*, FVA_ComboChipCache::FChip>& Pair : App.GetChipCache()->Chips)
		{
			const UVA_EdGraphNode* Node = Cast<UVA_EdGraphNode>(Pair.Value.Node.Get());
			if (Node && Pair.Value.RuleIndex == RuleIndex && Node->GetComboNodeInfo()->NodeName == FName(NodeName))
			{
				return Pair.Key;
			}
		}
		return nullptr;
	}

	const FVA_ComboChipCache::FChip* FindChip(const FVA_GraphAssetEditorApp& App, const TCHAR* NodeName, int32 RuleIndex)
	{
		const UEdGraphPin* Pin = FindChipPin(App, NodeName, RuleIndex);
		return Pin ? App.GetChipCache()->Chips.Find(Pin) : nullptr;
	}

	FString JoinSegments(const FVA_ComboChipCache::FChip& Chip)
	{
		TArray<FString> Texts;
		for (const FVA_ComboChipCache::FSegment& Segment : Chip.Segments)
		{
			Texts.Add(Segment.Text);
		}
		return FString::Join(Texts, TEXT("|"));
	}

	UVA_EdGraphNode* FindNamedNode(const UEdGraph* Graph, const TCHAR* Name)
	{
		if (!Graph)
		{
			return nullptr;
		}

		for (UEdGraphNode* Node : Graph->Nodes)
		{
			UVA_EdGraphNode* ComboNode = Cast<UVA_EdGraphNode>(Node);
			if (ComboNode && ComboNode->GetComboNodeInfo()->NodeName == FName(Name))
			{
				return ComboNode;
			}
		}
		return nullptr;
	}

	// The pure helpers behind the restyled nodes, chips and tooltip, and the chip cache of an open editor
	TEST_CLASS_WITH_FLAGS(Presentation, "VA.ComboSequencer.Editor", ComboTestFlags)
	{
		TStrongObjectPtr<UVA_GraphAsset> Asset;
		UInputAction* Attack = nullptr;
		UInputAction* Alt = nullptr;
		UInputMappingContext* Context = nullptr;
		EVA_ComboKeyDisplay SavedKeyDisplay = EVA_ComboKeyDisplay::Action;

		// A saved test asset an editor opened, closed after the test
		TWeakObjectPtr<UVA_GraphAsset> ContentAsset;

		BEFORE_EACH()
		{
			Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
			Alt = LoadInputAction(TEXT("IA_VA_TestAlt"));
			Context = LoadMappingContext(TEXT("IMC_VA_Test"));
			SavedKeyDisplay = UVA_ComboEditorSettings::Get()->KeyDisplay;
			ASSERT_THAT(IsTrue(Attack && Alt && Context));
		}

		AFTER_EACH()
		{
			UVA_ComboEditorSettings::Get()->SetKeyDisplay(SavedKeyDisplay);
			if (UVA_GraphAsset* Opened = ContentAsset.Get())
			{
				CloseEditors(*Opened);
			}
			if (Asset)
			{
				CloseEditors(*Asset);
				Asset->ClearFlags(RF_Standalone);
			}
			ResetUndoBuffer();
		}

		// IMC_VA_Test maps the attack to LMB, the gamepad's bottom face button and J, and the alt to K
		TEST_METHOD(KeyLabelPerMode)
		{
			using namespace VA_ComboGraphPresentation;
			const FVA_ComboKeyLabel Action = MakeKeyLabel(Attack, Context, EVA_ComboKeyDisplay::Action);
			ASSERT_THAT(IsTrue(Action.bAction && Action.Text == TEXT("VA_TestAttack") && Action.NumMore == 0, TEXT("the action name without IA_")));

			const FVA_ComboKeyLabel Keyboard = MakeKeyLabel(Attack, Context, EVA_ComboKeyDisplay::KeyboardMouse);
			ASSERT_THAT(IsTrue(!Keyboard.bAction && Keyboard.Text == TEXT("LMB") && Keyboard.NumMore == 1, TEXT("the first key, then one more for J")));

			const FVA_ComboKeyLabel Gamepad = MakeKeyLabel(Attack, Context, EVA_ComboKeyDisplay::Gamepad);
			ASSERT_THAT(IsTrue(Gamepad.Text == TEXT("A") && Gamepad.bFaceButton && Gamepad.NumMore == 0, TEXT("the face button")));

			const FVA_ComboKeyLabel Missing = MakeKeyLabel(Alt, Context, EVA_ComboKeyDisplay::Gamepad);
			ASSERT_THAT(IsTrue(Missing.bMissing && Missing.bAction && Missing.Text == TEXT("VA_TestAlt"), TEXT("no gamepad key shows the action")));

			const FVA_ComboKeyLabel NoContext = MakeKeyLabel(Attack, nullptr, EVA_ComboKeyDisplay::KeyboardMouse);
			ASSERT_THAT(IsTrue(NoContext.bAction && !NoContext.bMissing, TEXT("without a context the chip shows the action")));

			// The laid out chip draws "+N" after the key
			const FVA_ComboChipCache::FChip Chip =
				FVA_ComboChipCache::MakeChip(MakeChipModel(MakeRule(Attack, true), Context, EVA_ComboKeyDisplay::KeyboardMouse));
			ASSERT_THAT(AreEqual(FString(TEXT("LMB|+1||INT")), JoinSegments(Chip), TEXT("key, +1, window mark, INT")));
			ASSERT_THAT(IsTrue(Chip.Size.X > 0.f && Chip.Size.Y > 0.f));
		}

		TEST_METHOD(GamepadShortLabels)
		{
			const TPair<FKey, const TCHAR*> Expected[] = {
				{EKeys::Gamepad_FaceButton_Bottom,    TEXT("A")},
				{ EKeys::Gamepad_FaceButton_Right,    TEXT("B")},
				{  EKeys::Gamepad_FaceButton_Left,    TEXT("X")},
				{   EKeys::Gamepad_FaceButton_Top,    TEXT("Y")},
				{     EKeys::Gamepad_LeftShoulder,   TEXT("LB")},
				{ EKeys::Gamepad_RightTriggerAxis,   TEXT("RT")},
				{          EKeys::Gamepad_DPad_Up,   TEXT("Up")},
				{    EKeys::Gamepad_Special_Right, TEXT("Menu")},
				{          EKeys::LeftMouseButton,  TEXT("LMB")},
				{						EKeys::J,    TEXT("J")},
			};
			for (const TPair<FKey, const TCHAR*>& Pair : Expected)
			{
				ASSERT_THAT(AreEqual(FString(Pair.Value), VA_ComboGraphPresentation::GetKeyShortLabel(Pair.Key), *Pair.Key.ToString()));
			}
		}

		TEST_METHOD(ChipContents)
		{
			using namespace VA_ComboGraphPresentation;
			FVA_NodeTransitionRule Event;
			Event.GameplayEvent = VA_ComboSequencerTestTags::Event_Hit;
			Event.bTransitionInterrupts = true;
			Event.bInterruptRequiresTransitionWindow = false;
			const FVA_ComboChipModel EventChip = MakeChipModel(Event, Context, EVA_ComboKeyDisplay::Action);
			ASSERT_THAT(IsTrue(EventChip.Event == TEXT("EVT Hit") && EventChip.bInterrupts && !EventChip.bWindow && EventChip.Key.Text.IsEmpty()));

			const FVA_ComboChipModel WindowChip = MakeChipModel(MakeRule(Attack, true), Context, EVA_ComboKeyDisplay::Action);
			ASSERT_THAT(IsTrue(WindowChip.bWindow && WindowChip.bInterrupts && WindowChip.Key.bAction, TEXT("a window rule")));

			const FVA_ComboChipModel AutoChip = MakeChipModel(FVA_NodeTransitionRule(), Context, EVA_ComboKeyDisplay::Action);
			ASSERT_THAT(IsTrue(AutoChip.bAuto && !AutoChip.bInterrupts && AutoChip.Key.Text.IsEmpty(), TEXT("a rule without input or event is auto")));

			const FVA_ComboChipModel StartChip = MakeStartChipModel(Attack, Context, EVA_ComboKeyDisplay::Gamepad);
			ASSERT_THAT(IsTrue(StartChip.Key.Text == TEXT("A") && StartChip.Suffix == TEXT("start")));

			const FString MappingList = MakeMappingList(Attack, Context).ToString();
			ASSERT_THAT(IsTrue(MappingList.Contains(TEXT("Left Mouse Button")) && MappingList.Contains(TEXT("J")) && MappingList.Contains(TEXT("Gamepad")),
				TEXT("the chip tooltip lists every mapping")));
		}

		// A tap and 0.5 s and 1.0 s holds on the attack, which interrupt without a window, then the alt without levels
		TArray<FVA_NodeTransitionRule> MakeChargeRules() const
		{
			return {MakeHold(Attack, 0.f), MakeHold(Attack, 0.5f), MakeHold(Attack, 1.f), MakeRule(Alt)};
		}

		static FString ChipText(
			TConstArrayView<FVA_NodeTransitionRule> Rules, int32 RuleIndex, const UInputMappingContext* KeyContext, EVA_ComboKeyDisplay Mode)
		{
			return FVA_ComboChipCache::MakeText(FVA_ComboChipCache::MakeChip(VA_ComboGraphPresentation::MakeChipModel(Rules, RuleIndex, KeyContext, Mode)));
		}

		// A charged action's chips show tap or the hold time in every key mode, and the meter fills to the level's rank among the hold times
		TEST_METHOD(ChargeChips)
		{
			using namespace VA_ComboGraphPresentation;
			const TArray<FVA_NodeTransitionRule> Rules = MakeChargeRules();
			const TCHAR* Expected[3][4] = {
				{TEXT("VA_TestAttack tap"), TEXT("VA_TestAttack hold 0.5s INT"), TEXT("VA_TestAttack hold 1.0s INT"),        TEXT("VA_TestAlt")},
				{       TEXT("LMB +1 tap"),        TEXT("LMB +1 hold 0.5s INT"),        TEXT("LMB +1 hold 1.0s INT"),                 TEXT("K")},
				{            TEXT("A tap"),             TEXT("A hold 0.5s INT"),             TEXT("A hold 1.0s INT"), TEXT("VA_TestAlt no key")}
            };
			const EVA_ComboKeyDisplay Modes[] = {EVA_ComboKeyDisplay::Action, EVA_ComboKeyDisplay::KeyboardMouse, EVA_ComboKeyDisplay::Gamepad};
			for (int32 ModeIndex = 0; ModeIndex < 3; ++ModeIndex)
			{
				for (int32 RuleIndex = 0; RuleIndex < Rules.Num(); ++RuleIndex)
				{
					ASSERT_THAT(AreEqual(FString(Expected[ModeIndex][RuleIndex]), ChipText(Rules, RuleIndex, Context, Modes[ModeIndex])));
				}
			}

			const FVA_ComboChipModel Tap = MakeChipModel(Rules, 0, Context, EVA_ComboKeyDisplay::Action);
			const FVA_ComboChipModel Half = MakeChipModel(Rules, 1, Context, EVA_ComboKeyDisplay::Action);
			const FVA_ComboChipModel Full = MakeChipModel(Rules, 2, Context, EVA_ComboKeyDisplay::Action);
			const FVA_ComboChipModel Plain = MakeChipModel(Rules, 3, Context, EVA_ComboKeyDisplay::Action);
			ASSERT_THAT(IsTrue(Tap.MeterCount == 0 && Half.MeterRank == 1 && Half.MeterCount == 2 && Full.MeterRank == 2 && Full.MeterCount == 2,
				TEXT("the meter has one bar per hold time, lit up to the level")));
			ASSERT_THAT(IsTrue(Plain.Charge.IsEmpty() && Plain.MeterCount == 0, TEXT("an action without levels is unchanged")));

			const FVA_ComboChipCache::FChip FullChip = FVA_ComboChipCache::MakeChip(Full);
			const FVA_ComboChipCache::FSegment* Meter = FullChip.Segments.FindByPredicate(
				[](const FVA_ComboChipCache::FSegment& Segment) { return Segment.Kind == FVA_ComboChipCache::FSegment::EKind::Meter; });
			ASSERT_THAT(IsTrue(Meter && FMath::IsNearlyEqual(Meter->Width, 10.f) && &FullChip.Segments.Last() == Meter, TEXT("two bars after INT")));

			const TArray<FVA_NodeTransitionRule> Reversed = {MakeHold(Attack, 1.f), MakeHold(Attack, 0.25f)};
			ASSERT_THAT(IsTrue(MakeChipModel(Reversed, 0, Context, EVA_ComboKeyDisplay::Action).MeterRank == 2, TEXT("the rank follows the hold time")));
			ASSERT_THAT(AreEqual(FString(TEXT("VA_TestAttack hold 0.25s INT")), ChipText(Reversed, 1, Context, EVA_ComboKeyDisplay::Action)));
		}

		// The chip tooltip lists the action's levels on the node, and the node tooltip shows each rule's level and a press lead that is not the default
		TEST_METHOD(ChargeTooltips)
		{
			using namespace VA_ComboGraphPresentation;
			const TArray<FVA_NodeTransitionRule> Rules = MakeChargeRules();
			const FString HalfTip = MakeChipToolTip(Rules, 1, Context).ToString();
			ASSERT_THAT(IsTrue(HalfTip.Contains(TEXT("Transition 2: hold 0.5 s, interrupts")), *HalfTip));
			ASSERT_THAT(IsTrue(HalfTip.Contains(TEXT("Charge levels: tap, 0.5 s, 1.0 s on this node")), *HalfTip));
			ASSERT_THAT(IsTrue(MakeChipToolTip(Rules, 0, Context).ToString().Contains(TEXT("Transition 1: tap, taken when the node ends"))));
			ASSERT_THAT(IsFalse(MakeChipToolTip(Rules, 3, Context).ToString().Contains(TEXT("Charge levels")), TEXT("not for an action without levels")));

			UVA_GraphNodeInfo* Info = NewObject<UVA_GraphNodeInfo>(GetTransientPackage());
			Info->Montage = LoadMontage(TEXT("AM_VA_Test_Sections"));
			Info->Transitions = Rules;
			FVA_ComboTooltipInput Input;
			Input.Info = Info;
			Input.KeyContext = Context;
			Input.KeyDisplay = EVA_ComboKeyDisplay::KeyboardMouse;
			const auto HasChargeRow = [](const FVA_ComboTooltipContent& Content)
			{
				return Content.Montage.ContainsByPredicate([](const FVA_ComboTooltipRow& Row) { return Row.Label.ToString() == TEXT("Charge"); });
			};

			FVA_ComboTooltipContent Content = MakeTooltipContent(Input);
			ASSERT_THAT(IsTrue(Content.Rules.Num() == 4 && Content.Rules[0].Chip.Charge == TEXT("tap") && Content.Rules[2].Chip.Charge == TEXT("hold 1.0s")
								   && Content.Rules[2].Chip.MeterRank == 2,
				TEXT("the transitions show each level")));
			ASSERT_THAT(IsFalse(HasChargeRow(Content), TEXT("no Charge line at the default press lead")));

			Info->ChargePressLead = 0.3f;
			Content = MakeTooltipContent(Input);
			const FVA_ComboTooltipRow* ChargeRow =
				Content.Montage.FindByPredicate([](const FVA_ComboTooltipRow& Row) { return Row.Label.ToString() == TEXT("Charge"); });
			ASSERT_THAT(IsTrue(ChargeRow && ChargeRow->Value.ToString().Contains(TEXT("0.30 s")), TEXT("a Charge line with the press lead")));
		}

		// The node tooltip shows an input buffer time, and nothing at the default
		TEST_METHOD(BufferTooltip)
		{
			using namespace VA_ComboGraphPresentation;
			UVA_GraphNodeInfo* Info = NewObject<UVA_GraphNodeInfo>(GetTransientPackage());
			Info->Montage = LoadMontage(TEXT("AM_VA_Test_A"));
			Info->Transitions = {MakeRule(Attack, true)};
			FVA_ComboTooltipInput Input;
			Input.Info = Info;
			Input.KeyContext = Context;
			const auto FindBufferRow = [](const FVA_ComboTooltipContent& Content)
			{
				return Content.Montage.FindByPredicate([](const FVA_ComboTooltipRow& Row) { return Row.Label.ToString() == TEXT("Buffer"); });
			};

			ASSERT_THAT(IsNull(FindBufferRow(MakeTooltipContent(Input)), TEXT("no Buffer line at the default")));
			Info->InputBufferTime = 0.15f;
			const FVA_ComboTooltipContent Content = MakeTooltipContent(Input);
			const FVA_ComboTooltipRow* BufferRow = FindBufferRow(Content);
			ASSERT_THAT(IsTrue(BufferRow && BufferRow->Value.ToString() == TEXT("a press counts from 0.15 s before the window or the node end"),
				BufferRow ? *BufferRow->Value.ToString() : TEXT("no Buffer line")));
		}

		// A chip shows the direction after the key, "tgt" for the target's space, and "with" and the modifier's key. The chip tooltip and the frame
		// data rule rows say the same.
		TEST_METHOD(InputConditionChips)
		{
			using namespace VA_ComboGraphPresentation;
			FVA_NodeTransitionRule Back = MakeRule(Attack, true);
			Back.Direction = EVA_ComboInputDirection::Back;
			FVA_NodeTransitionRule TargetForward = MakeRule(Attack);
			TargetForward.Direction = EVA_ComboInputDirection::Forward;
			TargetForward.DirectionSpace = EVA_ComboDirectionSpace::Target;
			TargetForward.ModifierAction = Alt;
			FVA_NodeTransitionRule Neutral;
			Neutral.Direction = EVA_ComboInputDirection::Neutral;
			Neutral.DirectionSpace = EVA_ComboDirectionSpace::Target;
			const TArray<FVA_NodeTransitionRule> Rules = {Back, TargetForward, Neutral};
			ASSERT_THAT(AreEqual(FString(TEXT("VA_TestAttack back WIN INT")), ChipText(Rules, 0, Context, EVA_ComboKeyDisplay::Action)));
			ASSERT_THAT(AreEqual(FString(TEXT("LMB +1 tgt fwd with K")), ChipText(Rules, 1, Context, EVA_ComboKeyDisplay::KeyboardMouse)));
			ASSERT_THAT(AreEqual(FString(TEXT("A tgt fwd with VA_TestAlt")), ChipText(Rules, 1, Context, EVA_ComboKeyDisplay::Gamepad)));
			ASSERT_THAT(AreEqual(FString(TEXT("neutral auto")), ChipText(Rules, 2, Context, EVA_ComboKeyDisplay::Action), TEXT("Neutral has no space")));

			const FString Tip = MakeChipToolTip(Rules, 1, Context).ToString();
			ASSERT_THAT(
				IsTrue(Tip.Contains(TEXT("Movement input Forward, relative to the target")) && Tip.Contains(TEXT("While holding IA_VA_TestAlt in IMC_VA_Test")),
					*Tip));
			ASSERT_THAT(IsTrue(MakeChipToolTip(Rules, 2, Context).ToString().Contains(TEXT("No movement input"))));

			// Start -> A, with A's rules to End
			FVA_GraphNode StartNode;
			StartNode.NodeType = EVA_GraphNodeType::StartNode;
			StartNode.NumOutputs = 1;
			UVA_GraphNodeInfo* Info = NewObject<UVA_GraphNodeInfo>(GetTransientPackage());
			Info->NodeName = TEXT("A");
			Info->Montage = LoadMontage(TEXT("AM_VA_Test_A"));
			Info->Transitions = Rules;
			FVA_GraphNode NodeA;
			NodeA.NodeInfo = Info;
			NodeA.NodeType = EVA_GraphNodeType::ComboNode;
			NodeA.FirstOutput = 1;
			NodeA.NumOutputs = 3;
			FVA_GraphNode EndNode;
			EndNode.NodeType = EVA_GraphNodeType::EndNode;
			FVA_GraphValidationInput Input;
			Input.Nodes = {StartNode, NodeA, EndNode};
			Input.OutputTargets = {1, 2, 2, 2};
			Input.StartNodeIndex = 0;
			TArray<TSharedPtr<FVA_ComboFrameDataRow>> Rows;
			VA_ComboFrameData::MakeRows(Input, Rows);
			ASSERT_THAT(AreEqual(4, Rows.Num(), TEXT("A's row and a row per rule")));
			ASSERT_THAT(AreEqual(FString(TEXT("1. VA_TestAttack back to End")), Rows[1]->Name.ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("2. VA_TestAttack tgt fwd with VA_TestAlt to End")), Rows[2]->Name.ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("3. neutral auto to End")), Rows[3]->Name.ToString()));
		}

		// The key prompt groups a charged action's levels on one line in the current key mode
		TEST_METHOD(ChargePrompt)
		{
			UVA_ComboEditorSettings::Get()->SetKeyDisplay(EVA_ComboKeyDisplay::KeyboardMouse);
			UVA_GraphAsset* Charge = LoadGraph(TEXT("CG_VA_Charge"));
			ASSERT_THAT(IsNotNull(Charge));
			ContentAsset = Charge;
			FVA_GraphAssetEditorApp* App = OpenEditor(*Charge);
			ASSERT_THAT(IsTrue(App && App->GetPreviewScene()));
			App->TogglePlayground();
			TestCommandBuilder.Until(TEXT("the chips are built"), [this]() { return FindEditor(*ContentAsset)->GetChipCache()->Chips.Num() > 0; })
				.Then(
					[this]()
					{
						const FVA_ComboPreviewScene& Scene = *FindEditor(*ContentAsset)->GetPreviewScene();
						ASSERT_THAT(AreEqual(FString(TEXT("LMB +1 start -> A")), Scene.GetTransitionsText().ToString()));
						const FVA_GraphNode* A = ContentAsset->Nodes.FindByPredicate(
							[](const FVA_GraphNode& Node) { return Node.NodeInfo && Node.NodeInfo->NodeName == FName(TEXT("A")); });
						ASSERT_THAT(IsNotNull(A));
						ASSERT_THAT(AreEqual(FString(TEXT("LMB +1 tap -> B, hold 0.5s INT -> C, hold 1.0s INT -> D")),
							FindEditor(*ContentAsset)->MakePlaygroundPrompt(A->NodeInfo->NodeGuid).ToString()));
						FindEditor(*ContentAsset)->TogglePlayground();
						ASSERT_THAT(IsFalse(ContentAsset->GetPackage()->IsDirty(), TEXT("the content asset stays clean")));
					});
		}

		TEST_METHOD(TooltipContent)
		{
			UVA_GraphNodeInfo* Info = NewObject<UVA_GraphNodeInfo>(GetTransientPackage());
			Info->NodeName = TEXT("Light 1");
			Info->Montage = LoadMontage(TEXT("AM_VA_Test_A"));
			Info->Transitions = {MakeRule(Attack, true), FVA_NodeTransitionRule()};
			ASSERT_THAT(IsNotNull(Info->Montage.Get()));

			FVA_GraphIssue Warning;
			Warning.Message = FText::FromString(TEXT("a warning"));
			Warning.RuleIndex = 1;
			Warning.Severity = EVA_GraphIssueSeverity::Warning;
			FVA_GraphIssue Error = Warning;
			Error.Message = FText::FromString(TEXT("an error"));
			Error.Severity = EVA_GraphIssueSeverity::Error;
			const FVA_GraphIssue Issues[] = {Warning, Error};
			const FText Targets[] = {FText::FromString(TEXT("Light 2")), FText::GetEmpty()};

			FVA_ComboTooltipInput Input;
			Input.Info = Info;
			Input.RuleTargets = Targets;
			Input.Issues = Issues;
			Input.KeyContext = Context;
			Input.KeyDisplay = EVA_ComboKeyDisplay::KeyboardMouse;
			const FVA_ComboTooltipContent Content = VA_ComboGraphPresentation::MakeTooltipContent(Input);

			ASSERT_THAT(IsTrue(
				Content.Movement.IsEmpty() && Content.TargetAndWarp.IsEmpty() && Content.Collision.IsEmpty(), TEXT("fields at their defaults are hidden")));
			ASSERT_THAT(AreEqual(1, Content.Debug.Num(), TEXT("only the node id without a breakpoint")));
			const auto HasRow = [&Content](const TCHAR* Label)
			{
				return Content.Montage.ContainsByPredicate([Label](const FVA_ComboTooltipRow& Row) { return Row.Label.ToString() == Label; });
			};
			ASSERT_THAT(
				IsTrue(HasRow(TEXT("Montage")) && HasRow(TEXT("Plays")) && HasRow(TEXT("Window")) && HasRow(TEXT("Events")) && HasRow(TEXT("Blends out"))));
			ASSERT_THAT(IsTrue(Content.Timeline.Length > 0.f && Content.Timeline.Windows.Num() == 1 && Content.Timeline.Events.Num() == 1));

			ASSERT_THAT(AreEqual(2, Content.Rules.Num()));
			ASSERT_THAT(
				IsTrue(Content.Rules[0].Number == 1 && Content.Rules[0].Target.ToString() == TEXT("Light 2") && Content.Rules[0].Chip.Key.Text == TEXT("LMB")));
			ASSERT_THAT(IsTrue(Content.Rules[1].bTargetMissing && Content.Rules[1].Chip.bAuto, TEXT("an unlinked rule says not connected")));
			ASSERT_THAT(
				IsTrue(Content.Problems.Num() == 2 && Content.Problems[0].Severity == EVA_GraphIssueSeverity::Error, TEXT("problems list errors first")));

			// Fields that differ from their defaults appear
			Info->MovementModeFilter.Add(MOVE_Walking);
			Info->bRequiresTarget = true;
			Info->CollisionChannelsToIgnore.Add(ECC_Pawn);
			Input.bBreakpoint = true;
			const FVA_ComboTooltipContent Changed = VA_ComboGraphPresentation::MakeTooltipContent(Input);
			ASSERT_THAT(IsTrue(Changed.Movement.Num() == 1 && Changed.TargetAndWarp.Num() == 1 && Changed.Collision.Num() == 1 && Changed.Debug.Num() == 2));
		}

		TEST_METHOD(BadgeFromIssues)
		{
			using namespace VA_ComboGraphPresentation;
			FVA_GraphIssue WarningIssue;
			WarningIssue.Severity = EVA_GraphIssueSeverity::Warning;
			FVA_GraphIssue ErrorIssue;
			ErrorIssue.Severity = EVA_GraphIssueSeverity::Error;

			const FVA_ComboIssueSummary None = SummarizeIssues(TConstArrayView<FVA_GraphIssue>());
			ASSERT_THAT(IsTrue(None.Count == 0 && GetAccentColor(None) == VA_ComboGraphColors::Accent, TEXT("no issues keep the amber stripe")));

			const FVA_GraphIssue OneWarning[] = {WarningIssue};
			const FVA_ComboIssueSummary Warn = SummarizeIssues(OneWarning);
			ASSERT_THAT(IsTrue(Warn.Count == 1 && !Warn.bHasError));
			ASSERT_THAT(AreEqual(FString(TEXT("1 ISSUE")), GetBadgeText(Warn.Count).ToString()));
			ASSERT_THAT(IsTrue(GetBadgeColor(Warn.bHasError) == VA_ComboGraphColors::WarningBadge && GetAccentColor(Warn) == VA_ComboGraphColors::Warning,
				TEXT("amber for warnings")));

			const FVA_GraphIssue Mixed[] = {WarningIssue, ErrorIssue, WarningIssue};
			const FVA_ComboIssueSummary Worst = SummarizeIssues(Mixed);
			ASSERT_THAT(IsTrue(Worst.Count == 3 && Worst.bHasError));
			ASSERT_THAT(AreEqual(FString(TEXT("3 ISSUES")), GetBadgeText(Worst.Count).ToString()));
			ASSERT_THAT(IsTrue(GetBadgeColor(Worst.bHasError) == VA_ComboGraphColors::Error && GetAccentColor(Worst) == VA_ComboGraphColors::Error,
				TEXT("red when an error is among them")));

			const FVA_ComboNodePresentation Presentation = MakeNodePresentation(nullptr, Mixed);
			ASSERT_THAT(IsTrue(Presentation.Issues[0].Severity == EVA_GraphIssueSeverity::Error && Presentation.BadgeText.ToString() == TEXT("3 ISSUES"),
				TEXT("the node presentation sorts errors first")));
		}

		TEST_METHOD(ChipPlacement)
		{
			using namespace VA_ComboGraphPresentation;
			const FVector2f ChipSize(120.f, 20.f);
			const auto Overlaps = [&ChipSize](const FVector2f& Center, const FSlateRect& Obstacle)
			{
				return FSlateRect::DoRectanglesIntersect(FSlateRect(Center - ChipSize * 0.5f, Center + ChipSize * 0.5f), Obstacle);
			};

			// A long wire keeps its chip at the midpoint
			const FSlateRect Far[] = {FSlateRect(0.f, 0.f, 100.f, 100.f), FSlateRect(600.f, 0.f, 700.f, 100.f)};
			const FVector2f Mid = PlaceChip(ChipSize, FVector2f(100.f, 50.f), FVector2f(600.f, 50.f), FVector2f(500.f, 0.f), Far, 4.f);
			ASSERT_THAT(IsTrue(FVector2f::Distance(Mid, FVector2f(350.f, 50.f)) < 1.f, TEXT("the midpoint of a long wire")));

			// A wire with a 40 unit gap between two nodes moves its chip clear of both
			const FSlateRect Near[] = {FSlateRect(0.f, 0.f, 236.f, 120.f), FSlateRect(276.f, 0.f, 512.f, 120.f)};
			const FVector2f Clear = PlaceChip(ChipSize, FVector2f(236.f, 60.f), FVector2f(276.f, 60.f), FVector2f(40.f, 0.f), Near, 4.f);
			ASSERT_THAT(IsFalse(Overlaps(Clear, Near[0]) || Overlaps(Clear, Near[1]), TEXT("the chip covers neither node")));
			ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(Clear.X, 256.f, 1.f) && (Clear.Y < 0.f || Clear.Y > 120.f), TEXT("raised or lowered at the midpoint")));
		}

		TEST_METHOD(TooltipSectionRows)
		{
			const FVA_ComboTooltipRow Row{FText::FromString(TEXT("Label")), FText::FromString(TEXT("Value"))};
			const auto Describe = [](const FVA_ComboTooltipContent& Content)
			{
				FString Text;
				for (const FVA_ComboTooltipSectionRow& SectionRow : VA_ComboGraphPresentation::GetTooltipSectionRows(Content))
				{
					const TCHAR* Names[] = {TEXT("None"), TEXT("Movement"), TEXT("TargetAndWarp"), TEXT("Collision"), TEXT("Debug")};
					Text += FString::Printf(TEXT("[%s %s]"), Names[static_cast<int32>(SectionRow.Key)], Names[static_cast<int32>(SectionRow.Value)]);
				}
				return Text;
			};

			FVA_ComboTooltipContent Content;
			Content.Movement.Add(Row);
			Content.Debug.Add(Row);
			ASSERT_THAT(AreEqual(FString(TEXT("[Movement Debug]")), Describe(Content), TEXT("no gap for hidden sections")));

			Content.Collision.Add(Row);
			ASSERT_THAT(AreEqual(FString(TEXT("[Movement Collision][Debug None]")), Describe(Content), TEXT("in order, and the last one spans its row")));

			Content.TargetAndWarp.Add(Row);
			ASSERT_THAT(AreEqual(FString(TEXT("[Movement TargetAndWarp][Collision Debug]")), Describe(Content)));
		}

		// The open editor lays out chips after the live check, outlines rules with issues, and relays them out when the key display changes
		TEST_METHOD(ChipsFollowValidationAndKeyDisplay)
		{
			UVA_ComboEditorSettings::Get()->SetKeyDisplay(EVA_ComboKeyDisplay::Action);
			Asset.Reset(NewTestAsset());
			Asset->KeyDisplayMappingContext = Context;
			Asset->ActivationInput = Attack;
			UEdGraph* Graph = NewEditorGraph(*Asset);
			Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), LoadMontage(TEXT("AM_VA_Test_A")), {MakeRule(Attack), MakeRule(Attack)});
			UVA_EdGraphEndNode* End = AddNode<UVA_EdGraphEndNode>(*Graph, FVector2f(700.f, 0.f));
			Connect(GetOutputs(*FindStartNode(*Graph))[0], *A);
			for (UEdGraphPin* Output : GetOutputs(*A))
			{
				Connect(Output, *End);
			}
			FVA_GraphAssetEditorApp::WriteGraphToAsset(*Graph, *Asset);
			ASSERT_THAT(IsNotNull(OpenEditor(*Asset)));

			TestCommandBuilder
				.Until(TEXT("the live check lays out the chips"),
					[this]()
					{
						const FVA_GraphAssetEditorApp* App = FindEditor(*Asset);
						return App && FindChip(*App, TEXT("A"), 1) != nullptr;
					})
				.Then(
					[this]()
					{
						FVA_GraphAssetEditorApp* App = FindEditor(*Asset);
						ASSERT_THAT(IsTrue(
							FindChip(*App, TEXT("A"), 0)->Model.Key.Text == TEXT("VA_TestAttack") && !FindChip(*App, TEXT("A"), 0)->Model.Issue.IsSet()));
						const FVA_ComboChipCache::FChip* Shadowed = FindChip(*App, TEXT("A"), 1);
						ASSERT_THAT(IsTrue(Shadowed->Model.Issue.Get(EVA_GraphIssueSeverity::Warning) == EVA_GraphIssueSeverity::Error
											   && Shadowed->Border == VA_ComboGraphColors::Error,
							TEXT("the shadowed rule's chip is outlined in red")));
						ASSERT_THAT(IsTrue(Shadowed->ToolTip.ToString().Contains(TEXT("Left Mouse Button")), TEXT("the chip tooltip lists the mappings")));

						UVA_ComboEditorSettings::Get()->SetKeyDisplay(EVA_ComboKeyDisplay::KeyboardMouse);
						ASSERT_THAT(AreEqual(FString(TEXT("LMB|+1")), JoinSegments(*FindChip(*App, TEXT("A"), 0)), TEXT("keyboard and mouse")));
						UVA_ComboEditorSettings::Get()->SetKeyDisplay(EVA_ComboKeyDisplay::Gamepad);
						ASSERT_THAT(IsTrue(FindChip(*App, TEXT("A"), 0)->Model.Key.Text == TEXT("A") && FindChip(*App, TEXT("A"), 0)->Model.Key.bFaceButton));

						// The rule selection that a chip click makes
						UVA_EdGraphNode* LiveA = FindNamedNode(App->GetWorkingGraph(), TEXT("A"));
						App->SelectRule(*LiveA, 1);
						ASSERT_THAT(AreEqual(1, App->GetSelectedRuleIndex()));
						ASSERT_THAT(IsTrue(App->GetChipCache()->SelectedPin == FindChipPin(*App, TEXT("A"), 1), TEXT("the chip shows as selected")));
						const TArray<TWeakObjectPtr<UObject>>& Selected = App->GetSelectedNodeDetailView()->GetSelectedObjects();
						ASSERT_THAT(IsTrue(Selected.Num() == 1 && Selected[0].Get() == LiveA->GetNodeInfo(), TEXT("Details shows the rule's node")));

						const FVA_ComboTooltipContent Tooltip = SVA_ComboNodeTooltip::MakeContent(*LiveA);
						ASSERT_THAT(IsTrue(Tooltip.Rules.Num() == 2 && Tooltip.Rules[0].Chip.Key.Text == TEXT("A") && Tooltip.Problems.Num() > 0));

						// Selecting the node by other means clears the rule
						App->GetWorkingGraphUi()->ClearSelectionSet();
						ASSERT_THAT(IsTrue(App->GetSelectedRuleIndex() == INDEX_NONE && App->GetChipCache()->SelectedPin == nullptr));
					});
		}

		// The Frame Data rows of content combos give the times of the runtime's timing functions, and on rule rows the leave time the server checks
		TEST_METHOD(FrameDataRowsFollowTimingFunctions)
		{
			using namespace VA_ComboFrameData;
			const TCHAR* GraphNames[] = {TEXT("CG_VA_Basic"), TEXT("CG_VA_Charge"), TEXT("CG_VA_Event")};
			TArray<TSharedPtr<FVA_ComboFrameDataRow>> Rows[UE_ARRAY_COUNT(GraphNames)];
			for (int32 GraphIndex = 0; GraphIndex < UE_ARRAY_COUNT(GraphNames); ++GraphIndex)
			{
				const TCHAR* GraphName = GraphNames[GraphIndex];
				const UVA_GraphAsset* Graph = LoadGraph(GraphName);
				ASSERT_THAT(IsNotNull(Graph, GraphName));
				FVA_GraphValidationInput Input;
				Input.Nodes = Graph->Nodes;
				Input.OutputTargets = Graph->OutputTargets;
				Input.StartNodeIndex = Graph->StartNodeIndex;
				MakeRows(Input, Rows[GraphIndex]);

				// A node row, then a row per rule
				const TArray<TSharedPtr<FVA_ComboFrameDataRow>>& GraphRows = Rows[GraphIndex];
				int32 RowIndex = 0;
				for (int32 NodeIndex = 0; NodeIndex < Graph->Nodes.Num(); ++NodeIndex)
				{
					const UVA_GraphNodeInfo* Info = Cast<UVA_GraphNodeInfo>(Graph->Nodes[NodeIndex].NodeInfo);
					if (Graph->Nodes[NodeIndex].NodeType != EVA_GraphNodeType::ComboNode || !Info)
					{
						continue;
					}

					ASSERT_THAT(IsTrue(Info->Montage && GraphRows.IsValidIndex(RowIndex + Info->Transitions.Num()), GraphName));
					const float Rate = UVA_GraphAsset::GetNodePlayRate(*Info);
					const FVA_ComboFrameDataRow& NodeRow = *GraphRows[RowIndex++];
					ASSERT_THAT(IsTrue(NodeRow.NodeIndex == NodeIndex && NodeRow.RuleIndex == INDEX_NONE && NodeRow.NodeGuid == Info->NodeGuid, GraphName));
					const float Played = UVA_GraphAsset::VisitPlayedRanges(*Info->Montage, 0.f, [](float, float, float) {});
					ASSERT_THAT(IsNear(Played / Rate, NodeRow.Length, 1e-4f, GraphName));
					ASSERT_THAT(IsNear(UVA_GraphAsset::GetBlendOutStartTime(Info->Montage, Rate), NodeRow.BlendOutStart, 1e-4f, GraphName));
					ASSERT_THAT(IsTrue(NodeRow.BufferTime == Info->InputBufferTime, GraphName));
					for (const FVector2f& Window : NodeRow.Windows)
					{
						ASSERT_THAT(
							IsTrue(Window.X >= 0.f && Window.X < Window.Y && Window.Y <= NodeRow.Length + 1e-4f, TEXT("a window inside the played time")));
					}

					for (int32 RuleIndex = 0; RuleIndex < Info->Transitions.Num(); ++RuleIndex)
					{
						const FVA_NodeTransitionRule& Rule = Info->Transitions[RuleIndex];
						const FVA_ComboFrameDataRow& RuleRow = *GraphRows[RowIndex++];
						ASSERT_THAT(IsTrue(RuleRow.NodeIndex == NodeIndex && RuleRow.RuleIndex == RuleIndex && RuleRow.NodeGuid == Info->NodeGuid, GraphName));
						ASSERT_THAT(IsNear(Graph->GetEarliestTransitionTime(NodeIndex, RuleIndex), RuleRow.EarliestLeave, 1e-4f, GraphName));
						ASSERT_THAT(IsNear(UVA_GraphAsset::GetEventNotifyTime(Info->Montage, Rule.GameplayEvent, Rate), RuleRow.EventTime, 1e-4f, GraphName));
						ASSERT_THAT(IsTrue(RuleRow.HoldTime == Rule.HoldTime && RuleRow.bHasEvent == Rule.GameplayEvent.IsValid(), GraphName));
					}
				}
				ASSERT_THAT(AreEqual(RowIndex, GraphRows.Num(), GraphName));
			}

			// CG_VA_Basic: A, B and C with one rule each. AM_VA_Test_A plays 0.867 s, has its window from 30 % to 70 % and blends out for its last 0.1 s.
			const TArray<TSharedPtr<FVA_ComboFrameDataRow>>& Basic = Rows[0];
			ASSERT_THAT(AreEqual(6, Basic.Num()));
			const FVA_ComboFrameDataRow& A = *Basic[0];
			ASSERT_THAT(AreEqual(FString(TEXT("A")), A.Name.ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("AM_VA_Test_A")), GetCellText(A, EVA_ComboFrameDataColumn::Montage, 60).ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("0.867 s (52 f)")), GetCellText(A, EVA_ComboFrameDataColumn::Length, 60).ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("0.260 to 0.607 s (16 to 36 f)")), GetCellText(A, EVA_ComboFrameDataColumn::Window, 60).ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("0.767 s (23 f)")), GetCellText(A, EVA_ComboFrameDataColumn::BlendOut, 30).ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("until the node ends")), GetCellText(A, EVA_ComboFrameDataColumn::Buffer, 60).ToString()));
			ASSERT_THAT(IsTrue(GetCellText(A, EVA_ComboFrameDataColumn::Leave, 60).IsEmpty(), TEXT("a node row has no leave time")));

			const FVA_ComboFrameDataRow& AToB = *Basic[1];
			ASSERT_THAT(AreEqual(FString(TEXT("1. VA_TestAttack to B")), AToB.Name.ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("0.260 s (16 f)")), GetCellText(AToB, EVA_ComboFrameDataColumn::Leave, 60).ToString(),
				TEXT("a window interrupt leaves when the window opens")));
			ASSERT_THAT(AreEqual(FString(TEXT("0.260 s (8 f)")), GetCellText(AToB, EVA_ComboFrameDataColumn::Leave, 30).ToString()));
			ASSERT_THAT(
				IsTrue(GetCellText(AToB, EVA_ComboFrameDataColumn::Length, 60).IsEmpty() && GetCellText(AToB, EVA_ComboFrameDataColumn::Event, 60).IsEmpty()
						   && GetCellText(AToB, EVA_ComboFrameDataColumn::Hold, 60).IsEmpty(),
					TEXT("a rule row has no node times, and this rule no event or hold")));
			ASSERT_THAT(AreEqual(FString(TEXT("1. auto to End")), Basic[5]->Name.ToString()));

			// CG_VA_Charge: A plays AM_VA_Test_Sections, whose S1 runs into S2 and ends the montage, so S3 and its window never play. A has a tap,
			// and holds of 0.5 and 1.0 s that interrupt at once.
			const TArray<TSharedPtr<FVA_ComboFrameDataRow>>& Charge = Rows[1];
			ASSERT_THAT(AreEqual(10, Charge.Num()));
			ASSERT_THAT(AreEqual(FString(TEXT("2.000 s (120 f)")), GetCellText(*Charge[0], EVA_ComboFrameDataColumn::Length, 60).ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("0.400 to 0.700 s (24 to 42 f), 1.400 to 1.700 s (84 to 102 f)")),
				GetCellText(*Charge[0], EVA_ComboFrameDataColumn::Window, 60).ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("1.900 s (114 f)")), GetCellText(*Charge[0], EVA_ComboFrameDataColumn::BlendOut, 60).ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("1.900 s (114 f)")), GetCellText(*Charge[1], EVA_ComboFrameDataColumn::Leave, 60).ToString(),
				TEXT("the tap waits for the blend-out")));
			ASSERT_THAT(IsTrue(GetCellText(*Charge[1], EVA_ComboFrameDataColumn::Hold, 60).IsEmpty(), TEXT("the tap has no hold")));
			ASSERT_THAT(AreEqual(FString(TEXT("0.500 s (30 f)")), GetCellText(*Charge[2], EVA_ComboFrameDataColumn::Hold, 60).ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("1.000 s (30 f)")), GetCellText(*Charge[3], EVA_ComboFrameDataColumn::Hold, 30).ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("0.000 s (0 f)")), GetCellText(*Charge[3], EVA_ComboFrameDataColumn::Leave, 60).ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("3. VA_TestAttack to D")), Charge[3]->Name.ToString()));

			// CG_VA_Event: A's rule waits for the parent test event, which AM_VA_Test_A's hit notify raises at 50 %, and leaves when A blends out
			const FVA_ComboFrameDataRow& OnEvent = *Rows[2][1];
			ASSERT_THAT(AreEqual(FString(TEXT("1. EVT Event to B")), OnEvent.Name.ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("0.433 s (26 f)")), GetCellText(OnEvent, EVA_ComboFrameDataColumn::Event, 60).ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("0.767 s (46 f)")), GetCellText(OnEvent, EVA_ComboFrameDataColumn::Leave, 60).ToString()));
		}

		// A rule row shows where the rule starts the node it enters, from that node's montage, and the rule's blend-in time
		TEST_METHOD(FrameDataEntryColumns)
		{
			using namespace VA_ComboFrameData;
			UVA_GraphAsset* Basic = CopyGraph(TEXT("CG_VA_Basic"));
			UAnimMontage* Sections = LoadMontage(TEXT("AM_VA_Test_Sections"));
			ASSERT_THAT(IsTrue(Basic && Sections));
			UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(Basic->GetNodeInfo(FindNode(*Basic, TEXT("A"))));
			UVA_GraphNodeInfo* InfoB = Cast<UVA_GraphNodeInfo>(Basic->GetNodeInfo(FindNode(*Basic, TEXT("B"))));
			ASSERT_THAT(IsTrue(InfoA && InfoB && InfoA->Transitions.Num() > 0 && InfoB->Transitions.Num() > 0));
			InfoB->Montage = Sections;
			InfoA->Transitions[0].StartSection = TEXT("S2");
			InfoA->Transitions[0].bOverrideBlendIn = true;
			InfoA->Transitions[0].BlendInTime = 0.05f;
			InfoB->Transitions[0].StartSection = TEXT("Missing");

			FVA_GraphValidationInput Input;
			Input.Nodes = Basic->Nodes;
			Input.OutputTargets = Basic->OutputTargets;
			Input.StartNodeIndex = Basic->StartNodeIndex;
			TArray<TSharedPtr<FVA_ComboFrameDataRow>> Rows;
			MakeRows(Input, Rows);

			// A, A's rule, B, B's rule, C, C's rule
			ASSERT_THAT(AreEqual(6, Rows.Num()));
			ASSERT_THAT(AreEqual(FString(TEXT("S2 at 1.000 s (60 f)")), GetCellText(*Rows[1], EVA_ComboFrameDataColumn::Start, 60).ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("0.050 s (3 f)")), GetCellText(*Rows[1], EVA_ComboFrameDataColumn::BlendIn, 60).ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("Missing, not on the montage")), GetCellText(*Rows[3], EVA_ComboFrameDataColumn::Start, 60).ToString()));
			ASSERT_THAT(IsTrue(GetCellText(*Rows[3], EVA_ComboFrameDataColumn::BlendIn, 60).IsEmpty(), TEXT("B's rule keeps C's own Blend In")));
			ASSERT_THAT(IsTrue(
				GetCellText(*Rows[0], EVA_ComboFrameDataColumn::Start, 60).IsEmpty() && GetCellText(*Rows[5], EVA_ComboFrameDataColumn::Start, 60).IsEmpty(),
				TEXT("a node row and a rule without a section")));
		}

		// The open editor's Frame Data tab gets A and its two rules from the live check. A row click selects the node, and on a rule row the rule.
		TEST_METHOD(FrameDataTabSelectsRows)
		{
			Asset.Reset(NewTestAsset());
			UEdGraph* Graph = NewEditorGraph(*Asset);
			Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), LoadMontage(TEXT("AM_VA_Test_A")), {MakeRule(Attack, true), MakeHold(Attack, 0.5f)});
			UVA_EdGraphEndNode* End = AddNode<UVA_EdGraphEndNode>(*Graph, FVector2f(700.f, 0.f));
			Connect(GetOutputs(*FindStartNode(*Graph))[0], *A);
			for (UEdGraphPin* Output : GetOutputs(*A))
			{
				Connect(Output, *End);
			}
			FVA_GraphAssetEditorApp::WriteGraphToAsset(*Graph, *Asset);
			ASSERT_THAT(IsNotNull(OpenEditor(*Asset)));

			TestCommandBuilder
				.Until(TEXT("the live check builds the rows"),
					[this]()
					{
						const FVA_GraphAssetEditorApp* App = FindEditor(*Asset);
						return App && App->GetFrameDataRows().Num() == 3;
					})
				.Then(
					[this]()
					{
						FVA_GraphAssetEditorApp* App = FindEditor(*Asset);
						const TArray<TSharedPtr<FVA_ComboFrameDataRow>>& Rows = App->GetFrameDataRows();
						ASSERT_THAT(AreEqual(FString(TEXT("2. VA_TestAttack to End")), Rows[2]->Name.ToString()));
						ASSERT_THAT(
							AreEqual(FString(TEXT("0.500 s (30 f)")), VA_ComboFrameData::GetCellText(*Rows[2], EVA_ComboFrameDataColumn::Hold, 60).ToString()));

						UVA_EdGraphNode* LiveA = FindNamedNode(App->GetWorkingGraph(), TEXT("A"));
						App->SelectFrameDataRow(*Rows[2]);
						const FGraphPanelSelectionSet RuleSelection = App->GetWorkingGraphUi()->GetSelectedNodes();
						ASSERT_THAT(IsTrue(RuleSelection.Num() == 1 && RuleSelection.Contains(LiveA), TEXT("a rule row selects its node")));
						ASSERT_THAT(AreEqual(1, App->GetSelectedRuleIndex(), TEXT("and its rule")));

						App->SelectFrameDataRow(*Rows[0]);
						const FGraphPanelSelectionSet NodeSelection = App->GetWorkingGraphUi()->GetSelectedNodes();
						ASSERT_THAT(IsTrue(NodeSelection.Num() == 1 && NodeSelection.Contains(LiveA) && App->GetSelectedRuleIndex() == INDEX_NONE,
							TEXT("a node row selects the node and no rule")));
					});
		}

		// A link's title names the graph it links to, and the node it enters unless that is the graph's first node. Frame Data rule rows name the
		// node a link enters with its graph.
		TEST_METHOD(LinkTitlesAndRows)
		{
			const UVA_GraphAsset* Link = LoadGraph(TEXT("CG_VA_Link"));
			ASSERT_THAT(IsNotNull(Link));
			FVA_GraphValidationInput Input;
			Input.Asset = Link;
			Input.Nodes = Link->Nodes;
			Input.OutputTargets = Link->OutputTargets;
			Input.StartNodeIndex = Link->StartNodeIndex;

			const UVA_GraphTransitionNodeInfo* L1 = Cast<UVA_GraphTransitionNodeInfo>(Link->GetNodeInfo(FindNode(*Link, TEXT("L1"))));
			const UVA_GraphTransitionNodeInfo* L2 = Cast<UVA_GraphTransitionNodeInfo>(Link->GetNodeInfo(FindNode(*Link, TEXT("L2"))));
			ASSERT_THAT(IsTrue(L1 && L2));
			ASSERT_THAT(AreEqual(FString(TEXT("CG_VA_LinkTarget")), VA_GraphValidation::GetLinkLabel(Input, *L1).ToString(), TEXT("the first node")));
			ASSERT_THAT(AreEqual(FString(TEXT("CG_VA_LinkTarget: F2")), VA_GraphValidation::GetLinkLabel(Input, *L2).ToString()));

			// A, then a row per rule
			TArray<TSharedPtr<FVA_ComboFrameDataRow>> Rows;
			VA_ComboFrameData::MakeRows(Input, Rows);
			ASSERT_THAT(AreEqual(3, Rows.Num()));
			ASSERT_THAT(IsTrue(Rows[1]->Name.ToString().EndsWith(TEXT(" to CG_VA_LinkTarget: F1")), Rows[1]->Name.ToString()));
			ASSERT_THAT(IsTrue(Rows[2]->Name.ToString().EndsWith(TEXT(" to CG_VA_LinkTarget: F2")), Rows[2]->Name.ToString()));
		}
	};

	// Whether two montages of the instance are both between no weight and full weight
	bool IsBlendingMontages(const UAnimInstance& Instance)
	{
		int32 NumBlending = 0;
		for (const FAnimMontageInstance* MontageInstance : Instance.MontageInstances)
		{
			const float Weight = MontageInstance ? MontageInstance->GetWeight() : 0.f;
			NumBlending += Weight > 0.05f && Weight < 0.95f ? 1 : 0;
		}
		return NumBlending >= 2;
	}

	bool IsSameOrder(TConstArrayView<int32> Actual, TConstArrayView<int32> Expected)
	{
		if (Actual.Num() != Expected.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < Actual.Num(); ++Index)
		{
			if (Actual[Index] != Expected[Index])
			{
				return false;
			}
		}
		return true;
	}

	// The preview's planning: path order, the schedule from the runtime's timing helpers and the skeleton check. The toolkit cases play the Preview
	// tab of an open editor.
	TEST_CLASS_WITH_FLAGS(Preview, "VA.ComboSequencer.Editor", ComboTestFlags)
	{
		TStrongObjectPtr<UVA_GraphAsset> Asset;
		TStrongObjectPtr<UEdGraph> Graph;
		UVA_EdGraphStartNode* Start = nullptr;
		UVA_EdGraphEndNode* End = nullptr;
		UInputAction* Attack = nullptr;
		UAnimMontage* MontageA = nullptr;
		UAnimMontage* MontageB = nullptr;
		UAnimMontage* MontageC = nullptr;

		BEFORE_EACH()
		{
			Asset.Reset(NewTestAsset());
			Graph.Reset(NewEditorGraph(*Asset));
			Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
			Start = FindStartNode(*Graph);
			End = AddNode<UVA_EdGraphEndNode>(*Graph, FVector2f(1500.f, 0.f));
			Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
			MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
			MontageB = LoadMontage(TEXT("AM_VA_Test_B"));
			MontageC = LoadMontage(TEXT("AM_VA_Test_C"));
			ASSERT_THAT(IsTrue(Start && End && Attack && MontageA && MontageB && MontageC));
			SavedKeyDisplay = UVA_ComboEditorSettings::Get()->KeyDisplay;
		}

		AFTER_EACH()
		{
			UVA_ComboEditorSettings::Get()->SetKeyDisplay(SavedKeyDisplay);
			if (UVA_GraphAsset* Opened = ContentAsset.Get())
			{
				CloseEditors(*Opened);
			}
			if (Asset)
			{
				CloseEditors(*Asset);
				Asset->ClearFlags(RF_Standalone);
			}
			ResetUndoBuffer();
		}

		EVA_ComboKeyDisplay SavedKeyDisplay = EVA_ComboKeyDisplay::Action;

		// The asset's arrays after writing Graph. Writing again invalidates the views.
		FVA_GraphValidationInput Write()
		{
			FVA_GraphAssetEditorApp::WriteGraphToAsset(*Graph, *Asset);
			FVA_GraphValidationInput Input;
			Input.Nodes = Asset->Nodes;
			Input.OutputTargets = Asset->OutputTargets;
			Input.StartNodeIndex = Asset->StartNodeIndex;
			Input.PreviewMesh = Asset->PreviewMesh;
			return Input;
		}

		// The flattened indices, which follow the editor graph order
		TArray<int32> Indices(std::initializer_list<const UEdGraphNode*> Nodes) const
		{
			TArray<int32> Result;
			for (const UEdGraphNode* Node : Nodes)
			{
				Result.Add(Graph->Nodes.IndexOfByKey(Node));
			}
			return Result;
		}

		FVA_ComboPreviewPath FindPath(std::initializer_list<const UEdGraphNode*> Selected)
		{
			const FVA_GraphValidationInput Input = Write();
			return VA_ComboPreviewPlan::FindPath(Input, Indices(Selected));
		}

		void Chain(UEdGraphNode & From, int32 RuleIndex, UEdGraphNode & To)
		{
			Connect(GetOutputs(From)[RuleIndex], To);
		}

		static UVA_GraphNodeInfo* NewInfo(UAnimMontage * Montage, float Speed = 1.f)
		{
			UVA_GraphNodeInfo* Info = NewObject<UVA_GraphNodeInfo>(GetTransientPackage());
			Info->Montage = Montage;
			Info->Speed = Speed;
			return Info;
		}

		// Writes Graph and opens the editor on it with a clean package
		FVA_GraphAssetEditorApp* OpenWritten()
		{
			FVA_GraphAssetEditorApp::WriteGraphToAsset(*Graph, *Asset);
			Asset->GetPackage()->SetDirtyFlag(false);
			return OpenEditor(*Asset);
		}

		// Adds the named nodes of the open editor to the graph selection one by one, as Ctrl clicks do
		bool SelectLive(FVA_GraphAssetEditorApp & App, std::initializer_list<const TCHAR*> Names)
		{
			for (const TCHAR* Name : Names)
			{
				UVA_EdGraphNode* Node = FindNamedNode(App.GetWorkingGraph(), Name);
				if (!Node)
				{
					return false;
				}
				App.GetWorkingGraphUi()->SetNodeSelection(Node, true);
			}
			return true;
		}

		TEST_METHOD(PathFollowsDirectLinks)
		{
			// A's first rule ends the combo, its second and third lead to B
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {MakeRule(Attack), MakeRule(Attack, true), MakeRule(Attack)});
			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), MontageB, {MakeRule(Attack)}, 600.f);
			UVA_EdGraphNode* C = AddComboNode(*Graph, TEXT("C"), MontageC, {FVA_NodeTransitionRule()}, 900.f);
			Chain(*Start, 0, *A);
			Chain(*A, 0, *End);
			Chain(*A, 1, *B);
			Chain(*A, 2, *B);
			Chain(*B, 0, *C);
			Chain(*C, 0, *End);

			const FVA_ComboPreviewPath Path = FindPath({C, Start, A, End, B});
			ASSERT_THAT(IsTrue(Path.Break == EVA_ComboPreviewBreak::None && !Path.bCycle));
			ASSERT_THAT(IsTrue(IsSameOrder(Path.Nodes, Indices({A, B, C})), TEXT("the selection plays in path order without Start and End")));
			ASSERT_THAT(IsTrue(IsSameOrder(Path.Rules, {1, 0}), TEXT("each pair uses its first linking rule")));

			const FVA_ComboPreviewPlan Plan = VA_ComboPreviewPlan::MakePlan(Write(), Indices({A, B, C}));
			ASSERT_THAT(IsTrue(Plan.Error.IsEmpty() && Plan.Steps.Num() == 3 && Plan.Mesh));
			ASSERT_THAT(IsTrue(Plan.Steps[0].TransitionText.ToString().StartsWith(TEXT("A \u2192 B, transition 2: window open at")),
				*Plan.Steps[0].TransitionText.ToString()));
			ASSERT_THAT(IsTrue(Plan.Steps[1].TransitionText.ToString().StartsWith(TEXT("B \u2192 C, transition 1: blend-out start at")),
				*Plan.Steps[1].TransitionText.ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("B (2 of 3)")), Plan.Steps[1].StatusText.ToString()));
			ASSERT_THAT(IsNear(Plan.Steps[2].NextStartTime + MontageC->BlendOut.GetBlendTime() + 0.5f, Plan.RestartTime, 1e-4f,
				TEXT("a loop starts again after the last blend-out and a pause")));
		}

		TEST_METHOD(PathHopsThroughTransitionNodes)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {MakeRule(Attack, true)});
			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), MontageB, {FVA_NodeTransitionRule()}, 900.f);
			UVA_EdGraphTransitionNode* Hop = AddNode<UVA_EdGraphTransitionNode>(*Graph, FVector2f(600.f, 0.f));
			CastChecked<UVA_GraphTransitionNodeInfo>(Hop->GetNodeInfo())->TargetNodeGuid = B->GetNodeInfo()->NodeGuid;
			Chain(*Start, 0, *A);
			Chain(*A, 0, *Hop);
			Chain(*B, 0, *End);

			const FVA_ComboPreviewPath Path = FindPath({B, Hop, A});
			ASSERT_THAT(IsTrue(Path.Break == EVA_ComboPreviewBreak::None));
			ASSERT_THAT(IsTrue(IsSameOrder(Path.Nodes, Indices({A, B})) && IsSameOrder(Path.Rules, {0}), TEXT("A reaches B through the transition node")));

			const FVA_ComboPreviewPath Single = FindPath({Hop, A});
			ASSERT_THAT(IsTrue(IsSameOrder(Single.Nodes, Indices({A})) && Single.Rules.IsEmpty(), TEXT("one combo node plays alone")));
		}

		TEST_METHOD(PathBreaks)
		{
			// A -> B -> C, and A's second rule -> D
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {MakeRule(Attack, true), MakeRule(Attack)});
			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), MontageB, {MakeRule(Attack, true)}, 600.f);
			UVA_EdGraphNode* C = AddComboNode(*Graph, TEXT("C"), MontageC, {FVA_NodeTransitionRule()}, 900.f);
			UVA_EdGraphNode* D = AddComboNode(*Graph, TEXT("D"), MontageC, {FVA_NodeTransitionRule()}, 900.f);
			Chain(*Start, 0, *A);
			Chain(*A, 0, *B);
			Chain(*A, 1, *D);
			Chain(*B, 0, *C);
			Chain(*C, 0, *End);
			Chain(*D, 0, *End);

			const FVA_ComboPreviewPath Gap = FindPath({A, C});
			ASSERT_THAT(IsTrue(Gap.Break == EVA_ComboPreviewBreak::Gap && Gap.Nodes.IsEmpty(), TEXT("a skipped node is a gap")));
			ASSERT_THAT(IsTrue(Gap.BreakFrom == Indices({A})[0] && Gap.BreakTo == Indices({C})[0]));

			const FVA_ComboPreviewPath Branch = FindPath({D, B, A});
			ASSERT_THAT(IsTrue(Branch.Break == EVA_ComboPreviewBreak::Branch && Branch.Nodes.IsEmpty(), TEXT("two rules of A make two branches")));
			ASSERT_THAT(IsTrue(Branch.BreakFrom == Indices({B})[0] && Branch.BreakTo == Indices({D})[0]));

			const FVA_ComboPreviewPlan Plan = VA_ComboPreviewPlan::MakePlan(Write(), Indices({A, B, D}));
			ASSERT_THAT(IsTrue(Plan.Steps.IsEmpty() && Plan.Error.ToString() == TEXT("B and D are not on one path"), *Plan.Error.ToString()));
			ASSERT_THAT(IsTrue(Plan.ErrorDetail.ToString().Contains(TEXT("Nothing plays"))));
		}

		TEST_METHOD(PathCycleStartsNearestStart)
		{
			// A -> B -> C -> A, and Start leads to B
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {MakeRule(Attack, true)});
			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), MontageB, {MakeRule(Attack, true)}, 600.f);
			UVA_EdGraphNode* C = AddComboNode(*Graph, TEXT("C"), MontageC, {MakeRule(Attack, true)}, 900.f);
			Chain(*Start, 0, *B);
			Chain(*A, 0, *B);
			Chain(*B, 0, *C);
			Chain(*C, 0, *A);

			const FVA_ComboPreviewPath Path = FindPath({A, B, C});
			ASSERT_THAT(IsTrue(Path.Break == EVA_ComboPreviewBreak::None && Path.bCycle));
			ASSERT_THAT(IsTrue(IsSameOrder(Path.Nodes, Indices({B, C, A})), TEXT("the cycle starts at the node nearest Start")));
		}

		TEST_METHOD(ScheduleWindowAndBlendOut)
		{
			const float Length = MontageA->GetPlayLength();
			UVA_GraphNodeInfo* Info = NewInfo(MontageA);

			const FVA_NodeTransitionRule WindowRule = MakeRule(Attack, true);
			const FVA_ComboPreviewStep WindowStep = VA_ComboPreviewPlan::MakeStep(*Info, &WindowRule);
			ASSERT_THAT(IsTrue(WindowStep.Timing == EVA_ComboPreviewTiming::Window && !WindowStep.bEstimated));
			ASSERT_THAT(IsNear(0.3f * Length, WindowStep.NextStartTime, 1e-3f, TEXT("the next node starts as the window opens")));
			ASSERT_THAT(IsTrue(WindowStep.Montage == MontageA && WindowStep.Speed == 1.f && WindowStep.PlayRate == 1.f));
			ASSERT_THAT(IsTrue(WindowStep.StartPosition == 0.f && WindowStep.StartSection == FName(TEXT("Default")), TEXT("the executor starts at 0")));

			const FVA_NodeTransitionRule NodeEndRule = MakeRule(Attack);
			const FVA_ComboPreviewStep BlendOutStep = VA_ComboPreviewPlan::MakeStep(*Info, &NodeEndRule);
			ASSERT_THAT(IsTrue(BlendOutStep.Timing == EVA_ComboPreviewTiming::BlendOut && !BlendOutStep.bEstimated));
			ASSERT_THAT(
				IsNear(Length - MontageA->GetDefaultBlendOutTime(), BlendOutStep.NextStartTime, 1e-3f, TEXT("a node-end rule waits for the blend-out")));

			const FVA_ComboPreviewStep LastStep = VA_ComboPreviewPlan::MakeStep(*Info, nullptr);
			ASSERT_THAT(IsTrue(LastStep.Timing == EVA_ComboPreviewTiming::BlendOut));
			ASSERT_THAT(IsNear(BlendOutStep.NextStartTime, LastStep.NextStartTime, 1e-4f));

			// A rule taken only on its event waits for the event's notify, which comes after the window opens
			FVA_NodeTransitionRule WindowEvent;
			WindowEvent.GameplayEvent = VA_ComboSequencerTestTags::Event_Hit;
			WindowEvent.bTransitionInterrupts = true;
			WindowEvent.bInterruptRequiresTransitionWindow = true;
			const FVA_ComboPreviewStep WindowEventStep = VA_ComboPreviewPlan::MakeStep(*Info, &WindowEvent);
			ASSERT_THAT(IsTrue(WindowEventStep.Timing == EVA_ComboPreviewTiming::Event && !WindowEventStep.bEstimated));
			ASSERT_THAT(IsNear(0.5f * Length, WindowEventStep.NextStartTime, 1e-3f, TEXT("the event notify, not the window")));

			// Without a window the runtime takes the window rule when the node ends
			UAnimMontage* NoNotifies = CopyMontage(*MontageA);
			NoNotifies->Notifies.Reset();
			Info->Montage = NoNotifies;
			const FVA_ComboPreviewStep NoWindowStep = VA_ComboPreviewPlan::MakeStep(*Info, &WindowRule);
			ASSERT_THAT(IsTrue(NoWindowStep.Timing == EVA_ComboPreviewTiming::BlendOut && !NoWindowStep.bEstimated));
			ASSERT_THAT(IsNear(UVA_GraphAsset::GetBlendOutStartTime(NoNotifies, 1.f), NoWindowStep.NextStartTime, 1e-4f, TEXT("the blend-out start")));
		}

		TEST_METHOD(ScheduleInterruptWithoutWindow)
		{
			const float Length = MontageA->GetPlayLength();
			UVA_GraphNodeInfo* Info = NewInfo(MontageA);

			FVA_NodeTransitionRule HitEvent;
			HitEvent.GameplayEvent = VA_ComboSequencerTestTags::Event_Hit;
			HitEvent.bTransitionInterrupts = true;
			HitEvent.bInterruptRequiresTransitionWindow = false;
			const FVA_ComboPreviewStep EventStep = VA_ComboPreviewPlan::MakeStep(*Info, &HitEvent);
			ASSERT_THAT(IsTrue(EventStep.Timing == EVA_ComboPreviewTiming::Event && EventStep.bEstimated, TEXT("an event rule waits for its combo event")));
			ASSERT_THAT(IsNear(0.5f * Length, EventStep.NextStartTime, 1e-3f));

			FVA_NodeTransitionRule Press = MakeRule(Attack);
			Press.bTransitionInterrupts = true;
			const FVA_ComboPreviewStep PressStep = VA_ComboPreviewPlan::MakeStep(*Info, &Press);
			ASSERT_THAT(IsTrue(PressStep.Timing == EVA_ComboPreviewTiming::Window && PressStep.bEstimated, TEXT("a press waits for the window")));
			ASSERT_THAT(IsNear(0.3f * Length, PressStep.NextStartTime, 1e-3f));

			UAnimMontage* NoNotifies = CopyMontage(*MontageA);
			NoNotifies->Notifies.Reset();
			Info->Montage = NoNotifies;
			const FVA_ComboPreviewStep FallbackStep = VA_ComboPreviewPlan::MakeStep(*Info, &HitEvent);
			ASSERT_THAT(IsTrue(FallbackStep.Timing == EVA_ComboPreviewTiming::BlendOut && FallbackStep.bEstimated, TEXT("then the blend-out start")));
			ASSERT_THAT(IsNear(UVA_GraphAsset::GetBlendOutStartTime(NoNotifies, 1.f), FallbackStep.NextStartTime, 1e-4f));
		}

		TEST_METHOD(ScheduleRateAndSections)
		{
			UAnimMontage* Scaled = CopyMontage(*MontageA);
			Scaled->RateScale = 1.5f;
			UVA_GraphNodeInfo* Info = NewInfo(Scaled, 2.f);
			const FVA_NodeTransitionRule WindowRule = MakeRule(Attack, true);
			const FVA_ComboPreviewStep Step = VA_ComboPreviewPlan::MakeStep(*Info, &WindowRule);
			ASSERT_THAT(IsTrue(Step.Speed == 2.f, TEXT("Montage_Play gets the node speed")));
			ASSERT_THAT(IsNear(3.f, Step.PlayRate, 1e-4f, TEXT("the play rate is the speed times the montage's rate scale")));
			ASSERT_THAT(IsNear(0.3f * Scaled->GetPlayLength() / 3.f, Step.NextStartTime, 1e-3f));

			// S1 plays into S2, which ends the montage, so the chain is 2 s of the 3 s montage
			UAnimMontage* Sections = LoadMontage(TEXT("AM_VA_Test_Sections"));
			ASSERT_THAT(IsNotNull(Sections));
			Info->Montage = Sections;
			Info->Speed = 1.f;
			const FVA_ComboPreviewStep SectionStep = VA_ComboPreviewPlan::MakeStep(*Info, nullptr);
			ASSERT_THAT(IsTrue(SectionStep.StartSection == FName(TEXT("S1")) && SectionStep.StartPosition == 0.f));
			ASSERT_THAT(IsNear(2.f - Sections->GetDefaultBlendOutTime(), SectionStep.NextStartTime, 1e-3f, TEXT("the blend-out follows the section chain")));
		}

		// The rule that enters a node sets where its montage starts and how long it blends in, and the schedule times the node from there. The
		// scene stops the node before over the same time.
		TEST_METHOD(ScheduleEntrySectionAndBlend)
		{
			UAnimMontage* Sections = LoadMontage(TEXT("AM_VA_Test_Sections"));
			ASSERT_THAT(IsNotNull(Sections));
			FVA_NodeTransitionRule Entry = MakeRule(Attack, true);
			Entry.StartSection = TEXT("S2");
			Entry.bOverrideBlendIn = true;
			Entry.BlendInTime = 0.05f;

			const UVA_GraphNodeInfo* Info = NewInfo(Sections);
			const FVA_ComboPreviewStep Step = VA_ComboPreviewPlan::MakeStep(*Info, nullptr, &Entry);
			ASSERT_THAT(IsTrue(Step.StartSection == FName(TEXT("S2")) && Step.StartPosition == 1.f && Step.BlendInTime == 0.05f));
			ASSERT_THAT(IsNear(UVA_GraphAsset::GetBlendOutStartTime(Sections, 1.f, 1.f), Step.NextStartTime, 1e-4f, TEXT("S2 alone plays")));

			FVA_NodeTransitionRule Missing = Entry;
			Missing.StartSection = TEXT("Missing");
			Missing.bOverrideBlendIn = false;
			const FVA_ComboPreviewStep Fallback = VA_ComboPreviewPlan::MakeStep(*Info, nullptr, &Missing);
			ASSERT_THAT(IsTrue(Fallback.StartPosition == 0.f && Fallback.StartSection == FName(TEXT("S1")) && Fallback.BlendInTime < 0.f,
				TEXT("a section the montage does not have starts at the montage start")));

			// In a plan the rule between two selected nodes enters the second
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {Entry});
			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), Sections, {FVA_NodeTransitionRule()}, 600.f);
			Chain(*Start, 0, *A);
			Chain(*A, 0, *B);
			Chain(*B, 0, *End);
			FVA_GraphAssetEditorApp* App = OpenWritten();
			ASSERT_THAT(IsTrue(App && App->GetPreviewScene()));
			ASSERT_THAT(IsTrue(SelectLive(*App, {TEXT("A"), TEXT("B")})));
			FVA_ComboPreviewScene& Scene = *App->GetPreviewScene();
			const FVA_ComboPreviewPlan& Plan = Scene.GetPlan();
			ASSERT_THAT(IsTrue(Plan.Steps.Num() == 2 && Plan.Steps[0].StartPosition == 0.f && Plan.Steps[0].BlendInTime < 0.f, TEXT("A has no entry rule")));
			ASSERT_THAT(IsTrue(Plan.Steps[1].StartPosition == 1.f && Plan.Steps[1].BlendInTime == 0.05f, TEXT("A's rule enters B")));

			// B starts at S2 and blends in over 0.05 s, and A blends out over the same time
			UAnimSingleNodeInstance* Instance = Scene.GetAnimInstance();
			ASSERT_THAT(IsNotNull(Instance));
			ASSERT_THAT(IsTrue(TickUntil(Scene, 2.f, [Instance, Sections]() { return Instance->GetCurrentActiveMontage() == Sections; }), TEXT("B starts")));
			const float Position = Instance->Montage_GetPosition(Sections);
			ASSERT_THAT(IsTrue(Position >= 1.f && Position < 1.1f, FString::Printf(TEXT("B plays from S2, at %.3f"), Position)));
			ASSERT_THAT(IsNear(0.05f, Instance->Montage_GetBlendTime(Sections), 1e-4f, TEXT("B blends in over the rule's time")));
			const FAnimMontageInstance* Leaving = Instance->GetInstanceForMontage(MontageA);
			ASSERT_THAT(IsTrue(Leaving && Leaving->IsStopped() && FMath::IsNearlyEqual(Leaving->GetBlendTime(), 0.05f), TEXT("A blends out over it too")));
		}

		// A charged rule assumes the press at the node's start and the release at its hold time. The next node starts at the release or at the
		// rule's usual earliest time, whichever is later, and the overlay says which hold it assumes.
		TEST_METHOD(ScheduleChargedTransition)
		{
			UAnimMontage* Sections = LoadMontage(TEXT("AM_VA_Test_Sections"));
			ASSERT_THAT(IsNotNull(Sections));
			const UVA_GraphNodeInfo* Info = NewInfo(Sections);

			const FVA_NodeTransitionRule Interrupt = MakeHold(Attack, 0.5f);
			const FVA_ComboPreviewStep Released = VA_ComboPreviewPlan::MakeStep(*Info, &Interrupt);
			ASSERT_THAT(IsTrue(Released.Timing == EVA_ComboPreviewTiming::Release && Released.HoldTime == 0.5f && !Released.bEstimated));
			ASSERT_THAT(IsNear(0.5f, Released.NextStartTime, 1e-4f, TEXT("an interrupt without a window goes at the release")));

			// S1's window opens at 0.4 s
			FVA_NodeTransitionRule Windowed = MakeHold(Attack, 0.2f);
			Windowed.bInterruptRequiresTransitionWindow = true;
			const FVA_ComboPreviewStep WindowStep = VA_ComboPreviewPlan::MakeStep(*Info, &Windowed);
			ASSERT_THAT(IsTrue(WindowStep.Timing == EVA_ComboPreviewTiming::Window && WindowStep.HoldTime == 0.2f));
			ASSERT_THAT(IsNear(0.4f, WindowStep.NextStartTime, 1e-3f, TEXT("a release before the window waits for it")));

			FVA_NodeTransitionRule AtEnd = MakeHold(Attack, 0.5f);
			AtEnd.bTransitionInterrupts = false;
			const FVA_ComboPreviewStep EndStep = VA_ComboPreviewPlan::MakeStep(*Info, &AtEnd);
			ASSERT_THAT(IsTrue(EndStep.Timing == EVA_ComboPreviewTiming::BlendOut));
			ASSERT_THAT(IsNear(UVA_GraphAsset::GetBlendOutStartTime(Sections, 1.f), EndStep.NextStartTime, 1e-3f, TEXT("a node-end rule waits for the end")));

			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), Sections, {MakeHold(Attack, 0.f), MakeHold(Attack, 0.5f)});
			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), MontageB, {FVA_NodeTransitionRule()}, 600.f);
			UVA_EdGraphNode* C = AddComboNode(*Graph, TEXT("C"), MontageC, {FVA_NodeTransitionRule()}, 900.f);
			Chain(*Start, 0, *A);
			Chain(*A, 0, *B);
			Chain(*A, 1, *C);
			Chain(*B, 0, *End);
			Chain(*C, 0, *End);
			const FVA_GraphValidationInput Input = Write();
			const FVA_ComboPreviewPlan Plan = VA_ComboPreviewPlan::MakePlan(Input, Indices({A, C}));
			ASSERT_THAT(IsTrue(Plan.Steps.Num() == 2 && Plan.Steps[0].RuleIndex == 1));
			const FString Text = Plan.Steps[0].TransitionText.ToString();
			ASSERT_THAT(IsTrue(Text.Contains(TEXT("transition 2: release at 0.50 s (assumes hold 0.5s)")), *Text));
		}

		TEST_METHOD(SkeletonFit)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {MakeRule(Attack)});
			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), MontageB, {FVA_NodeTransitionRule()}, 600.f);
			Chain(*Start, 0, *A);
			Chain(*A, 0, *B);
			Chain(*B, 0, *End);

			{
				const FVA_GraphValidationInput Input = Write();
				USkeletalMesh* DefaultMesh = VA_GraphValidation::GetPreviewMesh(Input);
				ASSERT_THAT(IsTrue(DefaultMesh && DefaultMesh == MontageA->GetSkeleton()->GetPreviewMesh(), TEXT("the first montage skeleton's preview mesh")));
				ASSERT_THAT(AreEqual(INDEX_NONE, VA_ComboPreviewPlan::FindSkeletonMisfit(Input, Indices({A, B}), *DefaultMesh), TEXT("both montages fit")));
			}

			USkeletalMesh* OtherMesh = NewMeshOnOwnSkeleton();
			Asset->PreviewMesh = OtherMesh;
			{
				const FVA_GraphValidationInput Input = Write();
				ASSERT_THAT(AreEqual(Indices({A})[0], VA_ComboPreviewPlan::FindSkeletonMisfit(Input, Indices({A, B}), *OtherMesh), TEXT("the first misfit")));
				const FVA_ComboPreviewPlan Plan = VA_ComboPreviewPlan::MakePlan(Input, Indices({B, A}));
				ASSERT_THAT(IsTrue(Plan.Steps.IsEmpty() && Plan.Error.ToString().StartsWith(TEXT("A: montage AM_VA_Test_A does not fit preview mesh")),
					*Plan.Error.ToString()));
			}

			OtherMesh->GetSkeleton()->AddCompatibleSkeleton(MontageA->GetSkeleton());
			{
				const FVA_GraphValidationInput Input = Write();
				ASSERT_THAT(
					AreEqual(INDEX_NONE, VA_ComboPreviewPlan::FindSkeletonMisfit(Input, Indices({A, B}), *OtherMesh), TEXT("a compatible skeleton fits")));
			}
		}

		TEST_METHOD(MisfitPlaysNothing)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {MakeRule(Attack, true)});
			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), MontageB, {FVA_NodeTransitionRule()}, 600.f);
			Chain(*Start, 0, *A);
			Chain(*A, 0, *B);
			Chain(*B, 0, *End);
			Asset->PreviewMesh = NewMeshOnOwnSkeleton();
			FVA_GraphAssetEditorApp* App = OpenWritten();
			ASSERT_THAT(IsTrue(App && App->GetPreviewScene() && App->GetPreviewViewport(), TEXT("the Preview tab opens with the editor")));

			const int32 NumToasts = FVA_ComboGraphSaveChecks::GetNumToasts();
			ASSERT_THAT(IsTrue(SelectLive(*App, {TEXT("A"), TEXT("B")})));
			ASSERT_THAT(IsTrue(FVA_ComboGraphSaveChecks::GetNumToasts() > NumToasts, TEXT("the misfit raises a toast")));
			const FString ToastText = FVA_ComboGraphSaveChecks::GetLastToast().Text.ToString();
			ASSERT_THAT(IsTrue(ToastText.StartsWith(TEXT("A: montage AM_VA_Test_A does not fit preview mesh")), *ToastText));

			const FVA_ComboPreviewScene& Scene = *App->GetPreviewScene();
			const UAnimSingleNodeInstance* Instance = Scene.GetAnimInstance();
			ASSERT_THAT(IsTrue(!Scene.IsPlaying() && Scene.GetPlan().Steps.IsEmpty(), TEXT("nothing plays")));
			ASSERT_THAT(AreEqual(ToastText, Scene.GetStatusText().ToString(), TEXT("the overlay names the misfit")));
			ASSERT_THAT(IsTrue(!Instance || !Instance->GetCurrentActiveMontage(), TEXT("no montage plays")));
		}

		TEST_METHOD(PlaysPathInOrder)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {MakeRule(Attack, true)});
			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), MontageB, {MakeRule(Attack, true)}, 600.f);
			UVA_EdGraphNode* C = AddComboNode(*Graph, TEXT("C"), MontageC, {FVA_NodeTransitionRule()}, 900.f);
			Chain(*Start, 0, *A);
			Chain(*A, 0, *B);
			Chain(*B, 0, *C);
			Chain(*C, 0, *End);
			FVA_GraphAssetEditorApp* App = OpenWritten();
			ASSERT_THAT(IsTrue(App && App->GetPreviewScene() && App->GetPreviewViewport()));
			ASSERT_THAT(IsTrue(SelectLive(*App, {TEXT("A"), TEXT("B"), TEXT("C")})));

			FVA_ComboPreviewScene& Scene = *App->GetPreviewScene();
			const FVA_ComboPreviewPlan& Plan = Scene.GetPlan();
			UAnimSingleNodeInstance* Instance = Scene.GetAnimInstance();
			ASSERT_THAT(IsTrue(Scene.IsPlaying() && Scene.GetStepIndex() == 0 && Plan.Steps.Num() == 3, TEXT("the selection change plays")));
			ASSERT_THAT(IsTrue(Instance && Instance->GetCurrentActiveMontage() == MontageA, TEXT("the first node plays at once")));

			// Fixed frames, so each start lands within a frame of its scheduled time
			constexpr float FrameTime = 1.f / 60.f;
			TArray<const UAnimMontage*> Played = {MontageA};
			TArray<float> StartTimes = {0.f};
			bool bBlended = false;
			const float Duration = Plan.Steps[0].NextStartTime + Plan.Steps[1].NextStartTime + Plan.RestartTime + 0.5f;
			for (float Time = FrameTime; Time < Duration && Played.Num() < 4; Time += FrameTime)
			{
				// Each tick is its own frame, as in the editor, because a mesh ticks its pose once per frame (USkeletalMeshComponent::ShouldTickPose)
				++GFrameCounter;
				Scene.Tick(FrameTime);
				const UAnimMontage* Active = Instance->GetCurrentActiveMontage();
				if (Active && Active != Played.Last())
				{
					Played.Add(Active);
					StartTimes.Add(Time);
					bBlended |= Played.Num() == 2 && IsBlendingMontages(*Instance);
				}
			}

			ASSERT_THAT(IsTrue(Played.Num() == 4 && Played[1] == MontageB && Played[2] == MontageC && Played[3] == MontageA,
				TEXT("A, B and C play in order, then the loop starts again")));
			ASSERT_THAT(IsTrue(bBlended, TEXT("A blends out while B blends in")));
			const float Tolerance = 2.f * FrameTime;
			ASSERT_THAT(IsNear(Plan.Steps[0].NextStartTime, StartTimes[1] - StartTimes[0], Tolerance, TEXT("B starts as A's window opens")));
			ASSERT_THAT(IsNear(Plan.Steps[1].NextStartTime, StartTimes[2] - StartTimes[1], Tolerance, TEXT("C starts as B's window opens")));
			ASSERT_THAT(IsNear(Plan.RestartTime, StartTimes[3] - StartTimes[2], Tolerance, TEXT("the loop starts after C blended out")));

			Scene.GetMeshComponent()->SetRelativeLocation(FVector(100.f, 0.f, 0.f));
			Scene.Replay();
			ASSERT_THAT(IsTrue(Scene.GetMeshComponent()->GetRelativeLocation().IsNearlyZero() && Scene.GetStepIndex() == 0, TEXT("Replay resets the mesh")));
		}

		// Ticks the scene in fixed frames, each its own engine frame, until Done holds. False when MaxTime passes first.
		static bool TickUntil(FVA_ComboPreviewScene & Scene, float MaxTime, TFunctionRef<bool()> Done)
		{
			constexpr float FrameTime = 1.f / 60.f;
			for (float Time = 0.f; Time < MaxTime; Time += FrameTime)
			{
				if (Done())
				{
					return true;
				}
				++GFrameCounter;
				Scene.Tick(FrameTime);
			}
			return Done();
		}

		// A left mouse click through the scene's key path, pressed for one frame
		static void Click(FVA_ComboPreviewScene & Scene)
		{
			Scene.InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, IE_Pressed, 1.f));
			TickUntil(Scene, 1.f / 60.f, []() { return false; });
			Scene.InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, IE_Released, 0.f));
			TickUntil(Scene, 1.f / 60.f, []() { return false; });
		}

		static FName GetActiveNodeName(const FVA_ComboPreviewScene& Scene)
		{
			const UVA_GraphAsset* PlayAsset = Scene.GetPlaygroundAsset();
			const UVA_ComboComponent* Combo = Scene.GetPlaygroundCombo();
			const UVA_GraphNodeInfoBase* Info =
				PlayAsset && Combo ? PlayAsset->GetNodeInfo(PlayAsset->FindNodeIndexByGuid(Combo->GetActiveNodeGuid())) : nullptr;
			return Info ? Info->NodeName : NAME_None;
		}

		template <typename ActorType> static int32 CountActors(UWorld * World)
		{
			int32 Count = 0;
			for (TActorIterator<ActorType> It(World); It; ++It)
			{
				++Count;
			}
			return Count;
		}

		// Start -> A -> B -> End, where A's rule is Attack in A's window and B ends the combo. Opens the editor with the test mapping context.
		FVA_GraphAssetEditorApp* OpenTwoNodeGraph()
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {MakeRule(Attack, true)});
			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), MontageB, {FVA_NodeTransitionRule()}, 600.f);
			Chain(*Start, 0, *A);
			Chain(*A, 0, *B);
			Chain(*B, 0, *End);
			return OpenPlaygroundGraph();
		}

		// Opens the editor on Graph with Attack as the activation input and the test mapping context
		FVA_GraphAssetEditorApp* OpenPlaygroundGraph()
		{
			Asset->ActivationInput = Attack;
			Asset->InputMappingContext = LoadMappingContext(TEXT("IMC_VA_Test"));
			FVA_GraphAssetEditorApp* App = OpenWritten();
			return App && App->GetPreviewScene() && Asset->InputMappingContext ? App : nullptr;
		}

		// The Preview viewport's client, which hands keys on as the viewport does
		static FEditorViewportClient* GetViewportClient(const FVA_GraphAssetEditorApp& App)
		{
			const TSharedPtr<SEditorViewport> Viewport = StaticCastSharedPtr<SEditorViewport>(App.GetPreviewViewport());
			return Viewport ? Viewport->GetViewportClient().Get() : nullptr;
		}

		static bool ClientKey(FEditorViewportClient & Client, const FKey& Key, EInputEvent Event)
		{
			return Client.InputKey(
				FInputKeyEventArgs::CreateSimulated(Key, Event, Event == IE_Released ? 0.f : 1.f, -1, INPUTDEVICEID_NONE, false, Client.Viewport));
		}

		// A press and a release through the viewport client, each in its own frame
		static void ClientPress(FVA_ComboPreviewScene & Scene, FEditorViewportClient & Client, const FKey& Key)
		{
			ClientKey(Client, Key, IE_Pressed);
			TickUntil(Scene, 1.f / 60.f, []() { return false; });
			ClientKey(Client, Key, IE_Released);
			TickUntil(Scene, 1.f / 60.f, []() { return false; });
		}

		// The input playground runs the asset through a live combo component on a preview character: a click starts A, a click in A's window
		// moves to B. The native montage executor runs it in both GAS modes, and turning it off leaves no actors.
		TEST_METHOD(PlaygroundRunsCombo)
		{
			FVA_GraphAssetEditorApp* App = OpenTwoNodeGraph();
			ASSERT_THAT(IsTrue(App != nullptr, TEXT("the editor opens with the Preview tab")));
			FVA_ComboPreviewScene& Scene = *App->GetPreviewScene();
			UWorld* World = Scene.GetWorld();
			TSet<const AActor*> ActorsBefore;
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				ActorsBefore.Add(*It);
			}

			App->TogglePlayground();
			ASSERT_THAT(IsTrue(Scene.IsPlaygroundActive() && World->GetBegunPlay(), TEXT("the playground starts and the preview world begins play")));
			ASSERT_THAT(IsTrue(Scene.IsCapturingInput(), TEXT("and captures the viewport's input")));
			ACharacter* Character = Scene.GetPlaygroundCharacter();
			APlayerController* Controller = Scene.GetPlaygroundController();
			UVA_ComboComponent* Combo = Scene.GetPlaygroundCombo();
			ASSERT_THAT(IsTrue(Character && Combo && Controller, TEXT("the playground actors exist")));
			ASSERT_THAT(IsTrue(Character->HasActorBegunPlay(), TEXT("the character begins play")));
			ASSERT_THAT(IsTrue(Combo->HasBegunPlay(), TEXT("the combo component begins play")));
			ASSERT_THAT(IsTrue(Controller->GetPawn() == Character, TEXT("the controller possesses the character")));
			ASSERT_THAT(IsTrue(Controller->IsLocalController() && Character->IsLocallyControlled() && Combo->IsDriver(), TEXT("the controller is local")));
			ASSERT_THAT(IsTrue(Cast<UEnhancedPlayerInput>(Controller->PlayerInput) && Cast<UEnhancedInputComponent>(Controller->InputComponent),
				TEXT("Enhanced Input classes")));
			ASSERT_THAT(
				IsTrue(Scene.GetPlaygroundAsset() != Asset.Get() && Scene.GetPlaygroundAsset()->HasAnyFlags(RF_Transient), TEXT("a transient copy runs")));

			int32 NumExecutors = 0;
			ForEachObjectWithOuter(Combo, [&NumExecutors](UObject* Object) { NumExecutors += Object->IsA<UVA_ComboExecutor>() ? 1 : 0; });
			ASSERT_THAT(IsTrue(Combo->GetExecutor() && Combo->GetExecutor()->GetClass() == UVA_ComboExecutor_Montage::StaticClass() && NumExecutors == 1,
				TEXT("only the native montage executor exists, also with the GAS bridge")));

			Click(Scene);
			ASSERT_THAT(IsTrue(TickUntil(Scene, 1.f, [&Scene]() { return GetActiveNodeName(Scene) == FName(TEXT("A")); }), TEXT("a click starts A")));
			const UAnimInstance* AnimInstance = Character->GetMesh()->GetAnimInstance();
			ASSERT_THAT(IsTrue(AnimInstance && AnimInstance->GetCurrentActiveMontage() == MontageA, TEXT("A's montage plays on the character")));

			ASSERT_THAT(IsTrue(TickUntil(Scene, 2.f, [Combo]() { return Combo->HasOwnerTag(VA_ComboSequencerTags::State_TransitionWindow); }),
				TEXT("the window notify adds its tag")));
			Click(Scene);
			ASSERT_THAT(
				IsTrue(TickUntil(Scene, 1.f, [&Scene]() { return GetActiveNodeName(Scene) == FName(TEXT("B")); }), TEXT("a click in the window moves to B")));
			ASSERT_THAT(IsTrue(AnimInstance->GetCurrentActiveMontage() == MontageB, TEXT("B's montage plays")));

			App->TogglePlayground();
			ASSERT_THAT(IsFalse(Scene.IsPlaygroundActive()));

			// At once, also the gameplay debugger's replicator for the controller, which the debugger itself destroys only up to 5 s later
			ASSERT_THAT(IsTrue(CountActors<APawn>(World) == 0 && CountActors<AController>(World) == 0 && CountActors<APlayerState>(World) == 0
								   && CountActors<APlayerCameraManager>(World) == 0,
				TEXT("turning it off leaves no pawn, controller, player state or camera manager")));
			FString NewActors;
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				NewActors += ActorsBefore.Contains(*It) ? FString() : It->GetClass()->GetName() + TEXT(" ");
			}
			ASSERT_THAT(IsTrue(NewActors.IsEmpty(), FString::Printf(TEXT("no actor is left, found: %s"), *NewActors)));
			ASSERT_THAT(IsTrue(Scene.GetMeshComponent()->IsVisible() && !Asset->GetPackage()->IsDirty(), TEXT("the asset package stays clean")));
		}

		// With a 0.05 s input buffer on A, a click right after A starts is dropped when A's window opens, so the combo ends after A. A click in the
		// window still moves to B.
		TEST_METHOD(PlaygroundInputBuffer)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {MakeRule(Attack, true)});
			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), MontageB, {FVA_NodeTransitionRule()}, 600.f);
			A->GetComboNodeInfo()->InputBufferTime = 0.05f;
			Chain(*Start, 0, *A);
			Chain(*A, 0, *B);
			Chain(*B, 0, *End);
			const float WindowOpen = UVA_GraphAsset::ComputeEarliestTransitionTime(MontageA, MakeRule(Attack, true), 1.f);
			ASSERT_THAT(IsTrue(WindowOpen > 0.2f, TEXT("A's window opens well after a click at its start")));
			FVA_GraphAssetEditorApp* App = OpenPlaygroundGraph();
			ASSERT_THAT(IsTrue(App != nullptr, TEXT("the editor opens with the Preview tab")));
			FVA_ComboPreviewScene& Scene = *App->GetPreviewScene();
			App->TogglePlayground();
			const UVA_ComboComponent* Combo = Scene.GetPlaygroundCombo();
			ASSERT_THAT(IsTrue(Scene.IsPlaygroundActive() && Combo, TEXT("the playground starts")));
			const auto IsAt = [&Scene](const TCHAR* Node)
			{
				return GetActiveNodeName(Scene) == FName(Node);
			};

			Click(Scene);
			ASSERT_THAT(IsTrue(TickUntil(Scene, 1.f, [&IsAt]() { return IsAt(TEXT("A")); }), TEXT("a click starts A")));
			Click(Scene);
			ASSERT_THAT(IsFalse(Combo->HasOwnerTag(VA_ComboSequencerTags::State_TransitionWindow), TEXT("the second click comes before the window")));
			ASSERT_THAT(IsTrue(TickUntil(Scene, 3.f, [&IsAt]() { return !IsAt(TEXT("A")); }), TEXT("A ends")));
			ASSERT_THAT(IsTrue(GetActiveNodeName(Scene).IsNone(), TEXT("the early click is dropped, so the combo ends after A")));

			Click(Scene);
			ASSERT_THAT(IsTrue(TickUntil(Scene, 1.f, [&IsAt]() { return IsAt(TEXT("A")); }), TEXT("a click starts A again")));
			ASSERT_THAT(IsTrue(
				TickUntil(Scene, 2.f, [Combo]() { return Combo->HasOwnerTag(VA_ComboSequencerTags::State_TransitionWindow); }), TEXT("A's window opens")));
			Click(Scene);
			ASSERT_THAT(IsTrue(TickUntil(Scene, 1.f, [&IsAt]() { return IsAt(TEXT("B")); }), TEXT("a click in the window moves to B")));
			App->TogglePlayground();
		}

		// Through the viewport client: Escape releases the keys, the next click only captures them again, the click after it reaches the game, and a
		// focus loss releases them
		TEST_METHOD(PlaygroundCaptureAndRelease)
		{
			FVA_GraphAssetEditorApp* App = OpenTwoNodeGraph();
			FEditorViewportClient* Client = App ? GetViewportClient(*App) : nullptr;
			ASSERT_THAT(IsTrue(Client != nullptr, TEXT("the Preview viewport has its client")));
			FVA_ComboPreviewScene& Scene = *App->GetPreviewScene();
			App->TogglePlayground();
			ASSERT_THAT(IsTrue(Scene.IsCapturingInput(), TEXT("the playground captures input")));

			ClientKey(*Client, EKeys::Escape, IE_Pressed);
			ClientKey(*Client, EKeys::Escape, IE_Released);
			ASSERT_THAT(IsFalse(Scene.IsCapturingInput(), TEXT("Escape releases the keys")));
			ClientPress(Scene, *Client, EKeys::J);
			ASSERT_THAT(
				IsFalse(TickUntil(Scene, 0.3f, [&Scene]() { return GetActiveNodeName(Scene) != NAME_None; }), TEXT("a released key does not reach the game")));

			ClientPress(Scene, *Client, EKeys::LeftMouseButton);
			ASSERT_THAT(IsTrue(Scene.IsCapturingInput(), TEXT("a click captures the keys again")));
			ASSERT_THAT(IsFalse(TickUntil(Scene, 0.3f, [&Scene]() { return GetActiveNodeName(Scene) != NAME_None; }), TEXT("and does not reach the game")));
			ClientPress(Scene, *Client, EKeys::LeftMouseButton);
			ASSERT_THAT(IsTrue(TickUntil(Scene, 1.f, [&Scene]() { return GetActiveNodeName(Scene) == FName(TEXT("A")); }), TEXT("the next click starts A")));

			ClientKey(*Client, EKeys::J, IE_Pressed);
			Client->LostFocus(Client->Viewport);
			ASSERT_THAT(IsFalse(Scene.IsCapturingInput(), TEXT("a focus loss releases the keys")));
			ASSERT_THAT(IsFalse(Scene.GetPlaygroundController()->IsInputKeyDown(EKeys::J), TEXT("and the held key")));
		}

		// A gamepad button and a stick through the viewport client reach the player controller
		TEST_METHOD(PlaygroundGamepad)
		{
			FVA_GraphAssetEditorApp* App = OpenTwoNodeGraph();
			FEditorViewportClient* Client = App ? GetViewportClient(*App) : nullptr;
			ASSERT_THAT(IsTrue(Client != nullptr, TEXT("the Preview viewport has its client")));
			FVA_ComboPreviewScene& Scene = *App->GetPreviewScene();
			App->TogglePlayground();

			ClientPress(Scene, *Client, EKeys::Gamepad_FaceButton_Bottom);
			ASSERT_THAT(IsTrue(TickUntil(Scene, 1.f, [&Scene]() { return GetActiveNodeName(Scene) == FName(TEXT("A")); }), TEXT("the A button starts A")));

			Client->InputAxis(FInputKeyEventArgs::CreateSimulated(EKeys::Gamepad_LeftX, IE_Axis, 0.8f, 1, INPUTDEVICEID_NONE, false, Client->Viewport));
			TickUntil(Scene, 1.f / 60.f, []() { return false; });
			const UPlayerInput* PlayerInput = Scene.GetPlaygroundController()->PlayerInput;
			ASSERT_THAT(IsNear(0.8f, PlayerInput->GetRawKeyValue(EKeys::Gamepad_LeftX), 0.01f, TEXT("the left stick reaches the player input")));
		}

		// A node that requires a target runs only with the target dummy, which the combo component picks as its target
		TEST_METHOD(PlaygroundTargetDummy)
		{
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {FVA_NodeTransitionRule()});
			A->GetComboNodeInfo()->bRequiresTarget = true;
			Chain(*Start, 0, *A);
			Chain(*A, 0, *End);
			FVA_GraphAssetEditorApp* App = OpenPlaygroundGraph();
			ASSERT_THAT(IsTrue(App != nullptr, TEXT("the editor opens with the Preview tab")));
			FVA_ComboPreviewScene& Scene = *App->GetPreviewScene();
			ASSERT_THAT(IsTrue(Scene.HasTargetDummy(), TEXT("the dummy is on by default")));
			Scene.SetTargetDummy(false);
			App->TogglePlayground();
			ASSERT_THAT(IsTrue(Scene.GetTargetDummy() == nullptr && CountActors<ACharacter>(Scene.GetWorld()) == 1, TEXT("no dummy while it is off")));

			Click(Scene);
			ASSERT_THAT(IsFalse(TickUntil(Scene, 0.5f, [&Scene]() { return GetActiveNodeName(Scene) != NAME_None; }), TEXT("A needs a target")));

			Scene.SetTargetDummy(true);
			const ACharacter* Dummy = Scene.GetTargetDummy();
			const ACharacter* Character = Scene.GetPlaygroundCharacter();
			ASSERT_THAT(IsTrue(Dummy && Dummy->HasActorBegunPlay(), TEXT("turning it on places the dummy")));
			const FVector ToDummy = Dummy->GetActorLocation() - Character->GetActorLocation();
			ASSERT_THAT(IsTrue(FVector::DotProduct(ToDummy.GetSafeNormal(), Character->GetActorForwardVector()) > 0.99f, TEXT("in front of the character")));

			Click(Scene);
			ASSERT_THAT(IsTrue(TickUntil(Scene, 1.f, [&Scene]() { return GetActiveNodeName(Scene) == FName(TEXT("A")); }), TEXT("the dummy lets A run")));
			ASSERT_THAT(IsTrue(Scene.GetPlaygroundCombo()->GetCurrentTarget() == Dummy, TEXT("with the dummy as its target")));

			App->TogglePlayground();
			ASSERT_THAT(IsTrue(Scene.GetTargetDummy() == nullptr && CountActors<ACharacter>(Scene.GetWorld()) == 0, TEXT("stopping removes the dummy")));
		}

		// The root motion montage moves the playground character through its movement component
		TEST_METHOD(PlaygroundRootMotion)
		{
			UAnimMontage* RootMotion = LoadMontage(TEXT("AM_VA_Test_RootMotion"));
			ASSERT_THAT(IsTrue(RootMotion && RootMotion->HasRootMotion(), TEXT("the test montage has root motion")));
			UVA_EdGraphNode* R = AddComboNode(*Graph, TEXT("R"), RootMotion, {FVA_NodeTransitionRule()});
			Chain(*Start, 0, *R);
			Chain(*R, 0, *End);
			FVA_GraphAssetEditorApp* App = OpenPlaygroundGraph();
			ASSERT_THAT(IsTrue(App != nullptr, TEXT("the editor opens with the Preview tab")));
			FVA_ComboPreviewScene& Scene = *App->GetPreviewScene();
			App->TogglePlayground();
			ACharacter* Character = Scene.GetPlaygroundCharacter();
			const FVector StartLocation = Character->GetActorLocation();
			const FVector MeshLocation = Character->GetMesh()->GetRelativeLocation();

			Click(Scene);
			ASSERT_THAT(IsTrue(TickUntil(Scene, 1.f, [&Scene]() { return GetActiveNodeName(Scene) == FName(TEXT("R")); }), TEXT("a click starts R")));
			ASSERT_THAT(IsTrue(Character->IsPlayingRootMotion(), TEXT("R plays with root motion")));
			ASSERT_THAT(IsTrue(TickUntil(Scene, 2.f, [Character, &StartLocation]()
								   { return FVector::DotProduct(Character->GetActorLocation() - StartLocation, Character->GetActorForwardVector()) > 50.f; }),
				TEXT("the character walks forward")));
			ASSERT_THAT(IsTrue(Character->GetMesh()->GetRelativeLocation().Equals(MeshLocation), TEXT("the actor moves, not its mesh")));
		}

		// A graph change while the playground runs restarts it from the new graph once the edits pause, with the capture as it was
		TEST_METHOD(PlaygroundRestartsOnGraphChange)
		{
			FVA_GraphAssetEditorApp* App = OpenTwoNodeGraph();
			ASSERT_THAT(IsTrue(App != nullptr, TEXT("the editor opens with the Preview tab")));
			App->TogglePlayground();
			FirstPlayAsset = App->GetPreviewScene()->GetPlaygroundAsset();

			UVA_GraphNodeInfo* Info = FindNamedNode(App->GetWorkingGraph(), TEXT("A"))->GetComboNodeInfo();
			Info->Modify();
			Info->Speed = 0.5f;
			EditTime = FPlatformTime::Seconds();

			TestCommandBuilder
				.Until(TEXT("the playground restarts"),
					[this]()
					{
						const FVA_ComboPreviewScene* Scene = FindEditor(*Asset)->GetPreviewScene().Get();
						return Scene->GetPlaygroundAsset() && Scene->GetPlaygroundAsset() != FirstPlayAsset.Get();
					})
				.Then(
					[this]()
					{
						ASSERT_THAT(
							IsTrue(FPlatformTime::Seconds() - EditTime >= FVA_GraphAssetEditorApp::PlaygroundRestartDelay, TEXT("after the edits pause")));
						const FVA_ComboPreviewScene& Scene = *FindEditor(*Asset)->GetPreviewScene();
						const UVA_GraphAsset* PlayAsset = Scene.GetPlaygroundAsset();
						const UVA_GraphNodeInfo* PlayInfo = Cast<UVA_GraphNodeInfo>(PlayAsset->GetNodeInfo(
							PlayAsset->FindNodeIndexByGuid(FindNamedNode(FindEditor(*Asset)->GetWorkingGraph(), TEXT("A"))->GetNodeInfo()->NodeGuid)));
						ASSERT_THAT(IsTrue(PlayInfo && PlayInfo->Speed == 0.5f, TEXT("from the new graph")));
						ASSERT_THAT(IsTrue(Scene.IsCapturingInput(), TEXT("still capturing")));
					});
		}

		// The overlay lists the running node's transitions with the wire labels' text in the current key display mode
		TEST_METHOD(PlaygroundPrompt)
		{
			UVA_ComboEditorSettings::Get()->SetKeyDisplay(EVA_ComboKeyDisplay::Action);
			FVA_GraphAssetEditorApp* App = OpenTwoNodeGraph();
			ASSERT_THAT(IsTrue(App != nullptr, TEXT("the editor opens with the Preview tab")));
			App->TogglePlayground();

			TestCommandBuilder.Until(TEXT("the chips are built"), [this]() { return FindEditor(*Asset)->GetChipCache()->Chips.Num() > 0; })
				.Then(
					[this]()
					{
						FVA_ComboPreviewScene& Scene = *FindEditor(*Asset)->GetPreviewScene();
						ASSERT_THAT(
							AreEqual(FString(TEXT("VA_TestAttack start -> A")), Scene.GetTransitionsText().ToString(), TEXT("waiting shows the Start chip")));
						Click(Scene);
						ASSERT_THAT(IsTrue(TickUntil(Scene, 1.f, [&Scene]() { return GetActiveNodeName(Scene) == FName(TEXT("A")); })));
						ASSERT_THAT(AreEqual(FString(TEXT("VA_TestAttack WIN INT -> B")), Scene.GetTransitionsText().ToString(), TEXT("A's rule")));

						UVA_ComboEditorSettings::Get()->SetKeyDisplay(EVA_ComboKeyDisplay::KeyboardMouse);
						ASSERT_THAT(AreEqual(FString(TEXT("LMB +1 WIN INT -> B")), Scene.GetTransitionsText().ToString(), TEXT("keyboard and mouse")));
						UVA_ComboEditorSettings::Get()->SetKeyDisplay(EVA_ComboKeyDisplay::Gamepad);
						ASSERT_THAT(AreEqual(FString(TEXT("A WIN INT -> B")), Scene.GetTransitionsText().ToString(), TEXT("gamepad")));
					});
		}

		// With PreviewAnimClass the playground character runs that class, which plays the montages on its slot node
		TEST_METHOD(PlaygroundPreviewAnimClass)
		{
			UClass* AnimClass = LoadPreviewAnimClass();
			ASSERT_THAT(IsNotNull(AnimClass));
			Asset->PreviewAnimClass = AnimClass;
			FVA_GraphAssetEditorApp* App = OpenTwoNodeGraph();
			ASSERT_THAT(IsTrue(App != nullptr, TEXT("the editor opens with the Preview tab")));
			FVA_ComboPreviewScene& Scene = *App->GetPreviewScene();
			App->TogglePlayground();
			const UAnimInstance* Instance = Scene.GetPlaygroundCharacter()->GetMesh()->GetAnimInstance();
			ASSERT_THAT(IsTrue(Instance && Instance->IsA(AnimClass), TEXT("the character runs PreviewAnimClass")));
			ASSERT_THAT(IsTrue(Scene.GetTargetDummy()->GetMesh()->GetAnimInstance()->IsA(AnimClass), TEXT("and so does the dummy")));

			Click(Scene);
			ASSERT_THAT(IsTrue(TickUntil(Scene, 1.f, [&Scene]() { return GetActiveNodeName(Scene) == FName(TEXT("A")); }), TEXT("a click starts A")));
			ASSERT_THAT(IsTrue(Instance->GetCurrentActiveMontage() == MontageA, TEXT("A's montage plays")));
			ASSERT_THAT(IsTrue(TickUntil(Scene, 0.5f, [Instance]() { return Instance->GetSlotNodeGlobalWeight(FAnimSlotGroup::DefaultSlotName) > 0.9f; }),
				TEXT("through the class's slot node")));
		}

		// The selection preview runs PreviewAnimClass too, plays the path with it, and returns to its preview instance without one
		TEST_METHOD(SelectionPreviewAnimClass)
		{
			UClass* AnimClass = LoadPreviewAnimClass();
			ASSERT_THAT(IsNotNull(AnimClass));
			Asset->PreviewAnimClass = AnimClass;
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {MakeRule(Attack, true)});
			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), MontageB, {FVA_NodeTransitionRule()}, 600.f);
			Chain(*Start, 0, *A);
			Chain(*A, 0, *B);
			Chain(*B, 0, *End);
			FVA_GraphAssetEditorApp* App = OpenWritten();
			ASSERT_THAT(IsTrue(App && App->GetPreviewScene() && App->GetPreviewViewport()));
			ASSERT_THAT(IsTrue(SelectLive(*App, {TEXT("A"), TEXT("B")})));

			FVA_ComboPreviewScene& Scene = *App->GetPreviewScene();
			const UAnimInstance* Instance = Scene.GetMeshComponent()->GetAnimInstance();
			ASSERT_THAT(IsTrue(Instance && Instance->IsA(AnimClass) && !Scene.GetAnimInstance(), TEXT("the preview mesh runs PreviewAnimClass")));
			ASSERT_THAT(IsTrue(Instance->GetCurrentActiveMontage() == MontageA, TEXT("A plays")));
			ASSERT_THAT(IsTrue(
				TickUntil(Scene, Scene.GetPlan().Steps[0].NextStartTime + 0.1f, [this, Instance]() { return Instance->GetCurrentActiveMontage() == MontageB; }),
				TEXT("B follows as A's window opens")));
			ASSERT_THAT(IsTrue(Instance->GetSlotNodeGlobalWeight(FAnimSlotGroup::DefaultSlotName) > 0.9f, TEXT("through the class's slot node")));

			Asset->PreviewAnimClass = nullptr;
			App->GetWorkingGraphUi()->ClearSelectionSet();
			ASSERT_THAT(IsTrue(SelectLive(*App, {TEXT("A")})));
			ASSERT_THAT(IsTrue(Scene.GetAnimInstance() && Scene.GetAnimInstance()->GetCurrentActiveMontage() == MontageA,
				TEXT("without a class the preview instance plays again")));
		}

		// Holds of 0.1, 0.6 and 1.1 s on CG_VA_Charge's A reach the tap to B and the 0.5 and 1.0 s levels to C and D. The overlay shows the level
		// during the hold, and nothing after the release.
		TEST_METHOD(PlaygroundChargeLevels)
		{
			UVA_GraphAsset* Charge = LoadGraph(TEXT("CG_VA_Charge"));
			ASSERT_THAT(IsNotNull(Charge));
			ContentAsset = Charge;
			FVA_GraphAssetEditorApp* App = OpenEditor(*Charge);
			ASSERT_THAT(IsTrue(App && App->GetPreviewScene()));
			App->TogglePlayground();
			FVA_ComboPreviewScene& Scene = *App->GetPreviewScene();
			ASSERT_THAT(IsTrue(Scene.IsPlaygroundActive(), TEXT("the playground starts on CG_VA_Charge")));

			struct FHold
			{
				float Seconds;
				const TCHAR* Node;
				const TCHAR* Overlay;
			};
			const FHold Holds[] = {
				{0.1f, TEXT("B"),               TEXT("Charging: tap")},
                {0.6f, TEXT("C"), TEXT("Charging: hold 0.5s reached")},
				{1.1f, TEXT("D"), TEXT("Charging: hold 1.0s reached")}
            };
			for (const FHold& Hold : Holds)
			{
				Scene.InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, IE_Pressed, 1.f));
				TickUntil(Scene, Hold.Seconds, []() { return false; });
				ASSERT_THAT(AreEqual(FString(Hold.Overlay), Scene.GetChargeText().ToString(), *FString::Printf(TEXT("the overlay at %.1f s"), Hold.Seconds)));
				Scene.InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, IE_Released, 0.f));
				ASSERT_THAT(IsTrue(TickUntil(Scene, 3.f, [&Scene, &Hold]() { return GetActiveNodeName(Scene) == FName(Hold.Node); }),
					*FString::Printf(TEXT("a %.1f s hold reaches %s"), Hold.Seconds, Hold.Node)));
				ASSERT_THAT(IsTrue(Scene.GetChargeText().IsEmpty(), TEXT("the release ends the charge")));
				ASSERT_THAT(IsTrue(TickUntil(Scene, 4.f, [&Scene]() { return GetActiveNodeName(Scene) == NAME_None; }), TEXT("the combo ends")));
			}

			App->TogglePlayground();
			ASSERT_THAT(IsFalse(Charge->GetPackage()->IsDirty(), TEXT("the content asset stays clean")));
		}

		// With the viewport camera along +X, S held is Back, so a click in A's window takes A's Back rule to B. K held is IA_VA_TestAlt, so a click
		// takes the rule that needs it to C. A click with neither takes no rule, so the combo ends after A.
		TEST_METHOD(PlaygroundDirectionAndModifier)
		{
			UInputAction* Alt = LoadInputAction(TEXT("IA_VA_TestAlt"));
			ASSERT_THAT(IsNotNull(Alt));
			FVA_NodeTransitionRule Back = MakeRule(Attack, true);
			Back.Direction = EVA_ComboInputDirection::Back;
			FVA_NodeTransitionRule Held = MakeRule(Attack, true);
			Held.ModifierAction = Alt;
			UVA_EdGraphNode* A = AddComboNode(*Graph, TEXT("A"), MontageA, {Back, Held});
			UVA_EdGraphNode* B = AddComboNode(*Graph, TEXT("B"), MontageB, {FVA_NodeTransitionRule()}, 600.f);
			UVA_EdGraphNode* C = AddComboNode(*Graph, TEXT("C"), MontageB, {FVA_NodeTransitionRule()}, 900.f);
			Chain(*Start, 0, *A);
			Chain(*A, 0, *B);
			Chain(*A, 1, *C);
			Chain(*B, 0, *End);
			Chain(*C, 0, *End);
			FVA_GraphAssetEditorApp* App = OpenPlaygroundGraph();
			ASSERT_THAT(IsTrue(App != nullptr, TEXT("the editor opens with the Preview tab")));
			FVA_ComboPreviewScene& Scene = *App->GetPreviewScene();
			App->TogglePlayground();
			const UVA_ComboComponent* Combo = Scene.GetPlaygroundCombo();
			ASSERT_THAT(IsTrue(Scene.IsCapturingInput() && Combo, TEXT("the playground starts and captures input")));
			Scene.SetViewYaw(0.0);

			// W turns the character, which faces +Y, to the camera's forward without walking it
			const ACharacter* Character = Scene.GetPlaygroundCharacter();
			const FVector StartLocation = Character->GetActorLocation();
			Scene.InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::W, IE_Pressed, 1.f));
			TickUntil(Scene, 0.5f, []() { return false; });
			Scene.InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::W, IE_Released, 0.f));
			TickUntil(Scene, 2.f / 60.f, []() { return false; });
			ASSERT_THAT(IsTrue(FMath::Abs(FRotator::NormalizeAxis(Character->GetActorRotation().Yaw)) < 1.0,
				FString::Printf(TEXT("W turns the character to yaw %.1f"), Character->GetActorRotation().Yaw)));
			ASSERT_THAT(IsTrue(FVector::Dist2D(StartLocation, Character->GetActorLocation()) < 1.0, TEXT("and does not walk it")));

			// Starts A with a click, holds Key from A's window on, clicks, and returns the node after A
			const auto ClickInWindowHolding = [&Scene, Combo](const FKey& Key)
			{
				Click(Scene);
				const bool bWindow = TickUntil(Scene, 1.f, [&Scene]() { return GetActiveNodeName(Scene) == FName(TEXT("A")); })
								  && TickUntil(Scene, 2.f, [Combo]() { return Combo->HasOwnerTag(VA_ComboSequencerTags::State_TransitionWindow); });
				if (Key.IsValid())
				{
					Scene.InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Pressed, 1.f));
					TickUntil(Scene, 2.f / 60.f, []() { return false; });
				}
				Click(Scene);
				TickUntil(Scene, 3.f, [&Scene]() { return GetActiveNodeName(Scene) != FName(TEXT("A")); });
				const FName Next = bWindow ? GetActiveNodeName(Scene) : FName(TEXT("no window"));
				if (Key.IsValid())
				{
					Scene.InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Released, 0.f));
				}
				TickUntil(Scene, 4.f, [&Scene]() { return GetActiveNodeName(Scene).IsNone(); });
				return Next;
			};

			ASSERT_THAT(AreEqual(FName(TEXT("B")), ClickInWindowHolding(EKeys::S), TEXT("S held takes the Back rule")));
			ASSERT_THAT(AreEqual(FName(TEXT("C")), ClickInWindowHolding(EKeys::K), TEXT("K held takes the modifier rule")));
			ASSERT_THAT(AreEqual(FName(), ClickInWindowHolding(FKey()), TEXT("neither ends the combo after A")));
			App->TogglePlayground();
		}

		TWeakObjectPtr<const UVA_GraphAsset> FirstPlayAsset;
		double EditTime = 0.0;

		// A saved test asset an editor opened, closed after the test
		TWeakObjectPtr<UVA_GraphAsset> ContentAsset;
	};

	TEST_CLASS_WITH_FLAGS_AND_TAGS(UI, "VA.ComboSequencer.Editor", ComboTestFlags, TEXT("[UI]"))
	{
		TStrongObjectPtr<UVA_GraphAsset> Asset;
		TSharedPtr<IAsyncAutomationDriver, ESPMode::ThreadSafe> Driver;

		// ValidationScreenshots' Message Log window
		TSharedPtr<SWindow> ListingWindow;

		// PIEDebugScreenshots' asset, its breakpoint and its input
		TWeakObjectPtr<UVA_GraphAsset> DebugAsset;
		FGuid DebugBreakpointGuid;
		TUniquePtr<FComboInputActions> InputActions;

		EVA_ComboKeyDisplay SavedKeyDisplay = EVA_ComboKeyDisplay::Action;

		// ChipClickSelectsRuleInMovedWindow's window and where it was
		TWeakPtr<SWindow> MovedWindow;
		FVector2f MovedWindowPosition = FVector2f::ZeroVector;
		bool bMovedWindowWasMaximized = false;

		BEFORE_EACH()
		{
			IAutomationDriverModule::Get().Enable();
			Driver = IAutomationDriverModule::Get().CreateAsyncDriver();
			SavedKeyDisplay = UVA_ComboEditorSettings::Get()->KeyDisplay;
		}

		AFTER_EACH()
		{
			Driver.Reset();
			IAutomationDriverModule::Get().Disable();
			UVA_ComboEditorSettings::Get()->SetKeyDisplay(SavedKeyDisplay);
			InputActions.Reset();
			if (UVA_GraphAsset* Generated = DebugAsset.Get())
			{
				CloseEditors(*Generated);
				UVA_ComboBreakpointSettings* Settings = UVA_ComboBreakpointSettings::Get();
				if (Settings->HasBreakpoint(*Generated, DebugBreakpointGuid))
				{
					Settings->ToggleBreakpoint(*Generated, DebugBreakpointGuid);
				}
			}
			if (ListingWindow)
			{
				ListingWindow->RequestDestroyWindow();
			}
			if (const TSharedPtr<SWindow> Window = MovedWindow.Pin())
			{
				Window->MoveWindowTo(MovedWindowPosition);
				if (bMovedWindowWasMaximized)
				{
					Window->Maximize();
				}
				MovedWindow.Reset();
			}
			FSlateApplication::Get().DismissAllMenus();
			if (Asset)
			{
				CloseEditors(*Asset);
				Asset->ClearFlags(RF_Standalone);
			}
			ResetUndoBuffer();
		}

		// Opens the asset editor for a new asset that Fill writes
		void OpenAsset(TFunctionRef<void(UEdGraph&)> Fill)
		{
			Asset.Reset(NewTestAsset());
			UEdGraph* Graph = NewEditorGraph(*Asset);
			Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
			Fill(*Graph);
			FVA_GraphAssetEditorApp::WriteGraphToAsset(*Graph, *Asset);
			FVA_GraphAssetEditorApp* App = OpenEditor(*Asset);
			ASSERT_THAT(IsTrue(App && App->GetWorkingGraphUi(), TEXT("the asset editor opens")));

			// Every node in view. The panel applies the zoom when it ticks and animates it, and the driver clicks where widgets last painted.
			App->GetWorkingGraphUi()->ZoomToFit(false);
			TestCommandBuilder.WaitDelay(TEXT("the graph panel zooms"), FTimespan::FromSeconds(1.0));
		}

		UEdGraph* WorkingGraph() const
		{
			const FVA_GraphAssetEditorApp* App = Asset ? FindEditor(*Asset) : nullptr;
			return App ? App->GetWorkingGraph() : nullptr;
		}

		TSharedRef<IElementLocator, ESPMode::ThreadSafe> GraphEditorLocator() const
		{
			return By::WidgetLambda(
				[this](TArray<TSharedRef<SWidget>>& OutWidgets)
				{
					const FVA_GraphAssetEditorApp* App = Asset ? FindEditor(*Asset) : nullptr;
					if (App && App->GetWorkingGraphUi())
					{
						OutWidgets.Add(App->GetWorkingGraphUi().ToSharedRef());
					}
				},
				TEXT("VA_ComboGraphEditor"));
		}

		static TSharedRef<IElementLocator, ESPMode::ThreadSafe> TextLocator(const TCHAR* Text)
		{
			return By::TextFilter::Equals(By::Path(TEXT("<STextBlock>")), Text);
		}

		// Queues a driver action that must report success
		void Drive(const TCHAR* Description, TFunction<TAsyncResult<bool>()> Action)
		{
			TestCommandBuilder.DoAsync<bool>(Description, MoveTemp(Action),
				[this, Description](bool bDone) { ASSERT_THAT(IsTrue(bDone, FString::Printf(TEXT("the driver performs: %s"), Description))); });
		}

		TEST_METHOD(AddNodeFromContextMenu)
		{
			OpenAsset([](UEdGraph&) {});
			ASSERT_THAT(IsNotNull(WorkingGraph()));
			const int32 NumNodes = WorkingGraph()->Nodes.Num();

			// Below the start node, which the zoom centers
			Drive(TEXT("right-click the graph"),
				[this]()
				{
					const TSharedRef<IAsyncDriverSequence, ESPMode::ThreadSafe> Sequence = Driver->CreateSequence();
					Sequence->Actions().MoveToElement(GraphEditorLocator(), 0, 150).Click(EMouseButtons::Right);
					return Sequence->Perform();
				});
			Drive(TEXT("choose New Combo Node"), [this]() { return Driver->FindElement(TextLocator(TEXT("New Combo Node")))->Click(); });
			TestCommandBuilder.Until(TEXT("the node count goes up by one"), [this, NumNodes]() { return WorkingGraph()->Nodes.Num() == NumNodes + 1; });
		}

		TEST_METHOD(ConnectByDrag)
		{
			UVA_EdGraphNode* Node = nullptr;
			OpenAsset([&Node](UEdGraph& Graph) { Node = AddNode<UVA_EdGraphNode>(Graph, FVector2f(400.f, 0.f)); });
			ASSERT_THAT(IsTrue(Node && WorkingGraph()));

			Drive(TEXT("drag from Start to In"),
				[this]()
				{
					const TSharedRef<IAsyncDriverSequence, ESPMode::ThreadSafe> Sequence = Driver->CreateSequence();
					Sequence->Actions()
						.MoveToElement(By::Id(TEXT("VA_ComboGraphPin_Start")))
						.Press(EMouseButtons::Left)
						.MoveByOffset(20, 0)
						.MoveToElement(By::Id(TEXT("VA_ComboGraphPin_In")))
						.MoveByOffset(1, 0)
						.Release(EMouseButtons::Left);
					return Sequence->Perform();
				});
			TestCommandBuilder.Until(TEXT("the link exists"),
				[this]()
				{
					const UVA_EdGraphStartNode* Start = WorkingGraph() ? FindStartNode(*WorkingGraph()) : nullptr;
					const UVA_EdGraphNode* Combo = FindComboNode(WorkingGraph());
					return Start && Combo && GetLinkedNode(GetOutputs(*Start)[0]) == Combo;
				});
		}

		TEST_METHOD(AddTransitionFromMenu)
		{
			OpenAsset(
				[](UEdGraph& Graph)
				{
					UVA_EdGraphNode* Node = AddNode<UVA_EdGraphNode>(Graph, FVector2f(400.f, 0.f));
					Node->GetComboNodeInfo()->NodeName = TEXT("A");
				});
			const UVA_EdGraphNode* Node = FindComboNode(WorkingGraph());
			ASSERT_THAT(IsTrue(Node && !Node->FindPin(TEXT("Out1")), TEXT("the node starts without Out1")));

			Drive(TEXT("right-click the node"), [this]() { return Driver->FindElement(By::Id(TEXT("VA_ComboGraphNode_A")))->Click(EMouseButtons::Right); });
			Drive(TEXT("choose Add Transition"), [this]() { return Driver->FindElement(TextLocator(TEXT("Add Transition")))->Click(); });
			TestCommandBuilder.Until(TEXT("the output pin Out1 appears"),
				[this]()
				{
					const UVA_EdGraphNode* Combo = FindComboNode(WorkingGraph());
					return Combo && Combo->FindPin(TEXT("Out1"), EGPD_Output);
				});
		}

		TEST_METHOD(DeleteAndUndo)
		{
			OpenAsset(
				[](UEdGraph& Graph)
				{
					UVA_EdGraphNode* Node = AddNode<UVA_EdGraphNode>(Graph, FVector2f(400.f, 0.f));
					Node->GetComboNodeInfo()->NodeName = TEXT("A");
				});
			ResetUndoBuffer();

			Drive(TEXT("select the node"), [this]() { return Driver->FindElement(By::Id(TEXT("VA_ComboGraphNode_A")))->Click(); });
			Drive(TEXT("press Delete"), [this]() { return Driver->FindElement(By::KeyboardFocus())->Type(EKeys::Delete); });
			TestCommandBuilder.Until(TEXT("the node is gone"), [this]() { return FindComboNode(WorkingGraph()) == nullptr; });
			Drive(TEXT("press Ctrl+Z"), [this]() { return Driver->FindElement(By::KeyboardFocus())->TypeChord(EKeys::LeftControl, EKeys::Z); });
			TestCommandBuilder.Until(TEXT("the node is back"), [this]() { return FindComboNode(WorkingGraph()) != nullptr; });
		}

		// Paste JSON from the toolbar's JSON menu with the charge graph without positions: the auto-layout's nodes do not overlap as drawn
		TEST_METHOD(JsonPasteLaysOutNodes)
		{
			OpenAsset([](UEdGraph&) {});
			TSharedPtr<FJsonObject> Root;
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(VA_ComboGraphJson::ExportGraph(*LoadGraph(TEXT("CG_VA_Charge")))), Root);
			ASSERT_THAT(IsTrue(Root.IsValid()));
			Root->RemoveField(TEXT("editor"));
			for (const TSharedPtr<FJsonValue>& Node : Root->GetArrayField(TEXT("nodes")))
			{
				Node->AsObject()->RemoveField(TEXT("position"));
			}
			FString Json;
			FJsonSerializer::Serialize(Root.ToSharedRef(), TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json));

			// The engine's Windows clipboard code can log this, while the copy and the paste still work
			TestRunner->AddExpectedMessagePlain(TEXT("CloseClipboard failed"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
			FString SavedClipboard;
			FPlatformApplicationMisc::ClipboardPaste(SavedClipboard);
			FPlatformApplicationMisc::ClipboardCopy(*Json);
			Drive(TEXT("open the JSON menu"), [this]() { return Driver->FindElement(TextLocator(TEXT("JSON")))->Click(); });
			Drive(TEXT("choose Paste JSON"), [this]() { return Driver->FindElement(TextLocator(TEXT("Paste JSON")))->Click(); });
			TestCommandBuilder.Until(TEXT("the graph has Start, A, B, C, D and End"), [this]() { return WorkingGraph() && WorkingGraph()->Nodes.Num() == 6; })
				.WaitDelay(TEXT("the panel lays out the node widgets"), FTimespan::FromSeconds(1.0))
				.Then(TEXT("the node widgets do not overlap and Start is leftmost"),
					[this, SavedClipboard]()
					{
						FPlatformApplicationMisc::ClipboardCopy(*SavedClipboard);
						const SGraphPanel* Panel = FindEditor(*Asset)->GetWorkingGraphUi()->GetGraphPanel();
						TArray<FBox2D> Rects;
						int32 StartIndex = INDEX_NONE;
						for (const UEdGraphNode* Node : WorkingGraph()->Nodes)
						{
							const TSharedPtr<SGraphNode> Widget = Panel->GetNodeWidgetFromGuid(Node->NodeGuid);
							ASSERT_THAT(IsTrue(Widget.IsValid() && Widget->GetDesiredSize().X > 1.f, TEXT("every node has a laid out widget")));
							const FVector2D Position(Node->NodePosX, Node->NodePosY);
							StartIndex = Node->IsA<UVA_EdGraphStartNode>() ? Rects.Num() : StartIndex;
							Rects.Emplace(Position, Position + FVector2D(Widget->GetDesiredSize()));
						}
						for (int32 First = 0; First < Rects.Num(); ++First)
						{
							for (int32 Second = First + 1; Second < Rects.Num(); ++Second)
							{
								ASSERT_THAT(
									IsFalse(Rects[First].Intersect(Rects[Second]), FString::Printf(TEXT("nodes %d and %d do not overlap"), First, Second)));
							}
							ASSERT_THAT(IsTrue(First == StartIndex || Rects[StartIndex].Min.X < Rects[First].Min.X, TEXT("Start is leftmost")));
						}
					});
		}

		static void CollectTexts(const TSharedRef<SWidget>& Widget, TArray<FString>& OutTexts)
		{
			if (Widget->GetType() == FName(TEXT("STextBlock")))
			{
				const FString Text = StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString();
				if (!Text.IsEmpty())
				{
					OutTexts.Add(Text);
				}
			}

			FChildren* Children = Widget->GetChildren();
			for (int32 ChildIndex = 0; Children && ChildIndex < Children->Num(); ++ChildIndex)
			{
				CollectTexts(Children->GetChildAt(ChildIndex), OutTexts);
			}
		}

		// Renders the step 2a evidence: node bubbles, the Combo Graph listing and the save fail toast
		TEST_METHOD(ValidationScreenshots)
		{
			UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
			UAnimMontage* MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
			ASSERT_THAT(IsTrue(Attack && MontageA));

			// A has an error: its second rule sits behind the first, which has the same input. B has warnings: no montage and an unconnected rule.
			OpenAsset(
				[Attack, MontageA](UEdGraph& Graph)
				{
					UVA_EdGraphNode* A = AddComboNode(Graph, TEXT("A"), MontageA, {MakeRule(Attack), MakeRule(Attack)}, 300.f);
					UVA_EdGraphNode* B = AddComboNode(Graph, TEXT("B"), nullptr, {FVA_NodeTransitionRule()}, 700.f);
					Connect(GetOutputs(*FindStartNode(Graph))[0], *A);
					for (UEdGraphPin* Output : GetOutputs(*A))
					{
						Connect(Output, *B);
					}
				});

			TestCommandBuilder
				.Until(TEXT("the live check marks both nodes"),
					[this]()
					{
						const UVA_EdGraphNode* A = nullptr;
						const UVA_EdGraphNode* B = nullptr;
						for (const UEdGraphNode* Node : WorkingGraph()->Nodes)
						{
							if (const UVA_EdGraphNode* ComboNode = Cast<UVA_EdGraphNode>(Node))
							{
								(ComboNode->GetComboNodeInfo()->NodeName == TEXT("A") ? A : B) = ComboNode;
							}
						}
						return A && B && A->ErrorType == EMessageSeverity::Error && B->bHasCompilerMessage && B->ErrorType == EMessageSeverity::Warning;
					})
				.WaitDelay(TEXT("the graph draws the bubbles"), FTimespan::FromSeconds(1.0))
				.Then(
					[this]()
					{
						FVA_GraphAssetEditorApp* App = FindEditor(*Asset);
						ASSERT_THAT(IsTrue(App && SaveWidgetScreenshot(App->GetWorkingGraphUi().ToSharedRef(), TEXT("VA_ComboValidation_NodeBubbles")),
							TEXT("the graph renders to a PNG")));

						// The refused save fills the listing and shows the fail toast
						App->SaveAsset_Execute();
						FMessageLogModule& MessageLogModule = FModuleManager::LoadModuleChecked<FMessageLogModule>(TEXT("MessageLog"));
						ListingWindow =
							SNew(SWindow)
								.Title(FText::FromString(TEXT("Combo Graph")))
								.ClientSize(FVector2D(
									1000.0, 260.0))[MessageLogModule.CreateLogListingWidget(MessageLogModule.GetLogListing(FVA_ComboGraphSaveChecks::LogName))];
						FSlateApplication::Get().AddWindow(ListingWindow.ToSharedRef());
					})
				.WaitDelay(TEXT("the listing window and the toast draw"), FTimespan::FromSeconds(1.5))
				.Then(
					[this]()
					{
						ASSERT_THAT(
							IsTrue(SaveWidgetScreenshot(ListingWindow.ToSharedRef(), TEXT("VA_ComboValidation_MessageLog")), TEXT("the listing renders")));

						const FVA_ComboGraphSaveChecks::FToastRecord Toast = FVA_ComboGraphSaveChecks::GetLastToast();
						const TSharedPtr<SNotificationItem> Item = Toast.Item.Pin();
						ASSERT_THAT(IsTrue(Item.IsValid(), TEXT("the fail toast is up")));
						const bool bCaptured = SaveWidgetScreenshot(Item.ToSharedRef(), TEXT("VA_ComboValidation_FailToast"));
						TArray<FString> Texts;
						CollectTexts(Item.ToSharedRef(), Texts);
						UE_LOG(LogTemp, Display, TEXT("VA_ComboValidation_FailToast captured=%d text: %s"), bCaptured, *FString::Join(Texts, TEXT(" | ")));

						if (const FNotificationButtonInfo* Dismiss = FindToastButton(Toast, TEXT("Dismiss")))
						{
							Dismiss->Callback.Execute();
						}
					});
		}

		static TSharedRef<IElementLocator, ESPMode::ThreadSafe> KeyDisplayLocator(const TCHAR* Text)
		{
			return By::TextFilter::Equals(By::Path(TEXT("#VA_ComboKeyDisplay//<STextBlock>")), Text);
		}

		// A graph like Saved/Design/VA_ComboNodeStyle_A1Wire. Heavy has an error, a window rule on a montage without a window notify, and Charged Spin
		// has a warning, an unconnected rule without trigger.
		void FillSample(UEdGraph & Graph)
		{
			UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
			UInputAction* Alt = LoadInputAction(TEXT("IA_VA_TestAlt"));
			UAnimMontage* MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
			UAnimMontage* MontageB = LoadMontage(TEXT("AM_VA_Test_B"));
			UAnimMontage* MontageC = LoadMontage(TEXT("AM_VA_Test_C"));
			ASSERT_THAT(IsTrue(Attack && Alt && MontageA && MontageB && MontageC));
			UAnimMontage* NoWindow = DuplicateObject<UAnimMontage>(
				MontageC, GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UAnimMontage::StaticClass(), TEXT("AM_VA_Heavy")));
			NoWindow->Notifies.Reset();
			Asset->ActivationInput = Attack;
			Asset->KeyDisplayMappingContext = LoadMappingContext(TEXT("IMC_VA_Test"));

			FVA_NodeTransitionRule AltInterrupt = MakeRule(Alt);
			AltInterrupt.bTransitionInterrupts = true;
			FVA_NodeTransitionRule HitEvent;
			HitEvent.GameplayEvent = VA_ComboSequencerTestTags::Event_Hit;
			HitEvent.bTransitionInterrupts = true;

			UVA_EdGraphStartNode* Start = FindStartNode(Graph);
			UVA_EdGraphNode* Light1 = AddComboNode(Graph, TEXT("Light 1"), MontageA, {MakeRule(Attack, true), AltInterrupt, HitEvent});
			UVA_EdGraphNode* Light2 = AddComboNode(Graph, TEXT("Light 2"), MontageB, {MakeRule(Attack, true)});
			UVA_EdGraphNode* Heavy = AddComboNode(Graph, TEXT("Heavy"), NoWindow, {MakeRule(Attack, true), FVA_NodeTransitionRule()});
			UVA_EdGraphNode* Spin = AddComboNode(Graph, TEXT("Charged Spin"), MontageC, {HitEvent, FVA_NodeTransitionRule()});
			UVA_EdGraphNode* Finisher = AddComboNode(Graph, TEXT("Finisher"), MontageC, {FVA_NodeTransitionRule()});
			UVA_EdGraphTransitionNode* Jump = AddNode<UVA_EdGraphTransitionNode>(Graph);
			UVA_EdGraphEndNode* End = AddNode<UVA_EdGraphEndNode>(Graph);
			Heavy->GetComboNodeInfo()->Speed = 0.9f;
			Heavy->GetComboNodeInfo()->MovementModeFilter.Add(MOVE_Walking);
			Finisher->GetComboNodeInfo()->bRequiresTarget = true;
			CastChecked<UVA_GraphTransitionNodeInfo>(Jump->GetNodeInfo())->TargetNodeGuid = Light1->GetNodeInfo()->NodeGuid;

			const auto Place = [](UEdGraphNode& Node, int32 X, int32 Y)
			{
				Node.NodePosX = X;
				Node.NodePosY = Y;
			};
			Place(*Start, 0, 260);
			Place(*Light1, 220, 200);
			Place(*Light2, 640, 0);
			Place(*Heavy, 640, 200);
			Place(*Spin, 640, 400);
			Place(*Finisher, 1060, 0);
			Place(*Jump, 1060, 270);
			Place(*End, 1360, 320);

			Connect(GetOutputs(*Start)[0], *Light1);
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

		FString ChipKeyText(const TCHAR* NodeName, int32 RuleIndex) const
		{
			const FVA_GraphAssetEditorApp* App = Asset ? FindEditor(*Asset) : nullptr;
			const FVA_ComboChipCache::FChip* Chip = App ? FindChip(*App, NodeName, RuleIndex) : nullptr;
			return Chip ? Chip->Model.Key.Text : FString();
		}

		// The driver's offset from the graph editor's centre to the centre of the chip where it shows on screen. The chip cache records the
		// window's paint coordinates, so the window's position on the desktop is added.
		bool GetChipOffset(const TCHAR* NodeName, int32 RuleIndex, FIntPoint& OutOffset) const
		{
			const FVA_GraphAssetEditorApp* App = Asset ? FindEditor(*Asset) : nullptr;
			const UEdGraphPin* Pin = App ? FindChipPin(*App, NodeName, RuleIndex) : nullptr;
			const FVA_ComboChipCache::FHit* Hit =
				Pin ? App->GetChipCache()->Hits.FindByPredicate([Pin](const FVA_ComboChipCache::FHit& Candidate) { return Candidate.Pin == Pin; }) : nullptr;
			const TSharedPtr<SWindow> Window = Hit ? FSlateApplication::Get().FindWidgetWindow(App->GetWorkingGraphUi().ToSharedRef()) : nullptr;
			if (!Window)
			{
				return false;
			}

			const FVector2f EditorCenter = App->GetWorkingGraphUi()->GetTickSpaceGeometry().GetAbsolutePositionAtCoordinates(FVector2f(0.5f, 0.5f));
			const FVector2f Offset = Hit->Rect.GetCenter2f() + FVector2f(Window->GetPositionInScreen()) - EditorCenter;
			OutOffset = FIntPoint(FMath::RoundToInt(Offset.X), FMath::RoundToInt(Offset.Y));
			return true;
		}

		void CaptureGraph(const UVA_GraphAsset& EditedAsset, const TCHAR* Name)
		{
			const FVA_GraphAssetEditorApp* App = FindEditor(EditedAsset);
			ASSERT_THAT(IsTrue(App && SaveWidgetScreenshot(App->GetWorkingGraphUi().ToSharedRef(), Name), *FString::Printf(TEXT("%s renders"), Name)));
		}

		void CaptureEditorWindow(const TCHAR* Name)
		{
			const FVA_GraphAssetEditorApp* App = FindEditor(*Asset);
			const TSharedPtr<SWindow> Window = App ? FSlateApplication::Get().FindWidgetWindow(App->GetWorkingGraphUi().ToSharedRef()) : nullptr;
			ASSERT_THAT(IsTrue(Window && SaveWidgetScreenshot(Window.ToSharedRef(), Name), *FString::Printf(TEXT("%s renders"), Name)));
		}

		// The toolbar toggle switches the chip labels. Renders the sample graph in the three key modes and its issue pulse at two phases.
		TEST_METHOD(KeyDisplayToggle)
		{
			UVA_ComboEditorSettings::Get()->SetKeyDisplay(EVA_ComboKeyDisplay::Action);
			OpenAsset([this](UEdGraph& Graph) { FillSample(Graph); });

			TestCommandBuilder
				.Until(TEXT("the chips show actions and are painted"),
					[this]() { return ChipKeyText(TEXT("Light 1"), 0) == TEXT("VA_TestAttack") && FindEditor(*Asset)->GetChipCache()->Hits.Num() > 0; })
				.Then(
					[this]()
					{
						// Transient, so the dot shows without a saved breakpoint
						UVA_EdGraphNode* Finisher = FindNamedNode(WorkingGraph(), TEXT("Finisher"));
						ASSERT_THAT(IsNotNull(Finisher));
						Finisher->bHasBreakpoint = true;
						const UVA_EdGraphNode* Heavy = FindNamedNode(WorkingGraph(), TEXT("Heavy"));
						const UVA_EdGraphNode* Spin = FindNamedNode(WorkingGraph(), TEXT("Charged Spin"));
						ASSERT_THAT(IsTrue(Heavy && Heavy->GetPresentation().Summary.bHasError, TEXT("Heavy has an error")));
						ASSERT_THAT(IsTrue(Spin && Spin->GetPresentation().Summary.Count > 0 && !Spin->GetPresentation().Summary.bHasError,
							TEXT("Charged Spin has a warning")));
					})
				.WaitDelay(TEXT("the graph draws"), FTimespan::FromSeconds(0.5))
				.Then([this]() { CaptureGraph(*Asset, TEXT("VA_ComboNodeStyle_Action")); })
				.WaitDelay(TEXT("half a pulse later"), FTimespan::FromSeconds(0.8))
				.Then([this]() { CaptureGraph(*Asset, TEXT("VA_ComboNodeStyle_IssuePulse")); });

			Drive(TEXT("click Keyboard and mouse"), [this]() { return Driver->FindElement(KeyDisplayLocator(TEXT("Keyboard and mouse")))->Click(); });
			TestCommandBuilder.Until(TEXT("the chips show keyboard keys"), [this]() { return ChipKeyText(TEXT("Light 1"), 0) == TEXT("LMB"); })
				.Then(
					[this]()
					{
						ASSERT_THAT(
							IsTrue(UVA_ComboEditorSettings::Get()->KeyDisplay == EVA_ComboKeyDisplay::KeyboardMouse, TEXT("the setting follows the toggle")));
						ASSERT_THAT(AreEqual(FString(TEXT("K")), ChipKeyText(TEXT("Light 1"), 1)));
					})
				.WaitDelay(TEXT("the graph draws"), FTimespan::FromSeconds(0.5))
				.Then([this]() { CaptureGraph(*Asset, TEXT("VA_ComboNodeStyle_KeyboardMouse")); });

			Drive(TEXT("click Gamepad"), [this]() { return Driver->FindElement(KeyDisplayLocator(TEXT("Gamepad")))->Click(); });
			TestCommandBuilder.Until(TEXT("the chips show gamepad keys"), [this]() { return ChipKeyText(TEXT("Light 1"), 0) == TEXT("A"); })
				.WaitDelay(TEXT("the graph draws"), FTimespan::FromSeconds(0.5))
				.Then(
					[this]()
					{
						CaptureGraph(*Asset, TEXT("VA_ComboNodeStyle_Gamepad"));
						CaptureEditorWindow(TEXT("VA_ComboNodeStyle_Editor_Gamepad"));
					});
		}

		// A single click on a wire chip where it shows selects its node and highlights the rule in Details
		TEST_METHOD(ChipClickSelectsRule)
		{
			ClickChipSelectsRule(FVector2f::ZeroVector, TEXT("VA_ComboNodeStyle_ChipSelectsRule"));
		}

		// The same click with the editor window moved on the desktop
		TEST_METHOD(ChipClickSelectsRuleInMovedWindow)
		{
			ClickChipSelectsRule(FVector2f(160.f, 120.f), nullptr);
		}

		void ClickChipSelectsRule(const FVector2f& WindowShift, const TCHAR* CaptureName)
		{
			UVA_ComboEditorSettings::Get()->SetKeyDisplay(EVA_ComboKeyDisplay::Action);
			OpenAsset([this](UEdGraph& Graph) { FillSample(Graph); });
			if (!WindowShift.IsZero())
			{
				const TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(FindEditor(*Asset)->GetWorkingGraphUi().ToSharedRef());
				ASSERT_THAT(IsNotNull(Window.Get()));
				MovedWindow = Window;
				MovedWindowPosition = FVector2f(Window->GetPositionInScreen());
				bMovedWindowWasMaximized = Window->IsWindowMaximized();
				if (bMovedWindowWasMaximized)
				{
					Window->Restore();
				}
				// The platform reports a restored window's new position on the next tick
				TestCommandBuilder.WaitDelay(TEXT("the window restores"), FTimespan::FromSeconds(0.5))
					.Then(
						[this, WindowShift]()
						{
							const TSharedPtr<SWindow> Window = MovedWindow.Pin();
							ASSERT_THAT(IsTrue(Window && !Window->IsWindowMaximized(), TEXT("the editor window can move")));
							MovedWindowPosition = FVector2f(Window->GetPositionInScreen());
							Window->MoveWindowTo(MovedWindowPosition + WindowShift);
						})
					.WaitDelay(TEXT("the moved window paints"), FTimespan::FromSeconds(0.5))
					.Then(
						[this, WindowShift]()
						{
							const TSharedPtr<SWindow> Window = MovedWindow.Pin();
							ASSERT_THAT(IsTrue(
								Window && FVector2f(Window->GetPositionInScreen()).Equals(MovedWindowPosition + WindowShift, 1.f), TEXT("the window moved")));
						});
			}

			TestCommandBuilder.Until(TEXT("Light 1's second chip is painted"),
				[this]()
				{
					FIntPoint Offset;
					return GetChipOffset(TEXT("Light 1"), 1, Offset);
				});
			Drive(TEXT("click Light 1's second chip"),
				[this]()
				{
					FIntPoint Offset;
					GetChipOffset(TEXT("Light 1"), 1, Offset);
					const TSharedRef<IAsyncDriverSequence, ESPMode::ThreadSafe> Sequence = Driver->CreateSequence();
					Sequence->Actions().MoveToElement(GraphEditorLocator(), Offset.X, Offset.Y).Click(EMouseButtons::Left);
					return Sequence->Perform();
				});
			TestCommandBuilder
				.Until(TEXT("the click selects the rule"),
					[this]()
					{
						const FVA_GraphAssetEditorApp* App = FindEditor(*Asset);
						UVA_EdGraphNode* Light1 = FindNamedNode(WorkingGraph(), TEXT("Light 1"));
						return App && Light1 && App->GetSelectedRuleIndex() == 1 && App->GetWorkingGraphUi()->GetSelectedNodes().Contains(Light1);
					})
				.Then(
					[this]()
					{
						const FVA_GraphAssetEditorApp* App = FindEditor(*Asset);
						const TArray<TWeakObjectPtr<UObject>>& Selected = App->GetSelectedNodeDetailView()->GetSelectedObjects();
						ASSERT_THAT(IsTrue(Selected.Num() == 1 && Selected[0].Get() == FindNamedNode(WorkingGraph(), TEXT("Light 1"))->GetNodeInfo(),
							TEXT("Details shows Light 1")));
						ASSERT_THAT(IsTrue(App->GetChipCache()->SelectedPin == FindChipPin(*App, TEXT("Light 1"), 1), TEXT("the chip shows as selected")));
					});
			if (CaptureName)
			{
				TestCommandBuilder.WaitDelay(TEXT("Details highlights the rule"), FTimespan::FromSeconds(0.5))
					.Then([this, CaptureName]() { CaptureEditorWindow(CaptureName); });
			}
		}

		// Hovering a combo node opens its tooltip, with the transitions and the problems last
		TEST_METHOD(NodeTooltip)
		{
			UVA_ComboEditorSettings::Get()->SetKeyDisplay(EVA_ComboKeyDisplay::KeyboardMouse);
			OpenAsset([this](UEdGraph& Graph) { FillSample(Graph); });

			TestCommandBuilder.Until(TEXT("the live check marks Heavy"),
				[this]()
				{
					const UVA_EdGraphNode* Heavy = FindNamedNode(WorkingGraph(), TEXT("Heavy"));
					return Heavy && Heavy->GetPresentation().Summary.bHasError;
				});
			Drive(TEXT("hover Heavy"),
				[this]()
				{
					const TSharedRef<IAsyncDriverSequence, ESPMode::ThreadSafe> Sequence = Driver->CreateSequence();
					Sequence->Actions().MoveToElement(By::Id(TEXT("VA_ComboGraphNode_Heavy")));
					return Sequence->Perform();
				});
			TestCommandBuilder
				.Until(TEXT("the tooltip opens"),
					[]()
					{
						const TSharedPtr<SVA_ComboNodeTooltip> Tooltip = SVA_ComboNodeTooltip::GetLastOpened().Pin();
						return Tooltip && Tooltip->GetNode() && Tooltip->GetNode()->GetComboNodeInfo()->NodeName == FName(TEXT("Heavy"));
					})
				.WaitDelay(TEXT("the tooltip draws"), FTimespan::FromSeconds(0.5))
				.Then(
					[this]()
					{
						const TSharedPtr<SVA_ComboNodeTooltip> Tooltip = SVA_ComboNodeTooltip::GetLastOpened().Pin();
						ASSERT_THAT(IsTrue(Tooltip.IsValid()));
						const FVA_ComboTooltipContent& Content = Tooltip->GetContent();
						ASSERT_THAT(IsTrue(Content.Rules.Num() == 2 && Content.Rules[0].Chip.Key.Text == TEXT("LMB"), TEXT("the transitions table")));
						ASSERT_THAT(IsTrue(
							!Content.Problems.IsEmpty() && Content.Problems[0].Severity == EVA_GraphIssueSeverity::Error, TEXT("problems, errors first")));
						ASSERT_THAT(IsTrue(SaveWidgetScreenshot(Tooltip.ToSharedRef(), TEXT("VA_ComboNodeTooltip_Heavy")), TEXT("the tooltip renders")));
					});
		}

		// A breakpoint pauses PIE on CG_VA_Basic's A: the paused arrow and tag. Step to Next Node pauses on B: the running glow and the playhead.
		TEST_METHOD(PIEDebugScreenshots)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			const FGuid GuidA = Basic->GetNodeGuid(FindNode(*Basic, TEXT("A")));
			UVA_ComboBreakpointSettings* Settings = UVA_ComboBreakpointSettings::Get();
			ASSERT_THAT(IsFalse(Settings->HasBreakpoint(*Basic, GuidA), TEXT("no breakpoint on A from an earlier run")));
			DebugAsset = Basic;
			DebugBreakpointGuid = GuidA;
			Settings->ToggleBreakpoint(*Basic, GuidA);
			FVA_GraphAssetEditorApp* App = OpenEditor(*Basic);
			ASSERT_THAT(IsTrue(App && App->GetWorkingGraphUi()));
			App->GetWorkingGraphUi()->ZoomToFit(false);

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
						const FVA_GraphAssetEditorApp* DebugApp = FindEditor(*DebugAsset);
						ASSERT_THAT(IsNotNull(DebugApp));
						CaptureGraph(*DebugAsset, TEXT("VA_ComboNodeStyle_PIE_Paused"));
						ASSERT_THAT(IsTrue(DebugApp->GetToolkitCommands()->ExecuteAction(FVA_ComboDebugCommands::Get().StepToNextNode.ToSharedRef())));
						InputActions->PressAttack();
					})
				.Until(TEXT("the step pauses PIE on B"), []() { return GetPIEWorld() && GetPIEWorld()->bDebugPauseExecution; });

			// A few frames into B, so the playhead leaves the strip's start
			for (int32 FrameIndex = 0; FrameIndex < 12; ++FrameIndex)
			{
				TestCommandBuilder.Then([]() { FPlayWorldCommandCallbacks::SingleFrameAdvance_Clicked(); })
					.WaitDelay(TEXT("the frame runs"), FTimespan::FromSeconds(0.05));
			}

			TestCommandBuilder.WaitDelay(TEXT("the graph draws the running node"), FTimespan::FromSeconds(1.0))
				.Then(
					[this]()
					{
						CaptureGraph(*DebugAsset, TEXT("VA_ComboNodeStyle_PIE_Running"));
						FPlayWorldCommandCallbacks::ResumePlaySession_Clicked();
						GEditor->RequestEndPlayMap();
					})
				.Until(TEXT("PIE ends"), []() { return GetPIEWorld() == nullptr; }, FTimespan::FromSeconds(30.0));
		}

		const FVA_ComboPreviewScene* GetPreviewScene() const
		{
			const FVA_GraphAssetEditorApp* App = Asset ? FindEditor(*Asset) : nullptr;
			return App ? App->GetPreviewScene().Get() : nullptr;
		}

		// Captures the Preview tab's viewport when Ready holds, in the frame it holds
		bool CapturePreviewWhen(const TCHAR* Name, TFunctionRef<bool(const FVA_ComboPreviewScene&, const UAnimInstance&)> Ready)
		{
			const FVA_GraphAssetEditorApp* App = Asset ? FindEditor(*Asset) : nullptr;
			const FVA_ComboPreviewScene* Scene = GetPreviewScene();
			const UAnimInstance* Instance = Scene ? Scene->GetAnimInstance() : nullptr;
			if (!Instance || !Ready(*Scene, *Instance))
			{
				return false;
			}

			const TSharedPtr<SWidget> Viewport = App->GetPreviewViewport();
			if (!Viewport || !SaveWidgetScreenshot(Viewport.ToSharedRef(), Name))
			{
				Assert.Fail(FString::Printf(TEXT("%s does not render"), Name));
			}
			return true;
		}

		// The Preview tab plays Light 1, Light 2 and Finisher of the sample graph. Captures a transition blend and Light 2 mid-chain.
		TEST_METHOD(PreviewTab)
		{
			OpenAsset([this](UEdGraph& Graph) { FillSample(Graph); });

			TestCommandBuilder
				.Then(
					[this]()
					{
						FVA_GraphAssetEditorApp* App = FindEditor(*Asset);
						ASSERT_THAT(
							IsTrue(App->GetTabManager()->FindExistingLiveTab(FVA_GraphAssetPreviewTabFactory::TabId).IsValid() && App->GetPreviewViewport(),
								TEXT("the Preview tab opens")));
						for (const TCHAR* Name : {TEXT("Light 1"), TEXT("Light 2"), TEXT("Finisher")})
						{
							UVA_EdGraphNode* Node = FindNamedNode(WorkingGraph(), Name);
							ASSERT_THAT(IsNotNull(Node));
							App->GetWorkingGraphUi()->SetNodeSelection(Node, true);
						}
						ASSERT_THAT(IsTrue(GetPreviewScene()->IsPlaying() && GetPreviewScene()->GetPlan().Steps.Num() == 3, TEXT("the selection plays")));
					})
				.Until(TEXT("a transition blends"),
					[this]()
					{
						return CapturePreviewWhen(TEXT("VA_ComboPreview_Blend"),
							[](const FVA_ComboPreviewScene& Scene, const UAnimInstance& Instance) { return IsBlendingMontages(Instance); });
					})
				.Until(TEXT("Light 2 plays alone"),
					[this]()
					{
						return CapturePreviewWhen(TEXT("VA_ComboPreview_MidChain"), [](const FVA_ComboPreviewScene& Scene, const UAnimInstance& Instance)
							{ return Scene.GetStepIndex() == 1 && Instance.GetCurrentActiveMontage() && !IsBlendingMontages(Instance); });
					})
				.Then([this]() { CaptureEditorWindow(TEXT("VA_ComboPreview_Editor")); });
		}

		FName GetPlaygroundNode() const
		{
			const FVA_ComboPreviewScene* Scene = GetPreviewScene();
			const UVA_GraphAsset* PlayAsset = Scene ? Scene->GetPlaygroundAsset() : nullptr;
			const UVA_ComboComponent* Combo = Scene ? Scene->GetPlaygroundCombo() : nullptr;
			const UVA_GraphNodeInfoBase* Info =
				PlayAsset && Combo ? PlayAsset->GetNodeInfo(PlayAsset->FindNodeIndexByGuid(Combo->GetActiveNodeGuid())) : nullptr;
			return Info ? Info->NodeName : NAME_None;
		}

		TSharedRef<IElementLocator, ESPMode::ThreadSafe> PreviewViewportLocator() const
		{
			return By::WidgetLambda(
				[this](TArray<TSharedRef<SWidget>>& OutWidgets)
				{
					const FVA_GraphAssetEditorApp* App = Asset ? FindEditor(*Asset) : nullptr;
					if (const TSharedPtr<SWidget> Viewport = App ? App->GetPreviewViewport() : nullptr)
					{
						OutWidgets.Add(Viewport.ToSharedRef());
					}
				},
				TEXT("VA_ComboPreviewViewport"));
		}

		// The Input toggle starts the playground, and left clicks in the viewport reach the preview character's combo component through the viewport
		// client and the player controller: the first starts A, one in A's window moves to B.
		TEST_METHOD(InputPlayground)
		{
			OpenAsset(
				[this](UEdGraph& Graph)
				{
					UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
					UAnimMontage* MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
					UAnimMontage* MontageB = LoadMontage(TEXT("AM_VA_Test_B"));
					ASSERT_THAT(IsTrue(Attack && MontageA && MontageB));
					Asset->ActivationInput = Attack;
					Asset->InputMappingContext = LoadMappingContext(TEXT("IMC_VA_Test"));

					// Half speed, so A's window stays open long enough for a driven click
					UVA_EdGraphNode* A = AddComboNode(Graph, TEXT("A"), MontageA, {MakeRule(Attack, true)});
					A->GetComboNodeInfo()->Speed = 0.5f;
					UVA_EdGraphNode* B = AddComboNode(Graph, TEXT("B"), MontageB, {FVA_NodeTransitionRule()}, 600.f);
					UVA_EdGraphEndNode* End = AddNode<UVA_EdGraphEndNode>(Graph, FVector2f(900.f, 0.f));
					Connect(GetOutputs(*FindStartNode(Graph))[0], *A);
					Connect(GetOutputs(*A)[0], *B);
					Connect(GetOutputs(*B)[0], *End);
				});

			Drive(TEXT("click Input"), [this]() { return Driver->FindElement(By::Id(TEXT("VA_ComboPreviewInput")))->Click(); });
			TestCommandBuilder.Until(TEXT("the playground starts"), [this]() { return GetPreviewScene() && GetPreviewScene()->IsPlaygroundActive(); })
				.WaitDelay(TEXT("the character draws"), FTimespan::FromSeconds(0.5));

			Drive(TEXT("click the viewport"), [this]() { return Driver->FindElement(PreviewViewportLocator())->Click(); });
			TestCommandBuilder.Until(TEXT("the click starts A"), [this]() { return GetPlaygroundNode() == FName(TEXT("A")); })
				.Until(TEXT("A's window opens"),
					[this]()
					{
						const UVA_ComboComponent* Combo = GetPreviewScene()->GetPlaygroundCombo();
						return Combo && Combo->HasOwnerTag(VA_ComboSequencerTags::State_TransitionWindow);
					});

			Drive(TEXT("click the viewport in A's window"), [this]() { return Driver->FindElement(PreviewViewportLocator())->Click(); });
			TestCommandBuilder.Until(TEXT("the click moves to B"), [this]() { return GetPlaygroundNode() == FName(TEXT("B")); })
				.Then(
					[this]()
					{
						const FVA_GraphAssetEditorApp* App = FindEditor(*Asset);
						const TSharedPtr<SWidget> Viewport = App ? App->GetPreviewViewport() : nullptr;
						ASSERT_THAT(IsTrue(
							Viewport && SaveWidgetScreenshot(Viewport.ToSharedRef(), TEXT("VA_ComboPlayground_MidCombo")), TEXT("the viewport renders")));
					});

			Drive(TEXT("click Input again"), [this]() { return Driver->FindElement(By::Id(TEXT("VA_ComboPreviewInput")))->Click(); });
			TestCommandBuilder.Until(TEXT("the playground stops"), [this]() { return GetPreviewScene() && !GetPreviewScene()->IsPlaygroundActive(); })
				.Then(
					[this]()
					{
						int32 NumPawns = 0;
						for (TActorIterator<APawn> It(GetPreviewScene()->GetWorld()); It; ++It)
						{
							++NumPawns;
						}
						ASSERT_THAT(AreEqual(0, NumPawns, TEXT("no preview character is left")));
					});
		}

		// Start -> A -> End, where A ends the combo, with the playground started through the Input toggle
		void OpenPlaygroundWithOneNode()
		{
			OpenAsset(
				[this](UEdGraph& Graph)
				{
					UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
					UAnimMontage* MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
					ASSERT_THAT(IsTrue(Attack && MontageA));
					Asset->ActivationInput = Attack;
					Asset->InputMappingContext = LoadMappingContext(TEXT("IMC_VA_Test"));
					UVA_EdGraphNode* A = AddComboNode(Graph, TEXT("A"), MontageA, {FVA_NodeTransitionRule()});
					UVA_EdGraphEndNode* End = AddNode<UVA_EdGraphEndNode>(Graph, FVector2f(600.f, 0.f));
					Connect(GetOutputs(*FindStartNode(Graph))[0], *A);
					Connect(GetOutputs(*A)[0], *End);
				});

			Drive(TEXT("click Input"), [this]() { return Driver->FindElement(By::Id(TEXT("VA_ComboPreviewInput")))->Click(); });
			TestCommandBuilder.Until(TEXT("the playground starts"), [this]() { return GetPreviewScene() && GetPreviewScene()->IsPlaygroundActive(); })
				.WaitDelay(TEXT("the character draws"), FTimespan::FromSeconds(0.5));
		}

		// A click into the viewport, which the playground plays when it captures input. Waits for A to start and end.
		void ClickViewportAndPlayA(const TCHAR* Description)
		{
			Drive(Description, [this]() { return Driver->FindElement(PreviewViewportLocator())->Click(); });
			TestCommandBuilder.Until(TEXT("A starts"), [this]() { return GetPlaygroundNode() == FName(TEXT("A")); })
				.Until(TEXT("A ends"), [this]() { return GetPlaygroundNode() == NAME_None; });
		}

		// Escape releases the keys, the next click only captures them again, the click after it plays, and a click elsewhere releases them
		TEST_METHOD(PlaygroundEscapeAndRecapture)
		{
			OpenPlaygroundWithOneNode();
			ClickViewportAndPlayA(TEXT("click the viewport"));

			Drive(TEXT("press Escape"),
				[this]()
				{
					const TSharedRef<IAsyncDriverSequence, ESPMode::ThreadSafe> Sequence = Driver->CreateSequence();
					Sequence->Actions().Type(EKeys::Escape);
					return Sequence->Perform();
				});
			TestCommandBuilder.Until(TEXT("Escape releases the keys"), [this]() { return !GetPreviewScene()->IsCapturingInput(); });

			Drive(TEXT("click the viewport to capture"), [this]() { return Driver->FindElement(PreviewViewportLocator())->Click(); });
			TestCommandBuilder.Until(TEXT("the click captures the keys"), [this]() { return GetPreviewScene()->IsCapturingInput(); })
				.WaitDelay(TEXT("a combo would start"), FTimespan::FromSeconds(0.5))
				.Then([this]() { ASSERT_THAT(IsTrue(GetPlaygroundNode() == NAME_None, TEXT("the capturing click does not reach the game"))); });
			ClickViewportAndPlayA(TEXT("click the viewport again"));

			Drive(TEXT("click the graph"), [this]() { return Driver->FindElement(GraphEditorLocator())->Click(); });
			TestCommandBuilder.Until(TEXT("the focus loss releases the keys"), [this]() { return !GetPreviewScene()->IsCapturingInput(); });
		}

		// Gamepad buttons and sticks reach the playground through Slate's gamepad events, as a connected controller sends them
		TEST_METHOD(PlaygroundGamepad)
		{
			OpenPlaygroundWithOneNode();
			ClickViewportAndPlayA(TEXT("click the viewport"));

			TestCommandBuilder
				.Then(
					[]()
					{
						const IPlatformInputDeviceMapper& DeviceMapper = IPlatformInputDeviceMapper::Get();
						FSlateApplication::Get().OnControllerButtonPressed(
							FGamepadKeyNames::FaceButtonBottom, DeviceMapper.GetPrimaryPlatformUser(), DeviceMapper.GetDefaultInputDevice(), false);
					})
				.WaitDelay(TEXT("the button is held"), FTimespan::FromSeconds(0.1))
				.Then(
					[]()
					{
						const IPlatformInputDeviceMapper& DeviceMapper = IPlatformInputDeviceMapper::Get();
						FSlateApplication::Get().OnControllerButtonReleased(
							FGamepadKeyNames::FaceButtonBottom, DeviceMapper.GetPrimaryPlatformUser(), DeviceMapper.GetDefaultInputDevice(), false);
					})
				.Until(TEXT("the A button starts A"), [this]() { return GetPlaygroundNode() == FName(TEXT("A")); })
				.Until(TEXT("the left stick reaches the player input"),
					[this]()
					{
						const IPlatformInputDeviceMapper& DeviceMapper = IPlatformInputDeviceMapper::Get();
						FSlateApplication::Get().OnControllerAnalog(
							FGamepadKeyNames::LeftAnalogX, DeviceMapper.GetPrimaryPlatformUser(), DeviceMapper.GetDefaultInputDevice(), 0.8f);
						const APlayerController* Controller = GetPreviewScene()->GetPlaygroundController();
						return Controller && FMath::IsNearlyEqual(Controller->PlayerInput->GetRawKeyValue(EKeys::Gamepad_LeftX), 0.8f, 0.01f);
					});
		}

		// Saves Pixels of two frames side by side as <project>/Saved/Design/Rendered/<Name>.png
		static bool SaveSideBySide(
			const TCHAR* Name, const TArray<FColor>& Left, const FIntPoint& LeftSize, const TArray<FColor>& Right, const FIntPoint& RightSize)
		{
			const FIntPoint Size(LeftSize.X + RightSize.X, FMath::Max(LeftSize.Y, RightSize.Y));
			TArray<FColor> Pixels;
			Pixels.Init(FColor::Black, Size.X * Size.Y);
			for (int32 Y = 0; Y < Size.Y; ++Y)
			{
				if (Y < LeftSize.Y)
				{
					FMemory::Memcpy(&Pixels[Y * Size.X], &Left[Y * LeftSize.X], LeftSize.X * sizeof(FColor));
				}
				if (Y < RightSize.Y)
				{
					FMemory::Memcpy(&Pixels[Y * Size.X + LeftSize.X], &Right[Y * RightSize.X], RightSize.X * sizeof(FColor));
				}
			}
			return SavePng(FPaths::ProjectSavedDir() / TEXT("Design") / TEXT("Rendered") / Name + TEXT(".png"), Pixels, Size);
		}

		FEditorViewportClient* GetPreviewViewportClient() const
		{
			const FVA_GraphAssetEditorApp* App = Asset ? FindEditor(*Asset) : nullptr;
			const TSharedPtr<SEditorViewport> Viewport = App ? StaticCastSharedPtr<SEditorViewport>(App->GetPreviewViewport()) : nullptr;
			return Viewport ? Viewport->GetViewportClient().Get() : nullptr;
		}

		bool CapturePreviewViewport(const TCHAR* Name) const
		{
			const FVA_GraphAssetEditorApp* App = Asset ? FindEditor(*Asset) : nullptr;
			const TSharedPtr<SWidget> Viewport = App ? App->GetPreviewViewport() : nullptr;
			return Viewport && SaveWidgetScreenshot(Viewport.ToSharedRef(), Name);
		}

		// The playground with the mannequin's anim blueprint: its idle pose, a root motion node that walks with the camera following, the key
		// prompt, and a node that requires a target running against the dummy
		TEST_METHOD(PlaygroundCaptures)
		{
			UVA_ComboEditorSettings::Get()->SetKeyDisplay(EVA_ComboKeyDisplay::KeyboardMouse);
			OpenAsset(
				[this](UEdGraph& Graph)
				{
					UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
					UAnimMontage* RootMotion = LoadMontage(TEXT("AM_VA_Test_RootMotion"));
					UAnimMontage* MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
					Asset->PreviewAnimClass = LoadPreviewAnimClass();
					ASSERT_THAT(IsTrue(Attack && RootMotion && MontageA && Asset->PreviewAnimClass));
					Asset->ActivationInput = Attack;
					Asset->InputMappingContext = LoadMappingContext(TEXT("IMC_VA_Test"));

					// Half speed, so the walk's window stays open long enough for a driven click
					UVA_EdGraphNode* Walk = AddComboNode(Graph, TEXT("Walk"), RootMotion, {MakeRule(Attack, true)});
					Walk->GetComboNodeInfo()->Speed = 0.5f;
					UVA_EdGraphNode* Strike = AddComboNode(Graph, TEXT("Strike"), MontageA, {FVA_NodeTransitionRule()}, 600.f);
					Strike->GetComboNodeInfo()->bRequiresTarget = true;
					UVA_EdGraphEndNode* End = AddNode<UVA_EdGraphEndNode>(Graph, FVector2f(900.f, 0.f));
					Connect(GetOutputs(*FindStartNode(Graph))[0], *Walk);
					Connect(GetOutputs(*Walk)[0], *Strike);
					Connect(GetOutputs(*Strike)[0], *End);
				});

			Drive(TEXT("click Input"), [this]() { return Driver->FindElement(By::Id(TEXT("VA_ComboPreviewInput")))->Click(); });
			TestCommandBuilder.Until(TEXT("the playground starts"), [this]() { return GetPreviewScene() && GetPreviewScene()->IsPlaygroundActive(); })
				.WaitDelay(TEXT("the idle settles"), FTimespan::FromSeconds(1.5))
				.Then(
					[this]()
					{
						const UAnimInstance* Instance = GetPreviewScene()->GetPlaygroundCharacter()->GetMesh()->GetAnimInstance();
						ASSERT_THAT(IsTrue(Instance && Instance->IsA(Asset->PreviewAnimClass), TEXT("the character runs PreviewAnimClass")));
						ASSERT_THAT(IsTrue(CapturePreviewViewport(TEXT("VA_ComboPlayground_Idle")), TEXT("the idle renders")));
					});

			Drive(TEXT("click the viewport"), [this]() { return Driver->FindElement(PreviewViewportLocator())->Click(); });
			TestCommandBuilder.Until(TEXT("the click starts Walk"), [this]() { return GetPlaygroundNode() == FName(TEXT("Walk")); })
				.WaitDelay(TEXT("the walk starts"), FTimespan::FromSeconds(0.2))
				.Then(
					[this]()
					{
						const TSharedPtr<SWidget> Viewport = FindEditor(*Asset)->GetPreviewViewport();
						ASSERT_THAT(
							IsTrue(Viewport && TakeWidgetScreenshot(Viewport.ToSharedRef(), FirstFrame, FirstFrameSize), TEXT("the first frame renders")));
						FirstLocation = GetPreviewScene()->GetPlaygroundCharacter()->GetActorLocation();
						FirstViewLocation = GetPreviewViewportClient()->GetViewLocation();

						// While Walk runs. A start click held for more than a frame also triggers Walk's window rule, which leaves Walk when the window
						// opens.
						ASSERT_THAT(AreEqual(FString(TEXT("LMB +1 WIN INT -> Strike")), GetPreviewScene()->GetTransitionsText().ToString()));
						ASSERT_THAT(IsTrue(CapturePreviewViewport(TEXT("VA_ComboPlayground_Prompt")), TEXT("the prompt renders")));
					})
				.WaitDelay(TEXT("the character walks"), FTimespan::FromSeconds(0.8))
				.Then(
					[this]()
					{
						const FVector Moved = GetPreviewScene()->GetPlaygroundCharacter()->GetActorLocation() - FirstLocation;
						const FVector CameraMoved = GetPreviewViewportClient()->GetViewLocation() - FirstViewLocation;
						ASSERT_THAT(IsTrue(Moved.Size() > 30.f, FString::Printf(TEXT("root motion moves the character, %.1f cm"), Moved.Size())));
						ASSERT_THAT(IsTrue(CameraMoved.Equals(Moved, 5.f), TEXT("the camera follows")));
						TArray<FColor> SecondFrame;
						FIntPoint SecondFrameSize;
						const TSharedPtr<SWidget> Viewport = FindEditor(*Asset)->GetPreviewViewport();
						ASSERT_THAT(
							IsTrue(TakeWidgetScreenshot(Viewport.ToSharedRef(), SecondFrame, SecondFrameSize)
									   && SaveSideBySide(TEXT("VA_ComboPlayground_RootMotion"), FirstFrame, FirstFrameSize, SecondFrame, SecondFrameSize),
								TEXT("the two frames render")));
					})
				.Until(TEXT("the walk's window opens"),
					[this]()
					{
						const UVA_ComboComponent* Combo = GetPreviewScene()->GetPlaygroundCombo();
						return Combo && Combo->HasOwnerTag(VA_ComboSequencerTags::State_TransitionWindow);
					});

			Drive(TEXT("click the viewport in the window"), [this]() { return Driver->FindElement(PreviewViewportLocator())->Click(); });
			TestCommandBuilder.Until(TEXT("the click moves to Strike"), [this]() { return GetPlaygroundNode() == FName(TEXT("Strike")); })
				.WaitDelay(TEXT("the strike plays"), FTimespan::FromSeconds(0.3))
				.Then(
					[this]()
					{
						const FVA_ComboPreviewScene* Scene = GetPreviewScene();
						ASSERT_THAT(IsTrue(Scene->GetTargetDummy() && Scene->GetPlaygroundCombo()->GetCurrentTarget() == Scene->GetTargetDummy(),
							TEXT("Strike runs against the dummy")));
						ASSERT_THAT(IsTrue(CapturePreviewViewport(TEXT("VA_ComboPlayground_Target")), TEXT("the target renders")));
					});
		}

		// Saves two captures one above the other as <project>/Saved/Design/Rendered/<Name>.png
		static bool SaveStacked(
			const TCHAR* Name, const TArray<FColor>& Top, const FIntPoint& TopSize, const TArray<FColor>& Bottom, const FIntPoint& BottomSize)
		{
			const FIntPoint Size(FMath::Max(TopSize.X, BottomSize.X), TopSize.Y + BottomSize.Y);
			TArray<FColor> Pixels;
			Pixels.Init(FColor::Black, Size.X * Size.Y);
			for (int32 Y = 0; Y < TopSize.Y; ++Y)
			{
				FMemory::Memcpy(&Pixels[Y * Size.X], &Top[Y * TopSize.X], TopSize.X * sizeof(FColor));
			}
			for (int32 Y = 0; Y < BottomSize.Y; ++Y)
			{
				FMemory::Memcpy(&Pixels[(TopSize.Y + Y) * Size.X], &Bottom[Y * BottomSize.X], BottomSize.X * sizeof(FColor));
			}
			return SavePng(FPaths::ProjectSavedDir() / TEXT("Design") / TEXT("Rendered") / Name + TEXT(".png"), Pixels, Size);
		}

		// The text blocks under Widget, depth first
		static void CollectTexts(SWidget & Widget, FString & OutText)
		{
			if (Widget.GetType() == FName(TEXT("STextBlock")))
			{
				OutText += static_cast<STextBlock&>(Widget).GetText().ToString() + TEXT("\n");
			}
			FChildren* Children = Widget.GetChildren();
			for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
			{
				CollectTexts(Children->GetChildAt(Index).Get(), OutText);
			}
		}

		// The graph's node widgets with Margin around them, in absolute coordinates, so a capture leaves out the empty panel
		TOptional<FSlateRect> FindGraphNodesRect(float Margin) const
		{
			const FVA_GraphAssetEditorApp* App = Asset ? FindEditor(*Asset) : nullptr;
			SGraphPanel* Panel = App && App->GetWorkingGraphUi() ? App->GetWorkingGraphUi()->GetGraphPanel() : nullptr;
			TOptional<FSlateRect> Bounds;
			if (!Panel)
			{
				return Bounds;
			}
			for (const UEdGraphNode* Node : App->GetWorkingGraph()->Nodes)
			{
				const TSharedPtr<SGraphNode> Widget = Panel->GetNodeWidgetFromGuid(Node->NodeGuid);
				const TOptional<FGeometry> Geometry = Widget ? FindWidgetGeometry(Widget.ToSharedRef()) : TOptional<FGeometry>();
				if (Geometry)
				{
					const FSlateRect Rect = Geometry->GetLayoutBoundingRect();
					Bounds = Bounds ? FSlateRect(FMath::Min(Bounds->Left, Rect.Left), FMath::Min(Bounds->Top, Rect.Top), FMath::Max(Bounds->Right, Rect.Right),
										  FMath::Max(Bounds->Bottom, Rect.Bottom))
									: Rect;
				}
			}
			return Bounds ? TOptional<FSlateRect>(Bounds->ExtendBy(FMargin(Margin))) : Bounds;
		}

		// The graph panel's open tooltip, null while none shows
		TSharedPtr<SWidget> FindPanelToolTip() const
		{
			const FVA_GraphAssetEditorApp* App = Asset ? FindEditor(*Asset) : nullptr;
			SGraphPanel* Panel = App && App->GetWorkingGraphUi() ? App->GetWorkingGraphUi()->GetGraphPanel() : nullptr;
			const TSharedPtr<IToolTip> ToolTip = Panel ? Panel->GetToolTip() : nullptr;
			const TSharedPtr<SWidget> Widget = ToolTip && !ToolTip->IsEmpty() ? ToolTip->AsWidget().ToSharedPtr() : nullptr;
			return Widget && FindWidgetGeometry(Widget.ToSharedRef()) ? Widget : nullptr;
		}

		// The charge sample of the A1 mockup: Light 1's tap goes to Light 2 in the window, a 0.5 s hold to Heavy and a 1.0 s hold to Charged Spin,
		// both taken at Light 1's end
		void FillChargeSample(UEdGraph & Graph)
		{
			UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
			UAnimMontage* Sections = LoadMontage(TEXT("AM_VA_Test_Sections"));
			UAnimMontage* MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
			UAnimMontage* MontageB = LoadMontage(TEXT("AM_VA_Test_B"));
			UAnimMontage* MontageC = LoadMontage(TEXT("AM_VA_Test_C"));
			ASSERT_THAT(IsTrue(Attack && Sections && MontageA && MontageB && MontageC));
			Asset->ActivationInput = Attack;
			Asset->InputMappingContext = LoadMappingContext(TEXT("IMC_VA_Test"));
			Asset->KeyDisplayMappingContext = LoadMappingContext(TEXT("IMC_VA_Test"));

			FVA_NodeTransitionRule Half = MakeHold(Attack, 0.5f);
			Half.bTransitionInterrupts = false;
			FVA_NodeTransitionRule Full = MakeHold(Attack, 1.f);
			Full.bTransitionInterrupts = false;
			FVA_NodeTransitionRule HitEvent;
			HitEvent.GameplayEvent = VA_ComboSequencerTestTags::Event_Hit;
			HitEvent.bTransitionInterrupts = true;
			HitEvent.bInterruptRequiresTransitionWindow = false;

			UVA_EdGraphStartNode* Start = FindStartNode(Graph);
			UVA_EdGraphNode* Light1 = AddComboNode(Graph, TEXT("Light 1"), Sections, {MakeRule(Attack, true), Half, Full});
			UVA_EdGraphNode* Light2 = AddComboNode(Graph, TEXT("Light 2"), MontageB, {MakeRule(Attack, true)});
			UVA_EdGraphNode* Heavy = AddComboNode(Graph, TEXT("Heavy"), MontageA, {FVA_NodeTransitionRule()});
			UVA_EdGraphNode* Spin = AddComboNode(Graph, TEXT("Charged Spin"), MontageC, {HitEvent});
			UVA_EdGraphNode* Finisher = AddComboNode(Graph, TEXT("Finisher"), MontageC, {FVA_NodeTransitionRule()});
			UVA_EdGraphEndNode* End = AddNode<UVA_EdGraphEndNode>(Graph);
			const auto Place = [](UEdGraphNode& Node, int32 X, int32 Y)
			{
				Node.NodePosX = X;
				Node.NodePosY = Y;
			};
			Place(*Start, 0, 230);
			Place(*Light1, 220, 200);
			Place(*Light2, 640, 0);
			Place(*Heavy, 640, 200);
			Place(*Spin, 640, 400);
			Place(*Finisher, 1060, 0);
			Place(*End, 1360, 260);

			Connect(GetOutputs(*Start)[0], *Light1);
			const TArray<UEdGraphPin*> Light1Outputs = GetOutputs(*Light1);
			Connect(Light1Outputs[0], *Light2);
			Connect(Light1Outputs[1], *Heavy);
			Connect(Light1Outputs[2], *Spin);
			Connect(GetOutputs(*Light2)[0], *Finisher);
			Connect(GetOutputs(*Heavy)[0], *End);
			Connect(GetOutputs(*Spin)[0], *End);
			Connect(GetOutputs(*Finisher)[0], *End);
		}

		// The charge sample's chips in the Action and the Keyboard and mouse modes, and the hover tooltip of the 0.5 s chip listing the levels
		TEST_METHOD(ChargeChipsAndTooltip)
		{
			UVA_ComboEditorSettings::Get()->SetKeyDisplay(EVA_ComboKeyDisplay::Action);
			OpenAsset([this](UEdGraph& Graph) { FillChargeSample(Graph); });

			TestCommandBuilder
				.Until(TEXT("the chips show actions and are painted"),
					[this]()
					{
						FIntPoint Offset;
						return ChipKeyText(TEXT("Light 1"), 1) == TEXT("VA_TestAttack") && GetChipOffset(TEXT("Light 1"), 1, Offset);
					})
				.WaitDelay(TEXT("the graph draws"), FTimespan::FromSeconds(0.5))
				.Then(
					[this]()
					{
						const FVA_GraphAssetEditorApp* App = FindEditor(*Asset);
						ChipsArea = FindGraphNodesRect(48.f);
						ASSERT_THAT(
							IsTrue(ChipsArea.IsSet() && TakeWidgetScreenshot(App->GetWorkingGraphUi().ToSharedRef(), FirstFrame, FirstFrameSize, &*ChipsArea),
								TEXT("the graph renders")));
						const FVA_ComboChipCache::FChip* Half = FindChip(*App, TEXT("Light 1"), 1);
						ASSERT_THAT(IsTrue(Half && FVA_ComboChipCache::MakeText(*Half) == TEXT("VA_TestAttack hold 0.5s") && Half->Model.MeterRank == 1
											   && Half->Model.MeterCount == 2,
							TEXT("the 0.5 s chip with half the meter")));
					});

			Drive(TEXT("click Keyboard and mouse"), [this]() { return Driver->FindElement(KeyDisplayLocator(TEXT("Keyboard and mouse")))->Click(); });
			TestCommandBuilder.Until(TEXT("the chips show keyboard keys"), [this]() { return ChipKeyText(TEXT("Light 1"), 1) == TEXT("LMB"); })
				.WaitDelay(TEXT("the graph draws"), FTimespan::FromSeconds(0.5))
				.Then(
					[this]()
					{
						TArray<FColor> KeyboardFrame;
						FIntPoint KeyboardFrameSize;
						const FVA_GraphAssetEditorApp* App = FindEditor(*Asset);
						ASSERT_THAT(IsTrue(TakeWidgetScreenshot(App->GetWorkingGraphUi().ToSharedRef(), KeyboardFrame, KeyboardFrameSize, &*ChipsArea)
											   && SaveStacked(TEXT("VA_ComboCharge_Chips"), FirstFrame, FirstFrameSize, KeyboardFrame, KeyboardFrameSize),
							TEXT("both modes render")));
					});

			Drive(TEXT("hover Light 1's 0.5 s chip"),
				[this]()
				{
					FIntPoint Offset;
					GetChipOffset(TEXT("Light 1"), 1, Offset);
					const TSharedRef<IAsyncDriverSequence, ESPMode::ThreadSafe> Sequence = Driver->CreateSequence();
					Sequence->Actions().MoveToElement(GraphEditorLocator(), Offset.X, Offset.Y);
					return Sequence->Perform();
				});
			TestCommandBuilder.Until(TEXT("the chip tooltip opens"), [this]() { return FindPanelToolTip().IsValid(); })
				.WaitDelay(TEXT("the tooltip draws"), FTimespan::FromSeconds(0.5))
				.Then(
					[this]()
					{
						const TSharedPtr<SWidget> ToolTip = FindPanelToolTip();
						ASSERT_THAT(IsTrue(ToolTip.IsValid(), TEXT("the tooltip stays open")));
						FString Text;
						CollectTexts(*ToolTip, Text);
						ASSERT_THAT(IsTrue(Text.Contains(TEXT("Charge levels: tap, 0.5 s, 1.0 s on this node")), *Text));
						ASSERT_THAT(IsTrue(SaveWidgetScreenshot(ToolTip.ToSharedRef(), TEXT("VA_ComboCharge_Tooltip")), TEXT("the tooltip renders")));
					});
		}

		// A real hold in the playground: the mouse button held in the viewport until the overlay shows the 0.5 s level, then released, takes the
		// 0.5 s rule
		TEST_METHOD(ChargePlaygroundHold)
		{
			OpenAsset(
				[this](UEdGraph& Graph)
				{
					UInputAction* Attack = LoadInputAction(TEXT("IA_VA_TestAttack"));
					UAnimMontage* Sections = LoadMontage(TEXT("AM_VA_Test_Sections"));
					UAnimMontage* MontageB = LoadMontage(TEXT("AM_VA_Test_B"));
					UAnimMontage* MontageC = LoadMontage(TEXT("AM_VA_Test_C"));
					ASSERT_THAT(IsTrue(Attack && Sections && MontageB && MontageC));
					Asset->ActivationInput = Attack;
					Asset->InputMappingContext = LoadMappingContext(TEXT("IMC_VA_Test"));

					UVA_EdGraphNode* A = AddComboNode(Graph, TEXT("A"), Sections, {MakeHold(Attack, 0.f), MakeHold(Attack, 0.5f), MakeHold(Attack, 1.f)});
					UVA_EdGraphNode* B = AddComboNode(Graph, TEXT("B"), MontageB, {FVA_NodeTransitionRule()}, 600.f);
					UVA_EdGraphNode* C = AddComboNode(Graph, TEXT("C"), MontageC, {FVA_NodeTransitionRule()}, 600.f);
					UVA_EdGraphNode* D = AddComboNode(Graph, TEXT("D"), MontageB, {FVA_NodeTransitionRule()}, 600.f);
					UVA_EdGraphEndNode* End = AddNode<UVA_EdGraphEndNode>(Graph, FVector2f(900.f, 0.f));
					Connect(GetOutputs(*FindStartNode(Graph))[0], *A);
					const TArray<UEdGraphPin*> Outputs = GetOutputs(*A);
					Connect(Outputs[0], *B);
					Connect(Outputs[1], *C);
					Connect(Outputs[2], *D);
					for (UVA_EdGraphNode* Node : {B, C, D})
					{
						Connect(GetOutputs(*Node)[0], *End);
					}
				});

			Drive(TEXT("click Input"), [this]() { return Driver->FindElement(By::Id(TEXT("VA_ComboPreviewInput")))->Click(); });
			TestCommandBuilder.Until(TEXT("the playground starts"), [this]() { return GetPreviewScene() && GetPreviewScene()->IsPlaygroundActive(); })
				.WaitDelay(TEXT("the character draws"), FTimespan::FromSeconds(0.5));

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
				.Then([this]() { ASSERT_THAT(IsTrue(CapturePreviewViewport(TEXT("VA_ComboCharge_Playground")), TEXT("the overlay renders"))); });
			Drive(TEXT("release the mouse button"),
				[this]()
				{
					const TSharedRef<IAsyncDriverSequence, ESPMode::ThreadSafe> Sequence = Driver->CreateSequence();
					Sequence->Actions().Release(EMouseButtons::Left);
					return Sequence->Perform();
				});
			TestCommandBuilder.Until(TEXT("the release takes the 0.5 s rule"), [this]() { return GetPlaygroundNode() == FName(TEXT("C")); })
				.Then([this]() { ASSERT_THAT(IsTrue(GetPreviewScene()->GetChargeText().IsEmpty(), TEXT("the charge ends"))); });
		}

		// PlaygroundCaptures' first root motion frame, and ChargeChipsAndTooltip's Action frame and the area both modes capture
		TOptional<FSlateRect> ChipsArea;
		TArray<FColor> FirstFrame;
		FIntPoint FirstFrameSize = FIntPoint::ZeroValue;
		FVector FirstLocation = FVector::ZeroVector;
		FVector FirstViewLocation = FVector::ZeroVector;
	};
} // namespace VA_ComboEditorTests
