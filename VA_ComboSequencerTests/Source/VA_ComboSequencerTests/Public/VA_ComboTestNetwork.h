// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "ActorComponents/VA_ComboComponent.h"
#include "Components/PIENetworkComponent.h"
#include "Engine/NetConnection.h"
#include "EngineUtils.h"
#include "UObject/StrongObjectPtr.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestListener.h"
#include "VA_ComboTestPIE.h"
#include "VA_ComboTestStress.h"
#include "VA_ComboTestWorld.h"

#if ENABLE_PIE_NETWORK_TEST

namespace VA_ComboTests
{
	using FNetState = FBasePIENetworkComponentState;

	inline constexpr int32 Client1 = 0;
	inline constexpr int32 Client2 = 1;

	// The phases of RunNetCost in seconds, and client 1's press interval while it attacks
	inline constexpr double NetCostSettleSeconds = 1.0;
	inline constexpr double NetCostIdleSeconds = 3.0;
	inline constexpr double NetCostAttackSeconds = 6.0;
	inline constexpr double NetCostPressInterval = 0.2;

	// Base of the network test classes: a PIE session of GameModeType with a dedicated server and two clients, on the replication system bIris
	// selects. Client 1 possesses P1. Each test starts with both clients' pawns ready for input and a listener per role.
	template <typename Derived, typename AsserterType, bool bIris, typename GameModeType> struct TComboNetTest : public TTest<Derived, AsserterType>
	{
		FPIENetworkComponent<FNetState> Network{this->TestRunner, this->TestCommandBuilder, this->bInitializing};

		// The server's P1, client 1's P1 and client 2's P1
		TStrongObjectPtr<UVA_ComboTestListener> ServerListener;
		TStrongObjectPtr<UVA_ComboTestListener> OwnerListener;
		TStrongObjectPtr<UVA_ComboTestListener> ObserverListener;

		virtual void Setup() override
		{
			bPreviousIris = SetIrisReplication(bIris);
			PrepareSession(this->TestRunner->GetTestContext());

			// The component opens a new map after its state restorer marked the previous editor world as loaded. The new world's name is not
			// stable for networking, so every replicated actor's level reference would log a warning.
			PreBeginPIEHandle = FEditorDelegates::PreBeginPIE.AddLambda(
				[this](bool)
				{
					UWorld* EditorWorld = GEditor->GetEditorWorldContext().World();
					if (EditorWorld && !EditorWorld->HasAnyFlags(RF_WasLoaded))
					{
						EditorWorld->SetFlags(RF_WasLoaded);
						FlaggedEditorWorld = EditorWorld;
					}
				});

			ServerListener.Reset(NewObject<UVA_ComboTestListener>());
			OwnerListener.Reset(NewObject<UVA_ComboTestListener>());
			ObserverListener.Reset(NewObject<UVA_ComboTestListener>());

			FNetworkComponentBuilder<FNetState>().WithClients(2).AsDedicatedServer().WithGameMode(GameModeType::StaticClass()).Build(Network);
			Network
				.UntilServer(TEXT("Await the server pawns"),
					[](FNetState& State) { return IsReadyOnServer(GetServerCharacter(State, Client1)) && IsReadyOnServer(GetServerCharacter(State, Client2)); })
				.UntilClients(TEXT("Await the client pawns"),
					[](FNetState& State)
					{
						const AVA_ComboTestCharacter* Other = GetOtherCharacter(State.World);
						return IsReadyForInput(GetLocalCharacter(State.World)) && Other && Other->HasActorBegunPlay();
					})
				.ThenServer([this](FNetState& State) { ServerListener->Listen(*ServerCombo(State)); })
				.ThenClient(Client1, [this](FNetState& State) { OwnerListener->Listen(*OwnerCombo(State)); })
				.ThenClient(Client2, [this](FNetState& State) { ObserverListener->Listen(*ObserverCombo(State)); });
		}

		virtual void TearDown() override
		{
			// Ends running graphs while the clients are connected. An ability a client cancels at teardown has no connection for its RPC.
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.WorldType != EWorldType::PIE || !Context.World())
				{
					continue;
				}

				for (TActorIterator<AVA_ComboTestCharacter> It(Context.World()); It; ++It)
				{
					It->GetComboComponent()->StopGraph();
				}
			}

