// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "GameplayTagContainer.h"
#include "VA_TraceTypes.generated.h"

class AActor;

// A shape a trace window sweeps
UENUM(BlueprintType)
enum class EVA_TraceShape : uint8
{
	Sphere,

	// At one socket, its axis is the socket's Z axis. On a line, its axis follows the line.
	Capsule,

	// At one socket, it turns with the socket. On a line, its Z axis follows the line and its X axis is the start socket's X axis, made
	// perpendicular to the line.
	Box,

	// The simple collision of the component: its spheres, boxes and capsules, and its convex hulls as their bounding boxes. On a skeletal mesh,
	// the bodies of its physics asset, each following its bone.
	Collision
};

// What a sweep collides with
UENUM(BlueprintType)
enum class EVA_TraceQuery : uint8
{
	// Every component of the object types, so the sweep passes through one target to the next
	ObjectTypes,

	// Components that block or overlap the channel. A blocking component ends the sweep.
	Channel,

	// The collision profile's object type and responses
	Profile
};

// What one window reports at most once
UENUM(BlueprintType)
enum class EVA_TraceHitFilter : uint8
{
	// One hit per actor and target id, so two targets a target provider reports on one actor are both hit
	OncePerActor,

	// One hit per component and target id, so a character's capsule and its mesh can both be hit
	OncePerComponent
};

// The machines that run a window's sweeps
UENUM(BlueprintType)
enum class EVA_TraceNetMode : uint8
{
	// The server, and the client that controls the pawn owning the tracer, for prediction and feel. Other clients' copies do not sweep.
	AuthorityAndLocalPawn,

	AuthorityOnly,

	// Every machine that plays the window, including other players' copies of a pawn
	Everywhere
};

// How the sweeps of all open windows run each frame. VA.Tracer.Backend picks one.
UENUM()
enum class EVA_TraceBackend : uint8
{
	// One after another on the game thread
	GameThread,

	// ParallelFor over the sweeps, finished in the same frame
	ParallelFor,

	// MassEntity entities hold the sweeps. A processor sweeps the entity chunks in parallel, finished in the same frame.
	Mass,

	// UWorld async sweeps. The hits arrive one frame later.
	Async
};

// One shape of a trace window
USTRUCT(BlueprintType)
struct VA_TRACER_API FVA_TraceShapeSettings
{
	GENERATED_BODY()

	// The component with the sockets: the owner's first component with this tag. Without a tag, the window's source component.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace")
	FName ComponentTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace")
	EVA_TraceShape Shape = EVA_TraceShape::Sphere;

	// A socket or bone the shape follows. Without one, the component's origin.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace", meta = (EditCondition = "Shape != EVA_TraceShape::Collision", EditConditionHides))
	FName StartSocket;

	// With an end socket, the shape sits at the start, at the end and at ExtraPoints evenly spaced points between, so it covers a blade from the
	// guard to the tip
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace", meta = (EditCondition = "Shape != EVA_TraceShape::Collision", EditConditionHides))
	FName EndSocket;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace",
		meta = (ClampMin = "0", ClampMax = "16", UIMax = "8", EditCondition = "Shape != EVA_TraceShape::Collision", EditConditionHides))
	int32 ExtraPoints = 1;

	// Sphere and capsule radius in cm
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace",
		meta = (ClampMin = "0", EditCondition = "Shape == EVA_TraceShape::Sphere || Shape == EVA_TraceShape::Capsule", EditConditionHides))
	float Radius = 10.f;

	UPROPERTY(
		EditAnywhere, BlueprintReadWrite, Category = "Trace", meta = (ClampMin = "0", EditCondition = "Shape == EVA_TraceShape::Capsule", EditConditionHides))
	float CapsuleHalfHeight = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace", meta = (EditCondition = "Shape == EVA_TraceShape::Box", EditConditionHides))
	FVector BoxHalfExtent = FVector(10.0);
};

