// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "GameplayTagContainer.h"
#include "Graph/VA_GraphValidation.h"
#include "Layout/SlateRect.h"
#include "VA_ComboEditorSettings.h"

class FSlateWindowElementList;
class SWidget;
class UAnimMontage;
class UInputAction;
class UInputMappingContext;
class UVA_GraphNodeInfo;
struct FGeometry;
struct FKey;
struct FSlateBrush;
struct FVA_NodeTransitionRule;

// Colours and sizes of the combo graph editor, taken from the mockups in Saved/Design (VA_ComboNodeStyle_A1Wire, VA_ComboNodeTooltip)
namespace VA_ComboGraphColors
{
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor NodeBody;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor NodeBorder;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor Accent;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor Title;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor TagText;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor TagBack;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor Mono;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor Dim;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor FlagText;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor FlagBack;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor StripBack;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor Window;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor Event;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor BlendOut;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor Running;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor Selected;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor Breakpoint;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor PausedArrow;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor Warning;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor WarningBadge;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor Error;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor PinNumber;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor Wire;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor ChipBack;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor ChipBorder;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor ChipText;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor KeyBack;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor KeyText;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor ActionBack;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor ActionText;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor MoreKeys;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor Interrupt;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor EventText;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor AutoText;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor AutoBack;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor ChargeOn;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor ChargeOff;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor StartText;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor TerminalBack;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor StartBorder;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor EndText;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor EndBorder;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor HopBack;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor HopBorder;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor HopText;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor TooltipBack;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor TooltipBorder;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor TooltipLabel;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor TooltipValue;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor TooltipRule;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor TooltipLine;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor ExecutorText;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor WarningBack;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor WarningText;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor ErrorBack;
	VA_COMBOSEQUENCEREDITOR_API extern const FLinearColor ErrorText;
} // namespace VA_ComboGraphColors

// A key or action as a chip shows it
struct FVA_ComboKeyLabel
{
	FString Text;

	// Further keys of the same device, shown as "+N"
	int32 NumMore = 0;

	// The text is the action name
	bool bAction = false;

	// A gamepad face button, drawn as a round button
	bool bFaceButton = false;

	// The device mode found no key for the action, so the text is the action name
	bool bMissing = false;
};

// What a rule's wire chip shows. Hold times and charge levels come with step 5.
struct FVA_ComboChipModel
{
	// Text is empty for a rule without input
	FVA_ComboKeyLabel Key;

	// The direction and modifier conditions, "fwd", "tgt back" or "neutral", then "with" and the modifier's key. Empty without them.
	FString Condition;

	// "EVT" and the last part of the event tag, empty without an event
	FString Event;

	// Text after the key, "start" on the Start node's chip
	FString Suffix;

	// "tap" or "hold 0.5s" for a rule of an action with charge levels on its node, empty otherwise
	FString Charge;

	// The charge meter: MeterCount bars, one per hold time of the action on the node, lit up to the rule's level. 0 bars for a tap.
	uint8 MeterRank = 0;
	uint8 MeterCount = 0;

	bool bAuto = false;
	bool bWindow = false;
	bool bInterrupts = false;

	// The worst issue validation reported for the rule
	TOptional<EVA_GraphIssueSeverity> Issue;
};

struct FVA_ComboIssueSummary
{
	int32 Count = 0;
	bool bHasError = false;
};

// Play seconds from the node start at the node speed, along the sections the node plays from the montage start, as the runtime's timing
// functions measure them. Length is the play time of those sections, and a window that spans two of them is one window. Active holds the
// hit windows (FVA_ComboHitWindows), joined the same way.
struct FVA_ComboTimeline
{
	float Length = 0.f;
	float BlendOutStart = 0.f;
	TArray<FVector2f, TInlineAllocator<2>> Windows;
	TArray<FVector2f, TInlineAllocator<2>> Active;
	TArray<TPair<float, FGameplayTag>, TInlineAllocator<4>> Events;
};

// What a node widget shows, rebuilt after each live validation so widgets read it without rebuilding themselves
struct FVA_ComboNodePresentation
{
	FText Title;
	FText Speed;
	FText Montage;
	FText Length;
	TArray<FText, TInlineAllocator<4>> Flags;
	FVA_ComboTimeline Timeline;

