// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "VA_ComboGauntletController.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboObserverController.generated.h"

// Gauntlet client that watches the montage starts of the attacker's pawn, the test character it does not control.
// - Smoke: connected from the start. Passes with at least 15 montage starts once the attacker is done.
// - LateJoin: opens 127.0.0.1:7777 itself, 2 s after the attacker's first step. When the pawn's first replication carries a montage that is
//   active on the server, passes when that replication starts the montage at least as far in as the server's. Otherwise, as with GAS, which
//   starts a simulated montage at 0 and then moves it, passes when the first start is past position 0 or a later start follows.
UCLASS()
class VA_COMBOSEQUENCERTESTRUNTIME_API UVA_ComboObserverController : public UVA_ComboGauntletController
{
	GENERATED_BODY()

protected:
	//~ Begin UVA_ComboGauntletController interface
	virtual void TickRole(double Now) override;
	virtual void ReportResults() override;
	//~ End UVA_ComboGauntletController interface

private:
	AVA_ComboTestCharacter* FindAttackerPawn() const;

	TWeakObjectPtr<AVA_ComboTestCharacter> AttackerPawn;

	// Copied every frame, because the attacker's pawn goes away when the attacker leaves
	int32 NumMontageStarts = 0;
	float FirstStartPosition = -1.f;
	FName FirstStartMontage;
	bool bFirstStartJoined = false;
	AVA_ComboTestCharacter::FJoinPlayback JoinPlayback;
	bool bJoinRecorded = false;

	double ConnectTime = -1.0;
	double FirstStartTime = -1.0;
	double DoneTime = -1.0;
	bool bConnected = false;
};
