// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "VA_ComboInputConditions.generated.h"

class UVA_GraphAsset;
struct FVA_NodeTransitionRule;

// The movement input direction a transition rule requires, relative to its DirectionSpace
UENUM(BlueprintType)
enum class EVA_ComboInputDirection : uint8
{
	// No direction condition
	Any,
	// No movement input
	Neutral,
	Forward,
	Back,
	Left,
	Right
};

// What a rule's direction is relative to
UENUM(BlueprintType)
enum class EVA_ComboDirectionSpace : uint8
{
	// The controller's control rotation, which a third-person camera follows
	Camera,
	// The direction from the owner to its current target. Without a target it is the camera.
	Target
};

// The movement input direction and the held modifier actions a combo decision saw. The driver samples them when the trigger comes, the step
// carries them, and the server checks the rules against the step's copy.
USTRUCT()
struct VA_COMBOSEQUENCER_API FVA_ComboInputState
{
	GENERATED_BODY()

	static constexpr uint32 DirectionBits = 3;
	static constexpr uint8 DirectionsMask = (1 << (2 * DirectionBits)) - 1;

	// The direction relative to the camera in bits 0 to 2 and relative to the target in bits 3 to 5, each EVA_ComboInputDirection minus 1, so 0
	// is Neutral in both
	UPROPERTY()
	uint8 Directions = 0;

	// Bit i is set when the graph asset's i-th modifier action (UVA_GraphAsset::GetModifierActions) is held
	UPROPERTY()
	uint8 HeldModifiers = 0;

	EVA_ComboInputDirection GetDirection(EVA_ComboDirectionSpace Space) const;
	void SetDirections(EVA_ComboInputDirection Camera, EVA_ComboInputDirection Target);

	// False for a direction value above Right or a bit above the two directions
	bool IsValidData() const;

	bool operator==(const FVA_ComboInputState& Other) const = default;
};

namespace VA_ComboInputConditions
{
	// Movement input shorter than this reads as Neutral. Keyboard input has length 1, a stick its push.
	inline constexpr double MinMoveInput = 0.25;

	// The direction of MoveInput's horizontal part relative to ReferenceYaw in degrees: Forward within 45 degrees of the reference, Back within 45
	// degrees of its opposite, otherwise Left or Right
	VA_COMBOSEQUENCER_API EVA_ComboInputDirection Classify(const FVector& MoveInput, double ReferenceYaw);

	// True when the rule has a direction or a modifier condition
	VA_COMBOSEQUENCER_API bool HasInputConditions(const FVA_NodeTransitionRule& Rule);

	// True when Input meets the rule's Direction and ModifierAction. Asset gives the modifier's bit. Without an asset a modifier is never held.
	VA_COMBOSEQUENCER_API bool Passes(const FVA_NodeTransitionRule& Rule, const UVA_GraphAsset* Asset, const FVA_ComboInputState& Input);
} // namespace VA_ComboInputConditions
