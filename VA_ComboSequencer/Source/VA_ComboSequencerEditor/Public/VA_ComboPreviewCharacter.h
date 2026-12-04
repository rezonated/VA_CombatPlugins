// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Net/VA_ComboChargeState.h"
#include "VA_ComboPreviewCharacter.generated.h"

class UMotionWarpingComponent;
class UVA_ComboComponent;

DECLARE_MULTICAST_DELEGATE_OneParam(FVA_OnPreviewChargeChanged, const FVA_ComboChargeState& /*ChargeState*/);

// The Preview tab's player character. Its combo component runs with the native montage executor, set before BeginPlay, so the component
// never creates its default executor, which is the GAS bridge's whenever the bridge is enabled (UVA_ComboExecutor_Ability::GetPriority).
UCLASS(Transient, NotPlaceable, NotBlueprintable, HideDropdown)
class VA_COMBOSEQUENCEREDITOR_API AVA_ComboPreviewCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AVA_ComboPreviewCharacter(const FObjectInitializer& ObjectInitializer);

	UVA_ComboComponent* GetCombo() const { return Combo; }

	// The combo component's OnChargeChanged, for the scene, which is not a UObject
	FVA_OnPreviewChargeChanged OnChargeChanged;

	//~ Begin AActor interface
	virtual void PostInitializeComponents() override;
	//~ End AActor interface

private:
	UFUNCTION()
	void HandleChargeChanged(const FVA_ComboChargeState& ChargeState);

	UPROPERTY()
	TObjectPtr<UVA_ComboComponent> Combo = nullptr;

	// The combo component looks for it in its BeginPlay
	UPROPERTY()
	TObjectPtr<UMotionWarpingComponent> MotionWarping = nullptr;
};
