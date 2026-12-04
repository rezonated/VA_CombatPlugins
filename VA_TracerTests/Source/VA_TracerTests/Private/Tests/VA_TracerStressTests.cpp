// Copyright (c) 2026 Vanan Andreas.

#include "Animation/AnimMontage.h"
#include "Async/TaskGraphInterfaces.h"
#include "CQTest.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "UObject/StrongObjectPtr.h"
#include "VA_TracerComponent.h"
#include "VA_TracerTestActors.h"
#include "VA_TracerTestWorld.h"

// Measurements for the step 18 decisions on the default backend and VA.Tracer.ParallelMinSweeps. RunComboTests.ps1 -Suite Stress runs them
// once. The prefix VA.TracerStress keeps them out of the Tracer suite's VA.Tracer. filter. They fail on wrong hits, not on time.
namespace VA_TracerStressTests
{
	using namespace VA_TracerTesting;

	constexpr float FrameSeconds = 1.f / 60.f;

	// A rig turns its sword 90 degrees in this many frames, as in the unit tests
	constexpr int32 SwingFrames = 15;

	// Rigs and fighters stand this far apart, beyond the reach of each other's swords
	constexpr double Spacing = 300.0;

	constexpr int32 TargetsPerRig = 10;
	constexpr int32 TipPathPoints = 6;

	// The tracer's game thread time per 60 Hz frame at 100 open windows that the default backend must stay within, as in step 16
	constexpr double BudgetMs = 0.5;

