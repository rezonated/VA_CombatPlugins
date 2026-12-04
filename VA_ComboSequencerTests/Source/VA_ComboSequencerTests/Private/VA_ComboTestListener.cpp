// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboTestListener.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Engine/World.h"
#include "Graph/VA_GraphAsset.h"

void UVA_ComboTestListener::Listen(UVA_ComboComponent& Component)
{
	Component.OnComboGraphFinished.AddUniqueDynamic(this, &UVA_ComboTestListener::HandleGraphFinished);
	Component.OnStepStarted.AddUObject(this, &UVA_ComboTestListener::HandleStepStarted);
	Component.OnStepRejected.AddUObject(this, &UVA_ComboTestListener::HandleStepRejected);
	Component.OnServerStepRejected.AddUObject(this, &UVA_ComboTestListener::HandleServerStepRejected);
	Component.OnChargeChanged.AddUniqueDynamic(this, &UVA_ComboTestListener::HandleChargeChanged);
}

void UVA_ComboTestListener::HandleChargeChanged(const FVA_ComboChargeState& ChargeState)
{
	ChargeChanges.Add({ChargeState.LevelTag, ChargeState.Level, ChargeState.IsCharging()});
}

void UVA_ComboTestListener::ListenMontages(UAnimInstance& AnimInstance)
{
	WatchedAnimInstance = &AnimInstance;
	AnimInstance.OnMontageStarted.AddUniqueDynamic(this, &UVA_ComboTestListener::HandleMontageStarted);
}

void UVA_ComboTestListener::HandleMontageStarted(UAnimMontage* Montage)
{
	// The montage instance exists with its start position when this broadcasts
	const UAnimInstance* AnimInstance = WatchedAnimInstance.Get();
	MontageStarts.Add({GetFNameSafe(Montage), AnimInstance && Montage ? AnimInstance->Montage_GetPosition(Montage) : 0.f});
}

bool UVA_ComboTestListener::HasMontageStart(const UAnimMontage* Montage) const
{
	const FName MontageName = GetFNameSafe(Montage);
	return MontageStarts.ContainsByPredicate([MontageName](const FMontageStart& Start) { return Start.MontageName == MontageName; });
}

void UVA_ComboTestListener::HandleStepStarted(const UVA_ComboComponent& Component, const FVA_ComboStep& Step)
{
	const UWorld* World = Component.GetWorld();
	StartedSteps.Add({Step.Data, World ? World->GetTimeSeconds() : 0.0, Step.GraphAsset.Get(), Step.OriginGraphAsset.Get()});
}
