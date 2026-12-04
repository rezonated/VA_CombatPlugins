// Copyright (c) 2026 Vanan Andreas.

#include "VA_TracerSubsystem.h"

#include "Animation/AnimationAsset.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Async/ParallelFor.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "MassExecutor.h"
#include "MassProcessingContext.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "VA_AnimNotifyState_TraceWindow.h"
#include "VA_TraceMass.h"
#include "VA_TracerComponent.h"
#include "VA_TracerLog.h"

DECLARE_STATS_GROUP(TEXT("VA_Tracer"), STATGROUP_VA_Tracer, STATCAT_Advanced);
DECLARE_CYCLE_STAT(TEXT("Tick"), STAT_VA_Tracer_Tick, STATGROUP_VA_Tracer);

namespace VA_TracerPrivate
{
	// ParallelFor by default. In four runs of VA.TracerStress.TracerStress.BackendCost at 10 to 800 open windows it was faster than MassEntity
	// in 14 of 20 cases, and at most 0.103 ms per frame slower in the others.
	TAutoConsoleVariable<int32> CVarBackend(TEXT("VA.Tracer.Backend"), static_cast<int32>(EVA_TraceBackend::ParallelFor),
		TEXT("How the sweeps of all open trace windows run each frame. 0: one after another on the game thread. 1: ParallelFor, the default. 2: "
			 "MassEntity. 3: UWorld async sweeps, whose hits arrive one frame later."));

	TAutoConsoleVariable<int32> CVarParallelMinSweeps(TEXT("VA.Tracer.ParallelMinSweeps"), 64,
		TEXT("Frames with fewer sweeps than this run them on the game thread under the ParallelFor and MassEntity backends, because starting "
			 "worker tasks would cost more than the sweeps."));

	TAutoConsoleVariable<bool> CVarDebug(TEXT("VA.Tracer.Debug"), false, TEXT("Draws the sweeps and hits of trace windows."));

	// Mass runs one parallel task per chunk. A chunk this size holds five jobs, so a few windows already spread over several workers.
	constexpr int32 MassChunkBytes = 1024;

	// A frame sweeps at most this many steps, so a very long frame stays affordable
	constexpr int32 MaxStepsPerFrame = 16;

	// FinishWindowsFromAnimation sweeps at most this many steps per window
	constexpr int32 MaxAnimationSteps = 240;

	// Sweeps for this machine: a server or standalone game always, a client by the settings
	bool ShouldSweepHere(const UWorld& World, const AActor& Owner, EVA_TraceNetMode NetMode)
	{
		if (World.GetNetMode() != NM_Client || NetMode == EVA_TraceNetMode::Everywhere)
		{
			return true;
		}
		if (NetMode == EVA_TraceNetMode::AuthorityOnly)
		{
			return false;
		}

		// The pawn the owner belongs to: the owner, or the first pawn or controller up its owners and attach parents. The depth limit stops an
		// owner and attach parent loop.
		const AActor* Actor = &Owner;
		for (int32 Depth = 0; Actor && Depth < 8; ++Depth)
		{
			if (const APawn* Pawn = Cast<APawn>(Actor))
			{
				return Pawn->IsLocallyControlled();
			}
			if (const AController* Controller = Cast<AController>(Actor))
			{
				return Controller->IsLocalController();
			}
			Actor = Actor->GetOwner() ? Actor->GetOwner() : Actor->GetAttachParentActor();
		}
		return false;
	}

	FCollisionShape MakeShape(const FVA_TraceShapeSettings& Settings)
	{
		switch (Settings.Shape)
		{
			case EVA_TraceShape::Capsule:
				return FCollisionShape::MakeCapsule(Settings.Radius, FMath::Max(Settings.CapsuleHalfHeight, Settings.Radius));
			case EVA_TraceShape::Box:
				return FCollisionShape::MakeBox(Settings.BoxHalfExtent);
			default:
				return FCollisionShape::MakeSphere(Settings.Radius);
		}
	}

	bool IsIgnoredClass(const FVA_TraceSettings& Settings, const AActor& Actor)
	{
		for (const TSubclassOf<AActor>& Class : Settings.IgnoredClasses)
		{
			if (Class && Actor.IsA(Class))
			{
				return true;
			}
		}
		return false;
	}

	bool IsMovedByRootMotion(const UAnimMontage& Montage, const UAnimInstance* AnimInstance)
	{
		return AnimInstance && Montage.HasRootMotion()
			&& (AnimInstance->RootMotionMode == ERootMotionMode::RootMotionFromMontagesOnly
				|| AnimInstance->RootMotionMode == ERootMotionMode::RootMotionFromEverything);
	}

	// A pose between two others. The end turns with the start, so a blade that turns between two frames stays straight.
	FVA_TracePose InterpolatePose(const FVA_TracePose& From, const FVA_TracePose& To, double Alpha)
	{
		const FQuat FromRotation = From.Start.GetRotation();
		const FQuat ToRotation = To.Start.GetRotation();
		const FVector EndLocal =
			FMath::Lerp(FromRotation.UnrotateVector(From.End - From.Start.GetLocation()), ToRotation.UnrotateVector(To.End - To.Start.GetLocation()), Alpha);
		const FQuat Rotation = FQuat::Slerp(FromRotation, ToRotation, Alpha);

		FVA_TracePose Pose;
		Pose.Start = FTransform(Rotation, FMath::Lerp(From.Start.GetLocation(), To.Start.GetLocation(), Alpha));
		Pose.End = Pose.Start.GetLocation() + Rotation.RotateVector(EndLocal);
		return Pose;
	}

	// How far a live pose is from the sampled one, which leaves out what the anim graph adds
	struct FPoseError
	{
		FQuat Rotation = FQuat::Identity;
		FVector Start = FVector::ZeroVector;
		FVector End = FVector::ZeroVector;
	};

	FPoseError GetError(const FVA_TracePose& Live, const FVA_TracePose& Sampled)
	{
		FPoseError Error;
		Error.Rotation = Live.Start.GetRotation() * Sampled.Start.GetRotation().Inverse();
		Error.Start = Live.Start.GetLocation() - Sampled.Start.GetLocation();
		Error.End = Live.End - Sampled.End;
		return Error;
	}

	// A sampled pose moved by the error, blended from one error to the other
	FVA_TracePose CorrectPose(const FVA_TracePose& Sampled, const FPoseError& From, const FPoseError& To, double Alpha)
	{
		FVA_TracePose Pose;
		Pose.Start = FTransform(FQuat::Slerp(From.Rotation, To.Rotation, Alpha) * Sampled.Start.GetRotation(),
			Sampled.Start.GetLocation() + FMath::Lerp(From.Start, To.Start, Alpha));
		Pose.End = Sampled.End + FMath::Lerp(From.End, To.End, Alpha);
		return Pose;
	}

	int32 CountSteps(float Seconds, float StepsPerSecond, int32 MaxSteps)
	{
		// The small margin keeps a frame of exactly one step from rounding up to two
		return Seconds > 0.f ? FMath::Clamp(FMath::CeilToInt32(Seconds * StepsPerSecond - 0.01f), 1, MaxSteps) : 0;
	}
} // namespace VA_TracerPrivate

void UVA_TracerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// The Mass backend uses the world's entity manager. Worlds without one fall back to ParallelFor.
	Collection.InitializeDependency<UMassEntitySubsystem>();
}

void UVA_TracerSubsystem::Deinitialize()
{
	// The entity manager goes away with the world, so the job entities are dropped, not destroyed one by one
	Windows.Reset();
	Providers.Reset();
	JobEntities.Reset();
	EntityManager.Reset();
	Processor = nullptr;

	Super::Deinitialize();
}

bool UVA_TracerSubsystem::IsTickable() const
{
	return !Windows.IsEmpty();
}

TStatId UVA_TracerSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UVA_TracerSubsystem, STATGROUP_Tickables);
}

