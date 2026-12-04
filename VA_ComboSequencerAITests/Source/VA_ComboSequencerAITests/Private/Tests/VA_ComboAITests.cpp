// Copyright (c) 2026 Vanan Andreas.

#include "AIController.h"
#include "ActorComponents/VA_ComboComponent.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/Composites/BTComposite_Selector.h"
#include "BehaviorTree/Composites/BTComposite_Sequence.h"
#include "BehaviorTree/VA_BTDecorator_IsComboActive.h"
#include "BehaviorTree/VA_BTTask_RunCombo.h"
#include "BehaviorTree/VA_BTTask_SetAIChargeHold.h"
#include "CQTest.h"
#include "Components/StateTreeComponent.h"
#include "Components/StateTreeComponentSchema.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "InputAction.h"
#include "StateTree.h"
#include "StateTree/VA_StateTreeIsComboActiveCondition.h"
#include "StateTree/VA_StateTreeRunComboTask.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeEditorData.h"
#include "StateTreeState.h"
#include "UObject/StrongObjectPtr.h"
#include "VA_ComboAITestBehaviorTree.h"
#include "VA_ComboAITestFindTargetTask.h"
#include "VA_ComboAITestHoldTask.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestListener.h"
#include "VA_ComboTestWorld.h"

namespace VA_ComboAITests
{
	using namespace VA_ComboTests;

	constexpr EAutomationTestFlags ComboTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// Longer than any generated graph's montages take to play out
	constexpr float RunTimeout = 10.f;

	// An AI-controlled pawn with a target in front of it. A pawn without a player needs a target to run combos.
	struct FAIFixture
	{
		FTestWorld World;
		AVA_ComboTestCharacter* Owner = nullptr;
		AVA_ComboTestCharacter* Target = nullptr;
		UVA_ComboComponent* Combo = nullptr;
		AAIController* Controller = nullptr;
		TStrongObjectPtr<UVA_ComboTestListener> Listener;

		void Spawn()
		{
			// UWorld::CreateWorld creates an AI system only for editor worlds, and blackboards need one
			World.Get().CreateAISystem();
			Owner = &World.SpawnCharacter(FVector::ZeroVector);
			Target = &World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			Combo = Owner->GetComboComponent();
			Controller = World.Get().SpawnActor<AAIController>();
			Controller->Possess(Owner);
			Listener.Reset(NewObject<UVA_ComboTestListener>());
			Listener->Listen(*Combo);
		}

		bool TickUntilRunning()
		{
			return World.TickUntil([this]() { return Combo->IsGraphRunning(); }, 1.f);
		}

		// The indices of the nodes the runs started, in order, such as "1 2"
		FString StartedNodes() const
		{
			TArray<FString> Nodes;
			for (const UVA_ComboTestListener::FStartedStep& Step : Listener->StartedSteps)
			{
				Nodes.Add(FString::FromInt(Step.Data.CurrentNodeIndex));
			}
			return FString::Join(Nodes, TEXT(" "));
		}
	};

	// CG_VA_Auto's nodes in the order a run starts them
	FString AutoNodes(const UVA_GraphAsset& Auto)
	{
		return FString::Printf(TEXT("%d %d"), FindNode(Auto, TEXT("A")), FindNode(Auto, TEXT("B")));
	}

	// FlowAbortMode is protected and set in the behavior tree editor
	void SetFlowAbortMode(UBTDecorator& Decorator, EBTFlowAbortMode::Type Mode)
	{
		const FByteProperty* Property = CastField<FByteProperty>(UBTDecorator::StaticClass()->FindPropertyByName(TEXT("FlowAbortMode")));
		check(Property);
		Property->SetPropertyValue_InContainer(&Decorator, static_cast<uint8>(Mode));
	}

	FString ActiveNodeName(const UBehaviorTreeComponent& Brain)
	{
		const UBTNode* Node = Brain.GetActiveNode();
		return Node ? Node->GetNodeName() : FString();
	}

	// Starts Tree on the fixture's controller, with the fixture's target under Target in the blackboard
	UBehaviorTreeComponent* StartBehaviorTree(FAIFixture& Fixture, UBehaviorTree& Tree)
	{
		UBlackboardComponent* Blackboard = nullptr;
		if (!Fixture.Controller->UseBlackboard(Tree.BlackboardAsset, Blackboard) || !Blackboard)
		{
			return nullptr;
		}

		Blackboard->SetValueAsObject(TargetKeyName, Fixture.Target);
		return Fixture.Controller->RunBehaviorTree(&Tree) ? Cast<UBehaviorTreeComponent>(Fixture.Controller->GetBrainComponent()) : nullptr;
	}

