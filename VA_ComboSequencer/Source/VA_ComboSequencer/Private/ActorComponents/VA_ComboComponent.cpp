// Copyright (c) 2026 Vanan Andreas.

#include "ActorComponents/VA_ComboComponent.h"

#include "Algo/StableSort.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/HitResult.h"
#include "Engine/LocalPlayer.h"
#include "Engine/NetConnection.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "Execution/VA_ComboExecutor.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Graph/TransitionValidators/VA_TransitionValidator.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "HAL/IConsoleManager.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "MotionWarpingComponent.h"
#include "Net/Core/PushModel/PushModel.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "UObject/UObjectHash.h"
#include "VisualLogger/VisualLogger.h"
#include "VA_ComboBlueprintLibrary.h"
#include "VA_ComboProfiling.h"
#include "VA_ComboSequencerLog.h"
#include "VA_ComboSequencerTags.h"

#if UE_WITH_IRIS
#include "Iris/ReplicationSystem/ReplicationSystem.h"
#include "Net/Iris/ReplicationSystem/ReplicationSystemUtil.h"
#endif

DECLARE_CYCLE_STAT(TEXT("Tick"), STAT_VA_Combo_Tick, STATGROUP_VA_Combo);
DECLARE_CYCLE_STAT(TEXT("StartGraph"), STAT_VA_Combo_StartGraph, STATGROUP_VA_Combo);
DECLARE_CYCLE_STAT(TEXT("ExecuteCurrentNode"), STAT_VA_Combo_ExecuteCurrentNode, STATGROUP_VA_Combo);
DECLARE_CYCLE_STAT(TEXT("ProceedAfterNode"), STAT_VA_Combo_ProceedAfterNode, STATGROUP_VA_Combo);
DECLARE_CYCLE_STAT(TEXT("NodeFinished"), STAT_VA_Combo_NodeFinished, STATGROUP_VA_Combo);
DECLARE_CYCLE_STAT(TEXT("Input"), STAT_VA_Combo_Input, STATGROUP_VA_Combo);
DECLARE_CYCLE_STAT(TEXT("ComboEvent"), STAT_VA_Combo_ComboEvent, STATGROUP_VA_Combo);
DECLARE_CYCLE_STAT(TEXT("OwnerTagChanged"), STAT_VA_Combo_OwnerTagChanged, STATGROUP_VA_Combo);
DECLARE_CYCLE_STAT(TEXT("PickBestTarget"), STAT_VA_Combo_PickBestTarget, STATGROUP_VA_Combo);
DECLARE_CYCLE_STAT(TEXT("Server_ExecuteStep"), STAT_VA_Combo_ServerExecuteStep, STATGROUP_VA_Combo);
DECLARE_CYCLE_STAT(TEXT("ValidateStep"), STAT_VA_Combo_ValidateStep, STATGROUP_VA_Combo);
DECLARE_CYCLE_STAT(TEXT("AcceptStep"), STAT_VA_Combo_AcceptStep, STATGROUP_VA_Combo);
DECLARE_CYCLE_STAT(TEXT("NoteServerEvent"), STAT_VA_Combo_NoteServerEvent, STATGROUP_VA_Combo);
DECLARE_CYCLE_STAT(TEXT("ReportHit"), STAT_VA_Combo_ReportHit, STATGROUP_VA_Combo);
DECLARE_CYCLE_STAT(TEXT("OnRep_PlaybackRep"), STAT_VA_Combo_OnRepPlaybackRep, STATGROUP_VA_Combo);

namespace VA_ComboComponentPrivate
{
	constexpr int32 MaxChainDepth = 32;
	constexpr int32 MaxHopDepth = 32;
	constexpr float TargetDistanceTolerance = 100.f;

#if !UE_BUILD_SHIPPING
	TAutoConsoleVariable<bool> CVarSendStepsEarly(TEXT("VA.ComboSequencer.Debug.SendStepsEarly"), false,
		TEXT("The driver interrupts the current node on every matching input and sends the next step at once, ignoring transition windows "
			 "and blend-out. Used by cheat tests."));

	TAutoConsoleVariable<bool> CVarClaimLongHolds(TEXT("VA.ComboSequencer.Debug.ClaimLongHolds"), false,
		TEXT("The driver resolves every charge as if it reached the highest hold time of its input, however short the hold. Used by cheat tests."));
#endif

	// The rules of Action on a node form charge levels when one of them has a hold time
	bool IsChargedAction(const UVA_GraphNodeInfo& NodeInfo, const UInputAction* Action)
	{
		return Action
			&& NodeInfo.Transitions.ContainsByPredicate(
				[Action](const FVA_NodeTransitionRule& Rule) { return Rule.InputAction == Action && Rule.HoldTime > 0.f; });
	}

	// The number of distinct hold times of Action's rules from above 0 up to Hold
	int32 GetChargeLevel(const UVA_GraphNodeInfo& NodeInfo, const UInputAction* Action, double Hold)
	{
		const TArray<FVA_NodeTransitionRule>& Rules = NodeInfo.Transitions;
		int32 Level = 0;
		for (int32 Index = 0; Index < Rules.Num(); ++Index)
		{
			const float HoldTime = Rules[Index].HoldTime;
			if (Rules[Index].InputAction != Action || HoldTime <= 0.f || HoldTime > Hold)
			{
				continue;
			}

			bool bCounted = false;
			for (int32 Earlier = 0; Earlier < Index && !bCounted; ++Earlier)
			{
				bCounted = Rules[Earlier].InputAction == Action && Rules[Earlier].HoldTime == HoldTime;
			}
			Level += bCounted ? 0 : 1;
		}
		return Level;
	}

	// The lowest hold time of Action's rules above Hold, negative without one
	float GetNextHoldTime(const UVA_GraphNodeInfo& NodeInfo, const UInputAction* Action, double Hold)
	{
		float Next = -1.f;
		for (const FVA_NodeTransitionRule& Rule : NodeInfo.Transitions)
		{
			if (Rule.InputAction == Action && Rule.HoldTime > Hold && (Next < 0.f || Rule.HoldTime < Next))
			{
				Next = Rule.HoldTime;
			}
		}
		return Next;
	}

	// A node's name for debug output: Start, its NodeName, or its index
	FString GetNodeLabel(const UVA_GraphAsset* Asset, int32 NodeIndex)
	{
		const FVA_GraphNode* Node = Asset ? Asset->GetNode(NodeIndex) : nullptr;
		if (!Node)
		{
			return TEXT("none");
		}
		if (Node->NodeType == EVA_GraphNodeType::StartNode)
		{
			return TEXT("Start");
		}
		return Node->NodeInfo && !Node->NodeInfo->NodeName.IsNone() ? Node->NodeInfo->NodeName.ToString() : FString::Printf(TEXT("node %d"), NodeIndex);
	}

	// "step 3 of CG_VA_Basic, A to B", or "step 4 of CG_VA_LinkTarget, A of CG_VA_Link to F1" through a link, for the visual logger
	FString DescribeStep(const FVA_ComboStep& Step)
	{
		FString Previous = GetNodeLabel(Step.GetOriginAsset(), Step.Data.PreviousNodeIndex);
		if (Step.OriginGraphAsset)
		{
			Previous += TEXT(" of ") + Step.OriginGraphAsset->GetName();
		}
		return FString::Printf(TEXT("step %u of %s, %s to %s"), static_cast<uint32>(Step.Data.StepId), *GetNameSafe(Step.GraphAsset), *Previous,
			*GetNodeLabel(Step.GraphAsset, Step.Data.CurrentNodeIndex));
	}

	// The context of the step's node payloads. The rule that led to the node is on the previous node, when that is a combo node.
	FVA_ComboPayloadContext MakePayloadContext(UVA_ComboComponent& Component, const FVA_ComboStep& Step, EVA_ComboPayloadRole Role)
	{
		FVA_ComboPayloadContext Context;
		Context.Component = &Component;
		Context.Target = Step.Target;
		Context.Graph = Step.GraphAsset;
		Context.NodeIndex = Step.Data.CurrentNodeIndex;
		Context.PreviousNodeIndex = Step.Data.PreviousNodeIndex;
		Context.RuleIndex = Step.Data.TransitionIndex;
		Context.PreviousGraph = Step.GetOriginAsset();
		Context.Role = Role;

		const UVA_GraphNodeInfo* PreviousInfo =
			Context.PreviousGraph ? Cast<UVA_GraphNodeInfo>(Context.PreviousGraph->GetNodeInfo(Step.Data.PreviousNodeIndex)) : nullptr;
		const FVA_NodeTransitionRule* Rule =
			PreviousInfo && PreviousInfo->Transitions.IsValidIndex(Step.Data.TransitionIndex) ? &PreviousInfo->Transitions[Step.Data.TransitionIndex] : nullptr;
		if (Rule && Rule->InputAction && Rule->HoldTime > 0.f)
		{
			Context.RuleHoldTime = Rule->HoldTime;
			Context.ChargeLevel = GetChargeLevel(*PreviousInfo, Rule->InputAction, Rule->HoldTime);
		}
		return Context;
	}

#if !UE_BUILD_SHIPPING
	float GetMaxHoldTime(const UVA_GraphNodeInfo& NodeInfo, const UInputAction* Action)
	{
		float Max = 0.f;
		for (const FVA_NodeTransitionRule& Rule : NodeInfo.Transitions)
		{
			Max = Rule.InputAction == Action ? FMath::Max(Max, Rule.HoldTime) : Max;
		}
		return Max;
	}
#endif
} // namespace VA_ComboComponentPrivate

#if WITH_EDITOR
FVA_OnDebugNodeChanged UVA_ComboComponent::OnDebugNodeChanged;
#endif

FVA_OnStepStarted UVA_ComboComponent::OnAnyStepStarted;

UVA_ComboComponent::UVA_ComboComponent()
{
	// Ticks only while a charge waits for its next hold time
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	SetIsReplicatedByDefault(true);
}

void UVA_ComboComponent::OnRegister()
{
	Super::OnRegister();

	OwnerCharacter = Cast<ACharacter>(GetOwner());
}

void UVA_ComboComponent::BeginPlay()
{
	Super::BeginPlay();

	if (!OwnerCharacter)
	{
		UE_LOG(LogVA_ComboSequencer, Error, TEXT("%s needs an ACharacter owner, %s is not one."), *GetName(), *GetNameSafe(GetOwner()));
		return;
	}

	TimingCredit = StepTimingBurst;

	if (!Executor)
	{
		SetExecutor(CreateDefaultExecutor());
	}

	if (!Executor)
	{
		UE_LOG(LogVA_ComboSequencer, Error, TEXT("%s found no combo executor for %s."), *GetName(), *GetNameSafe(GetOwner()));
	}

	// The executor and the GAS bridge raise it too, so the last reason is recorded from the delegate
	OnServerStepRejected.AddUObject(this, &UVA_ComboComponent::RecordServerReject);

	if (!OwnerCharacter->FindComponentByClass<UMotionWarpingComponent>())
	{
		UE_LOG(LogVA_ComboSequencer, Warning, TEXT("%s has no motion warping component, combo nodes play without warping."), *GetNameSafe(GetOwner()));
	}

	for (UVA_GraphAsset* ComboAsset : DefaultCombos)
	{
		AddComboAsset(ComboAsset);
	}

	OwnerCharacter->ReceiveControllerChangedDelegate.AddUniqueDynamic(this, &UVA_ComboComponent::HandleControllerChanged);
	OwnerCharacter->ReceiveRestartedDelegate.AddUniqueDynamic(this, &UVA_ComboComponent::HandlePawnRestarted);

	RefreshInputBindings();

	// Server_ExecuteStep keeps the default Iris send policy. A client drops ScheduleAsOOB attachments to objects it does not replicate, which
	// includes every object it calls server RPCs on.
}

void UVA_ComboComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopGraph();
	ClearAuthoritativeState();
	RemoveInputBindings();

	if (OwnerCharacter)
	{
		OwnerCharacter->ReceiveControllerChangedDelegate.RemoveDynamic(this, &UVA_ComboComponent::HandleControllerChanged);
		OwnerCharacter->ReceiveRestartedDelegate.RemoveDynamic(this, &UVA_ComboComponent::HandlePawnRestarted);
	}

	SetExecutor(nullptr);

	Super::EndPlay(EndPlayReason);
}

void UVA_ComboComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	VA_COMBO_SCOPE(Tick);

	if (ChargeState.Action && NextChargeHoldTime >= 0.f && GetChargeClock() - ChargeStartTime >= NextChargeHoldTime)
	{
		UpdateChargeLevel(*ChargeState.Action);
	}
}

void UVA_ComboComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	FDoRepLifetimeParams Params;
	Params.bIsPushBased = true;

	Params.Condition = COND_None;
	DOREPLIFETIME_WITH_PARAMS_FAST(UVA_ComboComponent, TeamID, Params);

	Params.Condition = COND_OwnerOnly;
	DOREPLIFETIME_WITH_PARAMS_FAST(UVA_ComboComponent, Attackers, Params);

	Params.Condition = COND_SkipOwner;
	DOREPLIFETIME_WITH_PARAMS_FAST(UVA_ComboComponent, PlaybackRep, Params);
	DOREPLIFETIME_WITH_PARAMS_FAST(UVA_ComboComponent, ChargeState, Params);

	Params.Condition = COND_InitialOnly;
	DOREPLIFETIME_WITH_PARAMS_FAST(UVA_ComboComponent, PlaybackElapsed, Params);
}

void UVA_ComboComponent::PreReplication(IRepChangedPropertyTracker& ChangedPropertyTracker)
{
	Super::PreReplication(ChangedPropertyTracker);

	// Keeps PlaybackElapsed current while the montage of PlaybackRep is active on the server, for the clients that receive the owner for the
	// first time in this replication. Once it stops, PlaybackElapsed becomes -1 and stays until the next montage, so an idle owner marks
	// nothing dirty.
	if (PlaybackRep.Montage && PlaybackElapsed >= 0.f)
	{
		const USkeletalMeshComponent* Mesh = OwnerCharacter ? OwnerCharacter->GetMesh() : nullptr;
		const UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
		PlaybackElapsed = AnimInstance && AnimInstance->Montage_IsActive(PlaybackRep.Montage)
							? FMath::Max(static_cast<float>(GetServerWorldTime() - PlaybackRep.ServerStartTime), 0.f)
							: -1.f;
		MARK_PROPERTY_DIRTY_FROM_NAME(UVA_ComboComponent, PlaybackElapsed, this);
	}
}

void UVA_ComboComponent::OnReplicationStartedForIris(const FOnReplicationStartedParams& Params)
{
	Super::OnReplicationStartedForIris(Params);

#if UE_WITH_IRIS
	if (UReplicationSystem* ReplicationSystem = UE::Net::FReplicationSystemUtil::GetReplicationSystem(GetOwner()))
	{
		ReplicationSystem->SetRPCSendPolicyFlags(
			FindFunctionChecked(GET_FUNCTION_NAME_CHECKED(UVA_ComboComponent, Client_RejectStep)), UE::Net::ENetObjectAttachmentSendPolicyFlags::SendImmediate);
		ReplicationSystem->SetRPCSendPolicyFlags(FindFunctionChecked(GET_FUNCTION_NAME_CHECKED(UVA_ComboComponent, Client_CancelCombo)),
			UE::Net::ENetObjectAttachmentSendPolicyFlags::SendImmediate);
	}
#endif
}

// Combo assets

void UVA_ComboComponent::AddComboAsset(UVA_GraphAsset* ComboAsset)
{
	if (!ComboAsset)
	{
		return;
	}

	// An asset a link registered is now registered for itself, and stays when that link goes
	if (ComboAssets.Contains(ComboAsset))
	{
		LinkedComboAssets.Remove(ComboAsset);
		return;
	}

	// The server accepts steps of registered assets only, so the assets it links to come with it, recursively, as full registrations
	TArray<UVA_GraphAsset*, TInlineAllocator<4>> Added = {ComboAsset};
	for (int32 Index = 0; Index < Added.Num(); ++Index)
	{
		const UVA_GraphAsset& Asset = *Added[Index];
		ComboAssets.Add(Added[Index]);
		for (int32 NodeIndex = 0; NodeIndex < Asset.Nodes.Num(); ++NodeIndex)
		{
			UVA_GraphAsset* Linked = Asset.GetLinkedGraph(NodeIndex);
			if (Linked && !ComboAssets.Contains(Linked) && !Added.Contains(Linked))
			{
				Added.Add(Linked);
				LinkedComboAssets.Add(Linked);
			}
		}
	}

	Algo::StableSort(ComboAssets, [](const TObjectPtr<UVA_GraphAsset>& A, const TObjectPtr<UVA_GraphAsset>& B) { return A->Priority > B->Priority; });
	RefreshConditionTags();

	if (Executor)
	{
		for (UVA_GraphAsset* Asset : Added)
		{
			Executor->OnComboAssetAdded(*Asset);
		}
	}

	RefreshInputBindings();
}

