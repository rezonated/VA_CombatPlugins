// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"

namespace VA_ComboTests
{
	// "GAS" when the GAS bridge is loaded, otherwise "Core"
	VA_COMBOSEQUENCERTESTS_API FString GetStressMode();

	// Appends a row to <directory>/<File>.csv and writes the header first when the file is new. The directory is the -VAStressDir= argument or
	// Saved/VA_ComboStress. Each row starts with the mode and the CPU, so the CSV columns are "Mode,CPU," followed by Header.
	VA_COMBOSEQUENCERTESTS_API void WriteStressRow(const TCHAR* File, const TCHAR* Header, const FString& Row);

	// Logs "VA_COMBO_STRESS <Name> <mode>: <Text>" at Display level
	VA_COMBOSEQUENCERTESTS_API void LogStress(const TCHAR* Name, const FString& Text);
} // namespace VA_ComboTests
