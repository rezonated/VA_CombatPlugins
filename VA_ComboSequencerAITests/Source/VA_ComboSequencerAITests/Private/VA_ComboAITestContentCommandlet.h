// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "VA_ComboAITestContentCommandlet.generated.h"

// Recreates ST_VA_AI_RunCombo under /VA_ComboSequencerAITests/Generated/ and saves it: a StateTree for UStateTreeAIComponent whose root
// state runs Find Target, and Run Combo with CG_VA_Auto at the found target. The root state has no transition, so it starts again when the
// run ends and the AI attacks in a loop. The AI Gauntlet scenario runs it. Run it in a fresh process with -run=VA_ComboAITestContent, after
// the VA_ComboTestContent commandlet has made CG_VA_Auto.
UCLASS()
class UVA_ComboAITestContentCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UVA_ComboAITestContentCommandlet();

	//~ Begin UCommandlet interface
	virtual int32 Main(const FString& Params) override;
	//~ End UCommandlet interface
};
