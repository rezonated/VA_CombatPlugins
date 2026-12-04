// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboTestWorld.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Animation/AnimMontage.h"
#include "CoreGlobals.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_GraphNodeInfoBase.h"
#include "UObject/Package.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestExecutor.h"
#include "VA_ComboTestGameMode.h"

namespace VA_ComboTests
{
	namespace Private
	{
		FString GeneratedObjectPath(const TCHAR* AssetName)
		{
			return FString::Printf(TEXT("/VA_ComboSequencerTests/Generated/%s.%s"), AssetName, AssetName);
		}
	} // namespace Private

	UVA_GraphAsset* LoadGraph(const TCHAR* AssetName)
	{
		return LoadObject<UVA_GraphAsset>(nullptr, *Private::GeneratedObjectPath(AssetName));
	}

	UAnimMontage* LoadMontage(const TCHAR* AssetName)
	{
		return LoadObject<UAnimMontage>(nullptr, *Private::GeneratedObjectPath(AssetName));
	}

	UVA_GraphAsset* CopyGraph(const TCHAR* AssetName)
	{
		const UVA_GraphAsset* Source = LoadGraph(AssetName);
		if (!Source)
		{
			return nullptr;
		}

		UVA_GraphAsset* Copy =
			DuplicateObject(Source, GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UVA_GraphAsset::StaticClass(), AssetName));
		Copy->RebuildLookups();
		return Copy;
	}

	TFunction<void()> InsertGuardedRule(UVA_GraphAsset& Graph, int32 NodeIndex, int32 TargetIndex)
	{
		const UVA_GraphNodeInfo* Info = Cast<UVA_GraphNodeInfo>(Graph.GetNodeInfo(NodeIndex));
		if (!Info || Info->Transitions.IsEmpty())
		{
			return [] {};
		}

		FVA_NodeTransitionRule Guarded = Info->Transitions[0];
		Guarded.OwnerMustHaveTags.AddTag(VA_ComboSequencerTestTags::State_Allowed);
		return InsertRule(Graph, NodeIndex, Guarded, TargetIndex);
	}

	TFunction<void()> InsertRule(UVA_GraphAsset& Graph, int32 NodeIndex, const FVA_NodeTransitionRule& Rule, int32 TargetIndex)
	{
		UVA_GraphNodeInfo* Info = Cast<UVA_GraphNodeInfo>(Graph.GetNodeInfo(NodeIndex));
		if (!Info)
		{
			return [] {};
		}

		TFunction<void()> Restore = [WeakGraph = TWeakObjectPtr<UVA_GraphAsset>(&Graph), WeakInfo = TWeakObjectPtr<UVA_GraphNodeInfo>(Info),
										Nodes = Graph.Nodes, OutputTargets = Graph.OutputTargets, Rules = Info->Transitions]()
		{
			UVA_GraphAsset* RestoredGraph = WeakGraph.Get();
			UVA_GraphNodeInfo* RestoredInfo = WeakInfo.Get();
			if (RestoredGraph && RestoredInfo)
			{
				RestoredInfo->Transitions = Rules;
				RestoredGraph->Nodes = Nodes;
				RestoredGraph->OutputTargets = OutputTargets;
				RestoredGraph->RebuildLookups();
			}
		};

		// The node's outputs are contiguous, so every later node's outputs move up by one
		FVA_GraphNode& Node = Graph.Nodes[NodeIndex];
		Info->Transitions.Insert(Rule, 0);
		Graph.OutputTargets.Insert(static_cast<int16>(TargetIndex), Node.FirstOutput);
		for (int32 OtherIndex = NodeIndex + 1; OtherIndex < Graph.Nodes.Num(); ++OtherIndex)
		{
			++Graph.Nodes[OtherIndex].FirstOutput;
		}
		++Node.NumOutputs;
		Graph.RebuildLookups();
		return Restore;
	}

	int32 FindNode(const UVA_GraphAsset& Graph, const TCHAR* NodeName)
	{
		return Graph.FindNodeIndexByName(FName(NodeName));
	}

	int32 FindNodeOfType(const UVA_GraphAsset& Graph, EVA_GraphNodeType NodeType)
	{
		return Graph.Nodes.IndexOfByPredicate([NodeType](const FVA_GraphNode& Node) { return Node.NodeType == NodeType; });
	}

	FVA_ComboStep MakeStep(UVA_GraphAsset* Graph, int32 PreviousIndex, int32 CurrentIndex, int32 TransitionIndex, AActor* Target, uint8 StepId)
	{
		FVA_ComboStep Step;
		Step.GraphAsset = Graph;
		Step.Target = Target;
		Step.Data.PreviousNodeIndex = static_cast<int16>(PreviousIndex);
		Step.Data.CurrentNodeIndex = static_cast<int16>(CurrentIndex);
		Step.Data.TransitionIndex = static_cast<int8>(TransitionIndex);
		Step.Data.StepId = StepId;
		return Step;
	}

	UVA_ComboTestExecutor& UseTestExecutor(UVA_ComboComponent& Component)
	{
		UVA_ComboTestExecutor* Executor = NewObject<UVA_ComboTestExecutor>(&Component);
		Component.SetExecutor(Executor);
		return *Executor;
	}

	namespace Private
	{
		APlayerController& Possess(APawn& Pawn, bool bLocal)
		{
			UWorld* World = Pawn.GetWorld();
			APlayerController* PlayerController = World->SpawnActor<APlayerController>();

			// Without a net driver a player controller is local only with a ULocalPlayer. The game mode marks local controllers the same way.
			if (bLocal)
			{
				PlayerController->SetAsLocalPlayerController();
			}
			PlayerController->PlayerState = World->SpawnActor<APlayerState>();
			PlayerController->Possess(&Pawn);
			return *PlayerController;
		}
	} // namespace Private

	APlayerController& PossessAsPlayer(APawn& Pawn)
	{
		return Private::Possess(Pawn, true);
	}

	APlayerController& PossessAsRemotePlayer(APawn& Pawn)
	{
		return Private::Possess(Pawn, false);
	}

	FTestWorld::~FTestWorld()
	{
		// The spawner destroys the world, which warns when the world is still in play
		if (bBegunPlay)
		{
			Spawner.GetWorld().EndPlay(EEndPlayReason::Quit);
		}
	}

	UWorld& FTestWorld::Get()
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

	void FTestWorld::SpawnFloor()
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const FTransform FloorTransform(FRotator::ZeroRotator, FVector(0.0, 0.0, -50.0), FVector(100.0, 100.0, 1.0));
		Get().SpawnActor<AVA_ComboTestFloor>(AVA_ComboTestFloor::StaticClass(), FloorTransform, SpawnParams);
	}

	AVA_ComboTestCharacter& FTestWorld::SpawnCharacter(const FVector& Location, const FRotator& Rotation, UClass* Class)
	{
		Get();

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return Spawner.SpawnActorAt<AVA_ComboTestCharacter>(Location, Rotation, SpawnParams, Class);
	}

	void FTestWorld::Tick(float Seconds)
	{
		UWorld& World = Get();
		for (float Elapsed = 0.f; Elapsed < Seconds - UE_KINDA_SMALL_NUMBER; Elapsed += TickStep)
		{
			++GFrameCounter;
			World.Tick(LEVELTICK_All, FMath::Min(TickStep, Seconds - Elapsed));
		}
	}

	bool FTestWorld::TickUntil(TFunctionRef<bool()> Condition, float TimeoutSeconds)
	{
		UWorld& World = Get();
		for (float Elapsed = 0.f; Elapsed < TimeoutSeconds; Elapsed += TickStep)
		{
			if (Condition())
			{
				return true;
			}

			++GFrameCounter;
			World.Tick(LEVELTICK_All, TickStep);
		}
		return Condition();
	}
} // namespace VA_ComboTests
