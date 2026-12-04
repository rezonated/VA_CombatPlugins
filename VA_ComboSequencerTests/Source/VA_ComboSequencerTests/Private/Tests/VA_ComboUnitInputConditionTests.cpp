// Copyright (c) 2026 Vanan Andreas.

#include "ActorComponents/VA_ComboComponent.h"
#include "CQTest.h"
#include "GameFramework/PlayerController.h"
#include "Graph/VA_ComboInputConditions.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_NodeTransitionRule.h"
#include "InputAction.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestExecutor.h"
#include "VA_ComboTestWorld.h"

namespace VA_ComboUnitInputConditionTests
{
	using namespace VA_ComboTests;

	constexpr EAutomationTestFlags ComboTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	TEST_CLASS_WITH_FLAGS(InputConditions, "VA.ComboSequencer.Unit", ComboTestFlags){
		// Within 45 degrees of the reference yaw is Forward, from 135 degrees on is Back, and input shorter than MinMoveInput is Neutral
		TEST_METHOD(Classify){struct FCase{FVector Input;
	double Yaw;
	EVA_ComboInputDirection Expected;
}; // namespace VA_ComboUnitInputConditionTests
const FCase Cases[] = {
	{ FVector(1.0,   0.0, 0.0),   0.0, EVA_ComboInputDirection::Forward},
	{FVector(-1.0,   0.0, 0.0),   0.0,    EVA_ComboInputDirection::Back},
	{ FVector(0.0,   1.0, 0.0),   0.0,   EVA_ComboInputDirection::Right},
	{ FVector(0.0,  -1.0, 0.0),   0.0,    EVA_ComboInputDirection::Left},
	{ FVector(1.0,   0.9, 0.0),   0.0, EVA_ComboInputDirection::Forward},
	{ FVector(0.9,   1.0, 0.0),   0.0,   EVA_ComboInputDirection::Right},
	{FVector(-1.0,   0.9, 0.0),   0.0,    EVA_ComboInputDirection::Back},
	{FVector(-0.9,  -1.0, 0.0),   0.0,    EVA_ComboInputDirection::Left},
	{ FVector(1.0,   0.0, 0.0),  90.0,    EVA_ComboInputDirection::Left},
	{ FVector(0.0,   1.0, 0.0),  90.0, EVA_ComboInputDirection::Forward},
	{FVector(-1.0, -0.01, 0.0), 179.0, EVA_ComboInputDirection::Forward},
	{ FVector(0.3,   0.0, 0.0),   0.0, EVA_ComboInputDirection::Forward},
	{ FVector(0.1,   0.1, 0.0),   0.0, EVA_ComboInputDirection::Neutral},
	{ FVector(0.0,   0.0, 1.0),   0.0, EVA_ComboInputDirection::Neutral},
};
for (const FCase& Case : Cases)
{
	const EVA_ComboInputDirection Direction = VA_ComboInputConditions::Classify(Case.Input, Case.Yaw);
	ASSERT_THAT(IsTrue(
		Direction == Case.Expected, FString::Printf(TEXT("%s at yaw %.0f gives %s"), *Case.Input.ToString(), Case.Yaw, *UEnum::GetValueAsString(Direction))));
}
}

// Each space keeps its direction in 3 bits and zero bits are Neutral. Values past Right and bits past the two spaces are invalid.
TEST_METHOD(StateBits)
{
	FVA_ComboInputState State;
	ASSERT_THAT(IsTrue(State.GetDirection(EVA_ComboDirectionSpace::Camera) == EVA_ComboInputDirection::Neutral
						   && State.GetDirection(EVA_ComboDirectionSpace::Target) == EVA_ComboInputDirection::Neutral,
		TEXT("zero bits are Neutral")));

	const EVA_ComboInputDirection Directions[] = {EVA_ComboInputDirection::Neutral, EVA_ComboInputDirection::Forward, EVA_ComboInputDirection::Back,
		EVA_ComboInputDirection::Left, EVA_ComboInputDirection::Right};
	for (const EVA_ComboInputDirection Camera : Directions)
	{
		for (const EVA_ComboInputDirection Target : Directions)
		{
			State.SetDirections(Camera, Target);
			ASSERT_THAT(IsTrue(State.GetDirection(EVA_ComboDirectionSpace::Camera) == Camera && State.GetDirection(EVA_ComboDirectionSpace::Target) == Target
								   && State.IsValidData() && (State.Directions & ~FVA_ComboInputState::DirectionsMask) == 0,
				FString::Printf(TEXT("camera %s, target %s"), *UEnum::GetValueAsString(Camera), *UEnum::GetValueAsString(Target))));
		}
	}

	State.SetDirections(EVA_ComboInputDirection::Any, EVA_ComboInputDirection::Any);
	ASSERT_THAT(AreEqual(0, static_cast<int32>(State.Directions), TEXT("Any is stored as Neutral")));

	for (const uint8 Bad : {uint8(5), uint8(6 << 3), uint8(1 << 6), uint8(1 << 7)})
	{
		FVA_ComboInputState Invalid;
		Invalid.Directions = Bad;
		ASSERT_THAT(IsFalse(Invalid.IsValidData(), FString::Printf(TEXT("directions %u"), Bad)));
	}
}

// The asset numbers its modifier actions in node and rule order, up to 8, and a rule with a later one never passes. A rule passes when the
// state has its direction in the rule's space and the bit of its modifier.
TEST_METHOD(Passes)
{
	UVA_GraphAsset* Graph = CopyGraph(TEXT("CG_VA_Basic"));
	ASSERT_THAT(IsNotNull(Graph));
	ASSERT_THAT(IsFalse(Graph->HasInputConditions(), TEXT("CG_VA_Basic has no input conditions")));
	const int32 A = FindNode(*Graph, TEXT("A"));
	const int32 B = FindNode(*Graph, TEXT("B"));

	// Rule i of A holds modifier i, ahead of A's own rule
	TArray<UInputAction*> Modifiers;
	for (int32 Index = 0; Index <= UVA_GraphAsset::MaxModifierActions; ++Index)
	{
		Modifiers.Add(NewObject<UInputAction>(GetTransientPackage()));
	}
	for (int32 Index = Modifiers.Num() - 1; Index >= 0; --Index)
	{
		FVA_NodeTransitionRule Held;
		Held.ModifierAction = Modifiers[Index];
		InsertRule(*Graph, A, Held, B);
	}
	const UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(Graph->GetNodeInfo(A));
	ASSERT_THAT(IsTrue(Graph->HasInputConditions()));
	ASSERT_THAT(AreEqual(UVA_GraphAsset::MaxModifierActions, Graph->GetModifierActions().Num(), TEXT("8 modifier actions get a bit")));
	for (int32 Index = 0; Index < Modifiers.Num(); ++Index)
	{
		ASSERT_THAT(AreEqual(Index < UVA_GraphAsset::MaxModifierActions ? Index : INDEX_NONE, Graph->GetModifierIndex(Modifiers[Index])));
	}

	FVA_NodeTransitionRule Rule = InfoA->Transitions[2];
	FVA_ComboInputState State;
	ASSERT_THAT(IsFalse(VA_ComboInputConditions::Passes(Rule, Graph, State), TEXT("not held")));
	State.HeldModifiers = 1 << 2;
	ASSERT_THAT(IsTrue(VA_ComboInputConditions::Passes(Rule, Graph, State), TEXT("held")));
	ASSERT_THAT(IsFalse(VA_ComboInputConditions::Passes(Rule, nullptr, State), TEXT("without the asset")));
	State.HeldModifiers = 0xFF & ~(1 << 2);
	ASSERT_THAT(IsFalse(VA_ComboInputConditions::Passes(Rule, Graph, State), TEXT("only the other modifiers held")));
	State.HeldModifiers = 0xFF;
	ASSERT_THAT(IsFalse(
		VA_ComboInputConditions::Passes(InfoA->Transitions[UVA_GraphAsset::MaxModifierActions], Graph, State), TEXT("the ninth modifier action has no bit")));

	Rule.Direction = EVA_ComboInputDirection::Back;
	Rule.DirectionSpace = EVA_ComboDirectionSpace::Target;
	State.SetDirections(EVA_ComboInputDirection::Forward, EVA_ComboInputDirection::Back);
	ASSERT_THAT(IsTrue(VA_ComboInputConditions::Passes(Rule, Graph, State), TEXT("Back relative to the target, with the modifier held")));
	Rule.DirectionSpace = EVA_ComboDirectionSpace::Camera;
	ASSERT_THAT(IsFalse(VA_ComboInputConditions::Passes(Rule, Graph, State), TEXT("relative to the camera the input is Forward")));

	Rule.ModifierAction = nullptr;
	Rule.Direction = EVA_ComboInputDirection::Neutral;
	State.SetDirections(EVA_ComboInputDirection::Neutral, EVA_ComboInputDirection::Neutral);
	ASSERT_THAT(IsTrue(VA_ComboInputConditions::Passes(Rule, Graph, State), TEXT("Neutral without movement input")));
	ASSERT_THAT(IsFalse(VA_ComboInputConditions::HasInputConditions(FVA_NodeTransitionRule()), TEXT("a default rule has none")));
}
}
;

TEST_CLASS_WITH_FLAGS(InputConditionComponent, "VA.ComboSequencer.Unit", ComboTestFlags)
{
	FTestWorld World;
	AVA_ComboTestCharacter* Owner = nullptr;
	AVA_ComboTestCharacter* Target = nullptr;
	UVA_ComboComponent* Combo = nullptr;

	BEFORE_EACH()
	{
		Owner = &World.SpawnCharacter(FVector::ZeroVector);
		Target = &World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
		Combo = Owner->GetComboComponent();
		Combo->SetCurrentTarget(Target);
	}

	// Drops this frame's and the last frame's movement input
	void ClearMovementInput() const
	{
		Owner->ConsumeMovementInputVector();
		Owner->ConsumeMovementInputVector();
	}

	// CG_VA_Event's A: [1 the event with Back to A, 2 the event to B]. The camera looks along +Y and the target is at +X, so movement input
	// along -Y is Back relative to the camera and Left relative to the target. The event samples the input, and the next step carries both.
	TEST_METHOD(DirectionWithEvent)
	{
		UVA_GraphAsset* Event = CopyGraph(TEXT("CG_VA_Event"));
		ASSERT_THAT(IsNotNull(Event));
		const int32 A = FindNode(*Event, TEXT("A"));
		const int32 B = FindNode(*Event, TEXT("B"));
		UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(Event->GetNodeInfo(A));
		ASSERT_THAT(IsTrue(InfoA && InfoA->Transitions.Num() == 1 && InfoA->Transitions[0].GameplayEvent.IsValid(), TEXT("A waits for an event")));
		FVA_NodeTransitionRule Back = InfoA->Transitions[0];
		Back.Direction = EVA_ComboInputDirection::Back;
		InsertRule(*Event, A, Back, A);
		Combo->AddComboAsset(Event);

		PossessAsPlayer(*Owner).SetControlRotation(FRotator(0.0, 90.0, 0.0));
		UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);
		const auto Direction = [&Executor](int32 StepIndex, EVA_ComboDirectionSpace Space)
		{
			return Executor.ExecutedSteps[StepIndex].Data.Input.GetDirection(Space);
		};

		ASSERT_THAT(IsTrue(Combo->TryStartGraph(Event)));
		Owner->AddMovementInput(FVector(0.0, -1.0, 0.0));
		Combo->SendComboEvent(VA_ComboSequencerTestTags::Event_Hit);
		ClearMovementInput();
		Executor.Finish(false);
		ASSERT_THAT(AreEqual(2, Executor.ExecutedSteps.Num()));
		ASSERT_THAT(AreEqual(A, static_cast<int32>(Executor.ExecutedSteps[1].Data.CurrentNodeIndex), TEXT("the input at the event takes the Back rule")));
		ASSERT_THAT(IsTrue(Direction(1, EVA_ComboDirectionSpace::Camera) == EVA_ComboInputDirection::Back
							   && Direction(1, EVA_ComboDirectionSpace::Target) == EVA_ComboInputDirection::Left,
			TEXT("the step carries Back relative to the camera and Left relative to the target")));

		// Relative to the target the same input is Left, so rule 2 takes B
		InfoA->Transitions[0].DirectionSpace = EVA_ComboDirectionSpace::Target;
		Owner->AddMovementInput(FVector(0.0, -1.0, 0.0));
		Combo->SendComboEvent(VA_ComboSequencerTestTags::Event_Hit);
		ClearMovementInput();
		Executor.Finish(false);
		ASSERT_THAT(AreEqual(3, Executor.ExecutedSteps.Num()));
		ASSERT_THAT(AreEqual(B, static_cast<int32>(Executor.ExecutedSteps[2].Data.CurrentNodeIndex), TEXT("the target space rule fails")));
		Executor.Finish(false);
		ASSERT_THAT(IsFalse(Combo->IsGraphRunning()));

		// Along -X the input is Back relative to the target and Right relative to the camera
		ASSERT_THAT(IsTrue(Combo->TryStartGraph(Event)));
		Owner->AddMovementInput(FVector(-1.0, 0.0, 0.0));
		Combo->SendComboEvent(VA_ComboSequencerTestTags::Event_Hit);
		ClearMovementInput();
		Executor.Finish(false);
		ASSERT_THAT(AreEqual(5, Executor.ExecutedSteps.Num()));
		ASSERT_THAT(AreEqual(A, static_cast<int32>(Executor.ExecutedSteps[4].Data.CurrentNodeIndex), TEXT("Back relative to the target")));
		ASSERT_THAT(IsTrue(Direction(4, EVA_ComboDirectionSpace::Camera) == EVA_ComboInputDirection::Right
							   && Direction(4, EVA_ComboDirectionSpace::Target) == EVA_ComboInputDirection::Back,
			TEXT("the step carries both directions")));
		Combo->StopGraph();

		// Without movement input both spaces are Neutral
		ASSERT_THAT(IsTrue(Combo->TryStartGraph(Event)));
		Combo->SendComboEvent(VA_ComboSequencerTestTags::Event_Hit);
		Executor.Finish(false);
		ASSERT_THAT(AreEqual(7, Executor.ExecutedSteps.Num()));
		ASSERT_THAT(AreEqual(B, static_cast<int32>(Executor.ExecutedSteps[6].Data.CurrentNodeIndex)));
		ASSERT_THAT(IsTrue(Executor.ExecutedSteps[6].Data.Input == FVA_ComboInputState(), TEXT("the step carries zero bits")));
		Combo->StopGraph();
	}
};
} // namespace VA_ComboUnitInputConditionTests
