// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "VA_ComboGauntletController.h"
#include "VA_ComboAIObserverController.generated.h"

class AVA_ComboTestCharacter;

// Gauntlet client of the AI scenario. It watches the montage starts of the test characters that have no player state, the server's AI pawns.
// Once the server has written the ai_done marker it waits 2 s, then passes when it has seen 2 AI pawns whose montage starts alternate A and B,
// at least 6 each: A and B of 3 runs. A second start of the montage that started last counts as a restart and fails the check.
// When GAS is loaded, the role sets AbilitySystem.AllowSimulatedMontageRestart to 0, so GAS does not start a montage again on a simulated proxy.
UCLASS()
class VA_COMBOSEQUENCERAITESTRUNTIME_API UVA_ComboAIObserverController : public UVA_ComboGauntletController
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
	struct FWatchedPawn
	{
		TWeakObjectPtr<AVA_ComboTestCharacter> Pawn;
		FString Name;

		// Copied every frame, because the pawn goes away when the server ends the session
		FString MontageStarts;
		int32 NumMontageStarts = 0;

		int32 NumRestarts = 0;

		// Starts that break the A, B alternation of CG_VA_Auto
		int32 NumOutOfOrder = 0;

		FName LastMontage;
		FName PreviousMontage;
	};

	TArray<FWatchedPawn> AIPawns;
	double DoneTime = -1.0;
};
