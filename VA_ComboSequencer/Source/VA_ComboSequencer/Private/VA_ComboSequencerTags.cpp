// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboSequencerTags.h"

namespace VA_ComboSequencerTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(
		State_TransitionWindow, "VA_ComboSequencer.State.TransitionWindow", "Owner has this tag while the current combo node accepts window-gated interrupts.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(
		State_Charging, "VA_ComboSequencer.State.Charging", "Owner has this tag while it holds an input with hold times for its combo node.");
} // namespace VA_ComboSequencerTags
