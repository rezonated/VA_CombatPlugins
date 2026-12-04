// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/WeakObjectPtr.h"
#include "VA_TraceTypes.h"

class AActor;
class IConsoleVariable;
class UAnimMontage;
class UPrimitiveComponent;

// Helpers that the tracer tests and the packaged stress scene share. They use runtime engine calls only, so they also work in a cooked game.
namespace VA_TracerTesting
{
	// Every tracer hit, through UVA_TracerComponent::OnAnyHit, while it lives
	struct VA_TRACERTESTRUNTIME_API FTracerHitLog
	{
		struct FEntry
		{
			TWeakObjectPtr<AActor> Actor;
			TWeakObjectPtr<UPrimitiveComponent> Component;
			FVector ImpactPoint = FVector::ZeroVector;
			int32 ShapeIndex = INDEX_NONE;
			int32 WindowId = INDEX_NONE;
			uint32 TargetId = 0;
			bool bFirstHitOfWindow = false;
		};

		TArray<FEntry> Entries;

		FTracerHitLog();
		~FTracerHitLog();
		FTracerHitLog(const FTracerHitLog&) = delete;
		FTracerHitLog& operator=(const FTracerHitLog&) = delete;

		int32 CountHits(const AActor* Actor) const;

		// The first hit of Actor, or nullptr
		const FEntry* FindFirst(const AActor* Actor) const;

	private:
		FDelegateHandle Handle;
	};

	// Sets a console variable while it lives
	struct VA_TRACERTESTRUNTIME_API FScopedConsoleValue
	{
		FScopedConsoleValue(const TCHAR* Name, int32 Value);
		~FScopedConsoleValue();
		FScopedConsoleValue(const FScopedConsoleValue&) = delete;
		FScopedConsoleValue& operator=(const FScopedConsoleValue&) = delete;

	private:
		IConsoleVariable* Variable = nullptr;
		FString Previous;
	};

	VA_TRACERTESTRUNTIME_API FVA_TraceShapeSettings MakeShape(
		EVA_TraceShape Type, FName ComponentTag, FName StartSocket, FName EndSocket = NAME_None, float Radius = 5.f);

	// Settings with one shape, sweeping for pawns
	VA_TRACERTESTRUNTIME_API FVA_TraceSettings MakeSettings(const FVA_TraceShapeSettings& Shape);

	// A transient montage of the mannequin's forward jog without blends. nullptr when the sandbox's mannequin content is missing.
	VA_TRACERTESTRUNTIME_API UAnimMontage* MakeJogMontage();

	// MakeJogMontage with a VA Trace Window notify state from StartFraction to EndFraction of its length
	VA_TRACERTESTRUNTIME_API UAnimMontage* MakeTraceMontage(
		float StartFraction, float EndFraction, const FVA_TraceSettings& Settings, FGameplayTag WindowTag = FGameplayTag());

	// The start and end of the montage's first VA Trace Window. False when it has none.
	VA_TRACERTESTRUNTIME_API bool GetTraceWindowTimes(const UAnimMontage& Montage, float& OutStart, float& OutEnd);
} // namespace VA_TracerTesting
