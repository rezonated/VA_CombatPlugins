// Copyright (c) 2026 Vanan Andreas.

#include "ActorComponents/VA_ComboComponent.h"
#include "CQTest.h"
#include "Engine/World.h"
#include "Execution/VA_ComboExecutor.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "InputAction.h"
#include "UObject/StrongObjectPtr.h"
#include "VA_ComboSequencerTags.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestExecutor.h"
#include "VA_ComboTestGameMode.h"
#include "VA_ComboTestListener.h"
#include "VA_ComboTestPIE.h"
#include "VA_ComboTestWorld.h"

namespace VA_ComboUnitChargeTests
{
	using namespace VA_ComboTests;

	constexpr EAutomationTestFlags ComboTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
	const TCHAR* Accepted = TEXT("accepted");
	const TCHAR* HoldReason = TEXT("held shorter than the timing budget allows");

	// CG_VA_Charge: A's rules are 0 tap to B, 1 hold 0.5 s to C and 2 hold 1.0 s to D, all on IA_VA_TestAttack
	struct FChargeGraph
	{
		FChargeGraph() = default;

		explicit FChargeGraph(UVA_GraphAsset* InGraph) : Graph(InGraph)
		{
			if (!Graph)
			{
				return;
			}

			Start = FindNodeOfType(*Graph, EVA_GraphNodeType::StartNode);
			A = FindNode(*Graph, TEXT("A"));
			B = FindNode(*Graph, TEXT("B"));
			C = FindNode(*Graph, TEXT("C"));
			D = FindNode(*Graph, TEXT("D"));
			const UVA_GraphNodeInfo* Info = InfoA();
			Attack = Info && Info->Transitions.Num() == 3 ? Info->Transitions[0].InputAction.Get() : nullptr;
		}

		bool IsValid() const { return Graph && Attack && Start != INDEX_NONE && A != INDEX_NONE && B != INDEX_NONE && C != INDEX_NONE && D != INDEX_NONE; }

		UVA_GraphNodeInfo* InfoA() const { return Graph ? Cast<UVA_GraphNodeInfo>(Graph->GetNodeInfo(A)) : nullptr; }

		// The step for A's rule Rule
		FVA_ComboStep FromA(int32 Rule, uint8 StepId) const
		{
			const int32 Targets[] = {B, C, D};
			return MakeStep(Graph, A, Targets[Rule], Rule, nullptr, StepId);
		}

		FVA_ComboStep StartA(uint8 StepId) const { return MakeStep(Graph, Start, A, 0, nullptr, StepId); }

		UVA_GraphAsset* Graph = nullptr;
		const UInputAction* Attack = nullptr;
		int32 Start = INDEX_NONE;
		int32 A = INDEX_NONE;
		int32 B = INDEX_NONE;
		int32 C = INDEX_NONE;
		int32 D = INDEX_NONE;
	};

