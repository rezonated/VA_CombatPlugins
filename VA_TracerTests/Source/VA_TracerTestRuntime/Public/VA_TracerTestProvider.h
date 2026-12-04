// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtr.h"
#include "VA_TraceTargetProvider.h"

class AActor;

namespace VA_TracerTesting
{
	// Fixed vertical capsules, targets without physics bodies. A query hits a capsule when its path, widened by its shape, reaches the capsule.
	// Keeps the queries of its last call.
	struct VA_TRACERTESTRUNTIME_API FTestTargetProvider : IVA_TraceTargetProvider
	{
		struct FTarget
		{
			TWeakObjectPtr<AActor> Actor;
			FVector Location = FVector::ZeroVector;
			uint32 Id = 0;
			float Radius = 10.f;
			float HalfHeight = 50.f;
		};

		TArray<FTarget> Targets;
		TArray<FVA_TraceTargetQuery> LastQueries;
		int32 NumCalls = 0;

		virtual void FindTargets(TConstArrayView<FVA_TraceTargetQuery> Queries, TArray<FVA_TraceHit>& OutHits) override;
	};
} // namespace VA_TracerTesting
