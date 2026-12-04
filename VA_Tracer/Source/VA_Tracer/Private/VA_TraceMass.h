// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Mass/EntityElementTypes.h"
#include "Mass/ExternalSubsystemTraits.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "VA_TraceJob.h"
#include "VA_TraceMass.generated.h"

// One sweep job. The game thread writes it before the processor runs.
USTRUCT()
struct FVA_TraceJobFragment : public FMassFragment
{
	GENERATED_BODY()

	FVA_TraceJob Job;

	// The tracer frame the job is for. The processor skips the older job of an entity the frame did not need.
	uint32 Frame = 0;
};

// Mass moves fragments with a raw memory copy. The job holds plain values and pointers into its window, which a raw copy keeps valid.
template <> struct TMassFragmentTraits<FVA_TraceJobFragment> final
{
	enum
	{
		AuthorAcceptsItsNotTriviallyCopyable = true
	};
};

// Sweeps the job of every entity, one parallel task per chunk. The tracer subsystem runs it itself, so it is not registered with Mass's
// processing phases and needs no MassGameplay.
UCLASS()
class UVA_TraceProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UVA_TraceProcessor();

	// Set by the subsystem before each run
	const UWorld* SweepWorld = nullptr;
	TArray<TArray<FHitResult>>* Results = nullptr;
	uint32 Frame = 0;

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};
