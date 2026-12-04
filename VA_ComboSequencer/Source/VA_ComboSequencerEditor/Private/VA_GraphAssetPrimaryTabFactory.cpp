// Copyright (c) 2026 Vanan Andreas.

#include "VA_GraphAssetPrimaryTabFactory.h"

#include "GraphEditor.h"
#include "VA_GraphAssetEditorApp.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SNullWidget.h"

#define LOCTEXT_NAMESPACE "VA_GraphAssetPrimaryTabFactory"

const FName FVA_GraphAssetPrimaryTabFactory::TabId(TEXT("VA_GraphAssetPrimaryTab"));

FVA_GraphAssetPrimaryTabFactory::FVA_GraphAssetPrimaryTabFactory(const TSharedRef<FVA_GraphAssetEditorApp>& InApp)
	: FWorkflowTabFactory(TabId, InApp)
	, App(InApp)
{
	TabLabel = LOCTEXT("TabLabel", "Graph");
	ViewMenuDescription = LOCTEXT("ViewMenuDescription", "Displays the combo graph.");
	ViewMenuTooltip = LOCTEXT("ViewMenuTooltip", "Show the combo graph.");
	TabRole = ETabRole::NomadTab;
}

TSharedRef<SWidget> FVA_GraphAssetPrimaryTabFactory::CreateTabBody(const FWorkflowTabSpawnInfo& Info) const
{
	const TSharedPtr<FVA_GraphAssetEditorApp> PinnedApp = App.Pin();
	if (!PinnedApp)
	{
		return SNullWidget::NullWidget;
	}

	SGraphEditor::FGraphEditorEvents GraphEvents;
	GraphEvents.OnSelectionChanged.BindSP(PinnedApp.ToSharedRef(), &FVA_GraphAssetEditorApp::OnGraphSelectionChanged);
	GraphEvents.OnMouseButtonDown.BindSP(PinnedApp.ToSharedRef(), &FVA_GraphAssetEditorApp::HandleGraphClicked);
	GraphEvents.OnNodeDoubleClicked.BindSP(PinnedApp.ToSharedRef(), &FVA_GraphAssetEditorApp::HandleNodeDoubleClicked);

	// clang-format off
	const TSharedRef<SGraphEditor> GraphEditor = SNew(SGraphEditor)
		.IsEditable(true)
		.AdditionalCommands(PinnedApp->GetGraphEditorCommands())
		.Appearance(PinnedApp.ToSharedRef(), &FVA_GraphAssetEditorApp::GetGraphAppearance)
		.GraphEvents(GraphEvents)
		.GraphToEdit(PinnedApp->GetWorkingGraph());
	// clang-format on
	PinnedApp->SetWorkingGraphUi(GraphEditor);

	return GraphEditor;
}

FText FVA_GraphAssetPrimaryTabFactory::GetTabToolTipText(const FWorkflowTabSpawnInfo& Info) const
{
	return LOCTEXT("TabToolTip", "The combo graph");
}

#undef LOCTEXT_NAMESPACE
