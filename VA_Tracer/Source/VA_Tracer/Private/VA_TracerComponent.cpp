// Copyright (c) 2026 Vanan Andreas.

#include "VA_TracerComponent.h"

#include "Engine/World.h"
#include "VA_TraceSource.h"
#include "VA_TracerSubsystem.h"

UVA_TracerComponent::FOnAnyHit UVA_TracerComponent::OnAnyHit;
UVA_TracerComponent::FOnAnyWindowOpened UVA_TracerComponent::OnAnyWindowOpened;

UVA_TracerComponent::UVA_TracerComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UVA_TracerComponent::OnRegister()
{
	Super::OnRegister();
	const AActor* Owner = GetOwner();
	bOwnerIsTraceSource = Owner && Owner->Implements<UVA_TraceSource>();
	bTracePointsInScript = GetClass()->IsFunctionImplementedInScript(GET_FUNCTION_NAME_CHECKED(UVA_TracerComponent, GetTracePoints));
}

void UVA_TracerComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UVA_TracerSubsystem* Subsystem = UWorld::GetSubsystem<UVA_TracerSubsystem>(GetWorld()))
	{
		Subsystem->DiscardWindows(*this);
	}
	Super::EndPlay(EndPlayReason);
}

int32 UVA_TracerComponent::OpenWindow(const FVA_TraceSettings& Settings, FGameplayTag WindowTag, USceneComponent* SourceComponent)
{
	UVA_TracerSubsystem* Subsystem = UWorld::GetSubsystem<UVA_TracerSubsystem>(GetWorld());
	return Subsystem ? Subsystem->OpenWindow(*this, Settings, WindowTag, SourceComponent) : INDEX_NONE;
}

void UVA_TracerComponent::CloseWindow(int32 WindowId)
{
	if (UVA_TracerSubsystem* Subsystem = UWorld::GetSubsystem<UVA_TracerSubsystem>(GetWorld()))
	{
		Subsystem->CloseWindow(*this, WindowId);
	}
}

void UVA_TracerComponent::CloseAllWindows()
{
	if (UVA_TracerSubsystem* Subsystem = UWorld::GetSubsystem<UVA_TracerSubsystem>(GetWorld()))
	{
		Subsystem->CloseAllWindows(*this);
	}
}

bool UVA_TracerComponent::IsWindowOpen(int32 WindowId) const
{
	const UVA_TracerSubsystem* Subsystem = UWorld::GetSubsystem<UVA_TracerSubsystem>(GetWorld());
	return Subsystem && Subsystem->FindOpenWindow(*this, WindowId);
}

TArray<FVA_TraceHit> UVA_TracerComponent::GetWindowHits(int32 WindowId) const
{
	const UVA_TracerSubsystem* Subsystem = UWorld::GetSubsystem<UVA_TracerSubsystem>(GetWorld());
	const FVA_TraceWindow* Window = Subsystem ? Subsystem->FindOpenWindow(*this, WindowId) : nullptr;
	return Window ? Window->Hits : TArray<FVA_TraceHit>();
}

void UVA_TracerComponent::AddIgnoredActor(AActor* Actor)
{
	if (Actor && !IgnoredActors.Contains(Actor))
	{
		IgnoredActors.Add(Actor);
		RefreshIgnoredActors();
	}
}

void UVA_TracerComponent::RemoveIgnoredActor(AActor* Actor)
{
	if (IgnoredActors.Remove(Actor) > 0)
	{
		RefreshIgnoredActors();
	}
}

void UVA_TracerComponent::ClearIgnoredActors()
{
	if (!IgnoredActors.IsEmpty())
	{
		IgnoredActors.Reset();
		RefreshIgnoredActors();
	}
}

void UVA_TracerComponent::RefreshIgnoredActors()
{
	if (UVA_TracerSubsystem* Subsystem = UWorld::GetSubsystem<UVA_TracerSubsystem>(GetWorld()))
	{
		Subsystem->RefreshQueryParams(*this);
	}
}

void UVA_TracerComponent::FinishWindowsFromAnimation(float MaxSeconds)
{
	if (UVA_TracerSubsystem* Subsystem = UWorld::GetSubsystem<UVA_TracerSubsystem>(GetWorld()))
	{
		Subsystem->FinishWindowsFromAnimation(*this, MaxSeconds);
	}
}

bool UVA_TracerComponent::GetTracePoints_Implementation(
	FGameplayTag WindowTag, int32 ShapeIndex, USceneComponent* Component, FTransform& OutStart, FVector& OutEnd) const
{
	const AActor* Owner = GetOwner();
	return bOwnerIsTraceSource && Owner && IVA_TraceSource::Execute_GetTracePoints(Owner, WindowTag, ShapeIndex, OutStart, OutEnd);
}

bool UVA_TracerComponent::QueryTracePoints(FGameplayTag WindowTag, int32 ShapeIndex, USceneComponent* Component, FTransform& OutStart, FVector& OutEnd) const
{
	return bTracePointsInScript ? GetTracePoints(WindowTag, ShapeIndex, Component, OutStart, OutEnd)
								: GetTracePoints_Implementation(WindowTag, ShapeIndex, Component, OutStart, OutEnd);
}

void UVA_TracerComponent::OpenNotifyWindow(
	const UVA_AnimNotifyState_TraceWindow& NotifyState, USkeletalMeshComponent& Mesh, const UAnimSequenceBase* Animation, const FAnimNotifyEvent* Notify)
{
	if (UVA_TracerSubsystem* Subsystem = UWorld::GetSubsystem<UVA_TracerSubsystem>(GetWorld()))
	{
		Subsystem->OpenNotifyWindow(*this, NotifyState, Mesh, Animation, Notify);
	}
}

void UVA_TracerComponent::CloseNotifyWindow(const UVA_AnimNotifyState_TraceWindow& NotifyState, const USkeletalMeshComponent& Mesh)
{
	if (UVA_TracerSubsystem* Subsystem = UWorld::GetSubsystem<UVA_TracerSubsystem>(GetWorld()))
	{
		Subsystem->CloseNotifyWindow(*this, NotifyState, Mesh);
	}
}

FVA_TracerStats UVA_TracerComponent::GetWorldStats(const UWorld* World)
{
	const UVA_TracerSubsystem* Subsystem = UWorld::GetSubsystem<UVA_TracerSubsystem>(World);
	return Subsystem ? Subsystem->GetStats() : FVA_TracerStats();
}

void UVA_TracerComponent::ResetWorldStats(const UWorld* World)
{
	if (UVA_TracerSubsystem* Subsystem = UWorld::GetSubsystem<UVA_TracerSubsystem>(World))
	{
		Subsystem->ResetStats();
	}
}
