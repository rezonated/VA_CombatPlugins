// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestCharacterGAS.generated.h"

class UVA_ComboTestAbilitySystemComponent;
class UVA_ComboTestAttributeSet;

// The test character with an ability system component of its own. The test game mode's ?VAComboPawn=GAS selects it.
UCLASS()
class VA_COMBOSEQUENCERGASTESTRUNTIME_API AVA_ComboTestCharacterGAS : public AVA_ComboTestCharacter
{
	GENERATED_BODY()

public:
	AVA_ComboTestCharacterGAS(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	UVA_ComboTestAbilitySystemComponent* GetAbilitySystem() const { return AbilitySystem; }

private:
	UPROPERTY(VisibleAnywhere, Category = "Abilities")
	TObjectPtr<UVA_ComboTestAbilitySystemComponent> AbilitySystem;

	UPROPERTY(VisibleAnywhere, Category = "Abilities")
	TObjectPtr<UVA_ComboTestAttributeSet> Attributes;
};

// A player state that owns the ability system component, as games with respawning pawns set it up
UCLASS()
class VA_COMBOSEQUENCERGASTESTRUNTIME_API AVA_ComboTestPlayerStateGAS : public APlayerState
{
	GENERATED_BODY()

public:
	AVA_ComboTestPlayerStateGAS(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	UVA_ComboTestAbilitySystemComponent* GetAbilitySystem() const { return AbilitySystem; }

private:
	UPROPERTY(VisibleAnywhere, Category = "Abilities")
	TObjectPtr<UVA_ComboTestAbilitySystemComponent> AbilitySystem;
};

// The test character without an ability system component or IAbilitySystemInterface. It makes itself the avatar of its player state's ASC,
// the standard GAS setup for a player state ASC.
UCLASS()
class VA_COMBOSEQUENCERGASTESTRUNTIME_API AVA_ComboTestCharacterPSGAS : public AVA_ComboTestCharacter
{
	GENERATED_BODY()

public:
	//~ Begin APawn interface
	virtual void PossessedBy(AController* NewController) override;
	virtual void OnRep_PlayerState() override;
	//~ End APawn interface

private:
	void InitPlayerStateAbilitySystem();
};
