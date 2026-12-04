// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbilityTargetTypes.h"
#include "Net/VA_ComboStep.h"
#include "VA_ComboAbilityTargetData.generated.h"

class UPackageMap;

// Combo step carried by the trigger event of a combo node ability, so the step reaches the server with the ability's prediction key.
// Legacy replication uses NetSerialize. Iris replicates the members, where Step.Data uses FVA_ComboStepDataNetSerializer.
USTRUCT()
struct VA_COMBOSEQUENCERGAS_API FVA_ComboAbilityTargetData : public FGameplayAbilityTargetData
{
	GENERATED_BODY()

	FVA_ComboAbilityTargetData() = default;

	explicit FVA_ComboAbilityTargetData(const FVA_ComboStep& InStep) : Step(InStep) {}

	UPROPERTY()
	FVA_ComboStep Step;

	//~ Begin FGameplayAbilityTargetData interface
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	virtual FString ToString() const override;
	//~ End FGameplayAbilityTargetData interface

	bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess);

	// First entry of exactly this struct type in Handle, nullptr when there is none
	static const FVA_ComboAbilityTargetData* Find(const FGameplayAbilityTargetDataHandle& Handle);
};

template <> struct TStructOpsTypeTraits<FVA_ComboAbilityTargetData> : public TStructOpsTypeTraitsBase2<FVA_ComboAbilityTargetData>
{
	enum
	{
		WithNetSerializer = true
	};
};
