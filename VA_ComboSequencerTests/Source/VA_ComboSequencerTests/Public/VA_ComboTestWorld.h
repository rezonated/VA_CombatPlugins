// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorTestSpawner.h"
#include "Graph/VA_GraphNodeType.h"
#include "Net/VA_ComboStep.h"
#include "Templates/Function.h"

class APawn;
class APlayerController;
class AVA_ComboTestCharacter;
class UAnimMontage;
class UVA_ComboComponent;
class UVA_ComboTestExecutor;
class UVA_GraphAsset;
struct FVA_NodeTransitionRule;

namespace VA_ComboTests
{
	inline constexpr float TickStep = 1.f / 30.f;

	// Generated content under /VA_ComboSequencerTests/Generated/, nullptr when the content commandlet has not run
	VA_COMBOSEQUENCERTESTS_API UVA_GraphAsset* LoadGraph(const TCHAR* AssetName);
	VA_COMBOSEQUENCERTESTS_API UAnimMontage* LoadMontage(const TCHAR* AssetName);

	// Transient copy of a generated graph, with its own node infos, for tests that edit the graph
	VA_COMBOSEQUENCERTESTS_API UVA_GraphAsset* CopyGraph(const TCHAR* AssetName);

	// INDEX_NONE when no node has the name or type
	VA_COMBOSEQUENCERTESTS_API int32 FindNode(const UVA_GraphAsset& Graph, const TCHAR* NodeName);
	VA_COMBOSEQUENCERTESTS_API int32 FindNodeOfType(const UVA_GraphAsset& Graph, EVA_GraphNodeType NodeType);

	// Puts a copy of node NodeIndex's first rule ahead of it, with the owner condition VA_ComboSequencer.Test.State.Allowed and an output to
	// TargetIndex: an "if the tag, else" pair on one trigger. The edit stays in memory. Returns a function that restores the node's rules and the
	// graph's arrays.
	VA_COMBOSEQUENCERTESTS_API TFunction<void()> InsertGuardedRule(UVA_GraphAsset& Graph, int32 NodeIndex, int32 TargetIndex);

	// Puts Rule ahead of the rules of Graph's node NodeIndex, with an output to TargetIndex. Returns the same restore function.
	VA_COMBOSEQUENCERTESTS_API TFunction<void()> InsertRule(UVA_GraphAsset& Graph, int32 NodeIndex, const FVA_NodeTransitionRule& Rule, int32 TargetIndex);

	VA_COMBOSEQUENCERTESTS_API FVA_ComboStep MakeStep(
		UVA_GraphAsset* Graph, int32 PreviousIndex, int32 CurrentIndex, int32 TransitionIndex, AActor* Target = nullptr, uint8 StepId = 0);

	// Replaces the executor chosen at BeginPlay
	VA_COMBOSEQUENCERTESTS_API UVA_ComboTestExecutor& UseTestExecutor(UVA_ComboComponent& Component);

	// Possesses Pawn with a new player controller that has a player state, so the pawn counts as player-controlled. A unit world has no game
	// mode to create the player state.
	VA_COMBOSEQUENCERTESTS_API APlayerController& PossessAsPlayer(APawn& Pawn);

	// Possesses Pawn with a player controller that is not local, so in a world without a net driver the pawn is player-controlled, not locally
	// controlled, and has authority: the server copy of a remote client's pawn
	VA_COMBOSEQUENCERTESTS_API APlayerController& PossessAsRemotePlayer(APawn& Pawn);

	// A standalone game world that has begun play, with authority over every actor. Unpossessed and AI-controlled pawns drive their combos there.
	struct VA_COMBOSEQUENCERTESTS_API FTestWorld
	{
		FActorTestSpawner Spawner;

		FTestWorld() = default;
		~FTestWorld();

		// Creates the world and begins play on first use
		UWorld& Get();

		// The test game mode's floor: a 100 x 100 m slab whose top is at Z 0
		void SpawnFloor();

		AVA_ComboTestCharacter& SpawnCharacter(const FVector& Location, const FRotator& Rotation = FRotator::ZeroRotator, UClass* Class = nullptr);

		// Advances whole frames: GFrameCounter, which the frame checks and next-tick timers use, then the world
		void Tick(float Seconds);

		// Ticks until Condition holds, false when TimeoutSeconds pass first
		bool TickUntil(TFunctionRef<bool()> Condition, float TimeoutSeconds);

	private:
		bool bBegunPlay = false;
	};
} // namespace VA_ComboTests
