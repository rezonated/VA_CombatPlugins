// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboChipCache.h"

#include "EdGraph/EdGraph.h"
#include "Fonts/FontCache.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"

namespace VA_ComboChipCachePrivate
{
	// Chip box from the mockup: padding 3 px top and bottom, 4 px left (8 px without a key box), 8 px right, 5 px between parts
	constexpr float PadLeft = 4.f;
	constexpr float PadLeftPlain = 8.f;
	constexpr float PadRight = 8.f;
	constexpr float PadVertical = 3.f;
	constexpr float Gap = 5.f;
	constexpr float FaceButtonSize = 16.f;
	constexpr float WindowMarkWidth = 14.f;

	TMap<TObjectKey<UEdGraph>, TWeakPtr<FVA_ComboChipCache>>& GetRegistry()
	{
		static TMap<TObjectKey<UEdGraph>, TWeakPtr<FVA_ComboChipCache>> Registry;
		return Registry;
	}

	FLinearColor GetFaceButtonColor(const FString& Label)
	{
		if (Label == TEXT("B"))
		{
			return FLinearColor(FColor(0xb2, 0x3a, 0x3a));
		}
		if (Label == TEXT("X"))
		{
			return FLinearColor(FColor(0x2f, 0x62, 0xb3));
		}
		if (Label == TEXT("Y"))
		{
			return FLinearColor(FColor(0xb3, 0x9b, 0x2f));
		}
		return FLinearColor(FColor(0x2f, 0x8f, 0x3e));
	}
} // namespace VA_ComboChipCachePrivate

FVA_ComboChipCache::FChip FVA_ComboChipCache::MakeChip(const FVA_ComboChipModel& Model)
{
	using namespace VA_ComboChipCachePrivate;
	using namespace VA_ComboGraphColors;

	FChip Chip;
	Chip.Model = Model;
	Chip.Back = Model.bAuto ? AutoBack : ChipBack;
	Chip.Border = Model.Issue.IsSet() ? VA_ComboGraphPresentation::GetIssueColor(*Model.Issue == EVA_GraphIssueSeverity::Error) : ChipBorder;

	const TSharedRef<FSlateFontMeasure> FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FSlateFontInfo Font = VA_ComboGraphPresentation::GetMonoFont(8.f);
	const FSlateFontInfo BoldFont = VA_ComboGraphPresentation::GetMonoFont(8.f, true);
	float TextHeight = static_cast<float>(FontMeasure->GetMaxCharacterHeight(Font));

	const bool bKeyBox = !Model.Key.Text.IsEmpty();
	float X = bKeyBox ? PadLeft : PadLeftPlain;
	const auto Add = [&](FSegment::EKind Kind, const FString& Text, const FSlateFontInfo& SegmentFont, const FLinearColor& TextColor,
						 const FLinearColor& BoxColor, float BoxPadding, float MinWidth)
	{
		FSegment& Segment = Chip.Segments.AddDefaulted_GetRef();
		Segment.Kind = Kind;
		Segment.Text = Text;
		Segment.Font = SegmentFont;
		Segment.TextColor = TextColor;
		Segment.BoxColor = BoxColor;
		const float TextWidth = Text.IsEmpty() ? 0.f : static_cast<float>(FontMeasure->Measure(Text, SegmentFont).X);
		Segment.Width = FMath::Max(TextWidth + 2.f * BoxPadding, MinWidth);
		Segment.TextX = (Segment.Width - TextWidth) * 0.5f;
		Segment.X = X;
		X += Segment.Width + Gap;
	};

	if (bKeyBox)
	{
		if (Model.Key.bFaceButton)
		{
			Add(FSegment::EKind::FaceButton, Model.Key.Text, BoldFont, FLinearColor::White, GetFaceButtonColor(Model.Key.Text), 0.f, FaceButtonSize);
			TextHeight = FMath::Max(TextHeight, FaceButtonSize);
		}
		else if (Model.Key.bAction)
		{
			Add(FSegment::EKind::KeyBox, Model.Key.Text, BoldFont, ActionText, ActionBack, 5.f, 0.f);
		}
		else
		{
			Add(FSegment::EKind::KeyBox, Model.Key.Text, BoldFont, KeyText, KeyBack, 4.f, 0.f);
		}
	}
	if (Model.Key.NumMore > 0)
	{
		// "+N" sits closer to its key
		X -= 2.f;
		Add(FSegment::EKind::Text, FString::Printf(TEXT("+%d"), Model.Key.NumMore), BoldFont, MoreKeys, FLinearColor::Transparent, 0.f, 0.f);
	}
	if (Model.Key.bMissing)
	{
		Add(FSegment::EKind::Text, TEXT("no key"), Font, EventText, FLinearColor::Transparent, 0.f, 0.f);
	}
	Chip.NumKeySegments = static_cast<uint8>(Chip.Segments.Num());
	if (!Model.Condition.IsEmpty())
	{
		Add(FSegment::EKind::Text, Model.Condition, Font, ChipText, FLinearColor::Transparent, 0.f, 0.f);
	}
	if (!Model.Suffix.IsEmpty())
	{
		Add(FSegment::EKind::Text, Model.Suffix, Font, ChipText, FLinearColor::Transparent, 0.f, 0.f);
	}
	if (!Model.Charge.IsEmpty())
	{
		Add(FSegment::EKind::Text, Model.Charge, Font, ChipText, FLinearColor::Transparent, 0.f, 0.f);
	}
	if (Model.bWindow)
	{
		Add(FSegment::EKind::WindowMark, FString(), Font, FLinearColor::White, Window, 0.f, WindowMarkWidth);
	}
	if (Model.bInterrupts)
	{
		Add(FSegment::EKind::Text, TEXT("INT"), BoldFont, Interrupt, FLinearColor::Transparent, 0.f, 0.f);
	}
	if (Model.MeterCount > 0)
	{
		Add(FSegment::EKind::Meter, FString(), Font, FLinearColor::White, ChargeOff, 0.f, Model.MeterCount * (MeterBarWidth + MeterBarGap) - MeterBarGap);
	}
	if (!Model.Event.IsEmpty())
	{
		Add(FSegment::EKind::Text, Model.Event, Font, EventText, FLinearColor::Transparent, 0.f, 0.f);
	}
	if (Model.bAuto)
	{
		Add(FSegment::EKind::Text, TEXT("auto"), Font, AutoText, FLinearColor::Transparent, 0.f, 0.f);
	}

	Chip.Size = FVector2f(X - Gap + PadRight, TextHeight + 2.f * PadVertical);
	return Chip;
}