	// A StateTree for UStateTreeComponent whose root state Build fills. Null when the compile fails.
	UStateTree* CompileStateTree(TFunctionRef<void(UStateTreeEditorData&, UStateTreeState&)> Build)
	{
		UStateTree* Tree = NewObject<UStateTree>(GetTransientPackage());
		UStateTreeEditorData* EditorData = NewObject<UStateTreeEditorData>(Tree);
		EditorData->Schema = NewObject<UStateTreeComponentSchema>(EditorData);
		Tree->EditorData = EditorData;
		Build(*EditorData, EditorData->AddSubTree(TEXT("Root")));

		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		if (!Compiler.Compile(*Tree))
		{
			Log.DumpToLog(LogTemp);
			return nullptr;
		}
		return Tree;
	}

	TEST_CLASS_WITH_FLAGS(BehaviorTree, "VA.ComboSequencer.AI", ComboTestFlags)
	{
		FAIFixture Fixture;

		BEFORE_EACH()
		{
			Fixture.Spawn();
		}

		// Sequence: the Set AI Charge Hold tasks AddHolds adds, then Run Combo with Charge. Returns the node the run leaves A for.
		int32 RunChargeAfterHolds(UVA_GraphAsset & Charge, TFunctionRef<void(FBehaviorTreeBuilder&, UBTCompositeNode&, const UInputAction*)> AddHolds)
		{
			const UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(Charge.GetNodeInfo(FindNode(Charge, TEXT("A"))));
			if (!InfoA || InfoA->Transitions.Num() != 3)
			{
				return INDEX_NONE;
			}

			FBehaviorTreeBuilder Builder;
			UBTComposite_Sequence& Root = Builder.SetRoot<UBTComposite_Sequence>();
			AddHolds(Builder, Root, InfoA->Transitions[0].InputAction.Get());
			Builder.AddRunCombo(Root, &Charge);
			if (!StartBehaviorTree(Fixture, *Builder.Tree)
				|| !Fixture.World.TickUntil([this]() { return Fixture.Listener->StartedSteps.Num() >= 2; }, RunTimeout))
			{
				return INDEX_NONE;
			}
			return Fixture.Listener->StartedSteps[1].Data.CurrentNodeIndex;
		}

		TEST_METHOD(RunComboPlaysToTheEnd)
		{
			UVA_GraphAsset* Auto = LoadGraph(TEXT("CG_VA_Auto"));
			ASSERT_THAT(IsNotNull(Auto));
			FBehaviorTreeBuilder Builder;
			UBTComposite_Sequence& Root = Builder.SetRoot<UBTComposite_Sequence>();
			Builder.AddRunCombo(Root, Auto);
			Builder.AddWait(Root, TEXT("After"));

			UBehaviorTreeComponent* Brain = StartBehaviorTree(Fixture, *Builder.Tree);
			ASSERT_THAT(IsNotNull(Brain));
			ASSERT_THAT(IsTrue(Fixture.TickUntilRunning(), TEXT("the task starts the combo")));
			ASSERT_THAT(IsTrue(Fixture.Combo->GetCurrentTarget() == Fixture.Target, TEXT("the blackboard's actor is the target")));
			ASSERT_THAT(AreEqual(FString(TEXT("Run Combo")), ActiveNodeName(*Brain)));
			ASSERT_THAT(IsTrue(Fixture.World.TickUntil([Brain]() { return ActiveNodeName(*Brain) == TEXT("After"); }, RunTimeout),
				TEXT("the task succeeds when the run ends")));
			ASSERT_THAT(AreEqual(1, Fixture.Listener->NumFinished));
			ASSERT_THAT(AreEqual(AutoNodes(*Auto), Fixture.StartedNodes()));
		}

		TEST_METHOD(AbortStopsTheGraph)
		{
			UVA_GraphAsset* Auto = LoadGraph(TEXT("CG_VA_Auto"));
			ASSERT_THAT(IsNotNull(Auto));
			FBehaviorTreeBuilder Builder;
			Builder.AddRunCombo(Builder.SetRoot<UBTComposite_Sequence>(), Auto);

			UBehaviorTreeComponent* Brain = StartBehaviorTree(Fixture, *Builder.Tree);
			ASSERT_THAT(IsNotNull(Brain));
			ASSERT_THAT(IsTrue(Fixture.TickUntilRunning()));
			Brain->StopTree(EBTStopMode::Safe);
			ASSERT_THAT(IsFalse(Fixture.Combo->IsGraphRunning(), TEXT("the abort stops the graph")));
			ASSERT_THAT(IsFalse(Fixture.Combo->OnComboGraphFinishedNative.IsBound(), TEXT("the task stops waiting")));
		}

		// CG_VA_Charge's A: rule 0 taps to B, rule 1 holds 0.5 s to C and rule 2 holds 1.0 s to D
		TEST_METHOD(ChargeHoldPicksTheLevel)
		{
			UVA_GraphAsset* Charge = LoadGraph(TEXT("CG_VA_Charge"));
			ASSERT_THAT(IsNotNull(Charge));
			const int32 Node = RunChargeAfterHolds(*Charge,
				[](FBehaviorTreeBuilder& Builder, UBTCompositeNode& Root, const UInputAction* Attack)
				{
					UVA_BTTask_SetAIChargeHold& Hold = Builder.AddTask<UVA_BTTask_SetAIChargeHold>(Root);
					Hold.Action = Attack;
					Hold.Seconds = 0.6f;
				});
			ASSERT_THAT(AreEqual(FindNode(*Charge, TEXT("C")), Node, TEXT("a 0.6 s hold takes the 0.5 s level")));
		}

		TEST_METHOD(ClearedHoldTakesTheFirstRule)
		{
			UVA_GraphAsset* Charge = LoadGraph(TEXT("CG_VA_Charge"));
			ASSERT_THAT(IsNotNull(Charge));
			const int32 Node = RunChargeAfterHolds(*Charge,
				[](FBehaviorTreeBuilder& Builder, UBTCompositeNode& Root, const UInputAction* Attack)
				{
					UVA_BTTask_SetAIChargeHold& Hold = Builder.AddTask<UVA_BTTask_SetAIChargeHold>(Root);
					Hold.Action = Attack;
					Hold.Seconds = 0.6f;
					UVA_BTTask_SetAIChargeHold& Clear = Builder.AddTask<UVA_BTTask_SetAIChargeHold>(Root);
					Clear.Action = Attack;
					Clear.bClear = true;
				});
			ASSERT_THAT(AreEqual(FindNode(*Charge, TEXT("B")), Node, TEXT("rule order takes the tap")));
		}

		// Selector: Busy under Is Combo Active, which aborts both ways, then Idle
		TEST_METHOD(IsComboActiveFollowsTheRun)
		{
			UVA_GraphAsset* Auto = LoadGraph(TEXT("CG_VA_Auto"));
			ASSERT_THAT(IsNotNull(Auto));
			FBehaviorTreeBuilder Builder;
			UBTComposite_Selector& Root = Builder.SetRoot<UBTComposite_Selector>();
			UVA_BTDecorator_IsComboActive* IsComboActive = NewObject<UVA_BTDecorator_IsComboActive>(Builder.Tree);
			SetFlowAbortMode(*IsComboActive, EBTFlowAbortMode::Both);
			Builder.AddWait(Root, TEXT("Busy"), IsComboActive);
			Builder.AddWait(Root, TEXT("Idle"));

			UBehaviorTreeComponent* Brain = StartBehaviorTree(Fixture, *Builder.Tree);
			ASSERT_THAT(IsNotNull(Brain));
			ASSERT_THAT(IsTrue(Fixture.World.TickUntil([Brain]() { return ActiveNodeName(*Brain) == TEXT("Idle"); }, 1.f)));
			Fixture.Combo->SetCurrentTarget(Fixture.Target);
			ASSERT_THAT(IsTrue(Fixture.Combo->TryStartGraph(Auto)));
			ASSERT_THAT(IsTrue(
				Fixture.World.TickUntil([Brain]() { return ActiveNodeName(*Brain) == TEXT("Busy"); }, 1.f), TEXT("the run's start aborts the lower branch")));
			ASSERT_THAT(IsTrue(Fixture.World.TickUntil([Brain]() { return ActiveNodeName(*Brain) == TEXT("Idle"); }, RunTimeout),
				TEXT("the run's end aborts its own branch")));
			ASSERT_THAT(IsFalse(Fixture.Combo->IsGraphRunning()));
		}
	};

