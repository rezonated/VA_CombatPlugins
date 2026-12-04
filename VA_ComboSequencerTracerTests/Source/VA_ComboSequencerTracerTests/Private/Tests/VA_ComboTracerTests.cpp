// Copyright (c) 2026 Vanan Andreas.

#include "ActorComponents/VA_ComboComponent.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifies/VA_AnimNotify_ComboEvent.h"
#include "AnimationBlueprintLibrary.h"
#include "CQTest.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_GraphValidation.h"
#include "UObject/Package.h"
#include "VA_AnimNotifyState_TraceWindow.h"
#include "VA_ComboFrameData.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestPayload.h"
#include "VA_ComboTestWorld.h"
#include "VA_TracerComponent.h"

namespace VA_ComboTracerTests
{
	using namespace VA_ComboTests;

	constexpr EAutomationTestFlags ComboTracerTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
	const FName TraceTrack(TEXT("Trace"));

	// A transient copy of the generated montage AM_VA_Test_A with a VA Trace Window from Start to End seconds. Its sphere of 120 cm at the pelvis
	// reaches a character that stands 100 cm from the attacker for the whole window.
	UAnimMontage* MakeTraceMontage(float Start, float End, FGameplayTag WindowTag)
	{
		const UAnimMontage* Source = LoadMontage(TEXT("AM_VA_Test_A"));
		if (!Source)
		{
			return nullptr;
		}

		UPackage* Package = GetTransientPackage();
		UAnimMontage* Montage =
			DuplicateObject<UAnimMontage>(Source, Package, MakeUniqueObjectName(Package, UAnimMontage::StaticClass(), TEXT("AM_VA_TracerBridgeTest")));
		UAnimationBlueprintLibrary::AddAnimationNotifyTrack(Montage, TraceTrack);
		UVA_AnimNotifyState_TraceWindow* Window = Cast<UVA_AnimNotifyState_TraceWindow>(
			UAnimationBlueprintLibrary::AddAnimationNotifyStateEvent(Montage, TraceTrack, Start, End - Start, UVA_AnimNotifyState_TraceWindow::StaticClass()));
		if (!Window)
		{
			return nullptr;
		}
		Window->WindowTag = WindowTag;
		FVA_TraceShapeSettings& Shape = Window->Settings.Shapes.AddDefaulted_GetRef();
		Shape.Shape = EVA_TraceShape::Sphere;
		Shape.StartSocket = TEXT("pelvis");
		Shape.Radius = 120.f;
		return Montage;
	}

	UVA_GraphNodeInfo& GetNodeInfo(UVA_GraphAsset& Graph, const TCHAR* NodeName)
	{
		return *CastChecked<UVA_GraphNodeInfo>(Graph.GetNodeInfo(FindNode(Graph, NodeName)));
	}

