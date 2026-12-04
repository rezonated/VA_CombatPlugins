// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Engine/World.h"

DECLARE_LOG_CATEGORY_EXTERN(LogVA_StressScene, Log, All);

// The measurements of the editor stress tests VA.ComboStress.AIScale and VA.TracerStress, rebuilt with runtime calls, so that a cooked
// Development build runs them on the machine it runs on. -VAStressScene starts them on the game's first frame, and the game quits when they end,
// with exit code 0 when every check passed and 1 otherwise. Each run ticks its own world in fixed frames, as the editor tests do, so the rows match
// the editor's CSV files column for column. Scene.csv gets the platform, the configuration, the CPU and the result of each run, and SceneFailures.csv
// the failed checks, because Shipping builds have no log.
namespace VA_StressScene
{
	// A game world that has begun play, apart from the game's own world. It has no game mode, and nothing but the scene ticks it.
	class FStressWorld
	{
	public:
		FStressWorld();
		~FStressWorld();
		FStressWorld(const FStressWorld&) = delete;
		FStressWorld& operator=(const FStressWorld&) = delete;

		UWorld& Get() const { return *World; }

		// Spawns ActorType, or Class when it is set, which must derive from ActorType
		template <typename ActorType> ActorType& Spawn(const FVector& Location, const FRotator& Rotation = FRotator::ZeroRotator, UClass* Class = nullptr)
		{
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ActorType* Actor = World->SpawnActor<ActorType>(Class ? Class : ActorType::StaticClass(), Location, Rotation, SpawnParams);
			check(Actor);
			return *Actor;
		}

		// One frame: GFrameCounter, then the world
		void TickFrame(float DeltaTime);

		// Whole frames of FrameTime
		void Tick(float Seconds, float FrameTime);

	private:
		UWorld* World = nullptr;
	};

	// Handles the window's messages, so the system does not mark the game as hung while the scene runs. Call it outside the measured time.
	void PumpMessages();

	// Appends Row to <directory>/<File>.csv, with Header first when the file is new. The directory is the -VAStressDir= argument or
	// Saved/VA_StressScene.
	void WriteRow(const TCHAR* File, const TCHAR* Header, const FString& Row);

	// The CPU's name in quotes, for the CSV rows
	FString GetQuotedCPU();

	// Logs "VA_STRESS_SCENE <Name>: <Text>" at Display level
	void Log(const TCHAR* Name, const FString& Text);

	// Logs an error, appends it to SceneFailures.csv, and returns false
	bool Fail(const FString& Text);

	// The AI scale run with the native executor, then with the GAS pawn when the VA_ComboSequencerGASTests plugin is loaded. False when a check fails.
	bool RunCombo();

	// The tracer's backend, threshold, montage and frame rate runs. False when a check fails.
	bool RunTracer();
} // namespace VA_StressScene
