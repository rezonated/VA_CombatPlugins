// Copyright (c) 2026 Vanan Andreas.

#include "ActorComponents/VA_ComboComponent.h"
#include "CQTest.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_GraphValidation.h"
#include "Payloads/VA_ComboPayload_AddLooseTag.h"
#include "Payloads/VA_ComboPayload_SendComboEvent.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestPayload.h"
#include "VA_ComboTestWorld.h"

namespace VA_ComboUnitPayloadTests
{
	using namespace VA_ComboTests;

	constexpr EAutomationTestFlags ComboTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	template <typename PayloadType> PayloadType& AddPayload(UVA_GraphAsset& Graph, const TCHAR* NodeName)
	{
		UVA_GraphNodeInfo* NodeInfo = CastChecked<UVA_GraphNodeInfo>(Graph.GetNodeInfo(FindNode(Graph, NodeName)));
		PayloadType* Payload = NewObject<PayloadType>(NodeInfo);
		NodeInfo->Payloads.Add(Payload);
		return *Payload;
	}

	void AddTestPayload(UVA_GraphAsset& Graph, const TCHAR* NodeName, FName Label, EVA_ComboPayloadNetMode NetMode,
		EVA_ComboPayloadTrigger Trigger = EVA_ComboPayloadTrigger::NodeStart)
	{
		UVA_ComboTestPayload& Payload = AddPayload<UVA_ComboTestPayload>(Graph, NodeName);
		Payload.Label = Label;
		Payload.NetMode = NetMode;
		Payload.Trigger = Trigger;
	}

	// The targets of Label's runs, in order
	TArray<const AActor*> GetRunTargets(FName Label)
	{
		TArray<const AActor*> Targets;
		for (const UVA_ComboTestPayload::FRun& Run : UVA_ComboTestPayload::GetRuns())
		{
			if (Run.Label == Label)
			{
				Targets.Add(Run.Target.Get());
			}
		}
		return Targets;
	}

