// Copyright (c) 2026 Vanan Andreas.

#include "Graph/TransitionValidators/VA_TransitionValidator_TargetDist.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "GameFramework/Actor.h"

bool UVA_TransitionValidator_TargetDist::ValidateTransition_Implementation(const UVA_ComboComponent* Component) const
{
	if (!Super::ValidateTransition_Implementation(Component))
	{
		return false;
	}

	const AActor* Target = Component ? Component->GetCurrentTarget() : nullptr;
	if (!IsValid(Target) || !Component->GetOwner())
	{
		return false;
	}

	if (MaxDistance < 0)
	{
		return true;
	}

	const double DistanceSquared = FVector::DistSquared(Component->GetOwner()->GetActorLocation(), Target->GetActorLocation());
	return DistanceSquared <= FMath::Square(MaxDistance);
}
