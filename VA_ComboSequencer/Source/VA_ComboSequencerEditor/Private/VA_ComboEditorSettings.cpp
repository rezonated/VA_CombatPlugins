// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboEditorSettings.h"

FSimpleMulticastDelegate UVA_ComboEditorSettings::OnKeyDisplayChanged;
FSimpleMulticastDelegate UVA_ComboEditorSettings::OnFrameDataRateChanged;

UVA_ComboEditorSettings* UVA_ComboEditorSettings::Get()
{
	return GetMutableDefault<UVA_ComboEditorSettings>();
}

void UVA_ComboEditorSettings::SetKeyDisplay(EVA_ComboKeyDisplay InKeyDisplay)
{
	if (KeyDisplay == InKeyDisplay)
	{
		return;
	}

	KeyDisplay = InKeyDisplay;
	SaveConfig();
	OnKeyDisplayChanged.Broadcast();
}

void UVA_ComboEditorSettings::SetFrameDataRate(int32 InFrameDataRate)
{
	if (FrameDataRate == InFrameDataRate)
	{
		return;
	}

	FrameDataRate = InFrameDataRate;
	SaveConfig();
	OnFrameDataRateChanged.Broadcast();
}
