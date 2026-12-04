// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboGraphNode.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "EdGraph/EdGraph.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MetaData/DriverMetaData.h"
#include "GameFramework/Character.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "SGraphPanel.h"
#include "SGraphPin.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "VA_ComboNodeTooltip.h"
#include "VA_ComboTimelineStrip.h"
#include "VA_EdGraphNode.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SVA_ComboGraphNode"

namespace VA_ComboGraphNodePrivate
{
	constexpr float NodeWidth = 236.f;
	constexpr float ThumbnailSize = 76.f;
	constexpr int32 MaxFlags = 4;
} // namespace VA_ComboGraphNodePrivate

void SVA_ComboGraphNode::Construct(const FArguments& InArgs, UVA_EdGraphNode* InNode)
{
	GraphNode = InNode;
	InNode->CachedNodeWidget = SharedThis(this);

	const UVA_GraphNodeInfo* Info = InNode->GetComboNodeInfo();
	const FString IdSuffix = Info && !Info->NodeName.IsNone() ? Info->NodeName.ToString() : FString::FromInt(InNode->GetGraph()->Nodes.IndexOfByKey(InNode));
	AddMetadata(FDriverMetaData::Id(FName(*FString::Printf(TEXT("VA_ComboGraphNode_%s"), *IdSuffix))));

	UpdateGraphNode();
}

const FVA_ComboNodePresentation& SVA_ComboGraphNode::GetPresentation() const
{
	return CastChecked<UVA_EdGraphNodeBase>(GraphNode)->GetPresentation();
}

void SVA_ComboGraphNode::UpdateGraphNode()
{
	using namespace VA_ComboGraphColors;
	using namespace VA_ComboGraphPresentation;

	InputPins.Empty();
	OutputPins.Empty();
	LeftNodeBox.Reset();
	RightNodeBox.Reset();
	Tooltip.Reset();

	const UVA_EdGraphNodeBase* Node = CastChecked<UVA_EdGraphNodeBase>(GraphNode);
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));

	// clang-format off
	const TSharedRef<SWidget> Header = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text_Lambda([this]() { return GetPresentation().Title; })
			.Font(GetFont(TEXT("Bold"), 9.5f))
			.ColorAndOpacity(Title)
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBorder)
			.BorderImage(GetRoundedBrush(8.f))
			.BorderBackgroundColor(TagBack)
			.Padding(FMargin(7.f, 0.f))
			[
				SNew(STextBlock)
				.Text_Lambda([this]() { return GetPresentation().Speed; })
				.Font(GetFont(TEXT("Regular"), 7.5f))
				.ColorAndOpacity(TagText)
			]
		];

	const TSharedRef<SWidget> Info = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(STextBlock)
			.Text_Lambda([this]() { return GetPresentation().Montage; })
			.Font(GetMonoFont(8.f))
			.ColorAndOpacity(Mono)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 3.f, 0.f, 0.f)
		[
			SNew(STextBlock)
			.Text_Lambda([this]() { return GetPresentation().Length; })
			.Font(GetMonoFont(8.f))
			.ColorAndOpacity(Dim)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 3.f, 0.f, 0.f)
		[
			CreateFlagChips()
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		[
			SNullWidget::NullWidget
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SVA_ComboTimelineStrip)
			.Height(10.f)
			.OnGetTimeline_Lambda([this]() { return &GetPresentation().Timeline; })
			.OnGetPlayhead(this, &SVA_ComboGraphNode::GetPlayhead)
		];

	const TSharedRef<SWidget> Body = SNew(SBorder)
		.BorderImage(GetRoundedBrush(5.f))
		.BorderBackgroundColor(NodeBorder)
		.Padding(1.f)
		[
			SNew(SBorder)
			.BorderImage(GetRoundedBrush(4.f))
			.BorderBackgroundColor(NodeBody)
			.Padding(0.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBox)
					.WidthOverride(4.f)
					[
						SNew(SImage)
						.Image(WhiteBrush)
						.ColorAndOpacity_Lambda([this]() { return FSlateColor(GetAccentColor(GetPresentation().Summary)); })
					]
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(6.f, 6.f, 10.f, 5.f)
					[
						Header
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(6.f, 0.f, 14.f, 9.f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SBox)
							.WidthOverride(VA_ComboGraphNodePrivate::ThumbnailSize)
							.HeightOverride(VA_ComboGraphNodePrivate::ThumbnailSize)
							[
								SNew(SBorder)
								.BorderImage(GetRoundedBrush(4.f))
								.BorderBackgroundColor(FLinearColor(FColor(0x0d, 0x0d, 0x0d)))
								.Padding(1.f)
								[
									CreateMontageThumbnailWidget()
								]
							]
						]
						+ SHorizontalBox::Slot()
						.FillWidth(1.f)
						.Padding(9.f, 2.f, 0.f, 0.f)
						[
							Info
						]
					]
				]
			]
		];

	GetOrAddSlot(ENodeZone::Center)
	.HAlign(HAlign_Fill)
	.VAlign(VAlign_Fill)
	[
		SNew(SBox)
		.WidthOverride(VA_ComboGraphNodePrivate::NodeWidth)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				Body
			]
			+ SOverlay::Slot()
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Top)
			.Padding(-10.f, 4.f, 0.f, 0.f)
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
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Top)
			.Padding(-8.f, -8.f, 0.f, 0.f)
			[
				SNew(SBox)
				.WidthOverride(14.f)
				.HeightOverride(14.f)
				.Visibility_Lambda([WeakNode = TWeakObjectPtr<const UVA_EdGraphNodeBase>(Node)]()
					{ return WeakNode.IsValid() && WeakNode->bHasBreakpoint ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
				[
					SNew(SBorder)
					.BorderImage(GetRoundedBrush(7.f))
					.BorderBackgroundColor(FLinearColor(FColor(0x11, 0x11, 0x11)))
					.Padding(2.f)
					[
						SNew(SImage)
						.Image(GetRoundedBrush(5.f))
						.ColorAndOpacity(Breakpoint)
					]
				]
			]
			+ SOverlay::Slot()
			.HAlign(HAlign_Right)
			.VAlign(VAlign_Top)
			.Padding(0.f, -10.f, 6.f, 0.f)
			[
				MakeCornerTags(*Node)
			]
		]
	];
	// clang-format on

	CreatePinWidgets();
}

