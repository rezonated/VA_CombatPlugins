// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Graph/VA_GraphValidation.h"
#include "UObject/ObjectPtr.h"

class UAnimMontage;
class USkeletalMesh;
class UVA_GraphNodeInfo;
struct FVA_NodeTransitionRule;

// Why the selected combo nodes form no path
enum class EVA_ComboPreviewBreak : uint8
{
	None,
	// The two nodes are not linked, directly or through other selected nodes
	Gap,
	// The two nodes leave the path at different places
	Branch
};

// The selected combo nodes in play order
struct FVA_ComboPreviewPath
{
	// Flat node indices in play order. Empty when the selection has no combo node or forms no path.
	TArray<int32, TInlineAllocator<8>> Nodes;

	// Rules[i] is the first rule of Nodes[i] that leads to Nodes[i + 1], directly or through transition nodes
	TArray<int32, TInlineAllocator<8>> Rules;

	// The two nodes the toast names when Break is set
	int32 BreakFrom = INDEX_NONE;
	int32 BreakTo = INDEX_NONE;
	EVA_ComboPreviewBreak Break = EVA_ComboPreviewBreak::None;

	// Every selected node follows another selected node, so the path starts at the node nearest Start
	bool bCycle = false;
};

// What decides when the next node starts
enum class EVA_ComboPreviewTiming : uint8
{
	// The first TransitionWindow open in the played range
	Window,
	// The first matching UVA_AnimNotify_ComboEvent in the played range
	Event,
	// The montage's auto blend-out start at the end of its section chain
	BlendOut,
	// The release of the hold a charged rule needs
	Release
};

// One combo node of the preview, played as UVA_ComboExecutor_Montage plays it
struct FVA_ComboPreviewStep
{
	// "Light 2 (2 of 3)"
	FText StatusText;

	// "Light 1 -> Light 2, transition 1: window open at 0.42 s" with an arrow character, empty for the last step
	FText TransitionText;

	TObjectPtr<UAnimMontage> Montage = nullptr;

	// The section that contains StartPosition
	FName StartSection;

	int32 NodeIndex = INDEX_NONE;

	// The rule that leads to the next step, INDEX_NONE for the last step
	int32 RuleIndex = INDEX_NONE;

	// The node Speed, which the executor passes to Montage_Play
	float Speed = 1.f;

	// Montage seconds per second: Speed times the montage's RateScale
	float PlayRate = 1.f;

	// The montage position the executor starts at: the start of the entry rule's StartSection
	float StartPosition = 0.f;

	// The entry rule's blend-in time, -1 for the montage's own Blend In. The step before blends out over the same time.
	float BlendInTime = -1.f;

	// Seconds after this step starts when the next step starts. For the last step, its blend-out start.
	float NextStartTime = 0.f;

	// The hold the preview assumes for a charged rule: pressed at this step's start and released after it. 0 for other rules.
	float HoldTime = 0.f;

	EVA_ComboPreviewTiming Timing = EVA_ComboPreviewTiming::BlendOut;

	// The rule interrupts without a window requirement, so its earliest time is 0 and NextStartTime is the preview's estimate of a press
	bool bEstimated = false;
};

// What the preview viewport plays for a selection, or why it plays nothing
struct FVA_ComboPreviewPlan
{
	TArray<FVA_ComboPreviewStep> Steps;

	// One line per transition
	FText TransitionsText;

	// Set when nothing plays: the toast's text and its detail line
	FText Error;
	FText ErrorDetail;

	TObjectPtr<USkeletalMesh> Mesh = nullptr;

	// Seconds after the last step starts when a looping preview starts again: its blend-out start and blend-out, then a short pause
	float RestartTime = 0.f;
};

namespace VA_ComboPreviewPlan
{
	// Orders the selected combo nodes into one path through rule outputs and transition-node hops. Other selected nodes are ignored.
	VA_COMBOSEQUENCEREDITOR_API FVA_ComboPreviewPath FindPath(const FVA_GraphValidationInput& Graph, TConstArrayView<int32> SelectedNodes);

	// The first of Nodes whose montage does not fit Mesh by the validation's skeleton check, INDEX_NONE when every montage fits
	VA_COMBOSEQUENCEREDITOR_API int32 FindSkeletonMisfit(const FVA_GraphValidationInput& Graph, TConstArrayView<int32> Nodes, const USkeletalMesh& Mesh);

	// How the native executor plays Info and when NextRule lets the next node start, from the runtime's timing helpers. NextRule is null for the
	// last node. An interrupt without a window requirement starts the next node at a matching combo event, else the window open, else the blend-out start.
	// EntryRule is the rule that entered the node, null for the first node. Its StartSection and BlendInTime set where and how the montage starts.
	VA_COMBOSEQUENCEREDITOR_API FVA_ComboPreviewStep MakeStep(
		const UVA_GraphNodeInfo& Info, const FVA_NodeTransitionRule* NextRule, const FVA_NodeTransitionRule* EntryRule = nullptr);

	// The path, preview mesh, skeleton check and steps for the selected nodes. No combo node in the selection gives no steps and no error.
	VA_COMBOSEQUENCEREDITOR_API FVA_ComboPreviewPlan MakePlan(const FVA_GraphValidationInput& Graph, TConstArrayView<int32> SelectedNodes);
} // namespace VA_ComboPreviewPlan
