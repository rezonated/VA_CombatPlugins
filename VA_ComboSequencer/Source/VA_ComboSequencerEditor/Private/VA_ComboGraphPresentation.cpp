// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboGraphPresentation.h"

#include "Algo/Count.h"
#include "Algo/Sort.h"
#include "Animation/AnimMontage.h"
#include "AssetThumbnail.h"
#include "Animation/AnimNotifies/VA_AnimNotify_ComboEvent.h"
#include "Animation/AnimNotifyStates/VA_AnimNotifyState_Tags.h"
#include "Animation/Skeleton.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "EnhancedActionKeyMapping.h"
#include "Execution/VA_ComboNodeExecutionSettings.h"
#include "Graph/TransitionValidators/VA_TransitionValidator.h"
#include "Graph/VA_ComboHitWindows.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "Layout/Geometry.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "ThumbnailRendering/ThumbnailManager.h"
#include "VA_ComboSequencerTags.h"

#define LOCTEXT_NAMESPACE "VA_ComboGraphPresentation"

namespace VA_ComboGraphColors
{
	const FLinearColor NodeBody(FColor(0x20, 0x23, 0x26));
	const FLinearColor NodeBorder(FColor(0x34, 0x39, 0x3e));
	const FLinearColor Accent(FColor(0xe0, 0xa4, 0x3a));
	const FLinearColor Title(FColor(0xf1, 0xf1, 0xf1));
	const FLinearColor TagText(FColor(0xc9, 0xc9, 0xc9));
	const FLinearColor TagBack(FColor(0x2f, 0x34, 0x3a));
	const FLinearColor Mono(FColor(0xb4, 0xba, 0xc0));
	const FLinearColor Dim(FColor(0x7f, 0x87, 0x8f));
	const FLinearColor FlagText(FColor(0xc8, 0xc8, 0xc8));
	const FLinearColor FlagBack(FColor(0x2a, 0x2e, 0x33));
	const FLinearColor StripBack(FColor(0x2b, 0x2f, 0x34));
	const FLinearColor Window(FColor(224, 164, 58, 179));
	const FLinearColor Event(FColor(0xff, 0x6b, 0x6b));
	const FLinearColor BlendOut(FColor(0x44, 0x4a, 0x51));
	const FLinearColor Running(FColor(0x2a, 0xd4, 0xff));
	const FLinearColor Selected(FColor(0xf0, 0xc2, 0x4b));
	const FLinearColor Breakpoint(FColor(0xe5, 0x39, 0x35));
	const FLinearColor PausedArrow(FColor(0xff, 0xd5, 0x4a));
	const FLinearColor Warning(FColor(0xf0, 0xb4, 0x3a));
	const FLinearColor WarningBadge(FColor(0xb8, 0x86, 0x0b));
	const FLinearColor Error(FColor(0xe5, 0x39, 0x35));
	const FLinearColor PinNumber(FColor(0x6e, 0x75, 0x7c));
	const FLinearColor Wire(FColor(0xb9, 0xb9, 0xb9));
	const FLinearColor ChipBack(FColor(0x2a, 0x2d, 0x31));
	const FLinearColor ChipBorder(FColor(0x50, 0x56, 0x5e));
	const FLinearColor ChipText(FColor(0xe6, 0xe6, 0xe6));
	const FLinearColor KeyBack(FColor(0xd9, 0xd9, 0xd9));
	const FLinearColor KeyText(FColor(0x11, 0x11, 0x11));
	const FLinearColor ActionBack(FColor(0x3b, 0x4f, 0x63));
	const FLinearColor ActionText(FColor(0xe8, 0xf2, 0xfb));
	const FLinearColor MoreKeys(FColor(0x9f, 0xb3, 0xc4));
	const FLinearColor Interrupt(FColor(0xff, 0x9f, 0x7a));
	const FLinearColor EventText(FColor(0xff, 0x8f, 0x8f));
	const FLinearColor AutoText(FColor(0x9f, 0xb3, 0xc4));
	const FLinearColor AutoBack(FColor(0x23, 0x27, 0x2b));
	const FLinearColor ChargeOn(FColor(0xff, 0xcf, 0x5a));
	const FLinearColor ChargeOff(FColor(0x4a, 0x4f, 0x57));
	const FLinearColor StartText(FColor(0x9f, 0xd3, 0xff));
	const FLinearColor TerminalBack(FColor(0x1f, 0x26, 0x2c));
	const FLinearColor StartBorder(FColor(0x3d, 0x4a, 0x55));
	const FLinearColor EndText(FColor(0xff, 0xb4, 0xa8));
	const FLinearColor EndBorder(FColor(0x5a, 0x3d, 0x3a));
	const FLinearColor HopBack(FColor(0x22, 0x26, 0x2a));
	const FLinearColor HopBorder(FColor(0x7a, 0x87, 0x94));
	const FLinearColor HopText(FColor(0xaa, 0xb4, 0xbe));
	const FLinearColor TooltipBack(FColor(0x11, 0x12, 0x14));
	const FLinearColor TooltipBorder(FColor(0x4b, 0x51, 0x59));
	const FLinearColor TooltipLabel(FColor(0x7f, 0x86, 0x8e));
	const FLinearColor TooltipValue(FColor(0xe3, 0xe6, 0xea));
	const FLinearColor TooltipRule(FColor(0xd7, 0xdb, 0xe0));
	const FLinearColor TooltipLine(FColor(0x23, 0x27, 0x2c));
	const FLinearColor ExecutorText(FColor(0x9f, 0xd3, 0xff));
	const FLinearColor WarningBack(FColor(0x2a, 0x22, 0x10));
	const FLinearColor WarningText(FColor(0xf3, 0xcf, 0x7a));
	const FLinearColor ErrorBack(FColor(0x2d, 0x19, 0x18));
	const FLinearColor ErrorText(FColor(0xff, 0xa0, 0x96));
} // namespace VA_ComboGraphColors

