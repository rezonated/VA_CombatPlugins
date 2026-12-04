// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboTimelineStrip.h"

#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "VA_ComboGraphPresentation.h"

void SVA_ComboTimelineStrip::Construct(const FArguments& InArgs)
{
	Height = InArgs._Height;
	OnGetTimeline = InArgs._OnGetTimeline;
	OnGetPlayhead = InArgs._OnGetPlayhead;
}

FVector2D SVA_ComboTimelineStrip::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	return FVector2D(40.0, Height);
}

int32 SVA_ComboTimelineStrip::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	using namespace VA_ComboGraphColors;

	const FVector2f Size = AllottedGeometry.GetLocalSize();
	FSlateDrawElement::MakeBox(
		OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), VA_ComboGraphPresentation::GetRoundedBrush(3.f), ESlateDrawEffect::None, StripBack);

	const FVA_ComboTimeline* Timeline = OnGetTimeline.IsBound() ? OnGetTimeline.Execute() : nullptr;
	if (!Timeline || Timeline->Length <= 0.f)
	{
		return LayerId;
	}

	const FSlateBrush* White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	const float Scale = Size.X / Timeline->Length;
	const auto Span = [&](float Start, float End, const FLinearColor& Color, int32 Layer)
	{
		const float Left = FMath::Clamp(Start * Scale, 0.f, Size.X);
		const float Right = FMath::Clamp(End * Scale, 0.f, Size.X);
		if (Right > Left)
		{
			FSlateDrawElement::MakeBox(OutDrawElements, Layer,
				AllottedGeometry.ToPaintGeometry(FVector2f(Right - Left, Size.Y), FSlateLayoutTransform(FVector2f(Left, 0.f))), White, ESlateDrawEffect::None,
				Color);
		}
	};

	for (const FVector2f& Range : Timeline->Windows)
	{
		Span(Range.X, Range.Y, VA_ComboGraphColors::Window, LayerId + 1);
	}

	// The blend-out as a hatch of stripes, 3 px on and 3 px off
	if (Timeline->BlendOutStart < Timeline->Length)
	{
		const float Left = FMath::Max(Timeline->BlendOutStart * Scale, 0.f);
		for (float StripeX = Left; StripeX < Size.X; StripeX += 6.f)
		{
			Span(StripeX / Scale, FMath::Min(StripeX + 3.f, Size.X) / Scale, BlendOut, LayerId + 1);
		}
	}

	for (const TPair<float, FGameplayTag>& EventMark : Timeline->Events)
	{
		Span(EventMark.Key, EventMark.Key + 2.f / Scale, VA_ComboGraphColors::Event, LayerId + 2);
	}

	const float Playhead = OnGetPlayhead.IsBound() ? OnGetPlayhead.Execute() : -1.f;
	if (Playhead >= 0.f)
	{
		Span(Playhead - 2.f / Scale, Playhead + 4.f / Scale, Running.CopyWithNewOpacity(0.35f), LayerId + 3);
		Span(Playhead, Playhead + 2.f / Scale, Running, LayerId + 3);
	}
	return LayerId + 3;
}
