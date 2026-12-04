// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "GauntletTestController.h"
#include "Misc/OutputDevice.h"
#include <atomic>
#include "VA_ComboGauntletController.generated.h"

class AVA_ComboTestCharacter;
class UVA_GraphAsset;
class UWorld;

// The VA_Combo Gauntlet nodes, from -VAComboScenario
enum class EVA_ComboGauntletScenario : uint8
{
	Smoke,
	Cheat,
	LateJoin,
	Latency,
	Soak,
	Charge,
	Event,
	AI
};

// Base of the VA_Combo Gauntlet roles. It checks its role every frame, logs "VA_COMBO_RESULT <key>=<value>" lines and ends the process with
// 0 for a pass, 1 for a failed check, 2 for a setup failure, 3 for errors or ensures in Soak and AI, or 9 when -VAComboTimeout runs out.
// Command line: -VAComboScenario=<Smoke|Cheat|LateJoin|Latency|Soak|Charge|Event|AI> -VAComboTimeout=<seconds> -VAComboSyncDir=<directory>. The roles of one
// run share the directory and signal each other with marker files in it. -VAComboResults=<file> appends each result as a <key>=<value> line to
// the file as well, because a Shipping build has no log.
// A Shipping build skips the map URL and -ExecCmds of the command line. There the role makes the URL the game's default map and queues the
// commands itself, and a failed role ends the process at once, because Windows drops the exit code of a graceful exit.
UCLASS(Abstract)
class VA_COMBOSEQUENCERTESTRUNTIME_API UVA_ComboGauntletController : public UGauntletTestController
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
	// Called every frame until the role finishes. Now is the time in seconds since OnInit.
	virtual void TickRole(double Now) {}

	// Logs the role's counters. Finish calls it, also on a timeout.
	virtual void ReportResults() {}

	void Report(const TCHAR* Key, const FString& Value) const;
	void Report(const TCHAR* Key, int32 Value) const { Report(Key, FString::FromInt(Value)); }

	// Reports the results and ends the process. Only the first call counts.
	void Finish(int32 ExitCode, const TCHAR* Reason);

	bool HasMarker(const TCHAR* Name) const;
	void WriteMarker(const TCHAR* Name) const;

	// Seconds since OnInit
	double GetTime() const;

	// The test character of the world's first player controller
	AVA_ComboTestCharacter* GetLocalCharacter() const;

	// The graph the Charge and Event scenarios register on the players' pawns, CG_VA_Charge or CG_VA_Confirm. Null for the other scenarios.
	UVA_GraphAsset* LoadScenarioGraph() const;

	EVA_ComboGauntletScenario Scenario = EVA_ComboGauntletScenario::Smoke;

private:
	bool Tick(float DeltaTime);
	void HandleEnsure() { ++NumEnsures; }
	void StopListening();

	// Counts Error and Fatal lines of the plugin log categories
	class FErrorCounter : public FOutputDevice
	{
	public:
		//~ Begin FOutputDevice interface
		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override;
		virtual bool CanBeUsedOnAnyThread() const override { return true; }
		//~ End FOutputDevice interface

		std::atomic<int32> NumErrors = 0;
	};

	FErrorCounter ErrorCounter;
	std::atomic<int32> NumEnsures = 0;
	FTSTicker::FDelegateHandle TickHandle;
	FDelegateHandle EnsureHandle;
	FString SyncDir;
	FString ResultsPath;
	double StartTime = 0.0;
	double Timeout = 600.0;
	bool bListening = false;
	bool bFinished = false;
};