namespace VA_ComboGraphPresentationPrivate
{
	FText Seconds(float Value)
	{
		const FNumberFormattingOptions Options = FNumberFormattingOptions().SetMinimumFractionalDigits(2).SetMaximumFractionalDigits(2);
		return FText::Format(LOCTEXT("Seconds", "{0} s"), FText::AsNumber(Value, &Options));
	}

	FText Speed(float Value)
	{
		const FNumberFormattingOptions Options = FNumberFormattingOptions().SetMinimumFractionalDigits(1).SetMaximumFractionalDigits(2);
		return FText::Format(LOCTEXT("Speed", "x{0}"), FText::AsNumber(Value, &Options));
	}

	FString LastTagPart(const FGameplayTag& Tag)
	{
		FString Name = Tag.GetTagName().ToString();
		int32 Dot = INDEX_NONE;
		return Name.FindLastChar(TEXT('.'), Dot) ? Name.RightChop(Dot + 1) : Name;
	}

	bool IsFaceButton(const FKey& Key)
	{
		return Key == EKeys::Gamepad_FaceButton_Bottom || Key == EKeys::Gamepad_FaceButton_Right || Key == EKeys::Gamepad_FaceButton_Left
			|| Key == EKeys::Gamepad_FaceButton_Top;
	}

	FText MovementModeName(EMovementMode Mode)
	{
		return StaticEnum<EMovementMode>()->GetDisplayNameTextByValue(Mode);
	}

	// Short movement filter names for the node's flag chips
	FString MovementFlag(EMovementMode Mode)
	{
		switch (Mode)
		{
			case MOVE_Walking:
			case MOVE_NavWalking:
				return TEXT("GROUND");
			case MOVE_Falling:
				return TEXT("AIR");
			case MOVE_Swimming:
				return TEXT("SWIM");
			case MOVE_Flying:
				return TEXT("FLY");
			default:
				return MovementModeName(Mode).ToString().ToUpper();
		}
	}

	template <typename TRange, typename TToText> FText JoinTexts(const TRange& Elements, TToText ToText)
	{
		TArray<FText> Texts;
		for (const auto& Element : Elements)
		{
			Texts.Add(ToText(Element));
		}
		return FText::Join(FText::FromString(TEXT(", ")), Texts);
	}

	void AddRow(TArray<FVA_ComboTooltipRow>& Rows, FText Label, FText Value)
	{
		Rows.Add({MoveTemp(Label), MoveTemp(Value)});
	}

	template <typename TStruct> bool IsSameStruct(const TStruct& Value, const TStruct& Default)
	{
		return TStruct::StaticStruct()->CompareScriptStruct(&Value, &Default, PPF_None);
	}

	// Adds Spans to OutSpans by start, spans that touch or overlap in play time as one
	void JoinSpans(TArrayView<FVector2f> Spans, TArray<FVector2f, TInlineAllocator<2>>& OutSpans)
	{
		Algo::Sort(Spans, [](const FVector2f& A, const FVector2f& B) { return A.X < B.X; });
		for (const FVector2f& Span : Spans)
		{
			if (!OutSpans.IsEmpty() && Span.X <= OutSpans.Last().Y + UE_KINDA_SMALL_NUMBER)
			{
				OutSpans.Last().Y = FMath::Max(OutSpans.Last().Y, Span.Y);
			}
			else
			{
				OutSpans.Add(Span);
			}
		}
	}
} // namespace VA_ComboGraphPresentationPrivate

FString VA_ComboGraphPresentation::GetActionLabel(const UInputAction& Action)
{
	FString Name = Action.GetName();
	Name.RemoveFromStart(TEXT("IA_"));
	return Name;
}

FString VA_ComboGraphPresentation::GetKeyShortLabel(const FKey& Key)
{
	struct FShortName
	{
		const FKey* Key;
		const TCHAR* Label;
	};
	static const FShortName ShortNames[] = {
		{		  &EKeys::LeftMouseButton,   TEXT("LMB")},
		{		 &EKeys::RightMouseButton,   TEXT("RMB")},
		{        &EKeys::MiddleMouseButton,   TEXT("MMB")},
		{		 &EKeys::ThumbMouseButton,    TEXT("M4")},
		{        &EKeys::ThumbMouseButton2,    TEXT("M5")},
		{&EKeys::Gamepad_FaceButton_Bottom,     TEXT("A")},
		{ &EKeys::Gamepad_FaceButton_Right,     TEXT("B")},
		{  &EKeys::Gamepad_FaceButton_Left,     TEXT("X")},
		{   &EKeys::Gamepad_FaceButton_Top,     TEXT("Y")},
		{     &EKeys::Gamepad_LeftShoulder,    TEXT("LB")},
		{    &EKeys::Gamepad_RightShoulder,    TEXT("RB")},
		{      &EKeys::Gamepad_LeftTrigger,    TEXT("LT")},
		{  &EKeys::Gamepad_LeftTriggerAxis,    TEXT("LT")},
		{     &EKeys::Gamepad_RightTrigger,    TEXT("RT")},
		{ &EKeys::Gamepad_RightTriggerAxis,    TEXT("RT")},
		{   &EKeys::Gamepad_LeftThumbstick,    TEXT("LS")},
		{  &EKeys::Gamepad_RightThumbstick,    TEXT("RS")},
		{		  &EKeys::Gamepad_DPad_Up,    TEXT("Up")},
		{        &EKeys::Gamepad_DPad_Down,  TEXT("Down")},
		{        &EKeys::Gamepad_DPad_Left,  TEXT("Left")},
		{       &EKeys::Gamepad_DPad_Right, TEXT("Right")},
		{     &EKeys::Gamepad_Special_Left,  TEXT("View")},
		{    &EKeys::Gamepad_Special_Right,  TEXT("Menu")},
	};

	for (const FShortName& ShortName : ShortNames)
	{
		if (Key == *ShortName.Key)
		{
			return ShortName.Label;
		}
	}

	return Key.GetDisplayName(false).ToString();
}

