// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboPreviewViewportClient.h"

#include "GameFramework/Character.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "SEditorViewport.h"
#include "VA_ComboPreviewCharacter.h"
#include "VA_ComboPreviewScene.h"

FVA_ComboPreviewViewportClient::FVA_ComboPreviewViewportClient(const TSharedRef<FVA_ComboPreviewScene>& InScene, const TSharedRef<SEditorViewport>& InViewport)
	: FEditorViewportClient(nullptr, &InScene.Get(), InViewport)
	, Scene(InScene)
{
}

void FVA_ComboPreviewViewportClient::Tick(float DeltaSeconds)
{
	FEditorViewportClient::Tick(DeltaSeconds);

	// The camera keeps its offset from the character from the frame the capture started, and stays where it is after the release
	const TSharedPtr<FVA_ComboPreviewScene> PinnedScene = Scene.Pin();
	const ACharacter* Character = PinnedScene && PinnedScene->IsCapturingInput() ? PinnedScene->GetPlaygroundCharacter() : nullptr;
	if (!Character)
	{
		bFollowing = false;
		return;
	}

	PinnedScene->SetViewYaw(GetViewRotation().Yaw);
	const FVector CharacterLocation = Character->GetActorLocation();
	if (!bFollowing)
	{
		FollowOffset = GetViewLocation() - CharacterLocation;
		bFollowing = true;
	}
	SetViewLocation(CharacterLocation + FollowOffset);
}

bool FVA_ComboPreviewViewportClient::InputKey(const FInputKeyEventArgs& EventArgs)
{
	const TSharedPtr<FVA_ComboPreviewScene> PinnedScene = Scene.Pin();
	if (!PinnedScene || !PinnedScene->IsPlaygroundActive())
	{
		return FEditorViewportClient::InputKey(EventArgs);
	}

	if (!PinnedScene->IsCapturingInput())
	{
		// A click into the viewport captures again, as a click into the PIE viewport does, and does not reach the game
		if (EventArgs.Key == EKeys::LeftMouseButton && EventArgs.Event == IE_Pressed)
		{
			PinnedScene->SetCaptureInput(true);
			return true;
		}
		return FEditorViewportClient::InputKey(EventArgs);
	}

	if (EventArgs.Key == EKeys::Escape)
	{
		if (EventArgs.Event == IE_Pressed)
		{
			PinnedScene->SetCaptureInput(false);
		}
		return true;
	}

	// Consumed even when the controller ignores it, so a captured click never moves the camera
	PinnedScene->InputKey(EventArgs);
	return true;
}

bool FVA_ComboPreviewViewportClient::InputAxis(const FInputKeyEventArgs& Args)
{
	const TSharedPtr<FVA_ComboPreviewScene> PinnedScene = Scene.Pin();
	if (!PinnedScene || !PinnedScene->IsCapturingInput())
	{
		return FEditorViewportClient::InputAxis(Args);
	}

	// Sticks, triggers and mouse movement, which the controller's player input takes like keys (APlayerController::InputKey)
	PinnedScene->InputKey(Args);
	return true;
}

void FVA_ComboPreviewViewportClient::LostFocus(FViewport* InViewport)
{
	if (const TSharedPtr<FVA_ComboPreviewScene> PinnedScene = Scene.Pin())
	{
		PinnedScene->SetCaptureInput(false);
	}
	FEditorViewportClient::LostFocus(InViewport);
}
