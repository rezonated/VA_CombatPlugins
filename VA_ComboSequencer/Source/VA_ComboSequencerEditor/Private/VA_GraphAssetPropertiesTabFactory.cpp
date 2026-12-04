// Copyright (c) 2026 Vanan Andreas.

#include "VA_GraphAssetPropertiesTabFactory.h"

#include "Graph/VA_GraphAsset.h"
#include "IDetailsView.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "VA_GraphAssetEditorApp.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"

#define LOCTEXT_NAMESPACE "VA_GraphAssetPropertiesTabFactory"

const FName FVA_GraphAssetPropertiesTabFactory::TabId(TEXT("VA_GraphAssetPropertiesTab"));

FVA_GraphAssetPropertiesTabFactory::FVA_GraphAssetPropertiesTabFactory(const TSharedRef<FVA_GraphAssetEditorApp>& InApp)
	: FWorkflowTabFactory(TabId, InApp)
	, App(InApp)
{
	TabLabel = LOCTEXT("TabLabel", "Properties");
	ViewMenuDescription = LOCTEXT("ViewMenuDescription", "Displays the properties of the asset and the selected node.");
	ViewMenuTooltip = LOCTEXT("ViewMenuTooltip", "Show the properties view.");
}

TSharedRef<SWidget> FVA_GraphAssetPropertiesTabFactory::CreateTabBody(const FWorkflowTabSpawnInfo& Info) const
{
	const TSharedPtr<FVA_GraphAssetEditorApp> PinnedApp = App.Pin();
	if (!PinnedApp)
	{
		return SNullWidget::NullWidget;
	}

	FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));

	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.bAllowSearch = false;
	DetailsViewArgs.bHideSelectionTip = true;
	DetailsViewArgs.bLockable = false;
	DetailsViewArgs.bSearchInitialKeyFocus = true;
	DetailsViewArgs.bUpdatesFromSelection = false;
	DetailsViewArgs.NotifyHook = nullptr;
	DetailsViewArgs.bShowOptions = true;
	DetailsViewArgs.bShowModifiedPropertiesOption = false;
	DetailsViewArgs.bShowScrollBar = false;

	const TSharedRef<IDetailsView> AssetDetailsView = PropertyEditorModule.CreateDetailView(DetailsViewArgs);
	AssetDetailsView->SetObject(PinnedApp->GetWorkingAsset());

	const TSharedRef<IDetailsView> NodeDetailsView = PropertyEditorModule.CreateDetailView(DetailsViewArgs);
	NodeDetailsView->SetObject(nullptr);
	PinnedApp->SetSelectedNodeDetailView(NodeDetailsView);

	// clang-format off
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		.HAlign(HAlign_Fill)
		[
			AssetDetailsView
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		.HAlign(HAlign_Fill)
		[
			NodeDetailsView
		];
	// clang-format on
}

FText FVA_GraphAssetPropertiesTabFactory::GetTabToolTipText(const FWorkflowTabSpawnInfo& Info) const
{
	return LOCTEXT("TabToolTip", "Properties of the asset and the selected node");
}

#undef LOCTEXT_NAMESPACE
