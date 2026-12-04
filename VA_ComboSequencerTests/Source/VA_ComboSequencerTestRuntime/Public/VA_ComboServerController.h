// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineBaseTypes.h"
#include "VA_ComboGauntletController.h"
#include "VA_ComboServerController.generated.h"

class UVA_ComboComponent;
class UVA_GraphAsset;
class UWorld;
struct FVA_ComboStep;

// Gauntlet dedicated server. It counts the steps the players' combo components accept and reject, and it checks every accepted step against
// the step timing budget: Credit' = min(Burst, Credit + Elapsed - max(Required, HoldEnd - LastAccept)) - Shortfall, too early when
// Credit' < -Tolerance. Required, the hold Shortfall and HoldEnd are read with GetStepRequiredTime and GetStepChargeShortfall before the step
// arrives, at the start of each world tick and after each accepted step. A GAS ability that plays another montage than its node's is timed
// against that montage from the next tick on.
// It finishes once -VAComboClients=<n> players have joined and all of them have left.
// - Smoke passes with 15 accepted and 0 rejected steps. Cheat and Charge pass with at least one rejected step.
// - Charge registers CG_VA_Charge on the players' pawns.
// - Every scenario fails when a step was accepted earlier than the budget allows.
UCLASS()
class VA_COMBOSEQUENCERTESTRUNTIME_API UVA_ComboServerController : public UVA_ComboGauntletController
{
	GENERATED_BODY()

public:
	//~ Begin UGauntletTestController interface
	virtual void OnInit() override;
	//~ End UGauntletTestController interface

	//~ Begin UObject interface
	virtual void BeginDestroy() override;
	//~ End UObject interface

protected:
	//~ Begin UVA_ComboGauntletController interface
	virtual void TickRole(double Now) override;
	virtual void ReportResults() override;
	//~ End UVA_ComboGauntletController interface

private:
	// A step shape a remote driver can send: the edge from Previous over output Transition to the combo node Current
	struct FStepShape
	{
		UVA_GraphAsset* Asset = nullptr;
		int16 Previous = INDEX_NONE;
		int16 Current = INDEX_NONE;
		int8 Transition = INDEX_NONE;
		double Required = 0.0;
		double Shortfall = 0.0;
		double HoldEnd = 0.0;
	};

	struct FTimingModel
	{
		TWeakObjectPtr<UVA_ComboComponent> Component;
		TArray<FStepShape> Shapes;
		double Credit = 0.0;
		double LastAcceptTime = 0.0;
		bool bAccepted = false;
	};

	void BindComponents();
	void HandleWorldTickStart(UWorld* World, ELevelTick TickType, float DeltaSeconds);
	void HandleStepAccepted(const UVA_ComboComponent& Component, const FVA_ComboStep& Step);
	void HandleStepRejected(const FVA_ComboStep& Step, const TCHAR* Reason);
	static void RefreshRequired(FTimingModel& Model);
	double GetServerTime() const;

	TArray<FTimingModel> Models;
	TMap<FString, int32> RejectReasons;
	FDelegateHandle WorldTickHandle;
	int32 NumExpectedClients = 1;
	int32 PeakPlayers = 0;
	int32 NumAccepted = 0;
	int32 NumRejected = 0;
	int32 NumEarlyAccepted = 0;
	int32 NumUnknownShapes = 0;

	// Event: the server-only test payload on CG_VA_Confirm's B, added once
	bool bAddedEventPayload = false;
};
