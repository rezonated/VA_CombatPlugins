// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Payloads/VA_ComboPayload.h"
#include "VA_ComboPayload_GameplayCue.generated.h"

// Executes a gameplay cue on the owner's ability system component, at the owner or at the step's target. Predicted by default: GAS plays it
// on the owning client at once and does not play the server's copy there again. The server's copy reaches every player the owner is relevant
// to, so this payload suits swing sounds and effects that other players should notice.
UCLASS(meta = (DisplayName = "Gameplay Cue"))
class VA_COMBOSEQUENCERGAS_API UVA_ComboPayload_GameplayCue : public UVA_ComboPayload
{
	GENERATED_BODY()

public:
	UVA_ComboPayload_GameplayCue();

	virtual void Execute_Implementation(const FVA_ComboPayloadContext& Context) const override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload", meta = (Categories = "GameplayCue"))
	FGameplayTag CueTag;

	// At the target's location, when the step has a target
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	bool bAtTarget = false;
};
