// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "VA_GraphNodeInfoBase.generated.h"

UCLASS(BlueprintType)
class VA_COMBOSEQUENCER_API UVA_GraphNodeInfoBase : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Node")
	FName NodeName;

	// Permanent guid, stays the same across versions of this graph
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Node")
	FGuid NodeGuid;
};
