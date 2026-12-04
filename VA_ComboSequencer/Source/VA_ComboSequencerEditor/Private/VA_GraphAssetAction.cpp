// Copyright (c) 2026 Vanan Andreas.

#include "VA_GraphAssetAction.h"

#include "Graph/VA_GraphAsset.h"
#include "Styling/AppStyle.h"
#include "ToolMenuSection.h"
#include "VA_ComboGraphJson.h"
#include "VA_GraphAssetEditorApp.h"

#define LOCTEXT_NAMESPACE "VA_GraphAssetAction"

FText FVA_GraphAssetAction::GetName() const
{
	return LOCTEXT("ComboAssetName", "Combo Asset");
}

UClass* FVA_GraphAssetAction::GetSupportedClass() const
{
	return UVA_GraphAsset::StaticClass();
}

void FVA_GraphAssetAction::OpenAssetEditor(const TArray<UObject*>& InObjects, TSharedPtr<IToolkitHost> EditWithinLevelEditor)
{
	const EToolkitMode::Type Mode = EditWithinLevelEditor.IsValid() ? EToolkitMode::WorldCentric : EToolkitMode::Standalone;
	for (UObject* Object : InObjects)
	{
		if (UVA_GraphAsset* GraphAsset = Cast<UVA_GraphAsset>(Object))
		{
			const TSharedRef<FVA_GraphAssetEditorApp> Editor = MakeShared<FVA_GraphAssetEditorApp>();
			Editor->InitEditor(Mode, EditWithinLevelEditor, GraphAsset);
		}
	}
}

void FVA_GraphAssetAction::GetActions(const TArray<UObject*>& InObjects, FToolMenuSection& Section)
{
	const TArray<TWeakObjectPtr<UVA_GraphAsset>> Assets = GetTypedWeakObjectPtrs<UVA_GraphAsset>(InObjects);
	auto GetAssets = [Assets]()
	{
		TArray<UVA_GraphAsset*> Loaded;
		for (const TWeakObjectPtr<UVA_GraphAsset>& Asset : Assets)
		{
			if (UVA_GraphAsset* Target = Asset.Get())
			{
				Loaded.Add(Target);
			}
		}
		return Loaded;
	};
	const FCanExecuteAction IsSingleAsset = FCanExecuteAction::CreateLambda([Assets]() { return Assets.Num() == 1; });
	const FName AppStyle = FAppStyle::GetAppStyleSetName();

	Section.AddMenuEntry(TEXT("VA_ComboExportJson"), LOCTEXT("ExportJson", "Export JSON..."),
		LOCTEXT("ExportJsonTooltip", "Write each selected combo graph to a JSON file"), FSlateIcon(AppStyle, TEXT("Icons.Export")),
		FUIAction(FExecuteAction::CreateLambda([GetAssets]() { VA_ComboGraphJson::ExportToFilesWithDialog(GetAssets()); })));
	Section.AddMenuEntry(TEXT("VA_ComboCopyJson"), LOCTEXT("CopyJson", "Copy as JSON"),
		LOCTEXT("CopyJsonTooltip", "Copy the combo graph to the clipboard as JSON"), FSlateIcon(AppStyle, TEXT("Icons.Clipboard")),
		FUIAction(FExecuteAction::CreateLambda(
					  [GetAssets]()
					  {
						  for (const UVA_GraphAsset* Asset : GetAssets())
						  {
							  VA_ComboGraphJson::CopyToClipboard(*Asset);
						  }
					  }),
			IsSingleAsset));
	Section.AddMenuEntry(TEXT("VA_ComboImportJson"), LOCTEXT("ImportJson", "Import JSON..."),
		LOCTEXT("ImportJsonTooltip", "Replace the combo graph with a JSON file"), FSlateIcon(AppStyle, TEXT("Icons.Import")),
		FUIAction(FExecuteAction::CreateLambda(
					  [GetAssets]()
					  {
						  for (UVA_GraphAsset* Asset : GetAssets())
						  {
							  VA_ComboGraphJson::ImportFromFileWithDialog(*Asset);
						  }
					  }),
			IsSingleAsset));
}

#undef LOCTEXT_NAMESPACE
