// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboTestAbilitySystemComponent.h"

#include "GameplayPrediction.h"

void UVA_ComboTestAbilitySystemComponent::ReplicateEndOrCancelAbility(
	FGameplayAbilitySpecHandle Handle, FGameplayAbilityActivationInfo ActivationInfo, UGameplayAbility* Ability, bool bWasCanceled)
{
	if (bWasCanceled)
	{
		++CancelCounts.FindOrAdd(Handle);
	}

	Super::ReplicateEndOrCancelAbility(Handle, ActivationInfo, Ability, bWasCanceled);
}

void UVA_ComboTestAbilitySystemComponent::ClientActivateAbilityFailed_Implementation(FGameplayAbilitySpecHandle AbilityToActivate, int16 PredictionKey)
{
	++ActivationFailedCounts.FindOrAdd(AbilityToActivate);

	Super::ClientActivateAbilityFailed_Implementation(AbilityToActivate, PredictionKey);
}

void UVA_ComboTestAbilitySystemComponent::ReceiveClientActivation(FGameplayAbilitySpecHandle Handle, const FGameplayEventData* TriggerEventData)
{
	// The authority generates no client keys, and a LocalPredicted ability activates on a remote pawn only with a valid key
	InternalServerTryActivateAbility(Handle, false, FPredictionKey::CreateNewServerInitiatedKey(this), TriggerEventData);
}
