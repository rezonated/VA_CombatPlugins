// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Payloads/VA_ComboPayload.h"
#include "VA_ComboPayload_AddLooseTag.generated.h"

// Adds a loose tag to the owner for Seconds. Loose tags do not replicate, so a predicted payload adds it on the driver and on the server alike,
// where rule conditions read it.
UCLASS(meta = (DisplayName = "Add Loose Tag"))
class VA_COMBOSEQUENCER_API UVA_ComboPayload_AddLooseTag : public UVA_ComboPayload
{
	GENERATED_BODY()

public:
	UVA_ComboPayload_AddLooseTag();

	virtual void Execute_Implementation(const FVA_ComboPayloadContext& Context) const override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	FGameplayTag Tag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload", meta = (ClampMin = "0.01", Units = "s"))
	float Seconds = 1.f;
};
