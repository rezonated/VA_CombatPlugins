// Copyright (c) 2026 Vanan Andreas.

#include "Graph/VA_ComboInputConditions.h"

#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_NodeTransitionRule.h"

EVA_ComboInputDirection FVA_ComboInputState::GetDirection(EVA_ComboDirectionSpace Space) const
{
	const uint32 Shift = Space == EVA_ComboDirectionSpace::Target ? DirectionBits : 0;
	const uint8 Value = (Directions >> Shift) & ((1 << DirectionBits) - 1);
	return static_cast<EVA_ComboInputDirection>(Value + 1);
}

void FVA_ComboInputState::SetDirections(EVA_ComboInputDirection Camera, EVA_ComboInputDirection Target)
{
	// Any has no sampled meaning, so it reads as Neutral
	const auto ToValue = [](EVA_ComboInputDirection Direction)
	{
		return Direction == EVA_ComboInputDirection::Any ? 0 : static_cast<uint8>(Direction) - 1;
	};
	Directions = static_cast<uint8>(ToValue(Camera) | (ToValue(Target) << DirectionBits));
}

bool FVA_ComboInputState::IsValidData() const
{
	constexpr uint8 MaxValue = static_cast<uint8>(EVA_ComboInputDirection::Right) - 1;
	constexpr uint8 ValueMask = (1 << DirectionBits) - 1;
	return (Directions & ~DirectionsMask) == 0 && (Directions & ValueMask) <= MaxValue && ((Directions >> DirectionBits) & ValueMask) <= MaxValue;
}

EVA_ComboInputDirection VA_ComboInputConditions::Classify(const FVector& MoveInput, double ReferenceYaw)
{
	const FVector2D Horizontal(MoveInput.X, MoveInput.Y);
	if (Horizontal.SizeSquared() < FMath::Square(MinMoveInput))
	{
		return EVA_ComboInputDirection::Neutral;
	}

	// Yaw grows toward +Y, which is to the right of +X seen from above
	const double Delta = FRotator::NormalizeAxis(FMath::RadiansToDegrees(FMath::Atan2(Horizontal.Y, Horizontal.X)) - ReferenceYaw);
	if (FMath::Abs(Delta) <= 45.0)
	{
		return EVA_ComboInputDirection::Forward;
	}
	if (FMath::Abs(Delta) >= 135.0)
	{
		return EVA_ComboInputDirection::Back;
	}
	return Delta > 0.0 ? EVA_ComboInputDirection::Right : EVA_ComboInputDirection::Left;
}

bool VA_ComboInputConditions::HasInputConditions(const FVA_NodeTransitionRule& Rule)
{
	return Rule.Direction != EVA_ComboInputDirection::Any || Rule.ModifierAction != nullptr;
}

bool VA_ComboInputConditions::Passes(const FVA_NodeTransitionRule& Rule, const UVA_GraphAsset* Asset, const FVA_ComboInputState& Input)
{
	if (Rule.Direction != EVA_ComboInputDirection::Any && Input.GetDirection(Rule.DirectionSpace) != Rule.Direction)
	{
		return false;
	}

	if (!Rule.ModifierAction)
	{
		return true;
	}

	const int32 Bit = Asset ? Asset->GetModifierIndex(Rule.ModifierAction) : INDEX_NONE;
	return Bit != INDEX_NONE && (Input.HeldModifiers & (1 << Bit)) != 0;
}
