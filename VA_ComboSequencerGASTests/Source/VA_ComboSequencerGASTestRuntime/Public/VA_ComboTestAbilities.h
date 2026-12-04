// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "Abilities/VA_ComboAbility.h"
#include "Net/VA_ComboStep.h"
#include "VA_ComboTestAbilities.generated.h"

class UAnimMontage;
class UVA_GraphNodeInfo;

// A plain UGameplayAbility that runs combo nodes the way a game ability would: LocalPredicted, InstancedPerActor, ValidateComboEvent in
// ShouldAbilityRespondToEvent and the ComboStep asset tag. It plays the node montage and ends when the montage ends.
UCLASS()
class VA_COMBOSEQUENCERGASTESTRUNTIME_API UVA_ComboTestPlainAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UVA_ComboTestPlainAbility();

	//~ Begin UGameplayAbility interface
	virtual bool ShouldAbilityRespondToEvent(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayEventData* Payload) const override;
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void CancelAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateCancelAbility) override;
	//~ End UGameplayAbility interface

	// The combo step in CurrentEventData, nullptr when the event carries none
	const FVA_ComboStep* GetCurrentEventStep() const;

	// The step in CurrentEventData at each activation, in order
	UPROPERTY(Transient)
	TArray<FVA_ComboStep> ActivationSteps;

protected:
	// The montage ActivateAbility plays. Without one the ability ends at once.
	virtual UAnimMontage* ChooseMontage(const UVA_GraphNodeInfo& NodeInfo) const;

	bool bValidateComboEvent = true;

private:
	UFUNCTION()
	void HandleMontageEnded();

	UFUNCTION()
	void HandleMontageInterrupted();

	bool bCancelling = false;
};

// The plain ability without the ComboStep asset tag
UCLASS()
class VA_COMBOSEQUENCERGASTESTRUNTIME_API UVA_ComboTestPlainAbility_NoGuardTag : public UVA_ComboTestPlainAbility
{
	GENERATED_BODY()

public:
	UVA_ComboTestPlainAbility_NoGuardTag();
};

// The plain ability that does not call UVA_ComboAbilityLibrary::ValidateComboEvent
UCLASS()
class VA_COMBOSEQUENCERGASTESTRUNTIME_API UVA_ComboTestPlainAbility_NoValidation : public UVA_ComboTestPlainAbility
{
	GENERATED_BODY()

public:
	UVA_ComboTestPlainAbility_NoValidation();
};

// The plain ability without the ComboStep asset tag that does not call UVA_ComboAbilityLibrary::ValidateComboEvent, so the guard does not
// block it
UCLASS()
class VA_COMBOSEQUENCERGASTESTRUNTIME_API UVA_ComboTestPlainAbility_Unguarded : public UVA_ComboTestPlainAbility_NoGuardTag
{
	GENERATED_BODY()

public:
	UVA_ComboTestPlainAbility_Unguarded();
};

// The plain ability that plays AM_VA_Test_B instead of the node's Montage
UCLASS()
class VA_COMBOSEQUENCERGASTESTRUNTIME_API UVA_ComboTestPlainAbility_PlaysB : public UVA_ComboTestPlainAbility
{
	GENERATED_BODY()

protected:
	virtual UAnimMontage* ChooseMontage(const UVA_GraphNodeInfo& NodeInfo) const override;
};

// The plain ability that starts no montage and ends at once
UCLASS()
class VA_COMBOSEQUENCERGASTESTRUNTIME_API UVA_ComboTestPlainAbility_NoMontage : public UVA_ComboTestPlainAbility
{
	GENERATED_BODY()

protected:
	virtual UAnimMontage* ChooseMontage(const UVA_GraphNodeInfo& NodeInfo) const override { return nullptr; }
};

// A combo ability whose commit fails on authority, so the server ends a predicted activation
UCLASS()
class VA_COMBOSEQUENCERGASTESTRUNTIME_API UVA_ComboTestAbility_ServerCommitFails : public UVA_ComboAbility
{
	GENERATED_BODY()

public:
	//~ Begin UGameplayAbility interface
	virtual bool CommitAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, FGameplayTagContainer* OptionalRelevantTags = nullptr) override;
	//~ End UGameplayAbility interface
};

// A combo ability that starts its montage at section S2
UCLASS()
class VA_COMBOSEQUENCERGASTESTRUNTIME_API UVA_ComboTestAbility_SectionS2 : public UVA_ComboAbility
{
	GENERATED_BODY()

protected:
	virtual FName GetMontageSectionName_Implementation() const override;
};