void UVA_TracerSubsystem::AddShapes(FVA_TraceWindow& Window, int32 SettingsIndex, USceneComponent& Component) const
{
	const FVA_TraceShapeSettings& Settings = Window.Settings.Shapes[SettingsIndex];
	if (Settings.Shape != EVA_TraceShape::Collision)
	{
		FVA_TraceWindowShape& Shape = Window.Shapes.AddDefaulted_GetRef();
		Shape.Component = &Component;
		Shape.StartSocket = Settings.StartSocket;
		Shape.EndSocket = Settings.EndSocket;
		Shape.Shape = VA_TracerPrivate::MakeShape(Settings);
		Shape.SettingsIndex = SettingsIndex;
		Shape.Type = Settings.Shape;
		Shape.NumPoints = static_cast<uint8>(Settings.EndSocket.IsNone() ? 1 : FMath::Clamp(Settings.ExtraPoints + 2, 2, VA_TraceJob::MaxPoints));
		return;
	}

	// The component's simple collision, scaled with it. A rotated element on a component with non-uniform scale keeps its size along its own axes.
	const FVector Scale = Component.GetComponentScale().GetAbs();
	const float MaxScale = static_cast<float>(Scale.GetMax());
	const int32 FirstShape = Window.Shapes.Num();
	auto AddElement = [&Window, &Component, SettingsIndex](FName Bone, const FTransform& Local, const FCollisionShape& CollisionShape, EVA_TraceShape Type)
	{
		FVA_TraceWindowShape& Shape = Window.Shapes.AddDefaulted_GetRef();
		Shape.Component = &Component;
		Shape.StartSocket = Bone;
		Shape.Local = Local;
		Shape.Shape = CollisionShape;
		Shape.SettingsIndex = SettingsIndex;
		Shape.Type = Type;
	};
	auto AddGeometry = [&AddElement, &Scale, MaxScale](const FKAggregateGeom& Geometry, FName Bone)
	{
		for (const FKSphereElem& Element : Geometry.SphereElems)
		{
			AddElement(Bone, FTransform(Element.Center), FCollisionShape::MakeSphere(Element.Radius * MaxScale), EVA_TraceShape::Sphere);
		}
		for (const FKBoxElem& Element : Geometry.BoxElems)
		{
			AddElement(Bone, FTransform(Element.Rotation, Element.Center), FCollisionShape::MakeBox(FVector(Element.X, Element.Y, Element.Z) * 0.5 * Scale),
				EVA_TraceShape::Box);
		}
		for (const FKSphylElem& Element : Geometry.SphylElems)
		{
			AddElement(Bone, FTransform(Element.Rotation, Element.Center),
				FCollisionShape::MakeCapsule(Element.Radius * MaxScale, (Element.Length * 0.5f + Element.Radius) * MaxScale), EVA_TraceShape::Capsule);
		}
		for (const FKTaperedCapsuleElem& Element : Geometry.TaperedCapsuleElems)
		{
			const float Radius = FMath::Max(Element.Radius0, Element.Radius1);
			AddElement(Bone, FTransform(Element.Rotation, Element.Center),
				FCollisionShape::MakeCapsule(Radius * MaxScale, (Element.Length * 0.5f + Radius) * MaxScale), EVA_TraceShape::Capsule);
		}
		for (const FKConvexElem& Element : Geometry.ConvexElems)
		{
			AddElement(Bone, FTransform(Element.ElemBox.GetCenter()) * Element.GetTransform(), FCollisionShape::MakeBox(Element.ElemBox.GetExtent() * Scale),
				EVA_TraceShape::Box);
		}
	};

	if (const USkeletalMeshComponent* SkeletalMesh = Cast<USkeletalMeshComponent>(&Component))
	{
		if (const UPhysicsAsset* PhysicsAsset = SkeletalMesh->GetPhysicsAsset())
		{
			for (const TObjectPtr<USkeletalBodySetup>& Body : PhysicsAsset->SkeletalBodySetups)
			{
				if (Body)
				{
					AddGeometry(Body->AggGeom, Body->BoneName);
				}
			}
		}
	}
	else if (UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(&Component))
	{
		if (const UBodySetup* BodySetup = Primitive->GetBodySetup())
		{
			AddGeometry(BodySetup->AggGeom, NAME_None);
		}
	}

	if (Window.Shapes.Num() == FirstShape)
	{
		UE_LOG(LogVA_Tracer, Warning, TEXT("%s has no spheres, boxes, capsules or convex hulls in its simple collision for shape %d of trace window %s."),
			*Component.GetReadableName(), SettingsIndex, *Window.Tag.ToString());
	}
}

int32 UVA_TracerSubsystem::AddWindow(UVA_TracerComponent& Tracer, const FVA_TraceSettings& Settings, FGameplayTag Tag, USceneComponent* SourceComponent)
{
	AActor* Owner = Tracer.GetOwner();
	const UWorld* World = GetWorld();
	if (!Owner || !World || !VA_TracerPrivate::ShouldSweepHere(*World, *Owner, Settings.NetMode))
	{
		return INDEX_NONE;
	}
	if ((Settings.Query == EVA_TraceQuery::ObjectTypes && Settings.ObjectTypes.IsEmpty())
		|| (Settings.Query == EVA_TraceQuery::Profile && Settings.Profile.IsNone()))
	{
		UE_LOG(LogVA_Tracer, Warning, TEXT("%s: trace window %s has no object types or no profile to sweep for, so it does not open."), *Owner->GetName(),
			*Tag.ToString());
		return INDEX_NONE;
	}

	USceneComponent* Source = SourceComponent;
	if (!Settings.SourceComponentTag.IsNone())
	{
		Source = Owner->FindComponentByTag<USceneComponent>(Settings.SourceComponentTag);
		if (!Source)
		{
			UE_LOG(LogVA_Tracer, Warning, TEXT("%s has no component tagged %s for trace window %s. It uses the owner's skeletal mesh."), *Owner->GetName(),
				*Settings.SourceComponentTag.ToString(), *Tag.ToString());
		}
	}
	if (!Source)
	{
		Source = Owner->FindComponentByClass<USkeletalMeshComponent>();
	}
	if (!Source)
	{
		Source = Owner->GetRootComponent();
	}

	FVA_TraceWindow Window;
	Window.Settings = Settings;
	Window.Tag = Tag;
	for (int32 ShapeIndex = 0; ShapeIndex < Settings.Shapes.Num(); ++ShapeIndex)
	{
		const FName ComponentTag = Settings.Shapes[ShapeIndex].ComponentTag;
		USceneComponent* Component = ComponentTag.IsNone() ? Source : Owner->FindComponentByTag<USceneComponent>(ComponentTag);
		if (Component)
		{
			AddShapes(Window, ShapeIndex, *Component);
		}
		else
		{
			UE_LOG(LogVA_Tracer, Warning, TEXT("%s has no component tagged %s for shape %d of trace window %s."), *Owner->GetName(), *ComponentTag.ToString(),
				ShapeIndex, *Tag.ToString());
		}
	}
	if (Window.Shapes.IsEmpty())
	{
		UE_LOG(LogVA_Tracer, Warning, TEXT("%s: trace window %s has no shapes to sweep, so it does not open."), *Owner->GetName(), *Tag.ToString());
		return INDEX_NONE;
	}

	for (const TEnumAsByte<EObjectTypeQuery>& ObjectType : Settings.ObjectTypes)
	{
		Window.ObjectParams.AddObjectTypesToQuery(UEngineTypes::ConvertToCollisionChannel(ObjectType));
	}
	BuildQueryParams(Window, Tracer);
	Window.Tracer = &Tracer;
	Window.Source = Source;
	Window.Id = NextWindowId++;
	const int32 Id = Window.Id;
	Windows.Add(MoveTemp(Window));
	return Id;
}

int32 UVA_TracerSubsystem::OpenWindow(UVA_TracerComponent& Tracer, const FVA_TraceSettings& Settings, FGameplayTag Tag, USceneComponent* SourceComponent)
{
	const int32 Id = AddWindow(Tracer, Settings, Tag, SourceComponent);
	if (Id != INDEX_NONE)
	{
		UVA_TracerComponent::OnAnyWindowOpened.Broadcast(Tracer, Id, Tag);
	}
	return Id;
}

int32 UVA_TracerSubsystem::FindWindowIndex(const UVA_TracerComponent& Tracer, int32 WindowId) const
{
	return Windows.IndexOfByPredicate([&Tracer, WindowId](const FVA_TraceWindow& Window) { return Window.Id == WindowId && Window.Tracer == &Tracer; });
}

