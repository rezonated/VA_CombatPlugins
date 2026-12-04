// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Payloads/VA_ComboPayload.h"
#include "VA_ComboTestPayload.generated.h"

class AActor;
class UWorld;

// Records each run in a log the payload tests read
UCLASS(meta = (DisplayName = "Test Payload"))
class VA_COMBOSEQUENCERTESTRUNTIME_API UVA_ComboTestPayload : public UVA_ComboPayload
{
	GENERATED_BODY()

public:
	struct FRun
	{
		FName Label;
		TWeakObjectPtr<const UWorld> World;
		TWeakObjectPtr<const AActor> Target;
		int32 NodeIndex = INDEX_NONE;
		int32 ChargeLevel = 0;
		float RuleHoldTime = 0.f;
		EVA_ComboPayloadRole Role = EVA_ComboPayloadRole::Authority;
		FHitResult HitResult;
	};

	// Every run in this process, oldest first. Tests reset it.
	static TArray<FRun>& GetRuns();

	// Runs of Label in World, or in any world when World is null
	static int32 CountRuns(FName Label, const UWorld* World = nullptr);

	virtual void Execute_Implementation(const FVA_ComboPayloadContext& Context) const override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Payload")
	FName Label;
};
