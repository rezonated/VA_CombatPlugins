// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"

UE_DECLARE_TCOMMANDS(class FVA_ComboDebugCommands, VA_COMBOSEQUENCEREDITOR_API)

// PIE controls on the combo asset editor's debug toolbar
class FVA_ComboDebugCommands : public TCommands<FVA_ComboDebugCommands>
{
public:
	FVA_ComboDebugCommands();

	//~ Begin TCommands interface
	virtual void RegisterCommands() override;
	//~ End TCommands interface

	TSharedPtr<FUICommandInfo> Resume;
	TSharedPtr<FUICommandInfo> AdvanceFrame;
	TSharedPtr<FUICommandInfo> StepToNextNode;
};
