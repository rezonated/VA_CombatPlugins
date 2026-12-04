// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboAIObserverController.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "VA_ComboAIServerController.h"
#include "VA_ComboTestCharacter.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VA_ComboAIObserverController)

namespace VA_ComboAIObserverControllerPrivate
{
	constexpr double SettleSeconds = 2.0;
} // namespace VA_ComboAIObserverControllerPrivate

void UVA_ComboAIObserverController::OnInit()
{
	Super::OnInit();

	// With the setting on, GAS starts a montage again on a simulated proxy when an update saying the montage still plays arrives after the
	// local copy began its own blend-out (VA_ComboAI in VA_ComboGauntletTests.cs). The role sets it here because a Shipping game ignores -ini
	// arguments. GAS registers the variable when its module loads, so it is missing without GAS.
	if (IConsoleVariable* AllowRestart = IConsoleManager::Get().FindConsoleVariable(TEXT("AbilitySystem.AllowSimulatedMontageRestart")))
	{
		AllowRestart->Set(false, ECVF_SetByCode);
	}
}

void UVA_ComboAIObserverController::TickRole(double Now)
{
	using namespace VA_ComboAIGauntlet;

	const AVA_ComboTestCharacter* LocalCharacter = GetLocalCharacter();
	if (!LocalCharacter)
	{
		return;
	}

	for (TActorIterator<AVA_ComboTestCharacter> It(GetWorld()); It; ++It)
	{
		const AVA_ComboTestCharacter* Character = *It;
		if (Character != LocalCharacter && !Character->GetPlayerState()
			&& !AIPawns.ContainsByPredicate([Character](const FWatchedPawn& Watched) { return Watched.Pawn.Get() == Character; }))
		{
			FWatchedPawn& Watched = AIPawns.AddDefaulted_GetRef();
			Watched.Pawn = *It;
			Watched.Name = Character->GetName();
			Report(TEXT("ai_pawn"), Watched.Name);
		}
	}

	for (FWatchedPawn& Watched : AIPawns)
	{
		const AVA_ComboTestCharacter* Pawn = Watched.Pawn.Get();
		if (!Pawn || Pawn->GetMontageStarts().Num() == Watched.NumMontageStarts)
		{
			continue;
		}

		const TArray<AVA_ComboTestCharacter::FMontageStart>& Starts = Pawn->GetMontageStarts();
		for (int32 Index = Watched.NumMontageStarts; Index < Starts.Num(); ++Index)
		{
			const FName Montage = Starts[Index].MontageName;
			if (Montage == Watched.LastMontage)
			{
				++Watched.NumRestarts;
				continue;
			}
			if (!Watched.PreviousMontage.IsNone() && Montage != Watched.PreviousMontage)
			{
				++Watched.NumOutOfOrder;
			}
			Watched.PreviousMontage = Watched.LastMontage;
			Watched.LastMontage = Montage;
		}
		Watched.NumMontageStarts = Starts.Num();
		Watched.MontageStarts = VA_ComboAIGauntlet::DescribeMontageStarts(*Pawn);
	}

	if (DoneTime < 0.0 && HasMarker(TEXT("ai_done")))
	{
		DoneTime = Now;
	}
	if (DoneTime < 0.0 || Now - DoneTime < VA_ComboAIObserverControllerPrivate::SettleSeconds)
	{
		return;
	}

	bool bPassed = AIPawns.Num() == NumPawns;
	for (const FWatchedPawn& Watched : AIPawns)
	{
		bPassed &= Watched.NumMontageStarts >= RunsPerPawn * StepsPerRun && Watched.NumRestarts == 0 && Watched.NumOutOfOrder == 0;
	}
	Finish(bPassed ? 0 : 1, TEXT("ai: 2 AI pawns, each with at least 6 montage starts that alternate A and B, and no restart"));
}

void UVA_ComboAIObserverController::ReportResults()
{
	TArray<FString> Starts;
	for (const FWatchedPawn& Watched : AIPawns)
	{
		Starts.Add(FString::Printf(
			TEXT("%s %d starts, %d restarts, %d out of order"), *Watched.Name, Watched.NumMontageStarts, Watched.NumRestarts, Watched.NumOutOfOrder));
	}
	Report(TEXT("ai_montage_starts"), FString::Join(Starts, TEXT(", ")));
	for (const FWatchedPawn& Watched : AIPawns)
	{
		Report(TEXT("ai_montages"), FString::Printf(TEXT("%s %s"), *Watched.Name, *Watched.MontageStarts));
	}
}
