// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Layout/Geometry.h"

class FSlateRect;
class SWidget;

namespace VA_ComboTests
{
	// Saves the area of its window that Widget covers as <project>/Saved/Design/Rendered/<Name>.png. Needs a windowed session.
	// Returns false when the widget is in no window or nothing was read back.
	VA_COMBOSEQUENCERTESTS_API bool SaveWidgetScreenshot(const TSharedRef<SWidget>& Widget, const FString& Name);

	// Reads back the part of Widget's window under Area, in absolute coordinates and clipped to Widget, as opaque pixels. Without Area, the whole
	// widget. Needs a windowed session. Returns false when the widget is in no window or the clipped area is empty.
	VA_COMBOSEQUENCERTESTS_API bool TakeWidgetScreenshot(
		const TSharedRef<SWidget>& Widget, TArray<FColor>& OutPixels, FIntPoint& OutSize, const FSlateRect* Area = nullptr);

	// Widget's geometry as its window last arranged it, unset when the widget is in no visible window
	VA_COMBOSEQUENCERTESTS_API TOptional<FGeometry> FindWidgetGeometry(const TSharedRef<SWidget>& Widget);

	// Saves pixels as a PNG at Filename and creates its directory
	VA_COMBOSEQUENCERTESTS_API bool SavePng(const FString& Filename, const TArray<FColor>& Pixels, const FIntPoint& Size);
} // namespace VA_ComboTests
