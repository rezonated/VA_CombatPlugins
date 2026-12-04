// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Payloads/VA_ComboPayload_RemoveEffects.h"
#include "VA_ComboPayload_SendGameplayEvent.generated.h"

// Sends a gameplay event to the owner or the step's target, which can trigger abilities through their AbilityTriggers
UCLASS(meta = (DisplayName = "Send Gameplay Event"))
class VA_COMBOSEQUENCERGAS_API UVA_ComboPayload_SendGameplayEvent : public UVA_ComboPayload
{
	GENERATED_BODY()

public:
	UVA_ComboPayload_SendGameplayEvent();

	virtual void Execute_Implementation(const FVA_ComboPayloadContext& Context) const override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	FGameplayTag EventTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	EVA_ComboPayloadRecipient Recipient = EVA_ComboPayloadRecipient::Self;
};
