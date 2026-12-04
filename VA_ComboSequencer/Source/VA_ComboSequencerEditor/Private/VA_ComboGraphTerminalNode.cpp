// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboGraphTerminalNode.h"

#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "SGraphPin.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "VA_ComboGraphNode.h"
#include "VA_ComboGraphPresentation.h"
#include "VA_EdGraphNodeBase.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SVA_ComboGraphTerminalNode"

void SVA_ComboGraphTerminalNode::Construct(const FArguments& InArgs, UVA_EdGraphNodeBase* InNode)
{
	GraphNode = InNode;
	UpdateGraphNode();
}

bool SVA_ComboGraphTerminalNode::IsTransitionNode() const
{
	return CastChecked<UVA_EdGraphNodeBase>(GraphNode)->GetGraphNodeType() == EVA_GraphNodeType::TransitionNode;
}

void SVA_ComboGraphTerminalNode::UpdateGraphNode()
{
	using namespace VA_ComboGraphColors;
	using namespace VA_ComboGraphPresentation;

	InputPins.Empty();
	OutputPins.Empty();
	LeftNodeBox.Reset();
	RightNodeBox.Reset();

	const UVA_EdGraphNodeBase* Node = CastChecked<UVA_EdGraphNodeBase>(GraphNode);
	const EVA_GraphNodeType Type = Node->GetGraphNodeType();
	const bool bStart = Type == EVA_GraphNodeType::StartNode;

	TSharedPtr<SWidget> Body;
	if (IsTransitionNode())
	{
		// clang-format off
		Body = SNew(SBorder)
			.BorderImage(GetRoundedBrush(5.f))
			.BorderBackgroundColor(HopBack)
			.Padding(FMargin(14.f, 7.f, 12.f, 7.f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(STextBlock)
					.Text(LOCTEXT("JumpTo", "jump to "))
					.Font(GetFont(TEXT("Regular"), 8.5f))
					.ColorAndOpacity(HopText)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(STextBlock)
					.Text_Lambda([WeakNode = TWeakObjectPtr<const UVA_EdGraphNodeBase>(Node)]()
						{
							const FText Target = WeakNode.IsValid() ? WeakNode->GetPresentation().Title : FText::GetEmpty();
							return Target.IsEmpty() ? LOCTEXT("NoTarget", "no target") : Target;
						})
					.Font(GetFont(TEXT("Bold"), 8.5f))
					.ColorAndOpacity(HopText)
				]
			];
		// clang-format on
	}
	else
	{
		FSlateFontInfo Font = GetFont(TEXT("Bold"), 8.5f);
		Font.LetterSpacing = 140;

		// clang-format off
		Body = SNew(SBorder)
			.BorderImage(GetRoundedBrush(16.f))
			.BorderBackgroundColor(bStart ? StartBorder : EndBorder)
			.Padding(1.f)
			[
				SNew(SBorder)
				.BorderImage(GetRoundedBrush(15.f))
				.BorderBackgroundColor(TerminalBack)
				.Padding(bStart ? FMargin(14.f, 7.f, 26.f, 7.f) : FMargin(22.f, 7.f, 14.f, 7.f))
				[
					SNew(STextBlock)
					.Text(bStart ? LOCTEXT("Start", "START") : LOCTEXT("End", "END"))
					.Font(Font)
					.ColorAndOpacity(bStart ? StartText : EndText)
				]
			];
		// clang-format on
	}

	// clang-format off
	GetOrAddSlot(ENodeZone::Center)
	.HAlign(HAlign_Fill)
	.VAlign(VAlign_Fill)
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			Body.ToSharedRef()
		]
		+ SOverlay::Slot()
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Center)
		.Padding(-10.f, 0.f, 0.f, 0.f)
		[
			SAssignNew(LeftNodeBox, SVerticalBox)
		]
		+ SOverlay::Slot()
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Center)
		.Padding(0.f, 0.f, -10.f, 0.f)
		[
			SAssignNew(RightNodeBox, SVerticalBox)
		]
		+ SOverlay::Slot()
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Top)
		.Padding(0.f, -10.f, 6.f, 0.f)
		[
			SVA_ComboGraphNode::MakeCornerTags(*Node)
		]
	];
	// clang-format on

	CreatePinWidgets();
}

void SVA_ComboGraphTerminalNode::AddPin(const TSharedRef<SGraphPin>& PinToAdd)
{
	PinToAdd->SetOwner(SharedThis(this));
	if (PinToAdd->GetDirection() == EGPD_Input)
	{
		LeftNodeBox->AddSlot().AutoHeight()[PinToAdd];
		InputPins.Add(PinToAdd);
	}
	else
	{
		RightNodeBox->AddSlot().AutoHeight()[PinToAdd];
		OutputPins.Add(PinToAdd);
	}
}

const FSlateBrush* SVA_ComboGraphTerminalNode::GetShadowBrush(bool bSelected) const
{
	return FAppStyle::GetBrush(TEXT("Graph.Node.Shadow"));
}

int32 SVA_ComboGraphTerminalNode::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const UVA_EdGraphNodeBase& Node = *CastChecked<UVA_EdGraphNodeBase>(GraphNode);
	VA_ComboGraphPresentation::PaintNodeFrame(
		AllottedGeometry, OutDrawElements, LayerId, SVA_ComboGraphNode::MakeFrame(*this, Node), FSlateApplication::Get().GetCurrentTime());
	const int32 MaxLayer = SGraphNode::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId + 1, InWidgetStyle, bParentEnabled);

	// The transition node's dashed border, 4 px dashes with 3 px gaps
	if (IsTransitionNode())
	{
		const FSlateBrush* White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
		const FVector2f Size = AllottedGeometry.GetLocalSize();
		const auto Dash = [&](const FVector2f& Position, const FVector2f& DashSize)
		{
			FSlateDrawElement::MakeBox(OutDrawElements, MaxLayer + 1, AllottedGeometry.ToPaintGeometry(DashSize, FSlateLayoutTransform(Position)), White,
				ESlateDrawEffect::None, VA_ComboGraphColors::HopBorder);
		};
		for (float X = 0.f; X < Size.X; X += 7.f)
		{
			const float Length = FMath::Min(4.f, Size.X - X);
			Dash(FVector2f(X, 0.f), FVector2f(Length, 1.f));
			Dash(FVector2f(X, Size.Y - 1.f), FVector2f(Length, 1.f));
		}
		for (float Y = 0.f; Y < Size.Y; Y += 7.f)
		{
			const float Length = FMath::Min(4.f, Size.Y - Y);
			Dash(FVector2f(0.f, Y), FVector2f(1.f, Length));
			Dash(FVector2f(Size.X - 1.f, Y), FVector2f(1.f, Length));
		}
	}
	return MaxLayer + 1;
}

#undef LOCTEXT_NAMESPACE
