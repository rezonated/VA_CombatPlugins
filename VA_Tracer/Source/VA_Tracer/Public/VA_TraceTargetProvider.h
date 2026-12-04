// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "CollisionShape.h"
#include "VA_TraceTypes.h"

class AActor;
class UWorld;

// One sweep of one shape of a trace window, as a target provider sees it
struct FVA_TraceTargetQuery
{
	// The tracer's actor
	const AActor* Owner = nullptr;

	FCollisionShape Shape;
	FQuat Rotation = FQuat::Identity;
	FVector Start = FVector::ZeroVector;
	FVector End = FVector::ZeroVector;

	// The world time (UWorld::GetTimeSeconds) of the pose at End. A slow frame split into several sweeps gives rising times, and the sweeps of
	// FinishWindowsFromAnimation have times ahead of now.
	double PoseTime = 0.0;

	int32 WindowId = INDEX_NONE;

	// The index in the window's settings Shapes
	int32 ShapeIndex = INDEX_NONE;
};

// Finds targets that have no physics body, such as crowd members kept in MassEntity. A plain C++ interface, so a provider needs no UObject.
class IVA_TraceTargetProvider
{
public:
	virtual ~IVA_TraceTargetProvider() = default;

	// Game thread, once per tracer frame, with every sweep of the frame. Appends one hit per target a query reaches, with Hit naming the actor
	// (the component may be null), TargetId not 0, and the query's WindowId and ShapeIndex. The tracer sets the other fields and filters the hits
	// as it filters physics hits: the window's hit filter keyed on the actor or component and TargetId, ignored classes and the wall check.
	virtual void FindTargets(TConstArrayView<FVA_TraceTargetQuery> Queries, TArray<FVA_TraceHit>& OutHits) = 0;
};

namespace VA_Tracer
{
	// The world's tracer passes its sweeps to Provider until UnregisterTargetProvider. Provider must outlive its registration.
	VA_TRACER_API void RegisterTargetProvider(UWorld& World, IVA_TraceTargetProvider& Provider);
	VA_TRACER_API void UnregisterTargetProvider(UWorld& World, IVA_TraceTargetProvider& Provider);
} // namespace VA_Tracer
