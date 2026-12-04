// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboProfiling.h"

#include "HAL/CriticalSection.h"
#include "HAL/PlatformTime.h"
#include "Misc/ScopeLock.h"
#include <atomic>

DECLARE_DWORD_COUNTER_STAT(TEXT("Steps"), STAT_VA_Combo_Steps, STATGROUP_VA_Combo);
DECLARE_DWORD_COUNTER_STAT(TEXT("Target queries"), STAT_VA_Combo_TargetQueries, STATGROUP_VA_Combo);

namespace VA_ComboProfilingPrivate
{
	struct FScopeEntry
	{
		const TCHAR* Name = nullptr;
		uint64 NumCalls = 0;
		uint64 ExclusiveCycles = 0;
	};

	// A fixed table, so a registration on another thread never moves an entry the game thread writes. The game thread writes the counts.
	constexpr int32 MaxScopes = 64;
	FScopeEntry Scopes[MaxScopes];
	std::atomic<int32> NumScopes{0};
	FCriticalSection RegisterLock;

	// Game thread only
	FVA_ComboProfiling::FScope* CurrentScope = nullptr;
	uint64 Cycles = 0;
	uint64 NumSteps = 0;
	uint64 NumTargetQueries = 0;
} // namespace VA_ComboProfilingPrivate

double FVA_ComboProfiling::GetGameThreadSeconds()
{
	return FPlatformTime::ToSeconds64(VA_ComboProfilingPrivate::Cycles);
}

uint64 FVA_ComboProfiling::GetNumSteps()
{
	return VA_ComboProfilingPrivate::NumSteps;
}

uint64 FVA_ComboProfiling::GetNumTargetQueries()
{
	return VA_ComboProfilingPrivate::NumTargetQueries;
}

TArray<FVA_ComboProfiling::FScopeTotals> FVA_ComboProfiling::GetScopeTotals()
{
	using namespace VA_ComboProfilingPrivate;
	const int32 Num = NumScopes.load(std::memory_order_acquire);
	TArray<FScopeTotals> Totals;
	Totals.Reserve(Num);
	for (int32 Index = 0; Index < Num; ++Index)
	{
		const FScopeEntry& Entry = Scopes[Index];
		Totals.Add({Entry.Name, Entry.NumCalls, FPlatformTime::ToSeconds64(Entry.ExclusiveCycles)});
	}
	return Totals;
}

int32 FVA_ComboProfiling::RegisterScope(const TCHAR* Name)
{
	using namespace VA_ComboProfilingPrivate;
	FScopeLock Lock(&RegisterLock);
	const int32 Num = NumScopes.load(std::memory_order_relaxed);
	for (int32 Index = 0; Index < Num; ++Index)
	{
		if (FCString::Strcmp(Scopes[Index].Name, Name) == 0)
		{
			return Index;
		}
	}
	if (Num == MaxScopes)
	{
		return INDEX_NONE;
	}
	Scopes[Num].Name = Name;
	NumScopes.store(Num + 1, std::memory_order_release);
	return Num;
}

void FVA_ComboProfiling::CountStep()
{
#if VA_COMBO_PROFILING
	INC_DWORD_STAT(STAT_VA_Combo_Steps);
	++VA_ComboProfilingPrivate::NumSteps;
#endif
}

void FVA_ComboProfiling::CountTargetQuery()
{
#if VA_COMBO_PROFILING
	INC_DWORD_STAT(STAT_VA_Combo_TargetQueries);
	++VA_ComboProfilingPrivate::NumTargetQueries;
#endif
}

FVA_ComboProfiling::FScope::FScope(int32 InScopeIndex)
{
#if VA_COMBO_PROFILING
	if (IsInGameThread())
	{
		ScopeIndex = InScopeIndex;
		Parent = VA_ComboProfilingPrivate::CurrentScope;
		VA_ComboProfilingPrivate::CurrentScope = this;
		StartCycles = FPlatformTime::Cycles64();
	}
#endif
}

FVA_ComboProfiling::FScope::~FScope()
{
#if VA_COMBO_PROFILING
	if (IsInGameThread())
	{
		using namespace VA_ComboProfilingPrivate;
		const uint64 Elapsed = FPlatformTime::Cycles64() - StartCycles;
		if (ScopeIndex != INDEX_NONE)
		{
			FScopeEntry& Entry = Scopes[ScopeIndex];
			++Entry.NumCalls;
			Entry.ExclusiveCycles += Elapsed - ChildCycles;
		}
		CurrentScope = Parent;
		if (Parent)
		{
			Parent->ChildCycles += Elapsed;
		}
		else
		{
			Cycles += Elapsed;
		}
	}
#endif
}