FVA_ComboKeyLabel VA_ComboGraphPresentation::MakeKeyLabel(const UInputAction* Action, const UInputMappingContext* Context, EVA_ComboKeyDisplay KeyDisplay)
{
	FVA_ComboKeyLabel Label;
	if (!Action)
	{
		return Label;
	}

	if (KeyDisplay != EVA_ComboKeyDisplay::Action && Context)
	{
		const bool bGamepad = KeyDisplay == EVA_ComboKeyDisplay::Gamepad;
		for (const FEnhancedActionKeyMapping& Mapping : Context->GetMappings())
		{
			if (Mapping.Action != Action || !Mapping.Key.IsValid() || Mapping.Key.IsGamepadKey() != bGamepad)
			{
				continue;
			}

			if (Label.Text.IsEmpty())
			{
				Label.Text = GetKeyShortLabel(Mapping.Key);
				Label.bFaceButton = VA_ComboGraphPresentationPrivate::IsFaceButton(Mapping.Key);
			}
			else
			{
				++Label.NumMore;
			}
		}

		if (!Label.Text.IsEmpty())
		{
			return Label;
		}
		Label.bMissing = true;
	}

	Label.Text = GetActionLabel(*Action);
	Label.bAction = true;
	return Label;
}

FText VA_ComboGraphPresentation::MakeMappingList(const UInputAction* Action, const UInputMappingContext* Context)
{
	if (!Action)
	{
		return FText::GetEmpty();
	}

	if (!Context)
	{
		return FText::Format(LOCTEXT("NoContext", "{0}, no mapping context set"), FText::FromName(Action->GetFName()));
	}

	TArray<FText> KeyboardMouse;
	TArray<FText> Gamepad;
	for (const FEnhancedActionKeyMapping& Mapping : Context->GetMappings())
	{
		if (Mapping.Action == Action && Mapping.Key.IsValid())
		{
			(Mapping.Key.IsGamepadKey() ? Gamepad : KeyboardMouse).Add(Mapping.Key.GetDisplayName());
		}
	}

	const FText None = LOCTEXT("NoKey", "no key");
	const FText Separator = FText::FromString(TEXT(", "));
	return FText::Format(LOCTEXT("MappingList", "{0} in {1}\nKeyboard and mouse: {2}\nGamepad: {3}"), FText::FromName(Action->GetFName()),
		FText::FromName(Context->GetFName()), KeyboardMouse.IsEmpty() ? None : FText::Join(Separator, KeyboardMouse),
		Gamepad.IsEmpty() ? None : FText::Join(Separator, Gamepad));
}

FVA_ComboChipModel VA_ComboGraphPresentation::MakeChipModel(
	const FVA_NodeTransitionRule& Rule, const UInputMappingContext* Context, EVA_ComboKeyDisplay KeyDisplay)
{
	FVA_ComboChipModel Chip;
	Chip.Key = MakeKeyLabel(Rule.InputAction, Context, KeyDisplay);
	switch (Rule.Direction)
	{
		case EVA_ComboInputDirection::Neutral:
			Chip.Condition = TEXT("neutral");
			break;
		case EVA_ComboInputDirection::Forward:
			Chip.Condition = TEXT("fwd");
			break;
		case EVA_ComboInputDirection::Back:
			Chip.Condition = TEXT("back");
			break;
		case EVA_ComboInputDirection::Left:
			Chip.Condition = TEXT("left");
			break;
		case EVA_ComboInputDirection::Right:
			Chip.Condition = TEXT("right");
			break;
		default:
			break;
	}
	if (Rule.Direction != EVA_ComboInputDirection::Any && Rule.Direction != EVA_ComboInputDirection::Neutral
		&& Rule.DirectionSpace == EVA_ComboDirectionSpace::Target)
	{
		Chip.Condition = TEXT("tgt ") + Chip.Condition;
	}
	if (Rule.ModifierAction)
	{
		Chip.Condition += (Chip.Condition.IsEmpty() ? TEXT("with ") : TEXT(" with ")) + MakeKeyLabel(Rule.ModifierAction, Context, KeyDisplay).Text;
	}
	Chip.bAuto = !Rule.InputAction && !Rule.GameplayEvent.IsValid();
	Chip.bInterrupts = !Chip.bAuto && Rule.bTransitionInterrupts;
	Chip.bWindow = Chip.bInterrupts && Rule.bInterruptRequiresTransitionWindow;
	if (Rule.GameplayEvent.IsValid())
	{
		Chip.Event = FString::Printf(TEXT("EVT %s"), *VA_ComboGraphPresentationPrivate::LastTagPart(Rule.GameplayEvent));
	}
	return Chip;
}

FVA_ComboChipModel VA_ComboGraphPresentation::MakeChipModel(
	TConstArrayView<FVA_NodeTransitionRule> Rules, int32 RuleIndex, const UInputMappingContext* Context, EVA_ComboKeyDisplay KeyDisplay)
{
	const FVA_NodeTransitionRule& Rule = Rules[RuleIndex];
	FVA_ComboChipModel Chip = MakeChipModel(Rule, Context, KeyDisplay);
	if (!VA_GraphValidation::IsChargedAction(Rules, Rule.InputAction))
	{
		return Chip;
	}

	if (Rule.HoldTime <= 0.f)
	{
		Chip.Charge = TEXT("tap");
		return Chip;
	}

	TArray<float, TInlineAllocator<4>> HoldTimes;
	VA_GraphValidation::GetHoldTimes(Rules, Rule.InputAction, HoldTimes);
	Chip.Charge = FString::Printf(TEXT("hold %ss"), *FormatHoldTime(Rule.HoldTime));
	Chip.MeterCount = static_cast<uint8>(FMath::Min(HoldTimes.Num(), static_cast<int32>(MAX_uint8)));
	Chip.MeterRank = static_cast<uint8>(FMath::Min(HoldTimes.IndexOfByKey(Rule.HoldTime) + 1, static_cast<int32>(MAX_uint8)));
	return Chip;
}

FString VA_ComboGraphPresentation::FormatHoldTime(float Seconds)
{
	FString Text = FString::Printf(TEXT("%.2f"), Seconds);
	if (Text.EndsWith(TEXT("0")))
	{
		Text.LeftChopInline(1);
	}
	return Text;
}

