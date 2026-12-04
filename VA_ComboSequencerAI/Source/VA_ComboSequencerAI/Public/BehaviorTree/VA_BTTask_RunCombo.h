// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTTaskNode.h"
#include "BehaviorTree/BehaviorTreeTypes.h"
#include "GameplayTagContainer.h"
#include "VA_BTTask_RunCombo.generated.h"

class UVA_GraphAsset;

// Starts a combo graph on the controlled pawn's VA_ComboComponent and succeeds when the run ends, however it ends. Fails when the pawn has
// no combo component or the run does not start, for example while another graph runs. An abort stops the graph. An AI attacks only with a
// target: the actor in TargetKey, or the component's current target.
UCLASS(meta = (DisplayName = "Run Combo"))
class VA_COMBOSEQUENCERAI_API UVA_BTTask_RunCombo : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UVA_BTTask_RunCombo(const FObjectInitializer& ObjectInitializer);

	// Started when set, otherwise the first registered combo asset with ComboTag
	UPROPERTY(EditAnywhere, Category = "Combo")
	TObjectPtr<UVA_GraphAsset> ComboAsset = nullptr;

	UPROPERTY(EditAnywhere, Category = "Combo")
	FGameplayTag ComboTag;

	// An actor key. The actor it holds becomes the combo's current target before the start.
	UPROPERTY(EditAnywhere, Category = "Combo")
	FBlackboardKeySelector TargetKey;

	virtual void InitializeFromAsset(UBehaviorTree& Asset) override;
	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual EBTNodeResult::Type AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual void OnTaskFinished(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTNodeResult::Type TaskResult) override;
	virtual uint16 GetInstanceMemorySize() const override;
	virtual void InitializeMemory(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTMemoryInit::Type InitType) const override;
	virtual void CleanupMemory(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTMemoryClear::Type CleanupType) const override;
	virtual FString GetStaticDescription() const override;
};
