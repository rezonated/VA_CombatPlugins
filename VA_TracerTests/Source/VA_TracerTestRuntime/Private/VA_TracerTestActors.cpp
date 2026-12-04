// Copyright (c) 2026 Vanan Andreas.

#include "VA_TracerTestActors.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"
#include "VA_TracerComponent.h"

FTransform UVA_TracerTestSocketComponent::GetSocketTransform(FName InSocketName, ERelativeTransformSpace TransformSpace) const
{
	const FTransform* Socket = Sockets.Find(InSocketName);
	if (Socket && TransformSpace == RTS_World)
	{
		return *Socket * GetComponentTransform();
	}
	if (Socket && TransformSpace == RTS_Component)
	{
		return *Socket;
	}
	return Super::GetSocketTransform(InSocketName, TransformSpace);
}

bool UVA_TracerTestSocketComponent::DoesSocketExist(FName InSocketName) const
{
	return Sockets.Contains(InSocketName);
}

bool UVA_TracerTestSocketComponent::HasAnySockets() const
{
	return !Sockets.IsEmpty();
}

void UVA_TracerTestSocketComponent::QuerySupportedSockets(TArray<FComponentSocketDescription>& OutSockets) const
{
	for (const TPair<FName, FTransform>& Socket : Sockets)
	{
		OutSockets.Emplace(Socket.Key, EComponentSocketType::Socket);
	}
}

AVA_TracerTestRig::AVA_TracerTestRig()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	Pivot = CreateDefaultSubobject<USceneComponent>(TEXT("Pivot"));
	Pivot->SetupAttachment(RootComponent);

	Sword = CreateDefaultSubobject<UVA_TracerTestSocketComponent>(TEXT("Sword"));
	Sword->SetupAttachment(Pivot);
	Sword->Sockets.Add(VA_TracerTesting::BaseSocket, FTransform(FVector(20.0, 0.0, 0.0)));
	Sword->Sockets.Add(VA_TracerTesting::NeckSocket, FTransform(FVector(80.0, 0.0, 0.0)));
	Sword->Sockets.Add(VA_TracerTesting::TipSocket, FTransform(FVector(100.0, 0.0, 0.0)));
	Sword->ComponentTags.Add(VA_TracerTesting::SwordTag);

	// The engine's 1 m cube, scaled to 80 x 5 x 5 cm. Its simple collision is one box.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	Blade = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Blade"));
	Blade->SetupAttachment(Pivot);
	if (CubeFinder.Succeeded())
	{
		Blade->SetStaticMesh(CubeFinder.Object);
	}
	Blade->SetRelativeLocation(FVector(60.0, 0.0, 0.0));
	Blade->SetRelativeScale3D(FVector(0.8, 0.05, 0.05));
	Blade->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Blade->ComponentTags.Add(VA_TracerTesting::BladeTag);

	Tracer = CreateDefaultSubobject<UVA_TracerComponent>(TEXT("Tracer"));
}

void AVA_TracerTestRig::SetYaw(double Yaw)
{
	Pivot->SetRelativeRotation(FRotator(0.0, Yaw, 0.0));
}

AVA_TracerTestFighter::AVA_TracerTestFighter()
{
	PrimaryActorTick.bCanEverTick = false;

	static ConstructorHelpers::FObjectFinder<USkeletalMesh> MeshFinder(TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
	Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	if (MeshFinder.Succeeded())
	{
		Mesh->SetSkeletalMeshAsset(MeshFinder.Object);
	}
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Mesh->ComponentTags.Add(VA_TracerTesting::BodyTag);

	Sword = CreateDefaultSubobject<UVA_TracerTestSocketComponent>(TEXT("Sword"));
	Sword->SetupAttachment(Mesh, TEXT("hand_r"));
	Sword->Sockets.Add(VA_TracerTesting::BaseSocket, FTransform::Identity);
	Sword->Sockets.Add(VA_TracerTesting::TipSocket, FTransform(FVector(0.0, 0.0, 60.0)));
	Sword->ComponentTags.Add(VA_TracerTesting::SwordTag);

	Tracer = CreateDefaultSubobject<UVA_TracerComponent>(TEXT("Tracer"));
}

void AVA_TracerTestFighter::PlayMontage(UAnimMontage& Montage)
{
	Mesh->PlayAnimation(&Montage, false);
	if (UAnimInstance* AnimInstance = Mesh->GetAnimInstance())
	{
		AnimInstance->RootMotionMode = ERootMotionMode::IgnoreRootMotion;
	}
}

float AVA_TracerTestFighter::GetMontagePosition(const UAnimMontage& Montage) const
{
	const UAnimInstance* AnimInstance = Mesh->GetAnimInstance();
	const FAnimMontageInstance* Instance = AnimInstance ? AnimInstance->GetActiveInstanceForMontage(&Montage) : nullptr;
	return Instance ? Instance->GetPosition() : -1.f;
}

namespace VA_TracerTestActorsPrivate
{
	// Pawn object type, query only, overlapping every channel
	void SetTargetCollision(UPrimitiveComponent& Component)
	{
		Component.SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Component.SetCollisionObjectType(ECC_Pawn);
		Component.SetCollisionResponseToAllChannels(ECR_Overlap);
		Component.SetGenerateOverlapEvents(false);
	}
} // namespace VA_TracerTestActorsPrivate

AVA_TracerTestTarget::AVA_TracerTestTarget()
{
	PrimaryActorTick.bCanEverTick = false;

	Sphere = CreateDefaultSubobject<USphereComponent>(TEXT("Sphere"));
	RootComponent = Sphere;
	Sphere->InitSphereRadius(3.f);
	VA_TracerTestActorsPrivate::SetTargetCollision(*Sphere);

	Second = CreateDefaultSubobject<UBoxComponent>(TEXT("Second"));
	Second->SetupAttachment(Sphere);
	Second->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AVA_TracerTestTarget::SetRadius(float Radius)
{
	Sphere->SetSphereRadius(Radius);
}

void AVA_TracerTestTarget::EnableSecond(const FVector& RelativeLocation, float HalfExtent)
{
	Second->SetRelativeLocation(RelativeLocation);
	Second->SetBoxExtent(FVector(HalfExtent));
	VA_TracerTestActorsPrivate::SetTargetCollision(*Second);
}

AVA_TracerTestWall::AVA_TracerTestWall()
{
	PrimaryActorTick.bCanEverTick = false;

	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
	RootComponent = Box;
	Box->InitBoxExtent(FVector(5.0, 5.0, 50.0));
	Box->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
}