	// The server copy of a remote driver's pawn: charge input from Server_ChargeInput and the steps it checks against it
	TEST_CLASS_WITH_FLAGS(ChargeServer, "VA.ComboSequencer.Unit", ComboTestFlags)
	{
		FTestWorld World;
		AVA_ComboTestCharacter* Owner = nullptr;
		UVA_ComboComponent* Combo = nullptr;
		TStrongObjectPtr<UVA_ComboTestListener> Listener;
		FChargeGraph Charge;

		BEFORE_EACH()
		{
			Owner = &World.SpawnCharacter(FVector::ZeroVector);
			Combo = Owner->GetComboComponent();
			PossessAsRemotePlayer(*Owner);
			Charge = FChargeGraph(LoadGraph(TEXT("CG_VA_Charge")));
			if (Charge.Graph)
			{
				Combo->AddComboAsset(Charge.Graph);
			}
			Listener.Reset(NewObject<UVA_ComboTestListener>());
			Listener->Listen(*Combo);
		}

		FString Rejection(const FVA_ComboStep& Step) const
		{
			const TCHAR* Reason = nullptr;
			return Combo->ValidateStep(Step, &Reason) ? FString(Accepted) : FString(Reason ? Reason : TEXT("rejected without a reason"));
		}

		FString Accept(const FVA_ComboStep& Step)
		{
			const FString Result = Rejection(Step);
			if (Result == Accepted)
			{
				Combo->AcceptStep(Step);
			}
			return Result;
		}

		void Press()
		{
			Combo->Server_ChargeInput(Charge.Attack, true);
		}
		void Release()
		{
			Combo->Server_ChargeInput(Charge.Attack, false);
		}

		TEST_METHOD(HoldAtLevelPasses)
		{
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.StartA(0))));
			Press();
			World.Tick(0.55f);
			ASSERT_THAT(AreEqual(FString(Accepted), Rejection(Charge.FromA(1, 1)), TEXT("a 0.55 s hold for the 0.5 s level")));
			World.Tick(0.5f);
			ASSERT_THAT(AreEqual(FString(Accepted), Rejection(Charge.FromA(2, 1)), TEXT("a 1.05 s hold for the 1.0 s level")));

			// The measured hold ends at the release
			Release();
			World.Tick(0.5f);
			ASSERT_THAT(IsNear(0.0, Combo->GetStepChargeShortfall(Charge.FromA(2, 1)), 1e-6, TEXT("no shortfall after the release")));
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.FromA(2, 1))));
		}

		TEST_METHOD(ShortfallWithinCreditPasses)
		{
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.StartA(0))));
			Press();
			World.Tick(0.3f);
			Release();

			const FVA_ComboStep Step = Charge.FromA(1, 1);
			ASSERT_THAT(IsNear(0.2, Combo->GetStepChargeShortfall(Step), 1e-3, TEXT("a 0.3 s hold for the 0.5 s level")));
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Step), TEXT("the credit pays one shortfall")));
		}

		TEST_METHOD(RepeatedLongClaimsRejected)
		{
			// Each run claims the 0.5 s level after a 0.1 s hold, which costs 0.4 s of credit
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.StartA(0))));
			Press();
			World.Tick(0.1f);
			Release();
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.FromA(1, 1)), TEXT("the first claim")));

			// The new combo pays C's blend-out start, so the wait refills nothing
			const UVA_GraphNodeInfo* InfoC = Cast<UVA_GraphNodeInfo>(Charge.Graph->GetNodeInfo(Charge.C));
			World.Tick(UVA_GraphAsset::GetBlendOutStartTime(InfoC->Montage, UVA_GraphAsset::GetNodePlayRate(*InfoC)));
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.StartA(2)), TEXT("run 2 starts")));
			Press();
			World.Tick(0.1f);
			Release();
			ASSERT_THAT(AreEqual(FString(HoldReason), Rejection(Charge.FromA(1, 3)), TEXT("the second claim")));
		}

		// A new combo after D pays D's blend-out start
		double GetBlendOutD() const
		{
			const UVA_GraphNodeInfo* InfoD = Cast<UVA_GraphNodeInfo>(Charge.Graph->GetNodeInfo(Charge.D));
			return UVA_GraphAsset::GetBlendOutStartTime(InfoD->Montage, UVA_GraphAsset::GetNodePlayRate(*InfoD));
		}

		// Run 1: a real 0.6 s hold claims the 1.0 s level. The hold earns no credit, so the banked 0.5 s pays the 0.4 s shortfall once.
		void ClaimLongerThanHeld()
		{
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.StartA(0))));
			Press();
			World.Tick(0.6f);
			Release();
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.FromA(2, 1)), TEXT("the first claim")));
			World.Tick(GetBlendOutD());
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.StartA(2)), TEXT("run 2 starts")));
		}

		// Run 2 makes the same claim with no slack banked since run 1
		TEST_METHOD(RealHoldClaimingHigherLevelPassesOnce)
		{
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			ClaimLongerThanHeld();
			Press();
			World.Tick(0.6f);
			Release();
			ASSERT_THAT(AreEqual(FString(HoldReason), Rejection(Charge.FromA(2, 3)), TEXT("the second claim")));
		}

		// Run 2's step comes 0.3 s after the release, and that time refills the credit
		TEST_METHOD(SlackAfterReleaseRefills)
		{
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			ClaimLongerThanHeld();
			Press();
			World.Tick(0.6f);
			Release();
			World.Tick(0.3f);
			ASSERT_THAT(AreEqual(FString(Accepted), Rejection(Charge.FromA(2, 3)), TEXT("the second claim after 0.3 s of slack")));
		}

		TEST_METHOD(HonestLevelMeasuredShortPasses)
		{
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.StartA(0))));
			Press();
			World.Tick(0.97f);
			Release();
			ASSERT_THAT(IsNear(0.03, Combo->GetStepChargeShortfall(Charge.FromA(2, 1)), 1e-3, TEXT("the server measured 0.97 s")));
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.FromA(2, 1))));
		}

		// The end message of a tap arrived at once, and the client claims the 1.0 s level when A ends
		TEST_METHOD(TapThenNodeEndClaimRejected)
		{
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.StartA(0))));
			Press();
			World.Tick(2.f * TickStep);
			Release();
			World.Tick(1.8f);
			ASSERT_THAT(AreEqual(FString(HoldReason), Rejection(Charge.FromA(2, 1))));
		}

		// Each run presses 0.15 s before A's step and holds exactly the 0.5 s level from the press, with no slack between runs. The press arrives at
		// its own time, so the measured hold has no shortfall.
		TEST_METHOD(EarlyPressFiveRuns)
		{
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			const UVA_GraphNodeInfo* InfoC = Cast<UVA_GraphNodeInfo>(Charge.Graph->GetNodeInfo(Charge.C));
			const float BlendOutC = UVA_GraphAsset::GetBlendOutStartTime(InfoC->Montage, UVA_GraphAsset::GetNodePlayRate(*InfoC));
			for (int32 Run = 0; Run < 5; ++Run)
			{
				const uint8 StepId = static_cast<uint8>(2 * Run);
				if (Run > 0)
				{
					World.Tick(BlendOutC - 0.15f);
				}
				Press();
				World.Tick(0.15f);
				ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.StartA(StepId)), FString::Printf(TEXT("run %d starts"), Run + 1)));
				World.Tick(0.35f);
				Release();
				const FVA_ComboStep Step = Charge.FromA(1, StepId + 1);
				ASSERT_THAT(IsNear(0.0, Combo->GetStepChargeShortfall(Step), 1e-3, FString::Printf(TEXT("run %d's shortfall"), Run + 1)));
				ASSERT_THAT(AreEqual(FString(Accepted), Accept(Step), FString::Printf(TEXT("run %d's 0.5 s level"), Run + 1)));
			}
		}

		TEST_METHOD(NoChargeStartRejected)
		{
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.StartA(0))));
			World.Tick(0.6f);
			ASSERT_THAT(AreEqual(FString(TEXT("no charge start")), Rejection(Charge.FromA(1, 1))));
		}

		// The press that starts a node arrives with or just before the node's step
		TEST_METHOD(PressWithinLeadCounts)
		{
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			Press();
			World.Tick(0.1f);
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.StartA(0))));
			ASSERT_THAT(IsTrue(Combo->GetChargeState().IsCharging(), TEXT("the press counts for A at its step")));
			World.Tick(0.5f);
			ASSERT_THAT(IsNear(0.0, Combo->GetStepChargeShortfall(Charge.FromA(1, 1)), 1e-6, TEXT("the hold counts from the press")));
			ASSERT_THAT(AreEqual(FString(Accepted), Rejection(Charge.FromA(1, 1))));
		}

		TEST_METHOD(PressBeforeLeadRejected)
		{
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			Press();
			World.Tick(0.3f);
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.StartA(0))));
			ASSERT_THAT(IsFalse(Combo->GetChargeState().IsCharging(), TEXT("a press 0.3 s before A does not count")));
			World.Tick(0.6f);
			ASSERT_THAT(AreEqual(FString(TEXT("charge start outside the press window")), Rejection(Charge.FromA(1, 1))));
		}

		// The 0.5 s rule needs State.Allowed. The client chose it with the tag, which the server removed 0.1 s before the step.
		TEST_METHOD(GraceWindowCoversConditions)
		{
			FChargeGraph Guarded(CopyGraph(TEXT("CG_VA_Charge")));
			ASSERT_THAT(IsTrue(Guarded.IsValid()));
			Guarded.InfoA()->Transitions[1].OwnerMustHaveTags.AddTag(VA_ComboSequencerTestTags::State_Allowed);
			Combo->AddComboAsset(Guarded.Graph);
			Owner->SetNetUpdateFrequency(4.f);
			Combo->AddLooseTag(VA_ComboSequencerTestTags::State_Allowed);
			World.Tick(0.3f);

			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Guarded.StartA(0))));
			Press();
			World.Tick(0.5f);
			Combo->RemoveLooseTag(VA_ComboSequencerTestTags::State_Allowed);
			World.Tick(0.1f);
			ASSERT_THAT(AreEqual(FString(Accepted), Rejection(Guarded.FromA(1, 1)), TEXT("within the window")));
			World.Tick(0.3f);
			ASSERT_THAT(AreEqual(FString(TEXT("transition rule failed")), Rejection(Guarded.FromA(1, 1)), TEXT("after the window")));
		}

		// The server's charge: tags, levels and OnChargeChanged, cleared by the release, a step leaving the node and a cancel
		TEST_METHOD(ServerChargingState)
		{
			using namespace VA_ComboSequencerTestTags;
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.StartA(0))));

			Press();
			ASSERT_THAT(IsTrue(Combo->GetChargeState().IsCharging() && Combo->GetChargeState().Level == 0, TEXT("level 0 at the press")));
			ASSERT_THAT(IsTrue(Combo->HasOwnerTag(VA_ComboSequencerTags::State_Charging), TEXT("State.Charging at the press")));
			World.Tick(0.55f);
			ASSERT_THAT(AreEqual(1, static_cast<int32>(Combo->GetChargeState().Level)));
			ASSERT_THAT(IsTrue(Combo->HasOwnerTag(State_ChargeHalf) && !Combo->HasOwnerTag(State_ChargeFull), TEXT("the 0.5 s level tag")));
			World.Tick(0.5f);
			ASSERT_THAT(AreEqual(2, static_cast<int32>(Combo->GetChargeState().Level)));
			ASSERT_THAT(IsTrue(Combo->HasOwnerTag(State_ChargeFull) && !Combo->HasOwnerTag(State_ChargeHalf), TEXT("the 1.0 s level tag")));

			Release();
			ASSERT_THAT(IsFalse(Combo->GetChargeState().IsCharging(), TEXT("the release ends the charge")));
			ASSERT_THAT(IsFalse(Combo->HasOwnerTag(VA_ComboSequencerTags::State_Charging) || Combo->HasOwnerTag(State_ChargeFull)));

			TArray<int32> Levels;
			for (const UVA_ComboTestListener::FChargeChange& Change : Listener->ChargeChanges)
			{
				Levels.Add(Change.bCharging ? Change.Level : -1);
			}
			ASSERT_THAT(IsTrue(Levels == TArray<int32>({0, 1, 2, -1}), TEXT("OnChargeChanged at the press, each level and the release")));

			// A step that leaves the node ends a held charge
			Press();
			World.Tick(0.55f);
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.FromA(1, 1))));
			ASSERT_THAT(IsFalse(Combo->GetChargeState().IsCharging(), TEXT("the step to C ends the charge")));

			// A cancel ends it too
			Combo->CancelCombo();
			ASSERT_THAT(AreEqual(FString(Accepted), Accept(Charge.StartA(2))));
			Press();
			ASSERT_THAT(IsTrue(Combo->GetChargeState().IsCharging()));
			Combo->CancelCombo();
			ASSERT_THAT(IsFalse(Combo->GetChargeState().IsCharging() || Combo->HasOwnerTag(VA_ComboSequencerTags::State_Charging), TEXT("the cancel ends it")));
		}

		// AI takes A's rules in order as before, so its node end takes the tap rule
		TEST_METHOD(AIIgnoresHoldTimes)
		{
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			AVA_ComboTestCharacter& AI = World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			UVA_ComboComponent* AICombo = AI.GetComboComponent();
			ASSERT_THAT(IsFalse(AI.IsPlayerControlled()));
			AICombo->AddComboAsset(Charge.Graph);
			AICombo->SetCurrentTarget(Owner);
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*AICombo);

			ASSERT_THAT(IsTrue(AICombo->TryStartGraph(Charge.Graph)));
			World.Tick(1.5f);
			Executor.Finish(false);
			ASSERT_THAT(AreEqual(Charge.B, static_cast<int32>(Executor.ExecutedSteps.Last().Data.CurrentNodeIndex)));
			ASSERT_THAT(IsFalse(AICombo->GetChargeState().IsCharging()));
		}
	};

	// An AI owner with SetAIChargeHold resolves A's levels as a release after the hold, and takes the rules in order without one
	TEST_CLASS_WITH_FLAGS(ChargeAI, "VA.ComboSequencer.Unit", ComboTestFlags)
	{
		FTestWorld World;
		AVA_ComboTestCharacter* Owner = nullptr;
		UVA_ComboComponent* Combo = nullptr;
		UVA_ComboTestExecutor* Executor = nullptr;
		FChargeGraph Charge;

		BEFORE_EACH()
		{
			Owner = &World.SpawnCharacter(FVector::ZeroVector);
			AVA_ComboTestCharacter& Target = World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			Combo = Owner->GetComboComponent();
			Combo->SetCurrentTarget(&Target);
			Executor = &UseTestExecutor(*Combo);
		}

		// Registers Graph, runs it and ends A, and returns the node A leaves for
		int32 RunToSecondNode(UVA_GraphAsset * Graph)
		{
			Combo->AddComboAsset(Graph);
			if (!Combo->TryStartGraph(Graph))
			{
				return INDEX_NONE;
			}
			Executor->Finish(false);
			const int32 Node = Executor->ExecutedSteps.Last().Data.CurrentNodeIndex;
			Combo->StopGraph();
			return Node;
		}

		TEST_METHOD(HoldTakesLevel)
		{
			Charge = FChargeGraph(LoadGraph(TEXT("CG_VA_Charge")));
			ASSERT_THAT(IsTrue(Charge.IsValid() && !Owner->IsPlayerControlled()));
			Combo->SetAIChargeHold(Charge.Attack, 0.6f);
			ASSERT_THAT(AreEqual(Charge.C, RunToSecondNode(Charge.Graph), TEXT("a 0.6 s hold takes the 0.5 s level")));
		}

		TEST_METHOD(NoHoldTakesFirstRule)
		{
			Charge = FChargeGraph(LoadGraph(TEXT("CG_VA_Charge")));
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			ASSERT_THAT(AreEqual(Charge.B, RunToSecondNode(Charge.Graph), TEXT("rule order takes the tap")));
		}

		// The 1.0 s rule needs State.Allowed: a 1.2 s hold falls back to the 0.5 s level without the tag and takes the 1.0 s level with it
		TEST_METHOD(ConditionsFallBack)
		{
			Charge = FChargeGraph(CopyGraph(TEXT("CG_VA_Charge")));
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			Charge.InfoA()->Transitions[2].OwnerMustHaveTags.AddTag(VA_ComboSequencerTestTags::State_Allowed);
			Combo->SetAIChargeHold(Charge.Attack, 1.2f);
			ASSERT_THAT(AreEqual(Charge.C, RunToSecondNode(Charge.Graph), TEXT("without the tag")));
			Combo->AddLooseTag(VA_ComboSequencerTestTags::State_Allowed);
			ASSERT_THAT(AreEqual(Charge.D, RunToSecondNode(Charge.Graph), TEXT("with the tag")));
		}

		TEST_METHOD(ClearRestoresRuleOrder)
		{
			Charge = FChargeGraph(LoadGraph(TEXT("CG_VA_Charge")));
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			Combo->SetAIChargeHold(Charge.Attack, 0.6f);
			Combo->ClearAIChargeHold(Charge.Attack);
			ASSERT_THAT(AreEqual(Charge.B, RunToSecondNode(Charge.Graph)));
		}

		// CG_VA_Basic's A has one rule on the same input and no hold times
		TEST_METHOD(HoldWithoutLevelsChangesNothing)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			Charge = FChargeGraph(LoadGraph(TEXT("CG_VA_Charge")));
			ASSERT_THAT(IsTrue(Basic && Charge.IsValid()));
			Combo->SetAIChargeHold(Charge.Attack, 1.2f);
			ASSERT_THAT(AreEqual(FindNode(*Basic, TEXT("B")), RunToSecondNode(Basic)));
		}
	};

	// A standalone PIE session: the local player's presses and releases through Enhanced Input resolve A's charge levels
	TEST_CLASS_WITH_FLAGS(ChargeInput, "VA.ComboSequencer.Unit", ComboTestFlags)
	{
		TStrongObjectPtr<UVA_ComboTestListener> Listener;
		TUniquePtr<FComboInputActions> InputActions;
		TWeakObjectPtr<AVA_ComboTestCharacter> Pawn;
		FChargeGraph Charge;
		double PressTime = 0.0;

		BEFORE_EACH()
		{
			Listener.Reset(NewObject<UVA_ComboTestListener>());
			Charge = FChargeGraph(LoadGraph(TEXT("CG_VA_Charge")));
			StartStandalonePIE(TestCommandBuilder, AVA_ComboTestGameMode::StaticClass());
		}

		UVA_ComboComponent* Combo() const
		{
			return Pawn.IsValid() ? Pawn->GetComboComponent() : nullptr;
		}

		static double Now()
		{
			return GetPIEWorld()->GetTimeSeconds();
		}

		// Listens to the local character and registers Graph on it
		void Use(UVA_GraphAsset * Graph)
		{
			Pawn = GetLocalCharacter(GetPIEWorld());
			Listener->Listen(*Pawn->GetComboComponent());
			InputActions = MakeUnique<FComboInputActions>(Pawn.Get());
			Pawn->GetComboComponent()->AddComboAsset(Graph);
		}

		int32 StepNode(int32 Index) const
		{
			return Listener->StartedSteps[Index].Data.CurrentNodeIndex;
		}

		double StepGap(int32 Index) const
		{
			return Listener->StartedSteps[Index].WorldTime - Listener->StartedSteps[Index - 1].WorldTime;
		}

		// Queues a press of the attack held for Seconds, or a press of one frame for 0
		void Hold(float Seconds)
		{
			TestCommandBuilder.Do(
				[this, Seconds]()
				{
					PressTime = Now();
					if (Seconds > 0.f)
					{
						ASSERT_THAT(IsTrue(HoldAttack(Pawn.Get(), true)));
					}
					else
					{
						InputActions->PressAttack();
					}
				});
			if (Seconds > 0.f)
			{
				TestCommandBuilder.Until(TEXT("the hold time passes"), [this, Seconds]() { return Now() >= PressTime + Seconds; })
					.Then([this]() { HoldAttack(Pawn.Get(), false); });
			}
		}

		// Queues a wait for the run's second step, checks it took Node, and waits for the run to end
		void ExpectSecondStep(int32 NumSteps, int32 Node, const FString& What)
		{
			TestCommandBuilder
				.Until(
					TEXT("the run's second step"), [this, NumSteps]() { return Listener->StartedSteps.Num() >= NumSteps; }, FTimespan::FromSeconds(5.0))
				.Then(
					[this, NumSteps, Node, What]()
					{
						ASSERT_THAT(AreEqual(Charge.A, StepNode(NumSteps - 2), What));
						ASSERT_THAT(AreEqual(Node, StepNode(NumSteps - 1), What));
					})
				.Until(TEXT("the run ends"), [this]() { return !Combo()->IsGraphRunning(); }, FTimespan::FromSeconds(5.0));
		}

		// A tap waits for A's end and takes B. Holds of 0.7 s, 1.1 s and 1.5 s release for C, D and D, and the release interrupts A.
		TEST_METHOD(TapAndLevels)
		{
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			TestCommandBuilder.Do([this]() { Use(Charge.Graph); });

			const float Holds[] = {0.f, 0.7f, 1.1f, 1.5f};
			const int32 Nodes[] = {Charge.B, Charge.C, Charge.D, Charge.D};
			for (int32 Run = 0; Run < 4; ++Run)
			{
				const float Seconds = Holds[Run];
				const int32 NumSteps = 2 * (Run + 1);
				Hold(Seconds);
				ExpectSecondStep(NumSteps, Nodes[Run], FString::Printf(TEXT("a hold of %.1f s"), Seconds));
				TestCommandBuilder.Then(
					[this, Seconds, NumSteps]()
					{
						const double Gap = StepGap(NumSteps - 1);
						if (Seconds > 0.f)
						{
							ASSERT_THAT(IsTrue(Gap < Seconds + 0.25, FString::Printf(TEXT("the release interrupts A, %.3f s after it started"), Gap)));
						}
						else
						{
							ASSERT_THAT(IsTrue(Gap > 1.8, FString::Printf(TEXT("the tap waits for A's end, %.3f s after it started"), Gap)));
						}
					});
			}
		}

		// The 1.0 s rule needs State.Allowed: without it a 1.2 s hold falls back to the 0.5 s level, with it the hold takes the 1.0 s level
		TEST_METHOD(ConditionsFallBack)
		{
			FChargeGraph Guarded(CopyGraph(TEXT("CG_VA_Charge")));
			ASSERT_THAT(IsTrue(Guarded.IsValid()));
			Guarded.InfoA()->Transitions[2].OwnerMustHaveTags.AddTag(VA_ComboSequencerTestTags::State_Allowed);
			Charge = Guarded;

			TestCommandBuilder.Do([this]() { Use(Charge.Graph); });
			Hold(1.2f);
			ExpectSecondStep(2, Charge.C, TEXT("without the tag"));
			TestCommandBuilder.Do([this]() { Combo()->AddLooseTag(VA_ComboSequencerTestTags::State_Allowed); });
			Hold(1.2f);
			ExpectSecondStep(4, Charge.D, TEXT("with the tag"));
		}

		// Held past A's end, the charge resolves at the node end with the hold so far
		TEST_METHOD(ReleaseAtNodeEnd)
		{
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			TestCommandBuilder.Do(
				[this]()
				{
					Use(Charge.Graph);
					ASSERT_THAT(IsTrue(HoldAttack(Pawn.Get(), true)));
				});
			TestCommandBuilder.Until(
								  TEXT("A ends"), [this]() { return Listener->StartedSteps.Num() >= 2; }, FTimespan::FromSeconds(5.0))
				.Then(
					[this]()
					{
						HoldAttack(Pawn.Get(), false);
						ASSERT_THAT(AreEqual(Charge.D, StepNode(1), TEXT("the hold at A's end reached 1.0 s")));
						ASSERT_THAT(IsTrue(StepGap(1) > 1.8, FString::Printf(TEXT("D starts at A's end, %.3f s after A"), StepGap(1))));
					});
		}

		// A node interrupted from outside the combo stops the graph, which cancels the charge without a transition
		TEST_METHOD(InterruptCancelsCharge)
		{
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			TestCommandBuilder.Do(
				[this]()
				{
					Use(Charge.Graph);
					PressTime = Now();
					ASSERT_THAT(IsTrue(HoldAttack(Pawn.Get(), true)));
				});
			TestCommandBuilder.Until(TEXT("the charge starts"), [this]() { return Combo()->GetChargeState().IsCharging(); })
				.Until(TEXT("0.6 s pass"), [this]() { return Now() >= PressTime + 0.6; })
				.Then(
					[this]()
					{
						// The montage executor reports the interrupt at once
						Combo()->GetExecutor()->InterruptNode(-1.f);
						HoldAttack(Pawn.Get(), false);
						ASSERT_THAT(IsFalse(Combo()->IsGraphRunning(), TEXT("the interrupt stops the graph")));
						ASSERT_THAT(IsFalse(Combo()->GetChargeState().IsCharging(), TEXT("the stop cancels the charge")));
						ASSERT_THAT(IsFalse(Combo()->HasOwnerTag(VA_ComboSequencerTags::State_Charging)));
						PressTime = Now();
					})
				.Until(TEXT("0.5 s pass"), [this]() { return Now() >= PressTime + 0.5; })
				.Then(
					[this]()
					{
						// An injected frame already queued can start A again, which is the held activation input, not a transition
						for (const UVA_ComboTestListener::FStartedStep& Step : Listener->StartedSteps)
						{
							ASSERT_THAT(AreEqual(Charge.A, static_cast<int32>(Step.Data.CurrentNodeIndex), TEXT("the release takes no rule")));
						}
					});
		}

		// With IA_VA_TestAttack charged on CG_VA_Charge, CG_VA_Basic, which has no hold times, still takes B on a press in A's window
		TEST_METHOD(ActionWithoutLevelsUnchanged)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsTrue(Charge.IsValid() && Basic));
			const int32 BasicB = FindNode(*Basic, TEXT("B"));
			TestCommandBuilder
				.Do(
					[this, Basic]()
					{
						Use(Charge.Graph);
						ASSERT_THAT(IsTrue(Combo()->TryStartGraph(Basic)));
						InputActions->PressAttack();
					})
				.Until(
					TEXT("the press leaves A"), [this]() { return Listener->StartedSteps.Num() >= 2; }, FTimespan::FromSeconds(5.0))
				.Then(
					[this, BasicB]()
					{
						ASSERT_THAT(AreEqual(BasicB, StepNode(1)));
						ASSERT_THAT(IsTrue(Listener->ChargeChanges.IsEmpty(), TEXT("no charge on a node without hold times")));
					});
		}

		// A press counts for a node only within ChargePressLead before its start. The copy has no activation input and is the only registered
		// graph, so holding the attack starts nothing.
		TEST_METHOD(EarlyPressDoesNotCount)
		{
			FChargeGraph Copy(CopyGraph(TEXT("CG_VA_Charge")));
			ASSERT_THAT(IsTrue(Copy.IsValid()));
			Copy.Graph->ActivationInput = nullptr;
			Charge = Copy;

			TestCommandBuilder.Do(
				[this]()
				{
					Use(Charge.Graph);
					for (UVA_GraphAsset* Asset : TArray<UVA_GraphAsset*>(Combo()->GetComboAssets()))
					{
						if (Asset != Charge.Graph)
						{
							Combo()->RemoveComboAsset(Asset);
						}
					}
				});

			// 0.3 s before A
			TestCommandBuilder
				.Do(
					[this]()
					{
						PressTime = Now();
						ASSERT_THAT(IsTrue(HoldAttack(Pawn.Get(), true)));
					})
				.Until(TEXT("0.3 s pass"), [this]() { return Now() >= PressTime + 0.3; })
				.Then(
					[this]()
					{
						ASSERT_THAT(IsTrue(Combo()->TryStartGraph(Charge.Graph)));
						ASSERT_THAT(IsFalse(Combo()->GetChargeState().IsCharging(), TEXT("a press 0.3 s before A does not count")));
					})
				.Until(TEXT("1 s passes"), [this]() { return Now() >= PressTime + 1.0; })
				.Then([this]() { HoldAttack(Pawn.Get(), false); })
				.Until(
					TEXT("the run ends"), [this]() { return !Combo()->IsGraphRunning(); }, FTimespan::FromSeconds(5.0))
				.Then(
					[this]()
					{
						ASSERT_THAT(AreEqual(1, Listener->StartedSteps.Num(), TEXT("A ends without a transition")));
						ASSERT_THAT(IsTrue(Listener->ChargeChanges.IsEmpty()));
					});

			// 0.1 s before A: the 0.8 s from the press reach the 0.5 s level
			TestCommandBuilder
				.Do(
					[this]()
					{
						PressTime = Now();
						ASSERT_THAT(IsTrue(HoldAttack(Pawn.Get(), true)));
					})
				.Until(TEXT("0.1 s pass"), [this]() { return Now() >= PressTime + 0.1; })
				.Then(
					[this]()
					{
						ASSERT_THAT(IsTrue(Combo()->TryStartGraph(Charge.Graph)));
						ASSERT_THAT(IsTrue(Combo()->GetChargeState().IsCharging(), TEXT("a press 0.1 s before A counts")));
					})
				.Until(TEXT("0.8 s pass"), [this]() { return Now() >= PressTime + 0.8; })
				.Then([this]() { HoldAttack(Pawn.Get(), false); });
			ExpectSecondStep(3, Charge.C, TEXT("a hold from 0.1 s before A"));
		}

		// The owner's predicted charge: tags, levels and OnChargeChanged until the release
		TEST_METHOD(OwnerChargingState)
		{
			using namespace VA_ComboSequencerTestTags;
			ASSERT_THAT(IsTrue(Charge.IsValid()));
			TestCommandBuilder.Do(
				[this]()
				{
					Use(Charge.Graph);
					ASSERT_THAT(IsTrue(HoldAttack(Pawn.Get(), true)));
				});
			TestCommandBuilder.Until(TEXT("the charge starts"), [this]() { return Combo()->GetChargeState().IsCharging(); })
				.Then(
					[this]()
					{
						ASSERT_THAT(AreEqual(0, static_cast<int32>(Combo()->GetChargeState().Level)));
						ASSERT_THAT(IsTrue(Combo()->HasOwnerTag(VA_ComboSequencerTags::State_Charging) && !Combo()->HasOwnerTag(State_ChargeHalf)));
					})
				.Until(TEXT("the 0.5 s level"), [this]() { return Combo()->GetChargeState().Level >= 1; })
				.Then([this]() { ASSERT_THAT(IsTrue(Combo()->HasOwnerTag(State_ChargeHalf) && !Combo()->HasOwnerTag(State_ChargeFull))); })
				.Until(TEXT("the 1.0 s level"), [this]() { return Combo()->GetChargeState().Level >= 2; })
				.Then(
					[this]()
					{
						ASSERT_THAT(IsTrue(Combo()->HasOwnerTag(State_ChargeFull) && !Combo()->HasOwnerTag(State_ChargeHalf)));
						HoldAttack(Pawn.Get(), false);
					})
				.Until(TEXT("the release resolves the charge"), [this]() { return !Combo()->GetChargeState().IsCharging(); })
				.Then(
					[this]()
					{
						ASSERT_THAT(IsFalse(Combo()->HasOwnerTag(VA_ComboSequencerTags::State_Charging) || Combo()->HasOwnerTag(State_ChargeFull)));
						TArray<int32> Levels;
						for (const UVA_ComboTestListener::FChargeChange& Change : Listener->ChargeChanges)
						{
							Levels.Add(Change.bCharging ? Change.Level : -1);
						}
						ASSERT_THAT(IsTrue(Levels == TArray<int32>({0, 1, 2, -1}), TEXT("OnChargeChanged at the press, each level and the release")));
					});
		}
	};
} // namespace VA_ComboUnitChargeTests
