// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboSequencerEditorStyle.h"

#include "Brushes/SlateImageBrush.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "VA_ComboSequencerEditorLog.h"

const FName FVA_ComboSequencerEditorStyle::StyleSetName(TEXT("VA_ComboSequencerEditorStyle"));
const FName FVA_ComboSequencerEditorStyle::NodeAddPinIcon(TEXT("VA_ComboSequencerEditor.NodeAddPinIcon"));
const FName FVA_ComboSequencerEditorStyle::NodeDeletePinIcon(TEXT("VA_ComboSequencerEditor.NodeDeletePinIcon"));
const FName FVA_ComboSequencerEditorStyle::NodeDeleteNodeIcon(TEXT("VA_ComboSequencerEditor.NodeDeleteNodeIcon"));

TSharedPtr<FSlateStyleSet> FVA_ComboSequencerEditorStyle::StyleSet;

void FVA_ComboSequencerEditorStyle::Register()
{
	if (StyleSet)
	{
		return;
	}

	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("VA_ComboSequencer"));
	if (!Plugin)
	{
		UE_LOG(LogVA_ComboSequencerEditor, Error, TEXT("Plugin VA_ComboSequencer not found, combo asset and node icons are unavailable."));
		return;
	}

	StyleSet = MakeShared<FSlateStyleSet>(StyleSetName);
	StyleSet->SetContentRoot(FPaths::Combine(Plugin->GetBaseDir(), TEXT("Resources")));

	// The style set deletes its brushes, so every key gets its own brush
	const auto AddImage = [](FSlateStyleSet& Style, FName Key, const TCHAR* FileName, float Size)
	{
		Style.Set(Key, new FSlateImageBrush(Style.RootToContentDir(FileName, TEXT(".png")), FVector2f(Size, Size)));
	};

	AddImage(*StyleSet, TEXT("ClassThumbnail.VA_GraphAsset"), TEXT("ComboAssetIcon"), 256.f);
	AddImage(*StyleSet, TEXT("ClassIcon.VA_GraphAsset"), TEXT("ComboAssetIcon"), 32.f);
	AddImage(*StyleSet, NodeAddPinIcon, TEXT("NodeAddPinIcon"), 128.f);
	AddImage(*StyleSet, NodeDeletePinIcon, TEXT("NodeDeletePinIcon"), 128.f);
	AddImage(*StyleSet, NodeDeleteNodeIcon, TEXT("NodeDeleteNodeIcon"), 128.f);

	FSlateStyleRegistry::RegisterSlateStyle(*StyleSet);
}

void FVA_ComboSequencerEditorStyle::Unregister()
{
	if (StyleSet)
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*StyleSet);
		StyleSet.Reset();
	}
}
