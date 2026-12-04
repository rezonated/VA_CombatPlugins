// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboAttackerController.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Algo/Count.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "GameFramework/PlayerController.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "HAL/IConsoleManager.h"
#include "InputAction.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "VA_ComboSequencerTags.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_ComboSequencerTestsLog.h"
#include "VA_ComboTestCharacter.h"

namespace VA_ComboAttackerControllerPrivate
{
	const TCHAR* AttackActionName = TEXT("IA_VA_TestAttack");

	// CG_VA_Basic runs A, B and C. CG_VA_Charge runs A and one of B, C and D.
	constexpr uint8 StepsPerRun = 3;
	constexpr uint8 ChargeStepsPerRun = 2;

	// Charge: the honest hold of run i is ChargeHolds[i % 3], and the node it reaches is ChargeNodes[i % 3]
	constexpr double ChargeHolds[] = {0.0, 0.7, 1.2};
	const TCHAR* ChargeNodes[] = {TEXT("B"), TEXT("C"), TEXT("D")};
	constexpr int32 ChargeRuns = 6;
	constexpr int32 ChargeCheatRuns = 4;

	// Event: CG_VA_Confirm runs A and B. Confirm is raised this long into A.
	constexpr uint8 EventStepsPerRun = 2;
	constexpr double EventDelaySeconds = 0.2;
	constexpr int32 EventRuns = 5;
	constexpr int32 EventCheatRuns = 4;

	constexpr double WarmupSeconds = 1.0;
	constexpr double RunGapSeconds = 0.5;
	constexpr double StartRetrySeconds = 0.5;
	constexpr double SettleSeconds = 2.0;
	constexpr double CheatSpamSeconds = 10.0;
	constexpr double CheatPressInterval = 0.05;
	constexpr double CheatStopWaitSeconds = 5.0;
	constexpr double LatencyStuckSeconds = 10.0;
	constexpr double SoakSeconds = 120.0;
	constexpr int32 SmokeRuns = 5;
	constexpr int32 LatencyRuns = 3;
} // namespace VA_ComboAttackerControllerPrivate

void UVA_ComboAttackerController::OnInit()
{
	Super::OnInit();

	FParse::Value(FCommandLine::Get(), TEXT("VAComboPawns="), NumExpectedPawns);
	bChargeCheat = FParse::Param(FCommandLine::Get(), TEXT("VAComboChargeCheat"));
	bEventCheat = FParse::Param(FCommandLine::Get(), TEXT("VAComboEventCheat"));
}

bool UVA_ComboAttackerController::BindPawn(double Now)
{
	if (ReadyTime >= 0.0)
	{
		return true;
	}

	AVA_ComboTestCharacter* Character = GetLocalCharacter();
	APlayerController* PlayerController = Character && Character->HasActorBegunPlay() ? Cast<APlayerController>(Character->GetController()) : nullptr;
	const UEnhancedInputComponent* InputComponent = PlayerController ? Cast<UEnhancedInputComponent>(PlayerController->InputComponent) : nullptr;
	if (!InputComponent || !PlayerController->GetLocalPlayer())
	{
		return false;
	}

	// The combo component binds its activation input on the player controller once it has a local player
	for (const TUniquePtr<FEnhancedInputActionEventBinding>& Binding : InputComponent->GetActionEventBindings())
	{
		const UInputAction* Action = Binding ? Binding->GetAction() : nullptr;
		if (Action && Action->GetName() == VA_ComboAttackerControllerPrivate::AttackActionName)
		{
			AttackAction = Action;
			break;
		}
	}

	if (!AttackAction.IsValid())
	{
		return false;
	}

	UVA_ComboComponent* Component = Character->GetComboComponent();
	if (Scenario == EVA_ComboGauntletScenario::Charge || Scenario == EVA_ComboGauntletScenario::Event)
	{
		UVA_GraphAsset* ScenarioGraph = LoadScenarioGraph();
		if (!ScenarioGraph)
		{
			Finish(2, TEXT("the scenario's graph is missing"));
			return false;
		}
		Component->AddComboAsset(ScenarioGraph);
	}

	Component->OnStepStarted.AddUObject(this, &UVA_ComboAttackerController::HandleStepStarted);
	Component->OnStepRejected.AddUObject(this, &UVA_ComboAttackerController::HandleStepRejected);
	Component->OnComboGraphFinished.AddUniqueDynamic(this, &UVA_ComboAttackerController::HandleGraphFinished);
	Combo = Component;
	ReadyTime = Now;
	Report(TEXT("pawn"), Character->GetName());
	return true;
}

