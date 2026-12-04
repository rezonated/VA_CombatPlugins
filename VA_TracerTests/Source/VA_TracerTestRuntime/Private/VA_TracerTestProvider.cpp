// Copyright (c) 2026 Vanan Andreas.

#include "VA_TracerTestProvider.h"

#include "GameFramework/Actor.h"

namespace VA_TracerTesting
{
	void FTestTargetProvider::FindTargets(TConstArrayView<FVA_TraceTargetQuery> Queries, TArray<FVA_TraceHit>& OutHits)
	{
		++NumCalls;
		LastQueries = Queries;
		for (const FVA_TraceTargetQuery& Query : Queries)
		{
			// A box or capsule counts as the sphere around it
			const double ShapeReach = Query.Shape.IsSphere() ? Query.Shape.GetSphereRadius() : Query.Shape.GetExtent().Size();
			for (const FTarget& Target : Targets)
			{
				const FVector Axis(0.0, 0.0, Target.HalfHeight);
				FVector OnPath;
				FVector OnTarget;
				FMath::SegmentDistToSegmentSafe(Query.Start, Query.End, Target.Location - Axis, Target.Location + Axis, OnPath, OnTarget);
				if (FVector::Dist(OnPath, OnTarget) <= Target.Radius + ShapeReach)
				{
					FVA_TraceHit& Hit = OutHits.AddDefaulted_GetRef();
					Hit.Hit = FHitResult(Target.Actor.Get(), nullptr, OnTarget, (OnPath - OnTarget).GetSafeNormal());
					Hit.TargetId = Target.Id;
					Hit.WindowId = Query.WindowId;
					Hit.ShapeIndex = Query.ShapeIndex;
				}
			}
		}
	}
} // namespace VA_TracerTesting