void UVA_ComboComponent::RemoveComboAsset(UVA_GraphAsset* AssetToRemove)
{
	if (!AssetToRemove)
	{
		return;
	}

	// An asset that a remaining asset links to stays, as a linked registration. The linked registrations that no remaining asset reaches through
	// links go with it. For an unregistered asset only its run stops.
	TArray<UVA_GraphAsset*, TInlineAllocator<4>> Removed;
	if (ComboAssets.Contains(AssetToRemove))
	{
		LinkedComboAssets.AddUnique(AssetToRemove);
		TArray<const UVA_GraphAsset*, TInlineAllocator<8>> Reached;
		for (UVA_GraphAsset* Asset : ComboAssets)
		{
			if (!LinkedComboAssets.Contains(Asset))
			{
				Reached.Add(Asset);
			}
		}
		for (int32 Index = 0; Index < Reached.Num(); ++Index)
		{
			for (int32 NodeIndex = 0; NodeIndex < Reached[Index]->Nodes.Num(); ++NodeIndex)
			{
				const UVA_GraphAsset* Linked = Reached[Index]->GetLinkedGraph(NodeIndex);
				if (Linked && !Reached.Contains(Linked))
				{
					Reached.Add(Linked);
				}
			}
		}
		for (UVA_GraphAsset* Asset : LinkedComboAssets)
		{
			if (!Reached.Contains(Asset))
			{
				Removed.Add(Asset);
			}
		}
	}
	else
	{
		Removed.Add(AssetToRemove);
	}

	for (UVA_GraphAsset* Asset : Removed)
	{
		if (GraphState.GraphAsset == Asset || GraphState.RunGraphAsset == Asset || EntryAsset == Asset)
		{
			StopGraph();
		}

		if (ServerGraphAsset == Asset || ServerEntryAsset == Asset)
		{
			ClearAuthoritativeState();
		}
	}

	int32 NumRemoved = 0;
	for (UVA_GraphAsset* Asset : Removed)
	{
		NumRemoved += ComboAssets.Remove(Asset);
		LinkedComboAssets.Remove(Asset);
	}
	if (NumRemoved == 0)
	{
		return;
	}
	RefreshConditionTags();

	if (Executor)
	{
		for (UVA_GraphAsset* Asset : Removed)
		{
			Executor->OnComboAssetRemoved(*Asset);
		}
	}

	// Rebinding from the remaining assets drops the removed assets' mapping contexts and activation bindings
	RefreshInputBindings();
}

UVA_GraphAsset* UVA_ComboComponent::GetTopComboAssetByTag(FGameplayTag ComboTag) const
{
	for (UVA_GraphAsset* ComboAsset : ComboAssets)
	{
		if (ComboAsset->Tag == ComboTag)
		{
			return ComboAsset;
		}
	}

	return nullptr;
}

// Graph execution

bool UVA_ComboComponent::TryStartGraph(UVA_GraphAsset* Graph)
{
	return StartGraph(Graph);
}

bool UVA_ComboComponent::TryStartComboByTag(FGameplayTag Tag)
{
	for (int32 AssetIndex = 0; AssetIndex < ComboAssets.Num(); ++AssetIndex)
	{
		UVA_GraphAsset* ComboAsset = ComboAssets[AssetIndex];
		if (ComboAsset->Tag == Tag && StartGraph(ComboAsset))
		{
			return true;
		}
	}

	return false;
}

bool UVA_ComboComponent::StartGraph(UVA_GraphAsset* Graph)
{
	VA_COMBO_SCOPE(StartGraph);

	if (!Graph || !Executor || IsGraphRunning() || !IsDriver())
	{
		return false;
	}

	const int32 StartNodeIndex = Graph->StartNodeIndex;
	const FVA_GraphNode* StartNode = Graph->GetNode(StartNodeIndex);
	const int32 FirstNodeIndex = Graph->GetOutputTarget(StartNodeIndex, 0);
	if (!StartNode || StartNode->NodeType != EVA_GraphNodeType::StartNode || FirstNodeIndex == INDEX_NONE)
	{
		UE_LOG(LogVA_ComboSequencer, Warning, TEXT("%s has no wired start node, the graph does not run."), *GetNameSafe(Graph));
		return false;
	}

	GraphState.GraphAsset = Graph;
	GraphState.RunGraphAsset = Graph;
	GraphState.CurrentNodeIndex = StartNodeIndex;
	GraphState.PreviousNodeIndex = INDEX_NONE;
	CurrentTransitionIndex = INDEX_NONE;
	RunFirstStepId = NextStepId;
	bRunExecutedNode = false;

	Executor->OnGraphStarted(*Graph);
	BindTransitionListeners(*Graph);

	SetCurrentNode(FirstNodeIndex, 0);
	return ExecuteCurrentNode();
}

void UVA_ComboComponent::StopGraph()
{
	const bool bWasRunning = IsGraphRunning();
	const bool bHadNode = bNodeRunning;

	bNodeRunning = false;
	bInterruptRequested = false;
	PendingTrigger = FPendingTrigger();

	// A stopped node cancels its charge. Only a running graph has a driver charge.
	if (bWasRunning)
	{
		StopCharge();
	}

	// The executor reports the interrupted node back, which is ignored now that no node runs
	if (bHadNode && Executor)
	{
		Executor->InterruptNode(-1.f);
	}

	RemoveTransitionListeners();

	if (!bWasRunning)
	{
		return;
	}

	const bool bBroadcast = bRunExecutedNode;
	GraphState.Reset();
	HitSteps[0] = HitSteps[1] = FHitStep();
	EntryAsset = nullptr;
	CurrentTransitionIndex = INDEX_NONE;
	bRunExecutedNode = false;

	if (GetOwnerRole() == ROLE_Authority)
	{
		ClearAuthoritativeState();

		if (bHadNode)
		{
			ClearPlaybackRep();
		}
	}

	if (Executor)
	{
		Executor->OnGraphStopped();
	}

	if (bBroadcast)
	{
		BroadcastDebugNodeChanged(nullptr, INDEX_NONE);
		OnComboGraphFinishedNative.Broadcast();
		OnComboGraphFinished.Broadcast();
	}
}

void UVA_ComboComponent::CancelCombo()
{
	if (GetOwnerRole() != ROLE_Authority)
	{
		return;
	}

	if (IsDriver())
	{
		StopGraph();
		return;
	}

	const bool bHadRun = ServerGraphAsset != nullptr;
	const uint8 StepId = ServerStepId;

	if (bServerNodeActive)
	{
		bServerNodeActive = false;
		if (Executor)
		{
			Executor->InterruptNode(-1.f);
		}
	}

	ClearAuthoritativeState();
	ClearPlaybackRep();

	if (bHadRun)
	{
		UE_VLOG(GetOwner(), LogVA_ComboSequencer, Log, TEXT("Server cancelled the combo at step %u"), static_cast<uint32>(StepId));
		BroadcastDebugNodeChanged(nullptr, INDEX_NONE);
		Client_CancelCombo(StepId);
	}
}

bool UVA_ComboComponent::IsComboActive(FGameplayTag Tag) const
{
	return (GraphState.RunGraphAsset && GraphState.RunGraphAsset->Tag == Tag) || (GraphState.GraphAsset && GraphState.GraphAsset->Tag == Tag);
}

FGuid UVA_ComboComponent::GetActiveNodeGuid() const
{
	if (GraphState.GraphAsset)
	{
		return GraphState.GraphAsset->GetNodeGuid(GraphState.CurrentNodeIndex);
	}

	if (bServerNodeActive && ServerGraphAsset)
	{
		return ServerGraphAsset->GetNodeGuid(ServerCurrentNodeIndex);
	}

	return FGuid();
}

void UVA_ComboComponent::SetCurrentNode(int32 NodeIndex, int32 TransitionIndex)
{
	// A combo node's rule enters the node, also through transition nodes and links. Start enters the first node with none.
	const FVA_GraphNode* Leaving = GraphState.GraphAsset ? GraphState.GraphAsset->GetNode(GraphState.CurrentNodeIndex) : nullptr;
	const EVA_GraphNodeType LeavingType = Leaving ? Leaving->NodeType : EVA_GraphNodeType::StartNode;
	if (LeavingType != EVA_GraphNodeType::TransitionNode)
	{
		const bool bRule = LeavingType == EVA_GraphNodeType::ComboNode;
		EntryAsset = GraphState.GraphAsset;
		EntryNodeIndex = bRule ? GraphState.CurrentNodeIndex : INDEX_NONE;
		EntryRuleIndex = bRule ? TransitionIndex : INDEX_NONE;
		bEntryLinked = false;
	}

	GraphState.PreviousNodeIndex = GraphState.CurrentNodeIndex;
	GraphState.CurrentNodeIndex = NodeIndex;
	CurrentTransitionIndex = TransitionIndex;
}

bool UVA_ComboComponent::ExecuteCurrentNode()
{
	VA_COMBO_SCOPE(ExecuteCurrentNode);

	if (ChainDepth >= VA_ComboComponentPrivate::MaxChainDepth)
	{
		UE_LOG(LogVA_ComboSequencer, Warning, TEXT("%s stopped %s after %d chained nodes, the graph loops without waiting on a node."),
			*GetNameSafe(GetOwner()), *GetNameSafe(GraphState.GraphAsset), ChainDepth);
		StopGraph();
		return false;
	}

	TGuardValue<int32> ChainDepthGuard(ChainDepth, ChainDepth + 1);

	UVA_GraphAsset* Asset = GraphState.GraphAsset;
	const FVA_GraphNode* Node = Asset ? Asset->GetNode(GraphState.CurrentNodeIndex) : nullptr;
	if (!Node)
	{
		StopGraph();
		return false;
	}

	switch (Node->NodeType)
	{
		case EVA_GraphNodeType::EndNode:
			StopGraph();
			return false;

		case EVA_GraphNodeType::TransitionNode:
		{
			const int32 NodeIndex = GraphState.CurrentNodeIndex;
			UVA_GraphAsset* LinkedAsset = Asset->GetLinkedGraph(NodeIndex);
			const int32 TargetNodeIndex = Asset->GetTransitionTarget(NodeIndex);
			if (TargetNodeIndex == INDEX_NONE)
			{
				UE_LOG(LogVA_ComboSequencer, Error, TEXT("Transition node %d in %s has no target, aborting graph."), NodeIndex, *GetNameSafe(Asset));
				StopGraph();
				return false;
			}

			// The server accepts steps of registered assets only. Registering an asset registers the assets it links to.
			if (LinkedAsset && !ComboAssets.Contains(LinkedAsset))
			{
				UE_LOG(LogVA_ComboSequencer, Warning, TEXT("Transition node %d in %s links to %s, which is not registered on %s, aborting graph."), NodeIndex,
					*GetNameSafe(Asset), *GetNameSafe(LinkedAsset), *GetNameSafe(GetOwner()));
				StopGraph();
				return false;
			}

			// SetCurrentNode reads the node it leaves from the current asset, so the run moves to the linked asset after it
			SetCurrentNode(TargetNodeIndex, 0);
			bEntryLinked |= LinkedAsset != nullptr;
			if (LinkedAsset && LinkedAsset != Asset)
			{
				GraphState.GraphAsset = LinkedAsset;
				GraphState.PreviousNodeIndex = INDEX_NONE;
				BindTransitionListeners(*LinkedAsset);
				Executor->OnGraphLinked(*LinkedAsset);
			}
			return ExecuteCurrentNode();
		}

		case EVA_GraphNodeType::ComboNode:
			break;

		default:
			UE_LOG(LogVA_ComboSequencer, Error, TEXT("Node %d in %s cannot be executed, aborting graph."), GraphState.CurrentNodeIndex, *GetNameSafe(Asset));
			StopGraph();
			return false;
	}

	const UVA_GraphNodeInfo* NodeInfo = Cast<UVA_GraphNodeInfo>(Node->NodeInfo);
	if (!NodeInfo)
	{
		UE_LOG(LogVA_ComboSequencer, Error, TEXT("Combo node %d in %s has no node info, aborting graph."), GraphState.CurrentNodeIndex, *GetNameSafe(Asset));
		StopGraph();
		return false;
	}

	if (!PassesMovementModeFilter(*NodeInfo))
	{
		StopGraph();
		return false;
	}

	// The input the decision saw, read before the trigger resets and the node picks its target. The server checks the rules against it, with the
	// modifier list of the asset whose rule the decision took.
	const UVA_GraphAsset* DecisionAsset = bEntryLinked ? EntryAsset.Get() : Asset;
	const FVA_ComboInputState DecisionInput = DecisionAsset && DecisionAsset->HasInputConditions() ? GetDecisionInput(DecisionAsset) : FVA_ComboInputState();
	PendingTrigger = FPendingTrigger();
	bInterruptRequested = false;

	FVA_ComboStep Step;
	Step.GraphAsset = Asset;
	Step.Data.PreviousNodeIndex = static_cast<int16>(GraphState.PreviousNodeIndex);
	Step.Data.CurrentNodeIndex = static_cast<int16>(GraphState.CurrentNodeIndex);
	Step.Data.TransitionIndex = static_cast<int8>(FMath::Min(CurrentTransitionIndex, FVA_ComboStepData::MaxTransitionIndex));
	Step.Data.Input = DecisionInput;

	// A step through a link names the combo node and rule it left, or the Start it began at, in the asset it left
	if (bEntryLinked && EntryAsset)
	{
		const bool bFromStart = EntryNodeIndex == INDEX_NONE;
		Step.OriginGraphAsset = EntryAsset;
		Step.Data.PreviousNodeIndex = static_cast<int16>(bFromStart ? EntryAsset->StartNodeIndex : EntryNodeIndex);
		Step.Data.TransitionIndex = static_cast<int8>(bFromStart ? 0 : FMath::Min(EntryRuleIndex, FVA_ComboStepData::MaxTransitionIndex));
	}
	Step.Target = PickBestTarget(*NodeInfo, Step.Data);

	// AI has no reason to attack without a target
	if ((NodeInfo->bRequiresTarget || !IsPlayerControlled()) && !IsValid(Step.Target))
	{
		StopGraph();
		return false;
	}

	Step.Data.StepId = NextStepId++;
	ActiveStepId = Step.Data.StepId;
	bNodeRunning = true;
	NodeStartTime = GetChargeClock();

	FVA_ComboProfiling::CountStep();
	const EVA_NodeExecuteResult Result = Executor->ExecuteNode(Step);
	if (Result == EVA_NodeExecuteResult::Failed)
	{
		bNodeRunning = false;
		StopGraph();
		return false;
	}

	bRunExecutedNode = true;

	// Sent before an immediately completed node proceeds, so steps reach the server in order
	if (GetOwnerRole() == ROLE_Authority)
	{
		// Authority-driven steps are never validated, so they leave the timing credit alone
		RecordServerStep(Step, EntryNodeIndex, EntryRuleIndex);
	}
	else if (!Executor->HandlesStepTransport())
	{
		Server_ExecuteStep(Step);
	}

	BroadcastDebugNodeChanged(Asset, GraphState.CurrentNodeIndex);

	// Before an immediately completed node proceeds, so listeners see the steps in order
	OnStepStarted.Broadcast(*this, Step);
	OnAnyStepStarted.Broadcast(*this, Step);
	UE_VLOG(GetOwner(), LogVA_ComboSequencer, Log, TEXT("Started %s"), *VA_ComboComponentPrivate::DescribeStep(Step));

	// After the step went to the server and listeners heard of it, so an RPC a payload sends arrives after the step
	if (!Executor->HandlesNodePayloads())
	{
		RunNodePayloads(Step, GetOwnerRole() == ROLE_Authority ? EVA_ComboPayloadRole::Authority : EVA_ComboPayloadRole::OwningClient);
	}

	if (Result == EVA_NodeExecuteResult::CompletedImmediately)
	{
		bNodeRunning = false;
		ProceedAfterNode(false);
	}
	else
	{
		// After the step, so the server knows the node the press counts for. The press that started the node counts within ChargePressLead.
		TryStartDriverCharge();
	}

	return true;
}

void UVA_ComboComponent::ProceedAfterNode(bool bAfterComboInterrupt)
{
	VA_COMBO_SCOPE(ProceedAfterNode);

	const UVA_GraphNodeInfo* NodeInfo = GetCurrentNodeInfo();
	if (!NodeInfo)
	{
		StopGraph();
		return;
	}

	// The press behind a combo interrupt was fresh when it requested the interrupt
	if (!bAfterComboInterrupt)
	{
		DropStalePress(*NodeInfo);
	}

	// Rules without a trigger belong to the node end, so they do not compete with the trigger that caused the interrupt
	int32 ChosenIndex = bAfterComboInterrupt ? FindPendingRule() : INDEX_NONE;

	// A charged press takes the level it resolves to, at that rule's place in the node-end order
	const int32 ChargedIndex = ChosenIndex == INDEX_NONE && PendingTrigger.IsCharged() ? FindPendingRule() : INDEX_NONE;
	for (int32 TransitionIndex = 0; ChosenIndex == INDEX_NONE && TransitionIndex < NodeInfo->Transitions.Num(); ++TransitionIndex)
	{
		// AI with a charge hold for the rule's input takes the level a release after that hold takes, at that rule's place
		const FVA_NodeTransitionRule& Rule = NodeInfo->Transitions[TransitionIndex];
		const float AIHold = GetAIChargeHold(*NodeInfo, Rule.InputAction);
		const bool bTaken = AIHold >= 0.f ? TransitionIndex == ResolveChargeRule(*NodeInfo, Rule.InputAction, AIHold)
										  : TransitionIndex == ChargedIndex || ValidateTransition(Rule, false);
		if (bTaken)
		{
			ChosenIndex = TransitionIndex;
		}
	}

	const int32 TargetNodeIndex = GraphState.GraphAsset->GetOutputTarget(GraphState.CurrentNodeIndex, ChosenIndex);
	if (TargetNodeIndex == INDEX_NONE)
	{
		StopGraph();
		return;
	}

	SetCurrentNode(TargetNodeIndex, ChosenIndex);
	ExecuteCurrentNode();
}

bool UVA_ComboComponent::ValidateTransition(const FVA_NodeTransitionRule& Rule, bool bServerVerification) const
{
	if (!PassesConditions(Rule))
	{
		return false;
	}

	// A rule without input or event conditions always passes them
	const bool bNoEventConditions = !Rule.InputAction && !Rule.GameplayEvent.IsValid();

	// AI has no input to give, so it is excused from input conditions. It waits for gameplay events like a player.
	const bool bAIExcusedFromInput = Rule.InputAction && !Rule.GameplayEvent.IsValid() && !IsPlayerControlled();
	return bServerVerification || bNoEventConditions || MatchesPendingTrigger(Rule) || bAIExcusedFromInput;
}

