// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "ActorComponents/VA_ComboComponent.h"
#include "GameplayTagContainer.h"
#include "Templates/SubclassOf.h"
#include "UObject/Object.h"
#include "VA_ComboExecutor.generated.h"

class UVA_ComboNodeExecutionSettings;
class UVA_GraphAsset;
class UVA_GraphNodeInfo;
struct FVA_ComboStep;

enum class EVA_NodeExecuteResult : uint8
{
	Started,
	Failed,
	CompletedImmediately
};

// Runs combo nodes for a UVA_ComboComponent. At BeginPlay the component creates the highest-priority non-abstract subclass whose CanExecuteFor
// accepts it and keeps it. Server and clients select independently, so CanExecuteFor must not depend on state that replicates late.
// A started node reports its end through UVA_ComboComponent::HandleNodeFinished with the step id it was started with.
UCLASS(Abstract, Within = VA_ComboComponent)
class VA_COMBOSEQUENCER_API UVA_ComboExecutor : public UObject
{
	GENERATED_BODY()

public:
	virtual int32 GetPriority() const { return 0; }
	virtual bool CanExecuteFor(const UVA_ComboComponent& Component) const { return true; }
	virtual TSubclassOf<UVA_ComboNodeExecutionSettings> GetNodeSettingsClass() const { return nullptr; }

	virtual void Initialize() {}
	virtual void Deinitialize() {}

	virtual void OnComboAssetAdded(UVA_GraphAsset& Asset) {}
	virtual void OnComboAssetRemoved(UVA_GraphAsset& Asset) {}

	// The component's condition tags changed. An executor whose tag system reports changes the component cannot see follows the new tags.
	virtual void OnConditionTagsChanged() {}

	virtual void OnGraphStarted(const UVA_GraphAsset& Asset) {}

	// The run followed a link to another graph. Asset is the running graph from now on, until the next link or OnGraphStopped.
	virtual void OnGraphLinked(const UVA_GraphAsset& Asset) {}

	virtual void OnGraphStopped() {}

	// The owner's controller changed. When the pawn had a controller before, the component stopped its graph first.
	virtual void OnControllerChanged() {}

	virtual EVA_NodeExecuteResult ExecuteNode(const FVA_ComboStep& Step) PURE_VIRTUAL(UVA_ComboExecutor::ExecuteNode, return EVA_NodeExecuteResult::Failed;);

	// Stops the running node, if any, and reports it as interrupted. The node's montage blends out over BlendOutTime seconds, the blend-in time of
	// the rule the combo interrupts the node for, or over its own blend-out time when negative.
	virtual void InterruptNode(float BlendOutTime) {}

	// False means the component sends Server_ExecuteStep for steps driven by a remote client
	virtual bool HandlesStepTransport() const { return false; }

	// False means the component replicates FVA_ComboPlaybackRep to simulated proxies
	virtual bool ReplicatesSimulatedPlayback() const { return false; }

	// False means the component runs the node payloads after ExecuteNode on the driver and after PlayRemoteStep on the server. An executor that
	// returns true calls UVA_ComboComponent::RunNodePayloads itself, for example inside a GAS prediction window.
	virtual bool HandlesNodePayloads() const { return false; }

	// Server playback of a validated step driven by a remote client
	virtual void PlayRemoteStep(const FVA_ComboStep& Step) {}

	virtual void OnComboEvent(FGameplayTag EventTag) {}
	virtual void OnLooseTagChanged(FGameplayTag Tag, int32 NewCount) {}

	// The owner's charge on NodeInfo started or ended on the driver or on the server. Simulated proxies only get the replicated charge state.
	virtual void OnChargeStarted(const UVA_GraphNodeInfo& NodeInfo) {}
	virtual void OnChargeEnded() {}

	UVA_ComboComponent* GetComponent() const { return GetOuterUVA_ComboComponent(); }
};