void UVA_ComboAttackerController::TickRole(double Now)
{
	using namespace VA_ComboAttackerControllerPrivate;

	if (!BindPawn(Now))
	{
		return;
	}

	UVA_ComboComponent* Component = Combo.Get();
	if (!Component)
	{
		Finish(2, TEXT("the attacker's pawn went away"));
		return;
	}

	if (!bStarted)
	{
		int32 NumPawns = 0;
		for (TActorIterator<AVA_ComboTestCharacter> It(GetWorld()); It; ++It)
		{
			++NumPawns;
		}

		if (Now - ReadyTime < WarmupSeconds || NumPawns < NumExpectedPawns
			|| (Scenario == EVA_ComboGauntletScenario::Smoke && !HasMarker(TEXT("observer_ready"))))
		{
			return;
		}

		bStarted = true;
		AttackStartTime = Now;
		if (Scenario == EVA_ComboGauntletScenario::Cheat)
		{
			IConsoleVariable* SendStepsEarly = IConsoleManager::Get().FindConsoleVariable(TEXT("VA.ComboSequencer.Debug.SendStepsEarly"));
			if (!SendStepsEarly)
			{
				Finish(2, TEXT("VA.ComboSequencer.Debug.SendStepsEarly does not exist in this build"));
				return;
			}
			SendStepsEarly->Set(1, ECVF_SetByCode);
		}
		if (Scenario == EVA_ComboGauntletScenario::Charge && bChargeCheat)
		{
			IConsoleVariable* ClaimLongHolds = IConsoleManager::Get().FindConsoleVariable(TEXT("VA.ComboSequencer.Debug.ClaimLongHolds"));
			if (!ClaimLongHolds)
			{
				Finish(2, TEXT("VA.ComboSequencer.Debug.ClaimLongHolds does not exist in this build"));
				return;
			}
			ClaimLongHolds->Set(1, ECVF_SetByCode);
		}
	}

	const bool bRunning = Component->IsGraphRunning();

	if (Scenario == EVA_ComboGauntletScenario::Charge)
	{
		TickCharge(Now, bRunning);
		return;
	}

	if (Scenario == EVA_ComboGauntletScenario::Event)
	{
		TickEvent(Now, bRunning);
		return;
	}

	if (Scenario == EVA_ComboGauntletScenario::Cheat)
	{
		if (!bStopped)
		{
			if (Now - AttackStartTime >= CheatSpamSeconds)
			{
				bStopped = true;
				StopTime = Now;
			}
			else if (LastPressTime < 0.0 || Now - LastPressTime >= CheatPressInterval)
			{
				Press(Now);
			}
			return;
		}

		// After the graph stops, the server's abilities end while the connection is still open
		if (!bSettling)
		{
			if (bRunning && Now - StopTime < CheatStopWaitSeconds)
			{
				return;
			}
			bSettling = true;
			StopTime = Now;
		}
		if (Now - StopTime < SettleSeconds)
		{
			return;
		}
		Finish(NumRejected >= 1 && !bRunning ? 0 : 1, TEXT("cheat: at least one OnStepRejected and no running graph at the end"));
		return;
	}

	if (!bStopped)
	{
		if (bRunning)
		{
			PressInWindow(Now);
			return;
		}

		const double AttackSeconds = Now - AttackStartTime;
		const bool bDone = (Scenario == EVA_ComboGauntletScenario::Smoke && Runs.Num() >= SmokeRuns)
						|| (Scenario == EVA_ComboGauntletScenario::Latency && Runs.Num() >= LatencyRuns)
						|| (Scenario == EVA_ComboGauntletScenario::Soak && AttackSeconds >= SoakSeconds)
						|| (Scenario == EVA_ComboGauntletScenario::LateJoin && HasMarker(TEXT("observer_done")));
		if (!bDone)
		{
			StartRun(Now);
			return;
		}

		bStopped = true;
		StopTime = Now;
	}

	// Late rejections and the last replication arrive while the attacker waits
	const double WaitUntil = Scenario == EVA_ComboGauntletScenario::Latency ? LastPressTime + LatencyStuckSeconds : StopTime + SettleSeconds;
	if (Now < WaitUntil)
	{
		return;
	}

	const int32 NumFinished = Algo::CountIf(Runs, [](const FRun& Run) { return Run.bFinished; });
	switch (Scenario)
	{
		case EVA_ComboGauntletScenario::Smoke:
			WriteMarker(TEXT("attacker_done"));
			Finish(NumFinished == SmokeRuns && NumSteps == SmokeRuns * StepsPerRun && NumRejected == 0 && !bRunning ? 0 : 1,
				TEXT("smoke: 5 finished runs, 15 started steps, no rejection"));
			break;

		case EVA_ComboGauntletScenario::LateJoin:
			Finish(NumFinished >= 1 && NumRejected == 0 && !bRunning ? 0 : 1, TEXT("late join: runs until the observer is done, no rejection"));
			break;

		case EVA_ComboGauntletScenario::Latency:
			Finish(CountCompleteRuns() == LatencyRuns && !bRunning ? 0 : 1, TEXT("latency: 3 complete runs, no graph running 10 s after the last press"));
			break;

		default:
			Finish(CountCompleteRuns() >= 1 && NumRejected == 0 && !bRunning ? 0 : 1, TEXT("soak: complete runs, no rejection, no graph running at the end"));
			break;
	}
}

