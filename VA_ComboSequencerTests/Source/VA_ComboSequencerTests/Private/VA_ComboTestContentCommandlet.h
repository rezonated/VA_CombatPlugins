// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "VA_ComboTestContentCommandlet.generated.h"

// Recreates every test asset under /VA_ComboSequencerTests/Generated/ and saves it: input actions, the mapping context, the montages and the
// combo graphs. Run it in a fresh process with -run=VA_ComboTestContent. It logs one summary line per asset. With -OnlyMissing it saves only
// the assets that have no file yet and leaves the others as they are.
UCLASS()
class UVA_ComboTestContentCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UVA_ComboTestContentCommandlet();

	//~ Begin UCommandlet interface
	virtual int32 Main(const FString& Params) override;
	//~ End UCommandlet interface
};
