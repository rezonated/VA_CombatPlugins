// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboDebugCommands.h"

#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "VA_ComboDebugCommands"

UE_DEFINE_TCOMMANDS(FVA_ComboDebugCommands)

FVA_ComboDebugCommands::FVA_ComboDebugCommands()
	: TCommands<FVA_ComboDebugCommands>(
		  TEXT("VA_ComboDebug"), LOCTEXT("ContextDescription", "Combo Graph Debugging"), NAME_None, FAppStyle::GetAppStyleSetName())
{
}

void FVA_ComboDebugCommands::RegisterCommands()
{
	const FName AppStyleName = FAppStyle::GetAppStyleSetName();

	FUICommandInfo::MakeCommandInfo(AsShared(), Resume, TEXT("Resume"), LOCTEXT("Resume", "Resume"), LOCTEXT("ResumeTooltip", "Resume the paused play session"),
		FSlateIcon(AppStyleName, TEXT("PlayWorld.ResumePlaySession")), EUserInterfaceActionType::Button, FInputChord());

	FUICommandInfo::MakeCommandInfo(AsShared(), AdvanceFrame, TEXT("AdvanceFrame"), LOCTEXT("AdvanceFrame", "Advance One Frame"),
		LOCTEXT("AdvanceFrameTooltip", "Advance the play session by one frame, then pause"), FSlateIcon(AppStyleName, TEXT("PlayWorld.SingleFrameAdvance")),
		EUserInterfaceActionType::Button, FInputChord());

	FUICommandInfo::MakeCommandInfo(AsShared(), StepToNextNode, TEXT("StepToNextNode"), LOCTEXT("StepToNextNode", "Step to Next Node"),
		LOCTEXT("StepToNextNodeTooltip", "Resume the play session and pause again when the debug target starts its next combo node or stops its graph"),
		FSlateIcon(AppStyleName, TEXT("PlayWorld.StepOver")), EUserInterfaceActionType::Button, FInputChord());
}

#undef LOCTEXT_NAMESPACE
