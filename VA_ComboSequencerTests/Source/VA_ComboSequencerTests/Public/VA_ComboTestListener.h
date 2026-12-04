// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayTagContainer.h"
#include "Net/VA_ComboChargeState.h"
#include "Net/VA_ComboStep.h"
#include "UObject/Object.h"
#include "VA_ComboTestListener.generated.h"

class UAnimInstance;
class UAnimMontage;
class UVA_ComboComponent;
class UVA_GraphAsset;

// Records what a combo component and an anim instance broadcast. OnComboGraphFinished and OnMontageStarted are dynamic delegates that need a
// UFUNCTION. The bindings are weak, so a listener can outlive or die before what it listens to. It holds no object references, so it keeps no
// PIE world alive.
UCLASS()
class VA_COMBOSEQUENCERTESTS_API UVA_ComboTestListener : public UObject
{
	GENERATED_BODY()

public:
	void Listen(UVA_ComboComponent& Component);
	void ListenMontages(UAnimInstance& AnimInstance);

	UFUNCTION()
	void HandleGraphFinished() { ++NumFinished; }

	UFUNCTION()
	void HandleMontageStarted(UAnimMontage* Montage);

	UFUNCTION()
	void HandleChargeChanged(const FVA_ComboChargeState& ChargeState);

	// True when a recorded montage start played Montage
	bool HasMontageStart(const UAnimMontage* Montage) const;

	int32 NumFinished = 0;

	struct FStartedStep
	{
		FVA_ComboStepData Data;
		double WorldTime = 0.0;

		// The step's asset, and the asset it left through a link to another graph
		TWeakObjectPtr<const UVA_GraphAsset> GraphAsset;
		TWeakObjectPtr<const UVA_GraphAsset> OriginGraphAsset;
	};

	// OnStepStarted, OnStepRejected and OnServerStepRejected, in order
	TArray<FStartedStep> StartedSteps;
	TArray<uint8> RejectedStepIds;
	TArray<FString> ServerRejectReasons;

	struct FMontageStart
	{
		FName MontageName;
		float Position = 0.f;
	};
	TArray<FMontageStart> MontageStarts;

	// OnChargeChanged, without the action
	struct FChargeChange
	{
		FGameplayTag LevelTag;
		uint8 Level = 0;
		bool bCharging = false;
	};
	TArray<FChargeChange> ChargeChanges;

private:
	void HandleStepStarted(const UVA_ComboComponent& Component, const FVA_ComboStep& Step);
	void HandleStepRejected(uint8 StepId) { RejectedStepIds.Add(StepId); }
	void HandleServerStepRejected(const FVA_ComboStep& Step, const TCHAR* Reason) { ServerRejectReasons.Add(Reason ? Reason : TEXT("")); }

	TWeakObjectPtr<UAnimInstance> WatchedAnimInstance;
};

// A tag source for UVA_ComboComponent::RegisterTagSource
UCLASS()
class VA_COMBOSEQUENCERTESTS_API UVA_ComboTestTagSource
	: public UObject
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override { TagContainer = Tags; }

	FGameplayTagContainer Tags;
};