void UVA_ComboAttackerController::TickCharge(double Now, bool bRunning)
{
	using namespace VA_ComboAttackerControllerPrivate;

	if (!bStopped)
	{
		// A hold ends at its time, whatever the graph does
		if (HoldEndTime >= 0.0)
		{
			if (Now >= HoldEndTime)
			{
				SetHeld(false);
				HoldEndTime = -1.0;
			}
			return;
		}

		if (bRunning)
		{
			return;
		}

		if (Runs.Num() < (bChargeCheat ? ChargeCheatRuns : ChargeRuns))
		{
			// A press that starts nothing is retried with the same hold, because only a started run counts
			if ((LastRunEndTime >= 0.0 && Now - LastRunEndTime < RunGapSeconds) || (LastPressTime >= 0.0 && Now - LastPressTime < StartRetrySeconds))
			{
				return;
			}

			const double Hold = bChargeCheat ? 0.0 : ChargeHolds[Runs.Num() % UE_ARRAY_COUNT(ChargeHolds)];
			if (Hold <= 0.0)
			{
				Press(Now);
			}
			else
			{
				SetHeld(true);
				LastPressTime = Now;
				HoldEndTime = Now + Hold;
			}
			return;
		}

		bStopped = true;
		StopTime = Now;
	}

	// Late rejections and the last replication arrive while the attacker waits
	if (Now < (bChargeCheat ? StopTime + SettleSeconds : LastPressTime + LatencyStuckSeconds))
	{
		return;
	}

	// The cheater's pawn stays until the honest attacker is done, because it can be the honest attacker's target
	if (bChargeCheat)
	{
		if (HasMarker(TEXT("attacker_done")))
		{
			Finish(NumRejected >= 1 && !bRunning ? 0 : 1, TEXT("charge cheat: at least one OnStepRejected and no running graph at the end"));
		}
		return;
	}

	WriteMarker(TEXT("attacker_done"));
	Finish(CountCompleteRuns() == ChargeRuns && NumWrongLevels == 0 && NumRejected == 0 && !bRunning ? 0 : 1,
		TEXT("charge: 6 complete runs on the held levels, no rejection, no graph running 10 s after the last press"));
}

void UVA_ComboAttackerController::TickEvent(double Now, bool bRunning)
{
	using namespace VA_ComboAttackerControllerPrivate;

	if (!bStopped)
	{
		if (bRunning)
		{
			// The honest attacker reports the hit to the server before it takes the follow-up, as a game's own hit report would
			AVA_ComboTestCharacter* Character = GetLocalCharacter();
			if (!bRaisedThisRun && RunStartTime >= 0.0 && Now - RunStartTime >= EventDelaySeconds && Character)
			{
				bRaisedThisRun = true;
				if (!bEventCheat)
				{
					Character->Server_SendComboEvent(VA_ComboSequencerTestTags::Event_Confirm);
				}
				Combo->SendComboEvent(VA_ComboSequencerTestTags::Event_Confirm);
			}
			return;
		}

		if (Runs.Num() < (bEventCheat ? EventCheatRuns : EventRuns))
		{
			StartRun(Now);
			return;
		}

		bStopped = true;
		StopTime = Now;
	}

	// Late cancels and the last replication arrive while the attacker waits
	if (Now < StopTime + SettleSeconds)
	{
		return;
	}

	// The cheater's pawn stays until the honest attacker is done, because it can be the honest attacker's target
	if (bEventCheat)
	{
		if (HasMarker(TEXT("attacker_done")))
		{
			Finish(NumRejected >= 1 && !bRunning ? 0 : 1, TEXT("event cheat: at least one OnStepRejected and no running graph at the end"));
		}
		return;
	}

	WriteMarker(TEXT("attacker_done"));
	Finish(
		CountCompleteRuns() == EventRuns && NumRejected == 0 && !bRunning ? 0 : 1, TEXT("event: 5 complete runs, no rejection, no running graph at the end"));
}

