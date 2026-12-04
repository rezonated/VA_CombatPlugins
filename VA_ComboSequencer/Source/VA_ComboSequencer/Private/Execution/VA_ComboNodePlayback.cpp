// Copyright (c) 2026 Vanan Andreas.

#include "Execution/VA_ComboNodePlayback.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "HAL/IConsoleManager.h"
#include "MotionWarpingComponent.h"
#include "Net/VA_ComboStep.h"

namespace VA_ComboNodePlaybackPrivate
{
	const FName WarpTargetName(TEXT("Target"));

#if ENABLE_DRAW_DEBUG
	TAutoConsoleVariable<bool> CVarDebugMotionWarping(
		TEXT("VA.ComboSequencer.DebugMotionWarping"), false, TEXT("Draws the motion warp target of every combo node that starts."));
#endif
} // namespace VA_ComboNodePlaybackPrivate

void FVA_ComboNodePlayback::Begin(ACharacter& Owner, const UVA_GraphNodeInfo& NodeInfo, AActor* Target, const FVA_ComboStepData& Data, bool bAuthority)
{
	End();

	bActive = true;
	OwnerCharacter = &Owner;

	if (Data.HasWarp())
	{
		if (UMotionWarpingComponent* MotionWarping = Owner.FindComponentByClass<UMotionWarpingComponent>())
		{
			FVector WarpLocation = Data.WarpLocation;
			if (bAuthority)
			{
				const FVector OwnerLocation = Owner.GetActorLocation();
				WarpLocation = OwnerLocation + (WarpLocation - OwnerLocation).GetClampedToMaxSize(NodeInfo.TargetSelectionWeights.WarpMaxDistance);
			}

			const FRotator WarpRotation(0.f, FRotator::DecompressAxisFromShort(Data.WarpYaw), 0.f);
			MotionWarping->AddOrUpdateWarpTargetFromLocationAndRotation(VA_ComboNodePlaybackPrivate::WarpTargetName, WarpLocation, WarpRotation);

#if ENABLE_DRAW_DEBUG
			if (VA_ComboNodePlaybackPrivate::CVarDebugMotionWarping.GetValueOnGameThread())
			{
				DrawDebugSphere(Owner.GetWorld(), WarpLocation, 20.0f, 12, FColor::Green, false, 5.0f, 0, 1.0f);
			}
#endif
		}
	}

	if (UCharacterMovementComponent* CharacterMovement = Owner.GetCharacterMovement())
	{
		CharacterMovement->SetMovementMode(NodeInfo.MovementMode);
		MovementModeOnEnd = NodeInfo.MovementModeOnEnd;
	}

	for (const TEnumAsByte<ECollisionChannel> Channel : NodeInfo.CollisionChannelsToIgnore)
	{
		IgnoreChannel(Owner.GetCapsuleComponent(), Channel);
		IgnoreChannel(Owner.GetMesh(), Channel);
	}

	if (const ACharacter* TargetCharacter = Cast<ACharacter>(Target))
	{
		for (const TEnumAsByte<ECollisionChannel> Channel : NodeInfo.TargetCollisionChannelsToIgnore)
		{
			IgnoreChannel(TargetCharacter->GetCapsuleComponent(), Channel);
			IgnoreChannel(TargetCharacter->GetMesh(), Channel);
		}
	}

	if (bAuthority && Target)
	{
		if (UVA_ComboComponent* TargetComponent = Target->FindComponentByClass<UVA_ComboComponent>())
		{
			TargetComponent->AddAttacker(&Owner);
			TargetComboComponent = TargetComponent;
		}
	}
}

void FVA_ComboNodePlayback::End()
{
	if (!bActive)
	{
		return;
	}

	bActive = false;

	for (int32 Index = CollisionOverrides.Num() - 1; Index >= 0; --Index)
	{
		const FCollisionOverride& Override = CollisionOverrides[Index];
		if (UPrimitiveComponent* Component = Override.Component.Get())
		{
			Component->SetCollisionResponseToChannel(Override.Channel, Override.OriginalResponse);
		}
	}
	CollisionOverrides.Reset();

	ACharacter* Owner = OwnerCharacter.Get();
	if (Owner)
	{
		if (UMotionWarpingComponent* MotionWarping = Owner->FindComponentByClass<UMotionWarpingComponent>())
		{
			MotionWarping->RemoveWarpTarget(VA_ComboNodePlaybackPrivate::WarpTargetName);
		}

		UCharacterMovementComponent* CharacterMovement = Owner->GetCharacterMovement();
		if (CharacterMovement && !CharacterMovement->IsWalking())
		{
			CharacterMovement->SetMovementMode(MovementModeOnEnd);
		}
	}

	if (UVA_ComboComponent* TargetComponent = TargetComboComponent.Get())
	{
		TargetComponent->RemoveAttacker(Owner);
	}

	TargetComboComponent.Reset();
	OwnerCharacter.Reset();
}

void FVA_ComboNodePlayback::IgnoreChannel(UPrimitiveComponent* Component, ECollisionChannel Channel)
{
	if (!Component)
	{
		return;
	}

	const ECollisionResponse OriginalResponse = Component->GetCollisionResponseToChannel(Channel);
	if (OriginalResponse == ECR_Ignore)
	{
		return;
	}

	CollisionOverrides.Add({Component, Channel, OriginalResponse});
	Component->SetCollisionResponseToChannel(Channel, ECR_Ignore);
}
