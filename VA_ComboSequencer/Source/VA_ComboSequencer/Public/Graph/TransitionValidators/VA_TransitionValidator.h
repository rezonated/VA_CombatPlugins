// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "VA_TransitionValidator.generated.h"

class UVA_ComboComponent;

// Extra condition on a transition rule. Runs on the driving machine and again on the server when it validates a step.
UCLASS(BlueprintType, Blueprintable, DefaultToInstanced, EditInlineNew, meta = (DisplayName = "TransitionValidator"))
class VA_COMBOSEQUENCER_API UVA_TransitionValidator : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Transition")
	bool ValidateTransition(const UVA_ComboComponent* Component) const;
	virtual bool ValidateTransition_Implementation(const UVA_ComboComponent* Component) const;

	// Is this rule for AI?
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	bool bAI = true;

	// Is this rule for Player?
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	bool bPlayer = true;
};
