// Copyright (c) 2026 Vanan Andreas.

#include "VA_TraceJob.h"

#include "Engine/World.h"

namespace VA_TraceJobPrivate
{
	FQuat GetShapeRotation(const FVA_TraceJob& Job)
	{
		if (Job.ShapeType == EVA_TraceShape::Sphere)
		{
			return FQuat::Identity;
		}
		if (Job.NumPoints > 1)
		{
			const FVector Axis = Job.CurrentEnd - Job.CurrentStart;
			return Axis.IsNearlyZero() ? Job.Rotation : FRotationMatrix::MakeFromZX(Axis, Job.Rotation.GetAxisX()).ToQuat();
		}
		return Job.Rotation;
	}
} // namespace VA_TraceJobPrivate

int32 VA_TraceJob::CountSweeps(const FVA_TraceJob& Job)
{
	return Job.bFirstSweep ? 1 : FMath::Clamp<int32>(Job.NumPoints, 1, MaxPoints);
}

void VA_TraceJob::ForEachSweep(const FVA_TraceJob& Job, TFunctionRef<void(const FVector& Start, const FVector& End, const FQuat& Rotation)> Visit)
{
	const int32 NumPoints = FMath::Clamp<int32>(Job.NumPoints, 1, MaxPoints);
	const FQuat Rotation = VA_TraceJobPrivate::GetShapeRotation(Job);
	if (Job.bFirstSweep)
	{
		Visit(Job.CurrentStart, NumPoints > 1 ? Job.CurrentEnd : Job.CurrentStart, Rotation);
		return;
	}

	// Point I lies at I / (NumPoints - 1) of the way from the start to the end
	for (int32 Point = 0; Point < NumPoints; ++Point)
	{
		const double Along = NumPoints > 1 ? static_cast<double>(Point) / (NumPoints - 1) : 0.0;
		Visit(FMath::Lerp(Job.PreviousStart, Job.PreviousEnd, Along), FMath::Lerp(Job.CurrentStart, Job.CurrentEnd, Along), Rotation);
	}
}

void VA_TraceJob::Execute(const UWorld& World, const FVA_TraceJob& Job, TArray<FHitResult>& OutHits)
{
	// Each sweep resets the array it fills, so it fills this one and the hits are appended. It allocates only when a sweep hits.
	TArray<FHitResult> SweepHits;
	ForEachSweep(Job,
		[&World, &Job, &OutHits, &SweepHits](const FVector& Start, const FVector& End, const FQuat& Rotation)
		{
			switch (Job.Query)
			{
				case EVA_TraceQuery::ObjectTypes:
					World.SweepMultiByObjectType(SweepHits, Start, End, Rotation, *Job.ObjectParams, Job.Shape, *Job.QueryParams);
					break;
				case EVA_TraceQuery::Channel:
					World.SweepMultiByChannel(SweepHits, Start, End, Rotation, Job.Channel, Job.Shape, *Job.QueryParams);
					break;
				case EVA_TraceQuery::Profile:
					World.SweepMultiByProfile(SweepHits, Start, End, Rotation, Job.Profile, Job.Shape, *Job.QueryParams);
					break;
			}
			OutHits.Append(SweepHits);
		});
}
