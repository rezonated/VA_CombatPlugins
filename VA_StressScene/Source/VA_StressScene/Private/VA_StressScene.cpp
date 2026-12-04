// Copyright (c) 2026 Vanan Andreas.

#include "VA_StressScene.h"

#include "Async/TaskGraphInterfaces.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY(LogVA_StressScene);

namespace VA_StressScene
{
	FStressWorld::FStressWorld()
	{
		// The world that CQTest's FActorTestSpawner makes for the editor stress tests
		const FName Name = MakeUniqueObjectName(nullptr, UWorld::StaticClass(), TEXT("VA_StressWorld"), EUniqueObjectNameOptions::GloballyUnique);
		FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
		World = UWorld::CreateWorld(EWorldType::Game, false, Name, GetTransientPackage());
		check(World);
		World->AddToRoot();
		Context.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());

		// Without a game mode, the world settings dispatch BeginPlay, and actors spawned later begin play at once
		World->GetWorldSettings()->NotifyBeginPlay();
	}

	FStressWorld::~FStressWorld()
	{
		World->EndPlay(EEndPlayReason::Quit);
		GEngine->ShutdownWorldNetDriver(World);
		World->DestroyWorld(true);
		World->SetPhysicsScene(nullptr);
		GEngine->DestroyWorldContext(World);
		World->RemoveFromRoot();
	}

	void FStressWorld::TickFrame(float DeltaTime)
	{
		++GFrameCounter;
		World->Tick(LEVELTICK_All, DeltaTime);
	}

	void FStressWorld::Tick(float Seconds, float FrameTime)
	{
		for (float Elapsed = 0.f; Elapsed < Seconds - UE_KINDA_SMALL_NUMBER; Elapsed += FrameTime)
		{
			TickFrame(FrameTime);
		}
	}

	void PumpMessages()
	{
		FPlatformApplicationMisc::PumpMessages(true);
	}

	void WriteRow(const TCHAR* File, const TCHAR* Header, const FString& Row)
	{
		FString Directory;
		if (!FParse::Value(FCommandLine::Get(), TEXT("VAStressDir="), Directory))
		{
			Directory = FPaths::ProjectSavedDir() / TEXT("VA_StressScene");
		}

		const FString Path = Directory / FString(File) + TEXT(".csv");
		FString Text;
		if (!IFileManager::Get().FileExists(*Path))
		{
			Text = FString(Header) + LINE_TERMINATOR;
		}
		Text += Row + LINE_TERMINATOR;
		FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceAnsi, &IFileManager::Get(), FILEWRITE_Append);
	}

	FString GetQuotedCPU()
	{
		return FString::Printf(TEXT("\"%s\""), *FPlatformMisc::GetCPUBrand().TrimStartAndEnd());
	}

	void Log(const TCHAR* Name, const FString& Text)
	{
		UE_LOG(LogVA_StressScene, Display, TEXT("VA_STRESS_SCENE %s: %s"), Name, *Text);
	}

	bool Fail(const FString& Text)
	{
		UE_LOG(LogVA_StressScene, Error, TEXT("VA_STRESS_SCENE check failed: %s"), *Text);
		WriteRow(TEXT("SceneFailures"), TEXT("Check"), FString::Printf(TEXT("\"%s\""), *Text));
		return false;
	}

	namespace
	{
		bool Run()
		{
			const double StartSeconds = FPlatformTime::Seconds();
			const int32 NumCores = FPlatformMisc::NumberOfCores();
			const int32 NumLogicalProcessors = FPlatformMisc::NumberOfCoresIncludingHyperthreads();
			const int32 NumWorkers = FTaskGraphInterface::Get().GetNumWorkerThreads();
			const TCHAR* Configuration = LexToString(FApp::GetBuildConfiguration());
			Log(TEXT("Start"), FString::Printf(TEXT("%s, %d cores, %d logical processors, %d task graph workers, %s %s"), *GetQuotedCPU(), NumCores,
								   NumLogicalProcessors, NumWorkers, FPlatformMisc::GetUBTPlatform(), Configuration));

			const bool bComboPassed = RunCombo();
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			const bool bTracerPassed = RunTracer();
			const bool bPassed = bComboPassed && bTracerPassed;
			const double Minutes = (FPlatformTime::Seconds() - StartSeconds) / 60.0;

			// Shipping builds have no log, so the summary also goes to a file
			WriteRow(TEXT("Scene"), TEXT("Platform,Configuration,CPU,Cores,LogicalProcessors,Workers,Result,Minutes"),
				FString::Printf(TEXT("%s,%s,%s,%d,%d,%d,%s,%.2f"), FPlatformMisc::GetUBTPlatform(), Configuration, *GetQuotedCPU(), NumCores,
					NumLogicalProcessors, NumWorkers, bPassed ? TEXT("passed") : TEXT("failed"), Minutes));
			Log(TEXT("End"), FString::Printf(TEXT("%s after %.1f min"), bPassed ? TEXT("passed") : TEXT("failed"), Minutes));
			return bPassed;
		}
	} // namespace
} // namespace VA_StressScene

class FVA_StressSceneModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		if (!FParse::Param(FCommandLine::Get(), TEXT("VAStressScene")))
		{
			return;
		}

		// The scene runs in the game's first frame, once the engine and the game's own world are up
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[](float)
			{
				// Windows drops the code of a graceful exit (WinMain returns GuardedMain's result), so a failed scene exits at once, after the log
				// is flushed
				const bool bPassed = VA_StressScene::Run();
				FPlatformMisc::RequestExitWithStatus(!bPassed, bPassed ? 0 : 1);
				return false;
			}));
	}
};

IMPLEMENT_MODULE(FVA_StressSceneModule, VA_StressScene)
