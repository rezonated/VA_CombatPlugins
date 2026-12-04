// Copyright (c) 2026 Vanan Andreas.

#include "SVA_ComboPreviewViewport.h"

#include "EditorViewportClient.h"
#include "Framework/MetaData/DriverMetaData.h"
#include "Styling/AppStyle.h"
#include "VA_ComboGraphPresentation.h"
#include "VA_ComboPreviewScene.h"
#include "VA_ComboPreviewViewportClient.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SVA_ComboPreviewViewport"

namespace SVA_ComboPreviewViewportPrivate
{
	void LookAt(FEditorViewportClient& Client, const FVector& ViewLocation, const FVector& Target)
	{
		Client.SetViewLocation(ViewLocation);
		Client.SetViewRotation((Target - ViewLocation).Rotation());
	}

	// Three quarters from the front of a mesh that faces +Y, as skeletal meshes import
	void SetPreviewView(FEditorViewportClient& Client)
	{
		LookAt(Client, FVector(120.f, 200.f, 120.f), FVector(0.f, 0.f, 90.f));
	}

	// From the side, so the playground character, the target dummy in front of it and the path of its root motion are in view
	void SetPlaygroundView(FEditorViewportClient& Client)
	{
		LookAt(Client, FVector(380.f, 0.f, 150.f), FVector(0.f, 150.f, 90.f));
	}
} // namespace SVA_ComboPreviewViewportPrivate

void SVA_ComboPreviewViewport::Construct(const FArguments& InArgs, const TSharedRef<FVA_ComboPreviewScene>& InScene)
{
	Scene = InScene;
	OnReplay = InArgs._OnReplay;
	OnToggleInput = InArgs._OnToggleInput;

	SEditorViewport::Construct(SEditorViewport::FArguments());
}

TSharedRef<FEditorViewportClient> SVA_ComboPreviewViewport::MakeEditorViewportClient()
{
	ViewportClient = MakeShared<FVA_ComboPreviewViewportClient>(Scene.ToSharedRef(), SharedThis(this));
	ViewportClient->ViewportType = LVT_Perspective;
	ViewportClient->bSetListenerPosition = false;
	ViewportClient->SetRealtime(true);
	SVA_ComboPreviewViewportPrivate::SetPreviewView(*ViewportClient);
	return ViewportClient.ToSharedRef();
}

void SVA_ComboPreviewViewport::PopulateViewportOverlays(TSharedRef<SOverlay> Overlay)
{
	SEditorViewport::PopulateViewportOverlays(Overlay);

	const TSharedRef<FVA_ComboPreviewScene> SceneRef = Scene.ToSharedRef();
	const FVector2D ShadowOffset(1.f, 1.f);

	// clang-format off
	Overlay->AddSlot()
	.VAlign(VAlign_Top)
	.HAlign(HAlign_Left)
	.Padding(4.f)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(2.f)
			[
				SNew(SButton)
				.AddMetaData(FDriverMetaData::Id(TEXT("VA_ComboPreviewReplay")))
				.Text(LOCTEXT("Replay", "Replay"))
				.ToolTipText(LOCTEXT("ReplayTooltip", "Play the selected combo nodes again from the first"))
				.OnClicked_Lambda([this]()
				{
					OnReplay.ExecuteIfBound();
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(2.f)
			[
				SNew(SButton)
				.AddMetaData(FDriverMetaData::Id(TEXT("VA_ComboPreviewStop")))
				.Text(LOCTEXT("Stop", "Stop"))
				.ToolTipText(LOCTEXT("StopTooltip", "Stop the preview"))
				.OnClicked_Lambda([SceneRef]()
				{
					SceneRef->Stop();
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(6.f, 2.f)
			[
				SNew(SCheckBox)
				.AddMetaData(FDriverMetaData::Id(TEXT("VA_ComboPreviewLoop")))
				.ToolTipText(LOCTEXT("LoopTooltip", "Play the selected combo nodes again after the last one ends"))
				.IsChecked_Lambda([SceneRef]() { return SceneRef->IsLooping() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([SceneRef](ECheckBoxState State) { SceneRef->SetLoop(State == ECheckBoxState::Checked); })
				[
					SNew(STextBlock)
					.Text(LOCTEXT("Loop", "Loop"))
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(6.f, 2.f)
			[
				SNew(SCheckBox)
				.AddMetaData(FDriverMetaData::Id(TEXT("VA_ComboPreviewInput")))
				.ToolTipText(LOCTEXT("InputTooltip", "Run the combo on a preview character with the asset's input. Press the mapped keys or gamepad buttons in the viewport. Esc releases the keys, a click in the viewport captures them again."))
				.IsChecked_Lambda([SceneRef]() { return SceneRef->IsPlaygroundActive() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState State)
				{
					OnToggleInput.ExecuteIfBound();
					if (Scene->IsPlaygroundActive())
					{
						SVA_ComboPreviewViewportPrivate::SetPlaygroundView(*ViewportClient);
					}
					else
					{
						SVA_ComboPreviewViewportPrivate::SetPreviewView(*ViewportClient);
					}
				})
				[
					SNew(STextBlock)
					.Text(LOCTEXT("Input", "Input"))
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(6.f, 2.f)
			[
				SNew(SCheckBox)
				.AddMetaData(FDriverMetaData::Id(TEXT("VA_ComboPreviewTarget")))
				.ToolTipText(LOCTEXT("TargetTooltip", "Place a target dummy in front of the input playground's character, so nodes that require a target can run"))
				.IsChecked_Lambda([SceneRef]() { return SceneRef->HasTargetDummy() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([SceneRef](ECheckBoxState State) { SceneRef->SetTargetDummy(State == ECheckBoxState::Checked); })
				[
					SNew(STextBlock)
					.Text(LOCTEXT("Target", "Target"))
				]
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.f, 6.f, 4.f, 0.f)
		[
			SNew(STextBlock)
			.Font(FAppStyle::GetFontStyle(TEXT("BoldFont")))
			.ShadowOffset(ShadowOffset)
			.Text_Lambda([SceneRef]() { return SceneRef->GetStatusText(); })
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.f, 2.f, 4.f, 0.f)
		[
			SNew(STextBlock)
			.Font(FAppStyle::GetFontStyle(TEXT("BoldFont")))
			.ShadowOffset(ShadowOffset)
			.ColorAndOpacity(VA_ComboGraphColors::ChargeOn)
			.Visibility_Lambda([SceneRef]() { return SceneRef->GetChargeText().IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
			.Text_Lambda([SceneRef]() { return SceneRef->GetChargeText(); })
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.f, 2.f)
		[
			SNew(STextBlock)
			.ShadowOffset(ShadowOffset)
			.Text_Lambda([SceneRef]() { return SceneRef->GetTransitionsText(); })
		]
	];
	// clang-format on
}

#undef LOCTEXT_NAMESPACE
