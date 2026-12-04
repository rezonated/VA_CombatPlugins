// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "GameplayTagContainer.h"
#include "VA_AnimNotify_ComboEvent.generated.h"

// Sends EventTag to the owner's combo component through SendComboEvent
UCLASS()
class VA_COMBOSEQUENCER_API UVA_AnimNotify_ComboEvent : public UAnimNotify
{
	GENERATED_BODY()

public:
	UVA_AnimNotify_ComboEvent();

	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gameplay")
	FGameplayTag EventTag;
};
