// Copyright (c) 2026 Vanan Andreas.

#include "VA_GraphAssetFrameDataTabFactory.h"

#include "SVA_ComboFrameDataTable.h"
#include "VA_GraphAssetEditorApp.h"
#include "Widgets/SNullWidget.h"

#define LOCTEXT_NAMESPACE "VA_GraphAssetFrameDataTabFactory"

const FName FVA_GraphAssetFrameDataTabFactory::TabId(TEXT("VA_GraphAssetFrameDataTab"));

FVA_GraphAssetFrameDataTabFactory::FVA_GraphAssetFrameDataTabFactory(const TSharedRef<FVA_GraphAssetEditorApp>& InApp)
	: FWorkflowTabFactory(TabId, InApp)
	, App(InApp)
{
	TabLabel = LOCTEXT("TabLabel", "Frame Data");
	ViewMenuDescription = LOCTEXT("ViewMenuDescription", "Lists the times of each combo node and rule in seconds and frames.");
	ViewMenuTooltip = LOCTEXT("ViewMenuTooltip", "Show the frame data table.");
}

TSharedRef<SWidget> FVA_GraphAssetFrameDataTabFactory::CreateTabBody(const FWorkflowTabSpawnInfo& Info) const
{
	const TSharedPtr<FVA_GraphAssetEditorApp> PinnedApp = App.Pin();
	if (!PinnedApp)
	{
		return SNullWidget::NullWidget;
	}

	const TSharedRef<SVA_ComboFrameDataTable> Table =
		SNew(SVA_ComboFrameDataTable)
			.OnRowClicked(SVA_ComboFrameDataTable::FOnRowClicked::CreateSP(PinnedApp.ToSharedRef(), &FVA_GraphAssetEditorApp::SelectFrameDataRow));
	PinnedApp->SetFrameDataTable(Table);
	return Table;
}

FText FVA_GraphAssetFrameDataTabFactory::GetTabToolTipText(const FWorkflowTabSpawnInfo& Info) const
{
	return LOCTEXT("TabToolTip", "The times of each combo node and rule in seconds and frames. Click a row to select its node.");
}

#undef LOCTEXT_NAMESPACE