void UVA_TracerSubsystem::CloseWindow(const UVA_TracerComponent& Tracer, int32 WindowId)
{
	const int32 Index = FindWindowIndex(Tracer, WindowId);
	if (Index != INDEX_NONE && !Windows[Index].bAwaitingNotify)
	{
		Windows[Index].bClosing = true;
	}
}

void UVA_TracerSubsystem::CloseAllWindows(const UVA_TracerComponent& Tracer)
{
	for (FVA_TraceWindow& Window : Windows)
	{
		if (Window.Tracer == &Tracer && !Window.bAwaitingNotify)
		{
			Window.bClosing = true;
		}
	}
}

void UVA_TracerSubsystem::DiscardWindows(const UVA_TracerComponent& Tracer)
{
	for (FVA_TraceWindow& Window : Windows)
	{
		if (Window.Tracer == &Tracer)
		{
			Window.bDiscarded = true;
		}
	}
}

int32 UVA_TracerSubsystem::OpenNotifyWindow(UVA_TracerComponent& Tracer, const UVA_AnimNotifyState_TraceWindow& NotifyState, USkeletalMeshComponent& Mesh,
	const UAnimSequenceBase* Animation, const FAnimNotifyEvent* Notify)
{
	int32 InstanceId = INDEX_NONE;
	const UAnimMontage* Montage = Cast<UAnimMontage>(Animation);
	UAnimInstance* AnimInstance = Mesh.GetAnimInstance();
	if (Montage && AnimInstance)
	{
		if (const FAnimMontageInstance* Instance = AnimInstance->GetActiveInstanceForMontage(Montage))
		{
			InstanceId = Instance->GetInstanceID();
		}
	}

	// A window FinishWindowsFromAnimation swept ahead for this montage instance goes on as the live window, so it keeps its hits
	const int32 Waiting = InstanceId == INDEX_NONE
							? INDEX_NONE
							: Windows.IndexOfByPredicate(
								  [&](const FVA_TraceWindow& Window)
								  {
									  return Window.bAwaitingNotify && Window.MontageInstanceId == InstanceId && Window.NotifyState == &NotifyState
										  && Window.NotifyMesh == &Mesh && Window.Tracer == &Tracer;
								  });
	if (Waiting != INDEX_NONE)
	{
		FVA_TraceWindow& Window = Windows[Waiting];
		Window.bAwaitingNotify = false;
		Window.bAnchored = false;
		for (FVA_TraceWindowShape& Shape : Window.Shapes)
		{
			Shape.bAnchored = false;
		}
		const int32 Id = Window.Id;
		UVA_TracerComponent::OnAnyWindowOpened.Broadcast(Tracer, Id, Window.Tag);
		return Id;
	}

	const int32 Id = AddWindow(Tracer, NotifyState.Settings, NotifyState.WindowTag, &Mesh);
	if (Id != INDEX_NONE)
	{
		FVA_TraceWindow& Window = Windows.Last();
		Window.NotifyState = &NotifyState;
		Window.NotifyMesh = &Mesh;
		Window.MontageInstanceId = InstanceId;
		if (Montage && Notify)
		{
			Window.StartTime = Notify->GetTriggerTime();
			Window.EndTime = Notify->GetEndTriggerTime();
		}
		UVA_TracerComponent::OnAnyWindowOpened.Broadcast(Tracer, Id, NotifyState.WindowTag);
	}
	return Id;
}

void UVA_TracerSubsystem::CloseNotifyWindow(
	const UVA_TracerComponent& Tracer, const UVA_AnimNotifyState_TraceWindow& NotifyState, const USkeletalMeshComponent& Mesh)
{
	// The oldest one, when a restarted montage has the notify state open twice
	for (FVA_TraceWindow& Window : Windows)
	{
		if (!Window.bClosing && !Window.bAwaitingNotify && Window.NotifyState == &NotifyState && Window.NotifyMesh == &Mesh && Window.Tracer == &Tracer)
		{
			Window.bClosing = true;
			return;
		}
	}
}

const FVA_TraceWindow* UVA_TracerSubsystem::FindOpenWindow(const UVA_TracerComponent& Tracer, int32 WindowId) const
{
	const int32 Index = FindWindowIndex(Tracer, WindowId);
	return Index != INDEX_NONE && !Windows[Index].bAwaitingNotify && !Windows[Index].bDiscarded ? &Windows[Index] : nullptr;
}

void UVA_TracerSubsystem::BuildQueryParams(FVA_TraceWindow& Window, const UVA_TracerComponent& Tracer) const
{
	Window.QueryParams = FCollisionQueryParams(SCENE_QUERY_STAT(VA_Tracer), false);

	// A cluster union's own component is hit, so a worker thread reads no sub-component data the game thread owns
	Window.QueryParams.bTraceIntoSubComponents = false;

	// The owner, the actors attached to it and the actors it is attached to, so a weapon actor and the character holding it do not hit each other
	if (const AActor* Owner = Tracer.GetOwner())
	{
		Window.QueryParams.AddIgnoredActor(Owner);
		TArray<AActor*> Attached;
		Owner->GetAttachedActors(Attached, true, true);
		Window.QueryParams.AddIgnoredActors(Attached);
		for (const AActor* Parent = Owner->GetAttachParentActor(); Parent; Parent = Parent->GetAttachParentActor())
		{
			Window.QueryParams.AddIgnoredActor(Parent);
		}
	}
	for (const AActor* Actor : Tracer.GetIgnoredActors())
	{
		if (Actor)
		{
			Window.QueryParams.AddIgnoredActor(Actor);
		}
	}
}

void UVA_TracerSubsystem::RefreshQueryParams(const UVA_TracerComponent& Tracer)
{
	for (FVA_TraceWindow& Window : Windows)
	{
		if (Window.Tracer == &Tracer)
		{
			BuildQueryParams(Window, Tracer);
		}
	}
}

bool UVA_TracerSubsystem::GetLivePose(
	const FVA_TraceWindow& Window, const FVA_TraceWindowShape& Shape, const UVA_TracerComponent& Tracer, FVA_TracePose& OutPose, bool& bOutCustom) const
{
	USceneComponent* Component = Shape.Component.Get();
	FTransform Start;
	FVector End = FVector::ZeroVector;
	bOutCustom = Tracer.QueryTracePoints(Window.Tag, Shape.SettingsIndex, Component, Start, End);
	if (!bOutCustom)
	{
		if (!Component)
		{
			return false;
		}
		Start = Component->GetSocketTransform(Shape.StartSocket);
		if (Shape.NumPoints > 1)
		{
			End = Component->GetSocketLocation(Shape.EndSocket);
		}
	}
	OutPose.Start = Shape.Local * Start;
	OutPose.End = Shape.NumPoints > 1 ? End : OutPose.Start.GetLocation();
	return true;
}

FAnimMontageInstance* UVA_TracerSubsystem::FindMontageInstance(const FVA_TraceWindow& Window) const
{
	const USkeletalMeshComponent* Mesh = Window.NotifyMesh.Get();
	UAnimInstance* AnimInstance = Mesh && Window.MontageInstanceId != INDEX_NONE ? Mesh->GetAnimInstance() : nullptr;
	FAnimMontageInstance* Instance = AnimInstance ? AnimInstance->GetMontageInstanceForID(Window.MontageInstanceId) : nullptr;
	return Instance && Instance->Montage && Instance->IsActive() ? Instance : nullptr;
}

bool UVA_TracerSubsystem::PrepareSampler(FVA_TraceWindow& Window) const
{
	const USkeletalMeshComponent* Mesh = Window.NotifyMesh.Get();
	if (Window.bNoSampler || !Mesh)
	{
		return false;
	}
	if (Window.Sampler && Window.Sampler->IsValidFor(*Mesh))
	{
		return true;
	}

	TArray<FVA_TracePointSource, TInlineAllocator<8>> Points;
	for (FVA_TraceWindowShape& Shape : Window.Shapes)
	{
		Shape.StartPoint = Points.Num();
		Points.Add({Shape.Local, Shape.Component.Get(), Shape.StartSocket});
		Shape.EndPoint = INDEX_NONE;
		if (Shape.NumPoints > 1)
		{
			Shape.EndPoint = Points.Num();
			Points.Add({FTransform::Identity, Shape.Component.Get(), Shape.EndSocket});
		}
	}
	if (!Window.Sampler)
	{
		Window.Sampler = MakeUnique<FVA_TraceAnimSampler>();
	}
	if (!Window.Sampler->Init(*Mesh, Points))
	{
		Window.Sampler.Reset();
		Window.bNoSampler = true;
		return false;
	}
	return true;
}

