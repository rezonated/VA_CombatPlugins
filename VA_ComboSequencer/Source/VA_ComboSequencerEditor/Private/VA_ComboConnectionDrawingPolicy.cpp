// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboConnectionDrawingPolicy.h"

#include "EdGraph/EdGraphPin.h"
#include "Fonts/FontCache.h"
#include "Rendering/DrawElements.h"
#include "SGraphPanel.h"
#include "VA_EdGraphNodeBase.h"
#include "Widgets/SToolTip.h"

FVA_ComboConnectionDrawingPolicy::FVA_ComboConnectionDrawingPolicy(int32 InBackLayerID, int32 InFrontLayerID, float InZoomFactor,
	const FSlateRect& InClippingRect, FSlateWindowElementList& InDrawElements, const UEdGraph* InGraph)
	: FConnectionDrawingPolicy(InBackLayerID, InFrontLayerID, InZoomFactor, InClippingRect, InDrawElements)
	, Cache(FVA_ComboChipCache::Find(InGraph))
{
}

void FVA_ComboConnectionDrawingPolicy::Draw(TMap<TSharedRef<SWidget>, FArrangedWidget>& InPinGeometries, FArrangedChildren& ArrangedNodes)
{
	if (Cache)
	{
		Cache->Reshape(ZoomFactor);
		Cache->Hits.Reset();

		// Pins sit 10 units outside a node's sides, and its badge and breakpoint dot above its top
		Cache->NodeRects.Reset();
		const float Margin = 12.f * ZoomFactor;
		for (int32 NodeIndex = 0; NodeIndex < ArrangedNodes.Num(); ++NodeIndex)
		{
			const FSlateRect Rect = ArrangedNodes[NodeIndex].Geometry.GetLayoutBoundingRect();
			Cache->NodeRects.Emplace(Rect.Left - Margin, Rect.Top - Margin, Rect.Right + Margin, Rect.Bottom + 0.5f * Margin);
		}
	}

	FConnectionDrawingPolicy::Draw(InPinGeometries, ArrangedNodes);
}

void FVA_ComboConnectionDrawingPolicy::DetermineWiringStyle(UEdGraphPin* OutputPin, UEdGraphPin* InputPin, FConnectionParams& Params)
{
	// The base draw loop leaves these unset, and DrawSplineWithArrow finds the chip by the output pin
	Params.AssociatedPin1 = OutputPin;
	Params.AssociatedPin2 = InputPin;
	Params.WireColor = VA_ComboGraphColors::Wire;
	Params.WireThickness = 2.f;

	const UVA_EdGraphNodeBase* Target = InputPin ? Cast<UVA_EdGraphNodeBase>(InputPin->GetOwningNode()) : nullptr;
	if (Target && Target->bDebugIsCurrentNode)
	{
		Params.WireColor = VA_ComboGraphColors::Running;
		Params.WireThickness = 3.f;
	}

	if (HoveredPins.Num() > 0)
	{
		ApplyHoverDeemphasis(OutputPin, InputPin, Params.WireThickness, Params.WireColor);
	}
}

void FVA_ComboConnectionDrawingPolicy::DrawSplineWithArrow(const FVector2f& StartPoint, const FVector2f& EndPoint, const FConnectionParams& Params)
{
	FConnectionDrawingPolicy::DrawSplineWithArrow(StartPoint, EndPoint, Params);

	const FVA_ComboChipCache::FChip* Chip = Cache && Params.AssociatedPin1 ? Cache->Chips.Find(Params.AssociatedPin1) : nullptr;
	if (Chip)
	{
		// The spline DrawConnection draws, without a reparam table
		const FVector2f Tangent = ComputeSplineTangent(StartPoint, EndPoint);
		const FVector2f Center =
			VA_ComboGraphPresentation::PlaceChip(Chip->Size * ZoomFactor, StartPoint, EndPoint, Tangent, Cache->NodeRects, 4.f * ZoomFactor);
		DrawChip(*Chip, Params.AssociatedPin1, Params.AssociatedPin2, Center);
	}
}

