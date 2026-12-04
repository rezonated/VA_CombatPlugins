// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "EnhancedInputSubsystemInterface.h"
#include "UObject/Object.h"
#include "VA_ComboPreviewInputSubsystem.generated.h"

class UEnhancedPlayerInput;

// Applies mapping contexts to the preview player controller's player input. Enhanced Input's subsystems need a ULocalPlayer or a Game or PIE world
// (UEnhancedInputWorldSubsystem::DoesSupportWorldType), and the preview world has neither.
UCLASS(Transient)
class VA_COMBOSEQUENCEREDITOR_API UVA_ComboPreviewInputSubsystem
	: public UObject
	, public IEnhancedInputSubsystemInterface
{
	GENERATED_BODY()

public:
	void SetPlayerInput(UEnhancedPlayerInput* InPlayerInput) { PlayerInput = InPlayerInput; }

	//~ Begin IEnhancedInputSubsystemInterface interface
	virtual UEnhancedPlayerInput* GetPlayerInput() const override { return PlayerInput; }
	virtual TMap<TObjectPtr<const UInputAction>, FInjectedInput>& GetContinuouslyInjectedInputs() override { return ContinuouslyInjectedInputs; }
	//~ End IEnhancedInputSubsystemInterface interface

private:
	UPROPERTY(Transient)
	TObjectPtr<UEnhancedPlayerInput> PlayerInput = nullptr;

	UPROPERTY(Transient)
	TMap<TObjectPtr<const UInputAction>, FInjectedInput> ContinuouslyInjectedInputs;
};
