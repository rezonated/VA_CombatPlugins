// Copyright (c) 2026 Vanan Andreas.

#include "VA_GraphAssetPreviewTabFactory.h"

#include "SVA_ComboPreviewViewport.h"
#include "VA_GraphAssetEditorApp.h"
#include "Widgets/SNullWidget.h"

#define LOCTEXT_NAMESPACE "VA_GraphAssetPreviewTabFactory"

const FName FVA_GraphAssetPreviewTabFactory::TabId(TEXT("VA_GraphAssetPreviewTab"));

FVA_GraphAssetPreviewTabFactory::FVA_GraphAssetPreviewTabFactory(const TSharedRef<FVA_GraphAssetEditorApp>& InApp)
	: FWorkflowTabFactory(TabId, InApp)
	, App(InApp)
{
	TabLabel = LOCTEXT("TabLabel", "Preview");
	ViewMenuDescription = LOCTEXT("ViewMenuDescription", "Plays the selected combo nodes on the preview mesh.");
	ViewMenuTooltip = LOCTEXT("ViewMenuTooltip", "Show the animation preview.");
}

TSharedRef<SWidget> FVA_GraphAssetPreviewTabFactory::CreateTabBody(const FWorkflowTabSpawnInfo& Info) const
{
	const TSharedPtr<FVA_GraphAssetEditorApp> PinnedApp = App.Pin();
	if (!PinnedApp)
	{
		return SNullWidget::NullWidget;
	}

	const TSharedRef<SVA_ComboPreviewViewport> Viewport =
		SNew(SVA_ComboPreviewViewport, PinnedApp->GetOrCreatePreviewScene())
			.OnReplay(FSimpleDelegate::CreateSP(PinnedApp.ToSharedRef(), &FVA_GraphAssetEditorApp::ReplayPreview))
			.OnToggleInput(FSimpleDelegate::CreateSP(PinnedApp.ToSharedRef(), &FVA_GraphAssetEditorApp::TogglePlayground));
	PinnedApp->SetPreviewViewport(Viewport);
	return Viewport;
}

FText FVA_GraphAssetPreviewTabFactory::GetTabToolTipText(const FWorkflowTabSpawnInfo& Info) const
{
	return LOCTEXT("TabToolTip", "The selected combo nodes played on the preview mesh");
}

#undef LOCTEXT_NAMESPACE
