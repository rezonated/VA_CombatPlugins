// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "VA_TraceTypes.h"
#include "VA_TracerComponent.generated.h"

class UAnimSequenceBase;
class USceneComponent;
class USkeletalMeshComponent;
class UVA_AnimNotifyState_TraceWindow;
struct FAnimNotifyEvent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FVA_OnTraceHit, const FVA_TraceHit&, Hit);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FVA_OnTraceWindowClosed, int32, WindowId, FGameplayTag, WindowTag, const TArray<FVA_TraceHit>&, Hits);

// Sweeps trace windows for its actor. A window opens from a VA Trace Window notify state on a montage or animation the actor's skeletal mesh
// plays, or from OpenWindow. Every frame after physics, each shape of each open window sweeps from where it was at the window's last sweep to
// where it is now, one sweep per 1 / StepsPerSecond seconds of motion, and the component reports each new hit through OnHit.
//
// The shapes follow sockets of components of the actor by default. An actor that implements IVA_TraceSource places them itself, and a
// subclass can override GetTracePoints.
UCLASS(ClassGroup = (VA), meta = (BlueprintSpawnableComponent))
class VA_TRACER_API UVA_TracerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnAnyHit, UVA_TracerComponent& /*Tracer*/, const FVA_TraceHit& /*Hit*/);
	DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnAnyWindowOpened, UVA_TracerComponent& /*Tracer*/, int32 /*WindowId*/, FGameplayTag /*WindowTag*/);

	// Every tracer's hits, each right after the tracer's OnHit, for code that serves all tracers
	static FOnAnyHit OnAnyHit;

	// Every window a tracer opens on this machine
	static FOnAnyWindowOpened OnAnyWindowOpened;

	UVA_TracerComponent();

	// A new hit of an open window. The window's hit filter reports each actor or component once per window.
	UPROPERTY(BlueprintAssignable, Category = "Tracer")
	FVA_OnTraceHit OnHit;

	// After a window's last sweep, with all its hits
	UPROPERTY(BlueprintAssignable, Category = "Tracer")
	FVA_OnTraceWindowClosed OnWindowClosed;

	// Opens a window that sweeps every frame until CloseWindow. SourceComponent is the component of the shapes that name no component tag,
	// unless the settings name a source component tag. Returns the window's id, or -1 when this machine does not sweep for the actor
	// (Settings.NetMode) or the window has nothing to sweep.
	UFUNCTION(BlueprintCallable, Category = "Tracer")
	int32 OpenWindow(const FVA_TraceSettings& Settings, FGameplayTag WindowTag, USceneComponent* SourceComponent = nullptr);

	// The window sweeps once more next frame, from its last sweep to where its shapes are then, and closes
	UFUNCTION(BlueprintCallable, Category = "Tracer")
	void CloseWindow(int32 WindowId);

	UFUNCTION(BlueprintCallable, Category = "Tracer")
	void CloseAllWindows();

	// True until the window's last sweep
	UFUNCTION(BlueprintPure, Category = "Tracer")
	bool IsWindowOpen(int32 WindowId) const;

	// The hits of an open window so far
	UFUNCTION(BlueprintPure, Category = "Tracer")
	TArray<FVA_TraceHit> GetWindowHits(int32 WindowId) const;

	// Actors the windows do not hit, besides the owner, the actors attached to it and the actors it is attached to
	UFUNCTION(BlueprintCallable, Category = "Tracer")
	void AddIgnoredActor(AActor* Actor);

	UFUNCTION(BlueprintCallable, Category = "Tracer")
	void RemoveIgnoredActor(AActor* Actor);

	UFUNCTION(BlueprintCallable, Category = "Tracer")
	void ClearIgnoredActors();

	const TArray<TObjectPtr<AActor>>& GetIgnoredActors() const { return IgnoredActors; }

	// Sweeps now, on the game thread, the part of each VA Trace Window notify state that the owner's playing montages reach within MaxSeconds of
	// play. A server calls it before another montage replaces the current one, so the hits of a swing that a client already predicted still
	// count. The path comes from the montage's first slot track and root motion, moved by how far the live pose is from the sampled pose now.
	// Shapes that IVA_TraceSource or a GetTracePoints override places are left out. A window that has not begun yet waits for its notify state,
	// which takes over its hits. When its montage instance stops first, it goes away without OnWindowClosed.
	UFUNCTION(BlueprintCallable, Category = "Tracer")
	void FinishWindowsFromAnimation(float MaxSeconds);

	// Where a shape of a window is, every frame: its start point, with the rotation a box turns with, and its end point when it has an end
	// socket. ShapeIndex is the index in the window's Shapes and Component the component the shape follows. For a Collision shape, OutStart
	// replaces the transform each collision element sits on: the component's, or on a skeletal mesh its bone's. Return false to use the shape's
	// sockets. By default the owner answers when it implements IVA_TraceSource.
	UFUNCTION(BlueprintNativeEvent, Category = "Tracer")
	bool GetTracePoints(FGameplayTag WindowTag, int32 ShapeIndex, USceneComponent* Component, FTransform& OutStart, FVector& OutEnd) const;

	// GetTracePoints through the script VM only when a Blueprint overrides it
	bool QueryTracePoints(FGameplayTag WindowTag, int32 ShapeIndex, USceneComponent* Component, FTransform& OutStart, FVector& OutEnd) const;

	// Called by UVA_AnimNotifyState_TraceWindow. Notify gives the window's start and end on a montage.
	void OpenNotifyWindow(
		const UVA_AnimNotifyState_TraceWindow& NotifyState, USkeletalMeshComponent& Mesh, const UAnimSequenceBase* Animation, const FAnimNotifyEvent* Notify);
	void CloseNotifyWindow(const UVA_AnimNotifyState_TraceWindow& NotifyState, const USkeletalMeshComponent& Mesh);

	// The world's tracer totals since it started or since ResetWorldStats, for profiling and stress tests
	static FVA_TracerStats GetWorldStats(const UWorld* World);
	static void ResetWorldStats(const UWorld* World);

protected:
	virtual void OnRegister() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void RefreshIgnoredActors();

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> IgnoredActors;

	bool bOwnerIsTraceSource = false;
	bool bTracePointsInScript = false;
};
