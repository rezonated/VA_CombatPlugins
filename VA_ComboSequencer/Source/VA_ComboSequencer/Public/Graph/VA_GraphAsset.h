// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Graph/VA_GraphNodeType.h"
#include "Templates/Function.h"
#include "Templates/SubclassOf.h"
#include "UObject/Object.h"
#include "UObject/ObjectSaveContext.h"
#include "VA_GraphAsset.generated.h"

class UAnimInstance;
class UAnimMontage;
class UInputAction;
class UInputMappingContext;
class USkeletalMesh;
class UVA_GraphAsset;
class UVA_GraphNodeInfo;
class UVA_GraphNodeInfoBase;
class UVA_GraphTransitionNodeInfo;
struct FVA_NodeTransitionRule;

#if WITH_EDITOR
DECLARE_MULTICAST_DELEGATE_TwoParams(FVA_OnGraphAssetPreSave, const UVA_GraphAsset& /*Asset*/, FObjectPreSaveContext /*SaveContext*/);
#endif

// One node of the flattened graph. Its outputs are OutputTargets[FirstOutput, FirstOutput + NumOutputs).
USTRUCT()
struct VA_COMBOSEQUENCER_API FVA_GraphNode
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UVA_GraphNodeInfoBase> NodeInfo = nullptr;

	UPROPERTY()
	int16 FirstOutput = 0;

	UPROPERTY()
	uint8 NumOutputs = 0;

	UPROPERTY()
	EVA_GraphNodeType NodeType = EVA_GraphNodeType::Unknown;

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	FVector2D Position = FVector2D::ZeroVector;
#endif
};

UCLASS(BlueprintType, meta = (DisplayName = "Combo Asset"))
class VA_COMBOSEQUENCER_API UVA_GraphAsset : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Data")
	FString ComboName = TEXT("Enter combo name here");

	// Treat this as a unique tag identifier
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Data")
	FGameplayTag Tag;

	// When combos with the same tag are added, the one with the highest priority is chosen
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Data")
	int32 Priority = 0;

	// The combo component adds this context while it is bound and removes it afterwards, unless the game had already added it.
	// A context the game adds after the component bound is still removed with the component.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputMappingContext> InputMappingContext = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input")
	TObjectPtr<UInputAction> ActivationInput = nullptr;

#if WITH_EDITORONLY_DATA
	// Mesh the editor checks montage skeletons against. When empty, the editor uses the first montage skeleton's preview mesh.
	UPROPERTY(EditAnywhere, Category = "Editor")
	TObjectPtr<USkeletalMesh> PreviewMesh = nullptr;

	// Mapping context the editor reads keys from. When empty, the editor reads InputMappingContext.
	UPROPERTY(EditAnywhere, Category = "Editor")
	TObjectPtr<UInputMappingContext> KeyDisplayMappingContext = nullptr;

	// Anim class the Preview tab runs on the preview mesh, usually the character's anim blueprint with its slot nodes. It gives an idle pose
	// and plays montages on every slot that class has. When empty, the preview plays one slot over the reference pose.
	UPROPERTY(EditAnywhere, Category = "Editor")
	TSubclassOf<UAnimInstance> PreviewAnimClass;

	UInputMappingContext* GetKeyDisplayMappingContext() const;
