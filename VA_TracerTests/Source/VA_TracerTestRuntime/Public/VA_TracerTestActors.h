// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "VA_TracerTestActors.generated.h"

class UAnimMontage;
class UBoxComponent;
class USkeletalMeshComponent;
class USphereComponent;
class UStaticMeshComponent;
class UVA_TracerComponent;

namespace VA_TracerTesting
{
	// Component tags of the test actors
	inline const FName SwordTag(TEXT("Sword"));
	inline const FName BladeTag(TEXT("Blade"));
	inline const FName BodyTag(TEXT("Body"));

	// Sockets of the test swords
	inline const FName BaseSocket(TEXT("Base"));
	inline const FName NeckSocket(TEXT("Neck"));
	inline const FName TipSocket(TEXT("Tip"));
} // namespace VA_TracerTesting

// A component with sockets at fixed transforms relative to it, such as the base and the tip of a sword
UCLASS()
class VA_TRACERTESTRUNTIME_API UVA_TracerTestSocketComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TMap<FName, FTransform> Sockets;

	virtual FTransform GetSocketTransform(FName InSocketName, ERelativeTransformSpace TransformSpace = RTS_World) const override;
	virtual bool DoesSocketExist(FName InSocketName) const override;
	virtual bool HasAnySockets() const override;
	virtual void QuerySupportedSockets(TArray<FComponentSocketDescription>& OutSockets) const override;
};

// A sword that a test swings by turning Pivot about Z. Sword has the sockets Base, Neck and Tip at 20, 80 and 100 cm along the pivot's X axis.
// Blade is a box of simple collision from 20 to 100 cm along X, 5 cm thick.
UCLASS()
class VA_TRACERTESTRUNTIME_API AVA_TracerTestRig : public AActor
{
	GENERATED_BODY()

public:
	AVA_TracerTestRig();

	void SetYaw(double Yaw);

	UPROPERTY()
	TObjectPtr<USceneComponent> Pivot;

	UPROPERTY()
	TObjectPtr<UVA_TracerTestSocketComponent> Sword;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Blade;

	UPROPERTY()
	TObjectPtr<UVA_TracerComponent> Tracer;
};

// The mannequin with a 60 cm sword in its right hand: Base at the hand_r bone, Tip 60 cm along the bone's Z axis. The mesh plays montages in
// single node mode, without an anim graph, so its live pose is the montage's pose, and it refreshes its bones without a renderer.
UCLASS()
class VA_TRACERTESTRUNTIME_API AVA_TracerTestFighter : public AActor
{
	GENERATED_BODY()

public:
	AVA_TracerTestFighter();

	// Plays Montage from its start. Root motion is ignored, so the mesh stays where it is.
	void PlayMontage(UAnimMontage& Montage);

	// The montage's position, or -1 when it does not play
	float GetMontagePosition(const UAnimMontage& Montage) const;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> Mesh;

	UPROPERTY()
	TObjectPtr<UVA_TracerTestSocketComponent> Sword;

	UPROPERTY()
	TObjectPtr<UVA_TracerComponent> Tracer;
};

// A sphere of the Pawn object type that overlaps every channel. EnableSecond adds a box, so the target has two components to hit.
UCLASS()
class VA_TRACERTESTRUNTIME_API AVA_TracerTestTarget : public AActor
{
	GENERATED_BODY()

public:
	AVA_TracerTestTarget();

	void SetRadius(float Radius);
	void EnableSecond(const FVector& RelativeLocation, float HalfExtent);

	UPROPERTY()
	TObjectPtr<USphereComponent> Sphere;

	UPROPERTY()
	TObjectPtr<UBoxComponent> Second;

	// Set by the test, to find the target in hit lists
	int32 Index = INDEX_NONE;
};

// A target class that the settings' IgnoredClasses can name
UCLASS()
class VA_TRACERTESTRUNTIME_API AVA_TracerTestIgnoredTarget : public AVA_TracerTestTarget
{
	GENERATED_BODY()
};

// A box that blocks every channel, for the wall check
UCLASS()
class VA_TRACERTESTRUNTIME_API AVA_TracerTestWall : public AActor
{
	GENERATED_BODY()

public:
	AVA_TracerTestWall();

	UPROPERTY()
	TObjectPtr<UBoxComponent> Box;
};
