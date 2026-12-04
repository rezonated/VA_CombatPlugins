// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"

class AActor;
class UVA_ComboComponent;
class UVA_GraphAsset;

namespace VA_ComboAI
{
	// The combo component of Actor, or of the pawn Actor possesses when it is a controller
	UVA_ComboComponent* FindComboComponent(const AActor* Actor);

	// Makes Target the combo's current target when it is set, then starts Graph, or the first registered combo asset with Tag when Graph is
	// null. False when no run started.
	bool StartCombo(UVA_ComboComponent& Combo, UVA_GraphAsset* Graph, FGameplayTag Tag, AActor* Target);
} // namespace VA_ComboAI