FVA_ComboChipModel VA_ComboGraphPresentation::MakeStartChipModel(
	const UInputAction* ActivationInput, const UInputMappingContext* Context, EVA_ComboKeyDisplay KeyDisplay)
{
	FVA_ComboChipModel Chip;
	Chip.Key = MakeKeyLabel(ActivationInput, Context, KeyDisplay);
	Chip.Suffix = TEXT("start");
	return Chip;
}

FText VA_ComboGraphPresentation::MakeChipToolTip(TConstArrayView<FVA_NodeTransitionRule> Rules, int32 RuleIndex, const UInputMappingContext* Context)
{
	const FVA_NodeTransitionRule& Rule = Rules[RuleIndex];
	TArray<FText> Lines;
	if (Rule.InputAction)
	{
		Lines.Add(MakeMappingList(Rule.InputAction, Context));
	}
	if (Rule.GameplayEvent.IsValid())
	{
		Lines.Add(FText::Format(LOCTEXT("ChipEvent", "Event {0}"), FText::FromName(Rule.GameplayEvent.GetTagName())));
	}
	if (Rule.Direction == EVA_ComboInputDirection::Neutral)
	{
		Lines.Add(LOCTEXT("ChipNeutral", "No movement input"));
	}
	else if (Rule.Direction != EVA_ComboInputDirection::Any)
	{
		Lines.Add(FText::Format(LOCTEXT("ChipDirection", "Movement input {0}, relative to the {1}"), UEnum::GetDisplayValueAsText(Rule.Direction),
			Rule.DirectionSpace == EVA_ComboDirectionSpace::Target ? LOCTEXT("SpaceTarget", "target") : LOCTEXT("SpaceCamera", "camera")));
	}
	if (Rule.ModifierAction)
	{
		Lines.Add(FText::Format(LOCTEXT("ChipModifier", "While holding {0}"), MakeMappingList(Rule.ModifierAction, Context)));
	}

	const bool bTrigger = Rule.InputAction || Rule.GameplayEvent.IsValid();
	FText When = LOCTEXT("ChipNodeEnd", "taken when the node ends");
	if (bTrigger && Rule.bTransitionInterrupts)
	{
		When = Rule.bInterruptRequiresTransitionWindow ? LOCTEXT("ChipWindow", "needs the window, interrupts") : LOCTEXT("ChipInterrupts", "interrupts");
	}
	else if (!bTrigger)
	{
		When = LOCTEXT("ChipAuto", "no input or event, taken when the node ends");
	}

	if (!VA_GraphValidation::IsChargedAction(Rules, Rule.InputAction))
	{
		Lines.Add(FText::Format(LOCTEXT("ChipRule", "Transition {0}: {1}"), RuleIndex + 1, When));
		return FText::Join(FText::FromString(TEXT("\n")), Lines);
	}

	const auto HoldText = [](float HoldTime)
	{
		return HoldTime > 0.f ? FText::Format(LOCTEXT("HoldSeconds", "{0} s"), FText::FromString(FormatHoldTime(HoldTime))) : LOCTEXT("Tap", "tap");
	};
	Lines.Add(FText::Format(LOCTEXT("ChipChargedRule", "Transition {0}: {1}, {2}"), RuleIndex + 1,
		Rule.HoldTime > 0.f ? FText::Format(LOCTEXT("HoldLevel", "hold {0}"), HoldText(Rule.HoldTime)) : HoldText(0.f), When));

	TArray<float, TInlineAllocator<4>> HoldTimes;
	VA_GraphValidation::GetHoldTimes(Rules, Rule.InputAction, HoldTimes);
	TArray<FText> Levels;
	if (Rules.ContainsByPredicate([&Rule](const FVA_NodeTransitionRule& Other) { return Other.InputAction == Rule.InputAction && Other.HoldTime <= 0.f; }))
	{
		Levels.Add(HoldText(0.f));
	}
	for (const float HoldTime : HoldTimes)
	{
		Levels.Add(HoldText(HoldTime));
	}
	Lines.Add(FText::Format(LOCTEXT("ChargeLevels", "Charge levels: {0} on this node"), FText::Join(FText::FromString(TEXT(", ")), Levels)));
	return FText::Join(FText::FromString(TEXT("\n")), Lines);
}

FVA_ComboIssueSummary VA_ComboGraphPresentation::SummarizeIssues(TConstArrayView<FVA_GraphIssue> Issues)
{
	FVA_ComboIssueSummary Summary;
	Summary.Count = Issues.Num();
	Summary.bHasError = Issues.ContainsByPredicate([](const FVA_GraphIssue& Issue) { return Issue.Severity == EVA_GraphIssueSeverity::Error; });
	return Summary;
}

FText VA_ComboGraphPresentation::GetBadgeText(int32 Count)
{
	return FText::Format(LOCTEXT("Badge", "{0} {0}|plural(one=ISSUE,other=ISSUES)"), Count);
}

FLinearColor VA_ComboGraphPresentation::GetIssueColor(bool bError)
{
	return bError ? VA_ComboGraphColors::Error : VA_ComboGraphColors::Warning;
}

FLinearColor VA_ComboGraphPresentation::GetBadgeColor(bool bError)
{
	return bError ? VA_ComboGraphColors::Error : VA_ComboGraphColors::WarningBadge;
}

FLinearColor VA_ComboGraphPresentation::GetAccentColor(const FVA_ComboIssueSummary& Summary)
{
	return Summary.Count > 0 ? GetIssueColor(Summary.bHasError) : VA_ComboGraphColors::Accent;
}