	void AddTestPayload(UVA_GraphNodeInfo& NodeInfo, FName Label, EVA_ComboPayloadTrigger Trigger)
	{
		UVA_ComboTestPayload* Payload = NewObject<UVA_ComboTestPayload>(&NodeInfo);
		Payload->Label = Label;
		Payload->Trigger = Trigger;
		NodeInfo.Payloads.Add(Payload);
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

	// The height of a character's capsule center standing on the test floor
	constexpr double StandHeight = 90.0;

	// An attacker with a tracer on the test floor, and a character 100 cm in front of it that the trace montages reach
	TEST_CLASS_WITH_FLAGS(ComboTracerHits, "VA.ComboSequencerTracer.Unit", ComboTracerTestFlags)
	{
		FTestWorld World;
		AVA_ComboTestCharacter* Owner = nullptr;
		UVA_ComboComponent* Combo = nullptr;
		AActor* Target = nullptr;

		BEFORE_EACH()
		{
			UVA_ComboTestPayload::GetRuns().Reset();
			World.SpawnFloor();
			Owner = &World.SpawnCharacter(FVector(0.0, 0.0, StandHeight));
			Combo = Owner->GetComboComponent();
			UVA_TracerComponent* Tracer = NewObject<UVA_TracerComponent>(Owner, TEXT("Tracer"));
			Owner->AddInstanceComponent(Tracer);
			Tracer->RegisterComponent();
		}

		void SpawnTarget()
		{
			Target = &World.SpawnCharacter(FVector(100.0, 0.0, StandHeight));
		}

		// The window's hit runs the Hit payload of the node that plays the montage, with the hit actor, once per window
		TEST_METHOD(HitRunsTheHitPayloadsOfItsNode)
		{
			UVA_GraphAsset* Graph = CopyGraph(TEXT("CG_VA_Auto"));
			UAnimMontage* Montage = MakeTraceMontage(0.1f, 0.4f, FGameplayTag());
			ASSERT_THAT(IsTrue(Graph && Montage));
			UVA_GraphNodeInfo& A = GetNodeInfo(*Graph, TEXT("A"));
			A.Montage = Montage;
			AddTestPayload(A, TEXT("Hit"), EVA_ComboPayloadTrigger::Hit);
			SpawnTarget();
			PossessAsPlayer(*Owner);

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Graph)));
			World.Tick(0.6f);
			ASSERT_THAT(IsTrue(GetRunTargets(TEXT("Hit")) == TArray<const AActor*>{Target}));
			ASSERT_THAT(AreEqual(FindNode(*Graph, TEXT("A")), UVA_ComboTestPayload::GetRuns()[0].NodeIndex));
		}

		// CG_VA_Confirm's A leaves for B on the event Confirm. A trace window that raises Confirm takes the rule on its first hit, and without a
		// hit A ends and the combo stops.
		TEST_METHOD(FirstHitTakesTheEventRule)
		{
			UVA_GraphAsset* Graph = CopyGraph(TEXT("CG_VA_Confirm"));
			UAnimMontage* Montage = MakeTraceMontage(0.1f, 0.4f, VA_ComboSequencerTestTags::Event_Confirm);
			ASSERT_THAT(IsTrue(Graph && Montage));
			GetNodeInfo(*Graph, TEXT("A")).Montage = Montage;
			AddTestPayload(GetNodeInfo(*Graph, TEXT("B")), TEXT("B"), EVA_ComboPayloadTrigger::NodeStart);
			PossessAsPlayer(*Owner);

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Graph)));
			ASSERT_THAT(IsTrue(World.TickUntil([this]() { return !Combo->IsGraphRunning(); }, 3.f), TEXT("without a hit A ends and the combo stops")));
			ASSERT_THAT(AreEqual(0, UVA_ComboTestPayload::CountRuns(TEXT("B"))));

			SpawnTarget();
			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Graph)));
			World.Tick(0.3f);
			ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("B")), TEXT("the first hit raised Confirm and B started")));
		}

		// The server copy of a remote player's pawn plays A, whose window begins at 0.3 s. The player's step to B arrives at 0.1 s, before the
		// window begins on the server. The bridge sweeps the window ahead within the grace window, so A's hit runs its Hit payload and raises
		// Confirm, which settles the step's event check: the server keeps B instead of cancelling the combo.
		TEST_METHOD(ServerFinishesTheSwingARemoteStepLeaves)
		{
			UVA_GraphAsset* Graph = CopyGraph(TEXT("CG_VA_Confirm"));
			UAnimMontage* Montage = MakeTraceMontage(0.3f, 0.6f, VA_ComboSequencerTestTags::Event_Confirm);
			ASSERT_THAT(IsTrue(Graph && Montage));
			const int32 Start = FindNodeOfType(*Graph, EVA_GraphNodeType::StartNode);
			const int32 A = FindNode(*Graph, TEXT("A"));
			const int32 B = FindNode(*Graph, TEXT("B"));
			GetNodeInfo(*Graph, TEXT("A")).Montage = Montage;
			AddTestPayload(GetNodeInfo(*Graph, TEXT("A")), TEXT("HitA"), EVA_ComboPayloadTrigger::Hit);
			AddTestPayload(GetNodeInfo(*Graph, TEXT("B")), TEXT("B"), EVA_ComboPayloadTrigger::NodeStart);
			Combo->AddComboAsset(Graph);
			Combo->bValidateStepTiming = false;

			// Without a connection the grace window is one net update interval, 0.25 s
			Owner->SetNetUpdateFrequency(4.f);
			PossessAsRemotePlayer(*Owner);
			ASSERT_THAT(IsFalse(Combo->IsDriver()));
			SpawnTarget();
			int32 NumRejected = 0;
			Combo->OnServerStepRejected.AddLambda([&NumRejected](const FVA_ComboStep&, const TCHAR*) { ++NumRejected; });

			Combo->Server_ExecuteStep(MakeStep(Graph, Start, A, 0, nullptr, 0));
			World.Tick(0.1f);
			ASSERT_THAT(AreEqual(0, UVA_ComboTestPayload::CountRuns(TEXT("HitA")), TEXT("the window has not begun")));

			Combo->Server_ExecuteStep(MakeStep(Graph, A, B, 0, nullptr, 1));
			ASSERT_THAT(IsTrue(GetRunTargets(TEXT("HitA")) == TArray<const AActor*>{Target}, TEXT("the swing's hit counts for A")));
			ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("B"))));

			World.Tick(0.5f);
			ASSERT_THAT(AreEqual(0, NumRejected, TEXT("the hit settled the step's event check")));
			FVA_ComboDebugState State;
			Combo->GetDebugState(State);
			ASSERT_THAT(AreEqual(FString(TEXT("B")), State.ServerNode));
		}
	};

	TEST_CLASS_WITH_FLAGS(ComboTracerEditor, "VA.ComboSequencerTracer.Editor", ComboTracerTestFlags)
	{
		UVA_GraphAsset* Graph = nullptr;
		UAnimMontage* Montage = nullptr;

		BEFORE_EACH()
		{
			Graph = CopyGraph(TEXT("CG_VA_Confirm"));
			Montage = MakeTraceMontage(0.3f, 0.6f, VA_ComboSequencerTestTags::Event_Confirm);
			if (Graph && Montage)
			{
				GetNodeInfo(*Graph, TEXT("A")).Montage = Montage;
			}
		}

		bool HasMarkerWarning() const
		{
			TArray<FVA_GraphIssue> Issues;
			VA_GraphValidation::Validate(*Graph, Issues);
			const int32 A = FindNode(*Graph, TEXT("A"));
			return Issues.ContainsByPredicate([A](const FVA_GraphIssue& Issue)
				{ return Issue.NodeIndex == A && Issue.Message.ToString().Contains(TEXT("from an event marker and from a hit window")); });
		}

		// A combo event marker sets when the server accepts its event's follow-up, so a hit window of the same event warns
		TEST_METHOD(MarkerAndHitWindowOfOneEventWarn)
		{
			ASSERT_THAT(IsTrue(Graph && Montage));
			ASSERT_THAT(IsFalse(HasMarkerWarning(), TEXT("no marker")));

			UVA_AnimNotify_ComboEvent* Marker = Cast<UVA_AnimNotify_ComboEvent>(
				UAnimationBlueprintLibrary::AddAnimationNotifyEvent(Montage, TraceTrack, 0.2f, UVA_AnimNotify_ComboEvent::StaticClass()));
			ASSERT_THAT(IsNotNull(Marker));
			Marker->EventTag = VA_ComboSequencerTestTags::Event_Hit;
			ASSERT_THAT(IsFalse(HasMarkerWarning(), TEXT("a marker of another event")));

			Marker->EventTag = VA_ComboSequencerTestTags::Event_Confirm;
			ASSERT_THAT(IsTrue(HasMarkerWarning(), TEXT("a marker of the window's event")));
		}

		// The Active column shows A's trace window in play time, and B, without one, shows none
		TEST_METHOD(FrameDataShowsTheHitWindows)
		{
			ASSERT_THAT(IsTrue(Graph && Montage));
			FVA_GraphValidationInput Input;
			Input.Nodes = Graph->Nodes;
			Input.OutputTargets = Graph->OutputTargets;
			Input.StartNodeIndex = Graph->StartNodeIndex;
			TArray<TSharedPtr<FVA_ComboFrameDataRow>> Rows;
			VA_ComboFrameData::MakeRows(Input, Rows);

			const int32 A = FindNode(*Graph, TEXT("A"));
			const int32 B = FindNode(*Graph, TEXT("B"));
			const TSharedPtr<FVA_ComboFrameDataRow>* RowA =
				Rows.FindByPredicate([A](const TSharedPtr<FVA_ComboFrameDataRow>& Row) { return Row->NodeIndex == A && Row->RuleIndex == INDEX_NONE; });
			const TSharedPtr<FVA_ComboFrameDataRow>* RowB =
				Rows.FindByPredicate([B](const TSharedPtr<FVA_ComboFrameDataRow>& Row) { return Row->NodeIndex == B && Row->RuleIndex == INDEX_NONE; });
			ASSERT_THAT(IsTrue(RowA && RowB));

			const float Rate = UVA_GraphAsset::GetNodePlayRate(GetNodeInfo(*Graph, TEXT("A")));
			ASSERT_THAT(AreEqual(1, (*RowA)->Active.Num()));
			ASSERT_THAT(
				IsTrue(FMath::IsNearlyEqual((*RowA)->Active[0].X, 0.3f / Rate, 0.001f) && FMath::IsNearlyEqual((*RowA)->Active[0].Y, 0.6f / Rate, 0.001f)));
			const FString Expected = FString::Printf(TEXT("%.3f to %.3f s (%d to %d f)"), 0.3f / Rate, 0.6f / Rate,
				VA_ComboFrameData::ToFrames(0.3f / Rate, 60), VA_ComboFrameData::ToFrames(0.6f / Rate, 60));
			ASSERT_THAT(AreEqual(Expected, VA_ComboFrameData::GetCellText(**RowA, EVA_ComboFrameDataColumn::Active, 60).ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("none")), VA_ComboFrameData::GetCellText(**RowB, EVA_ComboFrameDataColumn::Active, 60).ToString()));
		}
	};
} // namespace VA_ComboTracerTests