void UVA_ComboAttackerController::StartRun(double Now)
{
	using namespace VA_ComboAttackerControllerPrivate;

	// A press that starts nothing, for example before a GAS ability spec has replicated, is retried
	if ((LastRunEndTime >= 0.0 && Now - LastRunEndTime < RunGapSeconds) || (LastPressTime >= 0.0 && Now - LastPressTime < StartRetrySeconds))
	{
		return;
	}

	if (Scenario == EVA_ComboGauntletScenario::Soak)
	{
		FaceNearestPawn();
	}
	Press(Now);
}

void UVA_ComboAttackerController::PressInWindow(double Now)
{
	const UVA_ComboComponent* Component = Combo.Get();
	const FVA_GraphRuntimeState State = Component->GetGraphState();
	const UVA_GraphNodeInfo* NodeInfo = State.GraphAsset ? Cast<UVA_GraphNodeInfo>(State.GraphAsset->GetNodeInfo(State.CurrentNodeIndex)) : nullptr;
	if (!NodeInfo || (bPressedThisStep && PressedStepId == LastStepId) || !Component->HasOwnerTag(VA_ComboSequencerTags::State_TransitionWindow))
	{
		return;
	}

	const UInputAction* Action = AttackAction.Get();
	if (!NodeInfo->Transitions.ContainsByPredicate([Action](const FVA_NodeTransitionRule& Rule) { return Rule.InputAction == Action; }))
	{
		return;
	}

	Press(Now);
	bPressedThisStep = true;
	PressedStepId = LastStepId;
}

UEnhancedInputLocalPlayerSubsystem* UVA_ComboAttackerController::GetInputSubsystem() const
{
	const APlayerController* PlayerController = GetFirstPlayerController();
	return PlayerController ? ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PlayerController->GetLocalPlayer()) : nullptr;
}

void UVA_ComboAttackerController::SetHeld(bool bHeld)
{
	// Enhanced Input injects the value every frame until the stop: Started, Triggered each frame, then Completed
	UEnhancedInputLocalPlayerSubsystem* InputSubsystem = GetInputSubsystem();
	if (!InputSubsystem || !AttackAction.IsValid())
	{
		return;
	}

	if (bHeld)
	{
		InputSubsystem->StartContinuousInputInjectionForAction(AttackAction.Get(), FInputActionValue(true), {}, {});
	}
	else
	{
		InputSubsystem->StopContinuousInputInjectionForAction(AttackAction.Get());
	}
}

void UVA_ComboAttackerController::Press(double Now)
{
	const UEnhancedInputLocalPlayerSubsystem* InputSubsystem = GetInputSubsystem();
	UEnhancedPlayerInput* PlayerInput = InputSubsystem ? InputSubsystem->GetPlayerInput() : nullptr;
	if (PlayerInput && AttackAction.IsValid())
	{
		// Held for one frame, so each press triggers once
		PlayerInput->InjectInputForAction(AttackAction.Get(), FInputActionValue(true));
	}
	LastPressTime = Now;
}

void UVA_ComboAttackerController::FaceNearestPawn() const
{
	APlayerController* PlayerController = GetFirstPlayerController();
	const APawn* Pawn = PlayerController ? PlayerController->GetPawn() : nullptr;
	if (!Pawn)
	{
		return;
	}

	const AActor* Nearest = nullptr;
	double NearestDistanceSquared = TNumericLimits<double>::Max();
	for (TActorIterator<AVA_ComboTestCharacter> It(GetWorld()); It; ++It)
	{
		const double DistanceSquared = FVector::DistSquared(It->GetActorLocation(), Pawn->GetActorLocation());
		if (*It != Pawn && DistanceSquared < NearestDistanceSquared)
		{
			Nearest = *It;
			NearestDistanceSquared = DistanceSquared;
		}
	}

	if (Nearest)
	{
		PlayerController->SetControlRotation(FRotator(0.0, (Nearest->GetActorLocation() - Pawn->GetActorLocation()).Rotation().Yaw, 0.0));
	}
}

