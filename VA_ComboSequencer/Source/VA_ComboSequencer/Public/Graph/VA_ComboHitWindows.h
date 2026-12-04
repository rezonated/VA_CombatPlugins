// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"

class UAnimMontage;

// A part of a montage in which a hit detection plugin detects hits, in montage seconds
struct FVA_ComboHitWindow
{
	float StartTime = 0.f;
	float EndTime = 0.f;

	// The combo event the window raises on its first hit, invalid for none
	FGameplayTag EventTag;
};

// The hit windows of montages, from the plugin that detects hits. VA_ComboSequencerTracer binds GetHitWindows to its VA Trace Window notify
// states, so graph validation and the frame data table show them while the core does not depend on a hit detection plugin.
struct VA_COMBOSEQUENCER_API FVA_ComboHitWindows
{
	DECLARE_DELEGATE_TwoParams(FGetHitWindows, const UAnimMontage& /*Montage*/, TArray<FVA_ComboHitWindow>& /*OutWindows*/);

	// Adds the montage's hit windows to OutWindows. Unbound while no hit detection plugin is loaded.
	static FGetHitWindows GetHitWindows;

	// The montage's hit windows by start time. Empty for a null montage or while GetHitWindows is unbound. OutWindows is reset first.
	static void Get(const UAnimMontage* Montage, TArray<FVA_ComboHitWindow>& OutWindows);
};
