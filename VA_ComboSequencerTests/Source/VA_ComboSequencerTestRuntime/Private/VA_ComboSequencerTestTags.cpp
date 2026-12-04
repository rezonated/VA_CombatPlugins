// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboSequencerTestTags.h"

namespace VA_ComboSequencerTestTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event, "VA_ComboSequencer.Test.Event", "Parent of the test combo events.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Hit, "VA_ComboSequencer.Test.Event.Hit", "Sent by the test montages' combo event notify.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Confirm, "VA_ComboSequencer.Test.Event.Confirm", "Raised by test code. No test montage raises it.");

	UE_DEFINE_GAMEPLAY_TAG(Combo_Basic, "VA_ComboSequencer.Test.Combo.Basic");
	UE_DEFINE_GAMEPLAY_TAG(Combo_Event, "VA_ComboSequencer.Test.Combo.Event");
	UE_DEFINE_GAMEPLAY_TAG(Combo_Auto, "VA_ComboSequencer.Test.Combo.Auto");
	UE_DEFINE_GAMEPLAY_TAG(Combo_Move, "VA_ComboSequencer.Test.Combo.Move");
	UE_DEFINE_GAMEPLAY_TAG(Combo_Hop, "VA_ComboSequencer.Test.Combo.Hop");
	UE_DEFINE_GAMEPLAY_TAG(Combo_Target, "VA_ComboSequencer.Test.Combo.Target");
	UE_DEFINE_GAMEPLAY_TAG(Combo_Tags, "VA_ComboSequencer.Test.Combo.Tags");
	UE_DEFINE_GAMEPLAY_TAG(Combo_Instant, "VA_ComboSequencer.Test.Combo.Instant");
	UE_DEFINE_GAMEPLAY_TAG(Combo_Loop, "VA_ComboSequencer.Test.Combo.Loop");
	UE_DEFINE_GAMEPLAY_TAG(Combo_EventInterrupt, "VA_ComboSequencer.Test.Combo.EventInterrupt");
	UE_DEFINE_GAMEPLAY_TAG(Combo_Charge, "VA_ComboSequencer.Test.Combo.Charge");
	UE_DEFINE_GAMEPLAY_TAG(Combo_Confirm, "VA_ComboSequencer.Test.Combo.Confirm");
	UE_DEFINE_GAMEPLAY_TAG(Combo_Link, "VA_ComboSequencer.Test.Combo.Link");
	UE_DEFINE_GAMEPLAY_TAG(Combo_LinkTarget, "VA_ComboSequencer.Test.Combo.LinkTarget");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Allowed, "VA_ComboSequencer.Test.State.Allowed", "Owner tag that CG_VA_Tags requires for its A to B transition.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_ChargeHalf, "VA_ComboSequencer.Test.State.ChargeHalf", "ChargeLevelTag of the 0.5 s rule of CG_VA_Charge.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_ChargeFull, "VA_ComboSequencer.Test.State.ChargeFull", "ChargeLevelTag of the 1.0 s rule of CG_VA_Charge.");
} // namespace VA_ComboSequencerTestTags
