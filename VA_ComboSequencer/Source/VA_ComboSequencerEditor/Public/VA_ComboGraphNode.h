// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "SGraphNode.h"
#include "VA_ComboGraphPresentation.h"

class SVA_ComboNodeTooltip;
class UVA_EdGraphNode;
class UVA_EdGraphNodeBase;

// Combo node widget in the A1 style: a left accent stripe, a header with the name and speed, the montage thumbnail with its name, length and flag
// chips, a timeline strip, and output pins on the right edge numbered by rule order. Issues pulse the frame and show an "N ISSUES" badge.
// Its AutomationDriver id is "VA_ComboGraphNode_" followed by the node name, or by the node's index in the graph when it has no name.
class VA_COMBOSEQUENCEREDITOR_API SVA_ComboGraphNode : public SGraphNode
{
public:
	SLATE_BEGIN_ARGS(SVA_ComboGraphNode) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UVA_EdGraphNode* InNode);

	//~ Begin SGraphNode interface
	virtual void UpdateGraphNode() override;
	virtual void AddPin(const TSharedRef<SGraphPin>& PinToAdd) override;
	virtual TSharedPtr<SToolTip> GetComplexTooltip() override;
	virtual const FSlateBrush* GetShadowBrush(bool bSelected) const override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	//~ End SGraphNode interface

	// The frame state of a combo graph node widget: selection, PIE state and issues
	static FVA_ComboNodeFrame MakeFrame(const SGraphNode& Widget, const UVA_EdGraphNodeBase& Node);

	// The node runs in PIE, has a breakpoint, and PIE is paused
	static bool IsPausedHere(const UVA_EdGraphNodeBase& Node);

	// Shared by the combo graph's node widgets: the issue badge and, while paused here, the PAUSED tag
	static TSharedRef<SWidget> MakeCornerTags(const UVA_EdGraphNodeBase& Node);

	// The yellow arrow left of a node paused at a breakpoint
	static void PaintPausedArrow(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId);

private:
	const FVA_ComboNodePresentation& GetPresentation() const;
	TSharedRef<SWidget> CreateMontageThumbnailWidget() const;
	TSharedRef<SWidget> CreateFlagChips() const;
	float GetPlayhead() const;

	TSharedPtr<SVA_ComboNodeTooltip> Tooltip;
};
