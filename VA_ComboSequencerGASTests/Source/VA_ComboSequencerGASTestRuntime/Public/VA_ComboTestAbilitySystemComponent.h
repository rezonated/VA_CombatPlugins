// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemComponent.h"
#include "VA_ComboTestAbilitySystemComponent.generated.h"

// Counts the cancels an ability replicates and the activation failures the server reports, per spec handle
UCLASS()
class VA_COMBOSEQUENCERGASTESTRUNTIME_API UVA_ComboTestAbilitySystemComponent : public UAbilitySystemComponent
{
	GENERATED_BODY()

public:
	//~ Begin UAbilitySystemComponent interface
	virtual void ReplicateEndOrCancelAbility(
		FGameplayAbilitySpecHandle Handle, FGameplayAbilityActivationInfo ActivationInfo, UGameplayAbility* Ability, bool bWasCanceled) override;
	virtual void ClientActivateAbilityFailed_Implementation(FGameplayAbilitySpecHandle AbilityToActivate, int16 PredictionKey) override;
	//~ End UAbilitySystemComponent interface

	int32 GetCancelCount(FGameplayAbilitySpecHandle Handle) const { return CancelCounts.FindRef(Handle); }
	int32 GetActivationFailedCount(FGameplayAbilitySpecHandle Handle) const { return ActivationFailedCounts.FindRef(Handle); }
	int32 GetBlockedTagCount(FGameplayTag Tag) const { return BlockedAbilityTags.GetTagCount(Tag); }

	// Runs the server side of a remote client's activation request, as ServerTryActivateAbilityWithEventData does, for worlds without a net driver
	void ReceiveClientActivation(FGameplayAbilitySpecHandle Handle, const FGameplayEventData* TriggerEventData);

private:
	TMap<FGameplayAbilitySpecHandle, int32> CancelCounts;
	TMap<FGameplayAbilitySpecHandle, int32> ActivationFailedCounts;
};
