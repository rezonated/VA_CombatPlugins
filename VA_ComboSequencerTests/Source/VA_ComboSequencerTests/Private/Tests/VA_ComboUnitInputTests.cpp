// Copyright (c) 2026 Vanan Andreas.

#include "ActorComponents/VA_ComboComponent.h"
#include "Animation/AnimMontage.h"
#include "CQTest.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/PlayerController.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_NodeTransitionRule.h"
#include "InputMappingContext.h"
#include "UObject/StrongObjectPtr.h"
#include "VA_ComboSequencerTags.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestGameMode.h"
#include "VA_ComboTestListener.h"
#include "VA_ComboTestPIE.h"
#include "VA_ComboTestWorld.h"

namespace VA_ComboUnitInputTests
{
	using namespace VA_ComboTests;

	constexpr EAutomationTestFlags ComboTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	TEST_CLASS_WITH_FLAGS(Input, "VA.ComboSequencer.Unit", ComboTestFlags)
	{
		TStrongObjectPtr<UVA_ComboTestListener> Listener;
		TUniquePtr<FComboInputActions> InputActions;
		TWeakObjectPtr<AVA_ComboTestCharacter> Pawn;

		// Steps started when the transition window last opened, INDEX_NONE before it opens
		int32 NumStepsAtWindowOpen = INDEX_NONE;

		// Graph copies a test edits, kept from garbage collection across its latent commands
		TArray<TStrongObjectPtr<UVA_GraphAsset>> Graphs;

		BEFORE_EACH()
		{
			Listener.Reset(NewObject<UVA_ComboTestListener>());
			StartStandalonePIE(TestCommandBuilder, AVA_ComboTestGameMode::StaticClass());
		}

		UVA_ComboComponent* Combo() const
		{
			return Pawn.IsValid() ? Pawn->GetComboComponent() : nullptr;
		}
		bool IsWindowOpen() const
		{
			return Combo() && Combo()->HasOwnerTag(VA_ComboSequencerTags::State_TransitionWindow);
		}
		FString GetPendingTrigger() const
		{
			FVA_ComboDebugState State;
			Combo()->GetDebugState(State);
			return State.PendingTrigger;
		}
		static UEnhancedInputLocalPlayerSubsystem* GetInputSubsystem()
		{
			const APlayerController* PlayerController = GetPIEWorld()->GetFirstPlayerController();
			return ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PlayerController ? PlayerController->GetLocalPlayer() : nullptr);
		}

		// Listens to Character and presses through its player input
		void Use(AVA_ComboTestCharacter * Character)
		{
			Pawn = Character;
			Listener->Listen(*Character->GetComboComponent());
			InputActions = MakeUnique<FComboInputActions>(Character);
			Character->GetComboComponent()->OnLooseTagChanged.AddWeakLambda(Listener.Get(),
				[this](FGameplayTag Tag, int32 NewCount)
				{
					if (NewCount > 0 && Tag.MatchesTagExact(VA_ComboSequencerTags::State_TransitionWindow))
					{
						NumStepsAtWindowOpen = Listener->StartedSteps.Num();
					}
				});
		}

		TEST_METHOD(ActivationAndWindowTransition)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			const int32 A = FindNode(*Basic, TEXT("A"));
			const int32 B = FindNode(*Basic, TEXT("B"));
			const UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(Basic->GetNodeInfo(A));
			ASSERT_THAT(IsTrue(InfoA && InfoA->Montage));
			const float BlendOutStart = UVA_GraphAsset::GetBlendOutStartTime(InfoA->Montage, UVA_GraphAsset::GetNodePlayRate(*InfoA));

