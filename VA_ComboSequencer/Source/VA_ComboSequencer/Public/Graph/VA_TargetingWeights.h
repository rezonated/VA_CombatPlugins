// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "VA_TargetingWeights.generated.h"

UENUM(BlueprintType)
enum class EVA_TargetSelectionStrategy : uint8
{
	Weights,
	Attacker,
	Ground
};

USTRUCT(BlueprintType)
struct VA_COMBOSEQUENCER_API FVA_TargetingWeights
{
	GENERATED_BODY()

	// Weights scores candidates, Attacker picks from the actors currently attacking the owner, Ground warps to the floor below
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Targeting")
	EVA_TargetSelectionStrategy Strategy = EVA_TargetSelectionStrategy::Weights;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Targeting", meta = (EditCondition = "Strategy == EVA_TargetSelectionStrategy::Weights"))
	float DistanceWeight = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Targeting", meta = (EditCondition = "Strategy == EVA_TargetSelectionStrategy::Weights"))
	float ScreenCenterWeight = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Targeting", meta = (EditCondition = "Strategy == EVA_TargetSelectionStrategy::Weights"))
	float FacingWeight = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Targeting", meta = (EditCondition = "Strategy == EVA_TargetSelectionStrategy::Weights"))
	float MovementIntentionWeight = 1.0f;

	// Constant bonus when the candidate is the current target
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Targeting", meta = (EditCondition = "Strategy == EVA_TargetSelectionStrategy::Weights"))
	float LastTargetBonus = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Targeting", meta = (EditCondition = "Strategy == EVA_TargetSelectionStrategy::Weights"))
	float MaxTargetDistance = 1500.0f;

	// The warp location is clamped to this distance from the owner, also on the server
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Targeting")
	float WarpMaxDistance = 400.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Targeting", meta = (EditCondition = "Strategy == EVA_TargetSelectionStrategy::Weights"))
	float MinAimDot = 0.f;
};
