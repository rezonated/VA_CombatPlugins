// Copyright (c) 2026 Vanan Andreas.

#include "Execution/VA_ComboNodeAbilitySettings.h"

#include "Abilities/VA_ComboAbility.h"
#include "VA_ComboSequencerGASTags.h"

UVA_ComboNodeAbilitySettings::UVA_ComboNodeAbilitySettings()
	: AbilityClass(UVA_ComboAbility::StaticClass())
	, AbilityTriggerTag(VA_ComboSequencerGASTags::Ability_Attack)
{
}
