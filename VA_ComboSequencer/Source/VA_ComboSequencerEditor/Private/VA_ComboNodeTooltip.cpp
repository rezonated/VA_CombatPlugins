// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboNodeTooltip.h"

#include "EdGraph/EdGraphPin.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Styling/CoreStyle.h"
#include "VA_ComboEditorSettings.h"
#include "VA_ComboTimelineStrip.h"
#include "VA_EdGraphNode.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCanvas.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SVA_ComboNodeTooltip"

TWeakPtr<SVA_ComboNodeTooltip> SVA_ComboNodeTooltip::LastOpened;

namespace VA_ComboNodeTooltipPrivate
{
	using namespace VA_ComboGraphColors;
	using namespace VA_ComboGraphPresentation;

	constexpr float Width = 560.f;
	constexpr float StripWidth = Width - 24.f;

	TSharedRef<SWidget> Line()
	{
		return SNew(SBox).HeightOverride(1.f)[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"))).BorderBackgroundColor(TooltipLine)];
	}

	TSharedRef<SWidget> SectionTitle(const FText& InTitle)
	{
		FSlateFontInfo Font = GetFont(TEXT("Bold"), 7.5f);
		Font.LetterSpacing = 100;
		return SNew(STextBlock).Text(InTitle).Font(Font).ColorAndOpacity(FLinearColor(FColor(0x8f, 0x96, 0x9e)));
	}

	TSharedRef<SWidget> Rows(const TArray<FVA_ComboTooltipRow>& InRows, float LabelWidth)
	{
		const TSharedRef<SGridPanel> Grid = SNew(SGridPanel).FillColumn(1, 1.f);
		for (int32 RowIndex = 0; RowIndex < InRows.Num(); ++RowIndex)
		{
			Grid->AddSlot(0, RowIndex)
				.Padding(0.f, 1.5f, 10.f, 1.5f)[SNew(SBox).WidthOverride(
					LabelWidth)[SNew(STextBlock).Text(InRows[RowIndex].Label).Font(GetFont(TEXT("Regular"), 8.5f)).ColorAndOpacity(TooltipLabel)]];
			Grid->AddSlot(1, RowIndex)
				.Padding(0.f, 1.5f)[SNew(STextBlock).Text(InRows[RowIndex].Value).Font(GetMonoFont(8.f)).ColorAndOpacity(TooltipValue).AutoWrapText(true)];
		}
		return Grid;
	}

	// A section with a title and rows, or nothing when every field is at its default
	TSharedRef<SWidget> Section(const FText& InTitle, const TArray<FVA_ComboTooltipRow>& InRows)
	{
		if (InRows.IsEmpty())
		{
			return SNullWidget::NullWidget;
		}
		// clang-format off
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 4.f)[SectionTitle(InTitle)]
			+ SVerticalBox::Slot().AutoHeight()[Rows(InRows, 92.f)];
		// clang-format on
	}

