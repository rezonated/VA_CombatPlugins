// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboTestCharacterGAS.h"

#include "AbilitySystemComponent.h"
#include "VA_ComboTestAbilitySystemComponent.h"
#include "VA_ComboTestAttributeSet.h"

AVA_ComboTestCharacterGAS::AVA_ComboTestCharacterGAS(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	AbilitySystem = CreateDefaultSubobject<UVA_ComboTestAbilitySystemComponent>(TEXT("AbilitySystem"));
	AbilitySystem->SetIsReplicated(true);
	AbilitySystem->SetReplicationMode(EGameplayEffectReplicationMode::Mixed);
	Attributes = CreateDefaultSubobject<UVA_ComboTestAttributeSet>(TEXT("Attributes"));
}

AVA_ComboTestPlayerStateGAS::AVA_ComboTestPlayerStateGAS(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	AbilitySystem = CreateDefaultSubobject<UVA_ComboTestAbilitySystemComponent>(TEXT("AbilitySystem"));
	AbilitySystem->SetIsReplicated(true);
	AbilitySystem->SetReplicationMode(EGameplayEffectReplicationMode::Mixed);

	// The ASC replicates montages to simulated proxies with its owner. A player state's default rate is too low for a combo node.
	SetNetUpdateFrequency(100.f);
}

void AVA_ComboTestCharacterPSGAS::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	InitPlayerStateAbilitySystem();
}

void AVA_ComboTestCharacterPSGAS::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();
	InitPlayerStateAbilitySystem();
}

void AVA_ComboTestCharacterPSGAS::InitPlayerStateAbilitySystem()
{
	APlayerState* OwningPlayerState = GetPlayerState();
	if (UAbilitySystemComponent* AbilitySystem = OwningPlayerState ? OwningPlayerState->FindComponentByClass<UAbilitySystemComponent>() : nullptr)
	{
		AbilitySystem->InitAbilityActorInfo(OwningPlayerState, this);
	}
}
