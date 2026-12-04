// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

class UAnimMontage;
class UClass;
class UInputAction;
class UInputMappingContext;
class USkeletalMesh;
class UVA_GraphAsset;
class UVA_GraphTransitionNodeInfo;
struct FVA_GraphNode;
struct FVA_NodeTransitionRule;

// An error means the runtime cannot do what the graph shows. A warning means the graph runs as drawn but is probably a mistake.
enum class EVA_GraphIssueSeverity : uint8
{
	Warning,
	Error
};

struct FVA_GraphIssue
{
	FText Message;
	int32 NodeIndex = INDEX_NONE;

	// The transition rule the issue is about, INDEX_NONE for the whole node
	int32 RuleIndex = INDEX_NONE;

	EVA_GraphIssueSeverity Severity = EVA_GraphIssueSeverity::Warning;
};

// The flattened graph form that UVA_GraphAsset stores, plus the editor-only settings the checks read
struct FVA_GraphValidationInput
{
	// The asset the arrays are of. A link to it enters the arrays, which can hold edits the asset does not have yet, and the unreachable check
	// counts the nodes that links in other combo assets enter as entries.
	const UVA_GraphAsset* Asset = nullptr;

	TConstArrayView<FVA_GraphNode> Nodes;
	TConstArrayView<int16> OutputTargets;
	int32 StartNodeIndex = INDEX_NONE;

	// The key checks run only with a context
	const UInputMappingContext* KeyMappingContext = nullptr;

	// Without one, the first montage skeleton's preview mesh. The skeleton check runs only when either exists.
	USkeletalMesh* PreviewMesh = nullptr;

	// The asset's PreviewAnimClass, checked against the preview mesh
	const UClass* PreviewAnimClass = nullptr;
};

namespace VA_GraphValidation
{
	// Replaces OutIssues with the issues of Input, in node order
	VA_COMBOSEQUENCER_API void Validate(const FVA_GraphValidationInput& Input, TArray<FVA_GraphIssue>& OutIssues);

	// Validates the asset's own arrays and editor-only settings
	VA_COMBOSEQUENCER_API void Validate(const UVA_GraphAsset& Asset, TArray<FVA_GraphIssue>& OutIssues);

	// Input.PreviewMesh, or without one the preview mesh of the first combo node montage's skeleton
	VA_COMBOSEQUENCER_API USkeletalMesh* GetPreviewMesh(const FVA_GraphValidationInput& Input);

	// The skeleton check: true when the montage or the mesh has no skeleton, or the mesh's skeleton is the montage's or IsCompatibleForEditor with it
	VA_COMBOSEQUENCER_API bool FitsPreviewMesh(const UAnimMontage& Montage, const USkeletalMesh& PreviewMesh);

	// The anim class check: true when the class has no target skeleton, or its target skeleton IsCompatibleForEditor with the mesh's
	VA_COMBOSEQUENCER_API bool FitsPreviewMesh(const UClass& AnimClass, const USkeletalMesh& PreviewMesh);

	// Whether the action has charge levels in the rules of one node: at least one of its rules has a hold time, as UVA_ComboComponent decides
	VA_COMBOSEQUENCER_API bool IsChargedAction(TConstArrayView<FVA_NodeTransitionRule> Rules, const UInputAction* Action);

	// The action's distinct hold times above 0 in the rules of one node, shortest first. Level N is reached at OutHoldTimes[N - 1].
	VA_COMBOSEQUENCER_API void GetHoldTimes(
		TConstArrayView<FVA_NodeTransitionRule> Rules, const UInputAction* Action, TArray<float, TInlineAllocator<4>>& OutHoldTimes);

	// Whether the montage has a TransitionWindow notify state
	VA_COMBOSEQUENCER_API bool HasWindowNotify(const UAnimMontage& Montage);

	VA_COMBOSEQUENCER_API int32 CountErrors(TConstArrayView<FVA_GraphIssue> Issues);

	// The node's name, or its type and index when it has none
	VA_COMBOSEQUENCER_API FText GetNodeLabel(TConstArrayView<FVA_GraphNode> Nodes, int32 NodeIndex);

	// The node a rule's output enters: the output's target, past transition nodes along their targets as UVA_ComboComponent follows them.
	// INDEX_NONE when an output on the way is not connected, or the way passes more than UVA_GraphAsset::MaxTransitionChain transition nodes, as
	// a loop does. OutLastHop is the last transition node of Input passed, INDEX_NONE without one. With OutAsset the way also follows links to
	// other combo assets, and OutAsset gets the asset of the returned node, nullptr for a node of Input. Without OutAsset a link ends the way
	// with INDEX_NONE.
	VA_COMBOSEQUENCER_API int32 GetRuleTarget(
		const FVA_GraphValidationInput& Input, int32 NodeIndex, int32 RuleIndex, int32* OutLastHop = nullptr, const UVA_GraphAsset** OutAsset = nullptr);

	// The node of Input, or with Asset the node of that asset, as GetRuleTarget returns them. nullptr for an invalid index.
	VA_COMBOSEQUENCER_API const FVA_GraphNode* GetNode(const FVA_GraphValidationInput& Input, const UVA_GraphAsset* Asset, int32 NodeIndex);

	// GetNodeLabel with the asset's name in front: "<asset>: <node>"
	VA_COMBOSEQUENCER_API FText GetLinkedNodeLabel(const UVA_GraphAsset& Asset, int32 NodeIndex);

	// The node a link transition node enters, as its title names it: "<asset>: <node>", the asset's name alone for its first node, and
	// "<asset>: missing node" when the node is gone. A link to Input.Asset names a node of Input. Empty without a TargetGraph.
	VA_COMBOSEQUENCER_API FText GetLinkLabel(const FVA_GraphValidationInput& Input, const UVA_GraphTransitionNodeInfo& Info);
} // namespace VA_GraphValidation

#endif
