// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "AbilitySystemComponent.h"
#include "AttributeSet.h"
#include "CoreMinimal.h"
#include "VA_ComboTestAttributeSet.generated.h"

// One attribute for the Modify Attribute payload cases. The GAS test character owns it as a default subobject, which its ability system
// component registers.
UCLASS()
class VA_COMBOSEQUENCERGASTESTRUNTIME_API UVA_ComboTestAttributeSet : public UAttributeSet
{
	GENERATED_BODY()

public:
	ATTRIBUTE_ACCESSORS_BASIC(UVA_ComboTestAttributeSet, Rage)

	UPROPERTY(BlueprintReadOnly, Category = "Attributes")
	FGameplayAttributeData Rage;
};