FVA_ComboTimeline VA_ComboGraphPresentation::MakeTimeline(const UVA_GraphNodeInfo& Info)
{
	FVA_ComboTimeline Timeline;
	const UAnimMontage* Montage = Info.Montage;
	if (!Montage)
	{
		return Timeline;
	}

	// Notify times move to the play time of the played range they fall in, and notifies outside every played range are left out
	TArray<FVA_ComboHitWindow> HitWindows;
	FVA_ComboHitWindows::Get(Montage, HitWindows);
	TArray<FVector2f, TInlineAllocator<4>> Windows;
	TArray<FVector2f, TInlineAllocator<4>> Active;
	const float Played = UVA_GraphAsset::VisitPlayedRanges(*Montage, 0.f,
		[Montage, &HitWindows, &Windows, &Active, &Timeline](float RangeStart, float RangeEnd, float PlayedBefore)
		{
			const float Offset = PlayedBefore - RangeStart;
			for (const FVA_ComboHitWindow& HitWindow : HitWindows)
			{
				if (HitWindow.StartTime < RangeEnd && HitWindow.EndTime > RangeStart)
				{
					Active.Emplace(FMath::Max(HitWindow.StartTime, RangeStart) + Offset, FMath::Min(HitWindow.EndTime, RangeEnd) + Offset);
				}
			}
			for (const FAnimNotifyEvent& NotifyEvent : Montage->Notifies)
			{
				const float TriggerTime = NotifyEvent.GetTriggerTime();
				const UVA_AnimNotifyState_Tags* TagsNotify = Cast<UVA_AnimNotifyState_Tags>(NotifyEvent.NotifyStateClass);
				if (TagsNotify && TagsNotify->Tags.HasTagExact(VA_ComboSequencerTags::State_TransitionWindow))
				{
					if (TriggerTime < RangeEnd && NotifyEvent.GetEndTriggerTime() > RangeStart)
					{
						Windows.Emplace(FMath::Max(TriggerTime, RangeStart) + Offset, FMath::Min(NotifyEvent.GetEndTriggerTime(), RangeEnd) + Offset);
					}
				}
				else if (const UVA_AnimNotify_ComboEvent* EventNotify = Cast<UVA_AnimNotify_ComboEvent>(NotifyEvent.Notify))
				{
					if (TriggerTime >= RangeStart && TriggerTime < RangeEnd)
					{
						Timeline.Events.Emplace(TriggerTime + Offset, EventNotify->EventTag);
					}
				}
			}
		});

	VA_ComboGraphPresentationPrivate::JoinSpans(Windows, Timeline.Windows);
	VA_ComboGraphPresentationPrivate::JoinSpans(Active, Timeline.Active);

	const float Rate = UVA_GraphAsset::GetNodePlayRate(Info);
	Timeline.Length = Played / Rate;
	Timeline.BlendOutStart = UVA_GraphAsset::GetBlendOutStartTime(Montage, Rate);
	for (FVector2f& Window : Timeline.Windows)
	{
		Window /= Rate;
	}
	for (FVector2f& Span : Timeline.Active)
	{
		Span /= Rate;
	}
	for (TPair<float, FGameplayTag>& Event : Timeline.Events)
	{
		Event.Key /= Rate;
	}
	return Timeline;
}

FVA_ComboNodePresentation VA_ComboGraphPresentation::MakeNodePresentation(const UVA_GraphNodeInfo* Info, TConstArrayView<FVA_GraphIssue> NodeIssues)
{
	using namespace VA_ComboGraphPresentationPrivate;
	static uint32 NextVersion = 1;

	FVA_ComboNodePresentation Presentation;
	Presentation.Version = NextVersion++;
	Presentation.Issues = NodeIssues;
	Presentation.Issues.StableSort([](const FVA_GraphIssue& A, const FVA_GraphIssue& B) { return A.Severity > B.Severity; });
	Presentation.Summary = SummarizeIssues(NodeIssues);
	Presentation.BadgeText = GetBadgeText(Presentation.Summary.Count);
	if (!Info)
	{
		return Presentation;
	}

	Presentation.Title = Info->NodeName.IsNone() ? LOCTEXT("ComboNode", "Combo Node") : FText::FromName(Info->NodeName);
	Presentation.Speed = Speed(Info->Speed);
	Presentation.Timeline = MakeTimeline(*Info);
	Presentation.Montage = Info->Montage ? FText::FromName(Info->Montage->GetFName()) : LOCTEXT("NoMontage", "no montage");
	Presentation.Length = Info->Montage ? Seconds(Presentation.Timeline.Length) : FText::GetEmpty();

	const FVA_ComboTimeline& Timeline = Presentation.Timeline;
	if (!Timeline.Windows.IsEmpty() && Timeline.Length > 0.f)
	{
		const FVector2f Percent = Timeline.Windows[0] / Timeline.Length * 100.f;
		Presentation.Flags.Add(FText::Format(LOCTEXT("WindowFlag", "WIN {0}-{1}%"), FMath::RoundToInt(Percent.X), FMath::RoundToInt(Percent.Y)));
	}
	for (const TEnumAsByte<EMovementMode>& Mode : Info->MovementModeFilter)
	{
		Presentation.Flags.Add(FText::FromString(MovementFlag(Mode)));
	}
	if (Info->bRequiresTarget)
	{
		Presentation.Flags.Add(LOCTEXT("TargetFlag", "TARGET"));
	}
	const UVA_GraphNodeInfo* Defaults = GetDefault<UVA_GraphNodeInfo>();
	if (Info->TargetSelectionWeights.WarpMaxDistance != Defaults->TargetSelectionWeights.WarpMaxDistance)
	{
		Presentation.Flags.Add(FText::Format(LOCTEXT("WarpFlag", "WARP {0}"), FMath::RoundToInt(Info->TargetSelectionWeights.WarpMaxDistance)));
	}
	return Presentation;
}

