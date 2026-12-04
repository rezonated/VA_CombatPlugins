// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Mass/EntityHandle.h"
#include "MassArchetypeTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"
#include "VA_TraceAnimSampler.h"
#include "VA_TraceJob.h"
#include "VA_TraceTargetProvider.h"
#include "VA_TraceTypes.h"
#include "WorldCollision.h"
#include "VA_TracerSubsystem.generated.h"

class UAnimMontage;
class UAnimSequenceBase;
class USceneComponent;
class USkeletalMeshComponent;
class UVA_AnimNotifyState_TraceWindow;
class UVA_TraceProcessor;
class UVA_TracerComponent;
struct FAnimMontageInstance;
struct FAnimNotifyEvent;
struct FMassEntityManager;

// Where a shape is at one moment: its start point with the rotation a box turns with, and its end point
struct FVA_TracePose
{
	FTransform Start;
	FVector End = FVector::ZeroVector;
};

// An async sweep sent last frame, and the window shape it belongs to
struct FVA_TracePendingSweep
{
	FTraceHandle Handle;
	int32 Shape = INDEX_NONE;
};

// One shape of a window, resolved when the window opens. A Collision shape becomes one of these per collision element.
struct FVA_TraceWindowShape
{
	// Where the shape was at the window's last sweep
	FVA_TracePose Last;

	// A collision element's transform relative to its bone or component. Identity for the other shapes.
	FTransform Local;

	TWeakObjectPtr<USceneComponent> Component;
	FName StartSocket;
	FName EndSocket;
	FCollisionShape Shape;

	// The index in the settings' Shapes
	int32 SettingsIndex = INDEX_NONE;

	// The sampler's points for the start and the end
	int32 StartPoint = INDEX_NONE;
	int32 EndPoint = INDEX_NONE;

	EVA_TraceShape Type = EVA_TraceShape::Sphere;
	uint8 NumPoints = 1;

	// Last holds a sweep
	bool bAnchored = false;
};

// What a window's hit filter keys on: the actor or component hit, and the target provider's id of the target
struct FVA_TraceHitKey
{
	FObjectKey Object;
	uint32 TargetId = 0;

	bool operator==(const FVA_TraceHitKey& Other) const { return Object == Other.Object && TargetId == Other.TargetId; }
};

// One trace window of a tracer
struct FVA_TraceWindow
{
	FVA_TraceSettings Settings;
	FCollisionQueryParams QueryParams;
	FCollisionObjectQueryParams ObjectParams;
	TArray<FVA_TraceWindowShape, TInlineAllocator<2>> Shapes;

	// Montage windows: the mesh's world transform and the montage position at the last sweep
	FTransform LastMeshWorld;
	float LastTime = 0.f;

	// The notify state's start and end on the montage. EndTime is below StartTime when they are unknown.
	float StartTime = 0.f;
	float EndTime = -1.f;

	TWeakObjectPtr<UVA_TracerComponent> Tracer;
	TWeakObjectPtr<USceneComponent> Source;

	// A window of a notify state: the notify state, the mesh it plays on and the montage instance that plays it
	TWeakObjectPtr<const UVA_AnimNotifyState_TraceWindow> NotifyState;
	TWeakObjectPtr<USkeletalMeshComponent> NotifyMesh;
	int32 MontageInstanceId = INDEX_NONE;

	// Created the first time the window samples its montage
	TUniquePtr<FVA_TraceAnimSampler> Sampler;

	TArray<FVA_TraceHit> Hits;

	// The actors or components hit so far, by the settings' hit filter, with their target ids
	TArray<FVA_TraceHitKey, TInlineAllocator<4>> HitKeys;

	// Async backend: the sweeps sent last frame, read this frame
	TArray<FVA_TracePendingSweep> PendingAsync;

	FGameplayTag Tag;
	int32 Id = INDEX_NONE;

	// LastMeshWorld and LastTime hold the last sweep
	bool bAnchored = false;

	// The sampler failed to prepare, so the window does not try again
	bool bNoSampler = false;

	// CloseWindow ran. The window sweeps once more, then closes.
	bool bClosing = false;
	bool bFinalSweepDone = false;

	// Its tracer ended play. It closes without a final sweep and without OnWindowClosed.
	bool bDiscarded = false;

	// FinishWindowsFromAnimation swept it before its notify state began. It does not sweep until the notify state's NotifyBegin takes it over,
	// and goes away when its montage instance stops.
	bool bAwaitingNotify = false;
};