			TestCommandBuilder
				.Do(
					[this]()
					{
						Use(GetLocalCharacter(GetPIEWorld()));
						InputActions->PressAttack();
					})
				.Until(TEXT("A starts"), [this]() { return !Listener->StartedSteps.IsEmpty(); })
				.Then(
					[this, A]() { ASSERT_THAT(AreEqual(A, static_cast<int32>(Listener->StartedSteps[0].Data.CurrentNodeIndex), TEXT("the press starts A"))); })
				.Until(TEXT("A's window opens"), [this]() { return IsWindowOpen() || Listener->StartedSteps.Num() > 1; })
				.Then([this]() { InputActions->PressAttack(); })
				.Until(TEXT("B starts"), [this]() { return Listener->StartedSteps.Num() > 1; })
				.Then(
					[this, B, BlendOutStart]()
					{
						const TArray<UVA_ComboTestListener::FStartedStep>& Steps = Listener->StartedSteps;
						ASSERT_THAT(AreEqual(B, static_cast<int32>(Steps[1].Data.CurrentNodeIndex), TEXT("a press in the window starts B")));
						ASSERT_THAT(IsTrue(Steps[1].WorldTime - Steps[0].WorldTime < BlendOutStart, TEXT("B starts before A's blend-out")));
					})
				.Until(
					TEXT("the run ends"), [this]() { return !Combo()->IsGraphRunning(); }, FTimespan::FromSeconds(5.0))
				.Then([this]() { InputActions->PressAttack(); })
				.Until(TEXT("A starts again"), [this]() { return Listener->StartedSteps.Num() > 2; })
				.Then(
					[this]()
					{
						ASSERT_THAT(IsFalse(IsWindowOpen(), TEXT("the press comes before the window")));
						NumStepsAtWindowOpen = INDEX_NONE;
						InputActions->PressAttack();
					})
				.Until(TEXT("B starts at the window"), [this]() { return Listener->StartedSteps.Num() > 3; })
				.Then(
					[this, B]()
					{
						ASSERT_THAT(AreEqual(3, NumStepsAtWindowOpen, TEXT("nothing happens until the window opens")));
						ASSERT_THAT(AreEqual(B, static_cast<int32>(Listener->StartedSteps[3].Data.CurrentNodeIndex), TEXT("then B starts")));
					});
		}

		TEST_METHOD(LatePossession)
		{
			TSharedRef<double> SpawnTime = MakeShared<double>(0.0);
			TestCommandBuilder
				.Do(
					[this, SpawnTime]()
					{
						UWorld* World = GetPIEWorld();
						FActorSpawnParameters SpawnParams;
						SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
						Pawn = World->SpawnActor<AVA_ComboTestCharacter>(FVector(0.0, 300.0, 100.0), FRotator::ZeroRotator, SpawnParams);
						*SpawnTime = World->GetTimeSeconds();
						ASSERT_THAT(IsTrue(Pawn.IsValid() && !Pawn->IsPlayerControlled(), TEXT("the new pawn starts unpossessed")));
					})
				.Until(TEXT("1 s passes"), [SpawnTime]() { return GetPIEWorld()->GetTimeSeconds() >= *SpawnTime + 1.0; })
				.Then([this]() { GetPIEWorld()->GetFirstPlayerController()->Possess(Pawn.Get()); })
				.Until(TEXT("the possessed pawn binds its input"), [this]() { return IsReadyForInput(Pawn.Get()); })
				.Then(
					[this]()
					{
						Use(Pawn.Get());
						InputActions->PressAttack();
					})
				.Until(TEXT("the graph starts"), [this]() { return Combo()->IsGraphRunning(); });
		}

		TEST_METHOD(MappingContextNotStolen)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsTrue(Basic && Basic->InputMappingContext));
			UInputMappingContext* MappingContext = Basic->InputMappingContext;

			TestCommandBuilder
				.Do(
					[this, MappingContext]()
					{
						Pawn = GetLocalCharacter(GetPIEWorld());
						APlayerController* PlayerController = GetPIEWorld()->GetFirstPlayerController();
						UEnhancedInputLocalPlayerSubsystem* InputSubsystem = GetInputSubsystem();
						ASSERT_THAT(IsTrue(Pawn.IsValid() && InputSubsystem));
						ASSERT_THAT(IsTrue(InputSubsystem->HasMappingContext(MappingContext), TEXT("the bound component added the asset's context")));

						PlayerController->UnPossess();
						ASSERT_THAT(IsFalse(InputSubsystem->HasMappingContext(MappingContext), TEXT("unbinding removes a context the component added")));

						InputSubsystem->AddMappingContext(MappingContext, 0);
						PlayerController->Possess(Pawn.Get());
					})
				.Until(TEXT("the component binds again"), [this]() { return IsReadyForInput(Pawn.Get()); })
				.Then(
					[this, MappingContext]()
					{
						GetPIEWorld()->GetFirstPlayerController()->UnPossess();
						ASSERT_THAT(IsTrue(GetInputSubsystem()->HasMappingContext(MappingContext), TEXT("unbinding leaves the context the game added")));
					});
		}

		// A press on an "if State.Allowed then C, else B" pair on A takes the first rule whose conditions pass when the window opens
		TEST_METHOD(RulePairInput)
		{
			UVA_GraphAsset* Basic = CopyGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			const int32 A = FindNode(*Basic, TEXT("A"));
			const int32 B = FindNode(*Basic, TEXT("B"));
			const int32 C = FindNode(*Basic, TEXT("C"));
			InsertGuardedRule(*Basic, A, C);

			TestCommandBuilder
				.Do(
					[this, Basic]()
					{
						Use(GetLocalCharacter(GetPIEWorld()));
						ASSERT_THAT(IsTrue(Combo()->TryStartGraph(Basic)));
						InputActions->PressAttack();
					})
				.Until(TEXT("the press leaves A"), [this]() { return Listener->StartedSteps.Num() > 1; })
				.Then([this, B]()
					{ ASSERT_THAT(AreEqual(B, static_cast<int32>(Listener->StartedSteps[1].Data.CurrentNodeIndex), TEXT("without the tag the else rule"))); })
				.Until(
					TEXT("the run ends"), [this]() { return !Combo()->IsGraphRunning(); }, FTimespan::FromSeconds(5.0))
				.Then(
					[this, Basic]()
					{
						Combo()->AddLooseTag(VA_ComboSequencerTestTags::State_Allowed);
						ASSERT_THAT(IsTrue(Combo()->TryStartGraph(Basic)));
						InputActions->PressAttack();
					})
				.Until(TEXT("the press leaves A again"), [this]() { return Listener->StartedSteps.Num() > 3; })
				.Then([this, C]()
					{ ASSERT_THAT(AreEqual(C, static_cast<int32>(Listener->StartedSteps[3].Data.CurrentNodeIndex), TEXT("with the tag the guarded rule"))); });
		}

		// A: [1 no trigger to C, 2 press that interrupts in the window to B]. The press takes rule 2, the node end takes rule 1.
		TEST_METHOD(InterruptTakesItsRule)
		{
			UVA_GraphAsset* Basic = CopyGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			const int32 A = FindNode(*Basic, TEXT("A"));
			const int32 B = FindNode(*Basic, TEXT("B"));
			const int32 C = FindNode(*Basic, TEXT("C"));
			InsertRule(*Basic, A, FVA_NodeTransitionRule(), C);

			TestCommandBuilder
				.Do(
					[this, Basic]()
					{
						Use(GetLocalCharacter(GetPIEWorld()));
						ASSERT_THAT(IsTrue(Combo()->TryStartGraph(Basic)));
						InputActions->PressAttack();
					})
				.Until(TEXT("the press leaves A"), [this]() { return Listener->StartedSteps.Num() > 1; })
				.Then(
					[this, B]()
					{
						ASSERT_THAT(
							AreEqual(B, static_cast<int32>(Listener->StartedSteps[1].Data.CurrentNodeIndex), TEXT("the interrupt takes the pressed rule")));
					})
				.Until(
					TEXT("the run ends"), [this]() { return !Combo()->IsGraphRunning(); }, FTimespan::FromSeconds(5.0))
				.Then([this, Basic]() { ASSERT_THAT(IsTrue(Combo()->TryStartGraph(Basic))); })
				.Until(
					TEXT("A ends without a press"), [this]() { return Listener->StartedSteps.Num() > 3; }, FTimespan::FromSeconds(5.0))
				.Then([this, C]()
					{ ASSERT_THAT(AreEqual(C, static_cast<int32>(Listener->StartedSteps[3].Data.CurrentNodeIndex), TEXT("the node end takes rule 1"))); });
		}

		// Starts Graph at A, presses Attack before A's window, and waits until the press is pending and the run ends
		void RunWithEarlyPress(UVA_GraphAsset * Graph)
		{
			TestCommandBuilder
				.Do(
					[this, Graph]()
					{
						ASSERT_THAT(IsTrue(Combo()->TryStartGraph(Graph)));
						InputActions->PressAttack();
					})
				.Until(TEXT("the press is pending"), [this]() { return GetPendingTrigger().StartsWith(TEXT("press")); })
				.Then([this]() { ASSERT_THAT(IsFalse(IsWindowOpen(), TEXT("the press comes before the window"))); })
				.Until(TEXT("the run ends"), [this]() { return !Combo()->IsGraphRunning(); }, FTimespan::FromSeconds(5.0));
		}

		// A press right after A starts, against A's InputBufferTime. With A's window rule the press counts when the window opens, and with the
		// rule changed to wait for A's end it counts when A ends. A press older than the buffer is dropped, so the run ends after A. A longer
		// buffer or the default keeps it.
		TEST_METHOD(InputBufferTime)
		{
			UVA_GraphAsset* WindowGraph = CopyGraph(TEXT("CG_VA_Basic"));
			UVA_GraphAsset* EndGraph = CopyGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsTrue(WindowGraph && EndGraph));
			Graphs.Emplace(WindowGraph);
			Graphs.Emplace(EndGraph);
			const int32 A = FindNode(*WindowGraph, TEXT("A"));
			const int32 B = FindNode(*WindowGraph, TEXT("B"));
			UVA_GraphNodeInfo* WindowA = Cast<UVA_GraphNodeInfo>(WindowGraph->GetNodeInfo(A));
			UVA_GraphNodeInfo* EndA = Cast<UVA_GraphNodeInfo>(EndGraph->GetNodeInfo(A));
			ASSERT_THAT(IsTrue(WindowA && EndA && WindowA->Transitions.Num() == 1 && WindowA->Transitions[0].bInterruptRequiresTransitionWindow));
			const float WindowOpen = WindowGraph->GetEarliestTransitionTime(A, 0);
			ASSERT_THAT(IsTrue(WindowOpen > 0.2f, TEXT("a press at A's start waits over 0.2 s for the window")));
			EndA->Transitions[0].bTransitionInterrupts = false;
			WindowA->InputBufferTime = 0.1f;
			EndA->InputBufferTime = 0.1f;

			TestCommandBuilder.Do([this]() { Use(GetLocalCharacter(GetPIEWorld())); });
			RunWithEarlyPress(WindowGraph);
			TestCommandBuilder.Then(
				[this, WindowA, WindowOpen]()
				{
					ASSERT_THAT(AreEqual(1, Listener->StartedSteps.Num(), TEXT("the window drops a press older than 0.1 s")));
					WindowA->InputBufferTime = WindowOpen + 0.5f;
				});
			RunWithEarlyPress(WindowGraph);
			TestCommandBuilder.Then(
				[this, B]()
				{
					ASSERT_THAT(AreEqual(3, Listener->StartedSteps.Num()));
					ASSERT_THAT(AreEqual(B, static_cast<int32>(Listener->StartedSteps[2].Data.CurrentNodeIndex), TEXT("a longer buffer keeps the press")));
				});
			RunWithEarlyPress(EndGraph);
			TestCommandBuilder.Then(
				[this, EndA]()
				{
					ASSERT_THAT(AreEqual(4, Listener->StartedSteps.Num(), TEXT("the node end drops a press older than 0.1 s")));
					EndA->InputBufferTime = -1.f;
				});
			RunWithEarlyPress(EndGraph);
			TestCommandBuilder.Then(
				[this, B]()
				{
					ASSERT_THAT(AreEqual(6, Listener->StartedSteps.Num()));
					ASSERT_THAT(AreEqual(B, static_cast<int32>(Listener->StartedSteps[5].Data.CurrentNodeIndex), TEXT("the default keeps the press")));
				});
		}

		// A link to another graph binds the rules of the graph it enters: IA_VA_TestAlt is bound once the run is in CG_VA_LinkTarget's F1, and its
		// press ends the run there
		TEST_METHOD(LinkRebindsInput)
		{
			UVA_GraphAsset* Link = LoadGraph(TEXT("CG_VA_Link"));
			UVA_GraphAsset* LinkTarget = LoadGraph(TEXT("CG_VA_LinkTarget"));
			ASSERT_THAT(IsTrue(Link && LinkTarget));
			const int32 A = FindNode(*Link, TEXT("A"));
			const int32 F1 = FindNode(*LinkTarget, TEXT("F1"));
			const UVA_GraphNodeInfo* InfoF1 = Cast<UVA_GraphNodeInfo>(LinkTarget->GetNodeInfo(F1));
			ASSERT_THAT(IsTrue(InfoF1 && InfoF1->Montage));
			const float BlendOutStart = UVA_GraphAsset::GetBlendOutStartTime(InfoF1->Montage, UVA_GraphAsset::GetNodePlayRate(*InfoF1));

			TestCommandBuilder
				.Do(
					[this, Link]()
					{
						Use(GetLocalCharacter(GetPIEWorld()));
						Combo()->AddComboAsset(Link);
						ASSERT_THAT(IsFalse(IsActionBound(Pawn.Get(), TEXT("IA_VA_TestAlt")), TEXT("no registered graph binds Alt outside a run")));
						InputActions->PressAttack();
					})
				.Until(TEXT("A starts"), [this]() { return !Listener->StartedSteps.IsEmpty(); })
				.Then(
					[this, Link, A]()
					{
						const UVA_ComboTestListener::FStartedStep& Step = Listener->StartedSteps[0];
						ASSERT_THAT(
							IsTrue(Step.GraphAsset.Get() == Link && Step.Data.CurrentNodeIndex == A, TEXT("the press starts CG_VA_Link, the top priority")));
						InputActions->PressAttack();
					})
				.Until(TEXT("the press links to F1"), [this]() { return Listener->StartedSteps.Num() > 1; })
				.Then(
					[this, Link, LinkTarget, F1]()
					{
						const UVA_ComboTestListener::FStartedStep& Step = Listener->StartedSteps[1];
						ASSERT_THAT(IsTrue(Step.GraphAsset.Get() == LinkTarget && Step.OriginGraphAsset.Get() == Link && Step.Data.CurrentNodeIndex == F1,
							TEXT("the step names both assets")));
						ASSERT_THAT(IsTrue(IsActionBound(Pawn.Get(), TEXT("IA_VA_TestAlt")), TEXT("the rules of CG_VA_LinkTarget are bound")));
						InputActions->PressAlt();
					})
				.Until(
					TEXT("the run ends"), [this]() { return !Combo()->IsGraphRunning(); }, FTimespan::FromSeconds(5.0))
				.Then(
					[this, BlendOutStart]()
					{
						ASSERT_THAT(AreEqual(2, Listener->StartedSteps.Num()));
						ASSERT_THAT(IsTrue(GetPIEWorld()->GetTimeSeconds() - Listener->StartedSteps[1].WorldTime < BlendOutStart,
							TEXT("the Alt press ends F1 before its blend-out")));
						ASSERT_THAT(IsFalse(IsActionBound(Pawn.Get(), TEXT("IA_VA_TestAlt")), TEXT("the end of the run unbinds the rules")));
					});
		}
	};
} // namespace VA_ComboUnitInputTests
