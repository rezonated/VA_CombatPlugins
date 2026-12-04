// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "VA_GraphRuntimeState.generated.h"

class UVA_GraphAsset;

USTRUCT(BlueprintType)
struct VA_COMBOSEQUENCER_API FVA_GraphRuntimeState
{
	GENERATED_BODY()

	// The asset of the current node. A link to another graph makes the linked asset the graph asset for the rest of the run.
	UPROPERTY(BlueprintReadOnly, Category = "Graph")
	TObjectPtr<UVA_GraphAsset> GraphAsset = nullptr;

	// The asset the run started with
	UPROPERTY(BlueprintReadOnly, Category = "Graph")
	TObjectPtr<UVA_GraphAsset> RunGraphAsset = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "Graph")
	int32 CurrentNodeIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "Graph")
	int32 PreviousNodeIndex = INDEX_NONE;

	bool IsValid() const { return GraphAsset != nullptr && CurrentNodeIndex != INDEX_NONE; }

	void Reset() { *this = FVA_GraphRuntimeState(); }
};