	// The node's issues, errors first
	TArray<FVA_GraphIssue> Issues;
	FVA_ComboIssueSummary Summary;
	FText BadgeText;

	// Changes with every rebuild, so caches built from this can tell they are stale
	uint32 Version = 0;
};

struct FVA_ComboTooltipRow
{
	FText Label;
	FText Value;
};

struct FVA_ComboTooltipRule
{
	int32 Number = 0;
	FVA_ComboChipModel Chip;
	FText Conditions;
	FText Target;
	bool bTargetMissing = false;
};

// The node hover tooltip's content. Fields at their defaults are left out.
struct FVA_ComboTooltipContent
{
	FText Title;
	FText Executor;
	TArray<FVA_ComboTooltipRow> Montage;
	FVA_ComboTimeline Timeline;
	TArray<FVA_ComboTooltipRule> Rules;
	TArray<FVA_ComboTooltipRow> Movement;
	TArray<FVA_ComboTooltipRow> TargetAndWarp;
	TArray<FVA_ComboTooltipRow> Collision;
	TArray<FVA_ComboTooltipRow> Debug;

	// Errors first
	TArray<FVA_GraphIssue> Problems;
};

// The sections of the tooltip's lower grid, in their display order
enum class EVA_ComboTooltipSection : uint8
{
	None,
	Movement,
	TargetAndWarp,
	Collision,
	Debug
};

// A row of the tooltip's lower grid. Second is None when First spans the row.
using FVA_ComboTooltipSectionRow = TPair<EVA_ComboTooltipSection, EVA_ComboTooltipSection>;

struct FVA_ComboTooltipInput
{
	const UVA_GraphNodeInfo* Info = nullptr;

	// Per rule, the linked node's name, empty when the output has no link
	TConstArrayView<FText> RuleTargets;
	TConstArrayView<FVA_GraphIssue> Issues;
	const UInputMappingContext* KeyContext = nullptr;
	EVA_ComboKeyDisplay KeyDisplay = EVA_ComboKeyDisplay::Action;
	bool bBreakpoint = false;
};

// The node frame's state: outline, glow and pulse
struct FVA_ComboNodeFrame
{
	FVA_ComboIssueSummary Issues;
	bool bSelected = false;
	bool bRunning = false;
	bool bPausedHere = false;
};

namespace VA_ComboGraphPresentation
{
	// The action's name without the IA_ prefix
	VA_COMBOSEQUENCEREDITOR_API FString GetActionLabel(const UInputAction& Action);

	// LMB, RMB, A, B, X, Y, LB, RT and the like, otherwise the key's short display name
	VA_COMBOSEQUENCEREDITOR_API FString GetKeyShortLabel(const FKey& Key);

	VA_COMBOSEQUENCEREDITOR_API FVA_ComboKeyLabel MakeKeyLabel(const UInputAction* Action, const UInputMappingContext* Context, EVA_ComboKeyDisplay KeyDisplay);

	// Every key the context maps to the action, by device
	VA_COMBOSEQUENCEREDITOR_API FText MakeMappingList(const UInputAction* Action, const UInputMappingContext* Context);

	VA_COMBOSEQUENCEREDITOR_API FVA_ComboChipModel MakeChipModel(
		const FVA_NodeTransitionRule& Rule, const UInputMappingContext* Context, EVA_ComboKeyDisplay KeyDisplay);

	// The chip of Rules[RuleIndex] with its charge level among the node's other rules
	VA_COMBOSEQUENCEREDITOR_API FVA_ComboChipModel MakeChipModel(
		TConstArrayView<FVA_NodeTransitionRule> Rules, int32 RuleIndex, const UInputMappingContext* Context, EVA_ComboKeyDisplay KeyDisplay);

	// Seconds with one or two decimals: "0.5", "1.0", "0.25"
	VA_COMBOSEQUENCEREDITOR_API FString FormatHoldTime(float Seconds);

	// The Start node's chip: the asset's activation input
	VA_COMBOSEQUENCEREDITOR_API FVA_ComboChipModel MakeStartChipModel(
		const UInputAction* ActivationInput, const UInputMappingContext* Context, EVA_ComboKeyDisplay KeyDisplay);

