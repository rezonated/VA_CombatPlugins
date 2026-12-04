// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Graph/TransitionValidators/VA_TransitionValidator.h"
#include "VA_TransitionValidator_TargetDist.generated.h"

UCLASS(BlueprintType, Blueprintable, DefaultToInstanced, EditInlineNew, meta = (DisplayName = "Valid Target Distance"))
class VA_COMBOSEQUENCER_API UVA_TransitionValidator_TargetDist : public UVA_TransitionValidator
{
	GENERATED_BODY()

public:
	virtual bool ValidateTransition_Implementation(const UVA_ComboComponent* Component) const override;

	// -1 means infinite distance
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	float MaxDistance = -1;
};