// What a window sweeps and what it may hit
USTRUCT(BlueprintType)
struct VA_TRACER_API FVA_TraceSettings
{
	GENERATED_BODY()

	FVA_TraceSettings();

	// The component of a shape that names no component: the owner's first component with this tag. Without a tag, the skeletal mesh the notify
	// state plays on, or for a window opened from code the component passed to OpenWindow, else the owner's first skeletal mesh.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace|Shapes")
	FName SourceComponentTag;

	// What the window sweeps. A sword can use spheres along its blade, a hammer a box at its head and a capsule along its handle, and any weapon
	// its own simple collision. Each hit names the shape that hit.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace|Shapes")
	TArray<FVA_TraceShapeSettings> Shapes;

	// Sweeps per second of motion. A longer frame splits its motion into more sweeps, so a slow frame sweeps the same path as fast frames. In a
	// window from a notify state on a montage, the poses between frames come from the montage, so the sweeps follow the swing's arc.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace|Shapes", meta = (ClampMin = "10", ClampMax = "240"))
	float StepsPerSecond = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace|Collision")
	EVA_TraceQuery Query = EVA_TraceQuery::ObjectTypes;

	// Pawn by default
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace|Collision", meta = (EditCondition = "Query == EVA_TraceQuery::ObjectTypes"))
	TArray<TEnumAsByte<EObjectTypeQuery>> ObjectTypes;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace|Collision", meta = (EditCondition = "Query == EVA_TraceQuery::Channel"))
	TEnumAsByte<ECollisionChannel> Channel = ECC_Pawn;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace|Collision", meta = (EditCondition = "Query == EVA_TraceQuery::Profile"))
	FName Profile;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace|Hits")
	EVA_TraceHitFilter HitFilter = EVA_TraceHitFilter::OncePerActor;

	// Actors of these classes are not hit. The owner and the tracer's ignored actors are not hit either.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace|Hits")
	TArray<TSubclassOf<AActor>> IgnoredClasses;

	// A hit counts only when a line from WallCheckSocket, or from the owner's location, to the hit point meets nothing else on WallCheckChannel,
	// so a swing does not hit through a wall. A hit that fails it can count later in the window.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace|Hits")
	bool bWallCheck = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace|Hits", meta = (EditCondition = "bWallCheck"))
	TEnumAsByte<ECollisionChannel> WallCheckChannel = ECC_Visibility;

	// A socket or bone of the source component
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace|Hits", meta = (EditCondition = "bWallCheck"))
	FName WallCheckSocket;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trace|Network")
	EVA_TraceNetMode NetMode = EVA_TraceNetMode::AuthorityAndLocalPawn;
};

// One hit of a trace window
USTRUCT(BlueprintType)
struct VA_TRACER_API FVA_TraceHit
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Trace")
	FHitResult Hit;

	// The tag of the window that hit
	UPROPERTY(BlueprintReadOnly, Category = "Trace")
	FGameplayTag WindowTag;

	UPROPERTY(BlueprintReadOnly, Category = "Trace")
	int32 WindowId = INDEX_NONE;

	// The index in the window's Shapes of the shape that hit
	UPROPERTY(BlueprintReadOnly, Category = "Trace")
	int32 ShapeIndex = INDEX_NONE;

	// The target provider's id of the target (IVA_TraceTargetProvider). 0 for physics hits.
	UPROPERTY()
	uint32 TargetId = 0;

	// True for the window's first hit
	UPROPERTY(BlueprintReadOnly, Category = "Trace")
	bool bFirstHitOfWindow = false;
};

// Totals of a world's tracer work since it started, for profiling
struct FVA_TracerStats
{
	// Frames in which at least one window swept
	uint64 NumFrames = 0;
	uint64 NumSweeps = 0;
	uint64 NumHits = 0;

	// Game thread time of the per-frame tracer work, waiting for worker threads included
	double GameThreadSeconds = 0.0;
};
