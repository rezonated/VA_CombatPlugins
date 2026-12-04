// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "WorkflowOrientedApp/ApplicationMode.h"
#include "WorkflowOrientedApp/WorkflowTabManager.h"

class FVA_GraphAssetEditorApp;

// The only mode of the combo asset editor: the graph tab with the frame data tab under it, and the preview tab above the properties tab
class VA_COMBOSEQUENCEREDITOR_API FVA_GraphAssetAppMode : public FApplicationMode
{
public:
	static const FName ModeName;

	explicit FVA_GraphAssetAppMode(const TSharedRef<FVA_GraphAssetEditorApp>& InApp);

	//~ Begin FApplicationMode interface
	virtual void RegisterTabFactories(TSharedPtr<FTabManager> InTabManager) override;
	//~ End FApplicationMode interface

private:
	TWeakPtr<FVA_GraphAssetEditorApp> App;
	FWorkflowAllowedTabSet Tabs;
};
