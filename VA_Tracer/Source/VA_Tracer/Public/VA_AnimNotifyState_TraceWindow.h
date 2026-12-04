// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "GameplayTagContainer.h"
#include "VA_TraceTypes.h"
#include "VA_AnimNotifyState_TraceWindow.generated.h"

// A trace window while the notify state is active. The actor's UVA_TracerComponent sweeps it.
UCLASS(meta = (DisplayName = "VA Trace Window"))
class VA_TRACER_API UVA_AnimNotifyState_TraceWindow : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	// Comes with each hit of the window
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trace")
	FGameplayTag WindowTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trace")
	FVA_TraceSettings Settings;

	virtual void NotifyBegin(
		USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;
};