// Runs the open trace windows of a world once per frame, after physics. It gathers each shape's poses on the game thread, sweeps them with the
// backend VA.Tracer.Backend picks, then reports the hits on the game thread. UVA_TracerComponent is its interface.
UCLASS()
class UVA_TracerSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override;
	virtual TStatId GetStatId() const override;

	// INDEX_NONE when this machine does not sweep for the tracer (FVA_TraceSettings::NetMode) or the settings sweep nothing
	int32 OpenWindow(UVA_TracerComponent& Tracer, const FVA_TraceSettings& Settings, FGameplayTag Tag, USceneComponent* SourceComponent);
	void CloseWindow(const UVA_TracerComponent& Tracer, int32 WindowId);
	void CloseAllWindows(const UVA_TracerComponent& Tracer);

	// Drops the tracer's windows without their final sweep and without OnWindowClosed
	void DiscardWindows(const UVA_TracerComponent& Tracer);

	int32 OpenNotifyWindow(UVA_TracerComponent& Tracer, const UVA_AnimNotifyState_TraceWindow& NotifyState, USkeletalMeshComponent& Mesh,
		const UAnimSequenceBase* Animation, const FAnimNotifyEvent* Notify);
	void CloseNotifyWindow(const UVA_TracerComponent& Tracer, const UVA_AnimNotifyState_TraceWindow& NotifyState, const USkeletalMeshComponent& Mesh);

	// A window that sweeps or waits for its final sweep. Null for a closed or unknown id, and for a window that waits for its notify state.
	const FVA_TraceWindow* FindOpenWindow(const UVA_TracerComponent& Tracer, int32 WindowId) const;

	// Rebuilds the ignored actors of the tracer's windows
	void RefreshQueryParams(const UVA_TracerComponent& Tracer);

	void FinishWindowsFromAnimation(UVA_TracerComponent& Tracer, float MaxSeconds);

	// The provider sees every sweep of every window from the next frame on, until UnregisterTargetProvider
	void RegisterTargetProvider(IVA_TraceTargetProvider& Provider);
	void UnregisterTargetProvider(IVA_TraceTargetProvider& Provider);

	const FVA_TracerStats& GetStats() const { return Stats; }

	void ResetStats() { Stats = FVA_TracerStats(); }