FVA_ComboTooltipContent VA_ComboGraphPresentation::MakeTooltipContent(const FVA_ComboTooltipInput& Input)
{
	using namespace VA_ComboGraphPresentationPrivate;

	FVA_ComboTooltipContent Content;
	Content.Problems = Input.Issues;
	Content.Problems.StableSort([](const FVA_GraphIssue& A, const FVA_GraphIssue& B) { return A.Severity > B.Severity; });

	const UVA_GraphNodeInfo* Info = Input.Info;
	if (!Info)
	{
		return Content;
	}

	const UVA_GraphNodeInfo* Defaults = GetDefault<UVA_GraphNodeInfo>();
	Content.Title = Info->NodeName.IsNone() ? LOCTEXT("ComboNode", "Combo Node") : FText::FromName(Info->NodeName);
	Content.Executor = Info->ExecutionSettings ? Info->ExecutionSettings->GetClass()->GetDisplayNameText() : LOCTEXT("MontageExecutor", "Montage executor");
	Content.Timeline = MakeTimeline(*Info);

	const FVA_ComboTimeline& Timeline = Content.Timeline;
	if (const UAnimMontage* Montage = Info->Montage)
	{
		AddRow(Content.Montage, LOCTEXT("MontageRow", "Montage"), FText::FromName(Montage->GetFName()));
		if (const USkeleton* Skeleton = Montage->GetSkeleton())
		{
			AddRow(Content.Montage, LOCTEXT("SkeletonRow", "Skeleton"), FText::FromName(Skeleton->GetFName()));
		}

		FText Plays = FText::Format(LOCTEXT("PlaysRow", "{0} at {1}"), Seconds(Timeline.Length), Speed(Info->Speed));
		if (!FMath::IsNearlyEqual(Info->Speed, 1.f))
		{
			Plays = FText::Format(LOCTEXT("PlaysAtOne", "{0} ({1} at x1)"), Plays, Seconds(Timeline.Length * Info->Speed));
		}
		AddRow(Content.Montage, LOCTEXT("PlaysLabel", "Plays"), Plays);

		AddRow(Content.Montage, LOCTEXT("WindowLabel", "Window"),
			Timeline.Windows.IsEmpty() ? LOCTEXT("NoWindow", "none")
									   : JoinTexts(Timeline.Windows, [](const FVector2f& Window)
											 { return FText::Format(LOCTEXT("WindowRange", "{0} to {1}"), Seconds(Window.X), Seconds(Window.Y)); }));
		if (!Timeline.Events.IsEmpty())
		{
			AddRow(Content.Montage, LOCTEXT("EventsLabel", "Events"),
				JoinTexts(Timeline.Events, [](const TPair<float, FGameplayTag>& Event)
					{ return FText::Format(LOCTEXT("EventAt", "{0} at {1}"), FText::FromName(Event.Value.GetTagName()), Seconds(Event.Key)); }));
		}
		AddRow(Content.Montage, LOCTEXT("BlendsOutLabel", "Blends out"), FText::Format(LOCTEXT("BlendsOutFrom", "from {0}"), Seconds(Timeline.BlendOutStart)));
		if (Montage->HasRootMotion())
		{
			AddRow(Content.Montage, LOCTEXT("RootMotionLabel", "Root motion"), LOCTEXT("Yes", "yes"));
		}
	}
	else
	{
		AddRow(Content.Montage, LOCTEXT("MontageRow", "Montage"), LOCTEXT("NoMontageValue", "none"));
	}
	if (!FMath::IsNearlyEqual(Info->ChargePressLead, Defaults->ChargePressLead))
	{
		AddRow(Content.Montage, LOCTEXT("ChargeLabel", "Charge"),
			FText::Format(LOCTEXT("ChargePressLead", "a press counts from {0} before the start"), Seconds(Info->ChargePressLead)));
	}
	if (Info->InputBufferTime >= 0.f)
	{
		AddRow(Content.Montage, LOCTEXT("BufferLabel", "Buffer"),
			FText::Format(LOCTEXT("InputBufferTime", "a press counts from {0} before the window or the node end"), Seconds(Info->InputBufferTime)));
	}

	for (int32 RuleIndex = 0; RuleIndex < Info->Transitions.Num(); ++RuleIndex)
	{
		const FVA_NodeTransitionRule& Rule = Info->Transitions[RuleIndex];
		FVA_ComboTooltipRule& Row = Content.Rules.AddDefaulted_GetRef();
		Row.Number = RuleIndex + 1;
		Row.Chip = MakeChipModel(Info->Transitions, RuleIndex, Input.KeyContext, Input.KeyDisplay);

		TArray<FText> Conditions;
		if (Row.Chip.bInterrupts)
		{
			Conditions.Add(Row.Chip.bWindow ? LOCTEXT("CondWindow", "window, interrupts") : LOCTEXT("CondInterrupts", "interrupts"));
		}
		else
		{
			Conditions.Add(LOCTEXT("CondNodeEnd", "at the node end"));
		}
		for (const FGameplayTag& Tag : Rule.OwnerMustHaveTags)
		{
			Conditions.Add(FText::Format(LOCTEXT("CondNeedsTag", "needs tag {0}"), FText::FromName(Tag.GetTagName())));
		}
		for (const FGameplayTag& Tag : Rule.OwnerMustNotHaveTags)
		{
			Conditions.Add(FText::Format(LOCTEXT("CondBlockedByTag", "blocked by tag {0}"), FText::FromName(Tag.GetTagName())));
		}
		const int32 NumValidators =
			Algo::CountIf(Rule.TransitionValidators, [](const TObjectPtr<UVA_TransitionValidator>& Validator) { return Validator != nullptr; });
		if (NumValidators > 0)
		{
			Conditions.Add(FText::Format(LOCTEXT("CondValidators", "{0} {0}|plural(one=validator,other=validators)"), NumValidators));
		}
		Row.Conditions = FText::Join(FText::FromString(TEXT(", ")), Conditions);

		const bool bLinked = Input.RuleTargets.IsValidIndex(RuleIndex) && !Input.RuleTargets[RuleIndex].IsEmpty();
		Row.Target = bLinked ? Input.RuleTargets[RuleIndex] : LOCTEXT("NotConnected", "not connected");
		Row.bTargetMissing = !bLinked;
	}

	if (!Info->MovementModeFilter.IsEmpty())
	{
		AddRow(Content.Movement, LOCTEXT("AllowedIn", "Allowed in"),
			JoinTexts(Info->MovementModeFilter, [](const TEnumAsByte<EMovementMode>& Mode) { return MovementModeName(Mode); }));
	}
	if (Info->MovementMode != Defaults->MovementMode)
	{
		AddRow(Content.Movement, LOCTEXT("During", "During"), MovementModeName(Info->MovementMode));
	}
	if (Info->MovementModeOnEnd != Defaults->MovementModeOnEnd)
	{
		AddRow(Content.Movement, LOCTEXT("After", "After"), MovementModeName(Info->MovementModeOnEnd));
	}

	const FVA_TargetingWeights& Weights = Info->TargetSelectionWeights;
	if (!IsSameStruct(Weights, Defaults->TargetSelectionWeights))
	{
		const FText Strategy = StaticEnum<EVA_TargetSelectionStrategy>()->GetDisplayNameTextByValue(static_cast<int64>(Weights.Strategy));
		AddRow(Content.TargetAndWarp, LOCTEXT("PickBy", "Pick by"),
			FText::Format(LOCTEXT("PickByValue", "{0}, up to {1} cm, warp max {2} cm"), Strategy, FMath::RoundToInt(Weights.MaxTargetDistance),
				FMath::RoundToInt(Weights.WarpMaxDistance)));
	}
	if (!IsSameStruct(Info->WarpTargetComputation, Defaults->WarpTargetComputation))
	{
		const FVA_WarpTargetComputationStrategy& Warp = Info->WarpTargetComputation;
		const FText Mode = StaticEnum<EVA_WarpTargetComputationMode>()->GetDisplayNameTextByValue(static_cast<int64>(Warp.Strategy));
		AddRow(Content.TargetAndWarp, LOCTEXT("Warp", "Warp"),
			FText::Format(LOCTEXT("WarpValue", "{0}, {1} cm off, {2} deg"), Mode, FMath::RoundToInt(Warp.OffsetFromTarget),
				FMath::RoundToInt(Warp.TargetRelativeYawAngle)));
	}
	if (Info->bRequiresTarget)
	{
		AddRow(Content.TargetAndWarp, LOCTEXT("Target", "Target"), LOCTEXT("Required", "required"));
	}

	const auto ChannelName = [](const TEnumAsByte<ECollisionChannel>& Channel)
	{
		return StaticEnum<ECollisionChannel>()->GetDisplayNameTextByValue(Channel);
	};
	if (!Info->CollisionChannelsToIgnore.IsEmpty())
	{
		AddRow(Content.Collision, LOCTEXT("SelfIgnores", "Self ignores"), JoinTexts(Info->CollisionChannelsToIgnore, ChannelName));
	}
	if (!Info->TargetCollisionChannelsToIgnore.IsEmpty())
	{
		AddRow(Content.Collision, LOCTEXT("TargetIgnores", "Target ignores"), JoinTexts(Info->TargetCollisionChannelsToIgnore, ChannelName));
	}

	if (Input.bBreakpoint)
	{
		AddRow(Content.Debug, LOCTEXT("BreakpointRow", "Breakpoint"), LOCTEXT("BreakpointSet", "set"));
	}
	const FString Guid = Info->NodeGuid.ToString();
	AddRow(Content.Debug, LOCTEXT("NodeId", "Node id"), FText::FromString(Guid.Left(4) + TEXT("...") + Guid.Right(4)));
	return Content;
}