bool UVA_TracerSubsystem::SampleShapes(
	FVA_TraceWindow& Window, const UAnimMontage& Montage, TConstArrayView<float> Times, TConstArrayView<FTransform> MeshWorlds)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VA_Tracer_SampleShapes);
	FVA_TraceAnimSampler& Sampler = *Window.Sampler;
	const UAnimInstance* AnimInstance = Window.NotifyMesh.IsValid() ? Window.NotifyMesh->GetAnimInstance() : nullptr;
	const bool bLockRoot = AnimInstance && AnimInstance->RootMotionMode != ERootMotionMode::NoRootMotionExtraction;
	const int32 NumShapes = Window.Shapes.Num();

	int32 NumPoints = 0;
	SampledShapes.SetNum(NumShapes, EAllowShrinking::No);
	for (int32 ShapeIndex = 0; ShapeIndex < NumShapes; ++ShapeIndex)
	{
		const FVA_TraceWindowShape& Shape = Window.Shapes[ShapeIndex];
		SampledShapes[ShapeIndex] = Sampler.IsSampled(Shape.StartPoint) && (Shape.NumPoints == 1 || Sampler.IsSampled(Shape.EndPoint));
		NumPoints = FMath::Max(NumPoints, FMath::Max(Shape.StartPoint, Shape.EndPoint) + 1);
	}
	SampledPoints.SetNum(NumPoints, EAllowShrinking::No);
	SampledPoses.SetNum(Times.Num() * NumShapes, EAllowShrinking::No);

	for (int32 Step = 0; Step < Times.Num(); ++Step)
	{
		if (!Sampler.Sample(Montage, Times[Step], bLockRoot, SampledPoints))
		{
			return false;
		}
		for (int32 ShapeIndex = 0; ShapeIndex < NumShapes; ++ShapeIndex)
		{
			if (!SampledShapes[ShapeIndex])
			{
				continue;
			}
			const FVA_TraceWindowShape& Shape = Window.Shapes[ShapeIndex];
			FVA_TracePose& Pose = SampledPoses[Step * NumShapes + ShapeIndex];
			Pose.Start = SampledPoints[Shape.StartPoint] * MeshWorlds[Step];
			Pose.End = Shape.NumPoints > 1 ? MeshWorlds[Step].TransformPosition(SampledPoints[Shape.EndPoint].GetLocation()) : Pose.Start.GetLocation();
		}
	}
	return true;
}

FVA_TraceJob UVA_TracerSubsystem::MakeJob(const FVA_TraceWindow& Window, const FVA_TraceWindowShape& Shape, const FVA_TracePose& From, const FVA_TracePose& To,
	bool bFirstSweep, double PoseTime) const
{
	FVA_TraceJob Job;
	Job.Rotation = To.Start.GetRotation();
	Job.PreviousStart = From.Start.GetLocation();
	Job.PreviousEnd = From.End;
	Job.CurrentStart = To.Start.GetLocation();
	Job.CurrentEnd = To.End;
	Job.QueryParams = &Window.QueryParams;
	Job.ObjectParams = &Window.ObjectParams;
	Job.Shape = Shape.Shape;
	Job.Profile = Window.Settings.Profile;
	Job.Channel = Window.Settings.Channel;
	Job.Query = Window.Settings.Query;
	Job.ShapeType = Shape.Type;
	Job.NumPoints = Shape.NumPoints;
	Job.bFirstSweep = bFirstSweep;
	Job.PoseTime = PoseTime;
	return Job;
}

void UVA_TracerSubsystem::AddJob(int32 WindowIndex, int32 ShapeIndex, const FVA_TracePose& From, const FVA_TracePose& To, bool bFirstSweep, double PoseTime)
{
	const FVA_TraceWindow& Window = Windows[WindowIndex];
	FVA_TraceJob& Job = Jobs.Add_GetRef(MakeJob(Window, Window.Shapes[ShapeIndex], From, To, bFirstSweep, PoseTime));
	Job.ResultIndex = Jobs.Num() - 1;
	JobSources.Add({WindowIndex, ShapeIndex});
	NumFrameSweeps += VA_TraceJob::CountSweeps(Job);
}

void UVA_TracerSubsystem::BuildJobs(float DeltaTime)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VA_Tracer_BuildJobs);
	Jobs.Reset();
	JobSources.Reset();
	NumFrameSweeps = 0;

	for (int32 WindowIndex = 0; WindowIndex < Windows.Num(); ++WindowIndex)
	{
		FVA_TraceWindow& Window = Windows[WindowIndex];
		const UVA_TracerComponent* Tracer = Window.Tracer.Get();
		if (!Tracer || Window.bDiscarded || Window.bAwaitingNotify || Window.bFinalSweepDone)
		{
			continue;
		}
		Window.bFinalSweepDone = Window.bClosing;
		BuildWindowJobs(WindowIndex, *Tracer, DeltaTime);
	}

	// The result arrays keep their memory from frame to frame
	if (JobResults.Num() < Jobs.Num())
	{
		JobResults.SetNum(Jobs.Num());
	}
	for (int32 JobIndex = 0; JobIndex < Jobs.Num(); ++JobIndex)
	{
		JobResults[JobIndex].Reset();
	}
}

