// Copyright (c) 2026 Vanan Andreas.

#include "ActorComponents/VA_ComboComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "CQTest.h"
#include "Engine/World.h"
#include "Execution/VA_ComboNodePlayback.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestExecutor.h"
#include "VA_ComboTestGameMode.h"
#include "VA_ComboTestWorld.h"

namespace VA_ComboUnitTargetingPlaybackTests
{
	using namespace VA_ComboTests;

	constexpr EAutomationTestFlags ComboTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// Characters stand on the test floor, whose top is at Z 0
	constexpr double StandZ = 90.0;

	TEST_CLASS_WITH_FLAGS(Targeting, "VA.ComboSequencer.Unit", ComboTestFlags)
	{
		FTestWorld World;
		AVA_ComboTestCharacter* Owner = nullptr;
		UVA_ComboComponent* Combo = nullptr;

		BEFORE_EACH()
		{
			World.SpawnFloor();
			Owner = &World.SpawnCharacter(FVector(0.0, 0.0, StandZ));
			Combo = Owner->GetComboComponent();
		}

		// Runs node A of the graph on the test executor and returns its step
		const FVA_ComboStep* RunNodeA(UVA_GraphAsset * Graph)
		{
			UVA_ComboTestExecutor& Executor = UseTestExecutor(*Combo);
			if (!Graph || !Combo->TryStartGraph(Graph) || Executor.ExecutedSteps.IsEmpty())
			{
				return nullptr;
			}
			return &Executor.ExecutedSteps[0];
		}

		UVA_GraphAsset* CopyWithStrategy(EVA_TargetSelectionStrategy Strategy)
		{
			UVA_GraphAsset* Graph = CopyGraph(TEXT("CG_VA_Basic"));
			if (UVA_GraphNodeInfo* InfoA = Graph ? Cast<UVA_GraphNodeInfo>(Graph->GetNodeInfo(FindNode(*Graph, TEXT("A")))) : nullptr)
			{
				InfoA->TargetSelectionWeights.Strategy = Strategy;
			}
			return Graph;
		}

		TEST_METHOD(PicksBestScored)
		{
			AVA_ComboTestCharacter& NearFront = World.SpawnCharacter(FVector(300.0, 0.0, StandZ));
			World.SpawnCharacter(FVector(1000.0, 0.0, StandZ));
			World.SpawnCharacter(FVector(-300.0, 0.0, StandZ));

			const FVA_ComboStep* Step = RunNodeA(LoadGraph(TEXT("CG_VA_Basic")));
			ASSERT_THAT(IsNotNull(Step));
			ASSERT_THAT(IsTrue(Step->Target == &NearFront, FString::Printf(TEXT("picked %s"), *GetNameSafe(Step->Target))));
		}

		TEST_METHOD(MovedAwayCandidateIsNotPicked)
		{
			// A candidate straight ahead outscores a nearer one to the side on aim and facing. After it walks out of range, the next query must not
			// pick it, although the previous query found it.
			AVA_ComboTestCharacter& Ahead = World.SpawnCharacter(FVector(300.0, 0.0, StandZ));
			const FVA_ComboStep* First = RunNodeA(LoadGraph(TEXT("CG_VA_Basic")));
			ASSERT_THAT(IsNotNull(First));
			ASSERT_THAT(IsTrue(First->Target == &Ahead, FString::Printf(TEXT("first query picked %s"), *GetNameSafe(First->Target))));

			Combo->StopGraph();
			Combo->SetCurrentTarget(nullptr);
			Ahead.SetActorLocation(FVector(3000.0, 0.0, StandZ));
			AVA_ComboTestCharacter& Side = World.SpawnCharacter(FVector(400.0, 400.0, StandZ));
			World.Tick(TickStep);

			const FVA_ComboStep* Second = RunNodeA(LoadGraph(TEXT("CG_VA_Basic")));
			ASSERT_THAT(IsNotNull(Second));
			ASSERT_THAT(IsTrue(Second->Target == &Side, FString::Printf(TEXT("second query picked %s"), *GetNameSafe(Second->Target))));
		}

		TEST_METHOD(LOSSkipsOccluded)
		{
			AVA_ComboTestCharacter& Occluded = World.SpawnCharacter(FVector(300.0, 0.0, StandZ));
			AVA_ComboTestCharacter& Visible = World.SpawnCharacter(FVector(1000.0, 400.0, StandZ));

			// A wall at X 150, 100 cm wide on Y, blocks only the line to the nearer candidate
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			World.Get().SpawnActor<AVA_ComboTestFloor>(
				AVA_ComboTestFloor::StaticClass(), FTransform(FRotator::ZeroRotator, FVector(150.0, 0.0, 150.0), FVector(0.2, 1.0, 4.0)), SpawnParams);

			const FVA_ComboStep* Step = RunNodeA(LoadGraph(TEXT("CG_VA_Basic")));
			ASSERT_THAT(IsNotNull(Step));
			ASSERT_THAT(IsTrue(Step->Target != &Occluded, TEXT("the occluded candidate is skipped")));
			ASSERT_THAT(IsTrue(Step->Target == &Visible, FString::Printf(TEXT("picked %s"), *GetNameSafe(Step->Target))));
		}

		TEST_METHOD(GroundStrategy)
		{
			// A player-controlled owner, because an unpossessed one stops without a target and the ground strategy has none
			Owner->SetActorLocation(FVector(0.0, 0.0, 200.0));
			PossessAsPlayer(*Owner);

			const FVA_ComboStep* Step = RunNodeA(CopyWithStrategy(EVA_TargetSelectionStrategy::Ground));
			ASSERT_THAT(IsNotNull(Step));
			ASSERT_THAT(IsTrue(Step->Data.HasWarp()));
			ASSERT_THAT(IsNear(0.0, Step->Data.WarpLocation.Z, 5.0, FString::Printf(TEXT("warp Z %.1f"), Step->Data.WarpLocation.Z)));
		}

		TEST_METHOD(AttackerStrategy)
		{
			AVA_ComboTestCharacter& Attacker = World.SpawnCharacter(FVector(300.0, 300.0, StandZ));
			World.SpawnCharacter(FVector(300.0, 0.0, StandZ));
			Combo->AddAttacker(&Attacker);

			const FVA_ComboStep* Step = RunNodeA(CopyWithStrategy(EVA_TargetSelectionStrategy::Attacker));
			ASSERT_THAT(IsNotNull(Step));
			ASSERT_THAT(IsTrue(Step->Target == &Attacker, FString::Printf(TEXT("picked %s"), *GetNameSafe(Step->Target))));
		}

		TEST_METHOD(TeamRules)
		{
			AVA_ComboTestCharacter& Other = World.SpawnCharacter(FVector(300.0, 0.0, StandZ));
			ASSERT_THAT(IsTrue(Combo->IsValidTarget(&Other), TEXT("team 0")));

			Combo->SetTeamID(1);
			Other.GetComboComponent()->SetTeamID(1);
			ASSERT_THAT(IsFalse(Combo->IsValidTarget(&Other), TEXT("same non-zero team")));

			Other.GetComboComponent()->SetTeamID(2);
			ASSERT_THAT(IsTrue(Combo->IsValidTarget(&Other), TEXT("different non-zero team")));
		}
	};

