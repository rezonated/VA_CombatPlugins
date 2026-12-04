// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboSequencerGASTags.h"

namespace VA_ComboSequencerGASTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Attack, "VA_ComboSequencer.Ability.Attack", "Asset tag and default trigger tag of combo node abilities.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_ComboStep, "VA_ComboSequencer.Ability.ComboStep",
		"Asset tag every combo node ability needs. The server blocks it for remote drivers and lifts the block only for a validated combo step.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Attacking, "VA_ComboSequencer.State.Attacking", "Owner has this tag while a combo node ability is active.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(SetByCaller_ChargeLevel, "VA_ComboSequencer.SetByCaller.ChargeLevel",
		"Set on every gameplay effect a combo payload applies: the charge level of the rule that led to the node, 0 without a hold time.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(SetByCaller_ChargeHold, "VA_ComboSequencer.SetByCaller.ChargeHold",
		"Set on every gameplay effect a combo payload applies: the hold time in seconds of the rule that led to the node, 0 without one.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(
		SetByCaller_Duration, "VA_ComboSequencer.SetByCaller.Duration", "The duration in seconds of the Grant Tags payload's effect.");
} // namespace VA_ComboSequencerGASTags
