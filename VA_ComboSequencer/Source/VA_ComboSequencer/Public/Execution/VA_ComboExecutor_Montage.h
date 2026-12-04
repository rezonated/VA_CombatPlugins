// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Execution/VA_ComboExecutor.h"
#include "Execution/VA_ComboNodePlayback.h"
#include "VA_ComboExecutor_Montage.generated.h"

class UAnimInstance;
class UAnimMontage;

// Native executor. Plays the node montage on the owner's anim instance at the node Speed. A node without montage completes immediately.
UCLASS()
class VA_COMBOSEQUENCER_API UVA_ComboExecutor_Montage : public UVA_ComboExecutor
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;
	virtual EVA_NodeExecuteResult ExecuteNode(const FVA_ComboStep& Step) override;
	virtual void InterruptNode(float BlendOutTime) override;
	virtual void PlayRemoteStep(const FVA_ComboStep& Step) override;

private:
	EVA_NodeExecuteResult PlayStep(const FVA_ComboStep& Step, bool bAuthority);
	void HandleMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, uint8 StepId);
	UAnimInstance* GetAnimInstance() const;

	// Stops the active montage without reporting it, over BlendOutTime seconds, or its own blend-out time when negative
	void EndActiveNode(float BlendOutTime = -1.f);

	FVA_ComboNodePlayback Playback;
	TWeakObjectPtr<UAnimMontage> ActiveMontage;
	uint8 ActiveStepId = 0;
	bool bNodeActive = false;
};
