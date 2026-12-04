// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorTestSpawner.h"
#include "Misc/AutomationTest.h"
#include "VA_TracerTestHelpers.h"

DECLARE_LOG_CATEGORY_EXTERN(LogVA_TracerTests, Log, All);

namespace VA_TracerTesting
{
	inline constexpr float TestFrame = 1.f / 30.f;
	inline constexpr EAutomationTestFlags TracerTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// A standalone game world that has begun play
	struct FTracerTestWorld
	{
		FActorTestSpawner Spawner;

		FTracerTestWorld() = default;
		~FTracerTestWorld();

		// Creates the world and begins play on first use
		UWorld& Get();

		template <typename ActorType> ActorType& Spawn(const FVector& Location, const FRotator& Rotation = FRotator::ZeroRotator)
		{
			Get();
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			return Spawner.SpawnActorAt<ActorType>(Location, Rotation, SpawnParams);
		}

		// One frame: GFrameCounter, then the world
		void TickFrame(float DeltaTime);

		// Whole frames of FrameTime
		void Tick(float Seconds, float FrameTime = TestFrame);

	private:
		bool bBegunPlay = false;
	};
} // namespace VA_TracerTesting