void FVA_ComboConnectionDrawingPolicy::DrawChip(const FVA_ComboChipCache::FChip& Chip, UEdGraphPin* OutputPin, UEdGraphPin* InputPin, const FVector2f& Center)
{
	const UEdGraphPin* Pin = OutputPin;
	using FSegment = FVA_ComboChipCache::FSegment;
	using namespace VA_ComboGraphPresentation;

	const float Zoom = ZoomFactor;
	const FVector2f Size = Chip.Size * Zoom;
	const FVector2f TopLeft = Center - Size * 0.5f;
	// Slate batches one layer by brush, so the chip body, its key boxes and its text each get a layer of their own. These layers are above every node.
	const int32 BoxLayer = ArrowLayerID;
	const int32 KeyLayer = ArrowLayerID + 1;
	const int32 TextLayer = ArrowLayerID + 2;

	if (Pin == Cache->SelectedPin)
	{
		FSlateDrawElement::MakeBox(DrawElementsList, BoxLayer, FPaintGeometry(TopLeft - FVector2f(Zoom), Size + FVector2f(2.f * Zoom), Zoom),
			GetRoundedBrush(13.f), ESlateDrawEffect::None, VA_ComboGraphColors::Selected);
	}
	const FLinearColor Border = Pin == Cache->SelectedPin ? VA_ComboGraphColors::Selected : Chip.Border;
	FSlateDrawElement::MakeBox(DrawElementsList, BoxLayer, FPaintGeometry(TopLeft, Size, Zoom), GetRoundedBrush(12.f), ESlateDrawEffect::None, Border);
	FSlateDrawElement::MakeBox(DrawElementsList, BoxLayer, FPaintGeometry(TopLeft + FVector2f(Zoom), Size - FVector2f(2.f * Zoom), Zoom), GetRoundedBrush(11.f),
		ESlateDrawEffect::None, Chip.Back);

	for (const FSegment& Segment : Chip.Segments)
	{
		const float Left = TopLeft.X + Segment.X * Zoom;
		const float Width = Segment.Width * Zoom;
		switch (Segment.Kind)
		{
			case FSegment::EKind::WindowMark:
				FSlateDrawElement::MakeBox(DrawElementsList, KeyLayer,
					FPaintGeometry(FVector2f(Left, Center.Y - 5.f * Zoom), FVector2f(Width, 10.f * Zoom), Zoom), GetRoundedBrush(2.f), ESlateDrawEffect::None,
					Segment.BoxColor);
				break;
			case FSegment::EKind::FaceButton:
				FSlateDrawElement::MakeBox(DrawElementsList, KeyLayer, FPaintGeometry(FVector2f(Left, Center.Y - Width * 0.5f), FVector2f(Width, Width), Zoom),
					GetRoundedBrush(8.f), ESlateDrawEffect::None, Segment.BoxColor);
				break;
			case FSegment::EKind::KeyBox:
				FSlateDrawElement::MakeBox(DrawElementsList, KeyLayer,
					FPaintGeometry(FVector2f(Left, TopLeft.Y + 3.f * Zoom), FVector2f(Width, Size.Y - 6.f * Zoom), Zoom), GetRoundedBrush(3.f),
					ESlateDrawEffect::None, Segment.BoxColor);
				break;
			case FSegment::EKind::Meter:
				for (int32 Bar = 0; Bar < Chip.Model.MeterCount; ++Bar)
				{
					const float BarLeft = Left + Bar * (FVA_ComboChipCache::MeterBarWidth + FVA_ComboChipCache::MeterBarGap) * Zoom;
					FSlateDrawElement::MakeBox(DrawElementsList, KeyLayer,
						FPaintGeometry(FVector2f(BarLeft, Center.Y - 0.5f * FVA_ComboChipCache::MeterBarHeight * Zoom),
							FVector2f(FVA_ComboChipCache::MeterBarWidth, FVA_ComboChipCache::MeterBarHeight) * Zoom, Zoom),
						GetRoundedBrush(1.f), ESlateDrawEffect::None,
						Bar < Chip.Model.MeterRank ? VA_ComboGraphColors::ChargeOn : VA_ComboGraphColors::ChargeOff);
				}
				break;
			case FSegment::EKind::Text:
				break;
		}

		if (Segment.Shaped.IsValid())
		{
			const float TextHeight = static_cast<float>(Segment.Shaped->GetMaxTextHeight());
			FSlateDrawElement::MakeShapedText(DrawElementsList, TextLayer,
				FPaintGeometry(FVector2f(Left + Segment.TextX * Zoom, Center.Y - TextHeight * 0.5f), FVector2f(Width, TextHeight), 1.f),
				Segment.Shaped.ToSharedRef(), ESlateDrawEffect::None, Segment.TextColor, FLinearColor::Transparent);
		}
	}

	const FSlateRect Rect(TopLeft, TopLeft + Size);
	Cache->Hits.Add({Rect, Pin});

	// The whole chip counts as its wire for hover and clicks, so its tooltip shows and the panel passes the click on
	if (InputPin && Rect.ContainsPoint(AbsoluteMousePosition))
	{
		SplineOverlapResult = FGraphSplineOverlapResult(OutputPin, InputPin, 0.f, 0.f, 1.f, true);
	}
}

TSharedPtr<IToolTip> FVA_ComboConnectionDrawingPolicy::GetConnectionToolTip(const SGraphPanel& GraphPanel, const FGraphSplineOverlapResult& OverlapData) const
{
	UEdGraphPin* Pin1 = nullptr;
	UEdGraphPin* Pin2 = nullptr;
	if (Cache && OverlapData.GetPins(GraphPanel, Pin1, Pin2))
	{
		const UEdGraphPin* OutputPin = Pin1->Direction == EGPD_Output ? Pin1 : Pin2;
		const FVA_ComboChipCache::FChip* Chip = Cache->Chips.Find(OutputPin);
		if (Chip && !Chip->ToolTip.IsEmpty())
		{
			return SNew(SToolTip).Text(Chip->ToolTip);
		}
	}

	return FConnectionDrawingPolicy::GetConnectionToolTip(GraphPanel, OverlapData);
}