void UVA_TracerSubsystem::BuildWindowJobs(int32 WindowIndex, const UVA_TracerComponent& Tracer, float DeltaTime)
{
	FVA_TraceWindow& Window = Windows[WindowIndex];
	const int32 NumShapes = Window.Shapes.Num();

	// Where each shape is now
	LivePoses.SetNum(NumShapes, EAllowShrinking::No);
	LiveValid.SetNum(NumShapes, EAllowShrinking::No);
	LiveCustom.SetNum(NumShapes, EAllowShrinking::No);
	for (int32 ShapeIndex = 0; ShapeIndex < NumShapes; ++ShapeIndex)
	{
		bool bCustom = false;
		LiveValid[ShapeIndex] = GetLivePose(Window, Window.Shapes[ShapeIndex], Tracer, LivePoses[ShapeIndex], bCustom);
		LiveCustom[ShapeIndex] = bCustom;
	}

	// A notify window on a montage takes its poses between frames from the montage, while the montage plays forward without a jump
	const FAnimMontageInstance* Instance = FindMontageInstance(Window);
	const UAnimMontage* Montage = Instance ? Instance->Montage.Get() : nullptr;
	const float Rate = Montage ? Instance->GetPlayRate() * Montage->RateScale : 0.f;
	const float Now = Instance ? Instance->GetPosition() : 0.f;
	const USkeletalMeshComponent* Mesh = Window.NotifyMesh.Get();
	const FTransform MeshNow = Mesh ? Mesh->GetComponentTransform() : FTransform::Identity;
	bool bSample = Montage && Rate > 0.f && PrepareSampler(Window);

	float BeginTime = Now;
	float TargetTime = Now;
	const bool bKnownTimes = Window.EndTime >= Window.StartTime;
	if (bSample)
	{
		if (Window.bAnchored)
		{
			BeginTime = Window.LastTime;
			bSample = Now >= BeginTime && Now - BeginTime <= Rate * DeltaTime * 2.f + UE_KINDA_SMALL_NUMBER;
		}
		else if (bKnownTimes)
		{
			// A window opens on the first frame after its notify state's start. It sweeps from the start, at most one frame back.
			BeginTime = FMath::Clamp(Window.StartTime, Now - Rate * DeltaTime, Now);
		}

		// A closing window stops at its notify state's end, not at the frame after it
		if (Window.bClosing && bKnownTimes && Window.EndTime > BeginTime && Window.EndTime < Now)
		{
			TargetTime = Window.EndTime;
		}
	}

	// One step per 1 / StepsPerSecond of motion. A shape that has not swept yet first sweeps along itself.
	const float StepSeconds = bSample ? (TargetTime - BeginTime) / Rate : (Window.bAnchored ? DeltaTime : 0.f);
	int32 NumSteps = VA_TracerPrivate::CountSteps(StepSeconds, Window.Settings.StepsPerSecond, VA_TracerPrivate::MaxStepsPerFrame);

	// The mesh transform at each step: between the last frame's and this frame's, or moved back by root motion before the window's first frame
	const bool bMoveRoot = Montage && VA_TracerPrivate::IsMovedByRootMotion(*Montage, Mesh ? Mesh->GetAnimInstance() : nullptr);
	const bool bExtraNow = bSample && TargetTime != Now;
	if (bSample)
	{
		StepTimes.SetNum(NumSteps + (bExtraNow ? 2 : 1), EAllowShrinking::No);
		StepMeshWorlds.SetNum(StepTimes.Num(), EAllowShrinking::No);
		for (int32 Step = 0; Step < StepTimes.Num(); ++Step)
		{
			const float Time = Step > NumSteps ? Now : (NumSteps > 0 ? FMath::Lerp(BeginTime, TargetTime, static_cast<float>(Step) / NumSteps) : BeginTime);
			StepTimes[Step] = Time;
			if (Window.bAnchored && Now > Window.LastTime)
			{
				StepMeshWorlds[Step].Blend(Window.LastMeshWorld, MeshNow, (Time - Window.LastTime) / (Now - Window.LastTime));
			}
			else
			{
				StepMeshWorlds[Step] = bMoveRoot ? Montage->ExtractRootMotionFromTrackRange(Now, Time, FAnimExtractContext()) * MeshNow : MeshNow;
			}
		}
		bSample = SampleShapes(Window, *Montage, StepTimes, StepMeshWorlds);
	}
	if (!bSample && !Window.bAnchored)
	{
		NumSteps = 0;
	}

	// The shapes' poses at each step. A sampled pose is corrected to the live pose at the frames, so what the anim graph adds stays in.
	StepPoses.SetNum((NumSteps + 1) * NumShapes, EAllowShrinking::No);
	const int32 NowSample = bExtraNow ? NumSteps + 1 : NumSteps;
	for (int32 ShapeIndex = 0; ShapeIndex < NumShapes; ++ShapeIndex)
	{
		if (!LiveValid[ShapeIndex])
		{
			continue;
		}
		const FVA_TraceWindowShape& Shape = Window.Shapes[ShapeIndex];
		const FVA_TracePose& Live = LivePoses[ShapeIndex];
		if (bSample && SampledShapes[ShapeIndex] && !LiveCustom[ShapeIndex])
		{
			const VA_TracerPrivate::FPoseError ErrorNow = VA_TracerPrivate::GetError(Live, SampledPoses[NowSample * NumShapes + ShapeIndex]);
			const VA_TracerPrivate::FPoseError ErrorBegin = Shape.bAnchored ? VA_TracerPrivate::GetError(Shape.Last, SampledPoses[ShapeIndex]) : ErrorNow;
			for (int32 Step = 0; Step <= NumSteps; ++Step)
			{
				const double Alpha = NumSteps > 0 ? static_cast<double>(Step) / NumSteps : 1.0;
				StepPoses[Step * NumShapes + ShapeIndex] =
					VA_TracerPrivate::CorrectPose(SampledPoses[Step * NumShapes + ShapeIndex], ErrorBegin, ErrorNow, Alpha);
			}
		}
		else
		{
			const FVA_TracePose& From = Shape.bAnchored ? Shape.Last : Live;
			for (int32 Step = 0; Step <= NumSteps; ++Step)
			{
				StepPoses[Step * NumShapes + ShapeIndex] =
					VA_TracerPrivate::InterpolatePose(From, Live, NumSteps > 0 ? static_cast<double>(Step) / NumSteps : 1.0);
			}
		}
	}

	// The world time of each step's poses: a sampled step's montage time, or an even split of the frame back from now
	const double WorldNow = GetWorld()->GetTimeSeconds();
	auto PoseTime = [&](int32 Step)
	{
		return bSample ? WorldNow + (StepTimes[Step] - Now) / Rate : WorldNow - StepSeconds * (NumSteps > 0 ? 1.0 - static_cast<double>(Step) / NumSteps : 0.0);
	};

	// First sweeps, then the steps in time order
	for (int32 ShapeIndex = 0; ShapeIndex < NumShapes; ++ShapeIndex)
	{
		if (LiveValid[ShapeIndex] && !Window.Shapes[ShapeIndex].bAnchored)
		{
			// Without sampled poses the first sweep is at the live pose
			const bool bSampled = bSample && SampledShapes[ShapeIndex] && !LiveCustom[ShapeIndex];
			AddJob(WindowIndex, ShapeIndex, StepPoses[ShapeIndex], StepPoses[ShapeIndex], true, bSampled ? PoseTime(0) : WorldNow);
		}
	}
	for (int32 Step = 1; Step <= NumSteps; ++Step)
	{
		for (int32 ShapeIndex = 0; ShapeIndex < NumShapes; ++ShapeIndex)
		{
			// A shape that has not swept yet moves only along sampled poses. Without them it starts where it is now.
			const bool bMoves = Window.Shapes[ShapeIndex].bAnchored || (bSample && SampledShapes[ShapeIndex] && !LiveCustom[ShapeIndex]);
			if (LiveValid[ShapeIndex] && bMoves)
			{
				AddJob(
					WindowIndex, ShapeIndex, StepPoses[(Step - 1) * NumShapes + ShapeIndex], StepPoses[Step * NumShapes + ShapeIndex], false, PoseTime(Step));
			}
		}
	}

	for (int32 ShapeIndex = 0; ShapeIndex < NumShapes; ++ShapeIndex)
	{
		if (LiveValid[ShapeIndex])
		{
			Window.Shapes[ShapeIndex].Last = StepPoses[NumSteps * NumShapes + ShapeIndex];
			Window.Shapes[ShapeIndex].bAnchored = true;
		}
	}
	Window.LastTime = bSample ? TargetTime : Now;
	Window.LastMeshWorld = bSample ? StepMeshWorlds[NumSteps] : MeshNow;
	Window.bAnchored = true;
}

void UVA_TracerSubsystem::SweepOnGameThread()
{
	const UWorld& World = *GetWorld();
	for (int32 JobIndex = 0; JobIndex < Jobs.Num(); ++JobIndex)
	{
		VA_TraceJob::Execute(World, Jobs[JobIndex], JobResults[JobIndex]);
	}
}

void UVA_TracerSubsystem::SweepParallel()
{
	const UWorld& World = *GetWorld();

	// Sweeps vary in cost with what they hit, so the workers take jobs one at a time
	ParallelFor(
		TEXT("VA_Tracer"), Jobs.Num(), 1, [this, &World](int32 JobIndex) { VA_TraceJob::Execute(World, Jobs[JobIndex], JobResults[JobIndex]); },
		EParallelForFlags::Unbalanced);
}

bool UVA_TracerSubsystem::SweepWithMass(float DeltaTime)
{
	if (!EntityManager.IsValid())
	{
		UMassEntitySubsystem* MassSubsystem = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
		if (!MassSubsystem)
		{
			return false;
		}
		EntityManager = MassSubsystem->GetMutableEntityManager().AsShared();

		FMassArchetypeCreationParams ArchetypeParams;
		ArchetypeParams.ChunkMemorySize = VA_TracerPrivate::MassChunkBytes;
		ArchetypeParams.DebugName = TEXT("VA_TraceJob");
		const UScriptStruct* const Fragments[] = {FVA_TraceJobFragment::StaticStruct()};
		Archetype = EntityManager->CreateArchetype(MakeArrayView(Fragments), ArchetypeParams);

		Processor = NewObject<UVA_TraceProcessor>(this);
		Processor->CallInitialize(this, EntityManager.ToSharedRef());
	}
	if (EntityManager->IsProcessing())
	{
		return false;
	}

	// The pool grows to the most jobs a frame has had. Entities the frame does not need keep an older frame stamp, so the processor skips them.
	while (JobEntities.Num() < Jobs.Num())
	{
		JobEntities.Add(EntityManager->CreateEntity(Archetype));
	}
	++MassFrame;
	for (int32 JobIndex = 0; JobIndex < Jobs.Num(); ++JobIndex)
	{
		FVA_TraceJobFragment& Fragment = EntityManager->GetFragmentDataChecked<FVA_TraceJobFragment>(JobEntities[JobIndex]);
		Fragment.Job = Jobs[JobIndex];
		Fragment.Frame = MassFrame;
	}

	Processor->SweepWorld = GetWorld();
	Processor->Results = &JobResults;
	Processor->Frame = MassFrame;
	UE::Mass::FProcessingContext ProcessingContext(EntityManager.ToSharedRef(), DeltaTime, false);
	UMassProcessor* const Processors[] = {Processor.Get()};
	UE::Mass::Executor::RunProcessorsView(MakeArrayView(Processors), ProcessingContext);
	Processor->Results = nullptr;
	return true;
}

