// Copyright (c) 2026 Vanan Andreas.

#include "ActorComponents/VA_ComboComponent.h"
#include "Animation/AnimMontage.h"
#include "CQTest.h"
#include "Execution/VA_ComboNodePlayback.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "InputAction.h"
#include "MotionWarpingComponent.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestExecutor.h"
#include "VA_ComboTestPIE.h"
#include "VA_ComboTestWorld.h"

namespace VA_ComboUnitStepTests
{
	using namespace VA_ComboTests;

	constexpr EAutomationTestFlags ComboTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	TEST_CLASS_WITH_FLAGS(Step, "VA.ComboSequencer.Unit", ComboTestFlags)
	{
		FTestWorld World;
		AVA_ComboTestCharacter* Owner = nullptr;
		AVA_ComboTestCharacter* Target = nullptr;
		UVA_ComboComponent* Combo = nullptr;
		UVA_GraphAsset* Basic = nullptr;
		int32 Start = INDEX_NONE;
		int32 A = INDEX_NONE;
		int32 B = INDEX_NONE;
		int32 C = INDEX_NONE;
		int32 End = INDEX_NONE;

		BEFORE_EACH()
		{
			Owner = &World.SpawnCharacter(FVector::ZeroVector);
			Target = &World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			Combo = Owner->GetComboComponent();

			// CG_VA_Basic is a default combo of the test character
			Basic = LoadGraph(TEXT("CG_VA_Basic"));
			if (Basic)
			{
				Start = FindNodeOfType(*Basic, EVA_GraphNodeType::StartNode);
				A = FindNode(*Basic, TEXT("A"));
				B = FindNode(*Basic, TEXT("B"));
				C = FindNode(*Basic, TEXT("C"));
				End = FindNodeOfType(*Basic, EVA_GraphNodeType::EndNode);
			}
		}

		// "accepted" after AcceptStep, otherwise the reject reason
		FString Accept(const FVA_ComboStep& Step)
		{
			const FString Result = Rejection(Step);
			if (Result == TEXT("accepted"))
			{
				Combo->AcceptStep(Step);
			}
			return Result;
		}

		FString Rejection(const FVA_ComboStep& Step) const
		{
			const TCHAR* Reason = nullptr;
			return Combo->ValidateStep(Step, &Reason) ? FString(TEXT("accepted")) : FString(Reason ? Reason : TEXT("rejected without a reason"));
		}

		// A node's blend-out start in play seconds
		float GetBlendOut(int32 Node) const
		{
			const UVA_GraphNodeInfo* Info = Cast<UVA_GraphNodeInfo>(Basic->GetNodeInfo(Node));
			return UVA_GraphAsset::GetBlendOutStartTime(Info->Montage, UVA_GraphAsset::GetNodePlayRate(*Info));
		}

		float GetBlendOutA() const
		{
			return GetBlendOut(A);
		}

		TEST_METHOD(AcceptsLegalFirstStep)
		{
			ASSERT_THAT(IsNotNull(Basic));
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(MakeStep(Basic, Start, A, 0, Target))));
		}

		TEST_METHOD(RejectsUnregisteredAsset)
		{
			UVA_GraphAsset* Hop = LoadGraph(TEXT("CG_VA_Hop"));
			ASSERT_THAT(IsNotNull(Hop));
			ASSERT_THAT(AreEqual(FString(TEXT("asset not registered on this component")),
				Rejection(MakeStep(Hop, FindNodeOfType(*Hop, EVA_GraphNodeType::StartNode), FindNode(*Hop, TEXT("A")), 0, Target))));
		}

		TEST_METHOD(RejectsBadIndices)
		{
			ASSERT_THAT(IsNotNull(Basic));
			const int32 NumNodes = Basic->Nodes.Num();
			ASSERT_THAT(AreEqual(FString(TEXT("index out of range")), Rejection(MakeStep(Basic, NumNodes, A, 0)), TEXT("previous node")));
			ASSERT_THAT(AreEqual(FString(TEXT("index out of range")), Rejection(MakeStep(Basic, Start, NumNodes, 0)), TEXT("current node")));
			ASSERT_THAT(AreEqual(FString(TEXT("index out of range")), Rejection(MakeStep(Basic, Start, A, 5)), TEXT("transition")));

			FVA_ComboStep UnknownFlag = MakeStep(Basic, Start, A, 0);
			UnknownFlag.Data.Flags = 1 << 7;
			ASSERT_THAT(AreEqual(FString(TEXT("malformed step data")), Rejection(UnknownFlag), TEXT("unknown flag bit")));
		}

		TEST_METHOD(RejectsNoEdge)
		{
			ASSERT_THAT(IsNotNull(Basic));
			ASSERT_THAT(AreEqual(FString(TEXT("no edge for the transition")), Rejection(MakeStep(Basic, A, C, 0))));
		}

		TEST_METHOD(RejectsNonComboCurrent)
		{
			ASSERT_THAT(IsNotNull(Basic));
			ASSERT_THAT(AreEqual(FString(TEXT("current node is not a combo node")), Rejection(MakeStep(Basic, C, End, 0))));
		}

		// The client takes the first rule with the press's trigger whose conditions pass, so a step for a later rule loses to an earlier rule that
		// passes on the server
		TEST_METHOD(RulePriority)
		{
			ASSERT_THAT(IsNotNull(Basic));
			UVA_GraphAsset* Pair = CopyGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Pair));
			InsertGuardedRule(*Pair, A, C);
			Combo->AddComboAsset(Pair);
			Combo->bValidateStepTiming = false;
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Pair, Start, A, 0, Target))));

			// Each change is followed by a tick past the condition grace window, which ConditionGraceWindow covers
			Combo->AddLooseTag(VA_ComboSequencerTestTags::State_Allowed);
			World.Tick(0.1f);
			ASSERT_THAT(AreEqual(FString(TEXT("an earlier rule with the same trigger passes")), Rejection(MakeStep(Pair, A, B, 1, Target)),
				TEXT("the guarded rule passes on the server")));
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(MakeStep(Pair, A, C, 0, Target)), TEXT("the guarded rule itself")));

			Combo->RemoveLooseTag(VA_ComboSequencerTestTags::State_Allowed);
			World.Tick(0.1f);
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(MakeStep(Pair, A, B, 1, Target)), TEXT("the guarded rule fails on the server")));
			ASSERT_THAT(AreEqual(FString(TEXT("transition rule failed")), Rejection(MakeStep(Pair, A, C, 0, Target))));
		}

		// A condition tag that changed within the grace window cannot reject a step, in the rule's own conditions or in the priority check. After the
		// window the server's tags decide again. Without a connection the window is one net update interval, 0.25 s here.
		TEST_METHOD(ConditionGraceWindow)
		{
			UVA_GraphAsset* Pair = CopyGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Pair));
			InsertGuardedRule(*Pair, A, C);
			Combo->AddComboAsset(Pair);
			Combo->bValidateStepTiming = false;
			Owner->SetNetUpdateFrequency(4.f);
			ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(Combo->GetConditionGraceWindow(), 0.25), TEXT("one net update interval")));
			ASSERT_THAT(IsTrue(Combo->GetConditionTags().Contains(VA_ComboSequencerTestTags::State_Allowed), TEXT("the guard tag is a condition tag")));
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Pair, Start, A, 0, Target))));

			// The server gains the tag after the client chose the else rule
			Combo->AddLooseTag(VA_ComboSequencerTestTags::State_Allowed);
			World.Tick(0.1f);
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(MakeStep(Pair, A, B, 1, Target)), TEXT("the priority check within the window")));
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(MakeStep(Pair, A, C, 0, Target))));
			World.Tick(0.3f);
			ASSERT_THAT(AreEqual(FString(TEXT("an earlier rule with the same trigger passes")), Rejection(MakeStep(Pair, A, B, 1, Target)),
				TEXT("the priority check after the window")));

			// The server loses the tag after the client chose the guarded rule
			Combo->RemoveLooseTag(VA_ComboSequencerTestTags::State_Allowed);
			World.Tick(0.1f);
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(MakeStep(Pair, A, C, 0, Target)), TEXT("the condition check within the window")));
			World.Tick(0.3f);
			ASSERT_THAT(
				AreEqual(FString(TEXT("transition rule failed")), Rejection(MakeStep(Pair, A, C, 0, Target)), TEXT("the condition check after the window")));

			Combo->RemoveComboAsset(Pair);
			ASSERT_THAT(IsFalse(Combo->GetConditionTags().Contains(VA_ComboSequencerTestTags::State_Allowed), TEXT("removing the asset drops its tags")));

			// The rule events are collected with the condition tags
			UVA_GraphAsset* Confirm = LoadGraph(TEXT("CG_VA_Confirm"));
			ASSERT_THAT(IsNotNull(Confirm));
			Combo->AddComboAsset(Confirm);
			ASSERT_THAT(IsTrue(Combo->GetEventTags().Contains(VA_ComboSequencerTestTags::Event_Confirm), TEXT("CG_VA_Confirm's event is an event tag")));
			Combo->RemoveComboAsset(Confirm);
			ASSERT_THAT(IsFalse(Combo->GetEventTags().Contains(VA_ComboSequencerTestTags::Event_Confirm), TEXT("removing the asset drops its events")));
		}

		// The same window for the check against an earlier rule without trigger
		TEST_METHOD(ConditionGraceWindowUntriggered)
		{
			UVA_GraphAsset* Pair = CopyGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Pair));
			FVA_NodeTransitionRule Guarded;
			Guarded.OwnerMustHaveTags.AddTag(VA_ComboSequencerTestTags::State_Allowed);
			InsertRule(*Pair, A, Guarded, C);
			Cast<UVA_GraphNodeInfo>(Pair->GetNodeInfo(A))->Transitions[1].bTransitionInterrupts = false;
			Combo->AddComboAsset(Pair);
			Combo->bValidateStepTiming = false;
			Owner->SetNetUpdateFrequency(4.f);
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Pair, Start, A, 0, Target))));

			Combo->AddLooseTag(VA_ComboSequencerTestTags::State_Allowed);
			World.Tick(0.1f);
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(MakeStep(Pair, A, B, 1, Target)), TEXT("within the window")));
			World.Tick(0.3f);
			ASSERT_THAT(
				AreEqual(FString(TEXT("an earlier rule without trigger passes")), Rejection(MakeStep(Pair, A, B, 1, Target)), TEXT("after the window")));
		}

		// A: [1 no trigger to C, 2 press to B]. A step for rule 2 skips rule 1 unless rule 2 can interrupt or rule 1 fails on the server.
		TEST_METHOD(UntriggeredRulePriority)
		{
			ASSERT_THAT(IsNotNull(Basic));
			UVA_GraphAsset* Pair = CopyGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Pair));
			InsertRule(*Pair, A, FVA_NodeTransitionRule(), C);
			UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(Pair->GetNodeInfo(A));
			Combo->AddComboAsset(Pair);
			Combo->bValidateStepTiming = false;
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Pair, Start, A, 0, Target))));
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(MakeStep(Pair, A, B, 1, Target)), TEXT("rule 2 can interrupt")));

			InfoA->Transitions[1].bTransitionInterrupts = false;
			ASSERT_THAT(AreEqual(FString(TEXT("an earlier rule without trigger passes")), Rejection(MakeStep(Pair, A, B, 1, Target)),
				TEXT("rule 2 waits for the node end, where rule 1 comes first")));

			InfoA->Transitions[0].OwnerMustHaveTags.AddTag(VA_ComboSequencerTestTags::State_Allowed);
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(MakeStep(Pair, A, B, 1, Target)), TEXT("rule 1 fails on the server")));
		}

		// The step carries the movement directions and held modifiers the client decided with, and the server checks the step's rule and the
		// earlier rules on the same press against them. A: [1 press Back to C, 2 press to B].
		TEST_METHOD(RulePriorityWithInput)
		{
			UVA_GraphAsset* Pair = CopyGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Pair));
			FVA_NodeTransitionRule Back = Cast<UVA_GraphNodeInfo>(Pair->GetNodeInfo(A))->Transitions[0];
			Back.Direction = EVA_ComboInputDirection::Back;
			InsertRule(*Pair, A, Back, C);
			UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(Pair->GetNodeInfo(A));
			Combo->AddComboAsset(Pair);
			Combo->bValidateStepTiming = false;
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Pair, Start, A, 0, Target))));

			const auto WithInput = [](FVA_ComboStep Step, const FVA_ComboInputState& Input)
			{
				Step.Data.Input = Input;
				return Step;
			};
			FVA_ComboInputState BackInput;
			BackInput.SetDirections(EVA_ComboInputDirection::Back, EVA_ComboInputDirection::Left);
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(MakeStep(Pair, A, B, 1, Target)), TEXT("without movement input rule 1 fails")));
			ASSERT_THAT(AreEqual(FString(TEXT("an earlier rule with the same trigger passes")),
				Rejection(WithInput(MakeStep(Pair, A, B, 1, Target), BackInput)), TEXT("with Back carried rule 1 comes first")));
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(WithInput(MakeStep(Pair, A, C, 0, Target), BackInput)), TEXT("rule 1 with Back")));
			ASSERT_THAT(AreEqual(FString(TEXT("transition rule failed")), Rejection(MakeStep(Pair, A, C, 0, Target)), TEXT("rule 1 without Back")));

			// Relative to the target the carried direction is Left
			InfoA->Transitions[0].DirectionSpace = EVA_ComboDirectionSpace::Target;
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(WithInput(MakeStep(Pair, A, B, 1, Target), BackInput)), TEXT("the target space")));

			// Rule 1 instead needs IA_VA_TestAlt held, the asset's first modifier action
			UInputAction* Alt = LoadObject<UInputAction>(nullptr, TEXT("/VA_ComboSequencerTests/Generated/IA_VA_TestAlt.IA_VA_TestAlt"));
			ASSERT_THAT(IsNotNull(Alt));
			InfoA->Transitions[0].Direction = EVA_ComboInputDirection::Any;
			InfoA->Transitions[0].ModifierAction = Alt;
			Pair->RebuildLookups();
			FVA_ComboInputState Held;
			Held.HeldModifiers = 1;
			ASSERT_THAT(AreEqual(FString(TEXT("an earlier rule with the same trigger passes")), Rejection(WithInput(MakeStep(Pair, A, B, 1, Target), Held)),
				TEXT("the modifier was held")));
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(MakeStep(Pair, A, B, 1, Target)), TEXT("the modifier was not held")));
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(WithInput(MakeStep(Pair, A, C, 0, Target), Held)), TEXT("rule 1 held")));
			ASSERT_THAT(AreEqual(FString(TEXT("transition rule failed")), Rejection(MakeStep(Pair, A, C, 0, Target)), TEXT("rule 1 not held")));

			FVA_ComboStep Malformed = MakeStep(Pair, A, B, 1, Target);
			Malformed.Data.Input.Directions = 7;
			ASSERT_THAT(AreEqual(FString(TEXT("malformed step data")), Rejection(Malformed), TEXT("a direction value past Right")));
		}

		TEST_METHOD(TimingBudgetAbsorbsBurst)
		{
			ASSERT_THAT(IsNotNull(Basic));
			const float Required = Basic->GetEarliestTransitionTime(A, 0);
			ASSERT_THAT(IsTrue(Required <= Combo->StepTimingBurst + Combo->StepTimingTolerance, TEXT("A's window is within the default budget")));

			// A resent step and the step queued behind it arrive in the same frame
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Basic, Start, A, 0, nullptr, 0))));
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Basic, A, B, 0, nullptr, 1))));
		}

		TEST_METHOD(TimingBudgetExhausts)
		{
			ASSERT_THAT(IsNotNull(Basic));
			Combo->StepTimingBurst = 0.2f;
			Combo->StepTimingTolerance = 0.05f;
			const float Required = Basic->GetEarliestTransitionTime(A, 0);
			ASSERT_THAT(IsTrue(Required > 0.25f, FString::Printf(TEXT("A's window starts at %.3f s"), Required)));

			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Basic, Start, A, 0, nullptr, 0))));
			const FVA_ComboStep Early = MakeStep(Basic, A, B, 0, nullptr, 1);
			ASSERT_THAT(AreEqual(FString(TEXT("earlier than the timing budget allows")), Rejection(Early)));

			World.Tick(Required + 0.01f);
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(Early)));
		}

		TEST_METHOD(TimingBudgetRefills)
		{
			ASSERT_THAT(IsNotNull(Basic));
			ASSERT_THAT(IsTrue(GetBlendOutA() > Combo->StepTimingBurst + Combo->StepTimingTolerance));

			// Drains the credit with steps at Elapsed 0
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Basic, Start, A, 0, nullptr, 0))));
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Basic, A, B, 0, nullptr, 1))));
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Basic, B, C, 0, nullptr, 2))));

			// Two idle seconds refill the credit. The new combo pays C's blend-out start, which the two seconds cover.
			World.Tick(2.f);
			Combo->HandleNodeFinished(2, false);
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Basic, Start, A, 0, nullptr, 3))));

			// The refill is capped at Burst, so a step that requires A's blend-out at Elapsed 0 fails
			ASSERT_THAT(AreEqual(FString(TEXT("earlier than the timing budget allows")), Rejection(MakeStep(Basic, Start, A, 0, nullptr, 4))));
		}

		TEST_METHOD(TimingDisabled)
		{
			ASSERT_THAT(IsNotNull(Basic));
			Combo->bValidateStepTiming = false;
			Combo->StepTimingBurst = 0.f;
			Combo->StepTimingTolerance = 0.f;

			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Basic, Start, A, 0, nullptr, 0))));
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(MakeStep(Basic, A, B, 0, nullptr, 1)), TEXT("an early step")));
			ASSERT_THAT(AreEqual(FString(TEXT("no edge for the transition")), Rejection(MakeStep(Basic, A, C, 0, nullptr, 1)), TEXT("other checks")));
		}

		TEST_METHOD(TransitionHop)
		{
			UVA_GraphAsset* Hop = LoadGraph(TEXT("CG_VA_Hop"));
			ASSERT_THAT(IsNotNull(Hop));
			Combo->AddComboAsset(Hop);

			ASSERT_THAT(AreEqual(FString(TEXT("accepted")),
				Accept(MakeStep(Hop, FindNodeOfType(*Hop, EVA_GraphNodeType::StartNode), FindNode(*Hop, TEXT("A")), 0, nullptr, 0))));
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(MakeStep(Hop, FindNode(*Hop, TEXT("H")), FindNode(*Hop, TEXT("C")), 0, nullptr, 1))));
		}

		// A step through a transition node does not name its origin rule. AcceptStep's timing resolves it with the step's input, as ValidateStep does.
		TEST_METHOD(TransitionHopOriginUsesInput)
		{
			UVA_GraphAsset* Hop = CopyGraph(TEXT("CG_VA_Hop"));
			ASSERT_THAT(IsNotNull(Hop));
			const int32 HopA = FindNode(*Hop, TEXT("A"));
			const int32 H = FindNode(*Hop, TEXT("H"));
			FVA_NodeTransitionRule Back = Cast<UVA_GraphNodeInfo>(Hop->GetNodeInfo(HopA))->Transitions[0];
			Back.Direction = EVA_ComboInputDirection::Back;
			Back.bTransitionInterrupts = false;
			InsertRule(*Hop, HopA, Back, H);
			Combo->AddComboAsset(Hop);
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Hop, FindNodeOfType(*Hop, EVA_GraphNodeType::StartNode), HopA, 0, nullptr, 0))));

			// The Back rule waits for A's blend-out, the press rule after it interrupts at once
			const UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(Hop->GetNodeInfo(HopA));
			const double BlendOut = UVA_GraphAsset::GetBlendOutStartTime(InfoA->Montage, UVA_GraphAsset::GetNodePlayRate(*InfoA));
			FVA_ComboStep Step = MakeStep(Hop, H, FindNode(*Hop, TEXT("C")), 0, nullptr, 1);
			Step.Data.Input.SetDirections(EVA_ComboInputDirection::Back, EVA_ComboInputDirection::Back);
			ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(Combo->GetStepRequiredTime(Step), BlendOut, 0.001), TEXT("with Back carried the Back rule is the origin")));
			Step.Data.Input = FVA_ComboInputState();
			ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(Combo->GetStepRequiredTime(Step), 0.0, 0.001), TEXT("without it the press rule is the origin")));
		}

		// A step through a link names the combo node and rule it left, in the asset it left. That rule must reach the step's node through a link.
		TEST_METHOD(LinkStep)
		{
			UVA_GraphAsset* Link = LoadGraph(TEXT("CG_VA_Link"));
			UVA_GraphAsset* LinkTarget = LoadGraph(TEXT("CG_VA_LinkTarget"));
			UVA_GraphAsset* Foreign = CopyGraph(TEXT("CG_VA_Link"));
			ASSERT_THAT(IsTrue(Link && LinkTarget && Foreign));
			Combo->AddComboAsset(Link);
			Combo->bValidateStepTiming = false;
			const int32 LinkA = FindNode(*Link, TEXT("A"));
			const int32 F1 = FindNode(*LinkTarget, TEXT("F1"));
			const int32 F2 = FindNode(*LinkTarget, TEXT("F2"));
			const UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(Link->GetNodeInfo(LinkA));
			ASSERT_THAT(IsTrue(InfoA && InfoA->Transitions.Num() == 2));
			const auto LinkStep = [LinkTarget, LinkA](UVA_GraphAsset* Origin, int32 RuleIndex, int32 Entered)
			{
				FVA_ComboStep Step = MakeStep(LinkTarget, LinkA, Entered, RuleIndex, nullptr, 1);
				Step.OriginGraphAsset = Origin;
				return Step;
			};

			ASSERT_THAT(
				AreEqual(FString(TEXT("previous node does not match the server node")), Rejection(LinkStep(Link, 0, F1)), TEXT("before the server runs A")));
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Link, FindNodeOfType(*Link, EVA_GraphNodeType::StartNode), LinkA, 0, nullptr, 0))));
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(LinkStep(Link, 0, F1)), TEXT("rule 1 links to the first node")));
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(LinkStep(Link, 1, F2)), TEXT("rule 2 links to F2")));
			ASSERT_THAT(AreEqual(FString(TEXT("no link for the transition")), Rejection(LinkStep(Link, 0, F2)), TEXT("rule 1 does not reach F2")));
			ASSERT_THAT(AreEqual(
				FString(TEXT("asset not registered on this component")), Rejection(LinkStep(Foreign, 0, F1)), TEXT("an origin that is not registered")));

			// The step pays the time of the rule it names
			const double BlendOutA = UVA_GraphAsset::GetBlendOutStartTime(InfoA->Montage, UVA_GraphAsset::GetNodePlayRate(*InfoA));
			ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(Combo->GetStepRequiredTime(LinkStep(Link, 0, F1)), 0.0, 0.001), TEXT("rule 1 interrupts at once")));
			ASSERT_THAT(IsTrue(BlendOutA > 0.0 && FMath::IsNearlyEqual(Combo->GetStepRequiredTime(LinkStep(Link, 1, F2)), BlendOutA, 0.001),
				TEXT("rule 2 waits for A's blend-out")));

			const FVA_ComboStep ToF1 = LinkStep(Link, 0, F1);
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(ToF1)));
			ASSERT_THAT(IsTrue(Combo->GetStepEntryRule(ToF1) == &InfoA->Transitions[0], TEXT("the server knows A's rule 1 entered F1")));
		}

		// A rule's StartSection starts the node it enters at that section. The server times the node's rules and a new combo after it from there, and
		// simulated proxies get the section's start and the rule's blend-in.
		TEST_METHOD(StartSectionTiming)
		{
			UVA_GraphAsset* Sectioned = CopyGraph(TEXT("CG_VA_Basic"));
			UAnimMontage* Sections = LoadMontage(TEXT("AM_VA_Test_Sections"));
			ASSERT_THAT(IsTrue(Sectioned && Sections));
			UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(Sectioned->GetNodeInfo(A));
			UVA_GraphNodeInfo* InfoB = Cast<UVA_GraphNodeInfo>(Sectioned->GetNodeInfo(B));
			ASSERT_THAT(IsTrue(InfoA && InfoB && InfoA->Transitions.Num() > 0 && InfoB->Transitions.Num() > 0));
			InfoB->Montage = Sections;
			InfoB->Speed = 1.f;
			InfoB->Transitions[0].bTransitionInterrupts = false;
			Sectioned->RebuildLookups();
			Combo->AddComboAsset(Sectioned);
			Combo->bValidateStepTiming = false;
			const FVA_ComboPlaybackRep* PlaybackRep = GetPlaybackRep(*Combo);
			ASSERT_THAT(IsNotNull(PlaybackRep));

			// From the montage start B plays S1 into S2, which ends the montage. From S2 it plays S2 alone.
			const double FromStart = UVA_GraphAsset::GetBlendOutStartTime(Sections, 1.f);
			const double FromS2 = UVA_GraphAsset::GetBlendOutStartTime(Sections, 1.f, 1.f);
			ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(FromStart - 1.0, FromS2, 0.001)));

			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Sectioned, Start, A, 0, nullptr, 0))));
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Sectioned, A, B, 0, nullptr, 1))));
			ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(Combo->GetStepRequiredTime(MakeStep(Sectioned, B, C, 0, nullptr, 2)), FromStart, 0.001),
				TEXT("without a start section B's rule waits for the end of S2 from the montage start")));
			ASSERT_THAT(IsTrue(PlaybackRep->Montage == Sections && PlaybackRep->StartPosition == 0.f && PlaybackRep->BlendInTime < 0.f));

			FVA_NodeTransitionRule& Entry = InfoA->Transitions[0];
			Entry.StartSection = TEXT("S2");
			Entry.bOverrideBlendIn = true;
			Entry.BlendInTime = 0.05f;
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Sectioned, Start, A, 0, nullptr, 3))));
			const FVA_ComboStep AToB = MakeStep(Sectioned, A, B, 0, nullptr, 4);
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(AToB)));
			ASSERT_THAT(IsTrue(Combo->GetStepEntryRule(AToB) == &Entry, TEXT("the server knows the rule that entered B")));
			ASSERT_THAT(IsTrue(
				FMath::IsNearlyEqual(Combo->GetStepRequiredTime(MakeStep(Sectioned, B, C, 0, nullptr, 5)), FromS2, 0.001), TEXT("B's rule is timed from S2")));
			ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(Combo->GetStepRequiredTime(MakeStep(Sectioned, Start, A, 0, nullptr, 5)), FromS2, 0.001),
				TEXT("a new combo after B is timed from S2")));
			ASSERT_THAT(IsTrue(
				PlaybackRep->StartPosition == 1.f && PlaybackRep->BlendInTime == 0.05f, TEXT("simulated proxies start B at S2 with the rule's blend-in")));
		}

		TEST_METHOD(NewComboTiming)
		{
			ASSERT_THAT(IsNotNull(Basic));
			Combo->StepTimingBurst = 0.2f;
			Combo->StepTimingTolerance = 0.05f;
			const float Required = GetBlendOutA();

			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Basic, Start, A, 0, nullptr, 0))));
			const FVA_ComboStep NewCombo = MakeStep(Basic, Start, A, 0, nullptr, 1);
			ASSERT_THAT(AreEqual(FString(TEXT("earlier than the timing budget allows")), Rejection(NewCombo), TEXT("while A is active")));

			World.Tick(Required + 0.05f);
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(NewCombo), TEXT("after A's blend-out start")));
		}

		// A window rule on a montage without a TransitionWindow notify is taken only when the node ends, so the server charges the blend-out start
		TEST_METHOD(WindowRuleWithoutWindowTiming)
		{
			UVA_GraphAsset* NoWindow = CopyGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(NoWindow));
			UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(NoWindow->GetNodeInfo(A));
			ASSERT_THAT(IsTrue(InfoA && InfoA->Montage && InfoA->Transitions.Num() > 0 && InfoA->Transitions[0].bInterruptRequiresTransitionWindow));
			const float WindowTime = NoWindow->GetEarliestTransitionTime(A, 0);

			UAnimMontage* Montage = DuplicateObject(InfoA->Montage.Get(), GetTransientPackage());
			Montage->Notifies.Reset();
			Montage->RefreshCacheData();
			InfoA->Montage = Montage;
			NoWindow->RebuildLookups();
			Combo->AddComboAsset(NoWindow);

			Combo->StepTimingBurst = 0.2f;
			Combo->StepTimingTolerance = 0.05f;
			const float BlendOut = UVA_GraphAsset::GetBlendOutStartTime(Montage, UVA_GraphAsset::GetNodePlayRate(*InfoA));
			ASSERT_THAT(IsTrue(
				BlendOut > WindowTime + 0.3f, FString::Printf(TEXT("the window opened at %.3f s, the blend-out starts at %.3f s"), WindowTime, BlendOut)));

			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(NoWindow, Start, A, 0, nullptr, 0))));
			const FVA_ComboStep Step = MakeStep(NoWindow, A, B, 0, nullptr, 1);
			ASSERT_THAT(AreEqual(FString(TEXT("earlier than the timing budget allows")), Rejection(Step), TEXT("at once")));

			World.Tick(WindowTime + 0.01f);
			ASSERT_THAT(AreEqual(FString(TEXT("earlier than the timing budget allows")), Rejection(Step), TEXT("where a window would have opened")));

			World.Tick(BlendOut - WindowTime);
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(Step), TEXT("at the blend-out start")));
		}

		TEST_METHOD(NodeEndBetweenValidateAndAccept)
		{
			ASSERT_THAT(IsNotNull(Basic));
			const float Burst = Combo->StepTimingBurst;
			const float Tolerance = Combo->StepTimingTolerance;
			const float BlendOut = GetBlendOutA();
			ASSERT_THAT(IsTrue(BlendOut > Burst + Tolerance, FString::Printf(TEXT("A's blend-out starts at %.3f s"), BlendOut)));

			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Basic, Start, A, 0, nullptr, 0))));
			World.Tick(BlendOut - Burst);

			// The GAS retrigger order: the old server node ends between ValidateStep and AcceptStep
			const FVA_ComboStep Retrigger = MakeStep(Basic, Start, A, 0, nullptr, 1);
			ASSERT_THAT(IsTrue(Combo->ValidateStep(Retrigger)));
			Combo->HandleNodeFinished(0, false);
			Combo->AcceptStep(Retrigger);

			// AcceptStep still charges A's blend-out start, so between the two bounds the next new combo is rejected. A charge of 0 for the ended
			// node would accept it.
			World.Tick(0.5f * ((BlendOut - Burst - Tolerance) + (BlendOut - Tolerance)));
			ASSERT_THAT(AreEqual(FString(TEXT("earlier than the timing budget allows")), Rejection(MakeStep(Basic, Start, A, 0, nullptr, 2))));
		}

		TEST_METHOD(NewComboAfterNaturalEnd)
		{
			// The cheat pattern: each run sends A -> B and B -> C two server ticks early, and C plays to its blend-out start
			ASSERT_THAT(IsNotNull(Basic));
			const float EarlyGap = 2.f * TickStep;

			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Basic, Start, A, 0, nullptr, 0))));
			World.Tick(EarlyGap);
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Basic, A, B, 0, nullptr, 1))));
			World.Tick(EarlyGap);
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Basic, B, C, 0, nullptr, 2))));
			World.Tick(GetBlendOut(C));
			Combo->HandleNodeFinished(2, false);

			// The new combo pays C's blend-out start, so the end of run 1 does not refund its early steps
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Basic, Start, A, 0, nullptr, 3)), TEXT("run 2 starts")));
			World.Tick(EarlyGap);
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Basic, A, B, 0, nullptr, 4)), TEXT("run 2's A -> B")));
			World.Tick(EarlyGap);
			ASSERT_THAT(
				AreEqual(FString(TEXT("earlier than the timing budget allows")), Rejection(MakeStep(Basic, B, C, 0, nullptr, 5)), TEXT("run 2's B -> C")));
		}

		TEST_METHOD(NewComboAfterClientCancel)
		{
			// A client that ends each node at once and starts a new combo still pays the ended node's blend-out start
			ASSERT_THAT(IsNotNull(Basic));
			ASSERT_THAT(IsTrue(GetBlendOutA() > Combo->StepTimingBurst + Combo->StepTimingTolerance));

			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Basic, Start, A, 0, nullptr, 0))));
			Combo->HandleNodeFinished(0, true);
			ASSERT_THAT(AreEqual(FString(TEXT("earlier than the timing budget allows")), Rejection(MakeStep(Basic, Start, A, 0, nullptr, 1))));
		}

		TEST_METHOD(CancelComboWaivesCharge)
		{
			// CancelCombo is an explicit server stop and leaves no last node to charge. It stops a remote driver's run, so the owner is one.
			ASSERT_THAT(IsNotNull(Basic));
			PossessAsRemotePlayer(*Owner);
			ASSERT_THAT(IsFalse(Combo->IsDriver()));

			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Accept(MakeStep(Basic, Start, A, 0, nullptr, 0))));
			Combo->CancelCombo();
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(MakeStep(Basic, Start, A, 0, nullptr, 1))));
		}

		TEST_METHOD(TargetChecks)
		{
			ASSERT_THAT(IsNotNull(Basic));
			const FVA_ComboStep Step = MakeStep(Basic, Start, A, 0, Target);

			const UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(Basic->GetNodeInfo(A));
			Target->SetActorLocation(FVector(InfoA->TargetSelectionWeights.MaxTargetDistance + 200.0, 0.0, 0.0));
			ASSERT_THAT(AreEqual(FString(TEXT("target too far")), Rejection(Step)));
			Target->SetActorLocation(FVector(200.0, 0.0, 0.0));

			Combo->SetTeamID(3);
			Target->GetComboComponent()->SetTeamID(3);
			ASSERT_THAT(AreEqual(FString(TEXT("invalid target")), Rejection(Step), TEXT("same non-zero team")));
			Target->GetComboComponent()->SetTeamID(0);
			ASSERT_THAT(AreEqual(FString(TEXT("accepted")), Rejection(Step), TEXT("team 0")));

			UVA_GraphAsset* TargetGraph = LoadGraph(TEXT("CG_VA_Target"));
			ASSERT_THAT(IsNotNull(TargetGraph));
			Combo->AddComboAsset(TargetGraph);
			ASSERT_THAT(AreEqual(FString(TEXT("node requires a target")),
				Rejection(MakeStep(TargetGraph, FindNodeOfType(*TargetGraph, EVA_GraphNodeType::StartNode), FindNode(*TargetGraph, TEXT("A")), 0))));
		}

		TEST_METHOD(WarpClamp)
		{
			UVA_GraphNodeInfo* NodeInfo = NewObject<UVA_GraphNodeInfo>();
			NodeInfo->TargetSelectionWeights.WarpMaxDistance = 400.f;

			FVA_ComboStepData Data;
			Data.Flags = FVA_ComboStepData::Flag_HasWarp;
			Data.WarpLocation = Owner->GetActorLocation() + FVector(2000.0, 0.0, 0.0);

			FVA_ComboNodePlayback Playback;
			Playback.Begin(*Owner, *NodeInfo, nullptr, Data, true);
			const FMotionWarpingTarget* WarpTarget = Owner->GetMotionWarping()->FindWarpTarget(TEXT("Target"));
			const double Distance = WarpTarget ? FVector::Dist(WarpTarget->GetLocation(), Owner->GetActorLocation()) : -1.0;
			Playback.End();

			ASSERT_THAT(IsNotNull(WarpTarget));
			ASSERT_THAT(IsTrue(Distance <= 401.0, FString::Printf(TEXT("the warp target is %.1f cm away"), Distance)));
		}

		TEST_METHOD(RejectedIdWindow)
		{
			ASSERT_THAT(IsNotNull(Basic));
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);
			TArray<uint8> Rejected;
			const FDelegateHandle Handle = Combo->OnStepRejected.AddLambda([&Rejected](uint8 StepId) { Rejected.Add(StepId); });

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Basic)));
			const uint8 StepId = Executor.ExecutedSteps[0].Data.StepId;
			Combo->HandleStepRejected(static_cast<uint8>(StepId - 1));
			const bool bRunningAfterEarlier = Combo->IsGraphRunning();
			Combo->HandleStepRejected(static_cast<uint8>(StepId + 1));
			const bool bRunningAfterLater = Combo->IsGraphRunning();
			Combo->HandleStepRejected(StepId);
			Combo->OnStepRejected.Remove(Handle);

			ASSERT_THAT(IsTrue(bRunningAfterEarlier, TEXT("an id before the run is ignored")));
			ASSERT_THAT(IsTrue(bRunningAfterLater, TEXT("an id after the last issued is ignored")));
			ASSERT_THAT(IsFalse(Combo->IsGraphRunning(), TEXT("an id of the run stops it")));
			ASSERT_THAT(IsTrue(Rejected == TArray<uint8>({StepId}), TEXT("OnStepRejected fires once with the id")));
		}

		// A character as a client's first replication creates it: registered, before its play begins. Its rep notifies run there, so its
		// simulated montages count as replicated with the actor, as a late joiner receives them.
		AVA_ComboTestCharacter& SpawnJoiner()
		{
			UWorld& TestWorld = World.Get();
			TestWorld.SetBegunPlay(false);
			AVA_ComboTestCharacter& Joiner = World.SpawnCharacter(FVector(0.0, 400.0, 0.0));
			TestWorld.SetBegunPlay(true);
			return Joiner;
		}

		// What the server sends with the actor's first replication: how long its montage has played
		static void SetPlaybackElapsed(UVA_ComboComponent & Component, float Seconds)
		{
			if (const FFloatProperty* Property = FindFProperty<FFloatProperty>(UVA_ComboComponent::StaticClass(), TEXT("PlaybackElapsed")))
			{
				Property->SetPropertyValue_InContainer(&Component, Seconds);
			}
		}

		// A late joiner starts the montage where the server montage was at the actor's first replication, and counts that time once
		TEST_METHOD(SimulatedStartLateJoin)
		{
			UAnimMontage* MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
			AVA_ComboTestCharacter& Joiner = SpawnJoiner();
			UVA_ComboComponent* JoinerCombo = Joiner.GetComboComponent();
			UFunction* OnRep = JoinerCombo->FindFunction(TEXT("OnRep_PlaybackRep"));
			ASSERT_THAT(IsTrue(MontageA && OnRep && !Joiner.HasActorBegunPlay()));

			// A client ignores the start time, which only the server uses
			JoinerCombo->SetPlaybackRep(MontageA, 1.f, static_cast<float>(World.Get().GetTimeSeconds() + 5.0));
			SetPlaybackElapsed(*JoinerCombo, 0.3f);
			const int32 NumStarts = Joiner.GetMontageStarts().Num();
			JoinerCombo->ProcessEvent(OnRep, nullptr);
			ASSERT_THAT(AreEqual(NumStarts + 1, Joiner.GetMontageStarts().Num(), TEXT("the montage starts at once")));
			const float Expected = 0.3f * MontageA->RateScale;
			const float Position = Joiner.GetMontageStarts().Last().Position;
			ASSERT_THAT(
				IsNear(Expected, Position, 0.001f, FString::Printf(TEXT("the montage starts at %.3f s, the server's was at %.3f s"), Position, Expected)));

			// A montage replicated before the character's play begins, while the client's world waits for the game state, starts from its start
			// position
			JoinerCombo->ProcessEvent(OnRep, nullptr);
			ASSERT_THAT(AreEqual(NumStarts + 2, Joiner.GetMontageStarts().Num(), TEXT("the next montage starts")));
			ASSERT_THAT(IsNear(0.f, Joiner.GetMontageStarts().Last().Position, 0.001f, TEXT("from position 0")));
		}

		// A late joiner does not start a montage that had stopped on the server, which sends a PlaybackElapsed of -1 for it
		TEST_METHOD(SimulatedStartLateJoinAfterStop)
		{
			UAnimMontage* MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
			AVA_ComboTestCharacter& Joiner = SpawnJoiner();
			UVA_ComboComponent* JoinerCombo = Joiner.GetComboComponent();
			UFunction* OnRep = JoinerCombo->FindFunction(TEXT("OnRep_PlaybackRep"));
			ASSERT_THAT(IsTrue(MontageA && OnRep && !Joiner.HasActorBegunPlay()));

			JoinerCombo->SetPlaybackRep(MontageA, 1.f, static_cast<float>(World.Get().GetTimeSeconds() - 0.3));
			SetPlaybackElapsed(*JoinerCombo, -1.f);
			const int32 NumStarts = Joiner.GetMontageStarts().Num();
			JoinerCombo->ProcessEvent(OnRep, nullptr);
			ASSERT_THAT(AreEqual(NumStarts, Joiner.GetMontageStarts().Num(), TEXT("the montage does not start")));
		}

		// A montage replicated after the actor arrived starts from its start position, whatever its start time and the elapsed time of the first
		// replication say
		TEST_METHOD(SimulatedStartAfterArrival)
		{
			UAnimMontage* MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
			UFunction* OnRep = Combo->FindFunction(TEXT("OnRep_PlaybackRep"));
			ASSERT_THAT(IsTrue(MontageA && OnRep && Owner->HasActorBegunPlay()));
			SetPlaybackElapsed(*Combo, 0.3f);
			const int32 NumStarts = Owner->GetMontageStarts().Num();

			Combo->SetPlaybackRep(MontageA, 1.f, static_cast<float>(World.Get().GetTimeSeconds() - 0.5));
			Combo->ProcessEvent(OnRep, nullptr);
			ASSERT_THAT(AreEqual(NumStarts + 1, Owner->GetMontageStarts().Num(), TEXT("a montage that started 0.5 s ago starts")));
			ASSERT_THAT(IsNear(0.f, Owner->GetMontageStarts().Last().Position, 0.001f, TEXT("from position 0")));

			Combo->SetPlaybackRep(MontageA, 1.f, static_cast<float>(World.Get().GetTimeSeconds() + 2.0));
			Combo->ProcessEvent(OnRep, nullptr);
			ASSERT_THAT(AreEqual(NumStarts + 2, Owner->GetMontageStarts().Num(), TEXT("a montage that starts in 2 s starts at once")));
			ASSERT_THAT(IsNear(0.f, Owner->GetMontageStarts().Last().Position, 0.001f, TEXT("from position 0")));
		}
	};
} // namespace VA_ComboUnitStepTests
