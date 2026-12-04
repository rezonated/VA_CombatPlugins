// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Payloads/VA_ComboPayload.h"
#include "VA_ComboPayload_CancelAbilities.generated.h"

// Cancels the owner's active abilities that have any of AbilityTags. Abilities with VA_ComboSequencer.Ability.ComboStep are never cancelled,
// because that would end the node.
UCLASS(meta = (DisplayName = "Cancel Abilities"))
class VA_COMBOSEQUENCERGAS_API UVA_ComboPayload_CancelAbilities : public UVA_ComboPayload
{
	GENERATED_BODY()

public:
	UVA_ComboPayload_CancelAbilities();

	virtual void Execute_Implementation(const FVA_ComboPayloadContext& Context) const override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	FGameplayTagContainer AbilityTags;
};
