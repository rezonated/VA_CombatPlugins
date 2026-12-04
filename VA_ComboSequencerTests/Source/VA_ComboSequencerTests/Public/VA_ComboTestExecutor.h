// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Execution/VA_ComboExecutor.h"
#include "Net/VA_ComboStep.h"
#include "VA_ComboTestExecutor.generated.h"

// Records the steps it is asked to execute and never plays anything. Tests set it with UVA_ComboComponent::SetExecutor, the component
// never selects it.
UCLASS()
class VA_COMBOSEQUENCERTESTS_API UVA_ComboTestExecutor : public UVA_ComboExecutor
{
	GENERATED_BODY()

public:
	//~ Begin UVA_ComboExecutor interface
	virtual int32 GetPriority() const override { return -1000; }
	virtual bool CanExecuteFor(const UVA_ComboComponent& Component) const override { return false; }
	virtual void OnComboAssetAdded(UVA_GraphAsset& Asset) override;
	virtual void OnComboAssetRemoved(UVA_GraphAsset& Asset) override;
	virtual EVA_NodeExecuteResult ExecuteNode(const FVA_ComboStep& Step) override;
	virtual void InterruptNode(float BlendOutTime) override
	{
		++NumInterrupts;
		LastInterruptBlendOutTime = BlendOutTime;
	}
	virtual void OnGraphLinked(const UVA_GraphAsset& Asset) override;
	//~ End UVA_ComboExecutor interface

	// Reports the node of the last executed step as ended. InterruptNode only counts, so a test calls Finish(true) for the interrupted end.
	void Finish(bool bInterrupted);

	// What ExecuteNode returns
	EVA_NodeExecuteResult NextResult = EVA_NodeExecuteResult::Started;

	// Every step ExecuteNode received, in order
	UPROPERTY(Transient)
	TArray<FVA_ComboStep> ExecutedSteps;

	// Every OnComboAssetAdded (bAdded true) and OnComboAssetRemoved call, in order
	struct FAssetEvent
	{
		TWeakObjectPtr<UVA_GraphAsset> Asset;
		bool bAdded = false;
	};
	TArray<FAssetEvent> AssetEvents;

	int32 NumInterrupts = 0;

	// The asset of every OnGraphLinked call, in order
	TArray<TWeakObjectPtr<const UVA_GraphAsset>> LinkedAssets;

	// The BlendOutTime of the last InterruptNode call
	float LastInterruptBlendOutTime = 0.f;
};
