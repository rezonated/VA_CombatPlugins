// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "VA_GraphNodeType.generated.h"

UENUM()
enum class EVA_GraphNodeType : uint8
{
	Unknown,
	StartNode,
	ComboNode,
	TransitionNode,
	EndNode
};
