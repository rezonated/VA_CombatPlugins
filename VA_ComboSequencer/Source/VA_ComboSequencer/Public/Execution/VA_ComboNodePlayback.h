// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "UObject/WeakObjectPtr.h"

class AActor;
class ACharacter;
class UPrimitiveComponent;
class UVA_ComboComponent;
class UVA_GraphNodeInfo;
struct FVA_ComboStepData;

// Side effects of one playing combo node on the owner and its target: motion warp target, movement mode, collision ignores and the
// attacker entry on the target. Shared by the montage executor and the GAS bridge ability.
struct VA_COMBOSEQUENCER_API FVA_ComboNodePlayback
{
	// On authority the warp location is clamped to the node's WarpMaxDistance and the owner is added to the target's attackers
	void Begin(ACharacter& Owner, const UVA_GraphNodeInfo& NodeInfo, AActor* Target, const FVA_ComboStepData& Data, bool bAuthority);

	// Restores everything Begin changed. Safe to call when nothing is active.
	void End();

	bool IsActive() const { return bActive; }

private:
	struct FCollisionOverride
	{
		TWeakObjectPtr<UPrimitiveComponent> Component;
		TEnumAsByte<ECollisionChannel> Channel;
		TEnumAsByte<ECollisionResponse> OriginalResponse;
	};

	void IgnoreChannel(UPrimitiveComponent* Component, ECollisionChannel Channel);

	TArray<FCollisionOverride, TInlineAllocator<8>> CollisionOverrides;
	TWeakObjectPtr<ACharacter> OwnerCharacter;
	TWeakObjectPtr<UVA_ComboComponent> TargetComboComponent;
	TEnumAsByte<EMovementMode> MovementModeOnEnd = EMovementMode::MOVE_Falling;
	bool bActive = false;
};
