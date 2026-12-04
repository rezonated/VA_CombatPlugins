// Copyright (c) 2026 Vanan Andreas.

#include "VA_TraceAnimSampler.h"

#include "Animation/AnimationAsset.h"
#include "Animation/AnimationPoseData.h"
#include "Animation/AnimMontage.h"
#include "Animation/AttributesRuntime.h"
#include "BonePose.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

bool FVA_TraceAnimSampler::Init(const USkeletalMeshComponent& Mesh, TConstArrayView<FVA_TracePointSource> InPoints)
{
	const USkeletalMesh* Asset = Mesh.GetSkeletalMeshAsset();
	if (!Asset)
	{
		return false;
	}
	MeshAsset = Asset;
	CachedMontage.Reset();

	const FTransform& MeshWorld = Mesh.GetComponentTransform();
	TArray<int32, TInlineAllocator<16>> MeshBones;
	Points.Reset(InPoints.Num());
	for (const FVA_TracePointSource& Source : InPoints)
	{
		FPoint& Point = Points.AddDefaulted_GetRef();
		int32& MeshBone = MeshBones.Add_GetRef(INDEX_NONE);
		if (!Source.Component)
		{
			continue;
		}

		// A point of the mesh follows its socket's bone. A component attached to the mesh, directly or through other components, follows the
		// bone of the socket it hangs from.
		if (Source.Component == &Mesh)
		{
			MeshBone = Mesh.GetBoneIndex(Mesh.GetSocketBoneName(Source.Socket));
			Point.bSampled = true;
		}
		else
		{
			const USceneComponent* Child = Source.Component;
			while (Child && Child->GetAttachParent() != &Mesh)
			{
				Child = Child->GetAttachParent();
			}
			if (Child)
			{
				MeshBone = Mesh.GetBoneIndex(Mesh.GetSocketBoneName(Child->GetAttachSocketName()));
				Point.bSampled = true;
			}
		}
		if (Point.bSampled)
		{
			const FTransform PointWorld = Source.Local * Source.Component->GetSocketTransform(Source.Socket);
			Point.Offset = PointWorld.GetRelativeTransform(MeshBone != INDEX_NONE ? Mesh.GetBoneTransform(MeshBone) : MeshWorld);
		}
	}

	// The chains from those bones up to the root, sorted, as the bone container needs them
	const FReferenceSkeleton& RefSkeleton = Asset->GetRefSkeleton();
	TArray<FBoneIndexType, TInlineAllocator<64>> RequiredBones;
	for (const int32 Bone : MeshBones)
	{
		for (int32 Index = Bone; Index != INDEX_NONE; Index = RefSkeleton.GetParentIndex(Index))
		{
			RequiredBones.AddUnique(static_cast<FBoneIndexType>(Index));
		}
	}
	if (RequiredBones.IsEmpty())
	{
		RequiredBones.Add(0);
	}
	RequiredBones.Sort();
	BoneContainer.InitializeTo(RequiredBones, UE::Anim::FCurveFilterSettings(UE::Anim::ECurveFilterMode::DisallowAll), *Asset);

	for (int32 Index = 0; Index < Points.Num(); ++Index)
	{
		if (MeshBones[Index] != INDEX_NONE)
		{
			Points[Index].Bone = BoneContainer.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshBones[Index]));
		}
	}
	return true;
}

bool FVA_TraceAnimSampler::IsValidFor(const USkeletalMeshComponent& Mesh) const
{
	return BoneContainer.IsValid() && MeshAsset.Get() == Mesh.GetSkeletalMeshAsset();
}

bool FVA_TraceAnimSampler::Sample(const UAnimMontage& Montage, float Position, bool bLockRoot, TArrayView<FTransform> OutPoints)
{
	if (Montage.SlotAnimTracks.IsEmpty() || OutPoints.Num() < Points.Num())
	{
		return false;
	}

	// The same position again, as a stored float, so exact equality is the test
	if (CachedMontage.Get() == &Montage && CachedPosition == Position && bCachedLockRoot == bLockRoot && CachedPoints.Num() == Points.Num())
	{
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			OutPoints[Index] = CachedPoints[Index];
		}
		return true;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(VA_Tracer_EvaluatePose);
	const FAnimSegment* Segment = Montage.SlotAnimTracks[0].AnimTrack.GetSegmentAtTime(Position);
	float AnimTime = 0.f;
	const UAnimSequenceBase* Animation = Segment ? Segment->GetAnimationData(Position, AnimTime) : nullptr;
	if (!Animation || Animation->IsValidAdditive())
	{
		return false;
	}

	// The pose buffers come from the anim stack and go back to it at the end of this scope
	FMemMark Mark(FMemStack::Get());
	FCompactPose Pose;
	Pose.SetBoneContainer(&BoneContainer);
	Pose.ResetToRefPose();
	FBlendedCurve Curve;
	Curve.InitFrom(BoneContainer);
	UE::Anim::FStackAttributeContainer Attributes;
	FAnimationPoseData PoseData(Pose, Curve, Attributes);
	Animation->GetAnimationPose(PoseData, FAnimExtractContext(static_cast<double>(AnimTime), bLockRoot));

	// Component space, parents before children
	ComponentSpace.SetNum(Pose.GetNumBones(), EAllowShrinking::No);
	for (const FCompactPoseBoneIndex Index : Pose.ForEachBoneIndex())
	{
		const FCompactPoseBoneIndex Parent = BoneContainer.GetParentBoneIndex(Index);
		ComponentSpace[Index.GetInt()] = Parent.IsValid() ? Pose[Index] * ComponentSpace[Parent.GetInt()] : Pose[Index];
	}

	CachedPoints.SetNum(Points.Num(), EAllowShrinking::No);
	for (int32 Index = 0; Index < Points.Num(); ++Index)
	{
		const FPoint& Point = Points[Index];
		OutPoints[Index] = Point.Bone.IsValid() ? Point.Offset * ComponentSpace[Point.Bone.GetInt()] : Point.Offset;
		CachedPoints[Index] = OutPoints[Index];
	}
	CachedMontage = &Montage;
	CachedPosition = Position;
	bCachedLockRoot = bLockRoot;
	return true;
}