	TEST_CLASS_WITH_FLAGS(Playback, "VA.ComboSequencer.Unit", ComboTestFlags)
	{
		FTestWorld World;
		AVA_ComboTestCharacter* Owner = nullptr;
		AVA_ComboTestCharacter* Target = nullptr;

		BEFORE_EACH()
		{
			Owner = &World.SpawnCharacter(FVector::ZeroVector);
			Target = &World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
		}

		TEST_METHOD(CollisionRestore)
		{
			UCapsuleComponent* Capsule = Owner->GetCapsuleComponent();
			USkeletalMeshComponent* Mesh = Owner->GetMesh();
			UCapsuleComponent* TargetCapsule = Target->GetCapsuleComponent();
			Capsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
			Mesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
			TargetCapsule->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);

			UVA_GraphNodeInfo* NodeInfo = NewObject<UVA_GraphNodeInfo>();
			NodeInfo->CollisionChannelsToIgnore = {ECC_Pawn};
			NodeInfo->TargetCollisionChannelsToIgnore = {ECC_Pawn};

			FVA_ComboNodePlayback Playback;
			Playback.Begin(*Owner, *NodeInfo, Target, FVA_ComboStepData(), true);
			const ECollisionResponse CapsuleDuring = Capsule->GetCollisionResponseToChannel(ECC_Pawn);
			const ECollisionResponse MeshDuring = Mesh->GetCollisionResponseToChannel(ECC_Pawn);
			const ECollisionEnabled::Type TargetDuring = TargetCapsule->GetCollisionEnabled();
			Playback.End();

			ASSERT_THAT(IsTrue(CapsuleDuring == ECR_Ignore && MeshDuring == ECR_Ignore, TEXT("both owner components ignore ECC_Pawn during the node")));
			ASSERT_THAT(IsTrue(Capsule->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block, TEXT("the capsule blocks again")));
			ASSERT_THAT(IsTrue(Mesh->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Overlap, TEXT("the mesh overlaps again")));
			ASSERT_THAT(IsTrue(TargetDuring == ECollisionEnabled::QueryAndPhysics && TargetCapsule->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics,
				TEXT("the target's CollisionEnabled never changes")));
		}

		TEST_METHOD(MovementModes)
		{
			UCharacterMovementComponent* Movement = Owner->GetCharacterMovement();
			UVA_GraphNodeInfo* NodeInfo = NewObject<UVA_GraphNodeInfo>();
			NodeInfo->MovementMode = MOVE_Flying;
			NodeInfo->MovementModeOnEnd = MOVE_Falling;

			FVA_ComboNodePlayback Playback;
			Playback.Begin(*Owner, *NodeInfo, nullptr, FVA_ComboStepData(), true);
			ASSERT_THAT(IsTrue(Movement->MovementMode == MOVE_Flying, TEXT("Begin sets the node's mode")));
			Playback.End();
			ASSERT_THAT(IsTrue(Movement->MovementMode == MOVE_Falling, TEXT("End while flying applies MovementModeOnEnd")));

			Playback.Begin(*Owner, *NodeInfo, nullptr, FVA_ComboStepData(), true);
			Movement->SetMovementMode(MOVE_Walking);
			Playback.End();
			ASSERT_THAT(IsTrue(Movement->MovementMode == MOVE_Walking, TEXT("End while walking keeps walking")));
		}
	};
} // namespace VA_ComboUnitTargetingPlaybackTests
