// Copyright (c) 2026 Vanan Andreas.

#include "VA_GraphAssetFactory.h"

#include "Graph/VA_GraphAsset.h"

UVA_GraphAssetFactory::UVA_GraphAssetFactory()
{
	SupportedClass = UVA_GraphAsset::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* UVA_GraphAssetFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UVA_GraphAsset>(InParent, InClass, InName, Flags);
}