void UVA_TracerSubsystem::SendAsyncSweeps()
{
	UWorld& World = *GetWorld();
	for (int32 JobIndex = 0; JobIndex < Jobs.Num(); ++JobIndex)
	{
		const FVA_TraceJob& Job = Jobs[JobIndex];
		const FJobSource& Source = JobSources[JobIndex];
		TArray<FVA_TracePendingSweep>& Pending = Windows[Source.Window].PendingAsync;
		VA_TraceJob::ForEachSweep(Job,
			[&World, &Job, &Pending, &Source](const FVector& Start, const FVector& End, const FQuat& Rotation)
			{
				FVA_TracePendingSweep& Sweep = Pending.AddDefaulted_GetRef();
				Sweep.Shape = Source.Shape;
				switch (Job.Query)
				{
					case EVA_TraceQuery::ObjectTypes:
						Sweep.Handle =
							World.AsyncSweepByObjectType(EAsyncTraceType::Multi, Start, End, Rotation, *Job.ObjectParams, Job.Shape, *Job.QueryParams);
						break;
					case EVA_TraceQuery::Channel:
						Sweep.Handle = World.AsyncSweepByChannel(EAsyncTraceType::Multi, Start, End, Rotation, Job.Channel, Job.Shape, *Job.QueryParams);
						break;
					case EVA_TraceQuery::Profile:
						Sweep.Handle = World.AsyncSweepByProfile(EAsyncTraceType::Multi, Start, End, Rotation, Job.Profile, Job.Shape, *Job.QueryParams);
						break;
				}
			});
	}
	bAsyncPending = !Jobs.IsEmpty();
}

void UVA_TracerSubsystem::ReadAsyncSweeps(TArray<FPendingHit>& OutHits)
{
	bAsyncPending = false;
	UWorld& World = *GetWorld();
	FTraceDatum Datum;
	for (int32 WindowIndex = 0; WindowIndex < Windows.Num(); ++WindowIndex)
	{
		// Results exist only on the frame after the request, so a frame without a tick loses them
		for (const FVA_TracePendingSweep& Sweep : Windows[WindowIndex].PendingAsync)
		{
			if (World.QueryTraceData(Sweep.Handle, Datum))
			{
				ResolveHits(WindowIndex, Sweep.Shape, Datum.OutHits, OutHits);
			}
		}
		Windows[WindowIndex].PendingAsync.Reset();
	}
}

bool UVA_TracerSubsystem::IsBehindWall(const FVA_TraceWindow& Window, const AActor& Owner, const FHitResult& Hit) const
{
	const USceneComponent* Source = Window.Source.Get();
	const FVector Origin =
		Source && !Window.Settings.WallCheckSocket.IsNone() ? Source->GetSocketLocation(Window.Settings.WallCheckSocket) : Owner.GetActorLocation();

	// The window's own ignored actors, and the actor that was hit
	FCollisionQueryParams Params = Window.QueryParams;
	Params.AddIgnoredActor(Hit.GetActor());
	return GetWorld()->LineTraceTestByChannel(Origin, Hit.ImpactPoint, Window.Settings.WallCheckChannel, Params);
}

void UVA_TracerSubsystem::ResolveHits(int32 WindowIndex, int32 ShapeIndex, TConstArrayView<FHitResult> SweepHits, TArray<FPendingHit>& OutHits)
{
	if (!Windows[WindowIndex].Shapes.IsValidIndex(ShapeIndex))
	{
		return;
	}
	const int32 SettingsIndex = Windows[WindowIndex].Shapes[ShapeIndex].SettingsIndex;
	for (const FHitResult& Hit : SweepHits)
	{
		// A physics hit needs its component
		if (Hit.GetComponent())
		{
			ResolveHit(WindowIndex, SettingsIndex, Hit, 0, OutHits);
		}
	}
}

void UVA_TracerSubsystem::ResolveHit(int32 WindowIndex, int32 SettingsIndex, const FHitResult& Hit, uint32 TargetId, TArray<FPendingHit>& OutHits)
{
	FVA_TraceWindow& Window = Windows[WindowIndex];
	const UVA_TracerComponent* Tracer = Window.Tracer.Get();
	const AActor* Owner = Tracer ? Tracer->GetOwner() : nullptr;
	AActor* HitActor = Hit.GetActor();
	UPrimitiveComponent* HitComponent = Hit.GetComponent();
	if (!Owner || !HitActor || !Window.Settings.Shapes.IsValidIndex(SettingsIndex))
	{
		return;
	}

	// A provider hit without a component counts once per actor and target under either filter
	const bool bByComponent = Window.Settings.HitFilter == EVA_TraceHitFilter::OncePerComponent && HitComponent;
	const FVA_TraceHitKey Key{bByComponent ? FObjectKey(HitComponent) : FObjectKey(HitActor), TargetId};
	if (Window.HitKeys.Contains(Key) || VA_TracerPrivate::IsIgnoredClass(Window.Settings, *HitActor)
		|| (Window.Settings.bWallCheck && IsBehindWall(Window, *Owner, Hit)))
	{
		return;
	}

	Window.HitKeys.Add(Key);
	FVA_TraceHit& TraceHit = Window.Hits.AddDefaulted_GetRef();
	TraceHit.Hit = Hit;
	TraceHit.WindowTag = Window.Tag;
	TraceHit.WindowId = Window.Id;
	TraceHit.ShapeIndex = SettingsIndex;
	TraceHit.TargetId = TargetId;
	TraceHit.bFirstHitOfWindow = Window.Hits.Num() == 1;
	OutHits.Add({Window.Tracer, TraceHit});
	++Stats.NumHits;
}

void UVA_TracerSubsystem::FindProviderHits(TConstArrayView<FVA_TraceJob> Sweeps, TConstArrayView<FJobSource> Sources, TArray<FPendingHit>& OutHits)
{
	if (Providers.IsEmpty())
	{
		return;
	}
	TRACE_CPUPROFILER_EVENT_SCOPE(VA_Tracer_FindProviderHits);

	Queries.Reset();
	for (int32 JobIndex = 0; JobIndex < Sweeps.Num(); ++JobIndex)
	{
		const FVA_TraceJob& Job = Sweeps[JobIndex];
		const FVA_TraceWindow& Window = Windows[Sources[JobIndex].Window];
		const UVA_TracerComponent* Tracer = Window.Tracer.Get();
		const AActor* Owner = Tracer ? Tracer->GetOwner() : nullptr;
		const int32 SettingsIndex = Window.Shapes[Sources[JobIndex].Shape].SettingsIndex;
		VA_TraceJob::ForEachSweep(Job,
			[&](const FVector& Start, const FVector& End, const FQuat& Rotation)
			{
				FVA_TraceTargetQuery& Query = Queries.AddDefaulted_GetRef();
				Query.Owner = Owner;
				Query.Shape = Job.Shape;
				Query.Rotation = Rotation;
				Query.Start = Start;
				Query.End = End;
				Query.PoseTime = Job.PoseTime;
				Query.WindowId = Window.Id;
				Query.ShapeIndex = SettingsIndex;
			});
	}

	// By index, so a provider that unregisters during FindTargets does not break the loop
	ProviderHits.Reset();
	for (int32 ProviderIndex = 0; ProviderIndex < Providers.Num(); ++ProviderIndex)
	{
		Providers[ProviderIndex]->FindTargets(Queries, ProviderHits);
	}

	// The windows of a frame's hits are usually the same few, so the last one found is tried first
	int32 WindowIndex = INDEX_NONE;
	for (const FVA_TraceHit& Hit : ProviderHits)
	{
		if (!Windows.IsValidIndex(WindowIndex) || Windows[WindowIndex].Id != Hit.WindowId)
		{
			WindowIndex = Windows.IndexOfByPredicate([&Hit](const FVA_TraceWindow& Window) { return Window.Id == Hit.WindowId; });
		}
		if (WindowIndex != INDEX_NONE)
		{
			ResolveHit(WindowIndex, Hit.ShapeIndex, Hit.Hit, Hit.TargetId, OutHits);
		}
	}
}