bool UVA_ComboComponent::PassesConditions(const FVA_NodeTransitionRule& Rule) const
{
	if (VA_ComboInputConditions::HasInputConditions(Rule)
		&& !VA_ComboInputConditions::Passes(Rule, GraphState.GraphAsset, GetDecisionInput(GraphState.GraphAsset)))
	{
		return false;
	}

	if (!Rule.OwnerMustHaveTags.IsEmpty() || !Rule.OwnerMustNotHaveTags.IsEmpty())
	{
		GetOwnerTags(OwnerTagsScratch);
		if (!OwnerTagsScratch.HasAll(Rule.OwnerMustHaveTags) || OwnerTagsScratch.HasAny(Rule.OwnerMustNotHaveTags))
		{
			return false;
		}
	}

	for (const UVA_TransitionValidator* Validator : Rule.TransitionValidators)
	{
		if (Validator && !Validator->ValidateTransition(this))
		{
			return false;
		}
	}

	return true;
}

FVA_ComboInputState UVA_ComboComponent::GetDecisionInput(const UVA_GraphAsset* Asset) const
{
	return PendingTrigger.HasTrigger() ? PendingTrigger.Input : SampleInputState(Asset);
}

FVA_ComboInputState UVA_ComboComponent::SampleInputState() const
{
	return SampleInputState(GraphState.GraphAsset);
}

FVA_ComboInputState UVA_ComboComponent::SampleInputState(const UVA_GraphAsset* Asset) const
{
	FVA_ComboInputState State;
	if (!OwnerCharacter || !Asset || !Asset->HasInputConditions())
	{
		return State;
	}

	// This frame's movement input, or the last frame's when the game adds this frame's after the trigger
	FVector MoveInput = OwnerCharacter->GetPendingMovementInputVector();
	if (MoveInput.IsNearlyZero())
	{
		MoveInput = OwnerCharacter->GetLastMovementInputVector();
	}
	const double CameraYaw = OwnerCharacter->GetControlRotation().Yaw;
	const AActor* Target = CurrentTarget;
	const double TargetYaw = IsValid(Target) ? (Target->GetActorLocation() - OwnerCharacter->GetActorLocation()).Rotation().Yaw : CameraYaw;
	State.SetDirections(VA_ComboInputConditions::Classify(MoveInput, CameraYaw), VA_ComboInputConditions::Classify(MoveInput, TargetYaw));

	const APlayerController* PlayerController = Cast<APlayerController>(OwnerCharacter->GetController());
	if (const UEnhancedPlayerInput* PlayerInput = PlayerController ? Cast<UEnhancedPlayerInput>(PlayerController->PlayerInput) : nullptr)
	{
		const TConstArrayView<const UInputAction*> Modifiers = Asset->GetModifierActions();
		for (int32 Index = 0; Index < Modifiers.Num(); ++Index)
		{
			if (PlayerInput->GetActionValue(Modifiers[Index]).IsNonZero())
			{
				State.HeldModifiers |= static_cast<uint8>(1 << Index);
			}
		}
	}
	return State;
}

bool UVA_ComboComponent::MatchesPendingTrigger(const FVA_NodeTransitionRule& Rule) const
{
	// A charged press matches only the level FindPendingRule resolves
	const bool bInputMatches = PendingTrigger.Action && !PendingTrigger.IsCharged() && Rule.InputAction == PendingTrigger.Action
							&& static_cast<uint8>(Rule.TriggerEvent) == PendingTrigger.TriggerEvent;
	const bool bEventMatches = PendingTrigger.EventTag.IsValid() && Rule.GameplayEvent.IsValid() && PendingTrigger.EventTag.MatchesTag(Rule.GameplayEvent);
	return bInputMatches || bEventMatches;
}

int32 UVA_ComboComponent::FindPendingRule() const
{
	const UVA_GraphNodeInfo* NodeInfo = GetCurrentNodeInfo();
	if (!NodeInfo)
	{
		return INDEX_NONE;
	}

	if (PendingTrigger.IsCharged())
	{
		return ResolveChargeRule(*NodeInfo, PendingTrigger.Action, PendingTrigger.ChargeHold);
	}

	return NodeInfo->Transitions.IndexOfByPredicate(
		[this](const FVA_NodeTransitionRule& Rule) { return MatchesPendingTrigger(Rule) && PassesConditions(Rule); });
}

void UVA_ComboComponent::DropStalePress(const UVA_GraphNodeInfo& NodeInfo)
{
	if (NodeInfo.InputBufferTime >= 0.f && PendingTrigger.Action && !PendingTrigger.IsCharged()
		&& GetChargeClock() - PendingTrigger.Time > NodeInfo.InputBufferTime)
	{
		PendingTrigger = FPendingTrigger();
	}
}

void UVA_ComboComponent::SetAIChargeHold(const UInputAction* Action, float Seconds)
{
	if (!Action)
	{
		return;
	}

	FAIChargeHold* Hold = AIChargeHolds.FindByPredicate([Action](const FAIChargeHold& Entry) { return Entry.Action == Action; });
	if (!Hold)
	{
		Hold = &AIChargeHolds.AddDefaulted_GetRef();
		Hold->Action = Action;
	}
	Hold->Seconds = FMath::Max(0.f, Seconds);
}

void UVA_ComboComponent::ClearAIChargeHold(const UInputAction* Action)
{
	AIChargeHolds.RemoveAllSwap([Action](const FAIChargeHold& Entry) { return Entry.Action == Action; });
}

float UVA_ComboComponent::GetAIChargeHold(const UVA_GraphNodeInfo& NodeInfo, const UInputAction* Action) const
{
	if (!Action || AIChargeHolds.IsEmpty() || IsPlayerControlled())
	{
		return -1.f;
	}

	const FAIChargeHold* Hold = AIChargeHolds.FindByPredicate([Action](const FAIChargeHold& Entry) { return Entry.Action == Action; });
	return Hold && VA_ComboComponentPrivate::IsChargedAction(NodeInfo, Action) ? Hold->Seconds : -1.f;
}

int32 UVA_ComboComponent::ResolveChargeRule(const UVA_GraphNodeInfo& NodeInfo, const UInputAction* Action, double Hold) const
{
	// A strictly higher hold time replaces the choice, so within a level the first passing rule stays
	int32 Chosen = INDEX_NONE;
	float ChosenHoldTime = -1.f;
	for (int32 Index = 0; Index < NodeInfo.Transitions.Num(); ++Index)
	{
		const FVA_NodeTransitionRule& Rule = NodeInfo.Transitions[Index];
		if (Rule.InputAction == Action && Rule.HoldTime <= Hold && Rule.HoldTime > ChosenHoldTime && PassesConditions(Rule))
		{
			Chosen = Index;
			ChosenHoldTime = Rule.HoldTime;
		}
	}
	return Chosen;
}

bool UVA_ComboComponent::PassesMovementModeFilter(const UVA_GraphNodeInfo& NodeInfo) const
{
	if (NodeInfo.MovementModeFilter.IsEmpty())
	{
		return true;
	}

	const UCharacterMovementComponent* CharacterMovement = OwnerCharacter ? OwnerCharacter->GetCharacterMovement() : nullptr;
	return !CharacterMovement || NodeInfo.MovementModeFilter.Contains(CharacterMovement->MovementMode);
}

bool UVA_ComboComponent::IsInTransitionWindow() const
{
	return HasOwnerTag(VA_ComboSequencerTags::State_TransitionWindow);
}

void UVA_ComboComponent::RequestInterrupt(const FVA_NodeTransitionRule* Rule)
{
	if (!bNodeRunning || bInterruptRequested || !Executor)
	{
		return;
	}

	bInterruptRequested = true;
	Executor->InterruptNode(Rule ? Rule->GetEntryBlendInTime() : -1.f);
}

void UVA_ComboComponent::ApplyPendingTransition()
{
#if !UE_BUILD_SHIPPING
	if (VA_ComboComponentPrivate::CVarSendStepsEarly.GetValueOnGameThread())
	{
		RequestInterrupt();
		return;
	}
#endif

	const UVA_GraphNodeInfo* NodeInfo = GetCurrentNodeInfo();
	const int32 RuleIndex = FindPendingRule();
	if (!NodeInfo || RuleIndex == INDEX_NONE)
	{
		return;
	}

	const FVA_NodeTransitionRule& Rule = NodeInfo->Transitions[RuleIndex];
	if (!Rule.bTransitionInterrupts)
	{
		return;
	}

	if (Rule.bInterruptRequiresTransitionWindow && !IsInTransitionWindow())
	{
		return;
	}

	RequestInterrupt(&Rule);
}

void UVA_ComboComponent::HandleNodeFinished(uint8 StepId, bool bInterrupted)
{
	VA_COMBO_SCOPE(NodeFinished);

	if (GetOwnerRole() == ROLE_Authority && bServerNodeActive && StepId == ServerStepId)
	{
		bServerNodeActive = false;

		// The remote driver sends no stop message, so the server copy clears its editor highlight when the node ends. The node its charge counted
		// for has ended too.
		if (!IsDriver())
		{
			BroadcastDebugNodeChanged(nullptr, INDEX_NONE);
			StopServerCharge();
		}
	}

	if (!IsDriver() || !bNodeRunning || StepId != ActiveStepId)
	{
		return;
	}

	bNodeRunning = false;

	const bool bComboRequestedInterrupt = bInterruptRequested;
	bInterruptRequested = false;

	// Interrupted by something outside the combo, for example a hit reaction
	if (bInterrupted && !bComboRequestedInterrupt)
	{
		StopGraph();
		return;
	}

	// A charge still held at the node end resolves now. An interrupt the combo requested for another trigger cancels it.
	if (ChargeState.IsCharging())
	{
		if (bComboRequestedInterrupt)
		{
			StopCharge();
		}
		else
		{
			ResolveDriverCharge(true);
		}
	}

	// Keyed on the combo's own request, not on bInterrupted: the GAS executor reports the end of an interrupted node a tick late
	ProceedAfterNode(bComboRequestedInterrupt);
}

const UVA_GraphNodeInfo* UVA_ComboComponent::GetCurrentNodeInfo() const
{
	return GraphState.GraphAsset ? Cast<UVA_GraphNodeInfo>(GraphState.GraphAsset->GetNodeInfo(GraphState.CurrentNodeIndex)) : nullptr;
}

void UVA_ComboComponent::BroadcastDebugNodeChanged(const UVA_GraphAsset* Asset, int32 NodeIndex) const
{
#if WITH_EDITOR
	OnDebugNodeChanged.Broadcast(this, Asset, Asset ? Asset->GetNodeGuid(NodeIndex) : FGuid());
#endif
}

// Events and tags

void UVA_ComboComponent::SendComboEvent(FGameplayTag EventTag)
{
	if (!EventTag.IsValid())
	{
		return;
	}

	NoteServerEvent(EventTag);

	{
		TGuardValue<bool> BroadcastGuard(bBroadcastingComboEvent, true);
		if (Executor)
		{
			Executor->OnComboEvent(EventTag);
		}
		OnComboEventSent.Broadcast(EventTag);
	}

	HandleComboEvent(EventTag);
}

void UVA_ComboComponent::HandleExternalComboEvent(FGameplayTag EventTag)
{
	// Echo of an event this component is broadcasting
	if (bBroadcastingComboEvent)
	{
		return;
	}

	NoteServerEvent(EventTag);
	HandleComboEvent(EventTag);
}

void UVA_ComboComponent::HandleComboEvent(FGameplayTag EventTag)
{
	VA_COMBO_SCOPE(ComboEvent);

	const UVA_GraphNodeInfo* NodeInfo = GetCurrentNodeInfo();
	if (!NodeInfo || !EventTag.IsValid())
	{
		return;
	}

	if (NodeInfo->Transitions.ContainsByPredicate(
			[&EventTag](const FVA_NodeTransitionRule& Rule) { return Rule.GameplayEvent.IsValid() && EventTag.MatchesTag(Rule.GameplayEvent); }))
	{
		PendingTrigger = FPendingTrigger();
		PendingTrigger.EventTag = EventTag;
		PendingTrigger.Input = SampleInputState();
		ApplyPendingTransition();
	}
}

void UVA_ComboComponent::AddLooseTag(FGameplayTag Tag)
{
	if (!Tag.IsValid())
	{
		return;
	}

	int32 TagIndex = LooseTagKeys.IndexOfByKey(Tag);
	if (TagIndex == INDEX_NONE)
	{
		TagIndex = LooseTagKeys.Add(Tag);
		LooseTagCounts.Add(0);
		LooseTags.AddTag(Tag);
	}

	const int32 NewCount = ++LooseTagCounts[TagIndex];
	if (NewCount == 1)
	{
		NoteConditionTagChanged(Tag);
	}
	NotifyLooseTagChanged(Tag, NewCount);
}

void UVA_ComboComponent::RemoveLooseTag(FGameplayTag Tag)
{
	const int32 TagIndex = LooseTagKeys.IndexOfByKey(Tag);
	if (TagIndex == INDEX_NONE)
	{
		return;
	}

	const int32 NewCount = --LooseTagCounts[TagIndex];
	if (NewCount <= 0)
	{
		LooseTagKeys.RemoveAtSwap(TagIndex);
		LooseTagCounts.RemoveAtSwap(TagIndex);
		LooseTags.RemoveTag(Tag);
		NoteConditionTagChanged(Tag);
	}

	NotifyLooseTagChanged(Tag, FMath::Max(NewCount, 0));
}

void UVA_ComboComponent::AddLooseTagFor(FGameplayTag Tag, float Seconds)
{
	UWorld* World = GetWorld();
	if (!Tag.IsValid() || !World || Seconds <= 0.f)
	{
		return;
	}

	AddLooseTag(Tag);
	FTimerHandle Handle;
	World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, Tag]() { RemoveLooseTag(Tag); }), Seconds, false);
}

void UVA_ComboComponent::NotifyLooseTagChanged(FGameplayTag Tag, int32 NewCount)
{
	{
		TGuardValue<bool> BroadcastGuard(bBroadcastingLooseTag, true);
		if (Executor)
		{
			Executor->OnLooseTagChanged(Tag, NewCount);
		}
		OnLooseTagChanged.Broadcast(Tag, NewCount);
	}

	HandleOwnerTagChanged(Tag, NewCount);
}

void UVA_ComboComponent::NotifyOwnerTagChanged(FGameplayTag Tag, int32 NewCount)
{
	// Echo of a loose tag change this component is broadcasting
	if (bBroadcastingLooseTag)
	{
		return;
	}

	HandleOwnerTagChanged(Tag, NewCount);
}

void UVA_ComboComponent::HandleOwnerTagChanged(FGameplayTag Tag, int32 NewCount)
{
	VA_COMBO_SCOPE(OwnerTagChanged);

	// An added tag counts as an event, as below for the driver
	if (NewCount > 0)
	{
		NoteServerEvent(Tag);
	}

	const UVA_GraphNodeInfo* NodeInfo = GetCurrentNodeInfo();
	if (!NodeInfo || NewCount <= 0)
	{
		return;
	}

	// Only the window opening matters. A buffered window-gated interrupt can run now, if its rule's conditions pass now.
	if (Tag.MatchesTagExact(VA_ComboSequencerTags::State_TransitionWindow))
	{
		DropStalePress(*NodeInfo);
		const int32 RuleIndex = FindPendingRule();
		const FVA_NodeTransitionRule* PendingRule = RuleIndex != INDEX_NONE ? &NodeInfo->Transitions[RuleIndex] : nullptr;
		if (PendingRule && PendingRule->bTransitionInterrupts && PendingRule->bInterruptRequiresTransitionWindow)
		{
			RequestInterrupt(PendingRule);
		}
	}

	if (NodeInfo->Transitions.ContainsByPredicate(
			[&Tag](const FVA_NodeTransitionRule& Rule) { return Rule.GameplayEvent.IsValid() && Tag.MatchesTag(Rule.GameplayEvent); }))
	{
		PendingTrigger = FPendingTrigger();
		PendingTrigger.EventTag = Tag;
		PendingTrigger.Input = SampleInputState();
	}
}

bool UVA_ComboComponent::HasOwnerTag(FGameplayTag Tag) const
{
	GetOwnerTags(OwnerTagsScratch);
	return OwnerTagsScratch.HasTag(Tag);
}

void UVA_ComboComponent::GetOwnerTags(FGameplayTagContainer& OutTags) const
{
	OutTags.Reset();
	OutTags.AppendTags(LooseTags);

	if (bGatheringOwnerTags)
	{
		return;
	}

	TGuardValue<bool> GatherGuard(bGatheringOwnerTags, true);

	if (const IGameplayTagAssetInterface* OwnerSource = Cast<const IGameplayTagAssetInterface>(GetOwner()))
	{
		OwnerSource->GetOwnedGameplayTags(SourceTagsScratch);
		OutTags.AppendTags(SourceTagsScratch);
	}

	for (const TWeakInterfacePtr<IGameplayTagAssetInterface>& TagSource : TagSources)
	{
		if (const IGameplayTagAssetInterface* Source = TagSource.Get())
		{
			Source->GetOwnedGameplayTags(SourceTagsScratch);
			OutTags.AppendTags(SourceTagsScratch);
		}
	}
}

void UVA_ComboComponent::RegisterTagSource(TScriptInterface<IGameplayTagAssetInterface> Source)
{
	if (!Source.GetInterface())
	{
		return;
	}

	TagSources.RemoveAll([](const TWeakInterfacePtr<IGameplayTagAssetInterface>& Entry) { return !Entry.IsValid(); });
	TagSources.AddUnique(TWeakInterfacePtr<IGameplayTagAssetInterface>(Source));
}

