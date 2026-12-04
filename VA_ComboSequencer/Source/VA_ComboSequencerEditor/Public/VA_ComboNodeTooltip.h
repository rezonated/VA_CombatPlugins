// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "VA_ComboGraphPresentation.h"
#include "Widgets/SToolTip.h"

class UVA_EdGraphNode;

// A combo node's hover tooltip, as in Saved/Design/VA_ComboNodeTooltip: the montage, a timeline with times, the transitions, the fields that differ
// from their defaults, and the problems last. It rebuilds its content when it opens and the node's presentation or the key display changed.
class VA_COMBOSEQUENCEREDITOR_API SVA_ComboNodeTooltip : public SToolTip
{
public:
	SLATE_BEGIN_ARGS(SVA_ComboNodeTooltip) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UVA_EdGraphNode* InNode);

	//~ Begin IToolTip interface
	virtual void OnOpening() override;
	virtual bool IsEmpty() const override { return false; }
	//~ End IToolTip interface

	const FVA_ComboTooltipContent& GetContent() const { return Content; }
	UVA_EdGraphNode* GetNode() const { return Node.Get(); }

	// Test seam: the tooltip that opened last
	static TWeakPtr<SVA_ComboNodeTooltip> GetLastOpened() { return LastOpened; }

	// Builds the content input from the node and its graph: rule targets, issues, key display and breakpoint
	static FVA_ComboTooltipContent MakeContent(const UVA_EdGraphNode& InNode);

private:
	void Rebuild();
	TSharedRef<SWidget> MakeTicks() const;

	TWeakObjectPtr<UVA_EdGraphNode> Node;
	FVA_ComboTooltipContent Content;
	uint32 BuiltVersion = 0;
	EVA_ComboKeyDisplay BuiltKeyDisplay = EVA_ComboKeyDisplay::Action;

	static TWeakPtr<SVA_ComboNodeTooltip> LastOpened;
};