void UVA_TracerSubsystem::RemoveClosedWindows(TArray<FClosedWindow>& OutClosed)
{
	TArray<int32, TInlineAllocator<8>> Removed;
	for (int32 WindowIndex = 0; WindowIndex < Windows.Num(); ++WindowIndex)
	{
		FVA_TraceWindow& Window = Windows[WindowIndex];
		bool bRemove = !Window.Tracer.IsValid() || Window.bDiscarded;
		const bool bClosed = !bRemove && Window.bFinalSweepDone && Window.PendingAsync.IsEmpty();
		if (!bRemove && Window.bAwaitingNotify)
		{
			// A window swept ahead waits while its montage instance plays
			bRemove = !FindMontageInstance(Window);
		}
		if (!bRemove && !bClosed)
		{
			continue;
		}

		if (bClosed)
		{
			FClosedWindow& Closed = OutClosed.AddDefaulted_GetRef();
			Closed.Tracer = Window.Tracer;
			Closed.Hits = MoveTemp(Window.Hits);
			Closed.Tag = Window.Tag;
			Closed.Id = Window.Id;
		}
		Removed.Add(WindowIndex);
	}

	// Back to front, so the indices still to remove stay valid. The windows keep their order.
	for (int32 Index = Removed.Num() - 1; Index >= 0; --Index)
	{
		Windows.RemoveAt(Removed[Index], EAllowShrinking::No);
	}
}

void UVA_TracerSubsystem::ReportHits(TConstArrayView<FPendingHit> Hits)
{
	for (const FPendingHit& Pending : Hits)
	{
		if (UVA_TracerComponent* Tracer = Pending.Tracer.Get())
		{
			Tracer->OnHit.Broadcast(Pending.Hit);
			UVA_TracerComponent::OnAnyHit.Broadcast(*Tracer, Pending.Hit);
		}
	}
}

void UVA_TracerSubsystem::ReportClosed(TConstArrayView<FClosedWindow> Closed)
{
	for (const FClosedWindow& Window : Closed)
	{
		if (UVA_TracerComponent* Tracer = Window.Tracer.Get())
		{
			Tracer->OnWindowClosed.Broadcast(Window.Id, Window.Tag, Window.Hits);
		}
	}
}

void UVA_TracerSubsystem::DrawDebugSweeps() const
{
#if ENABLE_DRAW_DEBUG
	const UWorld* World = GetWorld();
	for (const FVA_TraceJob& Job : Jobs)
	{
		VA_TraceJob::ForEachSweep(
			Job, [World](const FVector& Start, const FVector& End, const FQuat&) { DrawDebugLine(World, Start, End, FColor::Green, false, 1.f, 0, 1.f); });
	}
#endif
}

void UVA_TracerSubsystem::DrawDebugHits(TConstArrayView<FPendingHit> Hits) const
{
#if ENABLE_DRAW_DEBUG
	for (const FPendingHit& Pending : Hits)
	{
		DrawDebugPoint(GetWorld(), Pending.Hit.Hit.ImpactPoint, 12.f, FColor::Red, false, 2.f);
	}
#endif
}

void UVA_TracerSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	TRACE_CPUPROFILER_EVENT_SCOPE(VA_Tracer_Tick);
	SCOPE_CYCLE_COUNTER(STAT_VA_Tracer_Tick);
	const double StartSeconds = FPlatformTime::Seconds();

	TArray<FPendingHit> HitsToReport;
	if (bAsyncPending)
	{
		ReadAsyncSweeps(HitsToReport);
	}

	BuildJobs(DeltaTime);
	if (!Jobs.IsEmpty())
	{
		const EVA_TraceBackend Backend = static_cast<EVA_TraceBackend>(VA_TracerPrivate::CVarBackend.GetValueOnGameThread());
		const bool bFewSweeps = NumFrameSweeps < VA_TracerPrivate::CVarParallelMinSweeps.GetValueOnGameThread();
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(VA_Tracer_Sweep);
			if (Backend == EVA_TraceBackend::Async)
			{
				SendAsyncSweeps();
			}
			else if (Backend == EVA_TraceBackend::GameThread || bFewSweeps)
			{
				SweepOnGameThread();
			}
			else if (Backend == EVA_TraceBackend::ParallelFor || !SweepWithMass(DeltaTime))
			{
				SweepParallel();
			}
		}

		if (Backend != EVA_TraceBackend::Async)
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(VA_Tracer_ResolveHits);
			for (int32 JobIndex = 0; JobIndex < Jobs.Num(); ++JobIndex)
			{
				ResolveHits(JobSources[JobIndex].Window, JobSources[JobIndex].Shape, JobResults[JobIndex], HitsToReport);
			}
		}

		// Provider hits come this frame under every backend. Async physics hits come next frame.
		FindProviderHits(Jobs, JobSources, HitsToReport);

		++Stats.NumFrames;
		Stats.NumSweeps += NumFrameSweeps;
		if (VA_TracerPrivate::CVarDebug.GetValueOnGameThread())
		{
			DrawDebugSweeps();
			DrawDebugHits(HitsToReport);
		}
	}

	TArray<FClosedWindow> Closed;
	RemoveClosedWindows(Closed);
	Stats.GameThreadSeconds += FPlatformTime::Seconds() - StartSeconds;

	// Hits first, so a window's last hits come before its OnWindowClosed
	ReportHits(HitsToReport);
	ReportClosed(Closed);
}

void UVA_TracerSubsystem::FinishWindowsFromAnimation(UVA_TracerComponent& Tracer, float MaxSeconds)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VA_Tracer_FinishWindowsFromAnimation);
	AActor* Owner = Tracer.GetOwner();
	const UWorld* World = GetWorld();
	if (!Owner || !World || MaxSeconds <= 0.f)
	{
		return;
	}
	const bool bDedicatedServer = World->GetNetMode() == NM_DedicatedServer;

	TArray<FPendingHit> HitsToReport;
	TInlineComponentArray<USkeletalMeshComponent*> Meshes(Owner);
	for (USkeletalMeshComponent* Mesh : Meshes)
	{
		const UAnimInstance* AnimInstance = Mesh->GetAnimInstance();
		if (!AnimInstance)
		{
			continue;
		}
		for (const FAnimMontageInstance* Instance : AnimInstance->MontageInstances)
		{
			const UAnimMontage* Montage = Instance ? Instance->Montage.Get() : nullptr;
			if (!Montage || !Instance->IsActive())
			{
				continue;
			}
			const float Rate = Instance->GetPlayRate() * Montage->RateScale;
			if (Rate <= 0.f)
			{
				continue;
			}

			const float Position = Instance->GetPosition();
			const float RangeEnd = FMath::Min(Position + MaxSeconds * Rate, Montage->GetPlayLength());
			for (const FAnimNotifyEvent& Notify : Montage->Notifies)
			{
				const UVA_AnimNotifyState_TraceWindow* NotifyState = Cast<UVA_AnimNotifyState_TraceWindow>(Notify.NotifyStateClass);
				const float WindowStart = Notify.GetTriggerTime();
				const float WindowEnd = Notify.GetEndTriggerTime();
				if (NotifyState && WindowEnd > Position && WindowStart < RangeEnd && (!bDedicatedServer || Notify.bTriggerOnDedicatedServer))
				{
					SweepFromAnimation(Tracer, *Mesh, *Instance, *NotifyState, WindowStart, WindowEnd, FMath::Min(WindowEnd, RangeEnd), HitsToReport);
				}
			}
		}
	}

	if (VA_TracerPrivate::CVarDebug.GetValueOnGameThread())
	{
		DrawDebugHits(HitsToReport);
	}
	ReportHits(HitsToReport);
}

