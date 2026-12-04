// Copyright (c) 2026 Vanan Andreas.

#include "ActorComponents/VA_ComboComponent.h"
#include "CQTest.h"
#include "Graph/VA_GraphAsset.h"
#include "HAL/PlatformTime.h"
#include "Net/VA_ComboStep.h"
#include "UObject/SoftObjectPtr.h"
#include "VA_ComboProfiling.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestStress.h"
#include "VA_ComboTestWorld.h"

// Measurements for the step 16 decision on threading and Mass. RunComboTests.ps1 -Suite Stress runs them with GAS off and on. The prefix
// VA.ComboStress keeps them out of the StartsWith:VA.ComboSequencer filter of the Gauntlet editor session. CQTest registers a test under its
// class name alone, so the class names differ from every other test class.
namespace VA_ComboStressTests
{
	using namespace VA_ComboTests;

	constexpr EAutomationTestFlags StressTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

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

	UClass* GetStressPawnClass()
	{
		UClass* GASPawnClass = TSoftClassPtr<APawn>(FSoftObjectPath(GASPawnClassPath)).Get();
		return GASPawnClass ? GASPawnClass : AVA_ComboTestCharacter::StaticClass();
	}

	struct FScopeCost
	{
		const TCHAR* Name = nullptr;
		double CallsPerSecond = 0.0;
		double MsPerFrame = 0.0;
	};

