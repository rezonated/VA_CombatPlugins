// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "SEditorViewport.h"

class FVA_ComboPreviewScene;
class FVA_ComboPreviewViewportClient;

// The Preview tab's viewport: the preview scene, a Replay, Stop, Loop, Input and Target bar, and the playing node and transitions as text
class SVA_ComboPreviewViewport : public SEditorViewport
{
public:
	SLATE_BEGIN_ARGS(SVA_ComboPreviewViewport) {}
	// Replay plans the selection again, so edits since the last selection change play
	SLATE_EVENT(FSimpleDelegate, OnReplay)
	// Turns the input playground on or off. The camera moves to a side view of the playground, or back to the anim preview's view.
	SLATE_EVENT(FSimpleDelegate, OnToggleInput)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FVA_ComboPreviewScene>& InScene);

protected:
	//~ Begin SEditorViewport interface
	virtual TSharedRef<FEditorViewportClient> MakeEditorViewportClient() override;
	virtual void PopulateViewportOverlays(TSharedRef<SOverlay> Overlay) override;
	//~ End SEditorViewport interface

private:
	TSharedPtr<FVA_ComboPreviewScene> Scene;
	TSharedPtr<FVA_ComboPreviewViewportClient> ViewportClient;
	FSimpleDelegate OnReplay;
	FSimpleDelegate OnToggleInput;
};
