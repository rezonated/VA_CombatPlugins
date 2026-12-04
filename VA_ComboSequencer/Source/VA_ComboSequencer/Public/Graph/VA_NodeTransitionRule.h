// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Graph/VA_ComboInputConditions.h"
#include "InputTriggers.h"
#include "VA_NodeTransitionRule.generated.h"

class UInputAction;
class UVA_TransitionValidator;

USTRUCT(BlueprintType)
struct VA_COMBOSEQUENCER_API FVA_NodeTransitionRule
{
	GENERATED_BODY()

	// Matches this event tag and its children, sent through SendComboEvent or added as a loose tag
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	FGameplayTag GameplayEvent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	TObjectPtr<UInputAction> InputAction = nullptr;

	// An input action that must be held when the trigger comes, for example block for an attack while blocking. Held means Enhanced Input reports
	// it triggered, so UEnhancedPlayerInput::GetActionValue is not zero. AI holds no modifier. An asset has at most 8 different modifier actions,
	// because the step carries one bit for each.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	TObjectPtr<UInputAction> ModifierAction = nullptr;

	// The movement input direction the rule requires when its trigger comes, or when the node ends for a rule without input or event. The driver
	// reads the pawn's movement input (APawn::GetPendingMovementInputVector, else GetLastMovementInputVector), so it follows what the game adds
	// with AddMovementInput. Neutral is no movement input. AI reads the movement input its own code adds, and path following adds none unless the
	// movement component uses acceleration for paths.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	EVA_ComboInputDirection Direction = EVA_ComboInputDirection::Any;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition",
		meta = (EditCondition = "Direction != EVA_ComboInputDirection::Any && Direction != EVA_ComboInputDirection::Neutral", EditConditionHides))
	EVA_ComboDirectionSpace DirectionSpace = EVA_ComboDirectionSpace::Camera;

	// The owner must have every one of these tags. The server checks them too when it validates a remote client's step, so each tag must exist on
	// both the owning client and the server. The combo component's loose tags do not replicate: a loose tag that only the server adds rejects every
	// step that needs it absent, and one that only the server lacks rejects every step that needs it. A tag that changed within the connection's
	// round trip plus one net update interval, at most 0.5 s, cannot reject a step.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	FGameplayTagContainer OwnerMustHaveTags;

	// The owner must have none of these tags. The server checks them as it checks OwnerMustHaveTags, so each tag must exist on both the owning client
	// and the server, and a loose tag that only the server adds rejects every step that needs it absent.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	FGameplayTagContainer OwnerMustNotHaveTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	ETriggerEvent TriggerEvent = ETriggerEvent::Triggered;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	bool bTransitionInterrupts = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition", meta = (EditCondition = "bTransitionInterrupts", EditConditionHides))
	bool bInterruptRequiresTransitionWindow = true;

	// Turns on BlendInTime
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition", meta = (InlineEditConditionToggle))
	bool bOverrideBlendIn = false;

	// Seconds InputAction must be held for this rule, 0 for a tap. On one node, the rules that share an InputAction form its charge levels when
	// one of them has a hold time. A player reaches a level by how long the input is held: the release, or the node end while still held, takes
	// the highest level reached whose conditions pass, and ignores TriggerEvent. Hold times work on graphs registered on the combo component.
	// AI takes the rules in order, unless the combo component's SetAIChargeHold gives it a hold for the input, which it resolves as a release.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition", meta = (ClampMin = "0", Units = "s"))
	float HoldTime = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Instanced, Category = "Transition")
	TArray<TObjectPtr<UVA_TransitionValidator>> TransitionValidators;

	// Added to the owner while a charge has reached this rule's level and this rule is the one its release would take
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	FGameplayTag ChargeLevelTag;

	// Seconds the montage of the node this rule enters takes to blend in, in place of the montage's own Blend In. The montage of the node it leaves
	// blends out over the same time, also when the rule interrupts that node, so a short time gives a fast cancel. With the GAS bridge the node's
	// ability reads it through UVA_ComboAbilityLibrary::GetComboNodeEntry, and the montage it leaves blends out over its own Blend Out.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition", meta = (EditCondition = "bOverrideBlendIn", ClampMin = "0", Units = "s"))
	float BlendInTime = 0.1f;

	// The section of its montage the node this rule enters starts at, NAME_None for the montage start. The server times the next step from the
	// section's start.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	FName StartSection;

	// BlendInTime when the rule overrides the blend-in, -1 for the montage's own Blend In
	float GetEntryBlendInTime() const { return bOverrideBlendIn ? BlendInTime : -1.f; }

#if WITH_EDITORONLY_DATA
	// Matches the PersistentGuid of the graph editor's output pin, so the pin keeps its links when rules are reordered
	UPROPERTY()
	FGuid EditorId;
#endif
};
