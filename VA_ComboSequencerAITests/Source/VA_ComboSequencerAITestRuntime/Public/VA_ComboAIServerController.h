// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "VA_ComboGauntletController.h"
#include "VA_ComboAIServerController.generated.h"

class AAIController;
class AGameModeBase;
class APawn;
class AVA_ComboTestCharacter;
class UBehaviorTree;
class UStateTree;
class UVA_ComboComponent;
struct FVA_ComboStep;

namespace VA_ComboAIGauntlet
{
	// One pawn driven by a behavior tree and one by a StateTree
	constexpr int32 NumPawns = 2;

	// The runs of CG_VA_Auto each AI pawn finishes before the server writes the ai_done marker
	constexpr int32 RunsPerPawn = 3;

	// A run of CG_VA_Auto starts A, then B
	constexpr int32 StepsPerRun = 2;

	// The montage starts a test character recorded, as "AM_VA_Test_A@0.00 AM_VA_Test_B@0.00", for the role reports
	VA_COMBOSEQUENCERAITESTRUNTIME_API FString DescribeMontageStarts(const AVA_ComboTestCharacter& Character);
} // namespace VA_ComboAIGauntlet

// Gauntlet dedicated server of the AI scenario. Once the observer's pawn exists it spawns two pawns of the game mode's pawn class 3 m in front
// of it, each possessed by an AAIController, and starts their logic 1 s later:
// - BT runs a behavior tree built in code: Run Combo with CG_VA_Auto at the blackboard key Target, which holds the observer's pawn, then
//   Wait 0.5 s.
// - StateTree runs ST_VA_AI_RunCombo through a UStateTreeAIComponent: Find Target, and Run Combo with CG_VA_Auto bound to its output.
// Both trees start again when they end, so the pawns attack in a loop. Once each pawn finished 3 runs the server writes the ai_done marker,
// and it finishes once the observer has left.
// - Passes when each AI pawn finished 3 runs that started A and B, and every step aimed at the observer's pawn.
// - Fails as well when a plugin log category logged an error, or on an ensure.
UCLASS()
class VA_COMBOSEQUENCERAITESTRUNTIME_API UVA_ComboAIServerController : public UVA_ComboGauntletController
{
	GENERATED_BODY()

protected:
	//~ Begin UVA_ComboGauntletController interface
	virtual void TickRole(double Now) override;
	virtual void ReportResults() override;
	//~ End UVA_ComboGauntletController interface

private:
	struct FDriver
	{
		TWeakObjectPtr<AAIController> Controller;
		TWeakObjectPtr<AVA_ComboTestCharacter> Pawn;
		const TCHAR* Label = TEXT("");
		int32 Steps = 0;
		int32 StepsInRun = 0;
		int32 Runs = 0;
		int32 CompleteRuns = 0;
		int32 StepsAimedElsewhere = 0;
		bool bStateTree = false;
	};

	bool SpawnDrivers(UWorld& World, const AGameModeBase& GameMode);
	bool StartDrivers();
	void HandleStepStarted(const UVA_ComboComponent& Component, const FVA_ComboStep& Step, int32 DriverIndex);
	void HandleRunFinished(int32 DriverIndex);

	UPROPERTY()
	TObjectPtr<UBehaviorTree> BehaviorTree;

	UPROPERTY()
	TObjectPtr<UStateTree> StateTree;

	TArray<FDriver> Drivers;
	TWeakObjectPtr<APawn> ObserverPawn;
	double LogicStartTime = 0.0;
	int32 PeakPlayers = 0;
	bool bStarted = false;
	bool bDone = false;
};
