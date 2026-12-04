// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "SGraphNode.h"

class UVA_EdGraphNodeBase;

// Start and End pills and the dashed transition node ("jump to" its target), with the same frame, badge and breakpoint states as combo nodes
class SVA_ComboGraphTerminalNode : public SGraphNode
{
public:
	SLATE_BEGIN_ARGS(SVA_ComboGraphTerminalNode) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UVA_EdGraphNodeBase* InNode);

	//~ Begin SGraphNode interface
	virtual void UpdateGraphNode() override;
	virtual void AddPin(const TSharedRef<SGraphPin>& PinToAdd) override;
	virtual const FSlateBrush* GetShadowBrush(bool bSelected) const override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	//~ End SGraphNode interface

private:
	bool IsTransitionNode() const;
};
