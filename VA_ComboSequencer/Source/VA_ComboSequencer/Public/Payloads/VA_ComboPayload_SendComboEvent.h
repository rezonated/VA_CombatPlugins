// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Payloads/VA_ComboPayload.h"
#include "VA_ComboPayload_SendComboEvent.generated.h"

// Raises a combo event through SendComboEvent. On the driver it can trigger a rule of the node that just started. On the server it counts as
// the server seeing the event.
UCLASS(meta = (DisplayName = "Send Combo Event"))
class VA_COMBOSEQUENCER_API UVA_ComboPayload_SendComboEvent : public UVA_ComboPayload
{
	GENERATED_BODY()

public:
	UVA_ComboPayload_SendComboEvent();

	virtual void Execute_Implementation(const FVA_ComboPayloadContext& Context) const override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	FGameplayTag EventTag;
};