			FEditorDelegates::PreBeginPIE.Remove(PreBeginPIEHandle);
			if (UWorld* EditorWorld = FlaggedEditorWorld.Get())
			{
				EditorWorld->ClearFlags(RF_WasLoaded);
			}
			SetIrisReplication(bPreviousIris);
			if (bSendStepsEarlySet)
			{
				SetSendStepsEarly(bPreviousSendStepsEarly);
			}
			if (bClaimLongHoldsSet)
			{
				SetClaimLongHolds(bPreviousClaimLongHolds);
			}
			RestoreSession();
		}

		// Before the session starts, for the case CaseName
		virtual void PrepareSession(const FString& CaseName) {}

		// At teardown, also after a failure
		virtual void RestoreSession() {}

		void SendStepsEarly()
		{
			const bool bPrevious = SetSendStepsEarly(true);
			if (!bSendStepsEarlySet)
			{
				bPreviousSendStepsEarly = bPrevious;
				bSendStepsEarlySet = true;
			}
		}

		// The variable is process-wide, and only a driver reads it, so in these sessions only client 1's charges claim
		void ClaimLongHolds()
		{
			const bool bPrevious = SetClaimLongHolds(true);
			if (!bClaimLongHoldsSet)
			{
				bPreviousClaimLongHolds = bPrevious;
				bClaimLongHoldsSet = true;
			}
		}

		// Client 1 attacks with CG_VA_Basic for 6 s, after 1 s to settle and 3 s without attacks, pressing every 0.2 s and starting the graph when
		// no run is active. The server's connections to client 1 and client 2 count the bytes of each phase. Writes the steps per second, the bytes
		// per accepted step and per second above the idle rate, and the idle rates to NetCost.csv.
		void RunNetCost()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			const FTimespan PhaseTimeout = FTimespan::FromSeconds(NetCostAttackSeconds + 30.0);
			Network.ThenServer([this](FNetState& State) { CostIdleStart = SampleNetCost(State); })
				.UntilServer(
					TEXT("the session settles"),
					[this](FNetState& State) { return State.World->GetTimeSeconds() - CostIdleStart.Time >= NetCostSettleSeconds; }, PhaseTimeout)
				.ThenServer([this](FNetState& State) { CostIdleStart = SampleNetCost(State); })
				.UntilServer(
					TEXT("3 s without attacks"), [this](FNetState& State) { return State.World->GetTimeSeconds() - CostIdleStart.Time >= NetCostIdleSeconds; },
					PhaseTimeout)
				.ThenServer([this](FNetState& State) { CostAttackStart = SampleNetCost(State); })
				.ThenClient(Client1,
					[this](FNetState& State)
					{
						CostInput = MakeUnique<FComboInputActions>(GetLocalCharacter(State.World));
						CostClientStart = State.World->GetTimeSeconds();
						CostNextPress = CostClientStart;
					})
				.UntilClient(
					TEXT("client 1 attacks for 6 s"), Client1,
					[this, Basic](FNetState& State)
					{
						const double Now = State.World->GetTimeSeconds();
						if (Now >= CostNextPress)
						{
							CostNextPress = Now + NetCostPressInterval;
							UVA_ComboComponent* Combo = OwnerCombo(State);
							if (Combo->IsGraphRunning())
							{
								CostInput->PressAttack();
							}
							else
							{
								Combo->TryStartGraph(Basic);
							}
						}
						return Now - CostClientStart >= NetCostAttackSeconds;
					},
					PhaseTimeout)
				.ThenServer([this](FNetState& State) { ReportNetCost(State, SampleNetCost(State)); });
		}

		static bool IsReadyOnServer(const AVA_ComboTestCharacter* Character) { return Character && Character->HasActorBegunPlay(); }

		// P1 in each role
		static UVA_ComboComponent* ServerCombo(const FNetState& State) { return GetServerCharacter(State, Client1)->GetComboComponent(); }
		static UVA_ComboComponent* OwnerCombo(const FNetState& State) { return GetLocalCharacter(State.World)->GetComboComponent(); }
		static UVA_ComboComponent* ObserverCombo(const FNetState& State) { return GetOtherCharacter(State.World)->GetComboComponent(); }

	private:
		struct FNetCostSample
		{
			double Time = 0.0;
			// Client 1 to the server, the server to client 1 and the server to client 2
			int64 OwnerInBytes = 0;
			int64 OwnerOutBytes = 0;
			int64 ObserverOutBytes = 0;
			int32 NumAccepted = 0;
			int32 NumRejected = 0;
		};

		FNetCostSample SampleNetCost(const FNetState& State) const
		{
			FNetCostSample Sample;
			Sample.Time = State.World->GetTimeSeconds();
			if (const UNetConnection* Owner = GetServerCharacter(State, Client1)->GetNetConnection())
			{
				Sample.OwnerInBytes = Owner->InTotalBytes;
				Sample.OwnerOutBytes = Owner->OutTotalBytes;
			}
			if (const UNetConnection* Observer = GetServerCharacter(State, Client2)->GetNetConnection())
			{
				Sample.ObserverOutBytes = Observer->OutTotalBytes;
			}
			Sample.NumAccepted = ServerListener->StartedSteps.Num();
			Sample.NumRejected = ServerListener->ServerRejectReasons.Num();
			return Sample;
		}

		void ReportNetCost(const FNetState& State, const FNetCostSample& End)
		{
			const double IdleSeconds = CostAttackStart.Time - CostIdleStart.Time;
			const double AttackSeconds = End.Time - CostAttackStart.Time;
			ASSERT_THAT(IsTrue(IdleSeconds > 0.0 && AttackSeconds > 0.0));
			const auto IdleRate = [this, IdleSeconds](int64 FNetCostSample::* Bytes)
			{
				return static_cast<double>(CostAttackStart.*Bytes - CostIdleStart.*Bytes) / IdleSeconds;
			};
			const auto ComboRate = [this, &End, AttackSeconds, &IdleRate](int64 FNetCostSample::* Bytes)
			{
				return static_cast<double>(End.*Bytes - CostAttackStart.*Bytes) / AttackSeconds - IdleRate(Bytes);
			};

			const int32 Accepted = End.NumAccepted - CostAttackStart.NumAccepted;
			const int32 Rejected = End.NumRejected - CostAttackStart.NumRejected;
			const double StepsPerSecond = (Accepted + Rejected) / AttackSeconds;
			const double SecondsPerStep = AttackSeconds / FMath::Max(Accepted, 1);
			const double Up = ComboRate(&FNetCostSample::OwnerInBytes);
			const double OwnerDown = ComboRate(&FNetCostSample::OwnerOutBytes);
			const double ObserverDown = ComboRate(&FNetCostSample::ObserverOutBytes);
			const TCHAR* System = bIris ? TEXT("Iris") : TEXT("Generic");
			const FString Pawn = GetNameSafe(GetServerCharacter(State, Client1)->GetClass());

			WriteStressRow(TEXT("NetCost"),
				TEXT("System,Pawn,StepsPerSecond,Accepted,Rejected,UpBytesPerStep,OwnerDownBytesPerStep,ObserverDownBytesPerStep,UpBytesPerSecond,")
					TEXT("OwnerDownBytesPerSecond,ObserverDownBytesPerSecond,IdleUpBytesPerSecond,IdleOwnerDownBytesPerSecond,IdleObserverDownBytesPerSecond"),
				FString::Printf(TEXT("%s,%s,%.2f,%d,%d,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f"), System, *Pawn, StepsPerSecond, Accepted, Rejected,
					Up * SecondsPerStep, OwnerDown * SecondsPerStep, ObserverDown * SecondsPerStep, Up, OwnerDown, ObserverDown,
					IdleRate(&FNetCostSample::OwnerInBytes), IdleRate(&FNetCostSample::OwnerOutBytes), IdleRate(&FNetCostSample::ObserverOutBytes)));
			LogStress(TEXT("NetCost"),
				FString::Printf(TEXT("%s, %s: %.2f steps/s (%d accepted, %d rejected), per accepted step %.1f B up, %.1f B to the owner and %.1f B to ")
									TEXT("an observer, above idle rates of %.1f, %.1f and %.1f B/s"),
					System, *Pawn, StepsPerSecond, Accepted, Rejected, Up * SecondsPerStep, OwnerDown * SecondsPerStep, ObserverDown * SecondsPerStep,
					IdleRate(&FNetCostSample::OwnerInBytes), IdleRate(&FNetCostSample::OwnerOutBytes), IdleRate(&FNetCostSample::ObserverOutBytes)));

			ASSERT_THAT(IsTrue(Accepted > 0, TEXT("the server accepted client 1's steps")));
			ASSERT_THAT(AreEqual(0, Rejected, FString::Join(ServerListener->ServerRejectReasons, TEXT(", "))));
		}

		FNetCostSample CostIdleStart;
		FNetCostSample CostAttackStart;
		TUniquePtr<FComboInputActions> CostInput;
		double CostClientStart = 0.0;
		double CostNextPress = 0.0;

		FDelegateHandle PreBeginPIEHandle;
		TWeakObjectPtr<UWorld> FlaggedEditorWorld;
		bool bPreviousIris = false;
		bool bPreviousSendStepsEarly = false;
		bool bSendStepsEarlySet = false;
		bool bPreviousClaimLongHolds = false;
		bool bClaimLongHoldsSet = false;
	};
} // namespace VA_ComboTests

#endif
