// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "AttributeSet.h"
#include "CoreMinimal.h"
#include "GameplayEffectTypes.h"
#include "Payloads/VA_ComboPayload.h"
#include "VA_ComboPayload_ModifyAttribute.generated.h"

// Changes an attribute of the owner's ability system component directly, on the server only. It is not predicted and runs no cues or
// executions. Damage and other modified values belong in a gameplay effect.
UCLASS(meta = (DisplayName = "Modify Attribute"))
class VA_COMBOSEQUENCERGAS_API UVA_ComboPayload_ModifyAttribute : public UVA_ComboPayload
{
	GENERATED_BODY()

public:
	virtual bool CanRunOnClient() const override { return false; }
	virtual void Execute_Implementation(const FVA_ComboPayloadContext& Context) const override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	FGameplayAttribute Attribute;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	TEnumAsByte<EGameplayModOp::Type> Operation = EGameplayModOp::Additive;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	float Magnitude = 0.f;
};
