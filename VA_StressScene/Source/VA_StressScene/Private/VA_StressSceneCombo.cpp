// Copyright (c) 2026 Vanan Andreas.

#include "ActorComponents/VA_ComboComponent.h"
#include "Execution/VA_ComboExecutor_Montage.h"
#include "Graph/VA_GraphAsset.h"
#include "HAL/PlatformTime.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "VA_ComboProfiling.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestGameMode.h"
#include "VA_StressScene.h"

// VA.ComboStress.AIScale.PluginTimePerFrame with the same pawns, graph, frames and columns. The editor test learns GAS off or on from the plugins
// it runs with. The scene runs both in one build: first the test pawn with the native montage executor, then the GAS pawn.
namespace VA_StressScene
{
	namespace ComboScene
	{
		// 60 Hz frames: 2 s of warm-up, then 5 s measured
		constexpr float FrameSeconds = 1.f / 60.f;
		constexpr int32 WarmUpFrames = 120;
		constexpr int32 MeasuredFrames = 300;
		constexpr double PawnSpacing = 300.0;

		// A start that finds no target waits 0.5 s before the next try, as an AI that retries later would
		constexpr int32 RetryFrames = 30;

		// The plugin's game thread time per 60 Hz frame at 100 AI attackers below which no threading or Mass work is needed
		constexpr double BudgetMs = 0.5;

		// Native fixture of the VA_ComboSequencerGASTests plugin. A native class exists once its module loads.
		const TCHAR* GASPawnClassPath = TEXT("/Script/VA_ComboSequencerGASTestRuntime.VA_ComboTestCharacterGAS");
		const TCHAR* BasicGraphPath = TEXT("/VA_ComboSequencerTests/Generated/CG_VA_Basic.CG_VA_Basic");

		struct FScopeCost
		{
			const TCHAR* Name = nullptr;
			double CallsPerSecond = 0.0;
			double MsPerFrame = 0.0;
		};

		// The scopes that ran between two snapshots of FVA_ComboProfiling::GetScopeTotals, most expensive first. Entries keep their index, and
		// new names only append.
		TArray<FScopeCost> GetScopeCosts(
			const TArray<FVA_ComboProfiling::FScopeTotals>& Before, const TArray<FVA_ComboProfiling::FScopeTotals>& After, double Seconds, int32 Frames)
		{
			TArray<FScopeCost> Costs;
			for (int32 Index = 0; Index < After.Num(); ++Index)
			{
				const uint64 CallsBefore = Before.IsValidIndex(Index) ? Before[Index].NumCalls : 0;
				const double SecondsBefore = Before.IsValidIndex(Index) ? Before[Index].ExclusiveSeconds : 0.0;
				if (After[Index].NumCalls > CallsBefore)
				{
					Costs.Add({After[Index].Name, (After[Index].NumCalls - CallsBefore) / Seconds,
						(After[Index].ExclusiveSeconds - SecondsBefore) * 1000.0 / Frames});
				}
			}
			Costs.Sort([](const FScopeCost& A, const FScopeCost& B) { return A.MsPerFrame > B.MsPerFrame; });
			return Costs;
		}

		struct FAIScale
		{
			TArray<UVA_ComboComponent*> Combos;

			// Per combo, the first frame it may start again
			TArray<int32> NextStartFrames;
			int32 FailedStarts = 0;

			// One 60 Hz frame in milliseconds. Every combo that is not running clears its target and starts the graph again, so the first node of
			// each run queries targets.
			double RunFrame(FStressWorld& World, UVA_GraphAsset& Graph, int32 Frame)
			{
				PumpMessages();
				const uint64 Start = FPlatformTime::Cycles64();
				for (int32 Index = 0; Index < Combos.Num(); ++Index)
				{
					UVA_ComboComponent* Combo = Combos[Index];
					if (Combo->IsGraphRunning() || Frame < NextStartFrames[Index])
					{
						continue;
					}

					Combo->SetCurrentTarget(nullptr);
					Combo->TryStartGraph(&Graph);
					if (!Combo->IsGraphRunning())
					{
						NextStartFrames[Index] = Frame + RetryFrames;
						++FailedStarts;
					}
				}
				World.TickFrame(FrameSeconds);
				return FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - Start);
			}
		};

