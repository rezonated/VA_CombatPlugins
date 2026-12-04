// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "VA_ComboChargeState.generated.h"

class UInputAction;

// The owner's charge of an input action with hold times, from its counting press to its resolve or cancel. The owning client predicts it, and
// the server replicates it to every other machine.
USTRUCT(BlueprintType)
struct VA_COMBOSEQUENCER_API FVA_ComboChargeState
{
	GENERATED_BODY()

	// The charged action, null while not charging
	UPROPERTY(BlueprintReadOnly, Category = "Combo|Charge")
	TObjectPtr<const UInputAction> Action = nullptr;

	// ChargeLevelTag of the rule a release would take now, if that rule has one
	UPROPERTY(BlueprintReadOnly, Category = "Combo|Charge")
	FGameplayTag LevelTag;

	// Number of hold times reached, 0 below the lowest
	UPROPERTY(BlueprintReadOnly, Category = "Combo|Charge")
	uint8 Level = 0;

	bool IsCharging() const { return Action != nullptr; }

	bool operator==(const FVA_ComboChargeState& Other) const { return Action == Other.Action && LevelTag == Other.LevelTag && Level == Other.Level; }
};