	// The text a chip's hover tooltip shows for Rules[RuleIndex], with the action's charge levels on the node
	VA_COMBOSEQUENCEREDITOR_API FText MakeChipToolTip(TConstArrayView<FVA_NodeTransitionRule> Rules, int32 RuleIndex, const UInputMappingContext* Context);

	VA_COMBOSEQUENCEREDITOR_API FVA_ComboIssueSummary SummarizeIssues(TConstArrayView<FVA_GraphIssue> Issues);

	// "1 ISSUE" or "N ISSUES"
	VA_COMBOSEQUENCEREDITOR_API FText GetBadgeText(int32 Count);
	VA_COMBOSEQUENCEREDITOR_API FLinearColor GetIssueColor(bool bError);

	// The "N ISSUES" badge: red for errors, dark amber for warnings
	VA_COMBOSEQUENCEREDITOR_API FLinearColor GetBadgeColor(bool bError);

	// The left accent stripe: amber, or the worst issue's colour
	VA_COMBOSEQUENCEREDITOR_API FLinearColor GetAccentColor(const FVA_ComboIssueSummary& Summary);

	VA_COMBOSEQUENCEREDITOR_API FVA_ComboTimeline MakeTimeline(const UVA_GraphNodeInfo& Info);

	// Info is null for Start, End and transition nodes
	VA_COMBOSEQUENCEREDITOR_API FVA_ComboNodePresentation MakeNodePresentation(const UVA_GraphNodeInfo* Info, TConstArrayView<FVA_GraphIssue> NodeIssues);

	VA_COMBOSEQUENCEREDITOR_API FVA_ComboTooltipContent MakeTooltipContent(const FVA_ComboTooltipInput& Input);

	// The sections with rows, in order, two per grid row. A last section without a partner spans its row.
	VA_COMBOSEQUENCEREDITOR_API TArray<FVA_ComboTooltipSectionRow, TInlineAllocator<2>> GetTooltipSectionRows(const FVA_ComboTooltipContent& Content);

	// Where a wire's chip of Size goes: on the wire nearest its midpoint where the chip overlaps no obstacle, else straight above or below the midpoint,
	// clear of the obstacles with Gap to spare. Points and sizes share one space. Tangent is the spline tangent at both ends.
	VA_COMBOSEQUENCEREDITOR_API FVector2f PlaceChip(
		const FVector2f& Size, const FVector2f& Start, const FVector2f& End, const FVector2f& Tangent, TConstArrayView<FSlateRect> Obstacles, float Gap);

	// Fonts of the mockups: Segoe UI maps to the default font, Consolas to Mono
	VA_COMBOSEQUENCEREDITOR_API FSlateFontInfo GetFont(const TCHAR* Style, float Size);
	VA_COMBOSEQUENCEREDITOR_API FSlateFontInfo GetMonoFont(float Size, bool bBold = false);

	// White rounded boxes that callers tint. Radius is in layout units.
	VA_COMBOSEQUENCEREDITOR_API const FSlateBrush* GetRoundedBrush(float Radius);

	// A rounded outline in Color, its opacity rounded to sixteenths. Slate takes an outline's colour from the brush and fills the box with the draw
	// tint, so draw it with a transparent tint.
	VA_COMBOSEQUENCEREDITOR_API const FSlateBrush* GetRoundedOutlineBrush(float Radius, float Width, const FLinearColor& Color);

	// The montage thumbnail from the shared editor pool, without the asset colour strip and overlays
	VA_COMBOSEQUENCEREDITOR_API TSharedRef<SWidget> MakeMontageThumbnail(UAnimMontage* Montage, uint32 Resolution);

	// Test seam: while set, the issue pulse uses this time in seconds instead of the Time passed to PaintNodeFrame, so captures show a fixed phase
	VA_COMBOSEQUENCEREDITOR_API extern TOptional<double> PulseTimeOverride;

	// Paints the outline, glow and issue pulse around a node body of Geometry's size into LayerId. Time drives the pulse.
	VA_COMBOSEQUENCEREDITOR_API void PaintNodeFrame(
		const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FVA_ComboNodeFrame& Frame, double Time);
} // namespace VA_ComboGraphPresentation
