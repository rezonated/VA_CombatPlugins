// Copyright (c) 2026 Vanan Andreas.

#include "VA_TracerTestWorld.h"

#include "CoreGlobals.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"

namespace VA_TracerTesting
{
	FTracerTestWorld::~FTracerTestWorld()
	{
		// The spawner destroys the world, which warns when the world is still in play
		if (bBegunPlay)
		{
			Spawner.GetWorld().EndPlay(EEndPlayReason::Quit);
		}
	}

	UWorld& FTracerTestWorld::Get()
	{
		UWorld& World = Spawner.GetWorld();
		if (!bBegunPlay)
		{
			bBegunPlay = true;

			// The test world has no game mode, so its world settings dispatch BeginPlay, and actors spawned later begin play at once
			World.GetWorldSettings()->NotifyBeginPlay();
		}
		return World;
	}

	void FTracerTestWorld::TickFrame(float DeltaTime)
	{
		UWorld& World = Get();
		++GFrameCounter;
		World.Tick(LEVELTICK_All, DeltaTime);
	}

	void FTracerTestWorld::Tick(float Seconds, float FrameTime)
	{
		for (float Elapsed = 0.f; Elapsed < Seconds - UE_KINDA_SMALL_NUMBER; Elapsed += FrameTime)
		{
			TickFrame(FrameTime);
		}
	}
} // namespace VA_TracerTesting