void UVA_TracerSubsystem::SweepFromAnimation(UVA_TracerComponent& Tracer, USkeletalMeshComponent& Mesh, const FAnimMontageInstance& Instance,
	const UVA_AnimNotifyState_TraceWindow& NotifyState, float WindowStart, float WindowEnd, float SweepEnd, TArray<FPendingHit>& OutHits)
{
	const float Position = Instance.GetPosition();
	const int32 InstanceId = Instance.GetInstanceID();

	// The live window of the notify state, or the one an earlier call swept ahead for this montage instance
	int32 WindowIndex = Windows.IndexOfByPredicate(
		[&](const FVA_TraceWindow& Window)
		{
			return !Window.bClosing && !Window.bDiscarded && Window.NotifyState == &NotifyState && Window.NotifyMesh == &Mesh && Window.Tracer == &Tracer
				&& (!Window.bAwaitingNotify || Window.MontageInstanceId == InstanceId);
		});
	if (WindowIndex == INDEX_NONE)
	{
		// A window that began without a live window here has closed already, or this machine does not sweep it
		if (WindowStart < Position || AddWindow(Tracer, NotifyState.Settings, NotifyState.WindowTag, &Mesh) == INDEX_NONE)
		{
			return;
		}
		WindowIndex = Windows.Num() - 1;
		FVA_TraceWindow& Waiting = Windows[WindowIndex];
		Waiting.NotifyState = &NotifyState;
		Waiting.NotifyMesh = &Mesh;
		Waiting.MontageInstanceId = InstanceId;
		Waiting.StartTime = WindowStart;
		Waiting.EndTime = WindowEnd;
		Waiting.bAwaitingNotify = true;
	}

	FVA_TraceWindow& Window = Windows[WindowIndex];
	const UVA_TracerComponent* WindowTracer = Window.Tracer.Get();
	if (!WindowTracer || !PrepareSampler(Window))
	{
		return;
	}

	// A live window goes on from its last sweep. A window that has not swept here starts at its notify state's start.
	const bool bLive = !Window.bAwaitingNotify && Window.bAnchored;
	const float BeginTime = bLive ? Position : FMath::Max(WindowStart, Position);
	const UAnimMontage& Montage = *Instance.Montage;
	const float Rate = Instance.GetPlayRate() * Montage.RateScale;
	const int32 NumSteps = VA_TracerPrivate::CountSteps((SweepEnd - BeginTime) / Rate, Window.Settings.StepsPerSecond, VA_TracerPrivate::MaxAnimationSteps);
	if (NumSteps == 0)
	{
		return;
	}

	// The mesh moves with the montage's root motion from where it is now. The last sample is now, for the difference to the live pose.
	const bool bMoveRoot = VA_TracerPrivate::IsMovedByRootMotion(Montage, Mesh.GetAnimInstance());
	const FTransform MeshNow = Mesh.GetComponentTransform();
	StepTimes.SetNum(NumSteps + 2, EAllowShrinking::No);
	StepMeshWorlds.SetNum(NumSteps + 2, EAllowShrinking::No);
	for (int32 Step = 0; Step <= NumSteps; ++Step)
	{
		StepTimes[Step] = FMath::Lerp(BeginTime, SweepEnd, static_cast<float>(Step) / NumSteps);
		StepMeshWorlds[Step] = bMoveRoot ? Montage.ExtractRootMotionFromTrackRange(Position, StepTimes[Step], FAnimExtractContext()) * MeshNow : MeshNow;
	}
	StepTimes[NumSteps + 1] = Position;
	StepMeshWorlds[NumSteps + 1] = MeshNow;
	if (!SampleShapes(Window, Montage, StepTimes, StepMeshWorlds))
	{
		return;
	}

	// The sampled poses, moved by today's difference between the live and the sampled pose. Shapes the animation does not move are left out.
	const int32 NumShapes = Window.Shapes.Num();
	StepPoses.SetNum((NumSteps + 1) * NumShapes, EAllowShrinking::No);
	LiveValid.SetNum(NumShapes, EAllowShrinking::No);
	for (int32 ShapeIndex = 0; ShapeIndex < NumShapes; ++ShapeIndex)
	{
		FVA_TracePose Live;
		bool bCustom = false;
		LiveValid[ShapeIndex] = SampledShapes[ShapeIndex] && GetLivePose(Window, Window.Shapes[ShapeIndex], *WindowTracer, Live, bCustom) && !bCustom;
		if (!LiveValid[ShapeIndex])
		{
			continue;
		}
		const VA_TracerPrivate::FPoseError Error = VA_TracerPrivate::GetError(Live, SampledPoses[(NumSteps + 1) * NumShapes + ShapeIndex]);
		for (int32 Step = 0; Step <= NumSteps; ++Step)
		{
			StepPoses[Step * NumShapes + ShapeIndex] = VA_TracerPrivate::CorrectPose(SampledPoses[Step * NumShapes + ShapeIndex], Error, Error, 0.0);
		}
		if (bLive && Window.Shapes[ShapeIndex].bAnchored)
		{
			StepPoses[ShapeIndex] = Window.Shapes[ShapeIndex].Last;
		}
	}

	// The sweeps in time order, each with the world time its montage time will play at
	const double WorldNow = GetWorld()->GetTimeSeconds();
	AnimationJobs.Reset();
	AnimationSources.Reset();
	auto AddSweep = [&](int32 ShapeIndex, int32 FromStep, int32 ToStep, bool bFirstSweep)
	{
		const double PoseTime = WorldNow + (StepTimes[ToStep] - Position) / Rate;
		AnimationJobs.Add(MakeJob(Window, Window.Shapes[ShapeIndex], StepPoses[FromStep * NumShapes + ShapeIndex], StepPoses[ToStep * NumShapes + ShapeIndex],
			bFirstSweep, PoseTime));
		AnimationSources.Add({WindowIndex, ShapeIndex});
	};
	for (int32 ShapeIndex = 0; ShapeIndex < NumShapes; ++ShapeIndex)
	{
		if (LiveValid[ShapeIndex] && !(bLive && Window.Shapes[ShapeIndex].bAnchored))
		{
			AddSweep(ShapeIndex, 0, 0, true);
		}
	}
	for (int32 Step = 1; Step <= NumSteps; ++Step)
	{
		for (int32 ShapeIndex = 0; ShapeIndex < NumShapes; ++ShapeIndex)
		{
			if (LiveValid[ShapeIndex])
			{
				AddSweep(ShapeIndex, Step - 1, Step, false);
			}
		}
	}

	const UWorld& World = *GetWorld();
	TArray<FHitResult> SweepHits;
	for (int32 JobIndex = 0; JobIndex < AnimationJobs.Num(); ++JobIndex)
	{
		SweepHits.Reset();
		VA_TraceJob::Execute(World, AnimationJobs[JobIndex], SweepHits);
		ResolveHits(WindowIndex, AnimationSources[JobIndex].Shape, SweepHits, OutHits);
		Stats.NumSweeps += VA_TraceJob::CountSweeps(AnimationJobs[JobIndex]);
	}
	FindProviderHits(AnimationJobs, AnimationSources, OutHits);
}

void UVA_TracerSubsystem::RegisterTargetProvider(IVA_TraceTargetProvider& Provider)
{
	Providers.AddUnique(&Provider);
}

void UVA_TracerSubsystem::UnregisterTargetProvider(IVA_TraceTargetProvider& Provider)
{
	Providers.Remove(&Provider);
}

void VA_Tracer::RegisterTargetProvider(UWorld& World, IVA_TraceTargetProvider& Provider)
{
	if (UVA_TracerSubsystem* Subsystem = World.GetSubsystem<UVA_TracerSubsystem>())
	{
		Subsystem->RegisterTargetProvider(Provider);
	}
}

void VA_Tracer::UnregisterTargetProvider(UWorld& World, IVA_TraceTargetProvider& Provider)
{
	if (UVA_TracerSubsystem* Subsystem = World.GetSubsystem<UVA_TracerSubsystem>())
	{
		Subsystem->UnregisterTargetProvider(Provider);
	}
}
