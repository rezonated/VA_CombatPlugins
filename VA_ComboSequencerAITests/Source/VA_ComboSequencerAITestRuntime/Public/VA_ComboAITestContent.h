// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"

namespace VA_ComboAITests
{
	// The StateTree the AI Gauntlet scenario runs, saved by the VA_ComboAITestContent commandlet
	inline const TCHAR* const StateTreePackageName = TEXT("/VA_ComboSequencerAITests/Generated/ST_VA_AI_RunCombo");
	inline const TCHAR* const StateTreeName = TEXT("ST_VA_AI_RunCombo");

	// The VA_ComboSequencerTests graph whose A moves on to B by itself
	inline const TCHAR* const AutoGraphPath = TEXT("/VA_ComboSequencerTests/Generated/CG_VA_Auto.CG_VA_Auto");
} // namespace VA_ComboAITests