void UVA_ComboComponent::UnregisterTagSource(TScriptInterface<IGameplayTagAssetInterface> Source)
{
	TagSources.Remove(TWeakInterfacePtr<IGameplayTagAssetInterface>(Source));
}

// Targeting

AActor* UVA_ComboComponent::GetCurrentTarget() const
{
	return bValidatingStep ? ValidationTarget : CurrentTarget.Get();
}

void UVA_ComboComponent::SetCurrentTarget(AActor* NewTarget)
{
	if (CurrentTarget == NewTarget)
	{
		return;
	}

	CurrentTarget = NewTarget;
	OnTargetChanged.Broadcast(NewTarget);
}

bool UVA_ComboComponent::IsValidTarget(const AActor* Target) const
{
	if (!IsValid(Target) || Target == GetOwner())
	{
		return false;
	}

	// Team 0 is no team, so only components on the same non-zero team filter each other out
	if (TeamID != 0)
	{
		const UVA_ComboComponent* TargetComponent = Target->FindComponentByClass<UVA_ComboComponent>();
		if (TargetComponent && TargetComponent->TeamID == TeamID)
		{
			return false;
		}
	}

	if (TargetMustHaveTags.IsEmpty() && TargetMustNotHaveTags.IsEmpty())
	{
		return true;
	}

	UVA_ComboBlueprintLibrary::GetActorOwnedGameplayTags(Target, TargetTagsScratch);
	return TargetTagsScratch.HasAll(TargetMustHaveTags) && !TargetTagsScratch.HasAny(TargetMustNotHaveTags);
}

void UVA_ComboComponent::SetTeamID(int32 NewTeamID)
{
	if (GetOwnerRole() != ROLE_Authority || TeamID == NewTeamID)
	{
		return;
	}

	TeamID = NewTeamID;
	MARK_PROPERTY_DIRTY_FROM_NAME(UVA_ComboComponent, TeamID, this);
}

void UVA_ComboComponent::AddAttacker(AActor* Attacker)
{
	if (!Attacker || GetOwnerRole() != ROLE_Authority || Attackers.Contains(Attacker))
	{
		return;
	}

	Attackers.Add(Attacker);
	MARK_PROPERTY_DIRTY_FROM_NAME(UVA_ComboComponent, Attackers, this);
}

void UVA_ComboComponent::RemoveAttacker(AActor* Attacker)
{
	if (GetOwnerRole() != ROLE_Authority)
	{
		return;
	}

	const int32 NumRemoved = Attackers.RemoveAll([Attacker](const TObjectPtr<AActor>& Entry) { return Entry == Attacker || !IsValid(Entry); });
	if (NumRemoved > 0)
	{
		MARK_PROPERTY_DIRTY_FROM_NAME(UVA_ComboComponent, Attackers, this);
	}
}

AActor* UVA_ComboComponent::PickBestTarget(const UVA_GraphNodeInfo& NodeInfo, FVA_ComboStepData& InOutData)
{
	VA_COMBO_SCOPE(PickBestTarget);

	const FVA_TargetingWeights& Weights = NodeInfo.TargetSelectionWeights;

	if (Weights.Strategy == EVA_TargetSelectionStrategy::Ground)
	{
		InOutData.Flags |= FVA_ComboStepData::Flag_HasWarp;
		InOutData.WarpLocation = GetGroundLocationBelowOwner(Weights.WarpMaxDistance);
		InOutData.WarpYaw = FRotator::CompressAxisToShort(OwnerCharacter->GetActorRotation().Yaw);
		SetCurrentTarget(nullptr);
		return nullptr;
	}

	// AI keeps the target its own systems picked
	if (!IsPlayerControlled() && IsValid(CurrentTarget))
	{
		WriteWarpTowards(*CurrentTarget, NodeInfo, InOutData);
		return CurrentTarget;
	}

	AActor* BestTarget = nullptr;
	if (Weights.Strategy == EVA_TargetSelectionStrategy::Attacker)
	{
		for (AActor* Attacker : Attackers)
		{
			if (IsValidTarget(Attacker))
			{
				BestTarget = Attacker;
				break;
			}
		}
	}
	else
	{
		BestTarget = FindBestScoredTarget(NodeInfo);
	}

	if (BestTarget)
	{
		WriteWarpTowards(*BestTarget, NodeInfo, InOutData);
	}

	SetCurrentTarget(BestTarget);
	return BestTarget;
}

AActor* UVA_ComboComponent::FindBestScoredTarget(const UVA_GraphNodeInfo& NodeInfo)
{
	UWorld* World = GetWorld();
	if (!World || !OwnerCharacter)
	{
		return nullptr;
	}
	FVA_ComboProfiling::CountTargetQuery();

	const FVA_TargetingWeights& Weights = NodeInfo.TargetSelectionWeights;
	const FVector OwnerLocation = OwnerCharacter->GetActorLocation();

	// The query appends to the array and merges with the entries it holds, so results of an earlier query would stay candidates
	TargetOverlaps.Reset();
	const FCollisionQueryParams OverlapParams(SCENE_QUERY_STAT(VA_ComboTargetOverlap), false, OwnerCharacter.Get());
	World->OverlapMultiByObjectType(TargetOverlaps, OwnerLocation, FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn),
		FCollisionShape::MakeSphere(Weights.MaxTargetDistance), OverlapParams);

	const FVector ViewForward = OwnerCharacter->GetViewRotation().Vector();
	const FVector FacingForward = OwnerCharacter->GetActorForwardVector();
	const UCharacterMovementComponent* CharacterMovement = OwnerCharacter->GetCharacterMovement();
	const FVector Acceleration = CharacterMovement ? CharacterMovement->GetCurrentAcceleration() : FVector::ZeroVector;
	const bool bHasMovementIntention = !Acceleration.IsNearlyZero();
	const FVector AccelerationDirection = Acceleration.GetSafeNormal();

	// Score every candidate first, then trace line of sight in score order and stop at the first visible one
	TargetCandidates.Reset();
	for (const FOverlapResult& Overlap : TargetOverlaps)
	{
		AActor* Candidate = Overlap.GetActor();
		if (!Cast<ACharacter>(Candidate) || !IsValidTarget(Candidate)
			|| TargetCandidates.ContainsByPredicate([Candidate](const FTargetCandidate& Entry) { return Entry.Actor == Candidate; }))
		{
			continue;
		}

		const FVector CandidateLocation = Candidate->GetActorLocation();
		const FVector DirectionToTarget = (CandidateLocation - OwnerLocation).GetSafeNormal();

		const float AimDot = FVector::DotProduct(ViewForward, DirectionToTarget);
		if (AimDot < Weights.MinAimDot)
		{
			continue;
		}

		const float Distance = FVector::Dist(OwnerLocation, CandidateLocation);
		float Score = (1.0f / FMath::Max(Distance, 1.0f)) * Weights.DistanceWeight;
		Score += AimDot * Weights.ScreenCenterWeight;
		Score += FVector::DotProduct(FacingForward, DirectionToTarget) * Weights.FacingWeight;
		if (bHasMovementIntention)
		{
			Score += FVector::DotProduct(AccelerationDirection, DirectionToTarget) * Weights.MovementIntentionWeight;
		}
		if (Candidate == CurrentTarget)
		{
			Score += Weights.LastTargetBonus;
		}

		TargetCandidates.Add({Candidate, CandidateLocation, Score});
	}

	TargetCandidates.Sort([](const FTargetCandidate& A, const FTargetCandidate& B) { return A.Score > B.Score; });

	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(VA_ComboTargetLOS), true);
	for (const FTargetCandidate& Candidate : TargetCandidates)
	{
		FVector TargetPoint = Candidate.Location;
		if (const UCapsuleComponent* Capsule = CastChecked<ACharacter>(Candidate.Actor)->GetCapsuleComponent())
		{
			TargetPoint.Z += Capsule->GetScaledCapsuleHalfHeight();
		}

		TraceParams.ClearIgnoredSourceObjects();
		TraceParams.AddIgnoredActor(OwnerCharacter.Get());
		TraceParams.AddIgnoredActor(Candidate.Actor);

		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, OwnerLocation, TargetPoint, ECC_Visibility, TraceParams))
		{
			return Candidate.Actor;
		}
	}

	return nullptr;
}

FVector UVA_ComboComponent::ComputeWarpLocation(const AActor& Target, const UVA_GraphNodeInfo& NodeInfo) const
{
	const FVA_WarpTargetComputationStrategy& WarpStrategy = NodeInfo.WarpTargetComputation;
	const float MaxWarpDistance = NodeInfo.TargetSelectionWeights.WarpMaxDistance;
	const FVector OwnerLocation = OwnerCharacter->GetActorLocation();
	const FVector TargetLocation = Target.GetActorLocation();

	switch (WarpStrategy.Strategy)
	{
		case EVA_WarpTargetComputationMode::TargetRelativeOffsetAtAngle:
		{
			const FVector RotatedDirection = Target.GetActorForwardVector().RotateAngleAxis(WarpStrategy.TargetRelativeYawAngle, FVector::UpVector);
			const FVector DesiredLocation = RotatedDirection * WarpStrategy.OffsetFromTarget + TargetLocation;
			return OwnerLocation + (DesiredLocation - OwnerLocation).GetClampedToMaxSize(MaxWarpDistance);
		}

		case EVA_WarpTargetComputationMode::TowardsTarget:
		default:
		{
			const FVector ToTarget = (TargetLocation - OwnerLocation).GetSafeNormal();
			const FVector WarpLocation = TargetLocation - ToTarget * WarpStrategy.OffsetFromTarget;
			return OwnerLocation + (WarpLocation - OwnerLocation).GetClampedToMaxSize(MaxWarpDistance);
		}
	}
}

void UVA_ComboComponent::WriteWarpTowards(const AActor& Target, const UVA_GraphNodeInfo& NodeInfo, FVA_ComboStepData& InOutData) const
{
	const FVector WarpLocation = ComputeWarpLocation(Target, NodeInfo);

	InOutData.Flags |= FVA_ComboStepData::Flag_HasWarp;
	InOutData.WarpLocation = WarpLocation;
	InOutData.WarpYaw = FRotator::CompressAxisToShort((Target.GetActorLocation() - WarpLocation).GetSafeNormal().Rotation().Yaw);
}

FVector UVA_ComboComponent::GetGroundLocationBelowOwner(float MaxDistance) const
{
	const FVector Start = OwnerCharacter->GetActorLocation();
	const FVector End = Start - FVector(0.f, 0.f, MaxDistance);

	FHitResult Hit;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(VA_ComboGround), false, OwnerCharacter.Get());
	if (const UWorld* World = GetWorld(); World && World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params))
	{
		return Hit.Location;
	}

	return Start;
}

// Executor

UVA_ComboExecutor* UVA_ComboComponent::CreateDefaultExecutor()
{
	TArray<UClass*> ExecutorClasses;
	GetDerivedClasses(UVA_ComboExecutor::StaticClass(), ExecutorClasses, true);

	UClass* BestClass = nullptr;
	int32 BestPriority = 0;
	for (UClass* ExecutorClass : ExecutorClasses)
	{
		if (ExecutorClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
		{
			continue;
		}

#if WITH_EDITOR
		const FString ClassName = ExecutorClass->GetName();
		if (ClassName.StartsWith(TEXT("SKEL_")) || ClassName.StartsWith(TEXT("REINST_")))
		{
			continue;
		}
#endif

		const UVA_ComboExecutor* DefaultExecutor = ExecutorClass->GetDefaultObject<UVA_ComboExecutor>();
		if (!DefaultExecutor || !DefaultExecutor->CanExecuteFor(*this))
		{
			continue;
		}

		const int32 Priority = DefaultExecutor->GetPriority();
		if (!BestClass || Priority > BestPriority)
		{
			BestClass = ExecutorClass;
			BestPriority = Priority;
		}
	}

	return BestClass ? NewObject<UVA_ComboExecutor>(this, BestClass) : nullptr;
}

void UVA_ComboComponent::SetExecutor(UVA_ComboExecutor* NewExecutor)
{
	if (NewExecutor == Executor)
	{
		return;
	}

	if (NewExecutor && NewExecutor->GetOuter() != this)
	{
		UE_LOG(LogVA_ComboSequencer, Error, TEXT("%s cannot use executor %s, its outer must be the component."), *GetName(), *GetNameSafe(NewExecutor));
		return;
	}

	StopGraph();

	if (UVA_ComboExecutor* OldExecutor = Executor)
	{
		for (UVA_GraphAsset* ComboAsset : ComboAssets)
		{
			OldExecutor->OnComboAssetRemoved(*ComboAsset);
		}
		OldExecutor->Deinitialize();
	}

	Executor = NewExecutor;

	if (Executor)
	{
		Executor->Initialize();
		for (UVA_GraphAsset* ComboAsset : ComboAssets)
		{
			Executor->OnComboAssetAdded(*ComboAsset);
		}
	}
}

// Step protocol

bool UVA_ComboComponent::IsDriver() const
{
	return OwnerCharacter && (OwnerCharacter->IsLocallyControlled() || (GetOwnerRole() == ROLE_Authority && !OwnerCharacter->IsPlayerControlled()));
}

bool UVA_ComboComponent::IsPlayerControlled() const
{
	return OwnerCharacter && OwnerCharacter->IsPlayerControlled();
}

double UVA_ComboComponent::GetServerWorldTime() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0;
	}

	if (const AGameStateBase* GameState = World->GetGameState())
	{
		return GameState->GetServerWorldTimeSeconds();
	}

	return World->GetTimeSeconds();
}

bool UVA_ComboComponent::ValidateStep(const FVA_ComboStep& Step, const TCHAR** OutRejectReason) const
{
	VA_COMBO_SCOPE(ValidateStep);

	if (OutRejectReason)
	{
		*OutRejectReason = nullptr;
	}

	const auto Reject = [this, OutRejectReason](const TCHAR* Reason)
	{
		UE_LOG(LogVA_ComboSequencer, Verbose, TEXT("%s rejected a combo step: %s."), *GetNameSafe(GetOwner()), Reason);
		if (OutRejectReason)
		{
			*OutRejectReason = Reason;
		}
		return false;
	};

	// A step through a link to another graph names its previous node and rule in the asset it left
	const UVA_GraphAsset* Asset = Step.GraphAsset;
	const UVA_GraphAsset* OriginAsset = Step.GetOriginAsset();
	if (!Asset || !ComboAssets.Contains(Step.GraphAsset) || !ComboAssets.Contains(Step.GetOriginAsset()))
	{
		return Reject(TEXT("asset not registered on this component"));
	}

	const FVA_ComboStepData& Data = Step.Data;
	if (!Data.IsValidData() || !OwnerCharacter)
	{
		return Reject(TEXT("malformed step data"));
	}

	const int32 PreviousIndex = Data.PreviousNodeIndex;
	const int32 CurrentIndex = Data.CurrentNodeIndex;
	const int32 TransitionIndex = Data.TransitionIndex;

	const FVA_GraphNode* PreviousNode = OriginAsset->GetNode(PreviousIndex);
	const FVA_GraphNode* CurrentNode = Asset->GetNode(CurrentIndex);
	if (!PreviousNode || !CurrentNode || TransitionIndex < 0 || TransitionIndex >= PreviousNode->NumOutputs)
	{
		return Reject(TEXT("index out of range"));
	}

	const UVA_GraphNodeInfo* CurrentInfo = Cast<UVA_GraphNodeInfo>(CurrentNode->NodeInfo);
	if (CurrentNode->NodeType != EVA_GraphNodeType::ComboNode || !CurrentInfo)
	{
		return Reject(TEXT("current node is not a combo node"));
	}

	if (Step.OriginGraphAsset)
	{
		// The rule's output reaches the step's node through transition nodes and at least one link
		const UVA_GraphAsset* ReachedAsset = nullptr;
		bool bPassedLink = false;
		const int32 Reached = OriginAsset->FollowTransitions(OriginAsset->GetOutputTarget(PreviousIndex, TransitionIndex), ReachedAsset, bPassedLink);
		if (Reached != CurrentIndex || ReachedAsset != Asset || !bPassedLink)
		{
			return Reject(TEXT("no link for the transition"));
		}
	}
	else if (Asset->GetOutputTarget(PreviousIndex, TransitionIndex) != CurrentIndex)
	{
		return Reject(TEXT("no edge for the transition"));
	}

	// Validators read the target through GetCurrentTarget
	TGuardValue<bool> ValidatingGuard(bValidatingStep, true);
	TGuardValue<AActor*> TargetGuard(ValidationTarget, Step.Target.Get());
	TGuardValue<FVA_ComboInputState> InputGuard(ValidationInput, Data.Input);

	// The client chose with owner tags up to one round trip old
	const UWorld* World = GetWorld();
	TGuardValue<double> CutoffGuard(ConditionChangeCutoff, World ? World->GetTimeSeconds() - GetConditionGraceWindow() : TNumericLimits<double>::Max());

	int32 OriginIndex = INDEX_NONE;
	int32 OriginTransition = INDEX_NONE;
	if (const TCHAR* OriginError = ResolveStepOrigin(Step, OriginIndex, OriginTransition))
	{
		return Reject(OriginError);
	}

	if (OriginIndex != INDEX_NONE && !PassesServerRule(*OriginAsset, OriginIndex, OriginTransition))
	{
		return Reject(TEXT("transition rule failed"));
	}

	if (OriginIndex != INDEX_NONE && SkipsEarlierServerRule(*OriginAsset, OriginIndex, OriginTransition))
	{
		return Reject(TEXT("an earlier rule with the same trigger passes"));
	}

	if (OriginIndex != INDEX_NONE && SkipsEarlierUntriggeredServerRule(*OriginAsset, OriginIndex, OriginTransition))
	{
		return Reject(TEXT("an earlier rule without trigger passes"));
	}

	// A rule with a hold time pays the shortfall of the hold the server measured from the same credit
	double Shortfall = 0.0;
	double HoldEnd = TNumericLimits<double>::Lowest();
	if (OriginIndex != INDEX_NONE)
	{
		if (const TCHAR* ChargeError = GetChargeShortfall(*OriginAsset, OriginIndex, OriginTransition, Shortfall, HoldEnd))
		{
			return Reject(ChargeError);
		}
	}

	const double Required = GetRequiredStepTime(*OriginAsset, OriginIndex, OriginTransition);
	double Elapsed = 0.0;
	const bool bTooEarly = bValidateStepTiming && ComputeTimingCredit(Required, HoldEnd, Shortfall, Elapsed) < -StepTimingTolerance;
	LastRequiredTime = Required;
	LastElapsedTime = Elapsed;
	if (bTooEarly)
	{
		// The speed check alone passes when the hold made the step fail
		const bool bSpeedPasses = ComputeTimingCredit(Required, TNumericLimits<double>::Lowest(), 0.0, Elapsed) >= -StepTimingTolerance;
		const TCHAR* Reason = bSpeedPasses ? TEXT("held shorter than the timing budget allows") : TEXT("earlier than the timing budget allows");
		UE_LOG(LogVA_ComboSequencer, Verbose,
			TEXT("%s rejected a combo step: %s (required %.3f s, elapsed %.3f s, hold shortfall %.3f s, credit before the step %.3f s)."),
			*GetNameSafe(GetOwner()), Reason, Required, Elapsed, Shortfall, TimingCredit);
		if (OutRejectReason)
		{
			*OutRejectReason = Reason;
		}
		return false;
	}

	// No MovementModeFilter check: the reliable step can arrive before the unreliable ServerMove that changed the movement mode

	if (const AActor* Target = Step.Target)
	{
		if (!IsValidTarget(Target))
		{
			return Reject(TEXT("invalid target"));
		}

		const float MaxDistance = CurrentInfo->TargetSelectionWeights.MaxTargetDistance + VA_ComboComponentPrivate::TargetDistanceTolerance;
		if (FVector::DistSquared(OwnerCharacter->GetActorLocation(), Target->GetActorLocation()) > FMath::Square(MaxDistance))
		{
			return Reject(TEXT("target too far"));
		}
	}
	else if (CurrentInfo->bRequiresTarget)
	{
		return Reject(TEXT("node requires a target"));
	}

	return true;
}

