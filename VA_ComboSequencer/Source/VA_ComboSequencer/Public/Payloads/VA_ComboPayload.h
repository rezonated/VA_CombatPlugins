// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Engine/HitResult.h"
#include "UObject/Object.h"
#include "VA_ComboPayload.generated.h"

class AActor;
class UVA_ComboComponent;
class UVA_GraphAsset;

// Where a payload runs
UENUM(BlueprintType)
enum class EVA_ComboPayloadNetMode : uint8
{
	// On the server, once the node starts there or for the server's hits. A step the server rejects never runs it.
	ServerOnly,

	// On the server, and on the driving client when the node starts there or for the client's hits. Without GAS nothing rolls back, so a
	// predicted payload must not change state the server owns.
	Predicted
};

// When a payload runs
UENUM(BlueprintType)
enum class EVA_ComboPayloadTrigger : uint8
{
	// When its node starts
	NodeStart,

	// For each hit the node reports through UVA_ComboComponent::ReportHit, for example from VA_ComboSequencerTracer, with the hit actor as the
	// context target
	Hit
};

// The machine a payload runs on
UENUM(BlueprintType)
enum class EVA_ComboPayloadRole : uint8
{
	// The server, which also drives AI and a listen server's own pawn
	Authority,

	// A client that drives its own pawn
	OwningClient
};

// What a payload gets when it runs
USTRUCT(BlueprintType)
struct VA_COMBOSEQUENCER_API FVA_ComboPayloadContext
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Combo")
	TObjectPtr<UVA_ComboComponent> Component = nullptr;

	// The step's target, or null. For a Hit payload, the actor that was hit.
	UPROPERTY(BlueprintReadOnly, Category = "Combo")
	TObjectPtr<AActor> Target = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "Combo")
	TObjectPtr<UVA_GraphAsset> Graph = nullptr;

	// The payload's node
	UPROPERTY(BlueprintReadOnly, Category = "Combo")
	int32 NodeIndex = INDEX_NONE;

	// The node before it and the index of its rule that led here
	UPROPERTY(BlueprintReadOnly, Category = "Combo")
	int32 PreviousNodeIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "Combo")
	int32 RuleIndex = INDEX_NONE;

	// The asset PreviousNodeIndex and RuleIndex belong to: Graph, or the asset the node was entered from through a link to another graph
	UPROPERTY(BlueprintReadOnly, Category = "Combo")
	TObjectPtr<UVA_GraphAsset> PreviousGraph = nullptr;

	// The hold time of that rule in seconds, and its charge level: 1 for the lowest hold time of its input on the previous node, 2 for the next.
	// Both are 0 for a rule without a hold time.
	UPROPERTY(BlueprintReadOnly, Category = "Combo")
	float RuleHoldTime = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Combo")
	int32 ChargeLevel = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Combo")
	EVA_ComboPayloadRole Role = EVA_ComboPayloadRole::Authority;

	// For a Hit payload, the hit. Its Item tells apart targets of one actor that have no components of their own, such as crowd members.
	UPROPERTY(BlueprintReadOnly, Category = "Combo")
	FHitResult HitResult;
};

// Data on a combo node that acts when the node starts, or for each hit of the node with Trigger Hit: a combo event, a tag, a gameplay effect
// through the GAS bridge, or game code in a Blueprint subclass. Payloads run on the server, and a Predicted one also on the attacker's own
// machine. Other players' machines do not run them, so a sound or effect that other players should notice belongs in an anim notify on the
// montage, which plays on every machine, or in the GAS bridge's Gameplay Cue payload, which GAS sends to every player. The node start comes
// before the attack touches anything, so NodeStart payloads suit costs, buffs and tags, and Hit payloads suit damage. Payload objects belong
// to the graph asset and every character that runs it shares them, so Execute is const and keeps no state.
UCLASS(Abstract, Blueprintable, EditInlineNew, DefaultToInstanced, CollapseCategories)
class VA_COMBOSEQUENCER_API UVA_ComboPayload : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, Category = "Combo")
	void Execute(const FVA_ComboPayloadContext& Context) const;
	virtual void Execute_Implementation(const FVA_ComboPayloadContext& Context) const {}

	// False for an operation only the server may run. It then runs on the server whatever NetMode says.
	virtual bool CanRunOnClient() const { return true; }

	bool IsServerOnly() const { return NetMode == EVA_ComboPayloadNetMode::ServerOnly || !CanRunOnClient(); }
	bool RunsOn(EVA_ComboPayloadRole Role) const { return Role == EVA_ComboPayloadRole::Authority || !IsServerOnly(); }

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	EVA_ComboPayloadTrigger Trigger = EVA_ComboPayloadTrigger::NodeStart;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	EVA_ComboPayloadNetMode NetMode = EVA_ComboPayloadNetMode::ServerOnly;
};
