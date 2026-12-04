// Copyright (c) 2026 Vanan Andreas.

#include "ActorComponents/VA_ComboComponent.h"
#include "CQTest.h"
#include "Execution/VA_ComboExecutor_Montage.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Graph/TransitionValidators/VA_TransitionValidator_TargetDist.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_NodeTransitionRule.h"
#include "Modules/ModuleManager.h"
#include "UObject/StrongObjectPtr.h"
#include "VA_ComboSequencerTags.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestExecutor.h"
#include "VA_ComboTestListener.h"
#include "VA_ComboTestWorld.h"

namespace VA_ComboUnitComponentTests
{
	using namespace VA_ComboTests;

	constexpr EAutomationTestFlags ComboTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	TEST_CLASS_WITH_FLAGS(Component, "VA.ComboSequencer.Unit", ComboTestFlags)
	{
		FTestWorld World;
		AVA_ComboTestCharacter* Owner = nullptr;
		AVA_ComboTestCharacter* Target = nullptr;
		UVA_ComboComponent* Combo = nullptr;
		TStrongObjectPtr<UVA_ComboTestListener> Listener;

		BEFORE_EACH()
		{
			Owner = &World.SpawnCharacter(FVector::ZeroVector);
			Target = &World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			Combo = Owner->GetComboComponent();

			// Unpossessed pawns only attack with a target
			Combo->SetCurrentTarget(Target);

			Listener.Reset(NewObject<UVA_ComboTestListener>());
			Listener->Listen(*Combo);
		}

		UVA_GraphAsset* Graph(const TCHAR* AssetName)
		{
			UVA_GraphAsset* Asset = LoadGraph(AssetName);
			if (Asset)
			{
				Combo->AddComboAsset(Asset);
			}
			return Asset;
		}

		TEST_METHOD(ExecutorSelection)
		{
			const UVA_ComboExecutor* DefaultExecutor = Combo->GetExecutor();
			ASSERT_THAT(IsNotNull(DefaultExecutor));
			if (FModuleManager::Get().IsModuleLoaded(TEXT("VA_ComboSequencerGAS")))
			{
				ASSERT_THAT(AreEqual(FString(TEXT("VA_ComboExecutor_Ability")), DefaultExecutor->GetClass()->GetName()));
			}
			else
			{
				ASSERT_THAT(IsTrue(DefaultExecutor->GetClass() == UVA_ComboExecutor_Montage::StaticClass(), DefaultExecutor->GetClass()->GetName()));
			}

			// The first test executor gets every asset, then loses every asset when the second one replaces it
			UVA_ComboTestExecutor& First = UseTestExecutor(*Combo);
			UVA_ComboTestExecutor& Second = UseTestExecutor(*Combo);
			const TArray<TObjectPtr<UVA_GraphAsset>>& Assets = Combo->GetComboAssets();
			ASSERT_THAT(IsTrue(Assets.Num() > 0));
			ASSERT_THAT(AreEqual(Assets.Num() * 2, First.AssetEvents.Num()));
			ASSERT_THAT(AreEqual(Assets.Num(), Second.AssetEvents.Num()));
			for (int32 AssetIndex = 0; AssetIndex < Assets.Num(); ++AssetIndex)
			{
				ASSERT_THAT(IsTrue(First.AssetEvents[AssetIndex].Asset.Get() == Assets[AssetIndex] && First.AssetEvents[AssetIndex].bAdded));
				ASSERT_THAT(IsTrue(
					First.AssetEvents[Assets.Num() + AssetIndex].Asset.Get() == Assets[AssetIndex] && !First.AssetEvents[Assets.Num() + AssetIndex].bAdded));
				ASSERT_THAT(IsTrue(Second.AssetEvents[AssetIndex].Asset.Get() == Assets[AssetIndex] && Second.AssetEvents[AssetIndex].bAdded));
			}

			TestRunner->AddExpectedErrorPlain(TEXT("its outer must be the component"), EAutomationExpectedErrorFlags::Contains, 1);
			UVA_ComboTestExecutor* Foreign = NewObject<UVA_ComboTestExecutor>(Target->GetComboComponent());
			Combo->SetExecutor(Foreign);
			ASSERT_THAT(IsTrue(Combo->GetExecutor() == &Second, TEXT("an executor with another outer is rejected")));
		}

		TEST_METHOD(InstantTraversal)
		{
			UVA_GraphAsset* Instant = Graph(TEXT("CG_VA_Instant"));
			ASSERT_THAT(IsNotNull(Instant));
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);
			Executor.NextResult = EVA_NodeExecuteResult::CompletedImmediately;

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Instant)));

			const int32 Start = FindNodeOfType(*Instant, EVA_GraphNodeType::StartNode);
			const int32 A = FindNode(*Instant, TEXT("A"));
			const int32 B = FindNode(*Instant, TEXT("B"));
			ASSERT_THAT(AreEqual(2, Executor.ExecutedSteps.Num()));
			const FVA_ComboStepData& First = Executor.ExecutedSteps[0].Data;
			const FVA_ComboStepData& Second = Executor.ExecutedSteps[1].Data;
			ASSERT_THAT(IsTrue(First.PreviousNodeIndex == Start && First.CurrentNodeIndex == A && First.TransitionIndex == 0, TEXT("step A")));
			ASSERT_THAT(IsTrue(Second.PreviousNodeIndex == A && Second.CurrentNodeIndex == B && Second.TransitionIndex == 0, TEXT("step B")));
			ASSERT_THAT(AreEqual(static_cast<int32>(static_cast<uint8>(First.StepId + 1)), static_cast<int32>(Second.StepId)));
			ASSERT_THAT(AreEqual(1, Listener->NumFinished));
			ASSERT_THAT(IsFalse(Combo->IsGraphRunning()));
		}

		TEST_METHOD(StartGuards)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			UVA_GraphAsset* Event = LoadGraph(TEXT("CG_VA_Event"));
			UVA_GraphAsset* Unwired = CopyGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsTrue(Basic && Event && Unwired));
			UseTestExecutor(*Combo);

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Basic)));
			ASSERT_THAT(IsFalse(Combo->TryStartGraph(Event), TEXT("a second graph while one runs")));
			Combo->StopGraph();

			ASSERT_THAT(IsFalse(Combo->TryStartGraph(nullptr)));

			const int32 Start = FindNodeOfType(*Unwired, EVA_GraphNodeType::StartNode);
			Unwired->OutputTargets[Unwired->Nodes[Start].FirstOutput] = INDEX_NONE;
			Listener->NumFinished = 0;
			TestRunner->AddExpectedMessagePlain(TEXT("has no wired start node"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			ASSERT_THAT(IsFalse(Combo->TryStartGraph(Unwired)));
			ASSERT_THAT(AreEqual(0, Listener->NumFinished));
		}

		TEST_METHOD(EventGated)
		{
			UVA_GraphAsset* Event = LoadGraph(TEXT("CG_VA_Event"));
			ASSERT_THAT(IsNotNull(Event));

			// The player-controlled owner. EventGatedAI covers an AI owner.
			PossessAsPlayer(*Owner);
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);
			const int32 B = FindNode(*Event, TEXT("B"));

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Event)));
			ASSERT_THAT(AreEqual(1, Executor.ExecutedSteps.Num()));
			Combo->SendComboEvent(VA_ComboSequencerTestTags::Event_Hit);
			ASSERT_THAT(AreEqual(1, Executor.ExecutedSteps.Num(), TEXT("the event does not interrupt")));
			Executor.Finish(false);
			ASSERT_THAT(AreEqual(2, Executor.ExecutedSteps.Num()));
			ASSERT_THAT(AreEqual(B, static_cast<int32>(Executor.ExecutedSteps[1].Data.CurrentNodeIndex)));
			Executor.Finish(false);
			ASSERT_THAT(IsFalse(Combo->IsGraphRunning()));
			ASSERT_THAT(AreEqual(1, Listener->NumFinished));

			// Without the event A's only rule fails
			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Event)));
			Executor.Finish(false);
			ASSERT_THAT(IsFalse(Combo->IsGraphRunning()));
			ASSERT_THAT(AreEqual(3, Executor.ExecutedSteps.Num(), TEXT("B does not run without the event")));
		}

		TEST_METHOD(EventHierarchical)
		{
			UVA_GraphAsset* Event = LoadGraph(TEXT("CG_VA_Event"));
			ASSERT_THAT(IsNotNull(Event));
			PossessAsPlayer(*Owner);
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);

			// The rule's tag is Test.Event, the parent of the sent tag
			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Event)));
			Combo->SendComboEvent(VA_ComboSequencerTestTags::Event_Hit);
			Executor.Finish(false);
			ASSERT_THAT(AreEqual(2, Executor.ExecutedSteps.Num()));
			ASSERT_THAT(AreEqual(FindNode(*Event, TEXT("B")), static_cast<int32>(Executor.ExecutedSteps[1].Data.CurrentNodeIndex)));
		}

		TEST_METHOD(EventGatedAI)
		{
			UVA_GraphAsset* Event = LoadGraph(TEXT("CG_VA_Event"));
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsTrue(Event && Basic));
			ASSERT_THAT(IsFalse(Owner->IsPlayerControlled(), TEXT("the unpossessed owner is AI")));
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Event)));
			Executor.Finish(false);
			ASSERT_THAT(IsFalse(Combo->IsGraphRunning(), TEXT("without the event the graph stops")));
			ASSERT_THAT(AreEqual(1, Executor.ExecutedSteps.Num(), TEXT("AI waits for the gameplay event")));

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Event)));
			Combo->SendComboEvent(VA_ComboSequencerTestTags::Event);
			Executor.Finish(false);
			ASSERT_THAT(AreEqual(3, Executor.ExecutedSteps.Num()));
			ASSERT_THAT(
				AreEqual(FindNode(*Event, TEXT("B")), static_cast<int32>(Executor.ExecutedSteps[2].Data.CurrentNodeIndex), TEXT("B runs with the event")));
			Combo->StopGraph();

			// CG_VA_Basic's A.T0 has only an input action condition
			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Basic)));
			Executor.Finish(false);
			ASSERT_THAT(AreEqual(5, Executor.ExecutedSteps.Num()));
			ASSERT_THAT(AreEqual(
				FindNode(*Basic, TEXT("B")), static_cast<int32>(Executor.ExecutedSteps[4].Data.CurrentNodeIndex), TEXT("an input-only rule passes for AI")));
		}

		// AI takes the first rule whose conditions pass, without a press. Unit.Input.RulePairInput covers a player's press on the same pair.
		TEST_METHOD(RulePairInputAI)
		{
			UVA_GraphAsset* Basic = CopyGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			const int32 A = FindNode(*Basic, TEXT("A"));
			const int32 B = FindNode(*Basic, TEXT("B"));
			const int32 C = FindNode(*Basic, TEXT("C"));
			InsertGuardedRule(*Basic, A, C);
			ASSERT_THAT(IsFalse(Owner->IsPlayerControlled(), TEXT("the unpossessed owner is AI")));
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);

			for (const bool bAllowed : {false, true})
			{
				if (bAllowed)
				{
					Combo->AddLooseTag(VA_ComboSequencerTestTags::State_Allowed);
				}
				ASSERT_THAT(IsTrue(Combo->TryStartGraph(Basic)));
				Executor.Finish(false);
				ASSERT_THAT(AreEqual(bAllowed ? C : B, static_cast<int32>(Executor.ExecutedSteps.Last().Data.CurrentNodeIndex),
					bAllowed ? TEXT("with the tag the guarded rule") : TEXT("without the tag the else rule")));
				Combo->StopGraph();
			}
		}

		// An event pair: the player and AI take the guarded rule to End with the tag, and the else rule to B without it
		TEST_METHOD(RulePairEvent)
		{
			UVA_GraphAsset* Event = CopyGraph(TEXT("CG_VA_Event"));
			ASSERT_THAT(IsNotNull(Event));
			const int32 A = FindNode(*Event, TEXT("A"));
			const int32 B = FindNode(*Event, TEXT("B"));
			InsertGuardedRule(*Event, A, FindNodeOfType(*Event, EVA_GraphNodeType::EndNode));

			PossessAsPlayer(*Owner);
			UVA_ComboComponent* AICombo = Target->GetComboComponent();
			AICombo->SetCurrentTarget(Owner);
			ASSERT_THAT(IsTrue(Owner->IsPlayerControlled() && !Target->IsPlayerControlled()));

			for (UVA_ComboComponent* Component : {Combo, AICombo})
			{
				UVA_ComboTestExecutor& Executor = UseTestExecutor(*Component);
				for (const bool bAllowed : {false, true})
				{
					if (bAllowed)
					{
						Component->AddLooseTag(VA_ComboSequencerTestTags::State_Allowed);
					}
					const int32 NumSteps = Executor.ExecutedSteps.Num();
					ASSERT_THAT(IsTrue(Component->TryStartGraph(Event)));
					Component->SendComboEvent(VA_ComboSequencerTestTags::Event_Hit);
					Executor.Finish(false);
					if (bAllowed)
					{
						ASSERT_THAT(AreEqual(NumSteps + 1, Executor.ExecutedSteps.Num(), TEXT("with the tag the guarded rule ends the run")));
					}
					else
					{
						ASSERT_THAT(AreEqual(NumSteps + 2, Executor.ExecutedSteps.Num()));
						ASSERT_THAT(
							AreEqual(B, static_cast<int32>(Executor.ExecutedSteps.Last().Data.CurrentNodeIndex), TEXT("without the tag the else rule")));
						Executor.Finish(false);
					}
					ASSERT_THAT(IsFalse(Component->IsGraphRunning()));
				}
			}
		}

		// A: [1 no trigger to End, 2 event that interrupts in the window to B]. The event's interrupt takes rule 2, the node end takes rule 1.
		TEST_METHOD(InterruptTakesItsRule)
		{
			UVA_GraphAsset* Graph = CopyGraph(TEXT("CG_VA_EventInterrupt"));
			ASSERT_THAT(IsNotNull(Graph));
			const int32 A = FindNode(*Graph, TEXT("A"));
			const int32 B = FindNode(*Graph, TEXT("B"));
			InsertRule(*Graph, A, FVA_NodeTransitionRule(), FindNodeOfType(*Graph, EVA_GraphNodeType::EndNode));

			PossessAsPlayer(*Owner);
			UVA_ComboComponent* AICombo = Target->GetComboComponent();
			AICombo->SetCurrentTarget(Owner);

			for (UVA_ComboComponent* Component : {Combo, AICombo})
			{
				UVA_ComboTestExecutor& Executor = UseTestExecutor(*Component);

				// The interrupt ends the node, as the montage executor reports it
				ASSERT_THAT(IsTrue(Component->TryStartGraph(Graph)));
				Component->SendComboEvent(VA_ComboSequencerTestTags::Event_Hit);
				Component->AddLooseTag(VA_ComboSequencerTags::State_TransitionWindow);
				ASSERT_THAT(AreEqual(1, Executor.NumInterrupts, TEXT("the event interrupts in the window")));
				Executor.Finish(true);
				ASSERT_THAT(AreEqual(B, static_cast<int32>(Executor.ExecutedSteps.Last().Data.CurrentNodeIndex), TEXT("the interrupt takes the event's rule")));
				Component->StopGraph();
				Component->RemoveLooseTag(VA_ComboSequencerTags::State_TransitionWindow);

				// The node reports a normal end after the requested interrupt, as the GAS executor can a tick late
				ASSERT_THAT(IsTrue(Component->TryStartGraph(Graph)));
				Component->SendComboEvent(VA_ComboSequencerTestTags::Event_Hit);
				Component->AddLooseTag(VA_ComboSequencerTags::State_TransitionWindow);
				Executor.Finish(false);
				ASSERT_THAT(AreEqual(B, static_cast<int32>(Executor.ExecutedSteps.Last().Data.CurrentNodeIndex), TEXT("keyed on the requested interrupt")));
				Component->StopGraph();
				Component->RemoveLooseTag(VA_ComboSequencerTags::State_TransitionWindow);

				// Without the event the node end takes rule 1
				const int32 NumSteps = Executor.ExecutedSteps.Num();
				ASSERT_THAT(IsTrue(Component->TryStartGraph(Graph)));
				Executor.Finish(false);
				ASSERT_THAT(AreEqual(NumSteps + 1, Executor.ExecutedSteps.Num()));
				ASSERT_THAT(IsFalse(Component->IsGraphRunning(), TEXT("rule 1 leads to End")));
			}
		}

		TEST_METHOD(WindowInterrupt)
		{
			UVA_GraphAsset* EventInterrupt = Graph(TEXT("CG_VA_EventInterrupt"));
			ASSERT_THAT(IsNotNull(EventInterrupt));
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(EventInterrupt)));
			Combo->SendComboEvent(VA_ComboSequencerTestTags::Event_Hit);
			ASSERT_THAT(AreEqual(0, Executor.NumInterrupts, TEXT("the event before the window")));

			Combo->AddLooseTag(VA_ComboSequencerTags::State_TransitionWindow);
			ASSERT_THAT(AreEqual(1, Executor.NumInterrupts, TEXT("the window opens with the event pending")));

			Executor.Finish(true);
			ASSERT_THAT(AreEqual(2, Executor.ExecutedSteps.Num()));
			ASSERT_THAT(AreEqual(FindNode(*EventInterrupt, TEXT("B")), static_cast<int32>(Executor.ExecutedSteps[1].Data.CurrentNodeIndex)));

			Combo->RemoveLooseTag(VA_ComboSequencerTags::State_TransitionWindow);
			ASSERT_THAT(AreEqual(1, Executor.NumInterrupts, TEXT("closing the window does not interrupt")));
		}

		// The driver knows the rule that entered its node, also through a transition node
		TEST_METHOD(EntryRuleThroughTransitionNode)
		{
			UVA_GraphAsset* Hop = CopyGraph(TEXT("CG_VA_Hop"));
			ASSERT_THAT(IsNotNull(Hop));
			const int32 A = FindNode(*Hop, TEXT("A"));
			const int32 H = FindNode(*Hop, TEXT("H"));
			const int32 C = FindNode(*Hop, TEXT("C"));
			const UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(Hop->GetNodeInfo(A));
			ASSERT_THAT(IsTrue(InfoA && InfoA->Transitions.Num() > 0 && Hop->GetOutputTarget(A, 0) == H));
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Hop)));
			ASSERT_THAT(IsNull(Combo->GetStepEntryRule(Executor.ExecutedSteps.Last()), TEXT("Start enters A without a rule")));

			// AI is excused from the input, so A's end takes rule 1 through H
			Executor.Finish(false);
			const FVA_ComboStep& StepC = Executor.ExecutedSteps.Last();
			ASSERT_THAT(IsTrue(StepC.Data.CurrentNodeIndex == C && StepC.Data.PreviousNodeIndex == H, TEXT("A goes through H to C")));
			ASSERT_THAT(IsTrue(Combo->GetStepEntryRule(StepC) == &InfoA->Transitions[0], TEXT("A's rule entered C")));
		}

		// An interrupt for a rule blends the node's montage out over the rule's blend-in time. A stop uses the montage's own time.
		TEST_METHOD(InterruptBlendsOverEntryRule)
		{
			UVA_GraphAsset* EventInterrupt = CopyGraph(TEXT("CG_VA_EventInterrupt"));
			ASSERT_THAT(IsNotNull(EventInterrupt));
			UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(EventInterrupt->GetNodeInfo(FindNode(*EventInterrupt, TEXT("A"))));
			ASSERT_THAT(IsTrue(InfoA && InfoA->Transitions.Num() > 0));
			InfoA->Transitions[0].bOverrideBlendIn = true;
			InfoA->Transitions[0].BlendInTime = 0.05f;
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(EventInterrupt)));
			Combo->SendComboEvent(VA_ComboSequencerTestTags::Event_Hit);
			Combo->AddLooseTag(VA_ComboSequencerTags::State_TransitionWindow);
			ASSERT_THAT(AreEqual(1, Executor.NumInterrupts));
			ASSERT_THAT(IsNear(0.05f, Executor.LastInterruptBlendOutTime, 1e-6f, TEXT("the rule's blend-in time")));

			Executor.Finish(true);
			ASSERT_THAT(IsTrue(Combo->GetStepEntryRule(Executor.ExecutedSteps.Last()) == &InfoA->Transitions[0], TEXT("the rule entered B")));
			Combo->StopGraph();
			ASSERT_THAT(AreEqual(2, Executor.NumInterrupts));
			ASSERT_THAT(IsTrue(Executor.LastInterruptBlendOutTime < 0.f, TEXT("a stop keeps the montage's own blend-out")));
			Combo->RemoveLooseTag(VA_ComboSequencerTags::State_TransitionWindow);
		}

		TEST_METHOD(ExternalInterruptStops)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Basic)));
			Executor.Finish(true);
			ASSERT_THAT(IsFalse(Combo->IsGraphRunning()));
			ASSERT_THAT(AreEqual(1, Listener->NumFinished));
		}

		TEST_METHOD(DepthGuard)
		{
			UVA_GraphAsset* Loop = Graph(TEXT("CG_VA_Loop"));
			ASSERT_THAT(IsNotNull(Loop));
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);
			Executor.NextResult = EVA_NodeExecuteResult::CompletedImmediately;

			TestRunner->AddExpectedMessagePlain(
				TEXT("chained nodes, the graph loops without waiting on a node"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			Combo->TryStartGraph(Loop);
			ASSERT_THAT(AreEqual(32, Executor.ExecutedSteps.Num()));
			ASSERT_THAT(IsFalse(Combo->IsGraphRunning()));
			ASSERT_THAT(AreEqual(1, Listener->NumFinished));
		}

		TEST_METHOD(MovementFilterFallback)
		{
			UVA_GraphAsset* Air = Graph(TEXT("CG_VA_Air"));
			UVA_GraphAsset* Ground = Graph(TEXT("CG_VA_Ground"));
			ASSERT_THAT(IsTrue(Air && Ground));
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);
			Owner->GetCharacterMovement()->SetMovementMode(MOVE_Walking);

			ASSERT_THAT(IsTrue(Combo->TryStartComboByTag(VA_ComboSequencerTestTags::Combo_Move)));
			ASSERT_THAT(AreEqual(1, Executor.ExecutedSteps.Num()));
			ASSERT_THAT(IsTrue(Executor.ExecutedSteps[0].GraphAsset == Ground, TEXT("the ground asset runs")));
			ASSERT_THAT(AreEqual(FindNode(*Ground, TEXT("A")), static_cast<int32>(Executor.ExecutedSteps[0].Data.CurrentNodeIndex)));
			ASSERT_THAT(AreEqual(0, Listener->NumFinished, TEXT("the air attempt does not broadcast finished")));
		}

		TEST_METHOD(RemoveComboAsset)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			UVA_GraphAsset* Event = LoadGraph(TEXT("CG_VA_Event"));
			UVA_GraphAsset* Hop = LoadGraph(TEXT("CG_VA_Hop"));
			ASSERT_THAT(IsTrue(Basic && Event && Hop));
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);
			ASSERT_THAT(IsTrue(Combo->GetComboAssets().Contains(Basic) && Combo->GetComboAssets().Contains(Event)));

			const int32 NumEvents = Executor.AssetEvents.Num();
			Combo->RemoveComboAsset(Hop);
			ASSERT_THAT(AreEqual(2, Combo->GetComboAssets().Num(), TEXT("an unknown asset is a no-op")));
			ASSERT_THAT(AreEqual(NumEvents, Executor.AssetEvents.Num()));

			Combo->RemoveComboAsset(Event);
			ASSERT_THAT(AreEqual(1, Combo->GetComboAssets().Num()));
			ASSERT_THAT(IsTrue(Combo->GetComboAssets()[0] == Basic, TEXT("only the other asset is left")));

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Basic)));
			Combo->RemoveComboAsset(Basic);
			ASSERT_THAT(IsFalse(Combo->IsGraphRunning(), TEXT("removing the running asset stops it")));
			ASSERT_THAT(AreEqual(0, Combo->GetComboAssets().Num()));
		}

		// A link runs the linked graph. Its steps come from CG_VA_LinkTarget and name CG_VA_Link, the asset they left. The run stays CG_VA_Link's,
		// and both combo tags are active while it is in CG_VA_LinkTarget.
		TEST_METHOD(LinkRunsTheLinkedGraph)
		{
			UVA_GraphAsset* Link = Graph(TEXT("CG_VA_Link"));
			UVA_GraphAsset* LinkTarget = LoadGraph(TEXT("CG_VA_LinkTarget"));
			ASSERT_THAT(IsTrue(Link && LinkTarget));
			const int32 A = FindNode(*Link, TEXT("A"));
			const int32 F1 = FindNode(*LinkTarget, TEXT("F1"));
			const UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(Link->GetNodeInfo(A));
			ASSERT_THAT(IsTrue(InfoA && InfoA->Transitions.Num() == 2));
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Link)));
			ASSERT_THAT(IsNull(Executor.ExecutedSteps.Last().OriginGraphAsset.Get(), TEXT("A's step has no origin")));

			// AI is excused from the input, so A's end takes rule 1 through the link L1 to the first node of CG_VA_LinkTarget
			Executor.Finish(false);
			ASSERT_THAT(AreEqual(2, Executor.ExecutedSteps.Num()));
			const FVA_ComboStep& StepF1 = Executor.ExecutedSteps.Last();
			ASSERT_THAT(IsTrue(StepF1.GraphAsset == LinkTarget && StepF1.OriginGraphAsset == Link, TEXT("the step names both assets")));
			ASSERT_THAT(IsTrue(
				StepF1.Data.CurrentNodeIndex == F1 && StepF1.Data.PreviousNodeIndex == A && StepF1.Data.TransitionIndex == 0, TEXT("A's rule 1 enters F1")));
			ASSERT_THAT(IsTrue(Combo->GetStepEntryRule(StepF1) == &InfoA->Transitions[0], TEXT("the driver knows A's rule 1 entered F1")));

			const FVA_GraphRuntimeState State = Combo->GetGraphState();
			ASSERT_THAT(
				IsTrue(State.GraphAsset == LinkTarget && State.RunGraphAsset == Link && State.CurrentNodeIndex == F1, TEXT("the run is in CG_VA_LinkTarget")));
			ASSERT_THAT(IsTrue(Combo->GetActiveNodeGuid() == LinkTarget->GetNodeGuid(F1)));
			ASSERT_THAT(IsTrue(Combo->IsComboActive(VA_ComboSequencerTestTags::Combo_Link), TEXT("the run is still CG_VA_Link's")));
			ASSERT_THAT(IsTrue(Combo->IsComboActive(VA_ComboSequencerTestTags::Combo_LinkTarget), TEXT("the graph the run is in is active too")));
			ASSERT_THAT(IsTrue(Executor.LinkedAssets.Num() == 1 && Executor.LinkedAssets[0].Get() == LinkTarget, TEXT("the executor heard of the link")));

			// F1's end takes its rule to End in CG_VA_LinkTarget
			Executor.Finish(false);
			ASSERT_THAT(AreEqual(2, Executor.ExecutedSteps.Num()));
			ASSERT_THAT(IsFalse(Combo->IsGraphRunning()));
			ASSERT_THAT(AreEqual(1, Listener->NumFinished));
			ASSERT_THAT(
				IsFalse(Combo->IsComboActive(VA_ComboSequencerTestTags::Combo_Link) || Combo->IsComboActive(VA_ComboSequencerTestTags::Combo_LinkTarget)));
		}

		// A player's A that ends without a press takes rule 2, whose link names F2 of CG_VA_LinkTarget
		TEST_METHOD(LinkToNamedNode)
		{
			UVA_GraphAsset* Link = Graph(TEXT("CG_VA_Link"));
			UVA_GraphAsset* LinkTarget = LoadGraph(TEXT("CG_VA_LinkTarget"));
			ASSERT_THAT(IsTrue(Link && LinkTarget));
			PossessAsPlayer(*Owner);
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Link)));
			Executor.Finish(false);
			ASSERT_THAT(AreEqual(2, Executor.ExecutedSteps.Num()));
			const FVA_ComboStep& StepF2 = Executor.ExecutedSteps.Last();
			ASSERT_THAT(IsTrue(StepF2.GraphAsset == LinkTarget && StepF2.OriginGraphAsset == Link));
			ASSERT_THAT(
				IsTrue(StepF2.Data.CurrentNodeIndex == FindNode(*LinkTarget, TEXT("F2")) && StepF2.Data.TransitionIndex == 1, TEXT("rule 2 enters F2")));
		}

		// Registering an asset registers the assets it links to. Such an asset stays while a registered asset links to it, and a direct registration
		// keeps it.
		TEST_METHOD(LinkRegistration)
		{
			UVA_GraphAsset* Link = LoadGraph(TEXT("CG_VA_Link"));
			UVA_GraphAsset* LinkTarget = LoadGraph(TEXT("CG_VA_LinkTarget"));
			ASSERT_THAT(IsTrue(Link && LinkTarget));
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);
			const TArray<TObjectPtr<UVA_GraphAsset>>& Assets = Combo->GetComboAssets();
			const int32 NumDefault = Assets.Num();

			Combo->AddComboAsset(Link);
			ASSERT_THAT(IsTrue(Assets.Contains(Link) && Assets.Contains(LinkTarget), TEXT("the linked asset comes with it")));
			ASSERT_THAT(IsTrue(
				Executor.AssetEvents.Last().Asset.Get() == LinkTarget && Executor.AssetEvents.Last().bAdded, TEXT("the executor gets the linked asset")));

			Combo->RemoveComboAsset(LinkTarget);
			ASSERT_THAT(IsTrue(Assets.Contains(LinkTarget), TEXT("CG_VA_Link still links to it")));

			Combo->RemoveComboAsset(Link);
			ASSERT_THAT(IsFalse(Assets.Contains(Link) || Assets.Contains(LinkTarget), TEXT("the linked asset goes with the asset that linked to it")));
			ASSERT_THAT(AreEqual(NumDefault, Assets.Num()));

			// A direct registration before or after the link's
			for (const bool bDirectFirst : {true, false})
			{
				Combo->AddComboAsset(bDirectFirst ? LinkTarget : Link);
				Combo->AddComboAsset(bDirectFirst ? Link : LinkTarget);
				Combo->RemoveComboAsset(Link);
				ASSERT_THAT(IsTrue(Assets.Contains(LinkTarget) && !Assets.Contains(Link),
					bDirectFirst ? TEXT("registered before CG_VA_Link") : TEXT("registered after CG_VA_Link")));
				Combo->RemoveComboAsset(LinkTarget);
				ASSERT_THAT(AreEqual(NumDefault, Assets.Num()));
			}
		}

		// The server accepts steps of registered assets only, so a run stops at a link to an asset that is not registered
		TEST_METHOD(LinkToUnregisteredAssetStops)
		{
			UVA_GraphAsset* Link = LoadGraph(TEXT("CG_VA_Link"));
			ASSERT_THAT(IsNotNull(Link));
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Link)));
			TestRunner->AddExpectedMessagePlain(TEXT("which is not registered on"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			Executor.Finish(false);
			ASSERT_THAT(AreEqual(1, Executor.ExecutedSteps.Num(), TEXT("only A ran")));
			ASSERT_THAT(IsFalse(Combo->IsGraphRunning()));
			ASSERT_THAT(AreEqual(1, Listener->NumFinished));
		}

		TEST_METHOD(StopGraphInterrupts)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Basic)));
			Combo->StopGraph();
			ASSERT_THAT(AreEqual(1, Executor.NumInterrupts));
			ASSERT_THAT(AreEqual(1, Listener->NumFinished));

			Executor.Finish(false);
			ASSERT_THAT(AreEqual(1, Executor.ExecutedSteps.Num(), TEXT("a later finish is ignored")));
			ASSERT_THAT(AreEqual(1, Listener->NumFinished));
			ASSERT_THAT(IsFalse(Combo->IsGraphRunning()));
		}

		TEST_METHOD(StaleFinishIgnored)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Basic)));
			const uint8 StepId = Executor.ExecutedSteps[0].Data.StepId;
			Combo->HandleNodeFinished(static_cast<uint8>(StepId - 1), false);
			ASSERT_THAT(IsTrue(Combo->IsGraphRunning()));
			ASSERT_THAT(AreEqual(1, Executor.ExecutedSteps.Num()));
		}

		TEST_METHOD(LooseTagsCounted)
		{
			const FGameplayTag Tag = VA_ComboSequencerTestTags::State_Allowed;
			TArray<int32> Counts;
			const FDelegateHandle Handle = Combo->OnLooseTagChanged.AddLambda(
				[&Counts, Tag](FGameplayTag ChangedTag, int32 NewCount)
				{
					if (ChangedTag == Tag)
					{
						Counts.Add(NewCount);
					}
				});

			Combo->AddLooseTag(Tag);
			Combo->AddLooseTag(Tag);
			Combo->RemoveLooseTag(Tag);
			const bool bAfterOneRemove = Combo->HasOwnerTag(Tag);
			Combo->RemoveLooseTag(Tag);
			const bool bAfterTwoRemoves = Combo->HasOwnerTag(Tag);
			Combo->OnLooseTagChanged.Remove(Handle);

			ASSERT_THAT(IsTrue(bAfterOneRemove));
			ASSERT_THAT(IsFalse(bAfterTwoRemoves));
			ASSERT_THAT(IsTrue(Counts == TArray<int32>({1, 2, 1, 0}), FString::JoinBy(Counts, TEXT(","), [](int32 Count) { return FString::FromInt(Count); })));
		}

		TEST_METHOD(TagSourceUnion)
		{
			TStrongObjectPtr<UVA_ComboTestTagSource> Source(NewObject<UVA_ComboTestTagSource>());
			Source->Tags.AddTag(VA_ComboSequencerTestTags::State_Allowed);

			Combo->RegisterTagSource(Source.Get());
			ASSERT_THAT(IsTrue(Combo->HasOwnerTag(VA_ComboSequencerTestTags::State_Allowed)));
			Combo->UnregisterTagSource(Source.Get());
			ASSERT_THAT(IsFalse(Combo->HasOwnerTag(VA_ComboSequencerTestTags::State_Allowed)));
		}

		TEST_METHOD(TagsGateTransition)
		{
			UVA_GraphAsset* Tags = Graph(TEXT("CG_VA_Tags"));
			ASSERT_THAT(IsNotNull(Tags));
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);
			const int32 B = FindNode(*Tags, TEXT("B"));

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Tags)));
			Executor.Finish(false);
			ASSERT_THAT(IsFalse(Combo->IsGraphRunning(), TEXT("A.T1 ends the run")));
			ASSERT_THAT(AreEqual(1, Executor.ExecutedSteps.Num(), TEXT("B never runs without the tag")));

			Combo->AddLooseTag(VA_ComboSequencerTestTags::State_Allowed);
			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Tags)));
			Executor.Finish(false);
			ASSERT_THAT(AreEqual(3, Executor.ExecutedSteps.Num()));
			ASSERT_THAT(AreEqual(B, static_cast<int32>(Executor.ExecutedSteps[2].Data.CurrentNodeIndex), TEXT("B runs with the tag")));
		}

		TEST_METHOD(Validators)
		{
			UVA_TransitionValidator_TargetDist* TargetDist = NewObject<UVA_TransitionValidator_TargetDist>();
			TargetDist->MaxDistance = 300.f;
			ASSERT_THAT(IsTrue(TargetDist->ValidateTransition(Combo), TEXT("target at 200")));
			Target->SetActorLocation(FVector(500.0, 0.0, 0.0));
			ASSERT_THAT(IsFalse(TargetDist->ValidateTransition(Combo), TEXT("target at 500")));

			UVA_TransitionValidator* PlayerOnly = NewObject<UVA_TransitionValidator>();
			PlayerOnly->bAI = false;
			ASSERT_THAT(IsFalse(PlayerOnly->ValidateTransition(Combo), TEXT("bAI false on an unpossessed owner")));
		}
	};
} // namespace VA_ComboUnitComponentTests