bool UVA_ComboComponent::IsHopReachable(const UVA_GraphAsset& Asset, int32 FromNodeIndex, int32 OutputIndex, int32 HopNodeIndex) const
{
	int32 NodeIndex = Asset.GetOutputTarget(FromNodeIndex, OutputIndex);
	for (int32 Depth = 0; NodeIndex != INDEX_NONE && Depth < VA_ComboComponentPrivate::MaxHopDepth; ++Depth)
	{
		if (NodeIndex == HopNodeIndex)
		{
			return true;
		}

		const FVA_GraphNode* Node = Asset.GetNode(NodeIndex);
		if (!Node || Node->NodeType != EVA_GraphNodeType::TransitionNode)
		{
			return false;
		}

		NodeIndex = Asset.GetOutputTarget(NodeIndex, 0);
	}

	return false;
}

bool UVA_ComboComponent::PassesServerRule(const UVA_GraphAsset& Asset, int32 NodeIndex, int32 RuleIndex) const
{
	const UVA_GraphNodeInfo* NodeInfo = Cast<UVA_GraphNodeInfo>(Asset.GetNodeInfo(NodeIndex));
	return NodeInfo && NodeInfo->Transitions.IsValidIndex(RuleIndex)
		&& EvaluateServerConditions(Asset, NodeInfo->Transitions[RuleIndex]) != EServerConditions::Fail;
}

UVA_ComboComponent::EServerConditions UVA_ComboComponent::EvaluateServerConditions(const UVA_GraphAsset& Asset, const FVA_NodeTransitionRule& Rule) const
{
	// The step carries the input the client's decision saw, so these match its choice exactly
	if (VA_ComboInputConditions::HasInputConditions(Rule) && !VA_ComboInputConditions::Passes(Rule, &Asset, ValidationInput))
	{
		return EServerConditions::Fail;
	}

	bool bUnsure = false;
	if (!Rule.OwnerMustHaveTags.IsEmpty() || !Rule.OwnerMustNotHaveTags.IsEmpty())
	{
		GetOwnerTags(OwnerTagsScratch);
		for (const FGameplayTag& Tag : Rule.OwnerMustHaveTags)
		{
			if (ChangedWithinGraceWindow(Tag))
			{
				bUnsure = true;
			}
			else if (!OwnerTagsScratch.HasTag(Tag))
			{
				return EServerConditions::Fail;
			}
		}
		for (const FGameplayTag& Tag : Rule.OwnerMustNotHaveTags)
		{
			if (ChangedWithinGraceWindow(Tag))
			{
				bUnsure = true;
			}
			else if (OwnerTagsScratch.HasTag(Tag))
			{
				return EServerConditions::Fail;
			}
		}
	}

	for (const UVA_TransitionValidator* Validator : Rule.TransitionValidators)
	{
		if (Validator && !Validator->ValidateTransition(this))
		{
			return EServerConditions::Fail;
		}
	}

	return bUnsure ? EServerConditions::Unsure : EServerConditions::Pass;
}

bool UVA_ComboComponent::ChangedWithinGraceWindow(const FGameplayTag& Tag) const
{
	const int32 Index = ConditionTags.IndexOfByKey(Tag);
	return Index != INDEX_NONE && ConditionTagChangeTimes[Index] > ConditionChangeCutoff;
}

void UVA_ComboComponent::RefreshConditionTags()
{
	ChargedActions.Reset();
	EventTags.Reset();
	TArray<FGameplayTag> Tags;
	for (const UVA_GraphAsset* Asset : ComboAssets)
	{
		for (const FVA_GraphNode& Node : Asset->Nodes)
		{
			const UVA_GraphNodeInfo* NodeInfo = Cast<UVA_GraphNodeInfo>(Node.NodeInfo);
			if (!NodeInfo)
			{
				continue;
			}

			for (const FVA_NodeTransitionRule& Rule : NodeInfo->Transitions)
			{
				for (const FGameplayTag& Tag : Rule.OwnerMustHaveTags)
				{
					Tags.AddUnique(Tag);
				}
				for (const FGameplayTag& Tag : Rule.OwnerMustNotHaveTags)
				{
					Tags.AddUnique(Tag);
				}
				if (Rule.InputAction && Rule.HoldTime > 0.f)
				{
					ChargedActions.AddUnique(Rule.InputAction);
				}
				if (Rule.GameplayEvent.IsValid())
				{
					EventTags.AddUnique(Rule.GameplayEvent);
				}
			}
		}
	}

	// Tags that stay keep their last change
	TArray<double> Times;
	Times.Reserve(Tags.Num());
	for (const FGameplayTag& Tag : Tags)
	{
		const int32 OldIndex = ConditionTags.IndexOfByKey(Tag);
		Times.Add(OldIndex != INDEX_NONE ? ConditionTagChangeTimes[OldIndex] : TNumericLimits<double>::Lowest());
	}
	ConditionTags = MoveTemp(Tags);
	ConditionTagChangeTimes = MoveTemp(Times);

	if (Executor)
	{
		Executor->OnConditionTagsChanged();
	}
}

void UVA_ComboComponent::NoteConditionTagChanged(FGameplayTag Tag)
{
	const UWorld* World = GetWorld();
	if (!World || GetOwnerRole() != ROLE_Authority)
	{
		return;
	}

	// A child tag satisfies its parent's condition, so its change counts for the parent
	const double Now = World->GetTimeSeconds();
	for (int32 Index = 0; Index < ConditionTags.Num(); ++Index)
	{
		if (Tag.MatchesTag(ConditionTags[Index]))
		{
			ConditionTagChangeTimes[Index] = Now;
		}
	}
}

double UVA_ComboComponent::GetConditionGraceWindow() const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return 0.0;
	}

	const UNetConnection* Connection = Owner->GetNetConnection();
	const double RoundTrip = Connection ? Connection->AvgLag : 0.0;
	const float UpdateFrequency = Owner->GetNetUpdateFrequency();
	const double UpdateInterval = UpdateFrequency > 0.f ? 1.0 / UpdateFrequency : 0.0;
	return FMath::Min(RoundTrip + UpdateInterval, MaxConditionGraceWindow);
}

bool UVA_ComboComponent::SkipsEarlierServerRule(const UVA_GraphAsset& Asset, int32 NodeIndex, int32 RuleIndex) const
{
	const UVA_GraphNodeInfo* NodeInfo = Cast<UVA_GraphNodeInfo>(Asset.GetNodeInfo(NodeIndex));
	const FVA_NodeTransitionRule* Rule = NodeInfo && NodeInfo->Transitions.IsValidIndex(RuleIndex) ? &NodeInfo->Transitions[RuleIndex] : nullptr;
	if (!Rule || (!Rule->InputAction && !Rule->GameplayEvent.IsValid()))
	{
		return false;
	}

	// A trigger path the rule does not have counts as taken. A charged input's path is taken only within its level, because the server's measured
	// hold is an upper bound and cannot show that a higher level was reached.
	bool bInputTaken = !Rule->InputAction;
	bool bEventTaken = !Rule->GameplayEvent.IsValid();
	const bool bChargedInput = VA_ComboComponentPrivate::IsChargedAction(*NodeInfo, Rule->InputAction);
	for (int32 EarlierIndex = 0; EarlierIndex < RuleIndex && !(bInputTaken && bEventTaken); ++EarlierIndex)
	{
		const FVA_NodeTransitionRule& Earlier = NodeInfo->Transitions[EarlierIndex];
		const bool bSameInput = Rule->InputAction && Earlier.InputAction == Rule->InputAction
							 && (bChargedInput ? Earlier.HoldTime == Rule->HoldTime : Earlier.TriggerEvent == Rule->TriggerEvent);
		const bool bSameEvent = Rule->GameplayEvent.IsValid() && Earlier.GameplayEvent.IsValid() && Rule->GameplayEvent.MatchesTag(Earlier.GameplayEvent);
		if ((bSameInput || bSameEvent) && EvaluateServerConditions(Asset, Earlier) == EServerConditions::Pass)
		{
			bInputTaken |= bSameInput;
			bEventTaken |= bSameEvent;
		}
	}

	return bInputTaken && bEventTaken;
}

bool UVA_ComboComponent::SkipsEarlierUntriggeredServerRule(const UVA_GraphAsset& Asset, int32 NodeIndex, int32 RuleIndex) const
{
	const UVA_GraphNodeInfo* NodeInfo = Cast<UVA_GraphNodeInfo>(Asset.GetNodeInfo(NodeIndex));
	const FVA_NodeTransitionRule* Rule = NodeInfo && NodeInfo->Transitions.IsValidIndex(RuleIndex) ? &NodeInfo->Transitions[RuleIndex] : nullptr;
	const bool bCanInterrupt = Rule && Rule->bTransitionInterrupts && (Rule->InputAction || Rule->GameplayEvent.IsValid());
	if (!Rule || bCanInterrupt)
	{
		return false;
	}

	for (int32 EarlierIndex = 0; EarlierIndex < RuleIndex; ++EarlierIndex)
	{
		const FVA_NodeTransitionRule& Earlier = NodeInfo->Transitions[EarlierIndex];
		if (!Earlier.InputAction && !Earlier.GameplayEvent.IsValid() && EvaluateServerConditions(Asset, Earlier) == EServerConditions::Pass)
		{
			return true;
		}
	}

	return false;
}

const TCHAR* UVA_ComboComponent::ResolveStepOrigin(const FVA_ComboStep& Step, int32& OutOriginIndex, int32& OutOriginTransition) const
{
	OutOriginIndex = INDEX_NONE;
	OutOriginTransition = INDEX_NONE;

	const UVA_GraphAsset* Asset = Step.GetOriginAsset();
	const int32 PreviousIndex = Step.Data.PreviousNodeIndex;
	const FVA_GraphNode* PreviousNode = Asset ? Asset->GetNode(PreviousIndex) : nullptr;
	if (!PreviousNode)
	{
		return TEXT("index out of range");
	}

	// The transition leaves the origin node, which is the server's current node unless a new combo starts
	const bool bSameRun = ServerGraphAsset == Asset && ServerCurrentNodeIndex != INDEX_NONE;
	if (bSameRun && PreviousIndex == ServerCurrentNodeIndex)
	{
		OutOriginIndex = PreviousIndex;
		OutOriginTransition = Step.Data.TransitionIndex;
		return nullptr;
	}

	if (PreviousNode->NodeType == EVA_GraphNodeType::StartNode)
	{
		return nullptr;
	}

	// A step through a link names the combo node it left, so only a step inside one asset names a transition node
	if (PreviousNode->NodeType != EVA_GraphNodeType::TransitionNode || Step.OriginGraphAsset)
	{
		return TEXT("previous node does not match the server node");
	}

	if (bSameRun)
	{
		const FVA_GraphNode* ServerNode = Asset->GetNode(ServerCurrentNodeIndex);
		const int32 NumOutputs = ServerNode ? ServerNode->NumOutputs : 0;
		for (int32 OutputIndex = 0; OutputIndex < NumOutputs; ++OutputIndex)
		{
			if (IsHopReachable(*Asset, ServerCurrentNodeIndex, OutputIndex, PreviousIndex) && PassesServerRule(*Asset, ServerCurrentNodeIndex, OutputIndex))
			{
				OutOriginIndex = ServerCurrentNodeIndex;
				OutOriginTransition = OutputIndex;
				return nullptr;
			}
		}
	}

	return IsHopReachable(*Asset, Asset->StartNodeIndex, 0, PreviousIndex) ? nullptr : TEXT("transition node not reachable from the server node");
}

double UVA_ComboComponent::GetRequiredStepTime(const UVA_GraphAsset& Asset, int32 OriginIndex, int32 OriginTransition) const
{
	// A transition waits for its earliest legal time on the origin node. A new combo waits for the blend-out start of the last accepted node,
	// also after that node ended, so the end of a run does not refund the run's early steps and a node the client ended early is still charged.
	// Only ClearAuthoritativeState, an explicit server stop, waives it. A server-side interrupt without CancelCombo is charged too, which Burst
	// plus Tolerance absorbs.
	// Both time the montage the server plays for its current node when the executor reported one, from where it started, otherwise the node's
	// Montage at the node Speed from its start. A same-run origin is always the server's current node, which the reported montage belongs to.
	const UAnimMontage* PlayedMontage = ServerNodeMontage.Get();
	if (PlayedMontage)
	{
		FinalizeServerNodeStartPosition();
	}

	if (OriginIndex != INDEX_NONE)
	{
		const UVA_GraphNodeInfo* NodeInfo = Cast<UVA_GraphNodeInfo>(Asset.GetNodeInfo(OriginIndex));
		if (PlayedMontage && NodeInfo && NodeInfo->Transitions.IsValidIndex(OriginTransition))
		{
			return UVA_GraphAsset::ComputeEarliestTransitionTime(
				PlayedMontage, NodeInfo->Transitions[OriginTransition], ServerNodePlayRate, ServerNodeStartPosition);
		}

		// The cache holds times from the montage start. A node its entry rule started at a section is timed from there.
		const float EntryPosition = GetServerEntryPosition();
		if (EntryPosition > 0.f && NodeInfo && NodeInfo->Transitions.IsValidIndex(OriginTransition))
		{
			return UVA_GraphAsset::ComputeEarliestTransitionTime(
				NodeInfo->Montage, NodeInfo->Transitions[OriginTransition], UVA_GraphAsset::GetNodePlayRate(*NodeInfo), EntryPosition);
		}
		return Asset.GetEarliestTransitionTime(OriginIndex, OriginTransition);
	}

	if (PlayedMontage)
	{
		return UVA_GraphAsset::GetBlendOutStartTime(PlayedMontage, ServerNodePlayRate, ServerNodeStartPosition);
	}

	const UVA_GraphNodeInfo* LastInfo = ServerGraphAsset ? Cast<UVA_GraphNodeInfo>(ServerGraphAsset->GetNodeInfo(ServerCurrentNodeIndex)) : nullptr;
	return LastInfo ? UVA_GraphAsset::GetBlendOutStartTime(LastInfo->Montage, UVA_GraphAsset::GetNodePlayRate(*LastInfo), GetServerEntryPosition()) : 0.0;
}

float UVA_ComboComponent::GetServerEntryPosition() const
{
	const UVA_GraphNodeInfo* NodeInfo = ServerGraphAsset ? Cast<UVA_GraphNodeInfo>(ServerGraphAsset->GetNodeInfo(ServerCurrentNodeIndex)) : nullptr;
	const UVA_GraphNodeInfo* EntryInfo = ServerEntryAsset ? Cast<UVA_GraphNodeInfo>(ServerEntryAsset->GetNodeInfo(ServerEntryNodeIndex)) : nullptr;
	const bool bHasEntry = NodeInfo && EntryInfo && EntryInfo->Transitions.IsValidIndex(ServerEntryRuleIndex);
	return bHasEntry ? UVA_GraphAsset::GetSectionStartTime(NodeInfo->Montage, EntryInfo->Transitions[ServerEntryRuleIndex].StartSection) : 0.f;
}

