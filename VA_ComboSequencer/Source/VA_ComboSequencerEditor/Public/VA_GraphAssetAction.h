// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "AssetTypeActions_Base.h"

class VA_COMBOSEQUENCEREDITOR_API FVA_GraphAssetAction : public FAssetTypeActions_Base
{
public:
	explicit FVA_GraphAssetAction(EAssetTypeCategories::Type InAssetCategory) : AssetCategory(InAssetCategory) {}

	//~ Begin IAssetTypeActions interface
	virtual FText GetName() const override;
	virtual FColor GetTypeColor() const override { return FColor::Cyan; }
	virtual UClass* GetSupportedClass() const override;
	virtual void OpenAssetEditor(const TArray<UObject*>& InObjects, TSharedPtr<IToolkitHost> EditWithinLevelEditor = TSharedPtr<IToolkitHost>()) override;

	// Export JSON, Copy as JSON and Import JSON in the Content Browser's context menu
	virtual void GetActions(const TArray<UObject*>& InObjects, FToolMenuSection& Section) override;
	virtual uint32 GetCategories() override { return AssetCategory; }
	//~ End IAssetTypeActions interface

private:
	EAssetTypeCategories::Type AssetCategory;
};
