// Copyright (c) 2026 Vanan Andreas.

#include "VA_TraceMass.h"

#include "MassExecutionContext.h"

UVA_TraceProcessor::UVA_TraceProcessor() : EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = false;
}

void UVA_TraceProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FVA_TraceJobFragment>(EMassFragmentAccess::ReadOnly);

	// The chunks issue no Mass commands
	EntityQuery.SetParallelCommandBufferEnabled(false);
}

void UVA_TraceProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	if (!SweepWorld || !Results)
	{
		return;
	}

	const UWorld& World = *SweepWorld;
	TArray<TArray<FHitResult>>& JobResults = *Results;
	const uint32 CurrentFrame = Frame;

	// Sweeps vary in cost with what they hit, so the chunks are balanced across the workers
	EntityQuery.ParallelForEachEntityChunk(
		Context,
		[&World, &JobResults, CurrentFrame](FMassExecutionContext& ChunkContext)
		{
			for (const FVA_TraceJobFragment& Fragment : ChunkContext.GetFragmentView<FVA_TraceJobFragment>())
			{
				if (Fragment.Frame == CurrentFrame && JobResults.IsValidIndex(Fragment.Job.ResultIndex))
				{
					VA_TraceJob::Execute(World, Fragment.Job, JobResults[Fragment.Job.ResultIndex]);
				}
			}
		},
		FMassEntityQuery::EParallelExecutionFlags::AutoBalance);
}
