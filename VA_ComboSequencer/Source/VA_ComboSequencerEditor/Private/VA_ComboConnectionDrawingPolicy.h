// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "ConnectionDrawingPolicy.h"
#include "VA_ComboChipCache.h"

class UEdGraph;

// Combo graph wires: grey with arrowheads, cyan into the node that runs in PIE, and a chip at each rule wire's midpoint. A wire's hover tooltip
// lists its action's mappings.
class FVA_ComboConnectionDrawingPolicy : public FConnectionDrawingPolicy
{
public:
	FVA_ComboConnectionDrawingPolicy(int32 InBackLayerID, int32 InFrontLayerID, float InZoomFactor, const FSlateRect& InClippingRect,
		FSlateWindowElementList& InDrawElements, const UEdGraph* InGraph);

	//~ Begin FConnectionDrawingPolicy interface
	using FConnectionDrawingPolicy::DrawSplineWithArrow;
	virtual void Draw(TMap<TSharedRef<SWidget>, FArrangedWidget>& InPinGeometries, FArrangedChildren& ArrangedNodes) override;
	virtual void DetermineWiringStyle(UEdGraphPin* OutputPin, UEdGraphPin* InputPin, FConnectionParams& Params) override;
	virtual void DrawSplineWithArrow(const FVector2f& StartPoint, const FVector2f& EndPoint, const FConnectionParams& Params) override;
	virtual TSharedPtr<IToolTip> GetConnectionToolTip(const SGraphPanel& GraphPanel, const FGraphSplineOverlapResult& OverlapData) const override;
	//~ End FConnectionDrawingPolicy interface

private:
	void DrawChip(const FVA_ComboChipCache::FChip& Chip, UEdGraphPin* OutputPin, UEdGraphPin* InputPin, const FVector2f& Center);

	TSharedPtr<FVA_ComboChipCache> Cache;
};
