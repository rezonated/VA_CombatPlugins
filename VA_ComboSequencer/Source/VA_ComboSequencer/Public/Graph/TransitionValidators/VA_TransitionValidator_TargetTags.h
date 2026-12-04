// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Graph/TransitionValidators/VA_TransitionValidator.h"
#include "VA_TransitionValidator_TargetTags.generated.h"

UCLASS(BlueprintType, Blueprintable, DefaultToInstanced, EditInlineNew, meta = (DisplayName = "Target Tags"))
class VA_COMBOSEQUENCER_API UVA_TransitionValidator_TargetTags : public UVA_TransitionValidator
{
	GENERATED_BODY()

public:
	virtual bool ValidateTransition_Implementation(const UVA_ComboComponent* Component) const override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tags")
	FGameplayTagContainer MustNotHaveTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tags")
	FGameplayTagContainer MustHaveTags;

private:
	// Reused between checks so a validation does not allocate
	mutable FGameplayTagContainer TargetTags;
};