	TSharedRef<SWidget> ChipWidget(const FVA_ComboChipModel& Chip)
	{
		const TSharedRef<SHorizontalBox> Box = SNew(SHorizontalBox);
		if (!Chip.Key.Text.IsEmpty())
		{
			Box->AddSlot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.f, 0.f, 4.f, 0.f)[SNew(SBorder)
						.BorderImage(GetRoundedBrush(3.f))
						.BorderBackgroundColor(Chip.Key.bAction ? ActionBack : KeyBack)
						.Padding(FMargin(4.f, 0.f))[SNew(STextBlock)
								.Text(FText::FromString(Chip.Key.Text))
								.Font(GetMonoFont(7.5f, true))
								.ColorAndOpacity(Chip.Key.bAction ? ActionText : KeyText)]];
		}
		const auto AddText = [&Box](const FString& Text, const FLinearColor& Color)
		{
			Box->AddSlot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.f, 0.f, 4.f, 0.f)[SNew(STextBlock).Text(FText::FromString(Text)).Font(GetMonoFont(8.f)).ColorAndOpacity(Color)];
		};
		if (Chip.Key.NumMore > 0)
		{
			AddText(FString::Printf(TEXT("+%d"), Chip.Key.NumMore), MoreKeys);
		}
		if (!Chip.Condition.IsEmpty())
		{
			AddText(Chip.Condition, ChipText);
		}
		if (!Chip.Charge.IsEmpty())
		{
			AddText(Chip.Charge, ChipText);
		}
		if (Chip.MeterCount > 0)
		{
			const TSharedRef<SHorizontalBox> Meter = SNew(SHorizontalBox);
			for (int32 Bar = 0; Bar < Chip.MeterCount; ++Bar)
			{
				Meter->AddSlot().AutoWidth().Padding(0.f, 0.f, 2.f, 0.f)[SNew(SBox).WidthOverride(4.f).HeightOverride(
					9.f)[SNew(SBorder).BorderImage(GetRoundedBrush(1.f)).BorderBackgroundColor(Bar < Chip.MeterRank ? ChargeOn : ChargeOff)]];
			}
			Box->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 4.f, 0.f)[Meter];
		}
		if (!Chip.Event.IsEmpty())
		{
			AddText(Chip.Event, EventText);
		}
		if (Chip.bAuto)
		{
			AddText(TEXT("auto"), AutoText);
		}
		return Box;
	}

	TSharedRef<SWidget> WindowMark()
	{
		return SNew(SBox).WidthOverride(12.f).HeightOverride(9.f)[SNew(SBorder).BorderImage(GetRoundedBrush(2.f)).BorderBackgroundColor(Window)];
	}
} // namespace VA_ComboNodeTooltipPrivate

void SVA_ComboNodeTooltip::Construct(const FArguments& InArgs, UVA_EdGraphNode* InNode)
{
	Node = InNode;
	SToolTip::Construct(SToolTip::FArguments().BorderImage(FCoreStyle::Get().GetBrush(TEXT("NoBorder"))).TextMargin(FMargin(0.f)));
}

void SVA_ComboNodeTooltip::OnOpening()
{
	const UVA_EdGraphNode* NodePtr = Node.Get();
	if (NodePtr && (BuiltVersion != NodePtr->GetPresentation().Version || BuiltKeyDisplay != UVA_ComboEditorSettings::Get()->KeyDisplay))
	{
		Rebuild();
	}
	LastOpened = SharedThis(this);
}

FVA_ComboTooltipContent SVA_ComboNodeTooltip::MakeContent(const UVA_EdGraphNode& InNode)
{
	TArray<FText> Targets;
	for (const UEdGraphPin* Pin : InNode.Pins)
	{
		if (Pin->Direction == EGPD_Output)
		{
			const UEdGraphNode* Target = Pin->LinkedTo.IsEmpty() ? nullptr : Pin->LinkedTo[0]->GetOwningNode();
			const UVA_EdGraphNodeBase* TargetBase = Cast<UVA_EdGraphNodeBase>(Target);
			if (TargetBase && TargetBase->GetGraphNodeType() == EVA_GraphNodeType::TransitionNode)
			{
				// A transition node shows where it jumps, as its widget does
				Targets.Add(FText::Format(LOCTEXT("JumpTarget", "jump to {0}"), TargetBase->GetPresentation().Title));
			}
			else
			{
				Targets.Add(Target ? Target->GetNodeTitle(ENodeTitleType::ListView) : FText::GetEmpty());
			}
		}
	}

	const UVA_GraphAsset* Asset = InNode.GetGraphAsset();
	FVA_ComboTooltipInput Input;
	Input.Info = InNode.GetComboNodeInfo();
	Input.RuleTargets = Targets;
	Input.Issues = InNode.GetPresentation().Issues;
	Input.KeyContext = Asset ? Asset->GetKeyDisplayMappingContext() : nullptr;
	Input.KeyDisplay = UVA_ComboEditorSettings::Get()->KeyDisplay;
	Input.bBreakpoint = InNode.bHasBreakpoint;
	return VA_ComboGraphPresentation::MakeTooltipContent(Input);
}

