// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "VA_ComboNodeExecutionSettings.generated.h"

// Per-node settings owned by an executor. Subclasses live in the executor's module.
UCLASS(Abstract, EditInlineNew, DefaultToInstanced, CollapseCategories)
class VA_COMBOSEQUENCER_API UVA_ComboNodeExecutionSettings : public UObject
{
	GENERATED_BODY()
};
