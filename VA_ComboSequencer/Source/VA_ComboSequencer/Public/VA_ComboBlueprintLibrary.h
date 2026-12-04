// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Graph/VA_GraphRuntimeState.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "VA_ComboBlueprintLibrary.generated.h"

class AActor;
class UVA_ComboComponent;
class UVA_GraphNodeInfo;

UCLASS()
class VA_COMBOSEQUENCER_API UVA_ComboBlueprintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "VA Combo Sequencer")
	static UVA_ComboComponent* GetComboComponent(const AActor* Actor);

	// Owned tags of an actor: the tag union of its combo component if it has one, otherwise the tags of the actor and its components
	// that implement IGameplayTagAssetInterface. OutTags is reset first.
	UFUNCTION(BlueprintCallable, Category = "VA Combo Sequencer")
	static void GetActorOwnedGameplayTags(const AActor* Actor, FGameplayTagContainer& OutTags);

	UFUNCTION(BlueprintPure, Category = "VA Combo Sequencer")
	static UVA_GraphNodeInfo* GetCurrentNodeInfo(const FVA_GraphRuntimeState& State);
};