FString FVA_ComboChipCache::MakeText(const FChip& Chip, bool bWithKey)
{
	FString Text;
	for (int32 Index = bWithKey ? 0 : Chip.NumKeySegments; Index < Chip.Segments.Num(); ++Index)
	{
		const FSegment& Segment = Chip.Segments[Index];
		if (Segment.Kind != FSegment::EKind::Meter)
		{
			Text += Text.IsEmpty() ? TEXT("") : TEXT(" ");
			Text += Segment.Kind == FSegment::EKind::WindowMark ? TEXT("WIN") : *Segment.Text;
		}
	}
	return Text;
}

void FVA_ComboChipCache::Reshape(float Zoom)
{
	if (FMath::IsNearlyEqual(ShapedZoom, Zoom) || !FSlateApplication::IsInitialized())
	{
		return;
	}

	ShapedZoom = Zoom;
	const TSharedRef<FSlateFontCache> FontCache = FSlateApplication::Get().GetRenderer()->GetFontCache();
	for (TPair<const UEdGraphPin*, FChip>& Pair : Chips)
	{
		for (FSegment& Segment : Pair.Value.Segments)
		{
			Segment.Shaped.Reset();
			if (!Segment.Text.IsEmpty())
			{
				Segment.Shaped =
					FontCache->ShapeBidirectionalText(Segment.Text, Segment.Font, Zoom, TextBiDi::ETextDirection::LeftToRight, ETextShapingMethod::Auto);
			}
		}
	}
}

const UEdGraphPin* FVA_ComboChipCache::FindPinAt(const FVector2f& PaintPosition) const
{
	for (const FHit& Hit : Hits)
	{
		if (Hit.Rect.ContainsPoint(PaintPosition))
		{
			return Hit.Pin;
		}
	}
	return nullptr;
}

void FVA_ComboChipCache::Register(const UEdGraph& Graph, const TSharedRef<FVA_ComboChipCache>& Cache)
{
	VA_ComboChipCachePrivate::GetRegistry().Add(&Graph, Cache);
}

void FVA_ComboChipCache::Unregister(const UEdGraph& Graph)
{
	VA_ComboChipCachePrivate::GetRegistry().Remove(&Graph);
}

TSharedPtr<FVA_ComboChipCache> FVA_ComboChipCache::Find(const UEdGraph* Graph)
{
	const TWeakPtr<FVA_ComboChipCache>* Cache = Graph ? VA_ComboChipCachePrivate::GetRegistry().Find(Graph) : nullptr;
	return Cache ? Cache->Pin() : nullptr;
}
