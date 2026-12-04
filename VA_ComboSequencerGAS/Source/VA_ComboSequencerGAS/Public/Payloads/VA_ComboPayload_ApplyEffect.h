// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Payloads/VA_ComboPayload.h"
#include "Templates/SubclassOf.h"
#include "VA_ComboPayload_ApplyEffect.generated.h"

class UAbilitySystemComponent;
class UGameplayEffect;

USTRUCT(BlueprintType)
struct VA_COMBOSEQUENCERGAS_API FVA_ComboSetByCallerValue
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	FGameplayTag Tag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	float Value = 0.f;
};

// Applies a gameplay effect from the owner's ability system component. Every spec also gets the set-by-caller values
// VA_ComboSequencer.SetByCaller.ChargeLevel and ChargeHold of the rule that led to the node. A predicted payload applies with the node ability's
// prediction key, so the owning client's copy rolls back with a rejected step.
UCLASS(Abstract)
class VA_COMBOSEQUENCERGAS_API UVA_ComboPayload_ApplyEffectBase : public UVA_ComboPayload
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	TSubclassOf<UGameplayEffect> Effect;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload", meta = (ClampMin = "0"))
	float Level = 1.f;

	// Adds the charge level of the rule that led to the node to Level, so a 1.0 s hold at the second level applies at Level + 2
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	bool bAddChargeLevel = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload", meta = (ClampMin = "1"))
	int32 Stacks = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	TArray<FVA_ComboSetByCallerValue> SetByCallerValues;

protected:
	// Applies the effect from the owner's ability system component to Recipient
	void ApplyTo(const FVA_ComboPayloadContext& Context, UAbilitySystemComponent* Recipient) const;
};

UCLASS(meta = (DisplayName = "Apply Effect To Self"))
class VA_COMBOSEQUENCERGAS_API UVA_ComboPayload_ApplyEffectToSelf : public UVA_ComboPayload_ApplyEffectBase
{
	GENERATED_BODY()

public:
	UVA_ComboPayload_ApplyEffectToSelf();

	virtual void Execute_Implementation(const FVA_ComboPayloadContext& Context) const override;
};

// Applies the effect to the step's target when the node starts. That is the actor the combo's targeting picked to face and warp toward, and it
// gets the effect whether or not the swing connects, so this suits marks and debuffs, not hit damage. Hit damage belongs to hit detection: anim
// notifies, the game's own traces, or an on-hit trigger. Predicted only when the project setting PredictTargetGameplayEffects is on, its
// default.
UCLASS(meta = (DisplayName = "Apply Effect To Target"))
class VA_COMBOSEQUENCERGAS_API UVA_ComboPayload_ApplyEffectToTarget : public UVA_ComboPayload_ApplyEffectBase
{
	GENERATED_BODY()

public:
	virtual void Execute_Implementation(const FVA_ComboPayloadContext& Context) const override;
};
