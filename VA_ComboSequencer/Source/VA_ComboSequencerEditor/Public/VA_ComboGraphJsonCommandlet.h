// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "VA_ComboGraphJsonCommandlet.generated.h"

// Exports and imports combo graphs as JSON. Relative paths start at the project folder.
//   -run=VA_ComboGraphJson -export=<asset or folder> -out=<dir>                 writes <dir>/<AssetName>.json for each combo graph
//   -run=VA_ComboGraphJson -import=<file> -asset=<package path> [-remap=from=to] replaces or creates the asset and saves it
// -remap takes pairs separated by commas. Returns 0 on success, 1 on an error.
UCLASS()
class VA_COMBOSEQUENCEREDITOR_API UVA_ComboGraphJsonCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UVA_ComboGraphJsonCommandlet();

	//~ Begin UCommandlet interface
	virtual int32 Main(const FString& Params) override;
	//~ End UCommandlet interface
};
