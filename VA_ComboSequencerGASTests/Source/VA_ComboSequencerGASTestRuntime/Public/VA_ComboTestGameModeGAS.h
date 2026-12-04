// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "VA_ComboTestGameMode.h"
#include "VA_ComboTestGameModeGAS.generated.h"

// The test game mode with AVA_ComboTestCharacterGAS as the default pawn. PIE sessions take no URL options, so they cannot pass ?VAComboPawn=GAS.
UCLASS()
class VA_COMBOSEQUENCERGASTESTRUNTIME_API AVA_ComboTestGameModeGAS : public AVA_ComboTestGameMode
{
	GENERATED_BODY()

public:
	AVA_ComboTestGameModeGAS(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};

// The test game mode with the ability system component on the player state: AVA_ComboTestPlayerStateGAS and AVA_ComboTestCharacterPSGAS
UCLASS()
class VA_COMBOSEQUENCERGASTESTRUNTIME_API AVA_ComboTestGameModePSGAS : public AVA_ComboTestGameMode
{
	GENERATED_BODY()

public:
	AVA_ComboTestGameModePSGAS(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};
