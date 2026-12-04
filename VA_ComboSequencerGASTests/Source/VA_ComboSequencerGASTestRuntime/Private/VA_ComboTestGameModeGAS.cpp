// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboTestGameModeGAS.h"

#include "VA_ComboTestCharacterGAS.h"

AVA_ComboTestGameModeGAS::AVA_ComboTestGameModeGAS(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	DefaultPawnClass = AVA_ComboTestCharacterGAS::StaticClass();
}

AVA_ComboTestGameModePSGAS::AVA_ComboTestGameModePSGAS(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	DefaultPawnClass = AVA_ComboTestCharacterPSGAS::StaticClass();
	PlayerStateClass = AVA_ComboTestPlayerStateGAS::StaticClass();
}
