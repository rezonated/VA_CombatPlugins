// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboObserverController.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "VA_ComboTestCharacter.h"

namespace VA_ComboObserverControllerPrivate
{
	constexpr int32 SmokeMontageStarts = 15;
	constexpr double SmokeSettleSeconds = 2.0;
	constexpr double LateJoinDelaySeconds = 2.0;
	constexpr double LateJoinWaitSeconds = 10.0;

	// A first start at or below this montage position counts as a start from the beginning
	constexpr float StartPositionTolerance = 0.01f;
} // namespace VA_ComboObserverControllerPrivate

AVA_ComboTestCharacter* UVA_ComboObserverController::FindAttackerPawn() const
{
	const AVA_ComboTestCharacter* LocalCharacter = GetLocalCharacter();
	if (!LocalCharacter)
	{
		return nullptr;
	}

	for (TActorIterator<AVA_ComboTestCharacter> It(GetWorld()); It; ++It)
	{
		if (*It != LocalCharacter && !It->IsLocallyControlled())
		{
			return *It;
		}
	}
	return nullptr;
}

void UVA_ComboObserverController::TickRole(double Now)
{
	using namespace VA_ComboObserverControllerPrivate;

	if (Scenario == EVA_ComboGauntletScenario::LateJoin && !bConnected)
	{
		if (ConnectTime < 0.0 && HasMarker(TEXT("attacker_started")))
		{
			ConnectTime = Now + LateJoinDelaySeconds;
		}

		UWorld* World = GetWorld();
		if (ConnectTime >= 0.0 && Now >= ConnectTime && World)
		{
			bConnected = true;
			Report(TEXT("connect_time"), FString::Printf(TEXT("%.3f"), Now));
			GEngine->Exec(World, TEXT("open 127.0.0.1:7777"));
		}
		return;
	}

	if (!AttackerPawn.IsValid() && FirstStartPosition < 0.f)
	{
		AttackerPawn = FindAttackerPawn();
		if (AttackerPawn.IsValid())
		{
			Report(TEXT("attacker_pawn"), AttackerPawn->GetName());
			if (Scenario == EVA_ComboGauntletScenario::Smoke)
			{
				WriteMarker(TEXT("observer_ready"));
			}
		}
	}

	if (const AVA_ComboTestCharacter* Pawn = AttackerPawn.Get())
	{
		// Recorded at the pawn's BeginPlay, which a client's world holds back until the game state's ReplicatedHasBegunPlay arrives
		if (!bJoinRecorded && Pawn->HasActorBegunPlay())
		{
			JoinPlayback = Pawn->GetJoinPlayback();
			bJoinRecorded = true;
		}

		const TArray<AVA_ComboTestCharacter::FMontageStart>& Starts = Pawn->GetMontageStarts();
		NumMontageStarts = Starts.Num();
		if (!Starts.IsEmpty() && FirstStartPosition < 0.f)
		{
			FirstStartPosition = Starts[0].Position;
			FirstStartMontage = Starts[0].MontageName;
			bFirstStartJoined = Starts[0].bBeforeBeginPlay;
			FirstStartTime = Now;
		}
	}

	if (Scenario == EVA_ComboGauntletScenario::Smoke)
	{
		if (DoneTime < 0.0 && HasMarker(TEXT("attacker_done")))
		{
			DoneTime = Now;
		}
		if (DoneTime >= 0.0 && Now - DoneTime >= SmokeSettleSeconds)
		{
			Finish(NumMontageStarts >= SmokeMontageStarts ? 0 : 1, TEXT("smoke: at least 15 montage starts on the attacker's pawn"));
		}
		return;
	}

	// LateJoin
	if (!bJoinRecorded)
	{
		return;
	}

	// With the GAS bridge the core plugin replicates no playback, so JoinPlayback has none. GAS starts the montage at 0 and moves it to the
	// server's position only when they differ by more than 0.1 s, so this rule then checks only that montages start after the join. The GAS
	// tests' LateJoinPosition checks the position.
	const bool bJoinedPlaying = JoinPlayback.PlayedTime >= 0.f;
	const bool bPassed = bJoinedPlaying ? bFirstStartJoined && FirstStartMontage == JoinPlayback.MontageName
											  && FirstStartPosition >= JoinPlayback.PlayedTime - StartPositionTolerance
										: FirstStartPosition > StartPositionTolerance || NumMontageStarts >= 2;
	if (bPassed || (FirstStartTime >= 0.0 && Now - FirstStartTime >= LateJoinWaitSeconds))
	{
		WriteMarker(TEXT("observer_done"));
		Finish(bPassed ? 0 : 1,
			bJoinedPlaying
				? TEXT("late join: the pawn's first replication starts its montage at least as far in as the server's")
				: TEXT("late join without an active montage in the pawn's first replication: the first start is past position 0, or a later start follows"));
	}
}

void UVA_ComboObserverController::ReportResults()
{
	Report(TEXT("montage_starts"), NumMontageStarts);
	Report(TEXT("first_start_position"), FString::Printf(TEXT("%.3f"), FirstStartPosition));
	Report(TEXT("first_start_joined"), bFirstStartJoined ? 1 : 0);
	Report(TEXT("join_played_time"), FString::Printf(TEXT("%.3f"), JoinPlayback.PlayedTime));
}