	TEST_CLASS_WITH_FLAGS(Payload, "VA.ComboSequencer.Unit", ComboTestFlags)
	{
		FTestWorld World;
		AVA_ComboTestCharacter* Owner = nullptr;
		UVA_ComboComponent* Combo = nullptr;
		UVA_GraphAsset* Auto = nullptr;
		int32 Start = INDEX_NONE;
		int32 A = INDEX_NONE;

		BEFORE_EACH()
		{
			Owner = &World.SpawnCharacter(FVector::ZeroVector);
			Combo = Owner->GetComboComponent();
			UVA_ComboTestPayload::GetRuns().Reset();

			// A copy, so payloads added here stay out of the generated asset
			Auto = CopyGraph(TEXT("CG_VA_Auto"));
			if (Auto)
			{
				Start = FindNodeOfType(*Auto, EVA_GraphNodeType::StartNode);
				A = FindNode(*Auto, TEXT("A"));
			}
		}

		// A player on the server is the authority driver: both kinds run once when the node starts
		TEST_METHOD(RunsWhenTheNodeStarts)
		{
			ASSERT_THAT(IsNotNull(Auto));
			AddTestPayload(*Auto, TEXT("A"), TEXT("Server"), EVA_ComboPayloadNetMode::ServerOnly);
			AddTestPayload(*Auto, TEXT("A"), TEXT("Predicted"), EVA_ComboPayloadNetMode::Predicted);
			PossessAsPlayer(*Owner);

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Auto)));
			ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("Server"))));
			ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("Predicted"))));
			const UVA_ComboTestPayload::FRun& Run = UVA_ComboTestPayload::GetRuns()[0];
			ASSERT_THAT(AreEqual(A, Run.NodeIndex));
			ASSERT_THAT(IsTrue(Run.Role == EVA_ComboPayloadRole::Authority));
		}

		TEST_METHOD(OwningClientRunsPredictedOnly)
		{
			ASSERT_THAT(IsNotNull(Auto));
			AddTestPayload(*Auto, TEXT("A"), TEXT("Server"), EVA_ComboPayloadNetMode::ServerOnly);
			AddTestPayload(*Auto, TEXT("A"), TEXT("Predicted"), EVA_ComboPayloadNetMode::Predicted);

			Combo->RunNodePayloads(MakeStep(Auto, Start, A, 0), EVA_ComboPayloadRole::OwningClient);
			ASSERT_THAT(AreEqual(0, UVA_ComboTestPayload::CountRuns(TEXT("Server"))));
			ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("Predicted"))));
			ASSERT_THAT(IsTrue(UVA_ComboTestPayload::GetRuns()[0].Role == EVA_ComboPayloadRole::OwningClient));
		}

		// An entry whose class did not load is null. It is skipped, and validation names it.
		TEST_METHOD(EmptyEntrySkipped)
		{
			ASSERT_THAT(IsNotNull(Auto));
			CastChecked<UVA_GraphNodeInfo>(Auto->GetNodeInfo(A))->Payloads.Add(nullptr);
			AddTestPayload(*Auto, TEXT("A"), TEXT("After"), EVA_ComboPayloadNetMode::Predicted);

			Combo->RunNodePayloads(MakeStep(Auto, Start, A, 0), EVA_ComboPayloadRole::Authority);
			ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("After"))));

			TArray<FVA_GraphIssue> Issues;
			VA_GraphValidation::Validate(*Auto, Issues);
			ASSERT_THAT(IsTrue(Issues.ContainsByPredicate(
				[this](const FVA_GraphIssue& Issue) { return Issue.NodeIndex == A && Issue.Message.ToString().StartsWith(TEXT("Payload 1 is empty")); })));
		}

		// The rule that led to the node gives the charge level and hold time: tap, 0.5 s and 1.0 s on CG_VA_Charge's A
		TEST_METHOD(ContextChargeLevel)
		{
			UVA_GraphAsset* Charge = CopyGraph(TEXT("CG_VA_Charge"));
			ASSERT_THAT(IsNotNull(Charge));
			const int32 ChargeA = FindNode(*Charge, TEXT("A"));
			const TCHAR* Targets[] = {TEXT("B"), TEXT("C"), TEXT("D")};
			for (const TCHAR* Target : Targets)
			{
				AddTestPayload(*Charge, Target, Target, EVA_ComboPayloadNetMode::Predicted);
			}

			for (int32 Rule = 0; Rule < 3; ++Rule)
			{
				Combo->RunNodePayloads(MakeStep(Charge, ChargeA, FindNode(*Charge, Targets[Rule]), Rule), EVA_ComboPayloadRole::Authority);
			}

			const TArray<UVA_ComboTestPayload::FRun>& Runs = UVA_ComboTestPayload::GetRuns();
			ASSERT_THAT(AreEqual(3, Runs.Num()));
			ASSERT_THAT(IsTrue(Runs[0].ChargeLevel == 0 && Runs[0].RuleHoldTime == 0.f, TEXT("the tap")));
			ASSERT_THAT(IsTrue(Runs[1].ChargeLevel == 1 && FMath::IsNearlyEqual(Runs[1].RuleHoldTime, 0.5f), TEXT("the 0.5 s level")));
			ASSERT_THAT(IsTrue(Runs[2].ChargeLevel == 2 && FMath::IsNearlyEqual(Runs[2].RuleHoldTime, 1.f), TEXT("the 1.0 s level")));
		}

		TEST_METHOD(SendComboEventPayload)
		{
			ASSERT_THAT(IsNotNull(Auto));
			AddPayload<UVA_ComboPayload_SendComboEvent>(*Auto, TEXT("A")).EventTag = VA_ComboSequencerTestTags::Event_Confirm;
			int32 NumSent = 0;
			const FDelegateHandle Handle =
				Combo->OnComboEventSent.AddLambda([&NumSent](FGameplayTag Tag) { NumSent += Tag == VA_ComboSequencerTestTags::Event_Confirm ? 1 : 0; });

			Combo->RunNodePayloads(MakeStep(Auto, Start, A, 0), EVA_ComboPayloadRole::Authority);
			Combo->OnComboEventSent.Remove(Handle);
			ASSERT_THAT(AreEqual(1, NumSent));
		}

		TEST_METHOD(AddLooseTagForSeconds)
		{
			ASSERT_THAT(IsNotNull(Auto));
			UVA_ComboPayload_AddLooseTag& Payload = AddPayload<UVA_ComboPayload_AddLooseTag>(*Auto, TEXT("A"));
			Payload.Tag = VA_ComboSequencerTestTags::State_Allowed;
			Payload.Seconds = 0.5f;

			Combo->RunNodePayloads(MakeStep(Auto, Start, A, 0), EVA_ComboPayloadRole::Authority);
			ASSERT_THAT(IsTrue(Combo->HasOwnerTag(VA_ComboSequencerTestTags::State_Allowed), TEXT("added at once")));
			World.Tick(0.6f);
			ASSERT_THAT(IsFalse(Combo->HasOwnerTag(VA_ComboSequencerTestTags::State_Allowed), TEXT("removed after 0.5 s")));
		}

		// The server copy of a remote player's pawn: B's server-only payload waits until the server sees Confirm. In a second run the claim
		// expires, the combo is cancelled and the payload never runs. Without a connection the grace window is one net update interval, 0.25 s.
		TEST_METHOD(ServerPayloadsWaitForTheEvent)
		{
			UVA_GraphAsset* Confirm = CopyGraph(TEXT("CG_VA_Confirm"));
			ASSERT_THAT(IsNotNull(Confirm));
			const int32 ConfirmStart = FindNodeOfType(*Confirm, EVA_GraphNodeType::StartNode);
			const int32 ConfirmA = FindNode(*Confirm, TEXT("A"));
			const int32 ConfirmB = FindNode(*Confirm, TEXT("B"));
			AddTestPayload(*Confirm, TEXT("B"), TEXT("Server"), EVA_ComboPayloadNetMode::ServerOnly);
			AddTestPayload(*Confirm, TEXT("B"), TEXT("Predicted"), EVA_ComboPayloadNetMode::Predicted);
			Combo->AddComboAsset(Confirm);
			Combo->bValidateStepTiming = false;
			Owner->SetNetUpdateFrequency(4.f);
			PossessAsRemotePlayer(*Owner);
			ASSERT_THAT(IsFalse(Combo->IsDriver()));

			const auto PlayRun = [this, Confirm, ConfirmStart, ConfirmA, ConfirmB](uint8 FirstStepId)
			{
				const FVA_ComboStep StepA = MakeStep(Confirm, ConfirmStart, ConfirmA, 0, nullptr, FirstStepId);
				const FVA_ComboStep StepB = MakeStep(Confirm, ConfirmA, ConfirmB, 0, nullptr, static_cast<uint8>(FirstStepId + 1));
				const bool bValid = Combo->ValidateStep(StepA);
				Combo->AcceptStep(StepA);
				Combo->AcceptStep(StepB);
				Combo->RunNodePayloads(StepB, EVA_ComboPayloadRole::Authority);
				return bValid;
			};

			ASSERT_THAT(IsTrue(PlayRun(0)));
			ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("Predicted")), TEXT("predicted payloads run at once")));
			ASSERT_THAT(AreEqual(0, UVA_ComboTestPayload::CountRuns(TEXT("Server")), TEXT("the server payload waits")));
			Combo->SendComboEvent(VA_ComboSequencerTestTags::Event_Confirm);
			ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("Server")), TEXT("the event settles the claim")));

			UVA_ComboTestPayload::GetRuns().Reset();
			TestRunner->AddExpectedMessagePlain(TEXT("was not raised on the server"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			Combo->CancelCombo();
			ASSERT_THAT(IsTrue(PlayRun(2)));
			World.Tick(0.3f);
			World.Tick(0.1f);
			ASSERT_THAT(AreEqual(0, UVA_ComboTestPayload::CountRuns(TEXT("Server")), TEXT("an expired claim drops the payload")));
			ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("Predicted"))));
		}

		// A Hit payload runs for each reported hit with the hit actor as its target, and not when its node starts. A stopped combo reports no hits.
		TEST_METHOD(HitPayloadsRunForEachHit)
		{
			ASSERT_THAT(IsNotNull(Auto));
			AddTestPayload(*Auto, TEXT("A"), TEXT("Start"), EVA_ComboPayloadNetMode::ServerOnly);
			AddTestPayload(*Auto, TEXT("A"), TEXT("Hit"), EVA_ComboPayloadNetMode::ServerOnly, EVA_ComboPayloadTrigger::Hit);
			AActor* First = &World.SpawnCharacter(FVector(300.f, 0.f, 0.f));
			AActor* Second = &World.SpawnCharacter(FVector(0.f, 300.f, 0.f));
			PossessAsPlayer(*Owner);

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Auto)));
			ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("Start"))));
			ASSERT_THAT(AreEqual(0, UVA_ComboTestPayload::CountRuns(TEXT("Hit")), TEXT("a Hit payload does not run when the node starts")));

			Combo->ReportHit(First);
			Combo->ReportHit(Second);
			ASSERT_THAT(IsTrue(GetRunTargets(TEXT("Hit")) == TArray<const AActor*>{First, Second}));
			ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("Start"))));
			ASSERT_THAT(IsTrue(
				UVA_ComboTestPayload::GetRuns().Last().NodeIndex == A && UVA_ComboTestPayload::GetRuns().Last().Role == EVA_ComboPayloadRole::Authority));

			Combo->StopGraph();
			ASSERT_THAT(AreEqual(INDEX_NONE, Combo->GetHitStepId()));
			Combo->ReportHit(First);
			ASSERT_THAT(AreEqual(2, UVA_ComboTestPayload::CountRuns(TEXT("Hit")), TEXT("a stopped combo reports no hits")));
		}

		// A Hit payload's context holds the hit. Two hits on one actor with different Item values, such as two crowd members of one actor, both
		// run. An actor-only hit names the actor.
		TEST_METHOD(HitPayloadsSeeTheHitResult)
		{
			ASSERT_THAT(IsNotNull(Auto));
			AddTestPayload(*Auto, TEXT("A"), TEXT("Hit"), EVA_ComboPayloadNetMode::ServerOnly, EVA_ComboPayloadTrigger::Hit);
			AActor* Crowd = &World.SpawnCharacter(FVector(300.f, 0.f, 0.f));
			PossessAsPlayer(*Owner);
			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Auto)));

			FHitResult First(Crowd, nullptr, FVector(300.0, 10.0, 0.0), FVector::XAxisVector);
			First.Item = 1;
			FHitResult Second = First;
			Second.Item = 2;
			Combo->ReportHit(First);
			Combo->ReportHit(Second);
			Combo->ReportHit(Crowd);

			const TArray<UVA_ComboTestPayload::FRun>& Runs = UVA_ComboTestPayload::GetRuns();
			ASSERT_THAT(AreEqual(3, UVA_ComboTestPayload::CountRuns(TEXT("Hit"))));
			ASSERT_THAT(AreEqual(1, Runs[0].HitResult.Item));
			ASSERT_THAT(AreEqual(2, Runs[1].HitResult.Item));
			ASSERT_THAT(IsTrue(Runs[0].Target.Get() == Crowd && Runs[1].Target.Get() == Crowd));
			ASSERT_THAT(IsTrue(Runs[0].HitResult.ImpactPoint.Equals(FVector(300.0, 10.0, 0.0))));
			ASSERT_THAT(IsTrue(Runs[2].HitResult.GetActor() == Crowd, TEXT("an actor-only hit names the actor")));
		}

		// A trace window of A that ends after B started still hits for A. Only the current node and the one before it take hits.
		TEST_METHOD(HitOfThePreviousNode)
		{
			ASSERT_THAT(IsNotNull(Auto));
			const int32 B = FindNode(*Auto, TEXT("B"));
			AddTestPayload(*Auto, TEXT("A"), TEXT("HitA"), EVA_ComboPayloadNetMode::Predicted, EVA_ComboPayloadTrigger::Hit);
			AddTestPayload(*Auto, TEXT("B"), TEXT("HitB"), EVA_ComboPayloadNetMode::Predicted, EVA_ComboPayloadTrigger::Hit);
			AActor* Target = &World.SpawnCharacter(FVector(300.f, 0.f, 0.f));

			Combo->RunNodePayloads(MakeStep(Auto, Start, A, 0, nullptr, 10), EVA_ComboPayloadRole::Authority);
			const int32 StepA = Combo->GetHitStepId();
			ASSERT_THAT(AreEqual(10, StepA));
			Combo->RunNodePayloads(MakeStep(Auto, A, B, 0, nullptr, 11), EVA_ComboPayloadRole::Authority);
			Combo->ReportHitForStep(Target, StepA);
			Combo->ReportHit(Target);
			ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("HitA")), TEXT("the previous node's hit")));
			ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("HitB")), TEXT("the current node's hit")));
			ASSERT_THAT(IsTrue(GetRunTargets(TEXT("HitA")) == TArray<const AActor*>{Target}));

			Combo->RunNodePayloads(MakeStep(Auto, B, A, 0, nullptr, 12), EVA_ComboPayloadRole::Authority);
			Combo->ReportHitForStep(Target, StepA);
			ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("HitA")), TEXT("a node two steps back takes no hits")));
		}

		// The server copy of a remote player's pawn: B's server-only Hit payload waits until the server sees Confirm, as its NodeStart payloads do,
		// and runs with the hit actor. In a second run the claim expires and cancels the combo. Its waiting hit never runs and later hits run nothing.
		TEST_METHOD(ServerHitPayloadsWaitForTheEvent)
		{
			UVA_GraphAsset* Confirm = CopyGraph(TEXT("CG_VA_Confirm"));
			ASSERT_THAT(IsNotNull(Confirm));
			const int32 ConfirmStart = FindNodeOfType(*Confirm, EVA_GraphNodeType::StartNode);
			const int32 ConfirmA = FindNode(*Confirm, TEXT("A"));
			const int32 ConfirmB = FindNode(*Confirm, TEXT("B"));
			AddTestPayload(*Confirm, TEXT("B"), TEXT("Server"), EVA_ComboPayloadNetMode::ServerOnly, EVA_ComboPayloadTrigger::Hit);
			AddTestPayload(*Confirm, TEXT("B"), TEXT("Predicted"), EVA_ComboPayloadNetMode::Predicted, EVA_ComboPayloadTrigger::Hit);
			Combo->AddComboAsset(Confirm);
			Combo->bValidateStepTiming = false;
			Owner->SetNetUpdateFrequency(4.f);
			PossessAsRemotePlayer(*Owner);
			AActor* Target = &World.SpawnCharacter(FVector(300.f, 0.f, 0.f));

			const auto PlayRun = [this, Confirm, ConfirmStart, ConfirmA, ConfirmB](uint8 FirstStepId)
			{
				const FVA_ComboStep StepA = MakeStep(Confirm, ConfirmStart, ConfirmA, 0, nullptr, FirstStepId);
				const FVA_ComboStep StepB = MakeStep(Confirm, ConfirmA, ConfirmB, 0, nullptr, static_cast<uint8>(FirstStepId + 1));
				Combo->AcceptStep(StepA);
				Combo->RunNodePayloads(StepA, EVA_ComboPayloadRole::Authority);
				Combo->AcceptStep(StepB);
				Combo->RunNodePayloads(StepB, EVA_ComboPayloadRole::Authority);
			};

			PlayRun(0);
			Combo->ReportHit(Target);
			ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("Predicted")), TEXT("predicted Hit payloads run at once")));
			ASSERT_THAT(AreEqual(0, UVA_ComboTestPayload::CountRuns(TEXT("Server")), TEXT("the server Hit payload waits")));
			Combo->SendComboEvent(VA_ComboSequencerTestTags::Event_Confirm);
			ASSERT_THAT(IsTrue(GetRunTargets(TEXT("Server")) == TArray<const AActor*>{Target}, TEXT("the event settles the claim")));

			UVA_ComboTestPayload::GetRuns().Reset();
			TestRunner->AddExpectedMessagePlain(TEXT("was not raised on the server"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			Combo->CancelCombo();
			PlayRun(2);
			Combo->ReportHit(Target);
			World.Tick(0.3f);
			World.Tick(0.1f);
			Combo->ReportHit(Target);
			ASSERT_THAT(AreEqual(0, UVA_ComboTestPayload::CountRuns(TEXT("Server")), TEXT("an expired claim drops the waiting hit")));
			ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("Predicted")), TEXT("the cancelled combo reports no more hits")));
		}
	};
} // namespace VA_ComboUnitPayloadTests
