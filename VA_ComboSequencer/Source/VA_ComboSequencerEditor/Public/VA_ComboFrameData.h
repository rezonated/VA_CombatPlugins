// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"

struct FVA_GraphValidationInput;

// A row of the combo editor's Frame Data tab: a combo node, then one row per rule of the node. Times are play seconds from the montage start at the
// node Speed and the montage RateScale, except StartPosition, a montage time. A time below 0 is unset.
struct FVA_ComboFrameDataRow
{
	FGuid NodeGuid;
	int32 NodeIndex = INDEX_NONE;

	// INDEX_NONE on the node's row
	int32 RuleIndex = INDEX_NONE;

	// The node's name, or the rule's number, trigger and target: "1. VA_TestAttack to B"
	FText Name;

	// Node rows: the montage name, with the play rate when it is not 1
	FText Montage;
	float Length = -1.f;
	float BlendOutStart = -1.f;
	TArray<FVector2f, TInlineAllocator<2>> Windows;

	// Node rows: the hit windows (FVA_ComboHitWindows), when the attack can hit
	TArray<FVector2f, TInlineAllocator<2>> Active;

	// The node's InputBufferTime. -1 keeps a press until the node ends.
	float BufferTime = -1.f;

	// Rule rows. EventTime is when the montage raises the rule's gameplay event, unset when it does not. EarliestLeave is the time the server
	// checks a step against.
	bool bHasEvent = false;
	float EventTime = -1.f;
	float EarliestLeave = -1.f;
	float HoldTime = 0.f;

	// Rule rows. The section the rule starts the node it enters at, and that section's start in the node's montage, unset when the montage does
	// not have it. BlendInTime is the rule's blend-in time, unset for the montage's own Blend In.
	FName StartSection;
	float StartPosition = -1.f;
	float BlendInTime = -1.f;
};

// The Frame Data tab's columns, in display order
enum class EVA_ComboFrameDataColumn : uint8
{
	Name,
	Montage,
	Length,
	Active,
	Window,
	BlendOut,
	Buffer,
	Event,
	Leave,
	Hold,
	Start,
	BlendIn,
	Num
};

namespace VA_ComboFrameData
{
	// Replaces OutRows with the rows of the input's combo nodes, in node order
	VA_COMBOSEQUENCEREDITOR_API void MakeRows(const FVA_GraphValidationInput& Input, TArray<TSharedPtr<FVA_ComboFrameDataRow>>& OutRows);

	// Seconds as frames at FrameRate frames per second, rounded to the nearest frame
	VA_COMBOSEQUENCEREDITOR_API int32 ToFrames(float Seconds, int32 FrameRate);

	// "0.433 s (26 f)"
	VA_COMBOSEQUENCEREDITOR_API FText FormatTime(float Seconds, int32 FrameRate);

	// The text a cell shows, empty where the column does not apply to the row
	VA_COMBOSEQUENCEREDITOR_API FText GetCellText(const FVA_ComboFrameDataRow& Row, EVA_ComboFrameDataColumn Column, int32 FrameRate);
} // namespace VA_ComboFrameData
