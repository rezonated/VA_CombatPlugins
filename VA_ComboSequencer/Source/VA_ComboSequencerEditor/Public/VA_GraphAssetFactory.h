// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "VA_GraphAssetFactory.generated.h"

UCLASS()
class VA_COMBOSEQUENCEREDITOR_API UVA_GraphAssetFactory : public UFactory
{
	GENERATED_BODY()

public:
	UVA_GraphAssetFactory();

	//~ Begin UFactory interface
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual FString GetDefaultNewAssetName() const override { return TEXT("NewComboAsset"); }
	//~ End UFactory interface
};
