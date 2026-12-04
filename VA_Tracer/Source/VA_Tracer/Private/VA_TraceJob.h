// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "VA_TraceTypes.h"

class UWorld;

// One step of one shape: everything a worker thread needs to sweep it, built on the game thread. The shape sits at NumPoints points evenly
// spaced from the start to the end, and each point sweeps from where it was at the previous step to where it is now.
struct FVA_TraceJob
{
	// The start point's rotation now. A box or capsule at one point turns with it, and on a line it gives a box its X axis.
	FQuat Rotation = FQuat::Identity;

	FVector PreviousStart = FVector::ZeroVector;
	FVector PreviousEnd = FVector::ZeroVector;
	FVector CurrentStart = FVector::ZeroVector;
	FVector CurrentEnd = FVector::ZeroVector;

	// Owned by the window, which outlives the frame's sweeps
	const FCollisionQueryParams* QueryParams = nullptr;
	const FCollisionObjectQueryParams* ObjectParams = nullptr;

	FCollisionShape Shape;
	FName Profile;

	// The world time of the end pose
	double PoseTime = 0.0;

	// The slot of the frame's result arrays the hits go to
	int32 ResultIndex = INDEX_NONE;

	TEnumAsByte<ECollisionChannel> Channel = ECC_Pawn;
	EVA_TraceQuery Query = EVA_TraceQuery::ObjectTypes;
	EVA_TraceShape ShapeType = EVA_TraceShape::Sphere;

	// 1 for a shape at one point. On a line: the start, the end and the points between them.
	uint8 NumPoints = 1;

	// The shape's first sweep: along the line from start to end, or in place at one point, for what it touches when its window opens
	bool bFirstSweep = false;
};

namespace VA_TraceJob
{
	// The most points a shape sweeps: start, end and 16 between
	constexpr int32 MaxPoints = 18;

	// Number of sweeps Execute makes for the job
	int32 CountSweeps(const FVA_TraceJob& Job);

	// Runs the job's sweeps and appends their hits to OutHits, in sweep order. Any thread: scene queries take the physics scene's read lock.
	void Execute(const UWorld& World, const FVA_TraceJob& Job, TArray<FHitResult>& OutHits);

	// Calls Visit(Start, End, Rotation) for each sweep of the job, in the order Execute sweeps them
	void ForEachSweep(const FVA_TraceJob& Job, TFunctionRef<void(const FVector& Start, const FVector& End, const FQuat& Rotation)> Visit);
} // namespace VA_TraceJob
