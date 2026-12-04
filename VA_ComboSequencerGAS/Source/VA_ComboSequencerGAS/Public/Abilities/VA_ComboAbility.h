// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "VA_ComboAbility.generated.h"

class UAnimMontage;

// Default ability for combo nodes: plays the node montage at the node Speed and ends when it blends out. It starts the montage at the entry rule's
// StartSection and blends it in over the rule's BlendInTime (UVA_ComboAbilityLibrary::GetComboNodeEntry).
// The GAS executor runs the step protocol around any ability, so games can use their own ability classes instead. Those must be
// LocalPredicted, call UVA_ComboAbilityLibrary::ValidateComboEvent from ShouldAbilityRespondToEvent and have the
// VA_ComboSequencer.Ability.ComboStep asset tag, as this class does.
// On a pawn driven by a remote client, an ability with VA_ComboSequencer.Ability.ComboStep runs only from a validated combo step. Every other
// activation is blocked, including input bindings, ability triggers and server code. If the same attack is needed outside combos, give the
// combo nodes a subclass that adds the tag and keep the base class untagged. A listen host, AI and standalone pawns are not affected.
UCLASS(Blueprintable)
class VA_COMBOSEQUENCERGAS_API UVA_ComboAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UVA_ComboAbility();

	//~ Begin UGameplayAbility interface
	virtual bool ShouldAbilityRespondToEvent(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayEventData* Payload) const override;
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void CancelAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateCancelAbility) override;
	//~ End UGameplayAbility interface

protected:
	// Montage the node plays. Defaults to the node info's montage. Without a montage the node completes immediately.
	UFUNCTION(BlueprintNativeEvent, Category = "Combo")
	UAnimMontage* GetMontageToPlay() const;

	// Montage section to start from. Defaults to the StartSection of the rule that entered the node, NAME_None for the start of the montage.
	UFUNCTION(BlueprintNativeEvent, Category = "Combo")
	FName GetMontageSectionName() const;

private:
	UFUNCTION()
	void HandleMontageEnded();

	UFUNCTION()
	void HandleMontageInterrupted();

	// Set while CancelAbility runs. Its OnGameplayAbilityCancelled broadcast makes the montage task fire OnInterrupted.
	bool bCancelling = false;
};
