// Copyright (c) 2026 Vanan Andreas.

#include "ActorComponents/VA_ComboComponent.h"
#include "CQTest.h"
#include "Graph/VA_GraphAsset.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestWorld.h"
#include "VisualLogger/VisualLogger.h"

namespace VA_ComboUnitDebugTests
{
	using namespace VA_ComboTests;

	constexpr EAutomationTestFlags ComboTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// The state the VA_Combo gameplay debugger category shows
	TEST_CLASS_WITH_FLAGS(Debug, "VA.ComboSequencer.Unit", ComboTestFlags)
	{
		FTestWorld World;

		// A player's own pawn shows its run and no server part
		TEST_METHOD(DriverState)
		{
			AVA_ComboTestCharacter& Owner = World.SpawnCharacter(FVector::ZeroVector);
			PossessAsPlayer(Owner);
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsTrue(Basic && Owner.GetComboComponent()->TryStartGraph(Basic)));

			FVA_ComboDebugState State;
			Owner.GetComboComponent()->GetDebugState(State);
			ASSERT_THAT(IsTrue(State.bDriver && State.bAuthority));
			ASSERT_THAT(AreEqual(FString(TEXT("CG_VA_Basic")), State.Graph));
			ASSERT_THAT(AreEqual(FString(TEXT("A")), State.Node));
			ASSERT_THAT(AreEqual(FString(TEXT("none")), State.PendingTrigger));
			ASSERT_THAT(IsTrue(State.Executor.StartsWith(TEXT("VA_ComboExecutor")), State.Executor));
			ASSERT_THAT(IsTrue(State.ServerNode.IsEmpty() && State.Claims.IsEmpty(), TEXT("no server part on a driver")));
		}

		// The server copy of a remote player's pawn shows the server's node, the open event claim of B and the last reject reason. Without a
		// connection the grace window is one net update interval, 0.25 s.
		TEST_METHOD(ServerState)
		{
			AVA_ComboTestCharacter& Owner = World.SpawnCharacter(FVector::ZeroVector);
			UVA_ComboComponent* Combo = Owner.GetComboComponent();
			UVA_GraphAsset* Confirm = CopyGraph(TEXT("CG_VA_Confirm"));
			UVA_GraphAsset* Hop = LoadGraph(TEXT("CG_VA_Hop"));
			ASSERT_THAT(IsTrue(Confirm && Hop));
			Combo->AddComboAsset(Confirm);
			Combo->bValidateStepTiming = false;
			Owner.SetNetUpdateFrequency(4.f);
			PossessAsRemotePlayer(Owner);

			const int32 Start = FindNodeOfType(*Confirm, EVA_GraphNodeType::StartNode);
			const int32 A = FindNode(*Confirm, TEXT("A"));
			const int32 B = FindNode(*Confirm, TEXT("B"));
			Combo->AcceptStep(MakeStep(Confirm, Start, A, 0, nullptr, 0));
			Combo->AcceptStep(MakeStep(Confirm, A, B, 0, nullptr, 1));
			Combo->Server_ExecuteStep(MakeStep(Hop, FindNodeOfType(*Hop, EVA_GraphNodeType::StartNode), FindNode(*Hop, TEXT("A")), 0, nullptr, 2));

			FVA_ComboDebugState State;
			Combo->GetDebugState(State);
			ASSERT_THAT(IsTrue(State.bAuthority && !State.bDriver));
			ASSERT_THAT(AreEqual(FString(TEXT("B")), State.ServerNode));
			ASSERT_THAT(AreEqual(FString(TEXT("A")), State.ServerPreviousNode));
			ASSERT_THAT(AreEqual(1, State.Claims.Num(), TEXT("B's event is not seen yet")));
			ASSERT_THAT(IsTrue(State.Claims[0].StartsWith(TEXT("VA_ComboSequencer.Test.Event.Confirm")), State.Claims[0]));
			ASSERT_THAT(AreEqual(FString(TEXT("asset not registered on this component")), State.LastRejectReason));
			ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(State.GraceWindow, 0.25), TEXT("grace window")));
		}

		// The server copy of a remote player's pawn logs its accepted steps, the event claim, the reject and the settle to the visual logger
		TEST_METHOD(VisualLogEntries)
		{
			struct FCapture : public FVisualLogDevice
			{
				TArray<FString> Lines;

				virtual void Serialize(const UObject*, const FName&, const FName&, const FName&, const FVisualLogEntry& Entry) override
				{
					for (const FVisualLogLine& Line : Entry.LogLines)
					{
						Lines.Add(Line.Line);
					}
				}
			};
			FCapture Capture;
			FVisualLogger& Logger = FVisualLogger::Get();
			const bool bWasRecording = FVisualLogger::IsRecording();
			Logger.AddDevice(&Capture);
			Logger.SetIsRecording(true);

			AVA_ComboTestCharacter& Owner = World.SpawnCharacter(FVector::ZeroVector);
			UVA_ComboComponent* Combo = Owner.GetComboComponent();
			UVA_GraphAsset* Confirm = CopyGraph(TEXT("CG_VA_Confirm"));
			UVA_GraphAsset* Hop = LoadGraph(TEXT("CG_VA_Hop"));
			if (Confirm && Hop)
			{
				Combo->AddComboAsset(Confirm);
				Combo->bValidateStepTiming = false;
				PossessAsRemotePlayer(Owner);
				const int32 Start = FindNodeOfType(*Confirm, EVA_GraphNodeType::StartNode);
				const int32 A = FindNode(*Confirm, TEXT("A"));
				const int32 B = FindNode(*Confirm, TEXT("B"));
				Combo->AcceptStep(MakeStep(Confirm, Start, A, 0, nullptr, 0));
				Combo->AcceptStep(MakeStep(Confirm, A, B, 0, nullptr, 1));
				Combo->Server_ExecuteStep(MakeStep(Hop, FindNodeOfType(*Hop, EVA_GraphNodeType::StartNode), FindNode(*Hop, TEXT("A")), 0, nullptr, 2));
				Combo->SendComboEvent(VA_ComboSequencerTestTags::Event_Confirm);
			}
			Logger.Flush();
			Logger.SetIsRecording(bWasRecording);
			Logger.RemoveDevice(&Capture);
			ASSERT_THAT(IsTrue(Confirm && Hop));

			const FString All = FString::Join(Capture.Lines, TEXT("\n"));
			const TCHAR* Expected[] = {
				TEXT("Server accepted step 0"),
				TEXT("Server accepted step 1"),
				TEXT("A to B"),
				TEXT("Event claim opened for VA_ComboSequencer.Test.Event.Confirm"),
				TEXT("Server rejected step 2"),
				TEXT("asset not registered on this component"),
				TEXT("Event VA_ComboSequencer.Test.Event.Confirm settled the claim of step 1"),
			};
			for (const TCHAR* Text : Expected)
			{
				ASSERT_THAT(IsTrue(All.Contains(Text), FString::Printf(TEXT("the log has \"%s\": %s"), Text, *All)));
			}
		}
	};
} // namespace VA_ComboUnitDebugTests
