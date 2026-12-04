// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Execution/VA_ComboNodeExecutionSettings.h"
#include "GameplayTagContainer.h"
#include "Templates/SubclassOf.h"
#include "VA_ComboNodeAbilitySettings.generated.h"

class UGameplayAbility;
class UGameplayEffect;

// Per-node settings of the GAS executor. Nodes without settings use UVA_ComboAbility and the Ability.Attack trigger tag.
UCLASS(meta = (DisplayName = "Combo Node Ability Settings"))
class VA_COMBOSEQUENCERGAS_API UVA_ComboNodeAbilitySettings : public UVA_ComboNodeExecutionSettings
{
	GENERATED_BODY()

public:
	UVA_ComboNodeAbilitySettings();

	// Ability that runs the node. It must be LocalPredicted, call UVA_ComboAbilityLibrary::ValidateComboEvent from ShouldAbilityRespondToEvent,
	// and have the VA_ComboSequencer.Ability.ComboStep asset tag.
	// On a pawn driven by a remote client, an ability with VA_ComboSequencer.Ability.ComboStep runs only from a validated combo step. Every other
	// activation is blocked, including input bindings, ability triggers and server code. If the same attack is needed outside combos, give the
	// combo nodes a subclass that adds the tag and keep the base class untagged. A listen host, AI and standalone pawns are not affected.
	// The server times a remote driver's next step against the first montage this ability starts on the owner's mesh on the server, at the
	// rate that montage plays, from where the server starts it (start section and start time) along its section links. An ability that starts
	// no montage there falls back to the node's Montage and Speed from the montage start. With an empty Montage, that node has no timing check.
	// The ability must end with replication: EndAbility or CancelAbility with the replicate flag true, as K2_EndAbility and K2_CancelAbility do.
	// The client's ServerEndAbility or ServerCancelAbility then reaches the server before the next ServerTryActivateAbility on the same reliable
	// ASC channel. An ability that ends only locally (K2_EndAbilityLocally) keeps its server instance running, and its next step is rejected.
	UPROPERTY(EditAnywhere, Category = "Ability")
	TSubclassOf<UGameplayAbility> AbilityClass;

	// Event tag the ability is triggered with
	UPROPERTY(EditAnywhere, Category = "Ability")
	FGameplayTag AbilityTriggerTag;

	// Applied to the owner's ability system component on the server from the start of a charge on this node to its resolve or cancel, for the
	// costs and cues of charging
	UPROPERTY(EditAnywhere, Category = "Ability")
	TSubclassOf<UGameplayEffect> ChargingEffect;
};
