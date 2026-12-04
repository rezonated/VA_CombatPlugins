// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "GameplayTagContainer.h"
#include "Payloads/VA_ComboPayload.h"
#include "VA_ComboPayload_GrantTags.generated.h"

// The effect Grant Tags applies: a duration from the set-by-caller value VA_ComboSequencer.SetByCaller.Duration, and the tags the spec grants
UCLASS()
class VA_COMBOSEQUENCERGAS_API UVA_ComboEffect_GrantTags : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UVA_ComboEffect_GrantTags();
};

// Grants tags to the owner for Seconds through a gameplay effect, which replicates, unlike a loose tag
UCLASS(meta = (DisplayName = "Grant Tags"))
class VA_COMBOSEQUENCERGAS_API UVA_ComboPayload_GrantTags : public UVA_ComboPayload
{
	GENERATED_BODY()

public:
	UVA_ComboPayload_GrantTags();

	virtual void Execute_Implementation(const FVA_ComboPayloadContext& Context) const override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	FGameplayTagContainer Tags;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload", meta = (ClampMin = "0.01", Units = "s"))
	float Seconds = 1.f;
};
