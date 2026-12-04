// Copyright (c) 2026 Vanan Andreas.

#include "CQTest.h"
#include "MassEntitySubsystem.h"
#include "VA_TracerComponent.h"
#include "VA_TracerTestActors.h"
#include "VA_TracerTestWorld.h"

namespace VA_TracerSwingTests
{
	using namespace VA_TracerTesting;

	constexpr int32 SwingFrames = 15;

	// A point at Yaw degrees and Radius cm from the rig's pivot, Height cm up
	FVector ArcPoint(double Yaw, double Radius, double Height = 0.0)
	{
		const double Radians = FMath::DegreesToRadians(Yaw);
		return FVector(Radius * FMath::Cos(Radians), Radius * FMath::Sin(Radians), Height);
	}

	// Opens a window, sweeps it at yaw 0, turns the sword to 90 degrees of yaw over SwingFrames frames and closes the window on the last one.
	// Three more frames let async hits arrive.
	int32 Swing(FTracerTestWorld& World, AVA_TracerTestRig& Rig, const FVA_TraceSettings& Settings)
	{
		Rig.SetYaw(0.0);
		const int32 WindowId = Rig.Tracer->OpenWindow(Settings, FGameplayTag(), Rig.Pivot);
		World.TickFrame(TestFrame);
		for (int32 Frame = 1; Frame <= SwingFrames; ++Frame)
		{
			Rig.SetYaw(90.0 * Frame / SwingFrames);
			if (Frame == SwingFrames)
			{
				Rig.Tracer->CloseWindow(WindowId);
			}
			World.TickFrame(TestFrame);
		}
		World.Tick(3.f * TestFrame);
		return WindowId;
	}

	// A hammer: shape 0 is a box at the tip, 16 cm wide, and shape 1 is a line of capsules along the handle from Base to Neck, 3 cm thick.
	// The capsules sit at 20, 40, 60 and 80 cm and reach 12 cm along the line each, so the handle is covered from 8 to 92 cm.
	FVA_TraceSettings MakeHammerSettings()
	{
		FVA_TraceShapeSettings Head = MakeShape(EVA_TraceShape::Box, SwordTag, TipSocket);
		Head.BoxHalfExtent = FVector(8.0);
		FVA_TraceShapeSettings Handle = MakeShape(EVA_TraceShape::Capsule, SwordTag, BaseSocket, NeckSocket, 3.f);
		Handle.ExtraPoints = 2;
		Handle.CapsuleHalfHeight = 12.f;

		FVA_TraceSettings Settings = MakeSettings(Head);
		Settings.Shapes.Add(Handle);
		return Settings;
	}

