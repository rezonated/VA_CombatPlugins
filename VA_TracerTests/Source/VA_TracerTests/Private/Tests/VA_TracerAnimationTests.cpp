// Copyright (c) 2026 Vanan Andreas.

#include "Animation/AnimMontage.h"
#include "CQTest.h"
#include "UObject/StrongObjectPtr.h"
#include "VA_TracerComponent.h"
#include "VA_TracerTestActors.h"
#include "VA_TracerTestWorld.h"

namespace VA_TracerAnimationTests
{
	using namespace VA_TracerTesting;

	constexpr int32 NumBladePoints = 5;
	constexpr float SweepRadius = 4.f;

	// The radius of AVA_TracerTestTarget's sphere
	constexpr double TargetRadius = 3.0;

	// A window hits a target that comes within SweepRadius + TargetRadius of a blade point. The targets it must miss stay 2 cm farther away.
	constexpr double MissDistance = SweepRadius + TargetRadius + 2.0;

	// The blade's live pose at one frame of the montage
	struct FSwingFrame
	{
		float Position = 0.f;

		// From the hand to the tip, evenly spaced
		FVector Points[NumBladePoints];
	};

	struct FSwingHit
	{
		int32 Target = INDEX_NONE;
		int32 ShapeIndex = INDEX_NONE;
		FVector ImpactPoint = FVector::ZeroVector;
	};

	// Spheres at the hand, at the tip and at three points between, on the sword in the fighter's right hand
	FVA_TraceSettings MakeSwordSettings()
	{
		FVA_TraceShapeSettings Blade = MakeShape(EVA_TraceShape::Sphere, SwordTag, BaseSocket, TipSocket, SweepRadius);
		Blade.ExtraPoints = NumBladePoints - 2;
		return MakeSettings(Blade);
	}

	// Plays the montage at 240 frames per second and records the blade's live pose at each frame
	TArray<FSwingFrame> RecordSwing(UAnimMontage& Montage)
	{
		constexpr float RecordFrame = 1.f / 240.f;
		TArray<FSwingFrame> Frames;
		FTracerTestWorld World;
		AVA_TracerTestFighter& Fighter = World.Spawn<AVA_TracerTestFighter>(FVector::ZeroVector);
		World.TickFrame(RecordFrame);
		Fighter.PlayMontage(Montage);

		const int32 MaxFrames = FMath::CeilToInt32(Montage.GetPlayLength() / RecordFrame) + 10;
		for (int32 Frame = 0; Frame < MaxFrames; ++Frame)
		{
			World.TickFrame(RecordFrame);
			const float Position = Fighter.GetMontagePosition(Montage);
			if (Position < 0.f)
			{
				break;
			}
			FSwingFrame& Record = Frames.AddDefaulted_GetRef();
			Record.Position = Position;
			const FVector Base = Fighter.Sword->GetSocketLocation(BaseSocket);
			const FVector Tip = Fighter.Sword->GetSocketLocation(TipSocket);
			for (int32 Point = 0; Point < NumBladePoints; ++Point)
			{
				Record.Points[Point] = FMath::Lerp(Base, Tip, static_cast<double>(Point) / (NumBladePoints - 1));
			}
		}
		return Frames;
	}

	// Where a blade point was at Position, between the recorded frames around it. False outside the recording.
	bool FindPoint(TConstArrayView<FSwingFrame> Frames, float Position, int32 Point, FVector& OutLocation)
	{
		for (int32 Index = 1; Index < Frames.Num(); ++Index)
		{
			const FSwingFrame& Before = Frames[Index - 1];
			const FSwingFrame& After = Frames[Index];
			if (Before.Position <= Position && Position <= After.Position)
			{
				const float Span = After.Position - Before.Position;
				OutLocation = FMath::Lerp(Before.Points[Point], After.Points[Point], Span > 0.f ? (Position - Before.Position) / Span : 0.f);
				return true;
			}
		}
		return false;
	}

