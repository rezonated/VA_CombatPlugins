// Copyright (c) 2026 Vanan Andreas.

#include "Animation/AnimNotifies/VA_AnimNotify_ComboEvent.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "VA_ComboBlueprintLibrary.h"

UVA_AnimNotify_ComboEvent::UVA_AnimNotify_ComboEvent()
{
	bIsNativeBranchingPoint = true;
}

void UVA_AnimNotify_ComboEvent::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);

	if (UVA_ComboComponent* ComboComponent = UVA_ComboBlueprintLibrary::GetComboComponent(MeshComp ? MeshComp->GetOwner() : nullptr))
	{
		ComboComponent->SendComboEvent(EventTag);
	}
}