private:
	// A hit to report once the frame's bookkeeping is done, so the handlers can open and close windows
	struct FPendingHit
	{
		TWeakObjectPtr<UVA_TracerComponent> Tracer;
		FVA_TraceHit Hit;
	};

	struct FClosedWindow
	{
		TWeakObjectPtr<UVA_TracerComponent> Tracer;
		TArray<FVA_TraceHit> Hits;
		FGameplayTag Tag;
		int32 Id = INDEX_NONE;
	};

	// The window and the shape a job sweeps
	struct FJobSource
	{
		int32 Window = INDEX_NONE;
		int32 Shape = INDEX_NONE;
	};

	// Adds a window without announcing it. INDEX_NONE as for OpenWindow.
	int32 AddWindow(UVA_TracerComponent& Tracer, const FVA_TraceSettings& Settings, FGameplayTag Tag, USceneComponent* SourceComponent);
	void AddShapes(FVA_TraceWindow& Window, int32 SettingsIndex, USceneComponent& Component) const;
	int32 FindWindowIndex(const UVA_TracerComponent& Tracer, int32 WindowId) const;
	void BuildQueryParams(FVA_TraceWindow& Window, const UVA_TracerComponent& Tracer) const;

	// The shape where its sockets, or the tracer's GetTracePoints, put it now. bOutCustom: GetTracePoints placed it, so the animation cannot.
	bool GetLivePose(
		const FVA_TraceWindow& Window, const FVA_TraceWindowShape& Shape, const UVA_TracerComponent& Tracer, FVA_TracePose& OutPose, bool& bOutCustom) const;

	// The active montage instance that plays a notify window
	FAnimMontageInstance* FindMontageInstance(const FVA_TraceWindow& Window) const;

	// Creates the window's sampler on first use. False when its shapes cannot be sampled from its notify mesh.
	bool PrepareSampler(FVA_TraceWindow& Window) const;

	// Fills SampledPoses[Step * NumShapes + Shape] with the shapes at Times of the montage, on the mesh transforms MeshWorlds. A shape the sampler
	// does not follow is left out of SampledShapes. False when the montage has no animation at one of the times.
	bool SampleShapes(FVA_TraceWindow& Window, const UAnimMontage& Montage, TConstArrayView<float> Times, TConstArrayView<FTransform> MeshWorlds);

	// PoseTime is the world time of the pose To
	FVA_TraceJob MakeJob(const FVA_TraceWindow& Window, const FVA_TraceWindowShape& Shape, const FVA_TracePose& From, const FVA_TracePose& To, bool bFirstSweep,
		double PoseTime) const;
	void AddJob(int32 WindowIndex, int32 ShapeIndex, const FVA_TracePose& From, const FVA_TracePose& To, bool bFirstSweep, double PoseTime);

	// Fills Jobs with the steps of every window that sweeps this frame
	void BuildJobs(float DeltaTime);
	void BuildWindowJobs(int32 WindowIndex, const UVA_TracerComponent& Tracer, float DeltaTime);

	void SweepOnGameThread();
	void SweepParallel();

	// False when the world has no MassEntity subsystem or Mass is processing
	bool SweepWithMass(float DeltaTime);
	void SendAsyncSweeps();
	void ReadAsyncSweeps(TArray<FPendingHit>& OutHits);

	// Keeps the new hits of a shape's sweeps and adds them to OutHits
	void ResolveHits(int32 WindowIndex, int32 ShapeIndex, TConstArrayView<FHitResult> SweepHits, TArray<FPendingHit>& OutHits);

	// Keeps the hit if the window's filters let it through, and adds it to OutHits. SettingsIndex is the index in the settings' Shapes.
	void ResolveHit(int32 WindowIndex, int32 SettingsIndex, const FHitResult& Hit, uint32 TargetId, TArray<FPendingHit>& OutHits);

	// Passes one query per sweep of Sweeps to the registered providers and resolves their hits
	void FindProviderHits(TConstArrayView<FVA_TraceJob> Sweeps, TConstArrayView<FJobSource> Sources, TArray<FPendingHit>& OutHits);
	bool IsBehindWall(const FVA_TraceWindow& Window, const AActor& Owner, const FHitResult& Hit) const;

	// Removes closed windows. OutClosed gets the ones to announce.
	void RemoveClosedWindows(TArray<FClosedWindow>& OutClosed);

	void SweepFromAnimation(UVA_TracerComponent& Tracer, USkeletalMeshComponent& Mesh, const FAnimMontageInstance& Instance,
		const UVA_AnimNotifyState_TraceWindow& NotifyState, float WindowStart, float WindowEnd, float SweepEnd, TArray<FPendingHit>& OutHits);

	static void ReportHits(TConstArrayView<FPendingHit> Hits);
	static void ReportClosed(TConstArrayView<FClosedWindow> Closed);

	void DrawDebugSweeps() const;
	void DrawDebugHits(TConstArrayView<FPendingHit> Hits) const;

	TArray<FVA_TraceWindow> Windows;

	// The frame's sweeps: one job per shape and step, the window and shape it sweeps, and its hits
	TArray<FVA_TraceJob> Jobs;
	TArray<FJobSource> JobSources;
	TArray<TArray<FHitResult>> JobResults;

	// Reused by BuildWindowJobs and SweepFromAnimation
	TArray<FVA_TracePose> LivePoses;
	TArray<bool> LiveValid;
	TArray<bool> LiveCustom;
	TArray<FVA_TracePose> StepPoses;
	TArray<FVA_TracePose> SampledPoses;
	TArray<bool> SampledShapes;
	TArray<FTransform> SampledPoints;
	TArray<float> StepTimes;
	TArray<FTransform> StepMeshWorlds;

	// Mass backend: one entity per job slot, reused every frame
	TSharedPtr<FMassEntityManager> EntityManager;
	FMassArchetypeHandle Archetype;
	TArray<FMassEntityHandle> JobEntities;

	UPROPERTY(Transient)
	TObjectPtr<UVA_TraceProcessor> Processor;

	// Target providers, and the frame's queries and provider hits
	TArray<IVA_TraceTargetProvider*> Providers;
	TArray<FVA_TraceTargetQuery> Queries;
	TArray<FVA_TraceHit> ProviderHits;

	// SweepFromAnimation's sweeps and their window shapes
	TArray<FVA_TraceJob> AnimationJobs;
	TArray<FJobSource> AnimationSources;

	FVA_TracerStats Stats;
	int32 NextWindowId = 0;
	int32 NumFrameSweeps = 0;
	uint32 MassFrame = 0;
	bool bAsyncPending = false;
};