	// Appends a row to <directory>/<File>.csv, with the header first when the file is new. The directory is the -VAStressDir= argument or
	// Saved/VA_ComboStress. Each row starts with the CPU and the task graph's worker threads, so the columns are "CPU,Workers," and Header.
	void WriteRow(const TCHAR* File, const TCHAR* Header, const FString& Row)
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
			Text = FString(TEXT("CPU,Workers,")) + Header + LINE_TERMINATOR;
		}
		Text += FString::Printf(TEXT("\"%s\",%d,%s"), *FPlatformMisc::GetCPUBrand().TrimStartAndEnd(), FTaskGraphInterface::Get().GetNumWorkerThreads(), *Row);
		Text += LINE_TERMINATOR;
		FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceAnsi, &IFileManager::Get(), FILEWRITE_Append);
	}

	// Logs "VA_TRACER_STRESS <Name>: <Text>" at Display level
	void LogStress(const TCHAR* Name, const FString& Text)
	{
		UE_LOG(LogVA_TracerTests, Display, TEXT("VA_TRACER_STRESS %s: %s"), Name, *Text);
	}

	FString GetBackendName(EVA_TraceBackend Backend)
	{
		return StaticEnum<EVA_TraceBackend>()->GetNameStringByValue(static_cast<int64>(Backend));
	}

	// The tracer's game thread milliseconds of each measured frame, and its totals over them
	struct FTracerSample
	{
		TArray<double> FrameMs;
		FVA_TracerStats Start;
		FVA_TracerStats End;
		float FrameTime = FrameSeconds;

		// Game thread time of the OpenWindow calls, and their count
		double OpenMs = 0.0;
		int32 NumOpened = 0;

		void Begin(FTracerTestWorld& World, float InFrameTime)
		{
			FrameTime = InFrameTime;
			Start = UVA_TracerComponent::GetWorldStats(&World.Get());
			End = Start;
		}

		void Tick(FTracerTestWorld& World)
		{
			const double Before = UVA_TracerComponent::GetWorldStats(&World.Get()).GameThreadSeconds;
			World.TickFrame(FrameTime);
			End = UVA_TracerComponent::GetWorldStats(&World.Get());
			FrameMs.Add((End.GameThreadSeconds - Before) * 1000.0);
		}

		double GetTotalMs() const
		{
			double Total = 0.0;
			for (const double Ms : FrameMs)
			{
				Total += Ms;
			}
			return Total;
		}

		double GetAverageMs() const { return FrameMs.IsEmpty() ? 0.0 : GetTotalMs() / FrameMs.Num(); }

		// The time that Percent of the frames stay within
		double GetPercentileMs(double Percent) const
		{
			if (FrameMs.IsEmpty())
			{
				return 0.0;
			}
			TArray<double> Sorted = FrameMs;
			Sorted.Sort();
			return Sorted[FMath::Clamp(FMath::CeilToInt32(Percent / 100.0 * Sorted.Num()) - 1, 0, Sorted.Num() - 1)];
		}

		double GetSeconds() const { return FrameMs.Num() * static_cast<double>(FrameTime); }
		uint64 GetSweeps() const { return End.NumSweeps - Start.NumSweeps; }
		uint64 GetHits() const { return End.NumHits - Start.NumHits; }
		double GetSweepsPerFrame() const { return FrameMs.IsEmpty() ? 0.0 : static_cast<double>(GetSweeps()) / FrameMs.Num(); }
		double GetMicrosecondsPerSweep() const { return GetSweeps() > 0 ? GetTotalMs() * 1000.0 / GetSweeps() : 0.0; }
		double GetHitsPerSecond() const { return FrameMs.IsEmpty() ? 0.0 : GetHits() / GetSeconds(); }
		double GetMicrosecondsPerOpen() const { return NumOpened > 0 ? OpenMs * 1000.0 / NumOpened : 0.0; }
	};

	// A point at Yaw degrees and Radius cm from a rig's pivot
	FVector ArcPoint(double Yaw, double Radius)
	{
		const double Radians = FMath::DegreesToRadians(Yaw);
		return FVector(Radius * FMath::Cos(Radians), Radius * FMath::Sin(Radians), 0.0);
	}

	// NumRigs rigs in a grid, each with ten targets on its sword's path: at 15, 30, 45, 60 and 75 degrees, 40 and 100 cm from its pivot. The
	// target indices count up from 0 across the rigs.
	TArray<AVA_TracerTestRig*> SpawnRigField(FTracerTestWorld& World, int32 NumRigs)
	{
		TArray<AVA_TracerTestRig*> Rigs;
		const int32 Columns = FMath::CeilToInt32(FMath::Sqrt(static_cast<float>(NumRigs)));
		for (int32 RigIndex = 0; RigIndex < NumRigs; ++RigIndex)
		{
			const FVector Location((RigIndex % Columns) * Spacing, (RigIndex / Columns) * Spacing, 0.0);
			Rigs.Add(&World.Spawn<AVA_TracerTestRig>(Location));
			int32 TargetIndex = RigIndex * TargetsPerRig;
			for (int32 Angle = 15; Angle <= 75; Angle += 15)
			{
				for (const double Radius : {40.0, 100.0})
				{
					World.Spawn<AVA_TracerTestTarget>(Location + ArcPoint(Angle, Radius)).Index = TargetIndex++;
				}
			}
		}
		return Rigs;
	}

	// A sword of five 5 cm spheres at 20, 40, 60, 80 and 100 cm along the rig's sword
	FVA_TraceSettings MakeRigSword()
	{
		FVA_TraceShapeSettings Line = MakeShape(EVA_TraceShape::Sphere, SwordTag, BaseSocket, TipSocket, 5.f);
		Line.ExtraPoints = 3;
		return MakeSettings(Line);
	}

	// One swing of the rigs: each opens a window at yaw 0, turns its sword to 90 degrees over SwingFrames frames and closes the window on the
	// last. Sample measures the frames and the OpenWindow calls when it is set.
	void SwingRigs(FTracerTestWorld& World, TConstArrayView<AVA_TracerTestRig*> Rigs, const FVA_TraceSettings& Settings, FTracerSample* Sample)
	{
		TArray<int32> WindowIds;
		WindowIds.Reserve(Rigs.Num());
		const double OpenStart = FPlatformTime::Seconds();
		for (AVA_TracerTestRig* Rig : Rigs)
		{
			Rig->SetYaw(0.0);
			WindowIds.Add(Rig->Tracer->OpenWindow(Settings, FGameplayTag(), Rig->Pivot));
		}
		if (Sample)
		{
			Sample->OpenMs += (FPlatformTime::Seconds() - OpenStart) * 1000.0;
			Sample->NumOpened += Rigs.Num();
		}

		for (int32 Frame = 0; Frame <= SwingFrames; ++Frame)
		{
			for (int32 Index = 0; Frame > 0 && Index < Rigs.Num(); ++Index)
			{
				Rigs[Index]->SetYaw(90.0 * Frame / SwingFrames);
				if (Frame == SwingFrames)
				{
					Rigs[Index]->Tracer->CloseWindow(WindowIds[Index]);
				}
			}
			if (Sample)
			{
				Sample->Tick(World);
			}
			else
			{
				World.TickFrame(FrameSeconds);
			}
		}
	}

	struct FBackendRun
	{
		FTracerSample Sample;

		// The indices of the targets hit, ascending. A target is listed once per swing that hit it.
		TArray<int32> HitTargets;
	};

	// Swings the rigs with the backend, one swing to warm up and then NumSwings measured, every frame through the backend
	// (VA.Tracer.ParallelMinSweeps 0). Three frames after the last swing let async hits arrive.
	FBackendRun RunBackend(FTracerTestWorld& World, TConstArrayView<AVA_TracerTestRig*> Rigs, EVA_TraceBackend Backend, int32 NumSwings)
	{
		const FScopedConsoleValue MinSweeps(TEXT("VA.Tracer.ParallelMinSweeps"), 0);
		const FScopedConsoleValue BackendValue(TEXT("VA.Tracer.Backend"), static_cast<int32>(Backend));
		const FVA_TraceSettings Settings = MakeRigSword();
		FBackendRun Run;
		FTracerHitLog Hits;
		SwingRigs(World, Rigs, Settings, nullptr);
		Run.Sample.Begin(World, FrameSeconds);

		// An Unreal Insights region per run, for TimingInsights.ExportTimerStatistics -region=
		const FString Region = FString::Printf(TEXT("TracerStress_Rigs%d_%s"), Rigs.Num(), *GetBackendName(Backend));
		TRACE_BEGIN_REGION(*Region);
		for (int32 Swing = 0; Swing < NumSwings; ++Swing)
		{
			SwingRigs(World, Rigs, Settings, &Run.Sample);
		}
		TRACE_END_REGION(*Region);
		World.Tick(3.f * FrameSeconds, FrameSeconds);

		for (const FTracerHitLog::FEntry& Entry : Hits.Entries)
		{
			const AVA_TracerTestTarget* Target = Cast<AVA_TracerTestTarget>(Entry.Actor.Get());
			Run.HitTargets.Add(Target ? Target->Index : INDEX_NONE);
		}
		Run.HitTargets.Sort();
		return Run;
	}

	// Empty when the lists match, otherwise their sizes and the first difference
	FString DescribeDifference(const TArray<int32>& Expected, const TArray<int32>& Actual)
	{
		if (Expected == Actual)
		{
			return FString();
		}
		int32 Index = 0;
		while (Index < Expected.Num() && Index < Actual.Num() && Expected[Index] == Actual[Index])
		{
			++Index;
		}
		return FString::Printf(TEXT("%d hits against %d, first difference at %d: target %d against %d"), Actual.Num(), Expected.Num(), Index,
			Actual.IsValidIndex(Index) ? Actual[Index] : INDEX_NONE, Expected.IsValidIndex(Index) ? Expected[Index] : INDEX_NONE);
	}

	// Five 4 cm spheres from the hand to the tip of the fighter's sword
	FVA_TraceSettings MakeFighterSword()
	{
		FVA_TraceShapeSettings Blade = MakeShape(EVA_TraceShape::Sphere, SwordTag, BaseSocket, TipSocket, 4.f);
		Blade.ExtraPoints = 3;
		return MakeSettings(Blade);
	}

	// Where the sword's tip is at TipPathPoints times spread over the window from Start to End, for a fighter at the origin
	TArray<FVector> RecordTipPath(UAnimMontage& Montage, float Start, float End)
	{
		constexpr float RecordFrame = 1.f / 240.f;
		FTracerTestWorld World;
		AVA_TracerTestFighter& Fighter = World.Spawn<AVA_TracerTestFighter>(FVector::ZeroVector);
		World.TickFrame(RecordFrame);
		Fighter.PlayMontage(Montage);

		TArray<FVector> Points;
		const int32 MaxFrames = FMath::CeilToInt32(Montage.GetPlayLength() / RecordFrame) + 10;
		for (int32 Frame = 0; Frame < MaxFrames && Points.Num() < TipPathPoints; ++Frame)
		{
			World.TickFrame(RecordFrame);
			const float Position = Fighter.GetMontagePosition(Montage);
			if (Position < 0.f)
			{
				break;
			}
			if (Position >= Start + (Points.Num() + 0.5f) * (End - Start) / TipPathPoints)
			{
				Points.Add(Fighter.Sword->GetSocketLocation(TipSocket));
			}
		}
		return Points;
	}

	TEST_CLASS_WITH_FLAGS(TracerStress, "VA.TracerStress", TracerTestFlags)
	{
		TStrongObjectPtr<UAnimMontage> TraceMontage;
		TStrongObjectPtr<UAnimMontage> JogMontage;
		float WindowStart = 0.f;
		float WindowEnd = 0.f;
		TArray<FVector> TipPath;

		// The jog montage with a VA Trace Window over 10 to 90 % of it and without one, and the sword tip's path in the window. False when the
		// sandbox's mannequin content is missing.
		bool PrepareMontages()
		{
			TraceMontage.Reset(MakeTraceMontage(0.1f, 0.9f, MakeFighterSword()));
			JogMontage.Reset(MakeJogMontage());
			if (!TraceMontage || !JogMontage || !GetTraceWindowTimes(*TraceMontage, WindowStart, WindowEnd))
			{
				return false;
			}
			TipPath = RecordTipPath(*JogMontage, WindowStart, WindowEnd);
			return TipPath.Num() == TipPathPoints;
		}

		// NumFighters fighters in a grid play the montage over and over, each from its own start, with targets where their sword tips pass in the
		// window. One montage length of warm-up, then Seconds measured, at Fps frames per second on Backend. With bOpenWindows they play the
		// montage without its notify state, and the test opens and closes a window with OpenWindow over the same times.
		FTracerSample RunFighters(int32 NumFighters, float Fps, bool bOpenWindows, float Seconds, EVA_TraceBackend Backend)
		{
			const float FrameTime = 1.f / Fps;
			UAnimMontage& Montage = bOpenWindows ? *JogMontage : *TraceMontage;
			const float Length = Montage.GetPlayLength();
			FTracerTestWorld World;
			TArray<AVA_TracerTestFighter*> Fighters;
			TArray<int32> StartFrames;
			TArray<int32> WindowIds;
			const int32 Columns = FMath::CeilToInt32(FMath::Sqrt(static_cast<float>(NumFighters)));
			for (int32 Index = 0; Index < NumFighters; ++Index)
			{
				const FVector Location((Index % Columns) * Spacing, (Index / Columns) * Spacing, 0.0);
				Fighters.Add(&World.Spawn<AVA_TracerTestFighter>(Location));
				for (const FVector& Point : TipPath)
				{
					World.Spawn<AVA_TracerTestTarget>(Location + Point);
				}
				StartFrames.Add(FMath::FloorToInt32(FMath::Fmod(Index * 0.137f, Length) / FrameTime));
				WindowIds.Add(INDEX_NONE);
			}
			World.TickFrame(FrameTime);

			const FScopedConsoleValue BackendValue(TEXT("VA.Tracer.Backend"), static_cast<int32>(Backend));
			const FVA_TraceSettings Settings = MakeFighterSword();
			const int32 WarmUpFrames = FMath::CeilToInt32(Length / FrameTime) + 1;
			const int32 NumFrames = WarmUpFrames + FMath::RoundToInt32(Seconds / FrameTime);
			const FString Region = FString::Printf(
				TEXT("TracerStress_Fighters%d_%s_%s_%.0ffps"), NumFighters, bOpenWindows ? TEXT("OpenWindow") : TEXT("Notify"), *GetBackendName(Backend), Fps);
			FTracerSample Sample;
			for (int32 Frame = 0; Frame < NumFrames; ++Frame)
			{
				for (int32 Index = 0; Index < NumFighters; ++Index)
				{
					AVA_TracerTestFighter& Fighter = *Fighters[Index];
					if (Frame < StartFrames[Index])
					{
						continue;
					}
					float Position = Fighter.GetMontagePosition(Montage);
					if (Position < 0.f)
					{
						Fighter.PlayMontage(Montage);
						Position = 0.f;
					}

					const bool bInWindow = bOpenWindows && Position >= WindowStart && Position < WindowEnd;
					if (bInWindow && WindowIds[Index] == INDEX_NONE)
					{
						WindowIds[Index] = Fighter.Tracer->OpenWindow(Settings, FGameplayTag());
					}
					else if (!bInWindow && WindowIds[Index] != INDEX_NONE)
					{
						Fighter.Tracer->CloseWindow(WindowIds[Index]);
						WindowIds[Index] = INDEX_NONE;
					}
				}

				if (Frame == WarmUpFrames)
				{
					Sample.Begin(World, FrameTime);
					TRACE_BEGIN_REGION(*Region);
				}
				if (Frame >= WarmUpFrames)
				{
					Sample.Tick(World);
				}
				else
				{
					World.TickFrame(FrameTime);
				}
			}
			TRACE_END_REGION(*Region);
			return Sample;
		}

		// 10 to 800 rigs, each with one window open, swing through their targets with each backend. Reports the sweeps per frame, the tracer's
		// game thread time per frame, the time of an OpenWindow call and the hits per second. Every backend must hit the same targets as the
		// game thread.
		TEST_METHOD(BackendCost)
		{
			const TCHAR* Header = TEXT("Windows,Backend,Frames,SweepsPerFrame,AvgMs,P95Ms,OpenUsPerWindow,HitsPerSecond");
			for (const int32 NumRigs : {10, 50, 100, 200, 800})
			{
				FTracerTestWorld World;
				const TArray<AVA_TracerTestRig*> Rigs = SpawnRigField(World, NumRigs);
				World.TickFrame(FrameSeconds);

				constexpr int32 NumSwings = 5;
				TArray<int32> Expected;
				TArray<FString> Parts;
				FString Fastest;
				double FastestMs = TNumericLimits<double>::Max();
				for (int32 Backend = 0; Backend <= static_cast<int32>(EVA_TraceBackend::Async); ++Backend)
				{
					const FBackendRun Run = RunBackend(World, Rigs, static_cast<EVA_TraceBackend>(Backend), NumSwings);
					const FString Name = GetBackendName(static_cast<EVA_TraceBackend>(Backend));
					if (Backend == 0)
					{
						ASSERT_THAT(AreEqual(NumRigs * TargetsPerRig * (NumSwings + 1), Run.HitTargets.Num(),
							*FString::Printf(TEXT("the game thread hits each target once per swing at %d windows"), NumRigs)));
						Expected = Run.HitTargets;
					}
					else
					{
						const FString Difference = DescribeDifference(Expected, Run.HitTargets);
						ASSERT_THAT(IsTrue(Difference.IsEmpty(), *FString::Printf(TEXT("%s at %d windows: %s"), *Name, NumRigs, *Difference)));
					}

					const FTracerSample& Sample = Run.Sample;
					WriteRow(TEXT("TracerBackends"), Header,
						FString::Printf(TEXT("%d,%s,%d,%.1f,%.4f,%.4f,%.2f,%.1f"), NumRigs, *Name, Sample.FrameMs.Num(), Sample.GetSweepsPerFrame(),
							Sample.GetAverageMs(), Sample.GetPercentileMs(95.0), Sample.GetMicrosecondsPerOpen(), Sample.GetHitsPerSecond()));
					Parts.Add(FString::Printf(TEXT("%s %.3f ms (p95 %.3f)"), *Name, Sample.GetAverageMs(), Sample.GetPercentileMs(95.0)));
					if (Sample.GetAverageMs() < FastestMs)
					{
						FastestMs = Sample.GetAverageMs();
						Fastest = Name;
					}
					if (Backend == 0)
					{
						Parts.Last() += FString::Printf(TEXT(", %.1f us per OpenWindow"), Sample.GetMicrosecondsPerOpen());
					}
				}
				LogStress(TEXT("Backends"), FString::Printf(TEXT("%d windows, %d sweeps per frame: %s. Lowest game thread time: %s"), NumRigs, NumRigs * 5,
												*FString::Join(Parts, TEXT(", ")), *Fastest));
				if (NumRigs == 100)
				{
					LogStress(TEXT("Budget"),
						FString::Printf(TEXT("%s at 100 windows: %.3f ms per frame against the budget of %.1f ms"), *Fastest, FastestMs, BudgetMs));
				}
			}
		}

		// 1 to 64 windows, the game thread against ParallelFor and Mass. The smallest sweep count from which a parallel backend stays faster
		// than the game thread, by the median frame, is the value for VA.Tracer.ParallelMinSweeps.
		TEST_METHOD(ParallelThreshold)
		{
			FTracerTestWorld World;
			const TArray<AVA_TracerTestRig*> AllRigs = SpawnRigField(World, 64);
			World.TickFrame(FrameSeconds);

			constexpr int32 NumBackends = 3;
			constexpr int32 NumSwings = 20;
			struct FPoint
			{
				double MedianMs[NumBackends] = {};
				double SweepsPerFrame = 0.0;
				int32 NumWindows = 0;
			};
			TArray<FPoint> Points;
			const TCHAR* Header = TEXT("Windows,Backend,Frames,SweepsPerFrame,AvgMs,MedianMs,P95Ms");
			for (const int32 NumWindows : {1, 2, 4, 8, 16, 32, 64})
			{
				const TConstArrayView<AVA_TracerTestRig*> Rigs(AllRigs.GetData(), NumWindows);
				FPoint& Point = Points.AddDefaulted_GetRef();
				Point.NumWindows = NumWindows;
				TArray<int32> Expected;
				for (int32 Backend = 0; Backend < NumBackends; ++Backend)
				{
					const FBackendRun Run = RunBackend(World, Rigs, static_cast<EVA_TraceBackend>(Backend), NumSwings);
					const FString Name = GetBackendName(static_cast<EVA_TraceBackend>(Backend));
					if (Backend == 0)
					{
						ASSERT_THAT(AreEqual(NumWindows * TargetsPerRig * (NumSwings + 1), Run.HitTargets.Num()));
						Expected = Run.HitTargets;
					}
					else
					{
						const FString Difference = DescribeDifference(Expected, Run.HitTargets);
						ASSERT_THAT(IsTrue(Difference.IsEmpty(), *FString::Printf(TEXT("%s at %d windows: %s"), *Name, NumWindows, *Difference)));
					}

					const FTracerSample& Sample = Run.Sample;
					Point.MedianMs[Backend] = Sample.GetPercentileMs(50.0);
					Point.SweepsPerFrame = Sample.GetSweepsPerFrame();
					WriteRow(TEXT("TracerThreshold"), Header,
						FString::Printf(TEXT("%d,%s,%d,%.1f,%.4f,%.4f,%.4f"), NumWindows, *Name, Sample.FrameMs.Num(), Sample.GetSweepsPerFrame(),
							Sample.GetAverageMs(), Point.MedianMs[Backend], Sample.GetPercentileMs(95.0)));
				}
				LogStress(TEXT("Threshold"), FString::Printf(TEXT("%d windows, %.0f sweeps per frame, median ms: GameThread %.4f, ParallelFor %.4f, Mass %.4f"),
												 NumWindows, Point.SweepsPerFrame, Point.MedianMs[0], Point.MedianMs[1], Point.MedianMs[2]));
			}

			for (int32 Backend = 1; Backend < NumBackends; ++Backend)
			{
				int32 First = INDEX_NONE;
				for (int32 Index = Points.Num() - 1; Index >= 0 && Points[Index].MedianMs[Backend] < Points[Index].MedianMs[0]; --Index)
				{
					First = Index;
				}
				const FString Name = GetBackendName(static_cast<EVA_TraceBackend>(Backend));
				LogStress(TEXT("Threshold"), First == INDEX_NONE
												 ? FString::Printf(TEXT("%s is not faster than the game thread at 64 windows"), *Name)
												 : FString::Printf(TEXT("%s is faster than the game thread from %d windows, %.0f sweeps per frame"), *Name,
													   Points[First].NumWindows, Points[First].SweepsPerFrame));
			}
		}

		// Fighters play a montage with a VA Trace Window, so each step samples the animation, and then the same windows opened with OpenWindow,
		// which follow the live pose. The difference per sweep on the game thread backend is the sampler's cost. The notify windows run once
		// more on ParallelFor, the default backend, where the sampler stays on the game thread.
		TEST_METHOD(MontageSampling)
		{
			ASSERT_THAT(IsTrue(PrepareMontages(), TEXT("the mannequin's mesh and jog load")));
			const TCHAR* Header = TEXT("Fighters,Windows,Backend,Frames,SweepsPerFrame,AvgMs,P95Ms,UsPerSweep,HitsPerSecond");
			for (const int32 NumFighters : {10, 50, 100})
			{
				const FTracerSample Notify = RunFighters(NumFighters, 60.f, false, 5.f, EVA_TraceBackend::GameThread);
				const FTracerSample Opened = RunFighters(NumFighters, 60.f, true, 5.f, EVA_TraceBackend::GameThread);
				const FTracerSample NotifyParallel = RunFighters(NumFighters, 60.f, false, 5.f, EVA_TraceBackend::ParallelFor);
				ASSERT_THAT(IsTrue(Notify.GetHits() > 0 && Opened.GetHits() > 0 && NotifyParallel.GetHits() == Notify.GetHits(),
					*FString::Printf(TEXT("%d fighters hit %llu targets with notify windows, %llu with OpenWindow and %llu with notify windows on ParallelFor"),
						NumFighters, Notify.GetHits(), Opened.GetHits(), NotifyParallel.GetHits())));

				const TPair<const FTracerSample*, const TCHAR*> Runs[] = {
					{        &Notify,     TEXT("Notify,GameThread")},
                    {        &Opened, TEXT("OpenWindow,GameThread")},
                    {&NotifyParallel,    TEXT("Notify,ParallelFor")}
                };
				for (const TPair<const FTracerSample*, const TCHAR*>& Run : Runs)
				{
					const FTracerSample& Sample = *Run.Key;
					WriteRow(TEXT("TracerMontage"), Header,
						FString::Printf(TEXT("%d,%s,%d,%.1f,%.4f,%.4f,%.3f,%.1f"), NumFighters, Run.Value, Sample.FrameMs.Num(), Sample.GetSweepsPerFrame(),
							Sample.GetAverageMs(), Sample.GetPercentileMs(95.0), Sample.GetMicrosecondsPerSweep(), Sample.GetHitsPerSecond()));
				}
				const double NotifyUs = Notify.GetMicrosecondsPerSweep();
				const double SamplerShare = NotifyUs > 0.0 ? (NotifyUs - Opened.GetMicrosecondsPerSweep()) / NotifyUs * 100.0 : 0.0;
				LogStress(TEXT("Montage"),
					FString::Printf(TEXT("%d fighters: notify %.3f ms per frame, %.2f us per sweep, OpenWindow %.3f ms, %.2f us, sampler share %.0f %%. "
										 "Notify on ParallelFor %.3f ms per frame"),
						NumFighters, Notify.GetAverageMs(), NotifyUs, Opened.GetAverageMs(), Opened.GetMicrosecondsPerSweep(), SamplerShare,
						NotifyParallel.GetAverageMs()));
			}
		}

		// 50 fighters with notify windows at 20, 60 and 120 frames per second. Reports the sweeps and the tracer's time per second of play.
		TEST_METHOD(FrameRates)
		{
			ASSERT_THAT(IsTrue(PrepareMontages(), TEXT("the mannequin's mesh and jog load")));
			const TCHAR* Header = TEXT("Fps,Fighters,Frames,SweepsPerSecond,AvgMsPerFrame,P95MsPerFrame,MsPerSecond,HitsPerSecond");
			constexpr int32 NumFighters = 50;
			for (const float Fps : {20.f, 60.f, 120.f})
			{
				const FTracerSample Sample = RunFighters(NumFighters, Fps, false, 5.f, EVA_TraceBackend::GameThread);
				ASSERT_THAT(IsTrue(Sample.GetHits() > 0, *FString::Printf(TEXT("hits at %.0f fps"), Fps)));

				const double Seconds = Sample.GetSeconds();
				WriteRow(TEXT("TracerFrameRate"), Header,
					FString::Printf(TEXT("%.0f,%d,%d,%.1f,%.4f,%.4f,%.3f,%.1f"), Fps, NumFighters, Sample.FrameMs.Num(), Sample.GetSweeps() / Seconds,
						Sample.GetAverageMs(), Sample.GetPercentileMs(95.0), Sample.GetTotalMs() / Seconds, Sample.GetHitsPerSecond()));
				LogStress(
					TEXT("FrameRate"), FString::Printf(TEXT("%.0f fps, %d fighters: %.0f sweeps per second, %.3f ms per frame, %.2f ms per second of play"),
										   Fps, NumFighters, Sample.GetSweeps() / Seconds, Sample.GetAverageMs(), Sample.GetTotalMs() / Seconds));
			}
		}
	};
} // namespace VA_TracerStressTests
