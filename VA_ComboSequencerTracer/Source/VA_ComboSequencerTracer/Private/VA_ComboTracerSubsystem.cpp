// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboTracerSubsystem.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "VA_TracerComponent.h"

namespace VA_ComboTracerPrivate
{
	// How far FindComboComponent looks up attach parents and owners
	constexpr int32 MaxActorDepth = 8;
} // namespace VA_ComboTracerPrivate

void UVA_ComboTracerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	WindowOpenedHandle = UVA_TracerComponent::OnAnyWindowOpened.AddUObject(this, &UVA_ComboTracerSubsystem::HandleWindowOpened);
	HitHandle = UVA_TracerComponent::OnAnyHit.AddUObject(this, &UVA_ComboTracerSubsystem::HandleHit);
	StepStartedHandle = UVA_ComboComponent::OnAnyStepStarted.AddUObject(this, &UVA_ComboTracerSubsystem::HandleStepStarted);
}

void UVA_ComboTracerSubsystem::Deinitialize()
{
	UVA_TracerComponent::OnAnyWindowOpened.Remove(WindowOpenedHandle);
	UVA_TracerComponent::OnAnyHit.Remove(HitHandle);
	UVA_ComboComponent::OnAnyStepStarted.Remove(StepStartedHandle);
	WindowSteps.Reset();
	Super::Deinitialize();
}

bool UVA_ComboTracerSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

UVA_ComboComponent* UVA_ComboTracerSubsystem::FindComboComponent(const UVA_TracerComponent& Tracer)
{
	const AActor* Actor = Tracer.GetOwner();
	for (int32 Depth = 0; Actor && Depth < VA_ComboTracerPrivate::MaxActorDepth; ++Depth)
	{
		if (UVA_ComboComponent* Combo = Actor->FindComponentByClass<UVA_ComboComponent>())
		{
			return Combo;
		}
		const AActor* Parent = Actor->GetAttachParentActor();
		Actor = Parent ? Parent : Actor->GetOwner();
	}
	return nullptr;
}

void UVA_ComboTracerSubsystem::HandleWindowOpened(UVA_TracerComponent& Tracer, int32 WindowId, FGameplayTag WindowTag)
{
	const UVA_ComboComponent* Combo = Tracer.GetWorld() == GetWorld() ? FindComboComponent(Tracer) : nullptr;
	if (!Combo)
	{
		return;
	}

	WindowSteps.RemoveAllSwap(
		[](const FWindowStep& Entry)
		{
			const UVA_TracerComponent* EntryTracer = Entry.Tracer.Get();
			return !EntryTracer || !EntryTracer->IsWindowOpen(Entry.WindowId);
		});
	WindowSteps.Add({&Tracer, WindowId, Combo->GetHitStepId()});
}

void UVA_ComboTracerSubsystem::HandleHit(UVA_TracerComponent& Tracer, const FVA_TraceHit& Hit)
{
	UVA_ComboComponent* Combo = Tracer.GetWorld() == GetWorld() ? FindComboComponent(Tracer) : nullptr;
	if (!Combo)
	{
		return;
	}

	// The node whose montage opened the window. A window FinishWindowsFromAnimation sweeps before its notify state begins hits for the current
	// node, which on the server is the swing that the remote player's next step interrupts.
	const FWindowStep* Entry = WindowSteps.FindByPredicate(
		[&Tracer, &Hit](const FWindowStep& Candidate) { return Candidate.WindowId == Hit.WindowId && Candidate.Tracer.Get() == &Tracer; });
	const int32 StepId = Entry ? Entry->StepId : Combo->GetHitStepId();
	Combo->ReportHitForStep(Hit.Hit.GetActor(), StepId);

	// A window of a node that has ended raises no event, because the event would go to the rules of the node after it
	if (Hit.bFirstHitOfWindow && StepId == Combo->GetHitStepId())
	{
		Combo->SendComboEvent(Hit.WindowTag);
	}
}

void UVA_ComboTracerSubsystem::HandleStepStarted(const UVA_ComboComponent& Combo, const FVA_ComboStep& Step)
{
	// Only the server copy of a pawn that a remote player drives. Its montage still plays the swing the step leaves.
	AActor* Owner = Combo.GetOwner();
	if (!Owner || Combo.GetWorld() != GetWorld() || Combo.GetOwnerRole() != ROLE_Authority || Combo.IsDriver())
	{
		return;
	}

	const float MaxSeconds = static_cast<float>(Combo.GetConditionGraceWindow());
	TInlineComponentArray<UVA_TracerComponent*> Tracers(Owner);
	for (UVA_TracerComponent* Tracer : Tracers)
	{
		Tracer->FinishWindowsFromAnimation(MaxSeconds);
	}
}