	// The scopes that ran between two snapshots of FVA_ComboProfiling::GetScopeTotals, most expensive first. Entries keep their index, and new
	// names only append.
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
				Costs.Add(
					{After[Index].Name, (After[Index].NumCalls - CallsBefore) / Seconds, (After[Index].ExclusiveSeconds - SecondsBefore) * 1000.0 / Frames});
			}
		}
		Costs.Sort([](const FScopeCost& A, const FScopeCost& B) { return A.MsPerFrame > B.MsPerFrame; });
		return Costs;
	}

	TEST_CLASS_WITH_FLAGS(AIScale, "VA.ComboStress", StressTestFlags)
	{
		TArray<UVA_ComboComponent*> Combos;

		// Per combo, the first frame it may start again
		TArray<int32> NextStartFrames;
		int32 FailedStarts = 0;

		// One 60 Hz frame in milliseconds. Every combo that is not running clears its target and starts the graph again, so the first node of
		// each run queries targets.
		double RunFrame(FTestWorld & World, UVA_GraphAsset & Graph, int32 Frame)
		{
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
			World.Tick(FrameSeconds);
			return FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - Start);
		}

		// Unpossessed test pawns, which drive their combos as AI, loop CG_VA_Basic in a 60 Hz test world, 25 to 200 of them. With the GAS bridge
		// they are GAS pawns whose nodes run as abilities. Reports the frame time, the plugin's own time per frame and its share, the steps,
		// target queries and failed starts per second, and the time of each plugin scope.
		TEST_METHOD(PluginTimePerFrame)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			UClass* PawnClass = GetStressPawnClass();

			for (const int32 NumPawns : {25, 50, 100, 200})
			{
				FTestWorld World;
				World.SpawnFloor();
				Combos.Reset(NumPawns);
				const int32 Columns = FMath::CeilToInt32(FMath::Sqrt(static_cast<float>(NumPawns)));
				const int32 Rows = (NumPawns + Columns - 1) / Columns;

				// Each pawn faces the middle of the grid, so other pawns stand in its front half, where it looks for targets
				const FVector Middle(0.0, (1.0 + 0.5 * (Rows - 1)) * PawnSpacing, 100.0);
				for (int32 Index = 0; Index < NumPawns; ++Index)
				{
					const FVector Location((Index % Columns - 0.5 * (Columns - 1)) * PawnSpacing, (Index / Columns + 1) * PawnSpacing, 100.0);
					Combos.Add(World.SpawnCharacter(Location, (Middle - Location).Rotation(), PawnClass).GetComboComponent());
				}
				NextStartFrames.Init(0, NumPawns);

				int32 Frame = 0;
				for (; Frame < WarmUpFrames; ++Frame)
				{
					RunFrame(World, *Basic, Frame);
				}

				const double PluginSecondsBefore = FVA_ComboProfiling::GetGameThreadSeconds();
				const uint64 StepsBefore = FVA_ComboProfiling::GetNumSteps();
				const uint64 QueriesBefore = FVA_ComboProfiling::GetNumTargetQueries();
				const TArray<FVA_ComboProfiling::FScopeTotals> ScopesBefore = FVA_ComboProfiling::GetScopeTotals();
				FailedStarts = 0;
				TArray<double> FrameMs;
				FrameMs.Reserve(MeasuredFrames);
				double TotalMs = 0.0;
				for (; Frame < WarmUpFrames + MeasuredFrames; ++Frame)
				{
					TotalMs += FrameMs.Add_GetRef(RunFrame(World, *Basic, Frame));
				}
				const double PluginMs = (FVA_ComboProfiling::GetGameThreadSeconds() - PluginSecondsBefore) * 1000.0;
				const double Steps = static_cast<double>(FVA_ComboProfiling::GetNumSteps() - StepsBefore);
				const double Queries = static_cast<double>(FVA_ComboProfiling::GetNumTargetQueries() - QueriesBefore);

				FrameMs.Sort();
				const double MeasuredSeconds = MeasuredFrames * FrameSeconds;
				const double FrameMsAverage = TotalMs / MeasuredFrames;
				const double FrameMsP95 = FrameMs[FMath::Min(MeasuredFrames - 1, FMath::FloorToInt32(MeasuredFrames * 0.95))];
				const double PluginMsPerFrame = PluginMs / MeasuredFrames;
				const double SharePercent = TotalMs > 0.0 ? 100.0 * PluginMs / TotalMs : 0.0;

				WriteStressRow(TEXT("AIScale"),
					TEXT("Pawns,FrameMsAverage,FrameMsP95,PluginMsPerFrame,PluginSharePercent,StepsPerSecond,TargetQueriesPerSecond,FailedStartsPerSecond"),
					FString::Printf(TEXT("%d,%.3f,%.3f,%.4f,%.1f,%.1f,%.1f,%.1f"), NumPawns, FrameMsAverage, FrameMsP95, PluginMsPerFrame, SharePercent,
						Steps / MeasuredSeconds, Queries / MeasuredSeconds, FailedStarts / MeasuredSeconds));
				LogStress(TEXT("AIScale"),
					FString::Printf(TEXT("%d pawns: frame %.3f ms (p95 %.3f ms), plugin %.4f ms per 60 Hz frame (%.1f%% of the frame), %.1f steps/s, ")
										TEXT("%.1f target queries/s, %.1f failed starts/s"),
						NumPawns, FrameMsAverage, FrameMsP95, PluginMsPerFrame, SharePercent, Steps / MeasuredSeconds, Queries / MeasuredSeconds,
						FailedStarts / MeasuredSeconds));

				const TArray<FScopeCost> ScopeCosts = GetScopeCosts(ScopesBefore, FVA_ComboProfiling::GetScopeTotals(), MeasuredSeconds, MeasuredFrames);
				TArray<FString> TopScopes;
				for (const FScopeCost& Cost : ScopeCosts)
				{
					const double ScopeSharePercent = PluginMsPerFrame > 0.0 ? 100.0 * Cost.MsPerFrame / PluginMsPerFrame : 0.0;
					WriteStressRow(TEXT("AIScaleScopes"), TEXT("Pawns,Scope,CallsPerSecond,ExclusiveMsPerFrame,PluginSharePercent"),
						FString::Printf(TEXT("%d,%s,%.1f,%.4f,%.1f"), NumPawns, Cost.Name, Cost.CallsPerSecond, Cost.MsPerFrame, ScopeSharePercent));
					if (TopScopes.Num() < 5)
					{
						TopScopes.Add(FString::Printf(TEXT("%s %.4f ms (%.0f%%)"), Cost.Name, Cost.MsPerFrame, ScopeSharePercent));
					}
				}
				LogStress(TEXT("AIScale"), FString::Printf(TEXT("%d pawns, most expensive scopes: %s"), NumPawns, *FString::Join(TopScopes, TEXT(", "))));

				if (NumPawns == 100)
				{
					LogStress(TEXT("AIScale"),
						FString::Printf(TEXT("decision: the plugin takes %.4f ms per 60 Hz frame at 100 AI attackers, %s the %.1f ms budget. The most ")
											TEXT("expensive scope is %s."),
							PluginMsPerFrame, PluginMsPerFrame < BudgetMs ? TEXT("under") : TEXT("over"), BudgetMs,
							ScopeCosts.IsEmpty() ? TEXT("none") : ScopeCosts[0].Name));
				}

				// Each pawn starts nodes for the whole 5 s, so fewer steps than pawns means runs stopped for good
				ASSERT_THAT(IsTrue(Steps >= NumPawns, FString::Printf(TEXT("%d pawns started %.0f steps"), NumPawns, Steps)));
			}
		}
	};

	TEST_CLASS_WITH_FLAGS(ServerValidation, "VA.ComboStress", StressTestFlags)
	{
		struct FStepCost
		{
			uint64 ValidateCycles = 0;
			uint64 AcceptCycles = 0;
			int32 NumSteps = 0;
			FString FirstRejection;
		};

		// ValidateStep, then AcceptStep, on each step in order with Target, as Server_ExecuteStep does with a remote player's step
		static void RunSteps(UVA_ComboComponent & Combo, AActor * Target, TArrayView<FVA_ComboStep> Steps, FStepCost & Cost)
		{
			for (FVA_ComboStep& Step : Steps)
			{
				++Step.Data.StepId;
				Step.Target = Target;
				const TCHAR* Reason = nullptr;
				const uint64 Start = FPlatformTime::Cycles64();
				const bool bValid = Combo.ValidateStep(Step, &Reason);
				const uint64 Validated = FPlatformTime::Cycles64();
				if (bValid)
				{
					Combo.AcceptStep(Step);
				}
				Cost.ValidateCycles += Validated - Start;
				Cost.AcceptCycles += FPlatformTime::Cycles64() - Validated;
				++Cost.NumSteps;
				if (!bValid && Cost.FirstRejection.IsEmpty())
				{
					Cost.FirstRejection = Reason ? Reason : TEXT("rejected without a reason");
				}
			}
		}

		static void Report(const TCHAR* Steps, const FStepCost& Cost)
		{
			const double ValidateMicroseconds = FPlatformTime::ToMilliseconds64(Cost.ValidateCycles) * 1000.0 / FMath::Max(Cost.NumSteps, 1);
			const double AcceptMicroseconds = FPlatformTime::ToMilliseconds64(Cost.AcceptCycles) * 1000.0 / FMath::Max(Cost.NumSteps, 1);
			WriteStressRow(TEXT("ServerValidation"), TEXT("Steps,Count,ValidateMicroseconds,AcceptMicroseconds"),
				FString::Printf(TEXT("%s,%d,%.3f,%.3f"), Steps, Cost.NumSteps, ValidateMicroseconds, AcceptMicroseconds));
			LogStress(TEXT("ServerValidation"), FString::Printf(TEXT("%s: %d steps, ValidateStep %.3f us, AcceptStep %.3f us"), Steps, Cost.NumSteps,
													ValidateMicroseconds, AcceptMicroseconds));
		}

		// The server copies of 100 remote players' pawns take the steps of CG_VA_Basic (A, B and C) and of a link (A of CG_VA_Link, then F1 of
		// CG_VA_LinkTarget) for 200 rounds, each step aimed at a neighbour 3 m away. Timing stays on with a tolerance no step reaches, so its cost
		// counts. Reports the microseconds per ValidateStep and per AcceptStep.
		TEST_METHOD(StepCost)
		{
			constexpr int32 NumComponents = 100;
			constexpr int32 NumRounds = 200;
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			UVA_GraphAsset* Link = LoadGraph(TEXT("CG_VA_Link"));
			UVA_GraphAsset* LinkTarget = LoadGraph(TEXT("CG_VA_LinkTarget"));
			ASSERT_THAT(IsTrue(Basic && Link && LinkTarget));

			// A 10 x 10 grid. The world does not tick, so the pawns stay where they spawn.
			FTestWorld World;
			TArray<UVA_ComboComponent*> Combos;
			Combos.Reserve(NumComponents);
			for (int32 Index = 0; Index < NumComponents; ++Index)
			{
				AVA_ComboTestCharacter& Pawn = World.SpawnCharacter(FVector((Index % 10) * PawnSpacing, (Index / 10) * PawnSpacing, 100.0));
				PossessAsRemotePlayer(Pawn);
				UVA_ComboComponent* Combo = Pawn.GetComboComponent();
				Combo->AddComboAsset(Link);
				Combo->StepTimingTolerance = 1.0e9f;
				Combos.Add(Combo);
			}

			const int32 A = FindNode(*Basic, TEXT("A"));
			const int32 B = FindNode(*Basic, TEXT("B"));
			TArray<FVA_ComboStep> BasicSteps = {MakeStep(Basic, FindNodeOfType(*Basic, EVA_GraphNodeType::StartNode), A, 0), MakeStep(Basic, A, B, 0),
				MakeStep(Basic, B, FindNode(*Basic, TEXT("C")), 0)};
			const int32 LinkA = FindNode(*Link, TEXT("A"));
			FVA_ComboStep ToF1 = MakeStep(LinkTarget, LinkA, FindNode(*LinkTarget, TEXT("F1")), 0);
			ToF1.OriginGraphAsset = Link;
			TArray<FVA_ComboStep> LinkSteps = {MakeStep(Link, FindNodeOfType(*Link, EVA_GraphNodeType::StartNode), LinkA, 0), ToF1};

			FStepCost BasicCost;
			FStepCost LinkCost;
			for (int32 Round = 0; Round < NumRounds; ++Round)
			{
				// Pawns 2k and 2k + 1 aim at each other
				for (int32 Index = 0; Index < NumComponents; ++Index)
				{
					RunSteps(*Combos[Index], Combos[Index ^ 1]->GetOwner(), BasicSteps, BasicCost);
				}
				for (int32 Index = 0; Index < NumComponents; ++Index)
				{
					RunSteps(*Combos[Index], Combos[Index ^ 1]->GetOwner(), LinkSteps, LinkCost);
				}
			}

			Report(TEXT("CG_VA_Basic A B C"), BasicCost);
			Report(TEXT("CG_VA_Link A then F1"), LinkCost);
			ASSERT_THAT(IsTrue(BasicCost.FirstRejection.IsEmpty(), BasicCost.FirstRejection));
			ASSERT_THAT(IsTrue(LinkCost.FirstRejection.IsEmpty(), LinkCost.FirstRejection));
		}
	};
} // namespace VA_ComboStressTests