#endif

	// Written by the graph editor. Call RebuildLookups after changing these.
	UPROPERTY()
	TArray<FVA_GraphNode> Nodes;

	// Edge list. Output i of a combo node belongs to its transition i. A transition node's resolved target is its output 0. INDEX_NONE when unconnected.
	UPROPERTY()
	TArray<int16> OutputTargets;

	UPROPERTY()
	int16 StartNodeIndex = INDEX_NONE;

	int32 GetNumNodes() const { return Nodes.Num(); }

	const FVA_GraphNode* GetNode(int32 NodeIndex) const { return Nodes.IsValidIndex(NodeIndex) ? &Nodes[NodeIndex] : nullptr; }

	// Returns INDEX_NONE for invalid indices and unconnected outputs
	int32 GetOutputTarget(int32 NodeIndex, int32 OutputIndex) const;

	// The asset a transition node links to, nullptr for a transition node that jumps inside this asset and for other nodes
	UVA_GraphAsset* GetLinkedGraph(int32 NodeIndex) const;

	// The node a transition node leads to: its output 0, or for a link GetLinkTarget in the linked asset. INDEX_NONE when it has none.
	int32 GetTransitionTarget(int32 NodeIndex) const;

	// The node of Info.TargetGraph a link enters: the node TargetNodeGuid names, or without a guid the graph's first node, its Start's output 0.
	// INDEX_NONE without a TargetGraph or when that node is missing.
	static int32 GetLinkTarget(const UVA_GraphTransitionNodeInfo& Info);

	// Follows NodeIndex through transition nodes and links, at most MaxTransitionChain of them, to the first node that is neither, as the combo
	// component runs them. OutAsset gets that node's asset, and bOutPassedLink whether the way went through a link. INDEX_NONE when a target is
	// missing or the chain is longer.
	int32 FollowTransitions(int32 NodeIndex, const UVA_GraphAsset*& OutAsset, bool& bOutPassedLink) const;

	static constexpr int32 MaxTransitionChain = 32;

	UFUNCTION(BlueprintCallable, Category = "Combo")
	int32 FindNodeIndexByGuid(const FGuid& Guid) const;

	int32 FindNodeIndexByName(FName NodeName) const;

	UFUNCTION(BlueprintCallable, Category = "Combo")
	UVA_GraphNodeInfoBase* GetNodeInfo(int32 NodeIndex) const;

	FGuid GetNodeGuid(int32 NodeIndex) const;

	// ComputeEarliestTransitionTime for the node's Montage at GetNodePlayRate from the start, cached per asset
	float GetEarliestTransitionTime(int32 NodeIndex, int32 TransitionIndex) const;

	// Earliest play time in seconds at which Rule may leave a node that plays Montage from StartPosition at EffectivePlayRate montage seconds per
	// second. Times follow the section chain that plays from the section containing StartPosition, along NextSectionName.
	// Interrupts without a window requirement give 0. Interrupts that require a window give the first TransitionWindow notify in the played range,
	// or the blend-out start without one, because the runtime then takes the rule only when the node ends. Other rules give the blend-out start.
	// A rule whose only trigger is its gameplay event gives at least GetEventNotifyTime. No montage gives 0.
	static float ComputeEarliestTransitionTime(
		const UAnimMontage* Montage, const FVA_NodeTransitionRule& Rule, float EffectivePlayRate, float StartPosition = 0.f);

	// Play time in seconds from StartPosition until a notify on Montage first raises EventTag or a child of it, along the played section chain:
	// a VA_AnimNotify_ComboEvent that sends a matching tag, or a VA_AnimNotifyState_Tags that adds one. -1 when the chain has none.
	static float GetEventNotifyTime(const UAnimMontage* Montage, FGameplayTag EventTag, float EffectivePlayRate, float StartPosition = 0.f);

	// Play time in seconds from StartPosition until the montage starts its auto blend-out at the end of its section chain.
	// A montage without auto blend-out gives the chain's play time.
	static float GetBlendOutStartTime(const UAnimMontage* Montage, float EffectivePlayRate, float StartPosition = 0.f);

	// Montage seconds per second of node playback: the node Speed times the Montage's RateScale
	static float GetNodePlayRate(const UVA_GraphNodeInfo& NodeInfo);

	// Calls Visit for each range [RangeStart, RangeEnd) of montage time that plays from StartPosition, in play order, with the montage seconds
	// played before the range, and returns the montage seconds played in all. Play runs from the section that contains StartPosition along
	// NextSectionName, until NAME_None or a section already played. The timing functions above measure along these ranges.
	static float VisitPlayedRanges(
		const UAnimMontage& Montage, float StartPosition, TFunctionRef<void(float RangeStart, float RangeEnd, float PlayedBefore)> Visit);

	// The montage time where Section starts. 0 for NAME_None, no montage or a montage without the section.
	static float GetSectionStartTime(const UAnimMontage* Montage, FName Section);

	// The montage position after MontageSeconds of play from StartPosition along the played section chain, -1 when the chain ends first
	static float GetPlayedPosition(const UAnimMontage& Montage, float StartPosition, float MontageSeconds);

	// A step carries one held bit per modifier action, so an asset has at most this many
	static constexpr int32 MaxModifierActions = 8;

	// The different ModifierAction of the asset's rules, in node and rule order, at most MaxModifierActions. Built on first use.
	TConstArrayView<const UInputAction*> GetModifierActions() const;

	// The action's index in GetModifierActions, INDEX_NONE when it is not there
	int32 GetModifierIndex(const UInputAction* Action) const;

	// True when a rule has a direction or a modifier condition. Only then does the driver sample its input and the step carry it.
	bool HasInputConditions() const;

	// Rebuilds the guid lookup and invalidates the timing and input condition caches
	void RebuildLookups();

	void SetPreSaveListener(TFunction<void()> InPreSaveListener) { PreSaveListener = MoveTemp(InPreSaveListener); }

	virtual void PreSave(FObjectPreSaveContext SaveContext) override;
	virtual void PostLoad() override;

#if WITH_EDITOR
	// Errors make the asset Invalid. Warnings alone leave it Valid.
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;

	virtual void PostEditUndo() override;

	// Broadcast at the end of PreSave, after an open asset editor wrote its graph into the asset
	static FVA_OnGraphAssetPreSave OnPreSave;
#endif

private:
	void BuildTransitionTimeCache() const;
	void BuildInputConditionCache() const;

	// Parallel to Nodes
	UPROPERTY(Transient)
	TArray<FGuid> NodeGuids;

	// Parallel to OutputTargets, built on first use
	mutable TArray<float> TransitionTimeCache;

	// Built on first use. The actions are only compared, never read.
	mutable TArray<const UInputAction*> ModifierActions;
	mutable bool bInputConditionCacheBuilt = false;
	mutable bool bHasInputConditions = false;

	TFunction<void()> PreSaveListener;
};
