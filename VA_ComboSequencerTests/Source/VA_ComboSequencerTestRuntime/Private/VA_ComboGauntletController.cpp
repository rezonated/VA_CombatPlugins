// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboGauntletController.h"

#include "Engine/World.h"
#include "GameMapsSettings.h"
#include "Graph/VA_GraphAsset.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ParseExecCommands.h"
#include "VA_ComboSequencerTestsLog.h"
#include "VA_ComboTestCharacter.h"

namespace VA_ComboGauntletControllerPrivate
{
	const TCHAR* ScenarioNames[] = {TEXT("Smoke"), TEXT("Cheat"), TEXT("LateJoin"), TEXT("Latency"), TEXT("Soak"), TEXT("Charge"), TEXT("Event"), TEXT("AI")};

	bool IsPluginCategory(const FName& Category)
	{
		static const FName Categories[] = {TEXT("LogVA_ComboSequencer"), TEXT("LogVA_ComboSequencerGAS"), TEXT("LogVA_ComboSequencerTests")};
		for (const FName& PluginCategory : Categories)
		{
			if (Category == PluginCategory)
			{
				return true;
			}
		}
		return false;
	}
} // namespace VA_ComboGauntletControllerPrivate

void UVA_ComboGauntletController::FErrorCounter::Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category)
{
	const ELogVerbosity::Type Level = static_cast<ELogVerbosity::Type>(Verbosity & ELogVerbosity::VerbosityMask);
	if ((Level == ELogVerbosity::Error || Level == ELogVerbosity::Fatal) && VA_ComboGauntletControllerPrivate::IsPluginCategory(Category))
	{
		++NumErrors;
	}
}

void UVA_ComboGauntletController::OnInit()
{
	Super::OnInit();

	StartTime = FPlatformTime::Seconds();

	FString ScenarioName;
	FParse::Value(FCommandLine::Get(), TEXT("VAComboScenario="), ScenarioName);
	bool bKnownScenario = false;
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(VA_ComboGauntletControllerPrivate::ScenarioNames); ++Index)
	{
		if (ScenarioName == VA_ComboGauntletControllerPrivate::ScenarioNames[Index])
		{
			Scenario = static_cast<EVA_ComboGauntletScenario>(Index);
			bKnownScenario = true;
		}
	}

	FParse::Value(FCommandLine::Get(), TEXT("VAComboTimeout="), Timeout);
	FParse::Value(FCommandLine::Get(), TEXT("VAComboSyncDir="), SyncDir);
	FParse::Value(FCommandLine::Get(), TEXT("VAComboResults="), ResultsPath);

#if UE_BUILD_SHIPPING
	// Shipping ignores the map URL that starts the command line (UGameInstance::StartGameInstance) and loads the default map with
	// LocalMapOptions instead. Controllers start before that first load, so the role puts its URL there.
	const TCHAR* CommandLine = FCommandLine::Get();
	FString MapURL;
	if (FParse::Token(CommandLine, MapURL, false) && !MapURL.StartsWith(TEXT("-")))
	{
		int32 OptionsStart = INDEX_NONE;
		MapURL.FindChar(TEXT('?'), OptionsStart);
		const int32 MapLength = OptionsStart == INDEX_NONE ? MapURL.Len() : OptionsStart;
		UGameMapsSettings::SetGameDefaultMap(MapURL.Left(MapLength));
		GetMutableDefault<UGameMapsSettings>()->LocalMapOptions = MapURL.Mid(MapLength);
	}

	// The engine queues -ExecCmds only outside Shipping (UEngine::Init), and runs queued commands every frame in every build
	ParseExecCommands::QueueDeferredCommands(ParseExecCommands::ParseExecCmdsFromCommandLine(TEXT("ExecCmds")));
#endif

	GLog->AddOutputDevice(&ErrorCounter);
	EnsureHandle = FCoreDelegates::OnHandleSystemEnsure.AddUObject(this, &UVA_ComboGauntletController::HandleEnsure);
	bListening = true;
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UVA_ComboGauntletController::Tick));

	Report(TEXT("role"), GetClass()->GetName());
	Report(TEXT("scenario"), ScenarioName);
	if (!bKnownScenario || SyncDir.IsEmpty())
	{
		Finish(2, TEXT("needs -VAComboScenario=<Smoke|Cheat|LateJoin|Latency|Soak|Charge|Event|AI> and -VAComboSyncDir=<directory>"));
	}
}

