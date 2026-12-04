// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboTestExecutor.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Graph/VA_GraphAsset.h"

void UVA_ComboTestExecutor::OnComboAssetAdded(UVA_GraphAsset& Asset)
{
	AssetEvents.Add({&Asset, true});
}

void UVA_ComboTestExecutor::OnComboAssetRemoved(UVA_GraphAsset& Asset)
{
	AssetEvents.Add({&Asset, false});
}

void UVA_ComboTestExecutor::OnGraphLinked(const UVA_GraphAsset& Asset)
{
	LinkedAssets.Add(&Asset);
}

EVA_NodeExecuteResult UVA_ComboTestExecutor::ExecuteNode(const FVA_ComboStep& Step)
{
	ExecutedSteps.Add(Step);
	return NextResult;
}

void UVA_ComboTestExecutor::Finish(bool bInterrupted)
{
	if (!ExecutedSteps.IsEmpty())
	{
		GetComponent()->HandleNodeFinished(ExecutedSteps.Last().Data.StepId, bInterrupted);
	}
}