TSharedRef<SWidget> SVA_ComboNodeTooltip::MakeTicks() const
{
	using namespace VA_ComboNodeTooltipPrivate;

	const FVA_ComboTimeline& Timeline = Content.Timeline;
	const TSharedRef<SCanvas> Canvas = SNew(SCanvas);
	if (Timeline.Length <= 0.f)
	{
		return Canvas;
	}

	TArray<TPair<float, FString>> Ticks;
	Ticks.Emplace(0.f, TEXT("0"));
	for (const FVector2f& Range : Timeline.Windows)
	{
		Ticks.Emplace(Range.X, FString::Printf(TEXT("%.2f"), Range.X));
		Ticks.Emplace(Range.Y, FString::Printf(TEXT("%.2f"), Range.Y));
	}
	for (const TPair<float, FGameplayTag>& EventMark : Timeline.Events)
	{
		FString TagName = EventMark.Value.GetTagName().ToString();
		int32 Dot = INDEX_NONE;
		TagName = TagName.FindLastChar(TEXT('.'), Dot) ? TagName.RightChop(Dot + 1).ToLower() : TagName.ToLower();
		Ticks.Emplace(EventMark.Key, FString::Printf(TEXT("%s %.2f"), *TagName, EventMark.Key));
	}
	Ticks.Emplace(Timeline.BlendOutStart, FString::Printf(TEXT("%.2f"), Timeline.BlendOutStart));
	Ticks.Emplace(Timeline.Length, FString::Printf(TEXT("%.2f s"), Timeline.Length));
	Ticks.StableSort([](const TPair<float, FString>& A, const TPair<float, FString>& B) { return A.Key < B.Key; });

	// A label closer than 50 px to the previous one is left out, except the length, which replaces the previous one
	const auto GetX = [&Timeline, &Ticks](int32 TickIndex)
	{
		return FMath::Clamp(Ticks[TickIndex].Key / Timeline.Length, 0.f, 1.f) * StripWidth;
	};
	TArray<int32, TInlineAllocator<16>> Kept;
	for (int32 TickIndex = 0; TickIndex < Ticks.Num(); ++TickIndex)
	{
		if (!Kept.IsEmpty() && GetX(TickIndex) - GetX(Kept.Last()) < 50.f)
		{
			if (TickIndex != Ticks.Num() - 1)
			{
				continue;
			}
			Kept.Pop();
		}
		Kept.Add(TickIndex);
	}

	for (const int32 TickIndex : Kept)
	{
		Canvas->AddSlot()
			.Position(FVector2D(FMath::Clamp(GetX(TickIndex), 20.f, StripWidth - 20.f), 0.0))
			.Size(FVector2D(70.0, 14.0))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Top)[SNew(STextBlock)
					.Text(FText::FromString(Ticks[TickIndex].Value))
					.Font(GetMonoFont(7.f))
					.ColorAndOpacity(TooltipLabel)
					.Justification(ETextJustify::Center)];
	}
	return Canvas;
}

