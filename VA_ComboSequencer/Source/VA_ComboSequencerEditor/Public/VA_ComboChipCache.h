// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Layout/SlateRect.h"
#include "UObject/ObjectKey.h"
#include "VA_ComboGraphPresentation.h"

class FShapedGlyphSequence;
class UEdGraph;
class UEdGraphNode;
class UEdGraphPin;

// The wire chips of one combo graph, laid out when the asset editor validates the graph and painted by the connection drawing policy. Paint only
// reads the layouts. It shapes their text again only when the zoom changes, and records where each chip was drawn for clicks.
class VA_COMBOSEQUENCEREDITOR_API FVA_ComboChipCache
{
public:
	struct FSegment
	{
		enum class EKind : uint8
		{
			Text,
			KeyBox,
			FaceButton,
			WindowMark,
			// The charge meter's bars, from the chip's MeterRank and MeterCount
			Meter
		};

		EKind Kind = EKind::Text;
		FString Text;
		FSlateFontInfo Font;
		FLinearColor TextColor = FLinearColor::White;
		FLinearColor BoxColor = FLinearColor::Transparent;

		// Layout units from the chip's left edge, at zoom 1
		float X = 0.f;
		float Width = 0.f;
		float TextX = 0.f;

		TSharedPtr<const FShapedGlyphSequence> Shaped;
	};

	struct FChip
	{
		FVA_ComboChipModel Model;
		TArray<FSegment, TInlineAllocator<6>> Segments;
		FVector2f Size = FVector2f::ZeroVector;
		FLinearColor Back = FLinearColor::Black;
		FLinearColor Border = FLinearColor::Black;
		FText ToolTip;
		TWeakObjectPtr<UEdGraphNode> Node;
		int32 RuleIndex = INDEX_NONE;

		// The first segments show the key: its box, "+N" and "no key"
		uint8 NumKeySegments = 0;
	};

	// The charge meter's bars, in layout units at zoom 1
	static constexpr float MeterBarWidth = 4.f;
	static constexpr float MeterBarHeight = 10.f;
	static constexpr float MeterBarGap = 2.f;

	struct FHit
	{
		FSlateRect Rect;
		const UEdGraphPin* Pin = nullptr;
	};

	// By output pin
	TMap<const UEdGraphPin*, FChip> Chips;

	// Where the last paint drew each chip, in paint space: absolute coordinates relative to the window, without its position on the desktop
	TArray<FHit> Hits;

	// The last paint's node rects with their pins, which chips keep clear of. Reused by every paint.
	TArray<FSlateRect> NodeRects;

	// Outlined as the selected rule
	const UEdGraphPin* SelectedPin = nullptr;

	// Lays the chip out at zoom 1. Needs Slate for font measurement.
	static FChip MakeChip(const FVA_ComboChipModel& Model);

	// The chip's segments as one line of text, with "WIN" for the window mark and without the meter. Without the key when bWithKey is false.
	static FString MakeText(const FChip& Chip, bool bWithKey = true);

	// Shapes every chip's text for Zoom, unless it already is
	void Reshape(float Zoom);
	void InvalidateShapes() { ShapedZoom = -1.f; }

	// PaintPosition is in the same paint space as Hits
	const UEdGraphPin* FindPinAt(const FVector2f& PaintPosition) const;

	// The connection drawing policy finds a graph's cache here
	static void Register(const UEdGraph& Graph, const TSharedRef<FVA_ComboChipCache>& Cache);
	static void Unregister(const UEdGraph& Graph);
	static TSharedPtr<FVA_ComboChipCache> Find(const UEdGraph* Graph);

private:
	float ShapedZoom = -1.f;
};
