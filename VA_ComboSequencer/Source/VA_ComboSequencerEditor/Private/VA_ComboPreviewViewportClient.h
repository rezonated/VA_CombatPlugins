// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "EditorViewportClient.h"

class FVA_ComboPreviewScene;

// The Preview viewport's client. While the input playground captures input, keys, mouse buttons, gamepad buttons and axes go to the playground's
// player controller as PIE's viewport sends them to the game, and the camera follows the character. Escape and a focus loss release the
// capture, and a click in the viewport captures again.
class FVA_ComboPreviewViewportClient : public FEditorViewportClient
{
public:
	FVA_ComboPreviewViewportClient(const TSharedRef<FVA_ComboPreviewScene>& InScene, const TSharedRef<SEditorViewport>& InViewport);

	//~ Begin FEditorViewportClient interface
	virtual void Tick(float DeltaSeconds) override;
	virtual bool InputKey(const FInputKeyEventArgs& EventArgs) override;
	virtual bool InputAxis(const FInputKeyEventArgs& Args) override;
	virtual void LostFocus(FViewport* InViewport) override;
	//~ End FEditorViewportClient interface

private:
	TWeakPtr<FVA_ComboPreviewScene> Scene;

	// The camera's offset from the character while it follows
	FVector FollowOffset = FVector::ZeroVector;
	bool bFollowing = false;
};