const FVA_NodeTransitionRule* UVA_ComboComponent::GetStepEntryRule(const FVA_ComboStep& Step) const
{
	const UVA_GraphAsset* Asset = Step.GraphAsset;
	const UVA_GraphAsset* RuleAsset = nullptr;
	int32 NodeIndex = INDEX_NONE;
	int32 RuleIndex = INDEX_NONE;
	if (IsDriver() && Asset == GraphState.GraphAsset && Step.Data.CurrentNodeIndex == GraphState.CurrentNodeIndex)
	{
		RuleAsset = EntryAsset;
		NodeIndex = EntryNodeIndex;
		RuleIndex = EntryRuleIndex;
	}
	else if (Asset == ServerGraphAsset && Step.Data.CurrentNodeIndex == ServerCurrentNodeIndex)
	{
		RuleAsset = ServerEntryAsset;
		NodeIndex = ServerEntryNodeIndex;
		RuleIndex = ServerEntryRuleIndex;
	}

	const UVA_GraphNodeInfo* NodeInfo = RuleAsset ? Cast<UVA_GraphNodeInfo>(RuleAsset->GetNodeInfo(NodeIndex)) : nullptr;
	return NodeInfo && NodeInfo->Transitions.IsValidIndex(RuleIndex) ? &NodeInfo->Transitions[RuleIndex] : nullptr;
}

double UVA_ComboComponent::ComputeTimingCredit(double Required, double HoldEnd, double Shortfall, double& OutElapsed) const
{
	// Token bucket. Real time since the last accepted step adds credit, each step spends the time it requires, and the credit is capped at
	// StepTimingBurst. Steps that arrive together after a packet resend are paid from credit banked while the player was slower than the minimum.
	// The time until a hold ended earns nothing, so a hold cannot refill the credit that pays its own shortfall. Only the time after it counts.
	OutElapsed = GetServerWorldTime() - LastAcceptTime;
	const double Spent = FMath::Max(Required, HoldEnd - LastAcceptTime);
	return FMath::Min(static_cast<double>(StepTimingBurst), TimingCredit + OutElapsed - Spent) - Shortfall;
}

void UVA_ComboComponent::AcceptStep(const FVA_ComboStep& Step)
{
	VA_COMBO_SCOPE(AcceptStep);

	if (Step.GraphAsset)
	{
		double Elapsed = 0.0;
		double HoldEnd = 0.0;
		const double Shortfall = GetStepChargeShortfall(Step, &HoldEnd);
		TimingCredit = ComputeTimingCredit(GetStepRequiredTime(Step), HoldEnd, Shortfall, Elapsed);

		// LastAcceptTime is still the origin node's acceptance, which receipts count from. Only a remote driver's events are recorded.
		const FGameplayTag Event = bValidateStepEvents && !IsDriver() ? GetStepEventToSettle(Step) : FGameplayTag();
		if (Event.IsValid())
		{
			SettleStepEvent(Step, Event, LastAcceptTime);
		}
	}
	LastAcceptTime = GetServerWorldTime();

	// The driver left the node its charge counted for
	StopServerCharge();

	// The rule that enters the node is the origin ValidateStep resolved, found before the server node changes
	int32 EntryNode = INDEX_NONE;
	int32 EntryRule = INDEX_NONE;
	{
		TGuardValue<bool> ValidatingGuard(bValidatingStep, true);
		TGuardValue<AActor*> TargetGuard(ValidationTarget, Step.Target.Get());
		TGuardValue<FVA_ComboInputState> InputGuard(ValidationInput, Step.Data.Input);
		if (ResolveStepOrigin(Step, EntryNode, EntryRule))
		{
			EntryNode = INDEX_NONE;
			EntryRule = INDEX_NONE;
		}
	}
	RecordServerStep(Step, EntryNode, EntryRule);

	// A press that arrived just before the step can count for the new node
	TryStartServerCharge();

	UE_VLOG(GetOwner(), LogVA_ComboSequencer, Log, TEXT("Server accepted %s"), *VA_ComboComponentPrivate::DescribeStep(Step));
	OnStepStarted.Broadcast(*this, Step);
	OnAnyStepStarted.Broadcast(*this, Step);
}

double UVA_ComboComponent::GetStepRequiredTime(const FVA_ComboStep& Step) const
{
	const UVA_GraphAsset* Asset = Step.GetOriginAsset();
	if (!Asset)
	{
		return 0.0;
	}

	// ResolveStepOrigin checks rules as ValidateStep did, with the step's target and input
	TGuardValue<bool> ValidatingGuard(bValidatingStep, true);
	TGuardValue<AActor*> TargetGuard(ValidationTarget, Step.Target.Get());
	TGuardValue<FVA_ComboInputState> InputGuard(ValidationInput, Step.Data.Input);

	int32 OriginIndex = INDEX_NONE;
	int32 OriginTransition = INDEX_NONE;
	return ResolveStepOrigin(Step, OriginIndex, OriginTransition) ? 0.0 : GetRequiredStepTime(*Asset, OriginIndex, OriginTransition);
}

double UVA_ComboComponent::GetStepChargeShortfall(const FVA_ComboStep& Step, double* OutHoldEnd) const
{
	double HoldEnd = TNumericLimits<double>::Lowest();
	if (OutHoldEnd)
	{
		*OutHoldEnd = HoldEnd;
	}

	const UVA_GraphAsset* Asset = Step.GetOriginAsset();
	if (!Asset)
	{
		return 0.0;
	}

	// ResolveStepOrigin checks rules as ValidateStep did, with the step's target and input
	TGuardValue<bool> ValidatingGuard(bValidatingStep, true);
	TGuardValue<AActor*> TargetGuard(ValidationTarget, Step.Target.Get());
	TGuardValue<FVA_ComboInputState> InputGuard(ValidationInput, Step.Data.Input);

	int32 OriginIndex = INDEX_NONE;
	int32 OriginTransition = INDEX_NONE;
	double Shortfall = 0.0;
	if (!ResolveStepOrigin(Step, OriginIndex, OriginTransition) && OriginIndex != INDEX_NONE
		&& GetChargeShortfall(*Asset, OriginIndex, OriginTransition, Shortfall, HoldEnd))
	{
		Shortfall = 0.0;
		HoldEnd = TNumericLimits<double>::Lowest();
	}

	if (OutHoldEnd)
	{
		*OutHoldEnd = HoldEnd;
	}
	return Shortfall;
}

const TCHAR* UVA_ComboComponent::GetChargeShortfall(
	const UVA_GraphAsset& Asset, int32 OriginIndex, int32 OriginTransition, double& OutShortfall, double& OutHoldEnd) const
{
	OutShortfall = 0.0;
	OutHoldEnd = TNumericLimits<double>::Lowest();
	const UVA_GraphNodeInfo* NodeInfo = Cast<UVA_GraphNodeInfo>(Asset.GetNodeInfo(OriginIndex));
	const FVA_NodeTransitionRule* Rule = NodeInfo && NodeInfo->Transitions.IsValidIndex(OriginTransition) ? &NodeInfo->Transitions[OriginTransition] : nullptr;
	if (!Rule || !Rule->InputAction || Rule->HoldTime <= 0.f)
	{
		return nullptr;
	}

	const UInputAction* Action = Rule->InputAction;
	const FChargeInput* Input = ServerChargeInputs.FindByPredicate([Action](const FChargeInput& Entry) { return Entry.Action == Action; });
	if (!Input)
	{
		return TEXT("no charge start");
	}

	// The origin is the server's current node, which started when the server accepted its step
	if (Input->PressTime < LastAcceptTime - NodeInfo->ChargePressLead)
	{
		return TEXT("charge start outside the press window");
	}

	OutHoldEnd = FMath::Min(Input->ReleaseTime, GetServerWorldTime());
	OutShortfall = FMath::Max(0.0, Rule->HoldTime - (OutHoldEnd - Input->PressTime));
	return nullptr;
}

void UVA_ComboComponent::SetServerNodeMontage(UAnimInstance* AnimInstance, UAnimMontage* Montage, float EffectivePlayRate, float StartPosition)
{
	ServerNodeAnimInstance = AnimInstance;
	ServerNodeMontage = Montage;
	ServerNodePlayRate = FMath::Max(EffectivePlayRate, UE_KINDA_SMALL_NUMBER);
	ServerNodeStartPosition = StartPosition;
	ServerNodeMontageStartTime = GetServerWorldTime();
	bStartPositionFinal = false;

	// A caller can jump to the start section after the montage starts, as ability montage playback does. A step validated before this timer runs
	// finalizes the position itself.
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]() { FinalizeServerNodeStartPosition(); }));
	}
}

void UVA_ComboComponent::FinalizeServerNodeStartPosition() const
{
	if (bStartPositionFinal)
	{
		return;
	}
	bStartPositionFinal = true;

	const UAnimInstance* AnimInstance = ServerNodeAnimInstance.Get();
	const UAnimMontage* Montage = ServerNodeMontage.Get();
	if (!AnimInstance || !Montage || !AnimInstance->Montage_IsActive(Montage))
	{
		return;
	}

	// The time played since the start is at most one frame. The montage jumps to a section start, so the estimate does not go back past the
	// start of the section it is in, which also holds when the server does not advance the montage.
	const float Position = AnimInstance->Montage_GetPosition(Montage);
	float SectionStart = 0.f;
	float SectionEnd = 0.f;
	Montage->GetSectionStartAndEndTime(Montage->GetSectionIndexFromPosition(Position), SectionStart, SectionEnd);
	const float Played = static_cast<float>(GetServerWorldTime() - ServerNodeMontageStartTime) * ServerNodePlayRate;
	ServerNodeStartPosition = FMath::Max(SectionStart, Position - Played);
}

void UVA_ComboComponent::RecordServerStep(const FVA_ComboStep& Step, int32 EntryNode, int32 EntryRule)
{
	ServerEntryAsset = EntryNode != INDEX_NONE ? Step.GetOriginAsset() : nullptr;
	ServerEntryNodeIndex = EntryNode;
	ServerEntryRuleIndex = EntryRule;

	ServerGraphAsset = Step.GraphAsset;
	ServerPreviousAsset = Step.GetOriginAsset();
	ServerPreviousNodeIndex = Step.Data.PreviousNodeIndex;
	ServerCurrentNodeIndex = Step.Data.CurrentNodeIndex;
	ServerStepId = Step.Data.StepId;
	bServerNodeActive = true;
	ServerNodeMontage.Reset();

	SetCurrentTarget(Step.Target);

	if (!Executor || !Executor->ReplicatesSimulatedPlayback())
	{
		const UVA_GraphNodeInfo* NodeInfo = Step.GraphAsset ? Cast<UVA_GraphNodeInfo>(Step.GraphAsset->GetNodeInfo(Step.Data.CurrentNodeIndex)) : nullptr;
		const FVA_NodeTransitionRule* EntryRuleInfo = GetStepEntryRule(Step);
		UAnimMontage* Montage = NodeInfo ? NodeInfo->Montage.Get() : nullptr;
		SetPlaybackRep(Montage, NodeInfo ? NodeInfo->Speed : 1.f, static_cast<float>(GetServerWorldTime()),
			UVA_GraphAsset::GetSectionStartTime(Montage, EntryRuleInfo ? EntryRuleInfo->StartSection : NAME_None),
			EntryRuleInfo ? EntryRuleInfo->GetEntryBlendInTime() : -1.f);
	}

	if (!IsDriver())
	{
		BroadcastDebugNodeChanged(Step.GraphAsset, Step.Data.CurrentNodeIndex);
	}
}

void UVA_ComboComponent::ClearAuthoritativeState()
{
	// A cancelled or stopped run reports no more hits, so a cancelled step's trace windows cannot run its payloads
	HitSteps[0] = HitSteps[1] = FHitStep();
	ServerGraphAsset = nullptr;
	ServerPreviousAsset.Reset();
	ServerPreviousNodeIndex = INDEX_NONE;
	ServerCurrentNodeIndex = INDEX_NONE;
	ServerEntryAsset = nullptr;
	ServerEntryNodeIndex = INDEX_NONE;
	ServerEntryRuleIndex = INDEX_NONE;
	bServerNodeActive = false;
	ServerNodeMontage.Reset();

	// A press or event from before the stop counts for nothing after it
	StopServerCharge();
	ServerChargeInputs.Reset();
	ClearEventChecks();
}

void UVA_ComboComponent::RunNodePayloads(const FVA_ComboStep& Step, EVA_ComboPayloadRole Role)
{
	// Hits count for this node from now on. The node before it keeps the hits of its trace windows that end after this node started.
	HitSteps[1] = HitSteps[0];
	HitSteps[0].Data = Step.Data;
	HitSteps[0].GraphAsset = Step.GraphAsset.Get();
	HitSteps[0].OriginGraphAsset = Step.OriginGraphAsset.Get();
	HitSteps[0].bValid = true;

	const UVA_GraphNodeInfo* NodeInfo = Step.GraphAsset ? Cast<UVA_GraphNodeInfo>(Step.GraphAsset->GetNodeInfo(Step.Data.CurrentNodeIndex)) : nullptr;
	if (!NodeInfo || NodeInfo->Payloads.IsEmpty())
	{
		return;
	}

	// AcceptStep opened a claim if the server has not seen the step's event yet. Its server-only payloads wait for the event.
	FEventClaim* Claim = Role == EVA_ComboPayloadRole::Authority
						   ? EventClaims.FindByPredicate([&Step](const FEventClaim& Entry) { return Entry.Data.StepId == Step.Data.StepId; })
						   : nullptr;
	if (Claim)
	{
		Claim->bServerPayloadsWaiting = true;
		Claim->Target = Step.Target.Get();
	}

	const FVA_ComboPayloadContext Context = VA_ComboComponentPrivate::MakePayloadContext(*this, Step, Role);
	for (const UVA_ComboPayload* Payload : NodeInfo->Payloads)
	{
		if (Payload && Payload->Trigger == EVA_ComboPayloadTrigger::NodeStart && Payload->RunsOn(Role) && !(Claim && Payload->IsServerOnly()))
		{
			Payload->Execute(Context);
		}
	}
}

void UVA_ComboComponent::ReportHit(AActor* HitActor)
{
	ReportHitForStep(HitActor, GetHitStepId());
}

void UVA_ComboComponent::ReportHit(const FHitResult& Hit)
{
	ReportHitForStep(Hit, GetHitStepId());
}

void UVA_ComboComponent::ReportHitForStep(AActor* HitActor, int32 StepId)
{
	if (HitActor)
	{
		ReportHitForStep(FHitResult(HitActor, nullptr, HitActor->GetActorLocation(), FVector::ZeroVector), StepId);
	}
}

void UVA_ComboComponent::ReportHitForStep(const FHitResult& Hit, int32 StepId)
{
	VA_COMBO_SCOPE(ReportHit);

	// The machines that run payloads: the server and the client that drives the pawn
	const bool bAuthority = GetOwnerRole() == ROLE_Authority;
	AActor* HitActor = Hit.GetActor();
	if (!HitActor || StepId == INDEX_NONE || (!bAuthority && !IsDriver()))
	{
		return;
	}

	const FHitStep* HitStep = nullptr;
	for (const FHitStep& Entry : HitSteps)
	{
		if (Entry.bValid && Entry.Data.StepId == StepId)
		{
			HitStep = &Entry;
			break;
		}
	}
	FVA_ComboStep Step;
	Step.GraphAsset = HitStep ? HitStep->GraphAsset.Get() : nullptr;
	const UVA_GraphNodeInfo* NodeInfo = Step.GraphAsset ? Cast<UVA_GraphNodeInfo>(Step.GraphAsset->GetNodeInfo(HitStep->Data.CurrentNodeIndex)) : nullptr;
	if (!NodeInfo
		|| !NodeInfo->Payloads.ContainsByPredicate([](const UVA_ComboPayload* Payload) { return Payload && Payload->Trigger == EVA_ComboPayloadTrigger::Hit; }))
	{
		return;
	}
	Step.OriginGraphAsset = HitStep->OriginGraphAsset.Get();
	Step.Target = HitActor;
	Step.Data = HitStep->Data;

	// As at the node start, the server-only payloads of a step whose event the server has not seen yet wait in its claim
	const EVA_ComboPayloadRole Role = bAuthority ? EVA_ComboPayloadRole::Authority : EVA_ComboPayloadRole::OwningClient;
	FEventClaim* Claim =
		bAuthority ? EventClaims.FindByPredicate([&Step](const FEventClaim& Entry) { return Entry.Data.StepId == Step.Data.StepId; }) : nullptr;
	const bool bServerOnlyWait = Claim != nullptr;
	if (Claim)
	{
		Claim->Hits.Add(Hit);
	}

	FVA_ComboPayloadContext Context = VA_ComboComponentPrivate::MakePayloadContext(*this, Step, Role);
	Context.HitResult = Hit;
	for (const UVA_ComboPayload* Payload : NodeInfo->Payloads)
	{
		if (Payload && Payload->Trigger == EVA_ComboPayloadTrigger::Hit && Payload->RunsOn(Role) && !(bServerOnlyWait && Payload->IsServerOnly()))
		{
			Payload->Execute(Context);
		}
	}
}

void UVA_ComboComponent::RecordServerReject(const FVA_ComboStep& Step, const TCHAR* Reason)
{
	LastServerRejectReason = Reason;
	UE_VLOG(GetOwner(), LogVA_ComboSequencer, Log, TEXT("Server rejected %s: %s"), *VA_ComboComponentPrivate::DescribeStep(Step), Reason ? Reason : TEXT(""));
}

