// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Components/InputTestActions.h"
#include "HAL/CriticalSection.h"
#include "Misc/OutputDevice.h"
#include "Templates/SubclassOf.h"

class AGameModeBase;
class APawn;
class AVA_ComboTestCharacter;
class FTestCommandBuilder;
class UVA_ComboComponent;
class UWorld;
struct FBasePIENetworkComponentState;
struct FVA_ComboPlaybackRep;

namespace VA_ComboTests
{
	inline constexpr float PIEStartTimeout = 60.f;

	// Queues the start of a standalone PIE session of GameMode with one local player on CommandBuilder: it ends any running session, opens a new
	// map, starts the session and waits for the local player's test character. The session ends at teardown. The session's window is WindowSize
	// pixels, or the editor's New Window Size when WindowSize is zero. The editor's New Window settings keep their values after the session.
	VA_COMBOSEQUENCERTESTS_API void StartStandalonePIE(
		FTestCommandBuilder& CommandBuilder, TSubclassOf<AGameModeBase> GameMode, FIntPoint WindowSize = FIntPoint::ZeroValue);

	// The world of the running PIE session, nullptr without one
	VA_COMBOSEQUENCERTESTS_API UWorld* GetPIEWorld();

	// The test character of the world's first player controller
	VA_COMBOSEQUENCERTESTS_API AVA_ComboTestCharacter* GetLocalCharacter(const UWorld* World);

	// The first test character in the world that is not locally controlled
	VA_COMBOSEQUENCERTESTS_API AVA_ComboTestCharacter* GetOtherCharacter(const UWorld* World);

	// The server's copy of the test character that client ClientIndex possesses
	VA_COMBOSEQUENCERTESTS_API AVA_ComboTestCharacter* GetServerCharacter(const FBasePIENetworkComponentState& ServerState, int32 ClientIndex);

	// True when the character began play and its player controller has the combo component's activation binding
	VA_COMBOSEQUENCERTESTS_API bool IsReadyForInput(const AVA_ComboTestCharacter* Character);

	// True when the player controller of Pawn has a binding for the input action whose asset is named ActionName. FComboInputActions presses
	// only bound actions.
	VA_COMBOSEQUENCERTESTS_API bool IsActionBound(const APawn* Pawn, const TCHAR* ActionName);

	// The component's replicated playback state, read through reflection
	VA_COMBOSEQUENCERTESTS_API const FVA_ComboPlaybackRep* GetPlaybackRep(const UVA_ComboComponent& Component);

	// Each sets the console variable and returns its previous value. Sessions read net.Iris.UseIrisReplication when they create their net drivers.
	VA_COMBOSEQUENCERTESTS_API bool SetIrisReplication(bool bUseIris);
	VA_COMBOSEQUENCERTESTS_API bool SetSendStepsEarly(bool bSendEarly);
	VA_COMBOSEQUENCERTESTS_API bool SetClaimLongHolds(bool bClaim);

	// Starts or stops holding IA_VA_TestAttack on a locally controlled pawn. Enhanced Input injects it every frame until the stop, so the action
	// gets Started, then Triggered each frame, then Completed. False without the pawn's input subsystem.
	VA_COMBOSEQUENCERTESTS_API bool HoldAttack(const APawn* Pawn, bool bHold);

	// Presses IA_VA_TestAttack or IA_VA_TestAlt for one frame on a locally controlled pawn through its Enhanced Input player input. FInputTestActions
	// finds the action among the bindings of the pawn and its controller, and asserts when the action is not bound.
	class VA_COMBOSEQUENCERTESTS_API FComboInputActions : public FInputTestActions
	{
	public:
		explicit FComboInputActions(APawn* InPawn) : FInputTestActions(InPawn) {}

		void PressAttack();
		void PressAlt();
	};

	// Keeps every log line that contains Text while it is registered with GLog
	class VA_COMBOSEQUENCERTESTS_API FLogLineCapture : public FOutputDevice
	{
	public:
		explicit FLogLineCapture(const TCHAR* InText) : Text(InText) {}
		virtual ~FLogLineCapture() override;

		void Start();
		void Stop();
		TArray<FString> GetLines() const;

		//~ Begin FOutputDevice interface
		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override;
		virtual bool CanBeUsedOnAnyThread() const override { return true; }
		//~ End FOutputDevice interface

	private:
		FString Text;
		TArray<FString> Lines;
		mutable FCriticalSection LinesLock;
		bool bRegistered = false;
	};
} // namespace VA_ComboTests
