// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboBlueprintLibrary.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "GameplayTagAssetInterface.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"

UVA_ComboComponent* UVA_ComboBlueprintLibrary::GetComboComponent(const AActor* Actor)
{
	return Actor ? Actor->FindComponentByClass<UVA_ComboComponent>() : nullptr;
}

void UVA_ComboBlueprintLibrary::GetActorOwnedGameplayTags(const AActor* Actor, FGameplayTagContainer& OutTags)
{
	OutTags.Reset();

	if (!Actor)
	{
		return;
	}

	if (const UVA_ComboComponent* ComboComponent = Actor->FindComponentByClass<UVA_ComboComponent>())
	{
		ComboComponent->GetOwnerTags(OutTags);
		return;
	}

	// Implementations such as the ability system component reset the container they fill, so the first source writes into OutTags
	// directly and later sources go through a temporary.
	bool bHasTags = false;
	FGameplayTagContainer SourceTags;
	const auto AppendSource = [&OutTags, &bHasTags, &SourceTags](const IGameplayTagAssetInterface& Source)
	{
		if (!bHasTags)
		{
			Source.GetOwnedGameplayTags(OutTags);
			bHasTags = true;
		}
		else
		{
			Source.GetOwnedGameplayTags(SourceTags);
			OutTags.AppendTags(SourceTags);
		}
	};

	if (const IGameplayTagAssetInterface* ActorSource = Cast<const IGameplayTagAssetInterface>(Actor))
	{
		AppendSource(*ActorSource);
	}

	for (const UActorComponent* Component : Actor->GetComponents())
	{
		if (const IGameplayTagAssetInterface* ComponentSource = Cast<const IGameplayTagAssetInterface>(Component))
		{
			AppendSource(*ComponentSource);
		}
	}
}

UVA_GraphNodeInfo* UVA_ComboBlueprintLibrary::GetCurrentNodeInfo(const FVA_GraphRuntimeState& State)
{
	return State.GraphAsset ? Cast<UVA_GraphNodeInfo>(State.GraphAsset->GetNodeInfo(State.CurrentNodeIndex)) : nullptr;
}