void SVA_ComboNodeTooltip::Rebuild()
{
	using namespace VA_ComboNodeTooltipPrivate;

	const UVA_EdGraphNode* NodePtr = Node.Get();
	if (!NodePtr)
	{
		return;
	}

	Content = MakeContent(*NodePtr);
	BuiltVersion = NodePtr->GetPresentation().Version;
	BuiltKeyDisplay = UVA_ComboEditorSettings::Get()->KeyDisplay;

	const UVA_GraphNodeInfo* Info = NodePtr->GetComboNodeInfo();
	TSharedRef<SWidget> Thumbnail = SNullWidget::NullWidget;
	if (Info && Info->Montage)
	{
		Thumbnail = VA_ComboGraphPresentation::MakeMontageThumbnail(Info->Montage.Get(), 256);
	}

	// Transitions table
	const TSharedRef<SGridPanel> RulesGrid = SNew(SGridPanel).FillColumn(2, 1.f);
	for (int32 RowIndex = 0; RowIndex < Content.Rules.Num(); ++RowIndex)
	{
		const FVA_ComboTooltipRule& Rule = Content.Rules[RowIndex];
		RulesGrid->AddSlot(0, RowIndex)
			.Padding(0.f, 2.f, 8.f, 2.f)
			.VAlign(VAlign_Center)[SNew(STextBlock).Text(FText::AsNumber(Rule.Number)).Font(GetMonoFont(8.f)).ColorAndOpacity(PinNumber)];
		RulesGrid->AddSlot(1, RowIndex).Padding(0.f, 2.f, 12.f, 2.f).VAlign(VAlign_Center)[ChipWidget(Rule.Chip)];
		// clang-format off
		RulesGrid->AddSlot(2, RowIndex).Padding(0.f, 2.f, 12.f, 2.f).VAlign(VAlign_Center)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, Rule.Chip.bWindow ? 4.f : 0.f, 0.f)
			[
				Rule.Chip.bWindow ? WindowMark() : SNullWidget::NullWidget
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(Rule.Conditions).Font(GetFont(TEXT("Regular"), 8.f)).ColorAndOpacity(FLinearColor(FColor(0x8f, 0x96, 0x9e))).AutoWrapText(true)
			]
		];
		RulesGrid->AddSlot(3, RowIndex).Padding(0.f, 2.f).VAlign(VAlign_Center)
		[
			SNew(STextBlock).Text(Rule.Target).Font(GetFont(TEXT("Bold"), 8.f)).ColorAndOpacity(Rule.bTargetMissing ? VA_ComboGraphColors::Error : FLinearColor::White)
		];
		// clang-format on
	}

	// Problems last, errors first, in the colour of the worst
	const bool bAnyError = Content.Problems.ContainsByPredicate([](const FVA_GraphIssue& Issue) { return Issue.Severity == EVA_GraphIssueSeverity::Error; });
	const TSharedRef<SVerticalBox> Problems = SNew(SVerticalBox);
	for (const FVA_GraphIssue& Problem : Content.Problems)
	{
		const bool bError = Problem.Severity == EVA_GraphIssueSeverity::Error;
		// clang-format off
		Problems->AddSlot().AutoHeight().Padding(0.f, 2.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0.f, 1.f, 6.f, 0.f)
			[
				SNew(SBox).WidthOverride(12.f).HeightOverride(12.f)
				[
					SNew(SBorder).BorderImage(GetRoundedBrush(6.f)).BorderBackgroundColor(bError ? VA_ComboGraphColors::Error : Accent).Padding(0.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
					[
						SNew(STextBlock).Text(FText::FromString(TEXT("!"))).Font(GetFont(TEXT("Bold"), 7.f)).ColorAndOpacity(KeyText)
					]
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.f)
			[
				SNew(STextBlock).Text(Problem.Message).Font(GetFont(TEXT("Regular"), 8.5f)).ColorAndOpacity(bError ? ErrorText : WarningText).AutoWrapText(true)
			]
		];
		// clang-format on
	}

	const auto SectionPair = [](const TSharedRef<SWidget>& Left, const TSharedRef<SWidget>& Right)
	{
		// clang-format off
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(12.f, 6.f, 12.f, 8.f)[Left]
			+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(1.f)[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"))).BorderBackgroundColor(TooltipLine)]]
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(12.f, 6.f, 12.f, 8.f)[Right];
		// clang-format on
	};

	// Visible sections flow into the grid in order, and a last section without a partner spans its row
	const auto SectionWidget = [this](EVA_ComboTooltipSection Kind)
	{
		switch (Kind)
		{
			case EVA_ComboTooltipSection::Movement:
				return Section(LOCTEXT("Movement", "MOVEMENT"), Content.Movement);
			case EVA_ComboTooltipSection::TargetAndWarp:
				return Section(LOCTEXT("TargetAndWarp", "TARGET AND WARP"), Content.TargetAndWarp);
			case EVA_ComboTooltipSection::Collision:
				return Section(LOCTEXT("Collision", "COLLISION"), Content.Collision);
			case EVA_ComboTooltipSection::Debug:
				return Section(LOCTEXT("Debug", "DEBUG"), Content.Debug);
			default:
				return SNullWidget::NullWidget;
		}
	};
	const TSharedRef<SVerticalBox> SectionGrid = SNew(SVerticalBox);
	for (const FVA_ComboTooltipSectionRow& Row : VA_ComboGraphPresentation::GetTooltipSectionRows(Content))
	{
		SectionGrid->AddSlot().AutoHeight()[Line()];
		if (Row.Value == EVA_ComboTooltipSection::None)
		{
			SectionGrid->AddSlot().AutoHeight().Padding(12.f, 6.f, 12.f, 8.f)[SectionWidget(Row.Key)];
		}
		else
		{
			SectionGrid->AddSlot().AutoHeight()[SectionPair(SectionWidget(Row.Key), SectionWidget(Row.Value))];
		}
	}

	// clang-format off
	SetContentWidget(
		SNew(SBorder)
		.BorderImage(GetRoundedBrush(6.f))
		.BorderBackgroundColor(TooltipBorder)
		.Padding(1.f)
		[
			SNew(SBorder)
			.BorderImage(GetRoundedBrush(5.f))
			.BorderBackgroundColor(TooltipBack)
			.Padding(0.f)
			[
				SNew(SBox)
				.WidthOverride(Width)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SBorder)
						.BorderImage(GetRoundedBrush(5.f))
						.BorderBackgroundColor(Accent.CopyWithNewOpacity(0.22f))
						.Padding(FMargin(12.f, 8.f))
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)
							[
								SNew(STextBlock).Text(Content.Title).Font(GetFont(TEXT("Bold"), 11.f)).ColorAndOpacity(FLinearColor::White)
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[
								SNew(SBorder).BorderImage(GetRoundedBrush(8.f)).BorderBackgroundColor(TagBack).Padding(FMargin(7.f, 0.f))
								[
									SNew(STextBlock).Text(LOCTEXT("ComboNodeKind", "Combo node")).Font(GetFont(TEXT("Regular"), 7.5f)).ColorAndOpacity(TagText)
								]
							]
							+ SHorizontalBox::Slot().FillWidth(1.f).HAlign(HAlign_Right).VAlign(VAlign_Center)
							[
								SNew(STextBlock).Text(Content.Executor).Font(GetMonoFont(7.5f)).ColorAndOpacity(ExecutorText)
							]
						]
					]
					+ SVerticalBox::Slot().AutoHeight()[Line()]
					+ SVerticalBox::Slot().AutoHeight().Padding(12.f, 10.f, 12.f, 6.f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 12.f, 0.f)
						[
							SNew(SBox).WidthOverride(132.f).HeightOverride(132.f)
							[
								SNew(SBorder).BorderImage(GetRoundedBrush(4.f)).BorderBackgroundColor(FLinearColor(FColor(0x0d, 0x0d, 0x0d))).Padding(1.f)
								[
									Thumbnail
								]
							]
						]
						+ SHorizontalBox::Slot().FillWidth(1.f)[Rows(Content.Montage, 92.f)]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(12.f, 4.f, 12.f, 2.f)
					[
						SNew(SVA_ComboTimelineStrip)
						.Height(16.f)
						.OnGetTimeline_Lambda([this]() { return &Content.Timeline; })
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(12.f, 0.f, 12.f, 6.f)
					[
						SNew(SBox).HeightOverride(14.f)[MakeTicks()]
					]
					+ SVerticalBox::Slot().AutoHeight()[Line()]
					+ SVerticalBox::Slot().AutoHeight().Padding(12.f, 6.f, 12.f, 8.f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 5.f)[SectionTitle(LOCTEXT("Transitions", "TRANSITIONS"))]
						+ SVerticalBox::Slot().AutoHeight()[RulesGrid]
					]
					+ SVerticalBox::Slot().AutoHeight()[SectionGrid]
					+ SVerticalBox::Slot().AutoHeight()[Line()]
					+ SVerticalBox::Slot().AutoHeight().Padding(12.f, 5.f, 12.f, 7.f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("Footer", "Fields at their defaults are hidden. Times use the node speed."))
						.Font(GetFont(TEXT("Regular"), 7.5f))
						.ColorAndOpacity(PinNumber)
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						Content.Problems.IsEmpty()
							? SNullWidget::NullWidget
							: StaticCastSharedRef<SWidget>(SNew(SBorder)
								.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
								.BorderBackgroundColor(bAnyError ? ErrorBack : WarningBack)
								.Padding(FMargin(12.f, 7.f))
								[
									Problems
								])
					]
				]
			]
		]);
	// clang-format on
}

#undef LOCTEXT_NAMESPACE
