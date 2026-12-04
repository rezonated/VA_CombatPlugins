// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboTestScreenshot.h"

#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Layout/SlateRect.h"
#include "Layout/WidgetPath.h"
#include "Misc/Paths.h"

namespace VA_ComboTests
{
	bool SaveWidgetScreenshot(const TSharedRef<SWidget>& Widget, const FString& Name)
	{
		TArray<FColor> Pixels;
		FIntPoint Size;
		return TakeWidgetScreenshot(Widget, Pixels, Size)
			&& SavePng(FPaths::ProjectSavedDir() / TEXT("Design") / TEXT("Rendered") / Name + TEXT(".png"), Pixels, Size);
	}

	bool TakeWidgetScreenshot(const TSharedRef<SWidget>& Widget, TArray<FColor>& OutPixels, FIntPoint& OutSize, const FSlateRect* Area)
	{
		// The screenshot area is in pixels from the widget's top left
		FIntRect Inner;
		if (Area)
		{
			const TOptional<FGeometry> Geometry = FindWidgetGeometry(Widget);
			if (!Geometry)
			{
				return false;
			}
			const FVector2f Position = Geometry->GetAbsolutePosition();
			const FVector2f DrawSize = Geometry->GetDrawSize();
			const FSlateRect Clipped = Area->IntersectionWith(FSlateRect(Position, Position + DrawSize)).OffsetBy(-Position);
			Inner =
				FIntRect(FMath::RoundToInt(Clipped.Left), FMath::RoundToInt(Clipped.Top), FMath::RoundToInt(Clipped.Right), FMath::RoundToInt(Clipped.Bottom));
			if (Inner.Width() <= 0 || Inner.Height() <= 0)
			{
				return false;
			}
		}

		FIntVector Size;
		if (!FSlateApplication::Get().TakeScreenshot(Widget, Inner, OutPixels, Size))
		{
			return false;
		}

		// The back buffer's alpha is not coverage
		for (FColor& Pixel : OutPixels)
		{
			Pixel.A = 255;
		}
		OutSize = FIntPoint(Size.X, Size.Y);
		return true;
	}

	TOptional<FGeometry> FindWidgetGeometry(const TSharedRef<SWidget>& Widget)
	{
		FWidgetPath Path;
		if (!FSlateApplication::Get().GeneratePathToWidgetUnchecked(Widget, Path))
		{
			return {};
		}
		const TOptional<FArrangedWidget> Arranged = Path.FindArrangedWidget(Widget);
		return Arranged ? TOptional<FGeometry>(Arranged->Geometry) : TOptional<FGeometry>();
	}

	bool SavePng(const FString& Filename, const TArray<FColor>& Pixels, const FIntPoint& Size)
	{
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true);
		return FImageUtils::SaveImageByExtension(*Filename, FImageView(Pixels.GetData(), Size.X, Size.Y));
	}
} // namespace VA_ComboTests