	// How close the blade points come to Location from Start to End, along the recorded frames
	double DistanceToSweptPath(TConstArrayView<FSwingFrame> Frames, const FVector& Location, float Start, float End)
	{
		double Distance = TNumericLimits<double>::Max();
		for (int32 Index = 1; Index < Frames.Num(); ++Index)
		{
			if (Frames[Index].Position < Start || Frames[Index - 1].Position > End)
			{
				continue;
			}
			for (int32 Point = 0; Point < NumBladePoints; ++Point)
			{
				Distance = FMath::Min(
					Distance, static_cast<double>(FMath::PointDistToSegment(Location, Frames[Index - 1].Points[Point], Frames[Index].Points[Point])));
			}
		}
		return Distance;
	}

	struct FSwingTargets
	{
		TArray<FVector> Locations;

		// Indices into Locations, ascending
		TArray<int32> ExpectedHits;
	};

	// Targets the window from Start to End hits: on the paths of the hand, the middle of the blade and the tip, near the window's start and end
	// and in its middle. Targets it misses: on the same paths before the window and after it, and beside the tip's path, each at least
	// MissDistance from where the blade points pass during the window.
	FSwingTargets PickTargets(TConstArrayView<FSwingFrame> Frames, float Start, float End)
	{
		FSwingTargets Targets;
		for (const float Position : {Start + 0.01f, (Start + End) * 0.5f, End - 0.01f})
		{
			for (const int32 Point : {0, 2, 4})
			{
				FVector Location;
				if (FindPoint(Frames, Position, Point, Location))
				{
					Targets.ExpectedHits.Add(Targets.Locations.Num());
					Targets.Locations.Add(Location);
				}
			}
		}

		TArray<FVector> Candidates;
		for (const float Offset : {0.06f, 0.1f, 0.14f})
		{
			for (const int32 Point : {2, 4})
			{
				FVector Location;
				if (FindPoint(Frames, Start - Offset, Point, Location))
				{
					Candidates.Add(Location);
				}
				if (FindPoint(Frames, End + Offset, Point, Location))
				{
					Candidates.Add(Location);
				}
			}
		}

		// 25 cm from the tip, square to the blade and to the tip's motion
		for (const float Fraction : {0.25f, 0.5f, 0.75f})
		{
			const float Position = FMath::Lerp(Start, End, Fraction);
			FVector Hand;
			FVector Tip;
			FVector TipBefore;
			FVector TipAfter;
			if (FindPoint(Frames, Position, 0, Hand) && FindPoint(Frames, Position, 4, Tip) && FindPoint(Frames, Position - 0.02f, 4, TipBefore)
				&& FindPoint(Frames, Position + 0.02f, 4, TipAfter))
			{
				const FVector Side = FVector::CrossProduct(Tip - Hand, TipAfter - TipBefore).GetSafeNormal();
				if (!Side.IsZero())
				{
					Candidates.Add(Tip + Side * 25.0);
				}
			}
		}

		for (const FVector& Candidate : Candidates)
		{
			if (DistanceToSweptPath(Frames, Candidate, Start, End) > MissDistance)
			{
				Targets.Locations.Add(Candidate);
			}
		}
		return Targets;
	}

	// The hits so far, with the index of the target hit
	TArray<FSwingHit> GetSwingHits(const FTracerHitLog& Log)
	{
		TArray<FSwingHit> Hits;
		for (const FTracerHitLog::FEntry& Entry : Log.Entries)
		{
			const AVA_TracerTestTarget* Target = Cast<AVA_TracerTestTarget>(Entry.Actor.Get());
			Hits.Add({Target ? Target->Index : INDEX_NONE, Entry.ShapeIndex, Entry.ImpactPoint});
		}
		return Hits;
	}

	// The indices of the targets hit, ascending. A target hit twice is listed twice.
	FString JoinHitTargets(TConstArrayView<FSwingHit> Hits)
	{
		TArray<int32> Targets;
		for (const FSwingHit& Hit : Hits)
		{
			Targets.Add(Hit.Target);
		}
		Targets.Sort();
		return FString::JoinBy(Targets, TEXT(" "), [](int32 Target) { return FString::FromInt(Target); });
	}

	FString JoinTargets(TConstArrayView<int32> Targets)
	{
		return FString::JoinBy(Targets, TEXT(" "), [](int32 Target) { return FString::FromInt(Target); });
	}

