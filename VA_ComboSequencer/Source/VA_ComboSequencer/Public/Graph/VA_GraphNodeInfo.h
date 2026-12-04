// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "Graph/VA_GraphNodeInfoBase.h"
#include "Graph/VA_NodeTransitionRule.h"
#include "Graph/VA_TargetingWeights.h"
#include "Graph/VA_WarpTargetComputationStrategy.h"
#include "VA_GraphNodeInfo.generated.h"

class UAnimMontage;
class UVA_ComboNodeExecutionSettings;
class UVA_ComboPayload;

UCLASS(BlueprintType)
class VA_COMBOSEQUENCER_API UVA_GraphNodeInfo : public UVA_GraphNodeInfoBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Transitions")
	TArray<FVA_NodeTransitionRule> Transitions;

	UPROPERTY(EditAnywhere, Category = "Animation")
	TObjectPtr<UAnimMontage> Montage = nullptr;

	UPROPERTY(EditAnywhere, Category = "Animation")
	float Speed = 1.f;

	// A press of a charged input counts for this node's charge levels when it comes while the node plays, or at most this many seconds before
	// the node started. The default covers the press that started the node. The server applies the same rule to the press's arrival.
	UPROPERTY(EditAnywhere, Category = "Transitions", meta = (ClampMin = "0", Units = "s"))
	float ChargePressLead = 0.2f;

	// How long a press for this node's rules stays buffered. When the window opens and when the node ends, a press older than this many seconds
	// is dropped, so an early press does not carry into the window. -1 keeps every press until the node ends. Charged presses use ChargePressLead,
	// and gameplay events have no limit.
	UPROPERTY(EditAnywhere, Category = "Transitions", meta = (ClampMin = "-1", Units = "s"))
	float InputBufferTime = -1.f;

	// The node only starts while the owner is in one of these movement modes. Empty allows every mode.
	UPROPERTY(EditAnywhere, Category = "Movement")
	TArray<TEnumAsByte<EMovementMode>> MovementModeFilter;

	UPROPERTY(EditAnywhere, Category = "Movement")
	TEnumAsByte<EMovementMode> MovementMode = EMovementMode::MOVE_Walking;

	// Applied when the node ends and the owner is not walking
	UPROPERTY(EditAnywhere, Category = "Movement")
	TEnumAsByte<EMovementMode> MovementModeOnEnd = EMovementMode::MOVE_Falling;

	UPROPERTY(EditAnywhere, Category = "Collision")
	TArray<TEnumAsByte<ECollisionChannel>> CollisionChannelsToIgnore;

	UPROPERTY(EditAnywhere, Category = "Collision")
	TArray<TEnumAsByte<ECollisionChannel>> TargetCollisionChannelsToIgnore;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Warping")
	FVA_TargetingWeights TargetSelectionWeights;

	// How the motion warp target location is computed for this combo node
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Warping")
	FVA_WarpTargetComputationStrategy WarpTargetComputation;

	// Whether the target was already selected or gets selected for this node, the node fails without one
	UPROPERTY(EditAnywhere, Category = "Target")
	bool bRequiresTarget = false;

	// Executor-specific settings. The class comes from the active executor, for example ability settings from the GAS bridge.
	UPROPERTY(EditAnywhere, Instanced, Category = "Execution")
	TObjectPtr<UVA_ComboNodeExecutionSettings> ExecutionSettings = nullptr;

	// Run when the node starts, on the machines each payload's NetMode names. An entry whose class comes from a disabled plugin loads as null and
	// is skipped.
	UPROPERTY(EditAnywhere, Instanced, Category = "Payloads")
	TArray<TObjectPtr<UVA_ComboPayload>> Payloads;
};
