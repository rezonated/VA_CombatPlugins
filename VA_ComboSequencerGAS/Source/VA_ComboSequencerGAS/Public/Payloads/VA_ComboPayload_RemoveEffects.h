// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Payloads/VA_ComboPayload.h"
#include "VA_ComboPayload_RemoveEffects.generated.h"

UENUM(BlueprintType)
enum class EVA_ComboPayloadRecipient : uint8
{
	Self,
	Target
};

// Removes active gameplay effects that grant any of GrantedTags or carry any of AssetTags. Runs on the server only, because GAS does not
// predict effect removal.
UCLASS(meta = (DisplayName = "Remove Effects"))
class VA_COMBOSEQUENCERGAS_API UVA_ComboPayload_RemoveEffects : public UVA_ComboPayload
{
	GENERATED_BODY()

public:
	virtual bool CanRunOnClient() const override { return false; }
	virtual void Execute_Implementation(const FVA_ComboPayloadContext& Context) const override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	EVA_ComboPayloadRecipient Recipient = EVA_ComboPayloadRecipient::Self;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	FGameplayTagContainer GrantedTags;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	FGameplayTagContainer AssetTags;

	// Stacks removed from each matching effect, -1 for all
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload", meta = (ClampMin = "-1"))
	int32 Stacks = -1;
};
