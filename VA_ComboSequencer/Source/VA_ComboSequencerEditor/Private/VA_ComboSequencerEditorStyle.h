// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"

class FSlateStyleSet;

// Slate style with the combo asset icon and the node context menu icons from the plugin's Resources folder
class FVA_ComboSequencerEditorStyle
{
public:
	static const FName StyleSetName;
	static const FName NodeAddPinIcon;
	static const FName NodeDeletePinIcon;
	static const FName NodeDeleteNodeIcon;

	static void Register();
	static void Unregister();

private:
	static TSharedPtr<FSlateStyleSet> StyleSet;
};
