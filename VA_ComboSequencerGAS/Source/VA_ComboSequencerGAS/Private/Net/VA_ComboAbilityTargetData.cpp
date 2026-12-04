// Copyright (c) 2026 Vanan Andreas.

#include "Net/VA_ComboAbilityTargetData.h"

#include "GameFramework/Actor.h"
#include "Graph/VA_GraphAsset.h"
#include "UObject/CoreNet.h"

FString FVA_ComboAbilityTargetData::ToString() const
{
	return FString::Printf(TEXT("FVA_ComboAbilityTargetData %s node %d step %u"), *GetNameSafe(Step.GraphAsset), static_cast<int32>(Step.Data.CurrentNodeIndex),
		static_cast<uint32>(Step.Data.StepId));
}

bool FVA_ComboAbilityTargetData::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	if (!Map)
	{
		bOutSuccess = false;
		return true;
	}

	UObject* GraphAsset = Step.GraphAsset;
	UObject* Target = Step.Target;
	bOutSuccess = Map->SerializeObject(Ar, UVA_GraphAsset::StaticClass(), GraphAsset);
	bOutSuccess &= Map->SerializeObject(Ar, AActor::StaticClass(), Target);

	// Only a step through a link to another graph has an origin asset, so other steps pay one bit for it
	UObject* OriginGraphAsset = Step.OriginGraphAsset;
	uint8 bHasOrigin = OriginGraphAsset ? 1 : 0;
	Ar.SerializeBits(&bHasOrigin, 1);
	if (bHasOrigin)
	{
		bOutSuccess &= Map->SerializeObject(Ar, UVA_GraphAsset::StaticClass(), OriginGraphAsset);
	}

	if (Ar.IsLoading())
	{
		Step.GraphAsset = Cast<UVA_GraphAsset>(GraphAsset);
		Step.OriginGraphAsset = bHasOrigin ? Cast<UVA_GraphAsset>(OriginGraphAsset) : nullptr;
		Step.Target = Cast<AActor>(Target);
	}

	bool bDataSuccess = true;
	Step.Data.NetSerialize(Ar, Map, bDataSuccess);
	bOutSuccess &= bDataSuccess;

	return true;
}

const FVA_ComboAbilityTargetData* FVA_ComboAbilityTargetData::Find(const FGameplayAbilityTargetDataHandle& Handle)
{
	for (int32 Index = 0; Index < Handle.Num(); ++Index)
	{
		const FGameplayAbilityTargetData* Data = Handle.Get(Index);
		if (Data && Data->GetScriptStruct() == StaticStruct())
		{
			return static_cast<const FVA_ComboAbilityTargetData*>(Data);
		}
	}

	return nullptr;
}