TSharedRef<SWidget> SVA_ComboGraphNode::CreateFlagChips() const
{
	using namespace VA_ComboGraphColors;

	const TSharedRef<SHorizontalBox> Flags = SNew(SHorizontalBox);
	for (int32 FlagIndex = 0; FlagIndex < VA_ComboGraphNodePrivate::MaxFlags; ++FlagIndex)
	{
		// clang-format off
		Flags->AddSlot()
		.AutoWidth()
		.Padding(0.f, 0.f, 4.f, 0.f)
		[
			SNew(SBorder)
			.BorderImage(VA_ComboGraphPresentation::GetRoundedBrush(3.f))
			.BorderBackgroundColor(FlagBack)
			.Padding(FMargin(4.f, 0.f))
			.Visibility_Lambda([this, FlagIndex]() { return GetPresentation().Flags.IsValidIndex(FlagIndex) ? EVisibility::Visible : EVisibility::Collapsed; })
			[
				SNew(STextBlock)
				.Text_Lambda([this, FlagIndex]()
					{
						const TArray<FText, TInlineAllocator<4>>& FlagTexts = GetPresentation().Flags;
						return FlagTexts.IsValidIndex(FlagIndex) ? FlagTexts[FlagIndex] : FText::GetEmpty();
					})
				.Font(VA_ComboGraphPresentation::GetMonoFont(7.f))
				.ColorAndOpacity(FlagText)
			]
		];
		// clang-format on
	}
	return Flags;
}

