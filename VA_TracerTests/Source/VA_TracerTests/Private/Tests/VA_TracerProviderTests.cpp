// Copyright (c) 2026 Vanan Andreas.

#include "CQTest.h"
#include "Engine/World.h"
#include "VA_TracerComponent.h"
#include "VA_TracerTestActors.h"
#include "VA_TracerTestProvider.h"
#include "VA_TracerTestWorld.h"

namespace VA_TracerProviderTests
{
	using namespace VA_TracerTesting;

	// A point at Yaw degrees and 100 cm from the rig's pivot, where the sword's tip passes
	FVector TipPoint(double Yaw)
	{
		const double Radians = FMath::DegreesToRadians(Yaw);
		return FVector(100.0 * FMath::Cos(Radians), 100.0 * FMath::Sin(Radians), 0.0);
	}

	TEST_CLASS_WITH_FLAGS(TracerTargetProvider, "VA.Tracer.Unit", TracerTestFlags)
	{
		FTracerTestWorld World;
		FTestTargetProvider Provider;
		AVA_TracerTestRig* Rig = nullptr;

		BEFORE_EACH()
		{
			Rig = &World.Spawn<AVA_TracerTestRig>(FVector::ZeroVector);
			VA_Tracer::RegisterTargetProvider(World.Get(), Provider);
		}

		AFTER_EACH()
		{
			VA_Tracer::UnregisterTargetProvider(World.Get(), Provider);
		}

		// An actor without collision, for the provider's targets
		AActor& AddActor()
		{
			return World.Spawn<AActor>(FVector::ZeroVector);
		}

		// A sphere at the tip, swung from yaw 0 to 90 over 15 frames
		int32 Swing()
		{
			Rig->SetYaw(0.0);
			const int32 WindowId = Rig->Tracer->OpenWindow(MakeSettings(MakeShape(EVA_TraceShape::Sphere, SwordTag, TipSocket)), FGameplayTag(), Rig->Pivot);
			World.TickFrame(TestFrame);
			for (int32 Frame = 1; Frame <= 15; ++Frame)
			{
				Rig->SetYaw(6.0 * Frame);
				if (Frame == 15)
				{
					Rig->Tracer->CloseWindow(WindowId);
				}
				World.TickFrame(TestFrame);
			}
			World.Tick(3.f * TestFrame);
			return WindowId;
		}

		TEST_METHOD(ProviderHitCarriesItsTargetIdOncePerWindow)
		{
			AActor& Crowd = AddActor();
			Provider.Targets.Add({&Crowd, TipPoint(45.0), 7});
			FTracerHitLog Hits;
			const int32 WindowId = Swing();

			ASSERT_THAT(AreEqual(1, Hits.CountHits(&Crowd), TEXT("several sweeps reach the target, and it counts once")));
			ASSERT_THAT(AreEqual(7u, Hits.FindFirst(&Crowd)->TargetId));
			ASSERT_THAT(IsTrue(Hits.FindFirst(&Crowd)->bFirstHitOfWindow));
			ASSERT_THAT(IsFalse(Provider.LastQueries.IsEmpty()));
			for (const FVA_TraceTargetQuery& Query : Provider.LastQueries)
			{
				ASSERT_THAT(AreEqual(static_cast<const AActor*>(Rig), Query.Owner));
				ASSERT_THAT(AreEqual(WindowId, Query.WindowId));
				ASSERT_THAT(AreEqual(0, Query.ShapeIndex));
			}
		}

		TEST_METHOD(TwoTargetsOfOneActorAreBothHit)
		{
			AActor& Crowd = AddActor();
			Provider.Targets.Add({&Crowd, TipPoint(30.0), 1});
			Provider.Targets.Add({&Crowd, TipPoint(60.0), 2});
			FTracerHitLog Hits;
			Swing();

			ASSERT_THAT(AreEqual(2, Hits.CountHits(&Crowd), TEXT("OncePerActor keys on the actor and the target id")));
			ASSERT_THAT(AreEqual(1u, Hits.Entries[0].TargetId));
			ASSERT_THAT(AreEqual(2u, Hits.Entries[1].TargetId));
		}

		// A frame of four test frames splits into 8 steps at 60 steps per second, each a later pose
		TEST_METHOD(SlowFrameGivesRisingPoseTimes)
		{
			Rig->SetYaw(0.0);
			Rig->Tracer->OpenWindow(MakeSettings(MakeShape(EVA_TraceShape::Sphere, SwordTag, TipSocket)), FGameplayTag(), Rig->Pivot);
			World.TickFrame(TestFrame);
			const double Before = World.Get().GetTimeSeconds();
			Rig->SetYaw(45.0);
			World.TickFrame(4.f * TestFrame);
			const double Now = World.Get().GetTimeSeconds();

			ASSERT_THAT(AreEqual(8, Provider.LastQueries.Num()));
			for (int32 Index = 1; Index < Provider.LastQueries.Num(); ++Index)
			{
				ASSERT_THAT(IsTrue(Provider.LastQueries[Index].PoseTime > Provider.LastQueries[Index - 1].PoseTime));
			}
			ASSERT_THAT(IsTrue(Provider.LastQueries[0].PoseTime > Before));
			ASSERT_THAT(IsNear(Now, Provider.LastQueries.Last().PoseTime, 1e-6));
		}

		TEST_METHOD(EveryBackendPassesProviderHits)
		{
			FScopedConsoleValue MinSweeps(TEXT("VA.Tracer.ParallelMinSweeps"), 0);
			AActor& Crowd = AddActor();
			Provider.Targets.Add({&Crowd, TipPoint(45.0), 7});
			FTracerHitLog Hits;
			for (int32 Backend = 0; Backend <= static_cast<int32>(EVA_TraceBackend::Async); ++Backend)
			{
				FScopedConsoleValue BackendValue(TEXT("VA.Tracer.Backend"), Backend);
				Swing();
				ASSERT_THAT(AreEqual(Backend + 1, Hits.CountHits(&Crowd)));
			}
		}

		TEST_METHOD(UnregisteredProviderIsNotCalled)
		{
			VA_Tracer::UnregisterTargetProvider(World.Get(), Provider);
			AActor& Crowd = AddActor();
			Provider.Targets.Add({&Crowd, TipPoint(45.0), 7});
			FTracerHitLog Hits;
			Swing();

			ASSERT_THAT(AreEqual(0, Provider.NumCalls));
			ASSERT_THAT(AreEqual(0, Hits.CountHits(&Crowd)));
		}
	};
} // namespace VA_TracerProviderTests
