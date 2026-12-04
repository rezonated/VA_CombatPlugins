// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Subsystems/WorldSubsystem.h"
#include "VA_ComboTracerSubsystem.generated.h"

class UVA_ComboComponent;
class UVA_TracerComponent;
struct FVA_ComboStep;
struct FVA_TraceHit;

// Connects the tracers of a game world to the combo components of their actors:
// - A trace hit runs the Hit payloads of the combo node whose montage opened the window (UVA_ComboComponent::ReportHitForStep). Then the
//   window's first hit raises the window tag as a combo event, while that node is still the current one. On the attacker's machine the event
//   takes the follow-up, on the server it settles the follow-up's event check.
// - On the server, a remote player's next step first sweeps the rest of the current swing (UVA_TracerComponent::FinishWindowsFromAnimation,
//   up to the combo's grace window ahead), before the next montage replaces it. The hits its client predicted then count on the server too.
UCLASS()
class VA_COMBOSEQUENCERTRACER_API UVA_ComboTracerSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// The combo component of the tracer's actor, or of the first actor up its attach parents and owners that has one, for a weapon actor
	static UVA_ComboComponent* FindComboComponent(const UVA_TracerComponent& Tracer);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void HandleWindowOpened(UVA_TracerComponent& Tracer, int32 WindowId, FGameplayTag WindowTag);
	void HandleHit(UVA_TracerComponent& Tracer, const FVA_TraceHit& Hit);
	void HandleStepStarted(const UVA_ComboComponent& Combo, const FVA_ComboStep& Step);

	// The combo step that was current when each open window opened, for the window's hits. Closed windows go when the next window opens.
	struct FWindowStep
	{
		TWeakObjectPtr<UVA_TracerComponent> Tracer;
		int32 WindowId = INDEX_NONE;
		int32 StepId = INDEX_NONE;
	};
	TArray<FWindowStep> WindowSteps;

	FDelegateHandle WindowOpenedHandle;
	FDelegateHandle HitHandle;
	FDelegateHandle StepStartedHandle;
};