TSharedRef<SWidget> SVA_ComboGraphNode::MakeCornerTags(const UVA_EdGraphNodeBase& Node)
{
	using namespace VA_ComboGraphColors;
	using namespace VA_ComboGraphPresentation;

	const TWeakObjectPtr<const UVA_EdGraphNodeBase> WeakNode(&Node);

	// clang-format off
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(0.f, 0.f, 4.f, 0.f)
		[
			SNew(SBorder)
			.BorderImage(GetRoundedBrush(3.f))
			.Padding(FMargin(6.f, 0.f))
			.BorderBackgroundColor_Lambda([WeakNode]()
				{
					const bool bError = WeakNode.IsValid() && WeakNode->GetPresentation().Summary.bHasError;
					return FSlateColor(GetBadgeColor(bError));
				})
			.Visibility_Lambda([WeakNode]()
				{ return WeakNode.IsValid() && WeakNode->GetPresentation().Summary.Count > 0 ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
			[
				SNew(STextBlock)
				.Text_Lambda([WeakNode]() { return WeakNode.IsValid() ? WeakNode->GetPresentation().BadgeText : FText::GetEmpty(); })
				.Font(GetFont(TEXT("Bold"), 7.f))
				.ColorAndOpacity_Lambda([WeakNode]()
					{
						const bool bError = WeakNode.IsValid() && WeakNode->GetPresentation().Summary.bHasError;
						return FSlateColor(bError ? FLinearColor::White : KeyText);
					})
			]
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		[
			SNew(SBorder)
			.BorderImage(GetRoundedBrush(3.f))
			.BorderBackgroundColor(Breakpoint)
			.Padding(FMargin(6.f, 0.f))
			.Visibility_Lambda([WeakNode]() { return WeakNode.IsValid() && IsPausedHere(*WeakNode) ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
			[
				SNew(STextBlock)
				.Text(LOCTEXT("Paused", "PAUSED"))
				.Font(GetFont(TEXT("Bold"), 7.f))
				.ColorAndOpacity(FLinearColor::White)
			]
		];
	// clang-format on
}

void SVA_ComboGraphNode::AddPin(const TSharedRef<SGraphPin>& PinToAdd)
{
	PinToAdd->SetOwner(SharedThis(this));
	if (PinToAdd->GetDirection() == EGPD_Input)
	{
		LeftNodeBox->AddSlot().AutoHeight()[PinToAdd];
		InputPins.Add(PinToAdd);
		return;
	}

	// Numbered by rule order from 1, as the validation messages count rules
	const int32 Number = OutputPins.Num() + 1;
	// clang-format off
	RightNodeBox->AddSlot()
	.AutoHeight()
	.Padding(0.f, 3.f)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.f, 0.f, 1.f, 0.f)
		[
			SNew(STextBlock)
			.Text(FText::AsNumber(Number))
			.Font(VA_ComboGraphPresentation::GetMonoFont(7.f))
			.ColorAndOpacity(VA_ComboGraphColors::PinNumber)
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		[
			PinToAdd
		]
	];
	// clang-format on
	OutputPins.Add(PinToAdd);
}

TSharedPtr<SToolTip> SVA_ComboGraphNode::GetComplexTooltip()
{
	if (!Tooltip)
	{
		Tooltip = SNew(SVA_ComboNodeTooltip, CastChecked<UVA_EdGraphNode>(GraphNode));
	}
	return Tooltip;
}

const FSlateBrush* SVA_ComboGraphNode::GetShadowBrush(bool bSelected) const
{
	// The frame paints the selection outline
	return FAppStyle::GetBrush(TEXT("Graph.Node.Shadow"));
}

int32 SVA_ComboGraphNode::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const UVA_EdGraphNodeBase& Node = *CastChecked<UVA_EdGraphNodeBase>(GraphNode);
	VA_ComboGraphPresentation::PaintNodeFrame(AllottedGeometry, OutDrawElements, LayerId, MakeFrame(*this, Node), FSlateApplication::Get().GetCurrentTime());
	const int32 MaxLayer = SGraphNode::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId + 1, InWidgetStyle, bParentEnabled);
	if (IsPausedHere(Node))
	{
		PaintPausedArrow(AllottedGeometry, OutDrawElements, MaxLayer + 1);
	}
	return MaxLayer + 1;
}

FVA_ComboNodeFrame SVA_ComboGraphNode::MakeFrame(const SGraphNode& Widget, const UVA_EdGraphNodeBase& Node)
{
	FVA_ComboNodeFrame Frame;
	Frame.Issues = Node.GetPresentation().Summary;
	const TSharedPtr<SGraphPanel> Panel = Widget.GetOwnerPanel();
	Frame.bSelected = Panel && Panel->SelectionManager.IsNodeSelected(const_cast<UVA_EdGraphNodeBase*>(&Node));
	Frame.bRunning = Node.bDebugIsCurrentNode;
	Frame.bPausedHere = IsPausedHere(Node);
	return Frame;
}

bool SVA_ComboGraphNode::IsPausedHere(const UVA_EdGraphNodeBase& Node)
{
	return Node.bDebugIsCurrentNode && Node.bHasBreakpoint && GEditor && GEditor->PlayWorld && GEditor->PlayWorld->bDebugPauseExecution;
}

void SVA_ComboGraphNode::PaintPausedArrow(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId)
{
	FSlateDrawElement::MakeBox(OutDrawElements, LayerId, Geometry.ToPaintGeometry(FVector2f(16.f, 18.f), FSlateLayoutTransform(FVector2f(-30.f, 2.f))),
		FAppStyle::GetBrush(TEXT("Graph.Arrow")), ESlateDrawEffect::None, VA_ComboGraphColors::PausedArrow);
}

float SVA_ComboGraphNode::GetPlayhead() const
{
	const UVA_EdGraphNode* Node = CastChecked<UVA_EdGraphNode>(GraphNode);
	const UVA_GraphNodeInfo* Info = Node->GetComboNodeInfo();
	const UVA_ComboComponent* Component = Node->bDebugIsCurrentNode ? Node->DebugComponent.Get() : nullptr;
	const ACharacter* Owner = Component ? Cast<ACharacter>(Component->GetOwner()) : nullptr;
	const UAnimInstance* AnimInstance = Owner && Owner->GetMesh() ? Owner->GetMesh()->GetAnimInstance() : nullptr;
	if (!Info || !Info->Montage || !AnimInstance || !AnimInstance->Montage_IsActive(Info->Montage))
	{
		return -1.f;
	}
	return AnimInstance->Montage_GetPosition(Info->Montage) / UVA_GraphAsset::GetNodePlayRate(*Info);
}

TSharedRef<SWidget> SVA_ComboGraphNode::CreateMontageThumbnailWidget() const
{
	const UVA_GraphNodeInfo* Info = CastChecked<UVA_EdGraphNode>(GraphNode)->GetComboNodeInfo();
	if (!Info || !Info->Montage)
	{
		return SNullWidget::NullWidget;
	}

	// The shared editor pool renders and caches the thumbnail, so node widgets do not keep pools of their own
	return VA_ComboGraphPresentation::MakeMontageThumbnail(Info->Montage.Get(), 128);
}

#undef LOCTEXT_NAMESPACE