	TEST_CLASS_WITH_FLAGS(TracerShapes, "VA.Tracer.Unit", TracerTestFlags)
	{
		FTracerTestWorld World;
		AVA_TracerTestRig* Rig = nullptr;

		BEFORE_EACH()
		{
			Rig = &World.Spawn<AVA_TracerTestRig>(FVector::ZeroVector);
		}

		AVA_TracerTestTarget& AddTarget(const FVector& Location)
		{
			return World.Spawn<AVA_TracerTestTarget>(Location);
		}

		TEST_METHOD(SphereFollowsItsSocket)
		{
			AVA_TracerTestTarget& OnArc = AddTarget(ArcPoint(45.0, 100.0));
			AVA_TracerTestTarget& Beyond = AddTarget(ArcPoint(45.0, 140.0));
			AVA_TracerTestTarget& Inside = AddTarget(ArcPoint(45.0, 60.0));
			FTracerHitLog Hits;
			Swing(World, *Rig, MakeSettings(MakeShape(EVA_TraceShape::Sphere, SwordTag, TipSocket)));

			ASSERT_THAT(AreEqual(1, Hits.CountHits(&OnArc)));
			ASSERT_THAT(AreEqual(0, Hits.CountHits(&Beyond)));
			ASSERT_THAT(AreEqual(0, Hits.CountHits(&Inside), TEXT("a sphere at the tip does not reach the middle of the blade")));
		}

		// Spheres at 20, 40, 60, 80 and 100 cm
		TEST_METHOD(LineOfSpheresCoversTheBlade)
		{
			AVA_TracerTestTarget& Inside = AddTarget(ArcPoint(45.0, 60.0));
			AVA_TracerTestTarget& OnArc = AddTarget(ArcPoint(45.0, 100.0));
			AVA_TracerTestTarget& Beyond = AddTarget(ArcPoint(45.0, 140.0));
			FVA_TraceShapeSettings Line = MakeShape(EVA_TraceShape::Sphere, SwordTag, BaseSocket, TipSocket);
			Line.ExtraPoints = 3;
			FTracerHitLog Hits;
			Swing(World, *Rig, MakeSettings(Line));

			ASSERT_THAT(AreEqual(1, Hits.CountHits(&Inside)));
			ASSERT_THAT(AreEqual(1, Hits.CountHits(&OnArc)));
			ASSERT_THAT(AreEqual(0, Hits.CountHits(&Beyond)));
		}

		// At one socket, a capsule's axis is the socket's Z axis, here the world's Z axis
		TEST_METHOD(CapsuleStandsOnItsSocketsZAxis)
		{
			AVA_TracerTestTarget& High = AddTarget(ArcPoint(45.0, 100.0, 25.0));
			AVA_TracerTestTarget& TooHigh = AddTarget(ArcPoint(45.0, 100.0, 60.0));
			FVA_TraceShapeSettings Capsule = MakeShape(EVA_TraceShape::Capsule, SwordTag, TipSocket);
			Capsule.CapsuleHalfHeight = 30.f;
			FTracerHitLog Hits;
			Swing(World, *Rig, MakeSettings(Capsule));

			ASSERT_THAT(AreEqual(1, Hits.CountHits(&High)));
			ASSERT_THAT(AreEqual(0, Hits.CountHits(&TooHigh)));
		}

		// The box reaches 20 cm along the sword from the tip, so it hits beyond the tip as the sword turns
		TEST_METHOD(BoxTurnsWithItsSocket)
		{
			AVA_TracerTestTarget& Outer = AddTarget(ArcPoint(45.0, 115.0));
			AVA_TracerTestTarget& Above = AddTarget(ArcPoint(45.0, 100.0, 20.0));
			FVA_TraceShapeSettings Box = MakeShape(EVA_TraceShape::Box, SwordTag, TipSocket);
			Box.BoxHalfExtent = FVector(20.0, 2.0, 2.0);
			FTracerHitLog Hits;
			Swing(World, *Rig, MakeSettings(Box));

			ASSERT_THAT(AreEqual(1, Hits.CountHits(&Outer)));
			ASSERT_THAT(AreEqual(0, Hits.CountHits(&Above)));
		}

		// The blade's simple collision is a box from 20 to 100 cm along the sword, 5 cm thick
		TEST_METHOD(CollisionSweepsTheSimpleCollision)
		{
			AVA_TracerTestTarget& Inside = AddTarget(ArcPoint(45.0, 60.0));
			AVA_TracerTestTarget& Beyond = AddTarget(ArcPoint(45.0, 130.0));
			AVA_TracerTestTarget& Above = AddTarget(ArcPoint(45.0, 60.0, 20.0));
			FTracerHitLog Hits;
			Swing(World, *Rig, MakeSettings(MakeShape(EVA_TraceShape::Collision, BladeTag, NAME_None)));

			ASSERT_THAT(AreEqual(1, Hits.CountHits(&Inside)));
			ASSERT_THAT(AreEqual(0, Hits.CountHits(&Beyond)));
			ASSERT_THAT(AreEqual(0, Hits.CountHits(&Above)));
			const FTracerHitLog::FEntry* Hit = Hits.FindFirst(&Inside);
			ASSERT_THAT(IsTrue(Hit && Hit->ShapeIndex == 0));
		}

		TEST_METHOD(HammerReportsTheShapeThatHit)
		{
			AVA_TracerTestTarget& Head = AddTarget(ArcPoint(45.0, 104.0));
			AVA_TracerTestTarget& Handle = AddTarget(ArcPoint(45.0, 50.0));
			AVA_TracerTestTarget& Beyond = AddTarget(ArcPoint(45.0, 130.0));
			FTracerHitLog Hits;
			Swing(World, *Rig, MakeHammerSettings());

			const FTracerHitLog::FEntry* HeadHit = Hits.FindFirst(&Head);
			const FTracerHitLog::FEntry* HandleHit = Hits.FindFirst(&Handle);
			ASSERT_THAT(IsTrue(HeadHit && HeadHit->ShapeIndex == 0, TEXT("the head box hits the head target")));
			ASSERT_THAT(IsTrue(HandleHit && HandleHit->ShapeIndex == 1, TEXT("the handle capsules hit the handle target")));
			ASSERT_THAT(AreEqual(0, Hits.CountHits(&Beyond)));
		}
	};

