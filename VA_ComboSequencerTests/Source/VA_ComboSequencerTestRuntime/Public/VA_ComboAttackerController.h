// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "VA_ComboGauntletController.h"
#include "VA_ComboAttackerController.generated.h"

class UEnhancedInputLocalPlayerSubsystem;
class UInputAction;
class UVA_ComboComponent;
struct FVA_ComboStep;

// Gauntlet client that attacks with injected IA_VA_TestAttack presses on its locally controlled test character.
// - Smoke: after the observer is ready, 5 runs of CG_VA_Basic with presses in the windows of A and B. Passes with 5 finished runs, 15 started
//   steps and no rejection.
// - Cheat: VA.ComboSequencer.Debug.SendStepsEarly 1 and a press every 50 ms for 10 s. Passes with at least one OnStepRejected and no running
//   graph at the end.
// - LateJoin: window presses in a loop until the observer is done. Passes without a rejection.
// - Latency: 3 runs with window presses. Passes when all 3 complete and no graph runs 10 s after the last press.
// - Soak: window presses for 120 s, each run facing the nearest pawn. Passes with a complete run, no rejection and no running graph at the end.
// - Charge: registers CG_VA_Charge, whose activation press charges A. The honest attacker plays 6 runs that hold 0 (a one-frame tap), 0.7 and
//   1.2 s in turn, through continuous Enhanced Input injection. Passes when every run completes on B, C and D in turn without a rejection and no
//   graph runs 10 s after the last press. With -VAComboChargeCheat it sets VA.ComboSequencer.Debug.ClaimLongHolds 1 and taps 4 runs. Passes
//   with at least one OnStepRejected and no running graph at the end. It exits after the honest attacker, whose target its pawn can be.
// - Event: registers CG_VA_Confirm, whose activation press starts A. 0.2 s into A, game code raises Confirm, which takes A to B. The honest
//   attacker reports it to the server through AVA_ComboTestCharacter::Server_SendComboEvent first, in 5 runs. Passes when every run completes
//   without a rejection. With -VAComboEventCheat it raises Confirm only locally, in 4 runs. Passes with at least one OnStepRejected and no
//   running graph at the end. It exits after the honest attacker.
// -VAComboPawns=<n> waits for n test characters before the first press.
UCLASS()
class VA_COMBOSEQUENCERTESTRUNTIME_API UVA_ComboAttackerController : public UVA_ComboGauntletController
{
	GENERATED_BODY()

public:
	//~ Begin UGauntletTestController interface
	virtual void OnInit() override;
	//~ End UGauntletTestController interface

protected:
	//~ Begin UVA_ComboGauntletController interface
	virtual void TickRole(double Now) override;
	virtual void ReportResults() override;
	//~ End UVA_ComboGauntletController interface

private:
	// Binds to the local test character once its combo input is bound. Returns false until then.
	bool BindPawn(double Now);
	void Press(double Now);
	void SetHeld(bool bHeld);
	void TickCharge(double Now, bool bRunning);
	void TickEvent(double Now, bool bRunning);
	uint8 GetStepsPerRun() const;
	UEnhancedInputLocalPlayerSubsystem* GetInputSubsystem() const;
	void PressInWindow(double Now);
	void StartRun(double Now);
	void FaceNearestPawn() const;
	int32 CountCompleteRuns() const;

	void HandleStepStarted(const UVA_ComboComponent& Component, const FVA_ComboStep& Step);
	void HandleStepRejected(uint8 StepId);

	UFUNCTION()
	void HandleGraphFinished();

	struct FRun
	{
		uint8 FirstStepId = 0;
		uint8 NumSteps = 0;
		bool bFinished = false;
		bool bRejected = false;
	};

	TWeakObjectPtr<UVA_ComboComponent> Combo;
	TWeakObjectPtr<const UInputAction> AttackAction;
	TArray<FRun> Runs;
	int32 NumExpectedPawns = 1;
	int32 NumSteps = 0;
	int32 NumRejected = 0;
	double ReadyTime = -1.0;
	double AttackStartTime = -1.0;
	double LastPressTime = -1.0;
	double LastRunEndTime = -1.0;
	double StopTime = -1.0;

	// Charge: the end of the current hold, negative while none, and second steps on another node than the run's hold expects
	double HoldEndTime = -1.0;
	int32 NumWrongLevels = 0;
	bool bChargeCheat = false;

	// Event: when the current run's first step started, negative before the first run, and whether the run raised Confirm
	double RunStartTime = -1.0;
	bool bEventCheat = false;
	bool bRaisedThisRun = false;

	uint8 LastStepId = 0;
	uint8 PressedStepId = 0;
	bool bPressedThisStep = false;
	bool bStarted = false;
	bool bStopped = false;
	bool bSettling = false;
};
