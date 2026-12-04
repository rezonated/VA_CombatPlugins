// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Graph/VA_GraphNodeInfoBase.h"
#include "VA_GraphTransitionNodeInfo.generated.h"

class UVA_GraphAsset;

UENUM(BlueprintType)
enum class EVA_TransitionNodeType : uint8
{
	None,
	NamedNode
};

UCLASS(BlueprintType)
class VA_COMBOSEQUENCER_API UVA_GraphTransitionNodeInfo : public UVA_GraphNodeInfoBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Transition")
	EVA_TransitionNodeType TransitionType = EVA_TransitionNodeType::None;

	// When set, the node links to another combo asset, so nodes that several combos share, such as finishers, can live in one asset. The run
	// continues in that asset. The combo component registers it with the asset that links to it. When empty, the node jumps inside its own asset.
	UPROPERTY(EditAnywhere, Category = "Transition")
	TObjectPtr<UVA_GraphAsset> TargetGraph = nullptr;

	// The node the transition node jumps to. With a TargetGraph it is a node of that graph, and no guid enters the graph's first node.
	UPROPERTY(EditAnywhere, Category = "Transition")
	FGuid TargetNodeGuid;
};