void UVA_ComboComponent::GetDebugState(FVA_ComboDebugState& OutState) const
{
	using VA_ComboComponentPrivate::GetNodeLabel;

	OutState = FVA_ComboDebugState();
	OutState.bDriver = IsDriver();
	OutState.bAuthority = GetOwnerRole() == ROLE_Authority;
	OutState.Graph = IsGraphRunning() ? GraphState.GraphAsset->GetName() : FString(TEXT("none"));
	OutState.Node = IsGraphRunning() ? GetNodeLabel(GraphState.GraphAsset, GraphState.CurrentNodeIndex) : FString(TEXT("none"));
	OutState.PendingTrigger = PendingTrigger.IsCharged()
								? FString::Printf(TEXT("charge %s held %.2f s"), *GetNameSafe(PendingTrigger.Action), PendingTrigger.ChargeHold)
							: PendingTrigger.Action             ? FString::Printf(TEXT("press %s"), *GetNameSafe(PendingTrigger.Action))
							: PendingTrigger.EventTag.IsValid() ? FString::Printf(TEXT("event %s"), *PendingTrigger.EventTag.ToString())
																: FString(TEXT("none"));
	OutState.Executor = Executor ? Executor->GetClass()->GetName() + (Executor->HandlesStepTransport() ? TEXT(" (abilities)") : TEXT("")) : TEXT("none");
	OutState.Target = GetNameSafe(GetCurrentTarget());
	OutState.bWindowOpen = IsInTransitionWindow();
	OutState.ChargeLevel = ChargeState.Level;
	OutState.ChargeHold = ChargeState.IsCharging() ? static_cast<float>(GetChargeClock() - ChargeStartTime) : 0.f;

	// The server's view of a remote driver
	if (!OutState.bAuthority || OutState.bDriver)
	{
		return;
	}

	OutState.ServerNode = GetNodeLabel(ServerGraphAsset, ServerCurrentNodeIndex);
	OutState.ServerPreviousNode = GetNodeLabel(ServerPreviousAsset.Get(), ServerPreviousNodeIndex);
	OutState.ServerStepId = ServerStepId;
	OutState.TimingCredit = TimingCredit;
	OutState.LastRequiredTime = LastRequiredTime;
	OutState.LastElapsedTime = LastElapsedTime;
	OutState.GraceWindow = GetConditionGraceWindow();
	OutState.NumReceipts = EventReceipts.Num();
	OutState.LastRejectReason = LastServerRejectReason ? LastServerRejectReason : TEXT("none");
	const double Now = GetServerWorldTime();
	for (const FEventClaim& Claim : EventClaims)
	{
		OutState.Claims.Add(FString::Printf(TEXT("%s, %.2f s left"), *Claim.Event.ToString(), Claim.Deadline - Now));
	}
}

void UVA_ComboComponent::RunWaitingServerPayloads(const FEventClaim& Claim)
{
	FVA_ComboStep Step;
	Step.GraphAsset = Claim.GraphAsset.Get();
	Step.OriginGraphAsset = Claim.OriginGraphAsset.Get();
	Step.Target = Claim.Target.Get();
	Step.Data = Claim.Data;
	const UVA_GraphNodeInfo* NodeInfo = Step.GraphAsset ? Cast<UVA_GraphNodeInfo>(Step.GraphAsset->GetNodeInfo(Step.Data.CurrentNodeIndex)) : nullptr;
	if (!NodeInfo)
	{
		return;
	}

	FVA_ComboPayloadContext Context = VA_ComboComponentPrivate::MakePayloadContext(*this, Step, EVA_ComboPayloadRole::Authority);
	auto RunServerOnly = [&Context, NodeInfo](EVA_ComboPayloadTrigger Trigger)
	{
		for (const UVA_ComboPayload* Payload : NodeInfo->Payloads)
		{
			if (Payload && Payload->Trigger == Trigger && Payload->IsServerOnly())
			{
				Payload->Execute(Context);
			}
		}
	};
	if (Claim.bServerPayloadsWaiting)
	{
		RunServerOnly(EVA_ComboPayloadTrigger::NodeStart);
	}

	// The node's hits while the claim was open, in order
	for (const FHitResult& Hit : Claim.Hits)
	{
		Context.Target = Hit.GetActor();
		Context.HitResult = Hit;
		if (Context.Target)
		{
			RunServerOnly(EVA_ComboPayloadTrigger::Hit);
		}
	}
}

void UVA_ComboComponent::NoteServerEvent(FGameplayTag Tag)
{
	VA_COMBO_SCOPE(NoteServerEvent);

	if (!bValidateStepEvents || GetOwnerRole() != ROLE_Authority || IsDriver()
		|| !EventTags.ContainsByPredicate([&Tag](const FGameplayTag& EventTag) { return Tag.MatchesTag(EventTag); }))
	{
		return;
	}

	const int32 ClaimIndex = EventClaims.IndexOfByPredicate([&Tag](const FEventClaim& Claim) { return Tag.MatchesTag(Claim.Event); });
	if (ClaimIndex != INDEX_NONE)
	{
		// Removed before its payloads run, which may raise events of their own
		const FEventClaim Settled = MoveTemp(EventClaims[ClaimIndex]);
		EventClaims.RemoveAt(ClaimIndex);
		UE_VLOG(
			GetOwner(), LogVA_ComboSequencer, Log, TEXT("Event %s settled the claim of step %u"), *Tag.ToString(), static_cast<uint32>(Settled.Data.StepId));
		ScheduleEventClaimTimer();
		if (Settled.bServerPayloadsWaiting || !Settled.Hits.IsEmpty())
		{
			RunWaitingServerPayloads(Settled);
		}
		return;
	}

	// Receipts older than the current node's acceptance less the grace window settle no later step. A client cannot raise server events, so only
	// game code that raises many rule events in one node fills the array.
	const double Now = GetServerWorldTime();
	const double Cutoff = LastAcceptTime - GetConditionGraceWindow();
	EventReceipts.RemoveAll([Cutoff](const FEventReceipt& Receipt) { return Receipt.Time < Cutoff; });
	if (EventReceipts.Num() >= MaxEventReceipts)
	{
		EventReceipts.RemoveAt(0);
	}
	EventReceipts.Add({Now, Tag});
}

FGameplayTag UVA_ComboComponent::GetStepEventToSettle(const FVA_ComboStep& Step) const
{
	const UVA_GraphAsset* Asset = Step.GetOriginAsset();
	if (!Asset)
	{
		return FGameplayTag();
	}

	// ResolveStepOrigin checks rules as ValidateStep did, with the step's target and input
	TGuardValue<bool> ValidatingGuard(bValidatingStep, true);
	TGuardValue<AActor*> TargetGuard(ValidationTarget, Step.Target.Get());
	TGuardValue<FVA_ComboInputState> InputGuard(ValidationInput, Step.Data.Input);

	int32 OriginIndex = INDEX_NONE;
	int32 OriginTransition = INDEX_NONE;
	if (ResolveStepOrigin(Step, OriginIndex, OriginTransition) || OriginIndex == INDEX_NONE)
	{
		return FGameplayTag();
	}

	// A rule with an input as well can be taken by the press
	const UVA_GraphNodeInfo* NodeInfo = Cast<UVA_GraphNodeInfo>(Asset->GetNodeInfo(OriginIndex));
	const FVA_NodeTransitionRule* Rule = NodeInfo && NodeInfo->Transitions.IsValidIndex(OriginTransition) ? &NodeInfo->Transitions[OriginTransition] : nullptr;
	if (!Rule || !Rule->GameplayEvent.IsValid() || Rule->InputAction)
	{
		return FGameplayTag();
	}

	// The step timing covers an event the origin montage raises, from the montage GetRequiredStepTime times
	const UAnimMontage* PlayedMontage = ServerNodeMontage.Get();
	if (PlayedMontage)
	{
		FinalizeServerNodeStartPosition();
	}
	const float NotifyTime = PlayedMontage ? UVA_GraphAsset::GetEventNotifyTime(PlayedMontage, Rule->GameplayEvent, ServerNodePlayRate, ServerNodeStartPosition)
										   : UVA_GraphAsset::GetEventNotifyTime(
												 NodeInfo->Montage, Rule->GameplayEvent, UVA_GraphAsset::GetNodePlayRate(*NodeInfo), GetServerEntryPosition());
	return NotifyTime < 0.f ? Rule->GameplayEvent : FGameplayTag();
}

void UVA_ComboComponent::SettleStepEvent(const FVA_ComboStep& Step, FGameplayTag Event, double OriginStartTime)
{
	// The client's event can reach the server up to one grace window before the step that started the origin node
	const double GraceWindow = GetConditionGraceWindow();
	const double Cutoff = OriginStartTime - GraceWindow;
	const int32 ReceiptIndex =
		EventReceipts.IndexOfByPredicate([&Event, Cutoff](const FEventReceipt& Receipt) { return Receipt.Time >= Cutoff && Receipt.Tag.MatchesTag(Event); });
	if (ReceiptIndex != INDEX_NONE)
	{
		UE_VLOG(GetOwner(), LogVA_ComboSequencer, Log, TEXT("Event %s settled %s from a receipt"), *Event.ToString(),
			*VA_ComboComponentPrivate::DescribeStep(Step));
		EventReceipts.RemoveAt(ReceiptIndex);
		return;
	}

	UE_VLOG(GetOwner(), LogVA_ComboSequencer, Log, TEXT("Event claim opened for %s, %s, %.2f s"), *Event.ToString(),
		*VA_ComboComponentPrivate::DescribeStep(Step), GraceWindow);
	FEventClaim& Claim = EventClaims.AddDefaulted_GetRef();
	Claim.Data = Step.Data;
	Claim.Deadline = GetServerWorldTime() + GraceWindow;
	Claim.GraphAsset = Step.GraphAsset.Get();
	Claim.OriginGraphAsset = Step.OriginGraphAsset.Get();
	Claim.Event = Event;
	ScheduleEventClaimTimer();
}

void UVA_ComboComponent::HandleEventClaimTimer()
{
	// A pawn that changed drivers dropped its claims, this covers a timer that fires in between
	if (IsDriver())
	{
		ClearEventChecks();
		return;
	}

	const double Now = GetServerWorldTime();
	const FEventClaim* Expired = EventClaims.FindByPredicate([Now](const FEventClaim& Claim) { return Claim.Deadline <= Now; });
	if (!Expired)
	{
		ScheduleEventClaimTimer();
		return;
	}

	// A client can trigger this, so it stays a Warning and is logged once per component
	const TCHAR* Reason = TEXT("event not seen on the server");
	if (!bWarnedUnseenEvent)
	{
		bWarnedUnseenEvent = true;
		UE_LOG(LogVA_ComboSequencer, Warning,
			TEXT("%s: the server cancelled a combo because event %s was not raised on the server within the %.2f s grace window after its step. "
				 "Raise it on the server too, through a VA_AnimNotify_ComboEvent on the montage of the node the rule leaves or through game code that "
				 "decides the event on the server, or turn bValidateStepEvents off when only the owning client raises it. Logged once per component."),
			*GetNameSafe(GetOwner()), *Expired->Event.ToString(), GetConditionGraceWindow());
	}
	else
	{
		UE_LOG(LogVA_ComboSequencer, Verbose, TEXT("%s cancelled a combo step: %s, %s."), *GetNameSafe(GetOwner()), Reason, *Expired->Event.ToString());
	}

	FVA_ComboStep Step;
	Step.GraphAsset = Expired->GraphAsset.Get();
	Step.OriginGraphAsset = Expired->OriginGraphAsset.Get();
	Step.Data = Expired->Data;
	UE_VLOG(
		GetOwner(), LogVA_ComboSequencer, Log, TEXT("Event claim expired: %s, %s"), *Expired->Event.ToString(), *VA_ComboComponentPrivate::DescribeStep(Step));
	OnServerStepRejected.Broadcast(Step, Reason);

	// The cancel ends the run every open claim belongs to, and drops them
	CancelCombo();
}

void UVA_ComboComponent::ScheduleEventClaimTimer()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (EventClaims.IsEmpty())
	{
		World->GetTimerManager().ClearTimer(EventClaimTimer);
		return;
	}

	double Deadline = TNumericLimits<double>::Max();
	for (const FEventClaim& Claim : EventClaims)
	{
		Deadline = FMath::Min(Deadline, Claim.Deadline);
	}

	// A rate of 0 or less clears the timer
	const float Delay = FMath::Max(static_cast<float>(Deadline - GetServerWorldTime()), UE_KINDA_SMALL_NUMBER);
	World->GetTimerManager().SetTimer(EventClaimTimer, this, &UVA_ComboComponent::HandleEventClaimTimer, Delay, false);
}

void UVA_ComboComponent::ClearEventChecks()
{
	EventReceipts.Reset();
	EventClaims.Reset();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(EventClaimTimer);
	}
}

void UVA_ComboComponent::HandleStepRejected(uint8 StepId)
{
	const uint8 LastIssuedStepId = static_cast<uint8>(NextStepId - 1);
	if (!IsGraphRunning() || !IsStepIdAtOrAfter(StepId, RunFirstStepId) || !IsStepIdAtOrAfter(LastIssuedStepId, StepId))
	{
		return;
	}

	UE_VLOG(GetOwner(), LogVA_ComboSequencer, Log, TEXT("Rolled back %s at step %u"), *GetNameSafe(GraphState.GraphAsset), static_cast<uint32>(StepId));
	UE_LOG(LogVA_ComboSequencer, Log, TEXT("%s: the server stopped combo step %u, rolling back %s."), *GetNameSafe(GetOwner()), static_cast<uint32>(StepId),
		*GetNameSafe(GraphState.GraphAsset));
	StopGraph();
	OnStepRejected.Broadcast(StepId);
}

void UVA_ComboComponent::Server_ExecuteStep_Implementation(const FVA_ComboStep& Step)
{
	VA_COMBO_SCOPE(ServerExecuteStep);

	// A native step on a server that runs nodes as abilities would skip activation checks, costs and cooldowns.
	// Only a client without a bound ASC sends one, and its next run binds and switches to abilities.
	const TCHAR* RejectReason = nullptr;
	if (Executor && Executor->HandlesStepTransport())
	{
		RejectReason = TEXT("native step while the executor carries steps itself");
	}
	else
	{
		ValidateStep(Step, &RejectReason);
	}

	if (RejectReason)
	{
		OnServerStepRejected.Broadcast(Step, RejectReason);
		Client_RejectStep(Step.Data.StepId);
		return;
	}

	AcceptStep(Step);

	if (Executor)
	{
		Executor->PlayRemoteStep(Step);
		if (!Executor->HandlesNodePayloads())
		{
			RunNodePayloads(Step, EVA_ComboPayloadRole::Authority);
		}
	}
}

void UVA_ComboComponent::Client_RejectStep_Implementation(uint8 StepId)
{
	HandleStepRejected(StepId);
}

void UVA_ComboComponent::Client_CancelCombo_Implementation(uint8 StepId)
{
	HandleStepRejected(StepId);
}

void UVA_ComboComponent::Server_ChargeInput_Implementation(const UInputAction* Action, bool bPressed)
{
	// Only an action with hold times on a registered asset counts, and the registered asset keeps it alive
	if (!Action || IsDriver() || !ChargedActions.Contains(Action))
	{
		return;
	}

	FChargeInput* Input = ServerChargeInputs.FindByPredicate([Action](const FChargeInput& Entry) { return Entry.Action == Action; });
	if (!Input)
	{
		Input = &ServerChargeInputs.AddDefaulted_GetRef();
		Input->Action = Action;
	}

	// A press or release of the charging action ends its charge, and a press can start the next one
	const double Now = GetServerWorldTime();
	if (ChargeState.Action == Action)
	{
		StopServerCharge();
	}

	if (bPressed)
	{
		Input->PressTime = Now;
		Input->ReleaseTime = TNumericLimits<double>::Max();
		TryStartServerCharge();
	}
	else if (Input->ReleaseTime == TNumericLimits<double>::Max())
	{
		Input->ReleaseTime = Now;
	}
}

// Charging

void UVA_ComboComponent::TryStartDriverCharge()
{
	const UVA_GraphNodeInfo* NodeInfo = GetCurrentNodeInfo();
	const UInputAction* Action = HeldChargeAction;
	if (!bNodeRunning || !NodeInfo || !Action || ChargeState.Action == Action || !VA_ComboComponentPrivate::IsChargedAction(*NodeInfo, Action)
		|| HeldChargePressTime < NodeStartTime - NodeInfo->ChargePressLead)
	{
		return;
	}

	// A press of another charged action replaces the charge
	StopCharge();
	StartCharge(*NodeInfo, *Action, HeldChargePressTime);
}

void UVA_ComboComponent::ResolveDriverCharge(bool bAtNodeEnd)
{
	const UVA_GraphNodeInfo* NodeInfo = ChargeNodeInfo.Get();
	const UInputAction* Action = ChargeState.Action;
	double Hold = GetChargeClock() - ChargeStartTime;
#if !UE_BUILD_SHIPPING
	if (NodeInfo && VA_ComboComponentPrivate::CVarClaimLongHolds.GetValueOnGameThread())
	{
		Hold = FMath::Max(Hold, static_cast<double>(VA_ComboComponentPrivate::GetMaxHoldTime(*NodeInfo, Action)));
	}
#endif

	// HandleChargeInput sent the release, which reaches the server before the step the pending rule sends
	StopCharge();

	if (!NodeInfo || NodeInfo != GetCurrentNodeInfo())
	{
		return;
	}

	PendingTrigger = FPendingTrigger();
	PendingTrigger.Action = Action;
	PendingTrigger.ChargeHold = static_cast<float>(Hold);
	PendingTrigger.Input = SampleInputState();

	// At the node end, ProceedAfterNode takes the rule
	if (!bAtNodeEnd)
	{
		ApplyPendingTransition();
	}
}