TArray<FVA_ComboTooltipSectionRow, TInlineAllocator<2>> VA_ComboGraphPresentation::GetTooltipSectionRows(const FVA_ComboTooltipContent& Content)
{
	TArray<EVA_ComboTooltipSection, TInlineAllocator<4>> Visible;
	const TPair<EVA_ComboTooltipSection, const TArray<FVA_ComboTooltipRow>*> Sections[] = {
		{     EVA_ComboTooltipSection::Movement,      &Content.Movement},
		{EVA_ComboTooltipSection::TargetAndWarp, &Content.TargetAndWarp},
		{    EVA_ComboTooltipSection::Collision,     &Content.Collision},
		{        EVA_ComboTooltipSection::Debug,         &Content.Debug},
	};
	for (const TPair<EVA_ComboTooltipSection, const TArray<FVA_ComboTooltipRow>*>& Section : Sections)
	{
		if (!Section.Value->IsEmpty())
		{
			Visible.Add(Section.Key);
		}
	}

	TArray<FVA_ComboTooltipSectionRow, TInlineAllocator<2>> Rows;
	for (int32 Index = 0; Index < Visible.Num(); Index += 2)
	{
		Rows.Emplace(Visible[Index], Visible.IsValidIndex(Index + 1) ? Visible[Index + 1] : EVA_ComboTooltipSection::None);
	}
	return Rows;
}

FVector2f VA_ComboGraphPresentation::PlaceChip(
	const FVector2f& Size, const FVector2f& Start, const FVector2f& End, const FVector2f& Tangent, TConstArrayView<FSlateRect> Obstacles, float Gap)
{
	const FVector2f Half = Size * 0.5f;
	const auto IsClear = [&Half, &Obstacles](const FVector2f& Center)
	{
		const FSlateRect Rect(Center - Half, Center + Half);
		return !Obstacles.ContainsByPredicate([&Rect](const FSlateRect& Obstacle) { return FSlateRect::DoRectanglesIntersect(Rect, Obstacle); });
	};
	const auto PointAt = [&](float Alpha)
	{
		return FMath::CubicInterp(Start, Tangent, End, Tangent, Alpha);
	};

	// Along the wire, nearest its midpoint first
	for (int32 StepIndex = 0; StepIndex <= 8; ++StepIndex)
	{
		for (const float Sign : {1.f, -1.f})
		{
			const FVector2f Center = PointAt(0.5f + Sign * 0.05f * StepIndex);
			if (IsClear(Center))
			{
				return Center;
			}
		}
	}

	// A short wire: just above or below an obstacle in the chip's column, nearest the midpoint
	const FVector2f Mid = PointAt(0.5f);
	FVector2f Best = Mid;
	float BestDistance = TNumericLimits<float>::Max();
	for (const FSlateRect& Obstacle : Obstacles)
	{
		if (Obstacle.Right < Mid.X - Half.X || Obstacle.Left > Mid.X + Half.X)
		{
			continue;
		}

		for (const float Y : {Obstacle.Top - Gap - Half.Y, Obstacle.Bottom + Gap + Half.Y})
		{
			const float Distance = FMath::Abs(Y - Mid.Y);
			if (Distance < BestDistance && IsClear(FVector2f(Mid.X, Y)))
			{
				Best = FVector2f(Mid.X, Y);
				BestDistance = Distance;
			}
		}
	}
	return Best;
}

