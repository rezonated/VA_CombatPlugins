// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Graph/VA_ComboInputConditions.h"
#include "UObject/Class.h"
#include "VA_ComboStep.generated.h"

class AActor;
class UAnimMontage;
class UPackageMap;
class UVA_GraphAsset;

// Packed payload of one executed combo node. Legacy replication uses NetSerialize, Iris uses FVA_ComboStepDataNetSerializer.
// Both write node indices as Index + 1 in 1 + 5 or 1 + 15 bits, the transition index as Index + 1 in 1 + 3 or 1 + 8 bits, 8 bits of step id
// and 1 bit per known flag. Yaw and location follow only when the warp flag is set. The location is a whole-number packed vector in both,
// written by SerializePackedVector for legacy and by FVectorNetQuantizeNetSerializer for Iris. Last come the input directions in 1 + 6 bits
// and the held modifiers in 1 + 8 bits, each with only its first bit when it is 0.
USTRUCT()
struct VA_COMBOSEQUENCER_API FVA_ComboStepData
{
	GENERATED_BODY()

	enum EFlags : uint8
	{
		Flag_HasWarp = 1 << 0,
		KnownFlagsMask = Flag_HasWarp
	};

	static constexpr uint32 SmallNodeIndexBits = 5;
	static constexpr uint32 LargeNodeIndexBits = 15;
	static constexpr uint32 SmallTransitionIndexBits = 3;
	static constexpr uint32 LargeTransitionIndexBits = 8;

	static constexpr int32 MaxNodeIndex = (1 << LargeNodeIndexBits) - 2;
	static constexpr int32 MaxTransitionIndex = 127;

	UPROPERTY()
	FVector WarpLocation = FVector::ZeroVector;

	UPROPERTY()
	int16 PreviousNodeIndex = INDEX_NONE;

	UPROPERTY()
	int16 CurrentNodeIndex = INDEX_NONE;

	// FRotator::CompressAxisToShort of the warp yaw
	UPROPERTY()
	uint16 WarpYaw = 0;

	UPROPERTY()
	int8 TransitionIndex = INDEX_NONE;

	UPROPERTY()
	uint8 StepId = 0;

	UPROPERTY()
	uint8 Flags = 0;

	// The input the driver's decision saw, for the server's rule checks. 0 when the asset has no direction or modifier conditions.
	UPROPERTY()
	FVA_ComboInputState Input;

	bool HasWarp() const { return (Flags & Flag_HasWarp) != 0; }

	// Rejects indices below INDEX_NONE or above the encodable range, unknown flag bits, NaN warp locations and invalid input directions
	bool IsValidData() const;

	bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess);
};

template <> struct TStructOpsTypeTraits<FVA_ComboStepData> : public TStructOpsTypeTraitsBase2<FVA_ComboStepData>
{
	enum
	{
		WithNetSerializer = true
	};
};

// One executed combo node as sent from the driving client to the server. The object references replicate as plain members.
USTRUCT()
struct VA_COMBOSEQUENCER_API FVA_ComboStep
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UVA_GraphAsset> GraphAsset = nullptr;

	// The asset the step left when it entered its node through a link to another graph, nullptr otherwise. PreviousNodeIndex and TransitionIndex
	// then name the combo node and rule taken in this asset, or its Start and 0 when the run started there.
	UPROPERTY()
	TObjectPtr<UVA_GraphAsset> OriginGraphAsset = nullptr;

	UPROPERTY()
	TObjectPtr<AActor> Target = nullptr;

	UPROPERTY()
	FVA_ComboStepData Data;

	// The asset PreviousNodeIndex and TransitionIndex belong to
	UVA_GraphAsset* GetOriginAsset() const { return OriginGraphAsset ? OriginGraphAsset.Get() : GraphAsset.Get(); }
};

// Montage playback replicated to simulated proxies
USTRUCT()
struct VA_COMBOSEQUENCER_API FVA_ComboPlaybackRep
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UAnimMontage> Montage = nullptr;

	UPROPERTY()
	float PlayRate = 1.f;

	// Server world time when the montage started. Only the server uses it, for UVA_ComboComponent's PlaybackElapsed.
	UPROPERTY(NotReplicated)
	float ServerStartTime = 0.f;

	// The montage position it started at: the start of the section its entry rule names
	UPROPERTY()
	float StartPosition = 0.f;

	// The entry rule's blend-in time, -1 for the montage's own Blend In
	UPROPERTY()
	float BlendInTime = -1.f;

	// Changes on every new playback so the same montage can restart
	UPROPERTY()
	uint8 PlayId = 0;
};