	TEST_CLASS_WITH_FLAGS(StateTree, "VA.ComboSequencer.AI", ComboTestFlags)
	{
		FAIFixture Fixture;

		BEFORE_EACH()
		{
			Fixture.Spawn();
		}

		// Adds a StateTree component that runs Tree to the pawn and starts it
		UStateTreeComponent& StartStateTree(UStateTree & Tree)
		{
			UStateTreeComponent* Brain = NewObject<UStateTreeComponent>(Fixture.Owner);
			Brain->SetStartLogicAutomatically(false);
			Brain->SetStateTree(&Tree);
			Brain->RegisterComponent();
			Brain->StartLogic();
			return *Brain;
		}

		// The root state finds the target and runs Graph at it, and the tree succeeds when Run Combo does
		UStateTree* CompileRunComboTree(UVA_GraphAsset & Graph)
		{
			return CompileStateTree(
				[&Graph](UStateTreeEditorData& EditorData, UStateTreeState& Root)
				{
					Root.AddTask<FVA_ComboAITestFindTargetTask>();
					Root.AddTask<FVA_StateTreeRunComboTask>().GetInstanceData().ComboAsset = &Graph;
					EditorData.AddPropertyBinding(Root.Tasks[0], TEXT("Target"), Root.Tasks[1], TEXT("Target"));
					Root.AddTransition(EStateTreeTransitionTrigger::OnStateSucceeded, EStateTreeTransitionType::Succeeded);
				});
		}

		TEST_METHOD(RunComboPlaysToTheEnd)
		{
			UVA_GraphAsset* Auto = LoadGraph(TEXT("CG_VA_Auto"));
			ASSERT_THAT(IsNotNull(Auto));
			UStateTree* Tree = CompileRunComboTree(*Auto);
			ASSERT_THAT(IsNotNull(Tree, TEXT("the tree compiles")));

			UStateTreeComponent& Brain = StartStateTree(*Tree);
			ASSERT_THAT(IsTrue(Fixture.TickUntilRunning(), TEXT("the task starts the combo")));
			ASSERT_THAT(IsTrue(Fixture.Combo->GetCurrentTarget() == Fixture.Target, TEXT("the bound target is the target")));
			ASSERT_THAT(IsTrue(Fixture.World.TickUntil([&Brain]() { return Brain.GetStateTreeRunStatus() == EStateTreeRunStatus::Succeeded; }, RunTimeout),
				TEXT("the task succeeds when the run ends")));
			ASSERT_THAT(AreEqual(1, Fixture.Listener->NumFinished));
			ASSERT_THAT(AreEqual(AutoNodes(*Auto), Fixture.StartedNodes()));
		}

		TEST_METHOD(StopLogicStopsTheGraph)
		{
			UVA_GraphAsset* Auto = LoadGraph(TEXT("CG_VA_Auto"));
			ASSERT_THAT(IsNotNull(Auto));
			UStateTree* Tree = CompileRunComboTree(*Auto);
			ASSERT_THAT(IsNotNull(Tree, TEXT("the tree compiles")));

			UStateTreeComponent& Brain = StartStateTree(*Tree);
			ASSERT_THAT(IsTrue(Fixture.TickUntilRunning()));
			Brain.StopLogic(TEXT("test"));
			ASSERT_THAT(IsFalse(Fixture.Combo->IsGraphRunning(), TEXT("leaving the state stops the graph")));
			ASSERT_THAT(IsFalse(Fixture.Combo->OnComboGraphFinishedNative.IsBound(), TEXT("the task stops waiting")));
		}

		// Idle goes to Busy while a combo runs, and Busy goes back to Idle when none runs
		TEST_METHOD(IsComboActiveFollowsTheRun)
		{
			UVA_GraphAsset* Auto = LoadGraph(TEXT("CG_VA_Auto"));
			ASSERT_THAT(IsNotNull(Auto));
			UStateTree* Tree = CompileStateTree(
				[](UStateTreeEditorData&, UStateTreeState& Root)
				{
					UStateTreeState& Idle = Root.AddChildState(TEXT("Idle"));
					UStateTreeState& Busy = Root.AddChildState(TEXT("Busy"));
					Idle.AddTask<FVA_ComboAITestHoldTask>();
					Busy.AddTask<FVA_ComboAITestHoldTask>();
					Idle.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Busy)
						.AddConditionWithOuter<FVA_StateTreeIsComboActiveCondition>(&Idle);
					Busy.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Idle)
						.AddConditionWithOuter<FVA_StateTreeIsComboActiveCondition>(&Busy)
						.GetNode()
						.bInvert = true;
				});
			ASSERT_THAT(IsNotNull(Tree, TEXT("the tree compiles")));

			UStateTreeComponent& Brain = StartStateTree(*Tree);
			const auto IsIn = [&Brain](const TCHAR* State)
			{
				return Brain.GetActiveStateNames().Contains(FName(State));
			};
			ASSERT_THAT(IsTrue(Fixture.World.TickUntil([&IsIn]() { return IsIn(TEXT("Idle")); }, 1.f)));
			Fixture.Combo->SetCurrentTarget(Fixture.Target);
			ASSERT_THAT(IsTrue(Fixture.Combo->TryStartGraph(Auto)));
			ASSERT_THAT(IsTrue(Fixture.World.TickUntil([&IsIn]() { return IsIn(TEXT("Busy")); }, 1.f), TEXT("the run's start passes the condition")));
			ASSERT_THAT(IsTrue(Fixture.World.TickUntil([&IsIn]() { return IsIn(TEXT("Idle")); }, RunTimeout), TEXT("the run's end passes the inverted one")));
			ASSERT_THAT(IsFalse(Fixture.Combo->IsGraphRunning()));
		}
	};
} // namespace VA_ComboAITests