void UVA_ComboGauntletController::BeginDestroy()
{
	StopListening();
	FTSTicker::RemoveTicker(TickHandle);
	TickHandle.Reset();

	Super::BeginDestroy();
}

void UVA_ComboGauntletController::StopListening()
{
	if (!bListening)
	{
		return;
	}
	bListening = false;

	if (GLog)
	{
		GLog->RemoveOutputDevice(&ErrorCounter);
	}
	FCoreDelegates::OnHandleSystemEnsure.Remove(EnsureHandle);
}

bool UVA_ComboGauntletController::Tick(float DeltaTime)
{
	if (bFinished)
	{
		return false;
	}

	const double Now = GetTime();
	if (Now > Timeout)
	{
		Finish(9, TEXT("timeout"));
		return false;
	}

	TickRole(Now);
	return !bFinished;
}

void UVA_ComboGauntletController::Report(const TCHAR* Key, const FString& Value) const
{
	UE_LOG(LogVA_ComboSequencerTests, Display, TEXT("VA_COMBO_RESULT %s=%s"), Key, *Value);

	if (!ResultsPath.IsEmpty())
	{
		FFileHelper::SaveStringToFile(FString::Printf(TEXT("%s=%s") LINE_TERMINATOR, Key, *Value), *ResultsPath,
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
	}
}

void UVA_ComboGauntletController::Finish(int32 ExitCode, const TCHAR* Reason)
{
	if (bFinished)
	{
		return;
	}
	bFinished = true;

	ReportResults();

	const int32 NumErrors = ErrorCounter.NumErrors.load();
	const int32 NumEnsuresSeen = NumEnsures.load();
	StopListening();
	Report(TEXT("errors"), NumErrors);
	Report(TEXT("ensures"), NumEnsuresSeen);

	if (ExitCode == 0 && (Scenario == EVA_ComboGauntletScenario::Soak || Scenario == EVA_ComboGauntletScenario::AI) && NumErrors + NumEnsuresSeen > 0)
	{
		ExitCode = 3;
		Reason = TEXT("errors or ensures during the scenario");
	}

	Report(TEXT("reason"), Reason);
	Report(TEXT("exit"), ExitCode);
	EndTest(ExitCode);

#if UE_BUILD_SHIPPING
	// EndTest exits gracefully, and on Windows WinMain then returns GuardedMain's result instead of the code. Other builds log the code.
	if (ExitCode != 0)
	{
		FPlatformMisc::RequestExitWithStatus(true, static_cast<uint8>(ExitCode));
	}
#endif
}

bool UVA_ComboGauntletController::HasMarker(const TCHAR* Name) const
{
	return IFileManager::Get().FileExists(*FPaths::Combine(SyncDir, Name));
}

void UVA_ComboGauntletController::WriteMarker(const TCHAR* Name) const
{
	FFileHelper::SaveStringToFile(FString::Printf(TEXT("%.3f"), GetTime()), *FPaths::Combine(SyncDir, Name));
}

double UVA_ComboGauntletController::GetTime() const
{
	return FPlatformTime::Seconds() - StartTime;
}

AVA_ComboTestCharacter* UVA_ComboGauntletController::GetLocalCharacter() const
{
	const APlayerController* PlayerController = GetFirstPlayerController();
	return PlayerController ? Cast<AVA_ComboTestCharacter>(PlayerController->GetPawn()) : nullptr;
}

UVA_GraphAsset* UVA_ComboGauntletController::LoadScenarioGraph() const
{
	const TCHAR* Path = Scenario == EVA_ComboGauntletScenario::Charge ? TEXT("/VA_ComboSequencerTests/Generated/CG_VA_Charge.CG_VA_Charge")
					  : Scenario == EVA_ComboGauntletScenario::Event  ? TEXT("/VA_ComboSequencerTests/Generated/CG_VA_Confirm.CG_VA_Confirm")
																	  : nullptr;
	return Path ? LoadObject<UVA_GraphAsset>(nullptr, Path) : nullptr;
}
