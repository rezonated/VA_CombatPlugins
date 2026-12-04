// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "BoneContainer.h"
#include "BoneIndices.h"

class UAnimMontage;
class USceneComponent;
class USkeletalMesh;
class USkeletalMeshComponent;

// A point the sampler follows: a socket of a component that is the mesh or attached to it, moved by Local
struct FVA_TracePointSource
{
	FTransform Local;
	const USceneComponent* Component = nullptr;
	FName Socket;
};

// Finds where points fixed to a skeletal mesh's bones are at any position of a montage. It reads the pose of the montage's first slot track,
// not the anim graph, so layers, IK and blends the anim graph adds are left out. The tracer corrects the sampled points to the live pose at
// the frames it has, and uses the samples for the path between and after them.
class FVA_TraceAnimSampler
{
public:
	// Finds the bone each point follows on Mesh and its offset from that bone in the current pose. False when Mesh has no skeletal mesh asset.
	// A point whose component does not follow Mesh is not sampled.
	bool Init(const USkeletalMeshComponent& Mesh, TConstArrayView<FVA_TracePointSource> Points);

	// True when Init ran for the mesh asset Mesh has now
	bool IsValidFor(const USkeletalMeshComponent& Mesh) const;

	bool IsSampled(int32 Point) const { return Points.IsValidIndex(Point) && Points[Point].bSampled; }

	// The points in the mesh component's space at Position of the montage. bLockRoot holds the root still, as when the anim instance extracts
	// root motion. False when the montage has no animation there, or an additive one.
	bool Sample(const UAnimMontage& Montage, float Position, bool bLockRoot, TArrayView<FTransform> OutPoints);

private:
	struct FPoint
	{
		// The point relative to its bone, or to the mesh component when it follows no bone
		FTransform Offset;
		FCompactPoseBoneIndex Bone = FCompactPoseBoneIndex(INDEX_NONE);
		bool bSampled = false;
	};

	FBoneContainer BoneContainer;
	TArray<FPoint> Points;
	TArray<FTransform> ComponentSpace;
	TWeakObjectPtr<const USkeletalMesh> MeshAsset;

	// The last sample. A window's first step of a frame is its last step of the frame before.
	TArray<FTransform> CachedPoints;
	TWeakObjectPtr<const UAnimMontage> CachedMontage;
	float CachedPosition = 0.f;
	bool bCachedLockRoot = false;
};