		// 25 to 200 pawns of PawnClass loop CG_VA_Basic, unpossessed, so they drive their combos as AI. With bNativeExecutor every pawn runs the
		// native montage executor, the one the plugin picks when the GAS bridge is not loaded. Mode names the rows: Core or GAS.
		bool RunAIScale(const TCHAR* Mode, UClass& PawnClass, bool bNativeExecutor, UVA_GraphAsset& Graph)
		{
			bool bPassed = true;
			for (const int32 NumPawns : {25, 50, 100, 200})
			{
				FAIScale Run;
				{
					FStressWorld World;
					FActorSpawnParameters SpawnParams;
					SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
					const FTransform FloorTransform(FRotator::ZeroRotator, FVector(0.0, 0.0, -50.0), FVector(100.0, 100.0, 1.0));
					World.Get().SpawnActor<AVA_ComboTestFloor>(AVA_ComboTestFloor::StaticClass(), FloorTransform, SpawnParams);

					const int32 Columns = FMath::CeilToInt32(FMath::Sqrt(static_cast<float>(NumPawns)));
					const int32 Rows = (NumPawns + Columns - 1) / Columns;

					// Each pawn faces the middle of the grid, so other pawns stand in its front half, where it looks for targets
					const FVector Middle(0.0, (1.0 + 0.5 * (Rows - 1)) * PawnSpacing, 100.0);
					for (int32 Index = 0; Index < NumPawns; ++Index)
					{
						const FVector Location((Index % Columns - 0.5 * (Columns - 1)) * PawnSpacing, (Index / Columns + 1) * PawnSpacing, 100.0);
						UVA_ComboComponent* Combo =
							World.Spawn<AVA_ComboTestCharacter>(Location, (Middle - Location).Rotation(), &PawnClass).GetComboComponent();
						if (bNativeExecutor)
						{
							Combo->SetExecutor(NewObject<UVA_ComboExecutor_Montage>(Combo));
						}
						Run.Combos.Add(Combo);
					}
					Run.NextStartFrames.Init(0, NumPawns);

					int32 Frame = 0;
					for (; Frame < WarmUpFrames; ++Frame)
					{
						Run.RunFrame(World, Graph, Frame);
					}

					const double PluginSecondsBefore = FVA_ComboProfiling::GetGameThreadSeconds();
					const uint64 StepsBefore = FVA_ComboProfiling::GetNumSteps();
					const uint64 QueriesBefore = FVA_ComboProfiling::GetNumTargetQueries();
					const TArray<FVA_ComboProfiling::FScopeTotals> ScopesBefore = FVA_ComboProfiling::GetScopeTotals();
					Run.FailedStarts = 0;
					TArray<double> FrameMs;
					FrameMs.Reserve(MeasuredFrames);
					double TotalMs = 0.0;
					for (; Frame < WarmUpFrames + MeasuredFrames; ++Frame)
					{
						TotalMs += FrameMs.Add_GetRef(Run.RunFrame(World, Graph, Frame));
					}
					const double PluginMs = (FVA_ComboProfiling::GetGameThreadSeconds() - PluginSecondsBefore) * 1000.0;
					const double Steps = static_cast<double>(FVA_ComboProfiling::GetNumSteps() - StepsBefore);
					const double Queries = static_cast<double>(FVA_ComboProfiling::GetNumTargetQueries() - QueriesBefore);
					const TArray<FScopeCost> ScopeCosts =
						GetScopeCosts(ScopesBefore, FVA_ComboProfiling::GetScopeTotals(), MeasuredFrames * FrameSeconds, MeasuredFrames);

					FrameMs.Sort();
					const double MeasuredSeconds = MeasuredFrames * FrameSeconds;
					const double FrameMsAverage = TotalMs / MeasuredFrames;
					const double FrameMsP95 = FrameMs[FMath::Min(MeasuredFrames - 1, FMath::FloorToInt32(MeasuredFrames * 0.95))];
					const double PluginMsPerFrame = PluginMs / MeasuredFrames;
					const double SharePercent = TotalMs > 0.0 ? 100.0 * PluginMs / TotalMs : 0.0;

					WriteRow(TEXT("AIScale"),
						TEXT("Mode,CPU,Pawns,FrameMsAverage,FrameMsP95,PluginMsPerFrame,PluginSharePercent,StepsPerSecond,TargetQueriesPerSecond,")
							TEXT("FailedStartsPerSecond"),
						FString::Printf(TEXT("%s,%s,%d,%.3f,%.3f,%.4f,%.1f,%.1f,%.1f,%.1f"), Mode, *GetQuotedCPU(), NumPawns, FrameMsAverage, FrameMsP95,
							PluginMsPerFrame, SharePercent, Steps / MeasuredSeconds, Queries / MeasuredSeconds, Run.FailedStarts / MeasuredSeconds));
					Log(TEXT("AIScale"),
						FString::Printf(TEXT("%s, %d pawns: frame %.3f ms (p95 %.3f ms), plugin %.4f ms per 60 Hz frame (%.1f%% of the frame), %.1f steps/s, ")
											TEXT("%.1f target queries/s, %.1f failed starts/s"),
							Mode, NumPawns, FrameMsAverage, FrameMsP95, PluginMsPerFrame, SharePercent, Steps / MeasuredSeconds, Queries / MeasuredSeconds,
							Run.FailedStarts / MeasuredSeconds));

					TArray<FString> TopScopes;
					for (const FScopeCost& Cost : ScopeCosts)
					{
						const double ScopeSharePercent = PluginMsPerFrame > 0.0 ? 100.0 * Cost.MsPerFrame / PluginMsPerFrame : 0.0;
						WriteRow(TEXT("AIScaleScopes"), TEXT("Mode,CPU,Pawns,Scope,CallsPerSecond,ExclusiveMsPerFrame,PluginSharePercent"),
							FString::Printf(TEXT("%s,%s,%d,%s,%.1f,%.4f,%.1f"), Mode, *GetQuotedCPU(), NumPawns, Cost.Name, Cost.CallsPerSecond,
								Cost.MsPerFrame, ScopeSharePercent));
						if (TopScopes.Num() < 5)
						{
							TopScopes.Add(FString::Printf(TEXT("%s %.4f ms (%.0f%%)"), Cost.Name, Cost.MsPerFrame, ScopeSharePercent));
						}
					}
					Log(TEXT("AIScale"),
						FString::Printf(TEXT("%s, %d pawns, most expensive scopes: %s"), Mode, NumPawns, *FString::Join(TopScopes, TEXT(", "))));

					if (NumPawns == 100)
					{
						Log(TEXT("AIScale"),
							FString::Printf(TEXT("%s decision: the plugin takes %.4f ms per 60 Hz frame at 100 AI attackers, %s the %.1f ms budget. The most ")
												TEXT("expensive scope is %s."),
								Mode, PluginMsPerFrame, PluginMsPerFrame < BudgetMs ? TEXT("under") : TEXT("over"), BudgetMs,
								ScopeCosts.IsEmpty() ? TEXT("none") : ScopeCosts[0].Name));
					}

					// Each pawn starts nodes for the whole 5 s, so fewer steps than pawns means runs stopped for good
					if (Steps < NumPawns)
					{
						bPassed = Fail(FString::Printf(TEXT("%s, %d pawns started %.0f steps"), Mode, NumPawns, Steps));
					}
				}
				CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			}
			return bPassed;
		}
	} // namespace ComboScene

	bool RunCombo()
	{
		using namespace ComboScene;

		// A game's garbage collection frees loaded assets that nothing references, which the editor's keeps as standalone, and the scene collects
		// garbage after each world
		const TStrongObjectPtr<UVA_GraphAsset> Basic(LoadObject<UVA_GraphAsset>(nullptr, BasicGraphPath));
		if (!Basic)
		{
			return Fail(FString::Printf(TEXT("%s does not load"), BasicGraphPath));
		}

		const bool bCorePassed = RunAIScale(TEXT("Core"), *AVA_ComboTestCharacter::StaticClass(), true, *Basic);
		UClass* GASPawnClass = TSoftClassPtr<APawn>(FSoftObjectPath(GASPawnClassPath)).Get();
		if (!GASPawnClass)
		{
			Log(TEXT("AIScale"), TEXT("the GAS pawn is not loaded, so the GAS rows are left out. The VA_ComboSequencerGASTests plugin adds it."));
			return bCorePassed;
		}
		const bool bGASPassed = RunAIScale(TEXT("GAS"), *GASPawnClass, false, *Basic);
		return bCorePassed && bGASPassed;
	}
} // namespace VA_StressScene
