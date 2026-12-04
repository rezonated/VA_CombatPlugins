// Copyright (c) 2026 Vanan Andreas.

#include "Graph/TransitionValidators/VA_TransitionValidator.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "GameFramework/Pawn.h"

bool UVA_TransitionValidator::ValidateTransition_Implementation(const UVA_ComboComponent* Component) const
{
	if (const APawn* OwningPawn = Component ? Cast<APawn>(Component->GetOwner()) : nullptr)
	{
		const bool bIsPlayer = OwningPawn->IsPlayerControlled();

		if (bIsPlayer && !bPlayer)
		{
			return false;
		}
		else if (!bIsPlayer && !bAI)
		{
			return false;
		}
	}

	return true;
}
