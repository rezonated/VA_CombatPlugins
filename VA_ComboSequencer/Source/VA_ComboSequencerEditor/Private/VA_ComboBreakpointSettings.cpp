// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboBreakpointSettings.h"

#include "Graph/VA_GraphAsset.h"
#include "Misc/PackageName.h"

UVA_ComboBreakpointSettings* UVA_ComboBreakpointSettings::Get()
{
	return GetMutableDefault<UVA_ComboBreakpointSettings>();
}

bool UVA_ComboBreakpointSettings::HasBreakpoint(const UVA_GraphAsset& Asset, const FGuid& NodeGuid) const
{
	// Skips building the path string while no breakpoint exists
	if (BreakpointMap.IsEmpty() || !NodeGuid.IsValid())
	{
		return false;
	}

	const FVA_BreakpointRecords* Records = BreakpointMap.Find(Asset.GetPathName());
	return Records && Records->NodeGuids.Contains(NodeGuid);
}

void UVA_ComboBreakpointSettings::ToggleBreakpoint(const UVA_GraphAsset& Asset, const FGuid& NodeGuid)
{
	if (!NodeGuid.IsValid())
	{
		return;
	}

	TArray<FGuid>& NodeGuids = BreakpointMap.FindOrAdd(Asset.GetPathName()).NodeGuids;
	if (NodeGuids.Remove(NodeGuid) == 0)
	{
		NodeGuids.Add(NodeGuid);
	}
	else if (NodeGuids.IsEmpty())
	{
		BreakpointMap.Remove(Asset.GetPathName());
	}

	SaveConfig();
}

void UVA_ComboBreakpointSettings::RemoveBreakpoint(const UVA_GraphAsset& Asset, const FGuid& NodeGuid)
{
	const FString AssetPath = Asset.GetPathName();
	FVA_BreakpointRecords* Records = BreakpointMap.Find(AssetPath);
	if (!Records || Records->NodeGuids.Remove(NodeGuid) == 0)
	{
		return;
	}

	if (Records->NodeGuids.IsEmpty())
	{
		BreakpointMap.Remove(AssetPath);
	}

	SaveConfig();
}

void UVA_ComboBreakpointSettings::RemoveStaleBreakpoints(const UVA_GraphAsset& Asset)
{
	const FString AssetPath = Asset.GetPathName();
	FVA_BreakpointRecords* Records = BreakpointMap.Find(AssetPath);
	if (!Records)
	{
		return;
	}

	const int32 NumRemoved = Records->NodeGuids.RemoveAll([&Asset](const FGuid& Guid) { return Asset.FindNodeIndexByGuid(Guid) == INDEX_NONE; });
	if (NumRemoved == 0)
	{
		return;
	}

	if (Records->NodeGuids.IsEmpty())
	{
		BreakpointMap.Remove(AssetPath);
	}

	SaveConfig();
}

void UVA_ComboBreakpointSettings::RemoveMissingAssets()
{
	// Keys are object paths, DoesPackageExist expects the package name
	const int32 NumBefore = BreakpointMap.Num();
	for (auto It = BreakpointMap.CreateIterator(); It; ++It)
	{
		if (It.Value().NodeGuids.IsEmpty() || !FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(It.Key())))
		{
			It.RemoveCurrent();
		}
	}

	if (BreakpointMap.Num() != NumBefore)
	{
		SaveConfig();
	}
}