void UVA_ComboComponent::TryStartServerCharge()
{
	const UVA_GraphNodeInfo* NodeInfo =
		bServerNodeActive && ServerGraphAsset ? Cast<UVA_GraphNodeInfo>(ServerGraphAsset->GetNodeInfo(ServerCurrentNodeIndex)) : nullptr;
	if (!NodeInfo || ChargeState.IsCharging())
	{
		return;
	}

	// The first held press that counts for the node, the same rule as the driver's
	for (const FChargeInput& Input : ServerChargeInputs)
	{
		if (Input.ReleaseTime == TNumericLimits<double>::Max() && Input.PressTime >= LastAcceptTime - NodeInfo->ChargePressLead
			&& VA_ComboComponentPrivate::IsChargedAction(*NodeInfo, Input.Action))
		{
			StartCharge(*NodeInfo, *Input.Action, Input.PressTime);
			bServerCharge = true;
			return;
		}
	}
}

void UVA_ComboComponent::StopServerCharge()
{
	// Without it the charge state, if any, is a driver's
	if (bServerCharge)
	{
		StopCharge();
	}
}

void UVA_ComboComponent::StartCharge(const UVA_GraphNodeInfo& NodeInfo, const UInputAction& Action, double StartTime)
{
	ChargeNodeInfo = &NodeInfo;
	ChargeStartTime = StartTime;
	UpdateChargeLevel(Action);
	UE_VLOG(GetOwner(), LogVA_ComboSequencer, Log, TEXT("Charge started: %s on %s"), *Action.GetName(), *NodeInfo.NodeName.ToString());

	if (Executor)
	{
		Executor->OnChargeStarted(NodeInfo);
	}
}

void UVA_ComboComponent::StopCharge()
{
	NextChargeHoldTime = -1.f;
	bServerCharge = false;
	SetComponentTickEnabled(false);

	if (!ChargeState.IsCharging())
	{
		return;
	}

	UE_VLOG(GetOwner(), LogVA_ComboSequencer, Log, TEXT("Charge ended at level %u"), static_cast<uint32>(ChargeState.Level));
	ChargeNodeInfo.Reset();
	SetChargeState(FVA_ComboChargeState());

	if (Executor)
	{
		Executor->OnChargeEnded();
	}
}

void UVA_ComboComponent::UpdateChargeLevel(const UInputAction& Action)
{
	const UVA_GraphNodeInfo* NodeInfo = ChargeNodeInfo.Get();
	if (!NodeInfo)
	{
		return;
	}

	// The tag follows the rule a release would take now
	const double Hold = GetChargeClock() - ChargeStartTime;
	const int32 RuleIndex = ResolveChargeRule(*NodeInfo, &Action, Hold);

	FVA_ComboChargeState NewState;
	NewState.Action = &Action;
	NewState.Level = static_cast<uint8>(FMath::Min(VA_ComboComponentPrivate::GetChargeLevel(*NodeInfo, &Action, Hold), static_cast<int32>(MAX_uint8)));
	NewState.LevelTag = RuleIndex != INDEX_NONE ? NodeInfo->Transitions[RuleIndex].ChargeLevelTag : FGameplayTag();
	SetChargeState(NewState);

	NextChargeHoldTime = VA_ComboComponentPrivate::GetNextHoldTime(*NodeInfo, &Action, Hold);
	SetComponentTickEnabled(NextChargeHoldTime >= 0.f);
}

double UVA_ComboComponent::GetChargeClock() const
{
	// The server counts from arrival times on the clock of its step timing, the driver from its own presses
	if (GetOwnerRole() == ROLE_Authority)
	{
		return GetServerWorldTime();
	}

	const UWorld* World = GetWorld();
	return World ? World->GetTimeSeconds() : 0.0;
}

void UVA_ComboComponent::SetChargeState(const FVA_ComboChargeState& NewState)
{
	if (NewState == ChargeState)
	{
		return;
	}

	const FVA_ComboChargeState PreviousState = ChargeState;
	ChargeState = NewState;
	if (GetOwnerRole() == ROLE_Authority)
	{
		MARK_PROPERTY_DIRTY_FROM_NAME(UVA_ComboComponent, ChargeState, this);
		GetOwner()->ForceNetUpdate();
	}

	ApplyChargeState(PreviousState);
}

void UVA_ComboComponent::OnRep_ChargeState(const FVA_ComboChargeState& PreviousState)
{
	ApplyChargeState(PreviousState);
}

void UVA_ComboComponent::ApplyChargeState(const FVA_ComboChargeState& PreviousState)
{
	const bool bLevelTagChanged = PreviousState.LevelTag != ChargeState.LevelTag;
	if (bLevelTagChanged && PreviousState.LevelTag.IsValid())
	{
		RemoveLooseTag(PreviousState.LevelTag);
	}

	if (PreviousState.IsCharging() != ChargeState.IsCharging())
	{
		if (ChargeState.IsCharging())
		{
			AddLooseTag(VA_ComboSequencerTags::State_Charging);
		}
		else
		{
			RemoveLooseTag(VA_ComboSequencerTags::State_Charging);
		}
	}

	if (bLevelTagChanged && ChargeState.LevelTag.IsValid())
	{
		AddLooseTag(ChargeState.LevelTag);
	}

	OnChargeChanged.Broadcast(ChargeState);
}

void UVA_ComboComponent::SetPlaybackRep(UAnimMontage* Montage, float PlayRate, float ServerStartTime, float StartPosition, float BlendInTime)
{
	if (GetOwnerRole() != ROLE_Authority)
	{
		return;
	}

	PlaybackRep.Montage = Montage;
	PlaybackRep.PlayRate = PlayRate;
	PlaybackRep.ServerStartTime = ServerStartTime;
	PlaybackRep.StartPosition = StartPosition;
	PlaybackRep.BlendInTime = BlendInTime;
	++PlaybackRep.PlayId;
	MARK_PROPERTY_DIRTY_FROM_NAME(UVA_ComboComponent, PlaybackRep, this);

	// PreReplication updates it from here on
	PlaybackElapsed = 0.f;

	GetOwner()->ForceNetUpdate();
}

void UVA_ComboComponent::ClearPlaybackRep()
{
	if (GetOwnerRole() != ROLE_Authority || !PlaybackRep.Montage)
	{
		return;
	}

	PlaybackRep.Montage = nullptr;
	++PlaybackRep.PlayId;
	MARK_PROPERTY_DIRTY_FROM_NAME(UVA_ComboComponent, PlaybackRep, this);

	GetOwner()->ForceNetUpdate();
}

void UVA_ComboComponent::OnRep_PlaybackRep()
{
	VA_COMBO_SCOPE(OnRepPlaybackRep);

	// A montage in the owner's first replication on this client had played for PlaybackElapsed when the server sent it. A client runs the rep
	// notifies of an actor's first replication before PostNetInit begins the actor's play, in both replication systems
	// (UActorChannel::ProcessBunch, FReplicationReader::DispatchStateData). PostNetInit holds the actor's play back while the client's world
	// waits for the game state's ReplicatedHasBegunPlay (Actor.cpp:4693, GameStateBase.cpp:196), so PlaybackElapsed counts only for the first
	// rep notify, and a montage replicated during that wait starts from its start position. Any later montage goes out in the frame it starts on
	// the server (ForceNetUpdate) and starts from its start position, one trip behind the server, as the owner's replicated movement is.
	// Client estimates of server time are left out. The game state's server clock was up to 0.43 s off right after joining, and a frame longer
	// than MaxUndilatedFrameTime (0.4 s) on either side puts it seconds off (GameStateBase.cpp:176). UNetConnection::AvgLag right after a map
	// load includes the load, from the round trips of packets sent before it (NetConnection.cpp:3073).
	const AActor* Owner = GetOwner();
	const float Elapsed = !bPlaybackElapsedUsed && Owner && !Owner->HasActorBegunPlay() ? PlaybackElapsed : 0.f;
	bPlaybackElapsedUsed = true;

	const USkeletalMeshComponent* Mesh = OwnerCharacter ? OwnerCharacter->GetMesh() : nullptr;
	UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (!AnimInstance)
	{
		return;
	}

	UAnimMontage* Montage = PlaybackRep.Montage;
	if (!Montage)
	{
		UAnimMontage* PreviousMontage = SimulatedMontage.Get();
		if (PreviousMontage && AnimInstance->Montage_IsPlaying(PreviousMontage))
		{
			AnimInstance->Montage_Stop(PreviousMontage->GetDefaultBlendOutTime(), PreviousMontage);
		}
		SimulatedMontage.Reset();
		return;
	}

	// -1: the montage had stopped on the server
	if (Elapsed < 0.f)
	{
		SimulatedMontage.Reset();
		return;
	}

	// The montage starts where the server's was when the server sent it, along its section chain
	const float Position = UVA_GraphAsset::GetPlayedPosition(*Montage, PlaybackRep.StartPosition, Elapsed * PlaybackRep.PlayRate * Montage->RateScale);
	if (Position < 0.f)
	{
		SimulatedMontage.Reset();
		return;
	}

	// The montage it replaces blends out over the same time, as on the server
	FAlphaBlendArgs BlendIn(Montage->BlendIn);
	if (PlaybackRep.BlendInTime >= 0.f)
	{
		BlendIn.BlendTime = PlaybackRep.BlendInTime;
	}
	AnimInstance->Montage_PlayWithBlendIn(Montage, BlendIn, PlaybackRep.PlayRate, EMontagePlayReturnType::MontageLength, Position);
	SimulatedMontage = Montage;
}

// Input

APlayerController* UVA_ComboComponent::GetLocalPlayerController() const
{
	APlayerController* PlayerController = OwnerCharacter ? Cast<APlayerController>(OwnerCharacter->GetController()) : nullptr;
	return PlayerController && PlayerController->IsLocalController() ? PlayerController : nullptr;
}

void UVA_ComboComponent::HandleControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
	if (OldController && OldController != NewController)
	{
		StopGraph();

		// The old driver's events and claims do not count for the new one
		ClearEventChecks();
	}

	// After the stop, so an executor that rebinds to the new controller's systems never does so mid-run
	if (Executor)
	{
		Executor->OnControllerChanged();
	}

	RefreshInputBindings();
}

void UVA_ComboComponent::HandlePawnRestarted(APawn* Pawn)
{
	RefreshInputBindings();
}

void UVA_ComboComponent::RefreshInputBindings()
{
	RemoveInputBindings();

	APlayerController* PlayerController = GetLocalPlayerController();
	if (!PlayerController)
	{
		return;
	}

	UEnhancedInputComponent* InputComponent = Cast<UEnhancedInputComponent>(PlayerController->InputComponent);
	if (!InputComponent && PlayerController->InputComponent)
	{
		UE_LOG(LogVA_ComboSequencer, Warning, TEXT("%s: the player controller input component is not a UEnhancedInputComponent, combo input is off."),
			*GetNameSafe(GetOwner()));
	}

	UEnhancedInputLocalPlayerSubsystem* InputSubsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PlayerController->GetLocalPlayer());

	for (UVA_GraphAsset* ComboAsset : ComboAssets)
	{
		UInputMappingContext* MappingContext = ComboAsset->InputMappingContext;
		// A context the game already added stays the game's: it is not tracked, so RemoveInputBindings leaves it
		if (InputSubsystem && MappingContext && !InputSubsystem->HasMappingContext(MappingContext))
		{
			InputSubsystem->AddMappingContext(MappingContext, 0);
			AddedMappingContexts.Add(MappingContext);
		}

		const UInputAction* ActivationAction = ComboAsset->ActivationInput;
		if (InputComponent && ActivationAction && !ActivationActions.Contains(ActivationAction))
		{
			ActivationActions.Add(ActivationAction);
			InputBindingHandles.Add(
				InputComponent->BindAction(ActivationAction, ETriggerEvent::Triggered, this, &UVA_ComboComponent::HandleActivationInput).GetHandle());
		}
	}

	// Bound outside a run, so the press that starts a graph is heard. Enhanced Input calls Started before Triggered, which starts the graph.
	for (const UInputAction* ChargedAction : ChargedActions)
	{
		for (const ETriggerEvent TriggerEvent : {ETriggerEvent::Started, ETriggerEvent::Completed, ETriggerEvent::Canceled})
		{
			if (InputComponent)
			{
				InputBindingHandles.Add(InputComponent->BindAction(ChargedAction, TriggerEvent, this, &UVA_ComboComponent::HandleChargeInput).GetHandle());
			}
		}
	}

	BoundInputComponent = InputComponent;
	BoundInputSubsystem = InputSubsystem;
}

void UVA_ComboComponent::RemoveInputBindings()
{
	if (UEnhancedInputComponent* InputComponent = BoundInputComponent.Get())
	{
		for (const uint32 Handle : InputBindingHandles)
		{
			InputComponent->RemoveBindingByHandle(Handle);
		}
	}

	if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = BoundInputSubsystem.Get())
	{
		for (const UInputMappingContext* MappingContext : AddedMappingContexts)
		{
			if (MappingContext)
			{
				InputSubsystem->RemoveMappingContext(MappingContext);
			}
		}
	}

	InputBindingHandles.Reset();
	ActivationActions.Reset();
	HeldChargeAction = nullptr;
	AddedMappingContexts.Reset();
	BoundInputComponent.Reset();
	BoundInputSubsystem.Reset();
}

void UVA_ComboComponent::BindTransitionListeners(const UVA_GraphAsset& Asset)
{
	RemoveTransitionListeners();

	const APlayerController* PlayerController = GetLocalPlayerController();
	UEnhancedInputComponent* InputComponent = PlayerController ? Cast<UEnhancedInputComponent>(PlayerController->InputComponent) : nullptr;
	if (!InputComponent)
	{
		return;
	}

	for (const FVA_GraphNode& Node : Asset.Nodes)
	{
		const UVA_GraphNodeInfo* NodeInfo = Node.NodeType == EVA_GraphNodeType::ComboNode ? Cast<UVA_GraphNodeInfo>(Node.NodeInfo) : nullptr;
		if (!NodeInfo)
		{
			continue;
		}

		for (const FVA_NodeTransitionRule& Rule : NodeInfo->Transitions)
		{
			const UInputAction* Action = Rule.InputAction;
			const uint8 TriggerEvent = static_cast<uint8>(Rule.TriggerEvent);
			if (!Action
				|| TransitionBindings.ContainsByPredicate(
					[Action, TriggerEvent](const FTransitionBinding& Binding) { return Binding.Action == Action && Binding.TriggerEvent == TriggerEvent; }))
			{
				continue;
			}

			FTransitionBinding& Binding = TransitionBindings.AddDefaulted_GetRef();
			Binding.Action = Action;
			Binding.TriggerEvent = TriggerEvent;
			Binding.Handle = InputComponent->BindAction(Action, Rule.TriggerEvent, this, &UVA_ComboComponent::HandleTransitionInput).GetHandle();
		}
	}

	ListenerInputComponent = InputComponent;
}

void UVA_ComboComponent::RemoveTransitionListeners()
{
	if (UEnhancedInputComponent* InputComponent = ListenerInputComponent.Get())
	{
		for (const FTransitionBinding& Binding : TransitionBindings)
		{
			InputComponent->RemoveBindingByHandle(Binding.Handle);
		}
	}

	TransitionBindings.Reset();
	ListenerInputComponent.Reset();
}

void UVA_ComboComponent::HandleActivationInput(const FInputActionInstance& Instance)
{
	VA_COMBO_SCOPE(Input);

	const UInputAction* SourceAction = Instance.GetSourceAction();
	for (int32 AssetIndex = 0; AssetIndex < ComboAssets.Num(); ++AssetIndex)
	{
		UVA_GraphAsset* ComboAsset = ComboAssets[AssetIndex];
		if (ComboAsset->ActivationInput == SourceAction && StartGraph(ComboAsset))
		{
			break;
		}
	}
}

void UVA_ComboComponent::HandleTransitionInput(const FInputActionInstance& Instance)
{
	VA_COMBO_SCOPE(Input);

	const UVA_GraphNodeInfo* NodeInfo = GetCurrentNodeInfo();
	if (!NodeInfo)
	{
		return;
	}

	// An action with hold times on this node resolves at its release, through HandleChargeInput
	const UInputAction* SourceAction = Instance.GetSourceAction();
	if (VA_ComboComponentPrivate::IsChargedAction(*NodeInfo, SourceAction))
	{
		return;
	}

	const ETriggerEvent TriggerEvent = Instance.GetTriggerEvent();
	if (NodeInfo->Transitions.ContainsByPredicate(
			[SourceAction, TriggerEvent](const FVA_NodeTransitionRule& Rule) { return Rule.InputAction == SourceAction && Rule.TriggerEvent == TriggerEvent; }))
	{
		PendingTrigger = FPendingTrigger();
		PendingTrigger.Action = SourceAction;
		PendingTrigger.Time = GetChargeClock();
		PendingTrigger.TriggerEvent = static_cast<uint8>(TriggerEvent);
		PendingTrigger.Input = SampleInputState();
		ApplyPendingTransition();
	}
}

void UVA_ComboComponent::HandleChargeInput(const FInputActionInstance& Instance)
{
	VA_COMBO_SCOPE(Input);

	// The server measures holds from these, whether or not the press counts for a node here
	const UInputAction* Action = Instance.GetSourceAction();
	const bool bPressed = Instance.GetTriggerEvent() == ETriggerEvent::Started;
	if (GetOwnerRole() != ROLE_Authority)
	{
		Server_ChargeInput(Action, bPressed);
	}

	if (bPressed)
	{
		HeldChargeAction = Action;
		HeldChargePressTime = GetChargeClock();
		TryStartDriverCharge();
		return;
	}

	// Completed or Canceled
	if (HeldChargeAction == Action)
	{
		HeldChargeAction = nullptr;
	}

	if (ChargeState.Action == Action)
	{
		ResolveDriverCharge(false);
	}
}
