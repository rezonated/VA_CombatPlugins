// Copyright (c) 2026 Vanan Andreas.

#include "CQTest.h"
#include "Components/PIENetworkComponent.h"

#if ENABLE_PIE_NETWORK_TEST

#include "Editor.h"
#include "Engine/NetConnection.h"
#include "EngineUtils.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Modules/ModuleManager.h"
#include "VA_TracerComponent.h"
#include "VA_TracerTestActors.h"
#include "VA_TracerTestWorld.h"

namespace VA_TracerNetTests
{
	using namespace VA_TracerTesting;
	using FNetState = FBasePIENetworkComponentState;

	constexpr int32 Client1 = 0;
	constexpr int32 Client2 = 1;

	// The server's copy of the pawn that client ClientIndex possesses
	APawn* GetServerPawn(const FNetState& State, int32 ClientIndex)
	{
		const UNetConnection* Connection = State.ClientConnections.IsValidIndex(ClientIndex) ? State.ClientConnections[ClientIndex] : nullptr;
		const APlayerController* PlayerController = Connection ? Connection->PlayerController.Get() : nullptr;
		return PlayerController ? PlayerController->GetPawn() : nullptr;
	}

	// In a client's world, its own pawn when bLocal, else the other client's pawn
	APawn* GetClientPawn(const FNetState& State, bool bLocal)
	{
		for (TActorIterator<APawn> It(State.World); It; ++It)
		{
			if (It->IsLocallyControlled() == bLocal && It->HasActorBegunPlay())
			{
				return *It;
			}
		}
		return nullptr;
	}

	// Attaches a sword to Pawn on this machine and opens a window with each net mode: AuthorityAndLocalPawn, AuthorityOnly and Everywhere.
	// Returns a 1 for each mode that opened and a 0 for each that did not.
	FString GetOpeningNetModes(APawn& Pawn)
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AVA_TracerTestRig* Rig = Pawn.GetWorld()->SpawnActor<AVA_TracerTestRig>(Pawn.GetActorLocation(), FRotator::ZeroRotator, SpawnParams);
		if (!Rig)
		{
			return TEXT("no sword");
		}
		Rig->AttachToActor(&Pawn, FAttachmentTransformRules::KeepWorldTransform);

		FVA_TraceSettings Settings = MakeSettings(MakeShape(EVA_TraceShape::Sphere, SwordTag, TipSocket));
		FString Result;
		for (const EVA_TraceNetMode NetMode : {EVA_TraceNetMode::AuthorityAndLocalPawn, EVA_TraceNetMode::AuthorityOnly, EVA_TraceNetMode::Everywhere})
		{
			Settings.NetMode = NetMode;
			Result += Rig->Tracer->OpenWindow(Settings, FGameplayTag(), nullptr) != INDEX_NONE ? TEXT("1") : TEXT("0");
		}
		Rig->Destroy();
		return Result;
	}

	// A PIE session of the engine's game mode with a dedicated server and two clients, each possessing a default pawn
	TEST_CLASS_WITH_FLAGS(TracerNetModes, "VA.Tracer.Net", TracerTestFlags)
	{
		FPIENetworkComponent<FNetState> Network{TestRunner, TestCommandBuilder, bInitializing};
		FDelegateHandle PreBeginPIEHandle;
		TWeakObjectPtr<UWorld> FlaggedEditorWorld;

		BEFORE_EACH()
		{
			// The first networked session of a process loads these engine modules, for the clients' audio devices and the net driver's counters,
			// after its Iris replication systems exist, and Iris warns about modules that load then
			FModuleManager::Get().LoadModule(TEXT("Voice"));
			FModuleManager::Get().LoadModule(TEXT("PerfCounters"));

			// The component opens a new map, whose name is not stable for networking, so every replicated actor's level reference would log a
			// warning. Marking the editor world as loaded avoids that.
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

			FNetworkComponentBuilder<FNetState>().WithClients(2).AsDedicatedServer().WithGameMode(AGameModeBase::StaticClass()).Build(Network);
			Network.UntilServer(TEXT("Await the server pawns"), [](FNetState& State) { return GetServerPawn(State, Client1) && GetServerPawn(State, Client2); })
				.UntilClients(TEXT("Await the client pawns"), [](FNetState& State) { return GetClientPawn(State, true) && GetClientPawn(State, false); });
		}

		AFTER_EACH()
		{
			FEditorDelegates::PreBeginPIE.Remove(PreBeginPIEHandle);
			if (UWorld* EditorWorld = FlaggedEditorWorld.Get())
			{
				EditorWorld->ClearFlags(RF_WasLoaded);
			}
		}

		// A sword attached to client 1's pawn. The server sweeps under every net mode. Client 1 sweeps for its own pawn except under
		// AuthorityOnly. Client 2 sweeps for client 1's pawn only under Everywhere. The tracer finds the pawn through the sword's attach parent.
		TEST_METHOD(EachMachineSweepsByNetMode)
		{
			Network.ThenServer([this](FNetState& State) { ASSERT_THAT(AreEqual(FString(TEXT("111")), GetOpeningNetModes(*GetServerPawn(State, Client1)))); })
				.ThenClient(Client1, [this](FNetState& State) { ASSERT_THAT(AreEqual(FString(TEXT("101")), GetOpeningNetModes(*GetClientPawn(State, true)))); })
				.ThenClient(
					Client2, [this](FNetState& State) { ASSERT_THAT(AreEqual(FString(TEXT("001")), GetOpeningNetModes(*GetClientPawn(State, false)))); });
		}
	};
} // namespace VA_TracerNetTests

#endif // ENABLE_PIE_NETWORK_TEST
