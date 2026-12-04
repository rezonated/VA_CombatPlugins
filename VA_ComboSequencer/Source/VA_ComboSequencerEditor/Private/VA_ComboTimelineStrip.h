// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"

struct FVA_ComboTimeline;

// A montage timeline bar: transition windows, event notifies, the blend-out and a PIE playhead. It paints from data its owner caches.
class SVA_ComboTimelineStrip : public SLeafWidget
{
public:
	DECLARE_DELEGATE_RetVal(const FVA_ComboTimeline*, FOnGetTimeline);

	// The playhead in play seconds, negative while nothing plays
	DECLARE_DELEGATE_RetVal(float, FOnGetPlayhead);

	SLATE_BEGIN_ARGS(SVA_ComboTimelineStrip) : _Height(10.f) {}
	SLATE_ARGUMENT(float, Height)
	SLATE_EVENT(FOnGetTimeline, OnGetTimeline)
	SLATE_EVENT(FOnGetPlayhead, OnGetPlayhead)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	//~ Begin SWidget interface
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;
	//~ End SWidget interface

private:
	float Height = 10.f;
	FOnGetTimeline OnGetTimeline;
	FOnGetPlayhead OnGetPlayhead;
};
