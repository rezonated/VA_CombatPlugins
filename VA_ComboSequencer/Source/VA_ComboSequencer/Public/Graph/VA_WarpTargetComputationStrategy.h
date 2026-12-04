// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "VA_WarpTargetComputationStrategy.generated.h"

UENUM(BlueprintType)
enum class EVA_WarpTargetComputationMode : uint8
{
	TowardsTarget UMETA(DisplayName = "TowardsTarget"),
	TargetRelativeOffsetAtAngle UMETA(DisplayName = "TargetRelativeOffsetAtAngle")
};

USTRUCT(BlueprintType)
struct VA_COMBOSEQUENCER_API FVA_WarpTargetComputationStrategy
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Warp")
	EVA_WarpTargetComputationMode Strategy = EVA_WarpTargetComputationMode::TowardsTarget;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Warp")
	float OffsetFromTarget = 100.0f;

	UPROPERTY(
		EditAnywhere, BlueprintReadWrite, Category = "Warp", meta = (EditCondition = "Strategy == EVA_WarpTargetComputationMode::TargetRelativeOffsetAtAngle"))
	float TargetRelativeYawAngle = 0.0f;
};
