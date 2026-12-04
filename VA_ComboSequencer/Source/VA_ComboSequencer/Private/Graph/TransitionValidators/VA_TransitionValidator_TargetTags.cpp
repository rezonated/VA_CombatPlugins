// Copyright (c) 2026 Vanan Andreas.

#include "Graph/TransitionValidators/VA_TransitionValidator_TargetTags.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "GameFramework/Actor.h"
#include "VA_ComboBlueprintLibrary.h"

bool UVA_TransitionValidator_TargetTags::ValidateTransition_Implementation(const UVA_ComboComponent* Component) const
{
	if (!Super::ValidateTransition_Implementation(Component))
	{
		return false;
	}

	const AActor* Target = Component ? Component->GetCurrentTarget() : nullptr;
	if (!IsValid(Target))
	{
		return false;
	}

	UVA_ComboBlueprintLibrary::GetActorOwnedGameplayTags(Target, TargetTags);
	return TargetTags.HasAll(MustHaveTags) && !TargetTags.HasAny(MustNotHaveTags);
}