FSlateFontInfo VA_ComboGraphPresentation::GetFont(const TCHAR* Style, float Size)
{
	return FCoreStyle::GetDefaultFontStyle(Style, Size);
}

FSlateFontInfo VA_ComboGraphPresentation::GetMonoFont(float Size, bool bBold)
{
	// The default mono typeface has no bold face, so bold mono text uses the bold default font
	return FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Mono"), Size);
}

const FSlateBrush* VA_ComboGraphPresentation::GetRoundedBrush(float Radius)
{
	static TMap<int32, TUniquePtr<FSlateRoundedBoxBrush>> Brushes;
	const int32 Key = FMath::RoundToInt(Radius * 2.f);
	TUniquePtr<FSlateRoundedBoxBrush>& Brush = Brushes.FindOrAdd(Key);
	if (!Brush)
	{
		Brush = MakeUnique<FSlateRoundedBoxBrush>(FLinearColor::White, Key * 0.5f);
	}
	return Brush.Get();
}

const FSlateBrush* VA_ComboGraphPresentation::GetRoundedOutlineBrush(float Radius, float Width, const FLinearColor& Color)
{
	// Callers pass a few fixed radii, widths and colours, and opacity has 17 steps, so the map stays small
	static TMap<uint64, TUniquePtr<FSlateRoundedBoxBrush>> Brushes;
	const uint64 RadiusKey = static_cast<uint64>(FMath::RoundToInt(Radius * 2.f));
	const uint64 WidthKey = static_cast<uint64>(FMath::RoundToInt(Width * 2.f));
	const uint64 OpacityKey = static_cast<uint64>(FMath::Clamp(FMath::RoundToInt(Color.A * 16.f), 0, 16));
	const uint64 ColorKey = Color.CopyWithNewOpacity(1.f).ToFColor(false).ToPackedRGBA() >> 8;
	TUniquePtr<FSlateRoundedBoxBrush>& Brush = Brushes.FindOrAdd((RadiusKey << 48) | (WidthKey << 36) | (OpacityKey << 28) | ColorKey);
	if (!Brush)
	{
		Brush = MakeUnique<FSlateRoundedBoxBrush>(FLinearColor::Transparent, RadiusKey * 0.5f, Color.CopyWithNewOpacity(OpacityKey / 16.f), WidthKey * 0.5f);
	}
	return Brush.Get();
}

TSharedRef<SWidget> VA_ComboGraphPresentation::MakeMontageThumbnail(UAnimMontage* Montage, uint32 Resolution)
{
	FAssetThumbnailConfig Config;
	Config.ShowAssetColor = false;
	Config.AllowAssetSpecificThumbnailOverlay = false;
	Config.AllowAssetStatusThumbnailOverlay = false;
	const TSharedRef<FAssetThumbnail> Thumbnail =
		MakeShared<FAssetThumbnail>(Montage, Resolution, Resolution, UThumbnailManager::Get().GetSharedThumbnailPool());
	return Thumbnail->MakeThumbnailWidget(Config);
}

TOptional<double> VA_ComboGraphPresentation::PulseTimeOverride;

void VA_ComboGraphPresentation::PaintNodeFrame(
	const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FVA_ComboNodeFrame& Frame, double Time)
{
	using namespace VA_ComboGraphColors;

	// Outlines sit outside the node body, which paints over LayerId. A rounded box draws its outline inside its bounds.
	const FVector2f Size = Geometry.GetLocalSize();
	const auto Ring = [&](float Inflate, float Width, const FLinearColor& Color, float Opacity)
	{
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
			Geometry.ToPaintGeometry(Size + FVector2f(2.f * Inflate), FSlateLayoutTransform(FVector2f(-Inflate))),
			GetRoundedOutlineBrush(5.f + Inflate, Width, Color.CopyWithNewOpacity(Opacity)), ESlateDrawEffect::None, FLinearColor::Transparent);
	};

	// A CSS box-shadow blur, approximated by rings that fade outwards. Spread is fixed, so the brushes are reused.
	const auto Glow = [&](float Spread, const FLinearColor& Color, float Opacity)
	{
		constexpr int32 NumRings = 6;
		for (int32 RingIndex = 1; RingIndex <= NumRings; ++RingIndex)
		{
			const float Fraction = static_cast<float>(RingIndex) / NumRings;
			Ring(Spread * Fraction, Spread / NumRings + 1.f, Color, Opacity * FMath::Square(1.f - Fraction + 1.f / NumRings) * 0.5f);
		}
	};

	if (Frame.bPausedHere)
	{
		// box-shadow: 0 0 0 2px bp, 0 0 18px rgba(229, 57, 53, .6)
		Glow(18.f, Breakpoint, 0.6f);
		Ring(2.f, 2.f, Breakpoint, 1.f);
	}
	else if (Frame.bRunning)
	{
		// box-shadow: 0 0 0 2px run, 0 0 16px rgba(42, 212, 255, .55)
		Glow(16.f, Running, 0.55f);
		Ring(2.f, 2.f, Running, 1.f);
	}
	else if (Frame.Issues.Count > 0)
	{
		// warnpulse, 1.6 s ease-in-out: from a 1 px outline at .35 to a 2 px outline with a 22 px glow at .85, and back
		const float Phase = static_cast<float>(FMath::Fmod(PulseTimeOverride.Get(Time), 1.6) / 1.6);
		const float Strength = 0.5f - 0.5f * FMath::Cos(2.f * UE_PI * Phase);
		const FLinearColor Color = VA_ComboGraphPresentation::GetIssueColor(Frame.Issues.bHasError);
		Glow(22.f, Color, 0.85f * Strength);
		Ring(1.f, 1.f, Color, FMath::Lerp(0.35f, 1.f, Strength));
		Ring(2.f, 1.f, Color, Strength);
	}

	if (Frame.bSelected)
	{
		// outline: 2px solid sel, outline-offset 3px
		Ring(5.f, 2.f, Selected, 1.f);
	}
}

#undef LOCTEXT_NAMESPACE
