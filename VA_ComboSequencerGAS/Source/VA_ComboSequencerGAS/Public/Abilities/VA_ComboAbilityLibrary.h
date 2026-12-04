// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "VA_ComboAbilityLibrary.generated.h"

class UGameplayAbility;
class UVA_GraphNodeInfo;
struct FGameplayAbilityActorInfo;
struct FGameplayEventData;

// Helpers for any UGameplayAbility that runs combo nodes
UCLASS()
class VA_COMBOSEQUENCERGAS_API UVA_ComboAbilityLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// Call from ShouldAbilityRespondToEvent. On the server it validates a remote client's combo step, remembers it so the GAS executor accepts
	// the step when the ability activates, and lifts the ComboStep block for that activation. A false result rejects the client's prediction
	// and raises the component's OnServerStepRejected. True for every other event.
	UFUNCTION(BlueprintCallable, Category = "Combo|Ability")
	static bool ValidateComboEvent(const UGameplayAbility* Ability, const FGameplayAbilityActorInfo& ActorInfo, const FGameplayEventData& Payload);

	// Node info of the combo step in a trigger event, nullptr for events without one
	UFUNCTION(BlueprintPure, Category = "Combo|Ability")
	static UVA_GraphNodeInfo* GetComboNodeInfo(const FGameplayEventData& EventData);

	// The start section and blend-in time of the rule that entered the trigger event's node (FVA_NodeTransitionRule::StartSection and
	// BlendInTime). NAME_None starts at the montage start, and a negative time keeps the montage's own Blend In. Call it from the ability's
	// activation, where the driver and the server know the entry rule (UVA_ComboComponent::GetStepEntryRule).
	UFUNCTION(BlueprintPure, Category = "Combo|Ability")
	static void GetComboNodeEntry(const UGameplayAbility* Ability, const FGameplayEventData& EventData, FName& OutStartSection, float& OutBlendInTime);
};
