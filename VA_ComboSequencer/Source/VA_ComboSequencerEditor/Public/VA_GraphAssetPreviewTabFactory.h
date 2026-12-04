// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "WorkflowOrientedApp/WorkflowTabFactory.h"

class FVA_GraphAssetEditorApp;

// Preview tab of the combo asset editor: the selected combo nodes played on the preview mesh
class VA_COMBOSEQUENCEREDITOR_API FVA_GraphAssetPreviewTabFactory : public FWorkflowTabFactory
{
public:
	static const FName TabId;

	explicit FVA_GraphAssetPreviewTabFactory(const TSharedRef<FVA_GraphAssetEditorApp>& InApp);

	//~ Begin FWorkflowTabFactory interface
	virtual TSharedRef<SWidget> CreateTabBody(const FWorkflowTabSpawnInfo& Info) const override;
	virtual FText GetTabToolTipText(const FWorkflowTabSpawnInfo& Info) const override;
	//~ End FWorkflowTabFactory interface

private:
	TWeakPtr<FVA_GraphAssetEditorApp> App;
};