uint8 UVA_ComboAttackerController::GetStepsPerRun() const
{
	return Scenario == EVA_ComboGauntletScenario::Charge ? VA_ComboAttackerControllerPrivate::ChargeStepsPerRun
		 : Scenario == EVA_ComboGauntletScenario::Event  ? VA_ComboAttackerControllerPrivate::EventStepsPerRun
														 : VA_ComboAttackerControllerPrivate::StepsPerRun;
}

int32 UVA_ComboAttackerController::CountCompleteRuns() const
{
	const uint8 StepsPerRun = GetStepsPerRun();
	return Algo::CountIf(Runs, [StepsPerRun](const FRun& Run) { return Run.bFinished && !Run.bRejected && Run.NumSteps == StepsPerRun; });
}

void UVA_ComboAttackerController::HandleStepStarted(const UVA_ComboComponent& Component, const FVA_ComboStep& Step)
{
	++NumSteps;
	LastStepId = Step.Data.StepId;
	UE_LOG(LogVA_ComboSequencerTests, Display, TEXT("VA_COMBO_STEP started: id %u, %d -> %d at %.3f s"), static_cast<uint32>(Step.Data.StepId),
		Step.Data.PreviousNodeIndex, Step.Data.CurrentNodeIndex, GetTime());

	if (Step.GraphAsset && Step.Data.PreviousNodeIndex == Step.GraphAsset->StartNodeIndex)
	{
		Runs.Add({Step.Data.StepId});
		RunStartTime = GetTime();
		bRaisedThisRun = false;
	}
	if (!Runs.IsEmpty())
	{
		++Runs.Last().NumSteps;
	}

	// The honest charge run's second step reaches the level its hold expects
	if (Scenario == EVA_ComboGauntletScenario::Charge && !bChargeCheat && !Runs.IsEmpty()
		&& Runs.Last().NumSteps == VA_ComboAttackerControllerPrivate::ChargeStepsPerRun)
	{
		using namespace VA_ComboAttackerControllerPrivate;
		const UVA_GraphNodeInfoBase* NodeInfo = Step.GraphAsset ? Step.GraphAsset->GetNodeInfo(Step.Data.CurrentNodeIndex) : nullptr;
		const TCHAR* Expected = ChargeNodes[(Runs.Num() - 1) % UE_ARRAY_COUNT(ChargeNodes)];
		if (!NodeInfo || NodeInfo->NodeName != FName(Expected))
		{
			++NumWrongLevels;
			UE_LOG(LogVA_ComboSequencerTests, Display, TEXT("VA_COMBO_STEP run %d reached %s, not %s"), Runs.Num(), *GetNameSafe(NodeInfo), Expected);
		}
	}

	if (Scenario == EVA_ComboGauntletScenario::LateJoin && NumSteps == 1)
	{
		WriteMarker(TEXT("attacker_started"));
	}
}

void UVA_ComboAttackerController::HandleStepRejected(uint8 StepId)
{
	++NumRejected;

	// OnComboGraphFinished broadcasts before OnStepRejected, so the rejected run is marked afterwards
	for (int32 Index = Runs.Num() - 1; Index >= 0; --Index)
	{
		if (static_cast<uint8>(StepId - Runs[Index].FirstStepId) < Runs[Index].NumSteps)
		{
			Runs[Index].bRejected = true;
			break;
		}
	}
}

void UVA_ComboAttackerController::HandleGraphFinished()
{
	if (!Runs.IsEmpty())
	{
		Runs.Last().bFinished = true;
	}
	LastRunEndTime = GetTime();
}

void UVA_ComboAttackerController::ReportResults()
{
	const UVA_ComboComponent* Component = Combo.Get();
	Report(TEXT("runs_started"), Runs.Num());
	Report(TEXT("runs_finished"), Algo::CountIf(Runs, [](const FRun& Run) { return Run.bFinished; }));
	Report(TEXT("runs_complete"), CountCompleteRuns());
	Report(TEXT("steps_started"), NumSteps);
	Report(TEXT("rejected"), NumRejected);
	Report(TEXT("graph_running"), Component && Component->IsGraphRunning() ? 1 : 0);
	if (Scenario == EVA_ComboGauntletScenario::Charge)
	{
		Report(TEXT("charge_role"), bChargeCheat ? TEXT("cheat") : TEXT("honest"));
		Report(TEXT("wrong_levels"), NumWrongLevels);
	}
	if (Scenario == EVA_ComboGauntletScenario::Event)
	{
		Report(TEXT("event_role"), bEventCheat ? TEXT("cheat") : TEXT("honest"));
	}
}
