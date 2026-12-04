// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Stats/Stats.h"

// Profiling compiles out of Shipping builds
#ifndef VA_COMBO_PROFILING
#define VA_COMBO_PROFILING !UE_BUILD_SHIPPING
#endif

// "stat VA_Combo" shows the plugin's scopes and its steps and target queries per frame
DECLARE_STATS_GROUP(TEXT("VA_Combo"), STATGROUP_VA_Combo, STATCAT_Advanced);

// Running totals of the plugin's game thread work since the module loaded, for stress tests and profiling tools. They stay 0 without
// VA_COMBO_PROFILING.
struct VA_COMBOSEQUENCER_API FVA_ComboProfiling
{
	// Seconds the outermost plugin scopes took on the game thread. A scope inside another adds nothing, so this is the plugin's own time,
	// including the engine work it calls, such as montage play, ability activation and target queries.
	static double GetGameThreadSeconds();

	// Combo nodes that drivers handed to their executor
	static uint64 GetNumSteps();

	// Scored target queries: an overlap around the owner, then line of sight traces in score order
	static uint64 GetNumTargetQueries();

	// The totals of one scope name
	struct FScopeTotals
	{
		const TCHAR* Name = nullptr;
		uint64 NumCalls = 0;

		// Seconds inside the scope minus the plugin scopes inside it. The engine work the scope calls directly counts here.
		double ExclusiveSeconds = 0.0;
	};

	// One entry per scope name that has run, in the order the names first ran
	static TArray<FScopeTotals> GetScopeTotals();

	static void CountStep();
	static void CountTargetQuery();

	// The index of the scope name, INDEX_NONE when the table of 64 names is full. Each VA_COMBO_SCOPE use calls it once.
	static int32 RegisterScope(const TCHAR* Name);

	// Adds its time on the game thread to its scope name's totals, and the time of an outermost scope to GetGameThreadSeconds
	class VA_COMBOSEQUENCER_API FScope
	{
	public:
		explicit FScope(int32 InScopeIndex);
		~FScope();

		FScope(const FScope&) = delete;
		FScope& operator=(const FScope&) = delete;

	private:
		FScope* Parent = nullptr;
		uint64 StartCycles = 0;
		uint64 ChildCycles = 0;
		int32 ScopeIndex = INDEX_NONE;
	};
};

#if VA_COMBO_PROFILING
// One plugin path: the Unreal Insights CPU scope VA_Combo_<Name>, the cycle counter STAT_VA_Combo_<Name> and an FVA_ComboProfiling::FScope. Stat
// scopes reach Insights only while named events are on, so the macro opens both. The .cpp declares the stat with
// DECLARE_CYCLE_STAT(TEXT("Name"), STAT_VA_Combo_Name, STATGROUP_VA_Combo).
#define VA_COMBO_SCOPE(Name)                                                                           \
	TRACE_CPUPROFILER_EVENT_SCOPE(VA_Combo_##Name);                                                    \
	SCOPE_CYCLE_COUNTER(STAT_VA_Combo_##Name);                                                         \
	static const int32 VA_ComboProfilingIndex_##Name = FVA_ComboProfiling::RegisterScope(TEXT(#Name)); \
	const FVA_ComboProfiling::FScope VA_ComboProfilingScope_##Name(VA_ComboProfilingIndex_##Name)
#else
#define VA_COMBO_SCOPE(Name)
#endif
