// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "WorkflowOrientedApp/WorkflowTabFactory.h"

class FVA_GraphAssetEditorApp;

// Graph tab of the combo asset editor
class VA_COMBOSEQUENCEREDITOR_API FVA_GraphAssetPrimaryTabFactory : public FWorkflowTabFactory
{
public:
	static const FName TabId;

	explicit FVA_GraphAssetPrimaryTabFactory(const TSharedRef<FVA_GraphAssetEditorApp>& InApp);

	//~ Begin FWorkflowTabFactory interface
	virtual TSharedRef<SWidget> CreateTabBody(const FWorkflowTabSpawnInfo& Info) const override;
	virtual FText GetTabToolTipText(const FWorkflowTabSpawnInfo& Info) const override;
	//~ End FWorkflowTabFactory interface

private:
	TWeakPtr<FVA_GraphAssetEditorApp> App;
};