	// A fighter at the origin among targets of Radius at Locations, each with its index
	AVA_TracerTestFighter& SpawnSwingScene(FTracerTestWorld& World, TConstArrayView<FVector> Locations, float Radius = static_cast<float>(TargetRadius))
	{
		AVA_TracerTestFighter& Fighter = World.Spawn<AVA_TracerTestFighter>(FVector::ZeroVector);
		for (int32 Index = 0; Index < Locations.Num(); ++Index)
		{
			AVA_TracerTestTarget& Target = World.Spawn<AVA_TracerTestTarget>(Locations[Index]);
			Target.Index = Index;
			Target.SetRadius(Radius);
		}
		return Fighter;
	}

	// Ticks until the montage ends, then three frames more
	void PlayToTheEnd(FTracerTestWorld& World, const AVA_TracerTestFighter& Fighter, const UAnimMontage& Montage, float FrameTime)
	{
		const int32 MaxFrames = FMath::CeilToInt32(Montage.GetPlayLength() / FrameTime) + 10;
		for (int32 Frame = 0; Frame < MaxFrames && Fighter.GetMontagePosition(Montage) >= 0.f; ++Frame)
		{
			World.TickFrame(FrameTime);
		}
		World.Tick(3.f * FrameTime, FrameTime);
	}

	// Plays the montage through on the fighter at Fps frames per second and returns the hits in order
	TArray<FSwingHit> RunSwing(UAnimMontage& Montage, TConstArrayView<FVector> Locations, float Fps, float Radius = static_cast<float>(TargetRadius))
	{
		const float FrameTime = 1.f / Fps;
		FTracerTestWorld World;
		AVA_TracerTestFighter& Fighter = SpawnSwingScene(World, Locations, Radius);
		World.TickFrame(FrameTime);

		FTracerHitLog Log;
		Fighter.PlayMontage(Montage);
		PlayToTheEnd(World, Fighter, Montage, FrameTime);

		const FVA_TracerStats Stats = UVA_TracerComponent::GetWorldStats(&World.Get());
		UE_LOG(LogVA_TracerTests, Display, TEXT("%.0f fps: %llu sweeps in %llu frames, %d hits"), Fps, Stats.NumSweeps, Stats.NumFrames, Log.Entries.Num());
		return GetSwingHits(Log);
	}

