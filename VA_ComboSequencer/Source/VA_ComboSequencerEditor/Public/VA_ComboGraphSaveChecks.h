// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Graph/VA_GraphValidation.h"
#include "UObject/ObjectSaveContext.h"
#include "Widgets/Notifications/SNotificationList.h"

class UVA_GraphAsset;

// Reports combo graph issues on save: the "Combo Graph" Message Log listing, the combo editor's fail toast, and a toast for saves with errors
// through any other path. Only the combo editor's own Save refuses. Autosaves and procedural saves are never checked.
class VA_COMBOSEQUENCEREDITOR_API FVA_ComboGraphSaveChecks
{
public:
	static const FName LogName;

	// The editor module calls these at startup and shutdown
	static void Register();
	static void Unregister();

	// Adds a page for Asset to the listing, one message per issue. Clicking a node name opens the asset editor at that node.
	static void ReportIssues(const UVA_GraphAsset& Asset, TConstArrayView<FVA_GraphIssue> Issues);

	// The toast of a refused save: the asset, its first three errors, and the buttons Show errors, Save anyway and Dismiss.
	// It stays until a button is used.
	static void ShowSaveRefused(const UVA_GraphAsset& Asset, TConstArrayView<FVA_GraphIssue> Issues, FSimpleDelegate SaveAnyway);

	// Runs Save with the saved-with-errors toast suppressed, for the combo editor's Save anyway
	static void SaveAnyway(TFunctionRef<void()> Save);

	static void OpenLog();

	// Opens the asset's editor and selects and centres the node whose node info has NodeGuid
	static void FocusNode(const FSoftObjectPath& AssetPath, const FGuid& NodeGuid);

	// Shows a combo editor toast and records it for the test seam below. The preview's toasts use it too.
	static void ShowToast(FNotificationInfo& Info);

	// Test seam: the last toast shown and the number shown so far
	struct FToastRecord
	{
		FText Text;
		FText SubText;
		TArray<FNotificationButtonInfo> Buttons;
		TWeakPtr<SNotificationItem> Item;
	};
	static const FToastRecord& GetLastToast() { return LastToast; }
	static int32 GetNumToasts() { return NumToasts; }

private:
	static void HandleGraphAssetPreSave(const UVA_GraphAsset& Asset, FObjectPreSaveContext SaveContext);

	static FDelegateHandle PreSaveHandle;
	static bool bSavingAnyway;
	static FToastRecord LastToast;
	static int32 NumToasts;
};
