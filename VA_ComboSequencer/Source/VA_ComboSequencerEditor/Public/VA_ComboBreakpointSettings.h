// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "VA_ComboBreakpointSettings.generated.h"

class UVA_GraphAsset;

USTRUCT()
struct FVA_BreakpointRecords
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FGuid> NodeGuids;
};

// Per-user combo graph breakpoints, keyed by asset path. Node guids are UVA_GraphNodeInfoBase::NodeGuid.
UCLASS(config = EditorPerProjectUserSettings)
class VA_COMBOSEQUENCEREDITOR_API UVA_ComboBreakpointSettings : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(config)
	TMap<FString, FVA_BreakpointRecords> BreakpointMap;

	static UVA_ComboBreakpointSettings* Get();

	bool HasBreakpoint(const UVA_GraphAsset& Asset, const FGuid& NodeGuid) const;

	// These save the config file when they change it
	void ToggleBreakpoint(const UVA_GraphAsset& Asset, const FGuid& NodeGuid);
	void RemoveBreakpoint(const UVA_GraphAsset& Asset, const FGuid& NodeGuid);

	// Removes guids that no longer belong to a node of the asset
	void RemoveStaleBreakpoints(const UVA_GraphAsset& Asset);

	// Removes records whose asset package no longer exists
	void RemoveMissingAssets();
};
