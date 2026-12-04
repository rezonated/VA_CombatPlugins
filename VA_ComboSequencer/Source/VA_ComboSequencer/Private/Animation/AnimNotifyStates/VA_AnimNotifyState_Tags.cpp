// Copyright (c) 2026 Vanan Andreas.

#include "Animation/AnimNotifyStates/VA_AnimNotifyState_Tags.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "VA_ComboBlueprintLibrary.h"

void UVA_AnimNotifyState_Tags::NotifyBegin(
	USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	if (UVA_ComboComponent* ComboComponent = UVA_ComboBlueprintLibrary::GetComboComponent(MeshComp ? MeshComp->GetOwner() : nullptr))
	{
		for (const FGameplayTag& Tag : Tags)
		{
			ComboComponent->AddLooseTag(Tag);
		}
	}
}

void UVA_AnimNotifyState_Tags::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);

	if (UVA_ComboComponent* ComboComponent = UVA_ComboBlueprintLibrary::GetComboComponent(MeshComp ? MeshComp->GetOwner() : nullptr))
	{
		for (const FGameplayTag& Tag : Tags)
		{
			ComboComponent->RemoveLooseTag(Tag);
		}
	}
}
