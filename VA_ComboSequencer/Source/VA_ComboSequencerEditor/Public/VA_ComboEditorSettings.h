// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "VA_ComboEditorSettings.generated.h"

// What a combo graph's wire chips show for an input: the action, or its first key on one device
UENUM()
enum class EVA_ComboKeyDisplay : uint8
{
	Action,
	KeyboardMouse,
	Gamepad
};

// Per-user combo graph editor preferences
UCLASS(config = EditorPerProjectUserSettings)
class VA_COMBOSEQUENCEREDITOR_API UVA_ComboEditorSettings : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(config)
	EVA_ComboKeyDisplay KeyDisplay = EVA_ComboKeyDisplay::Action;

	static UVA_ComboEditorSettings* Get();

	// The frame rate of the Frame Data tab's frame counts: 30 or 60
	UPROPERTY(config)
	int32 FrameDataRate = 60;

	// Saves the config file and notifies open combo editors
	void SetKeyDisplay(EVA_ComboKeyDisplay InKeyDisplay);
	void SetFrameDataRate(int32 InFrameDataRate);

	static FSimpleMulticastDelegate OnKeyDisplayChanged;
	static FSimpleMulticastDelegate OnFrameDataRateChanged;
};