	TEST_CLASS_WITH_FLAGS(TracerHits, "VA.Tracer.Unit", TracerTestFlags)
	{
		FTracerTestWorld World;
		AVA_TracerTestRig* Rig = nullptr;
		FVA_TraceSettings TipSphere;

		BEFORE_EACH()
		{
			Rig = &World.Spawn<AVA_TracerTestRig>(FVector::ZeroVector);
			TipSphere = MakeSettings(MakeShape(EVA_TraceShape::Sphere, SwordTag, TipSocket));
		}

		TEST_METHOD(OncePerActorOrPerComponent)
		{
			AVA_TracerTestTarget& Target = World.Spawn<AVA_TracerTestTarget>(ArcPoint(45.0, 100.0));
			Target.EnableSecond(ArcPoint(60.0, 100.0) - ArcPoint(45.0, 100.0), 3.f);
			{
				FTracerHitLog Hits;
				Swing(World, *Rig, TipSphere);
				ASSERT_THAT(AreEqual(1, Hits.CountHits(&Target)));
			}

			TipSphere.HitFilter = EVA_TraceHitFilter::OncePerComponent;
			FTracerHitLog Hits;
			Swing(World, *Rig, TipSphere);
			ASSERT_THAT(AreEqual(2, Hits.CountHits(&Target)));
			ASSERT_THAT(IsTrue(Hits.Entries[0].bFirstHitOfWindow && !Hits.Entries[1].bFirstHitOfWindow));
		}

		TEST_METHOD(IgnoredActorsAndClassesAreNotHit)
		{
			AVA_TracerTestTarget& Plain = World.Spawn<AVA_TracerTestTarget>(ArcPoint(30.0, 100.0));
			AVA_TracerTestIgnoredTarget& OfIgnoredClass = World.Spawn<AVA_TracerTestIgnoredTarget>(ArcPoint(60.0, 100.0));
			{
				FVA_TraceSettings Settings = TipSphere;
				Settings.IgnoredClasses.Add(AVA_TracerTestIgnoredTarget::StaticClass());
				FTracerHitLog Hits;
				Swing(World, *Rig, Settings);
				ASSERT_THAT(AreEqual(1, Hits.CountHits(&Plain)));
				ASSERT_THAT(AreEqual(0, Hits.CountHits(&OfIgnoredClass)));
			}
			{
				Rig->Tracer->AddIgnoredActor(&Plain);
				FTracerHitLog Hits;
				Swing(World, *Rig, TipSphere);
				ASSERT_THAT(AreEqual(0, Hits.CountHits(&Plain)));
				ASSERT_THAT(AreEqual(1, Hits.CountHits(&OfIgnoredClass)));
			}

			Rig->Tracer->RemoveIgnoredActor(&Plain);
			FTracerHitLog Hits;
			Swing(World, *Rig, TipSphere);
			ASSERT_THAT(AreEqual(1, Hits.CountHits(&Plain)));
		}

		// The wall stands between the rig's origin and the target
		TEST_METHOD(WallCheckDropsHitsBehindAWall)
		{
			AVA_TracerTestTarget& Target = World.Spawn<AVA_TracerTestTarget>(ArcPoint(45.0, 100.0));
			World.Spawn<AVA_TracerTestWall>(ArcPoint(45.0, 50.0), FRotator(0.0, 45.0, 0.0));
			{
				FTracerHitLog Hits;
				Swing(World, *Rig, TipSphere);
				ASSERT_THAT(AreEqual(1, Hits.CountHits(&Target), TEXT("without the wall check")));
			}

			TipSphere.bWallCheck = true;
			FTracerHitLog Hits;
			Swing(World, *Rig, TipSphere);
			ASSERT_THAT(AreEqual(0, Hits.CountHits(&Target), TEXT("with the wall check")));
		}

		// The tip reaches the target only in the frame in which the window closes. At 84 degrees, a frame earlier, it is 10.5 cm away, out of
		// reach of the 5 cm sphere and the 3 cm target.
		TEST_METHOD(ClosingFrameIsSwept)
		{
			AVA_TracerTestTarget& Target = World.Spawn<AVA_TracerTestTarget>(ArcPoint(90.0, 100.0));
			FTracerHitLog Hits;
			Swing(World, *Rig, TipSphere);
			ASSERT_THAT(AreEqual(1, Hits.CountHits(&Target)));
		}

		TEST_METHOD(OpenUntilTheLastSweep)
		{
			AVA_TracerTestTarget& Target = World.Spawn<AVA_TracerTestTarget>(ArcPoint(30.0, 100.0));
			const int32 WindowId = Rig->Tracer->OpenWindow(TipSphere, FGameplayTag(), Rig->Pivot);
			ASSERT_THAT(IsTrue(WindowId != INDEX_NONE && Rig->Tracer->IsWindowOpen(WindowId)));
			World.TickFrame(TestFrame);
			Rig->SetYaw(45.0);
			World.TickFrame(TestFrame);
			const TArray<FVA_TraceHit> SoFar = Rig->Tracer->GetWindowHits(WindowId);
			ASSERT_THAT(IsTrue(SoFar.Num() == 1 && SoFar[0].Hit.GetActor() == &Target && SoFar[0].WindowId == WindowId));

			Rig->Tracer->CloseWindow(WindowId);
			ASSERT_THAT(IsTrue(Rig->Tracer->IsWindowOpen(WindowId), TEXT("open until its final sweep")));
			World.TickFrame(TestFrame);
			ASSERT_THAT(IsFalse(Rig->Tracer->IsWindowOpen(WindowId)));
		}

		TEST_METHOD(WindowWithoutShapesDoesNotOpen)
		{
			TestRunner->AddExpectedMessagePlain(TEXT("has no shapes to sweep"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			FVA_TraceSettings Empty = TipSphere;
			Empty.Shapes.Reset();
			ASSERT_THAT(AreEqual(int32(INDEX_NONE), Rig->Tracer->OpenWindow(Empty, FGameplayTag(), Rig->Pivot)));
		}
	};

	TEST_CLASS_WITH_FLAGS(TracerBackends, "VA.Tracer.Unit", TracerTestFlags)
	{
		FTracerTestWorld World;

		// The hammer through 48 targets with each backend, every frame through the backend (VA.Tracer.ParallelMinSweeps 0)
		TEST_METHOD(EveryBackendGivesTheSameHits)
		{
			AVA_TracerTestRig& Rig = World.Spawn<AVA_TracerTestRig>(FVector::ZeroVector);
			ASSERT_THAT(IsNotNull(World.Get().GetSubsystem<UMassEntitySubsystem>(), TEXT("the Mass backend needs the world's MassEntity subsystem")));

			int32 NextIndex = 0;
			for (int32 Angle = 10; Angle <= 80; Angle += 10)
			{
				for (const double Radius : {30.0, 50.0, 70.0, 90.0, 104.0, 120.0})
				{
					World.Spawn<AVA_TracerTestTarget>(ArcPoint(Angle, Radius)).Index = NextIndex++;
				}
			}

			const FScopedConsoleValue MinSweeps(TEXT("VA.Tracer.ParallelMinSweeps"), 0);
			const FVA_TraceSettings Settings = MakeHammerSettings();
			FString Expected;
			for (int32 Backend = 0; Backend <= static_cast<int32>(EVA_TraceBackend::Async); ++Backend)
			{
				const FScopedConsoleValue BackendValue(TEXT("VA.Tracer.Backend"), Backend);
				FTracerHitLog Hits;
				Swing(World, Rig, Settings);

				TArray<FString> Keys;
				for (const FTracerHitLog::FEntry& Entry : Hits.Entries)
				{
					if (const AVA_TracerTestTarget* Target = Cast<AVA_TracerTestTarget>(Entry.Actor.Get()))
					{
						Keys.Add(FString::Printf(TEXT("%d:%d"), Target->Index, Entry.ShapeIndex));
					}
				}
				Keys.Sort();
				const FString Result = FString::Join(Keys, TEXT(" "));
				if (Backend == 0)
				{
					ASSERT_THAT(IsTrue(Keys.Num() > 10, FString::Printf(TEXT("the game thread backend hit %d targets"), Keys.Num())));
					Expected = Result;
				}
				else
				{
					ASSERT_THAT(AreEqual(Expected, Result, FString::Printf(TEXT("backend %d against the game thread"), Backend)));
				}
			}
		}
	};
} // namespace VA_TracerSwingTests
