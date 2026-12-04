// Copyright (c) 2026 Vanan Andreas.

#include "VA_GraphAssetAppMode.h"

#include "Framework/Docking/TabManager.h"
#include "VA_GraphAssetEditorApp.h"
#include "VA_GraphAssetFrameDataTabFactory.h"
#include "VA_GraphAssetPreviewTabFactory.h"
#include "VA_GraphAssetPrimaryTabFactory.h"
#include "VA_GraphAssetPropertiesTabFactory.h"

const FName FVA_GraphAssetAppMode::ModeName(TEXT("VA_GraphAssetAppMode"));

FVA_GraphAssetAppMode::FVA_GraphAssetAppMode(const TSharedRef<FVA_GraphAssetEditorApp>& InApp) : FApplicationMode(ModeName), App(InApp)
{
	Tabs.RegisterFactory(MakeShared<FVA_GraphAssetPrimaryTabFactory>(InApp));
	Tabs.RegisterFactory(MakeShared<FVA_GraphAssetPropertiesTabFactory>(InApp));
	Tabs.RegisterFactory(MakeShared<FVA_GraphAssetPreviewTabFactory>(InApp));
	Tabs.RegisterFactory(MakeShared<FVA_GraphAssetFrameDataTabFactory>(InApp));

	TabLayout = FTabManager::NewLayout(TEXT("VA_GraphAssetAppMode_Layout_v3"))
					->AddArea(FTabManager::NewPrimaryArea()
							->SetOrientation(Orient_Vertical)
							->Split(FTabManager::NewSplitter()
									->SetOrientation(Orient_Horizontal)
									->Split(FTabManager::NewSplitter()
											->SetOrientation(Orient_Vertical)
											->SetSizeCoefficient(0.7f)
											->Split(FTabManager::NewStack()->SetSizeCoefficient(0.72f)->AddTab(
												FVA_GraphAssetPrimaryTabFactory::TabId, ETabState::OpenedTab))
											->Split(FTabManager::NewStack()->SetSizeCoefficient(0.28f)->AddTab(
												FVA_GraphAssetFrameDataTabFactory::TabId, ETabState::OpenedTab)))
									->Split(FTabManager::NewSplitter()
											->SetOrientation(Orient_Vertical)
											->SetSizeCoefficient(0.3f)
											->Split(FTabManager::NewStack()->SetSizeCoefficient(0.4f)->AddTab(
												FVA_GraphAssetPreviewTabFactory::TabId, ETabState::OpenedTab))
											->Split(FTabManager::NewStack()->SetSizeCoefficient(0.6f)->AddTab(
												FVA_GraphAssetPropertiesTabFactory::TabId, ETabState::OpenedTab)))));
}

void FVA_GraphAssetAppMode::RegisterTabFactories(TSharedPtr<FTabManager> InTabManager)
{
	if (const TSharedPtr<FVA_GraphAssetEditorApp> PinnedApp = App.Pin())
	{
		PinnedApp->PushTabFactories(Tabs);
	}
}