	TEST_CLASS_WITH_FLAGS(TracerAnimation, "VA.Tracer.Animation", TracerTestFlags)
	{
		TStrongObjectPtr<UAnimMontage> Montage;
		float Start = 0.f;
		float End = 0.f;
		TArray<FSwingFrame> Frames;
		FSwingTargets Targets;

		// A window over the middle half of the mannequin's forward jog, the path of its blade points and targets along it. False when the
		// sandbox's mannequin content is missing.
		bool PrepareSwing(const FVA_TraceSettings& Settings)
		{
			Montage.Reset(MakeTraceMontage(0.25f, 0.75f, Settings));
			if (!Montage || !GetTraceWindowTimes(*Montage, Start, End))
			{
				return false;
			}
			Frames = RecordSwing(*Montage);
			Targets = PickTargets(Frames, Start, End);
			return !Frames.IsEmpty();
		}

		// The sweeps between frames follow the montage, so every frame rate sweeps the same path from the window's start to its end
		TEST_METHOD(SameHitsAt20To120Fps)
		{
			ASSERT_THAT(IsTrue(PrepareSwing(MakeSwordSettings()), TEXT("the mannequin's mesh and jog load")));
			const int32 NumMisses = Targets.Locations.Num() - Targets.ExpectedHits.Num();
			ASSERT_THAT(IsTrue(Targets.ExpectedHits.Num() == 9 && NumMisses >= 2,
				FString::Printf(TEXT("%d targets to hit and %d to miss"), Targets.ExpectedHits.Num(), NumMisses)));

			const FString Expected = JoinTargets(Targets.ExpectedHits);
			for (const float Fps : {20.f, 30.f, 60.f, 120.f})
			{
				const FString Hit = JoinHitTargets(RunSwing(*Montage, Targets.Locations, Fps));
				ASSERT_THAT(AreEqual(Expected, Hit, FString::Printf(TEXT("the targets hit at %.0f fps"), Fps)));
			}
		}

		// A server about to replace a montage sweeps the rest of its window at once. The notify state then takes the window over with its hits.
		TEST_METHOD(FinishWindowsFromAnimationSweepsAhead)
		{
			ASSERT_THAT(IsTrue(PrepareSwing(MakeSwordSettings()), TEXT("the mannequin's mesh and jog load")));
			const TArray<FSwingHit> LiveHits = RunSwing(*Montage, Targets.Locations, 120.f);
			const FString Expected = JoinTargets(Targets.ExpectedHits);

			constexpr float FrameTime = 1.f / 60.f;
			FTracerTestWorld World;
			AVA_TracerTestFighter& Fighter = SpawnSwingScene(World, Targets.Locations);
			World.TickFrame(FrameTime);
			FTracerHitLog Log;
			Fighter.PlayMontage(*Montage);
			World.TickFrame(FrameTime);
			const float Position = Fighter.GetMontagePosition(*Montage);
			ASSERT_THAT(IsTrue(Position >= 0.f && Position < Start, TEXT("the window has not begun")));

			Fighter.Tracer->FinishWindowsFromAnimation(10.f);
			const TArray<FSwingHit> AheadHits = GetSwingHits(Log);
			ASSERT_THAT(AreEqual(Expected, JoinHitTargets(AheadHits), TEXT("the targets hit ahead")));
			for (const FSwingHit& Hit : AheadHits)
			{
				const FSwingHit* Live = LiveHits.FindByPredicate([&Hit](const FSwingHit& Other) { return Other.Target == Hit.Target; });
				const double Distance = Live ? FVector::Dist(Live->ImpactPoint, Hit.ImpactPoint) : -1.0;
				ASSERT_THAT(IsTrue(Distance >= 0.0 && Distance < 3.0,
					FString::Printf(TEXT("target %d: impact %.2f cm from the impact of the live window at 120 fps"), Hit.Target, Distance)));
			}

			PlayToTheEnd(World, Fighter, *Montage, FrameTime);
			ASSERT_THAT(AreEqual(Expected, JoinHitTargets(GetSwingHits(Log)), TEXT("each target hit once")));
		}

		// At 20 fps two of every three sweeps end at poses sampled from the montage between frames. A 0.5 cm sphere at the tip hits ten 0.5 cm
		// targets on the tip's live path only while the sampled path stays within 1 cm of the live path.
		TEST_METHOD(SampledPathFollowsTheLivePath)
		{
			ASSERT_THAT(IsTrue(PrepareSwing(MakeSettings(MakeShape(EVA_TraceShape::Sphere, SwordTag, TipSocket, NAME_None, 0.5f))),
				TEXT("the mannequin's mesh and jog load")));
			TArray<FVector> Locations;
			for (int32 Index = 0; Index < 10; ++Index)
			{
				FVector Tip;
				if (FindPoint(Frames, FMath::Lerp(Start, End, (Index + 0.5f) / 10.f), NumBladePoints - 1, Tip))
				{
					Locations.Add(Tip);
				}
			}
			ASSERT_THAT(AreEqual(10, Locations.Num()));
			ASSERT_THAT(AreEqual(FString(TEXT("0 1 2 3 4 5 6 7 8 9")), JoinHitTargets(RunSwing(*Montage, Locations, 20.f, 0.5f))));
		}

		// The mannequin's physics asset bodies, each following its bone, through the same jog
		TEST_METHOD(CollisionOnPhysicsAsset)
		{
			ASSERT_THAT(
				IsTrue(PrepareSwing(MakeSettings(MakeShape(EVA_TraceShape::Collision, BodyTag, NAME_None))), TEXT("the mannequin's mesh and jog load")));
			FVector Hand;
			ASSERT_THAT(IsTrue(FindPoint(Frames, (Start + End) * 0.5f, 0, Hand)));

			// 80 cm above the mannequin's head
			const TArray<FVector> Locations = {Hand, FVector(0.0, 0.0, 260.0)};
			const TArray<FSwingHit> Hits = RunSwing(*Montage, Locations, 60.f);
			ASSERT_THAT(AreEqual(FString(TEXT("0")), JoinHitTargets(Hits), TEXT("the hand's target is hit, the one above the head is not")));
			ASSERT_THAT(AreEqual(0, Hits[0].ShapeIndex));
		}
	};
} // namespace VA_TracerAnimationTests
