// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "VA_ComboTestChargingEffect.generated.h"

// An infinite effect without modifiers, the ChargingEffect of the GAS charge cases
UCLASS()
class VA_COMBOSEQUENCERGASTESTRUNTIME_API UVA_ComboTestChargingEffect : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UVA_ComboTestChargingEffect() { DurationPolicy = EGameplayEffectDurationType::Infinite; }
};
