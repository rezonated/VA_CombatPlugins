// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboTestStress.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "VA_ComboSequencerTestsLog.h"

namespace VA_ComboTests
{
	FString GetStressMode()
	{
		return FModuleManager::Get().IsModuleLoaded(TEXT("VA_ComboSequencerGAS")) ? TEXT("GAS") : TEXT("Core");
	}

	void WriteStressRow(const TCHAR* File, const TCHAR* Header, const FString& Row)
	{
		FString Directory;
		if (!FParse::Value(FCommandLine::Get(), TEXT("VAStressDir="), Directory))
		{
			Directory = FPaths::ProjectSavedDir() / TEXT("VA_ComboStress");
		}

		const FString Path = Directory / FString(File) + TEXT(".csv");
		FString Text;
		if (!IFileManager::Get().FileExists(*Path))
		{
			Text = FString(TEXT("Mode,CPU,")) + Header + LINE_TERMINATOR;
		}
		Text += FString::Printf(TEXT("%s,\"%s\",%s"), *GetStressMode(), *FPlatformMisc::GetCPUBrand().TrimStartAndEnd(), *Row) + LINE_TERMINATOR;
		FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceAnsi, &IFileManager::Get(), FILEWRITE_Append);
	}

	void LogStress(const TCHAR* Name, const FString& Text)
	{
		UE_LOG(LogVA_ComboSequencerTests, Display, TEXT("VA_COMBO_STRESS %s %s: %s"), Name, *GetStressMode(), *Text);
	}
} // namespace VA_ComboTests
