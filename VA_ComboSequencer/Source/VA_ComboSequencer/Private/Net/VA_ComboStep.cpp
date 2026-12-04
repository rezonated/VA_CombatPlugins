// Copyright (c) 2026 Vanan Andreas.

#include "Net/VA_ComboStep.h"

#include "Engine/NetSerialization.h"

namespace VA_ComboStepPrivate
{
	void SerializePackedValue(FArchive& Ar, uint32& Value, uint32 SmallBits, uint32 LargeBits)
	{
		uint8 bSmall = Value < (1U << SmallBits) ? 1 : 0;
		Ar.SerializeBits(&bSmall, 1);
		Ar.SerializeBits(&Value, bSmall ? SmallBits : LargeBits);
	}
} // namespace VA_ComboStepPrivate

bool FVA_ComboStepData::IsValidData() const
{
	if (PreviousNodeIndex < INDEX_NONE || CurrentNodeIndex < INDEX_NONE || TransitionIndex < INDEX_NONE)
	{
		return false;
	}

	if (PreviousNodeIndex > MaxNodeIndex || CurrentNodeIndex > MaxNodeIndex)
	{
		return false;
	}

	if ((Flags & ~KnownFlagsMask) != 0 || !Input.IsValidData())
	{
		return false;
	}

	return !HasWarp() || !WarpLocation.ContainsNaN();
}

bool FVA_ComboStepData::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	uint32 PreviousValue = 0;
	uint32 CurrentValue = 0;
	uint32 TransitionValue = 0;
	uint8 StepIdValue = 0;
	uint8 HasWarpValue = 0;
	uint16 YawValue = 0;
	FVector Location = FVector::ZeroVector;
	uint8 DirectionsValue = 0;
	uint8 ModifiersValue = 0;

	if (Ar.IsSaving())
	{
		PreviousValue = static_cast<uint32>(FMath::Clamp<int32>(PreviousNodeIndex, INDEX_NONE, MaxNodeIndex) + 1);
		CurrentValue = static_cast<uint32>(FMath::Clamp<int32>(CurrentNodeIndex, INDEX_NONE, MaxNodeIndex) + 1);
		TransitionValue = static_cast<uint32>(FMath::Clamp<int32>(TransitionIndex, INDEX_NONE, MaxTransitionIndex) + 1);
		StepIdValue = StepId;
		HasWarpValue = HasWarp() ? 1 : 0;
		YawValue = WarpYaw;
		Location = WarpLocation;
		DirectionsValue = Input.Directions & FVA_ComboInputState::DirectionsMask;
		ModifiersValue = Input.HeldModifiers;
	}

	VA_ComboStepPrivate::SerializePackedValue(Ar, PreviousValue, SmallNodeIndexBits, LargeNodeIndexBits);
	VA_ComboStepPrivate::SerializePackedValue(Ar, CurrentValue, SmallNodeIndexBits, LargeNodeIndexBits);
	VA_ComboStepPrivate::SerializePackedValue(Ar, TransitionValue, SmallTransitionIndexBits, LargeTransitionIndexBits);
	Ar.SerializeBits(&StepIdValue, 8);
	Ar.SerializeBits(&HasWarpValue, 1);

	bOutSuccess = true;
	if (HasWarpValue)
	{
		Ar.SerializeBits(&YawValue, 16);
		bOutSuccess &= SerializePackedVector<1, 20>(Location, Ar);
	}

	uint8 bHasDirections = DirectionsValue != 0 ? 1 : 0;
	Ar.SerializeBits(&bHasDirections, 1);
	if (bHasDirections)
	{
		Ar.SerializeBits(&DirectionsValue, 2 * FVA_ComboInputState::DirectionBits);
	}

	uint8 bHasModifiers = ModifiersValue != 0 ? 1 : 0;
	Ar.SerializeBits(&bHasModifiers, 1);
	if (bHasModifiers)
	{
		Ar.SerializeBits(&ModifiersValue, 8);
	}

	if (Ar.IsLoading())
	{
		PreviousNodeIndex = static_cast<int16>(static_cast<int32>(PreviousValue) - 1);
		CurrentNodeIndex = static_cast<int16>(static_cast<int32>(CurrentValue) - 1);
		TransitionIndex = static_cast<int8>(FMath::Min<int32>(static_cast<int32>(TransitionValue), MaxTransitionIndex + 1) - 1);
		StepId = StepIdValue;
		Flags = HasWarpValue ? Flag_HasWarp : 0;
		WarpYaw = HasWarpValue ? YawValue : 0;
		WarpLocation = HasWarpValue ? Location : FVector::ZeroVector;
		Input.Directions = bHasDirections ? DirectionsValue : 0;
		Input.HeldModifiers = bHasModifiers ? ModifiersValue : 0;

		if (TransitionValue > static_cast<uint32>(MaxTransitionIndex + 1) || Ar.IsError())
		{
			bOutSuccess = false;
		}
	}

	return true;
}
