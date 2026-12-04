// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboTestPIE.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Commands/TestCommandBuilder.h"
#include "Components/PIENetworkComponent.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "Engine/NetConnection.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "InputAction.h"
#include "Net/VA_ComboStep.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Tests/AutomationEditorCommon.h"
#include "VA_ComboTestCharacter.h"

namespace VA_ComboTests
{
	namespace Private
	{
		const TCHAR* AttackActionName = TEXT("IA_VA_TestAttack");
		const TCHAR* AltActionName = TEXT("IA_VA_TestAlt");

		bool SetConsoleBool(const TCHAR* Name, bool bValue)
		{
			IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
			if (!Variable)
			{
				return false;
			}

			const bool bPrevious = Variable->GetBool();
			Variable->Set(bValue ? 1 : 0, ECVF_SetByCode);
			return bPrevious;
		}

		// A press of the input action whose asset is named ActionName
		struct FPressAction : public FTestAction
		{
			explicit FPressAction(const TCHAR* ActionName)
			{
				InputActionName = ActionName;
				InputActionValue = FInputActionValue(true);
			}
		};

		// EndPlayMap saves the session window's size and position as the editor's New Window settings and then broadcasts ShutdownPIE
		// (PlayLevel.cpp:632-707). This puts the current settings back at the next ShutdownPIE.
		void KeepPlayWindowSettings()
		{
			const ULevelEditorPlaySettings* Current = GetDefault<ULevelEditorPlaySettings>();
			const TSharedRef<FDelegateHandle> Handle = MakeShared<FDelegateHandle>();
			*Handle = FEditorDelegates::ShutdownPIE.AddLambda(
				[Handle, Width = Current->NewWindowWidth, Height = Current->NewWindowHeight, Position = Current->NewWindowPosition,
					LastSize = Current->LastSize, InstancePositions = Current->MultipleInstancePositions](bool)
				{
					ULevelEditorPlaySettings* Settings = GetMutableDefault<ULevelEditorPlaySettings>();
					Settings->NewWindowWidth = Width;
					Settings->NewWindowHeight = Height;
					Settings->NewWindowPosition = Position;
					Settings->LastSize = LastSize;
					Settings->MultipleInstancePositions = InstancePositions;
					Settings->PostEditChange();
					Settings->SaveConfig();
					// Last statement: the removal destroys this lambda
					FEditorDelegates::ShutdownPIE.Remove(*Handle);
				});
		}
	} // namespace Private

	void StartStandalonePIE(FTestCommandBuilder& CommandBuilder, TSubclassOf<AGameModeBase> GameMode, FIntPoint WindowSize)
	{
		CommandBuilder.Do(TEXT("End PIE"), []() { GEditor->RequestEndPlayMap(); })
			.Then(TEXT("Create New Map"), []() { FAutomationEditorCommonUtils::CreateNewMap(); })
			.Then(TEXT("Start PIE"),
				[GameMode, WindowSize]()
				{
					ULevelEditorPlaySettings* PlaySettings = NewObject<ULevelEditorPlaySettings>();
					PlaySettings->SetPlayNetMode(EPlayNetMode::PIE_Standalone);
					PlaySettings->SetPlayNumberOfClients(1);
					PlaySettings->bLaunchSeparateServer = false;
					PlaySettings->GameGetsMouseControl = false;
					PlaySettings->SetRunUnderOneProcess(true);
					if (WindowSize != FIntPoint::ZeroValue)
					{
						PlaySettings->NewWindowWidth = WindowSize.X;
						PlaySettings->NewWindowHeight = WindowSize.Y;
					}
					Private::KeepPlayWindowSettings();

					FRequestPlaySessionParams SessionParams;
					SessionParams.WorldType = EPlaySessionWorldType::PlayInEditor;
					SessionParams.EditorPlaySettings = PlaySettings;
					SessionParams.GameModeOverride = GameMode;
					GEditor->RequestPlaySession(SessionParams);
					GEditor->StartQueuedPlaySessionRequest();
				})
			.Until(
				TEXT("Await the local test character"), []() { return IsReadyForInput(GetLocalCharacter(GetPIEWorld())); },
				FTimespan::FromSeconds(PIEStartTimeout))
			.OnTearDown(TEXT("End PIE"), []() { GEditor->RequestEndPlayMap(); });
	}

	UWorld* GetPIEWorld()
	{
		return GEditor ? GEditor->PlayWorld.Get() : nullptr;
	}

	AVA_ComboTestCharacter* GetLocalCharacter(const UWorld* World)
	{
		const APlayerController* PlayerController = World ? World->GetFirstPlayerController() : nullptr;
		return PlayerController ? Cast<AVA_ComboTestCharacter>(PlayerController->GetPawn()) : nullptr;
	}

	AVA_ComboTestCharacter* GetOtherCharacter(const UWorld* World)
	{
		if (!World)
		{
			return nullptr;
		}

		for (TActorIterator<AVA_ComboTestCharacter> It(World); It; ++It)
		{
			if (!It->IsLocallyControlled())
			{
				return *It;
			}
		}
		return nullptr;
	}

	AVA_ComboTestCharacter* GetServerCharacter(const FBasePIENetworkComponentState& ServerState, int32 ClientIndex)
	{
		const UNetConnection* Connection = ServerState.ClientConnections.IsValidIndex(ClientIndex) ? ServerState.ClientConnections[ClientIndex] : nullptr;
		const APlayerController* PlayerController = Connection ? Connection->PlayerController.Get() : nullptr;
		return PlayerController ? Cast<AVA_ComboTestCharacter>(PlayerController->GetPawn()) : nullptr;
	}

	bool IsReadyForInput(const AVA_ComboTestCharacter* Character)
	{
		const APlayerController* PlayerController = Character && Character->HasActorBegunPlay() ? Cast<APlayerController>(Character->GetController()) : nullptr;
		return PlayerController && PlayerController->GetLocalPlayer() && IsActionBound(Character, Private::AttackActionName);
	}

	bool IsActionBound(const APawn* Pawn, const TCHAR* ActionName)
	{
		const APlayerController* PlayerController = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
		const UEnhancedInputComponent* InputComponent = PlayerController ? Cast<UEnhancedInputComponent>(PlayerController->InputComponent) : nullptr;
		return InputComponent
			&& InputComponent->GetActionEventBindings().ContainsByPredicate([ActionName](const TUniquePtr<FEnhancedInputActionEventBinding>& Binding)
				{ return Binding && Binding->GetAction() && Binding->GetAction()->GetName() == ActionName; });
	}

	const FVA_ComboPlaybackRep* GetPlaybackRep(const UVA_ComboComponent& Component)
	{
		const FStructProperty* Property = FindFProperty<FStructProperty>(UVA_ComboComponent::StaticClass(), TEXT("PlaybackRep"));
		return Property && Property->Struct == FVA_ComboPlaybackRep::StaticStruct() ? Property->ContainerPtrToValuePtr<FVA_ComboPlaybackRep>(&Component)
																					: nullptr;
	}

	bool SetIrisReplication(bool bUseIris)
	{
		return Private::SetConsoleBool(TEXT("net.Iris.UseIrisReplication"), bUseIris);
	}

	bool SetSendStepsEarly(bool bSendEarly)
	{
		return Private::SetConsoleBool(TEXT("VA.ComboSequencer.Debug.SendStepsEarly"), bSendEarly);
	}

	bool SetClaimLongHolds(bool bClaim)
	{
		return Private::SetConsoleBool(TEXT("VA.ComboSequencer.Debug.ClaimLongHolds"), bClaim);
	}

	bool HoldAttack(const APawn* Pawn, bool bHold)
	{
		const APlayerController* PlayerController = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
		UEnhancedInputLocalPlayerSubsystem* InputSubsystem =
			PlayerController ? ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PlayerController->GetLocalPlayer()) : nullptr;
		const UInputAction* Action = LoadObject<UInputAction>(
			nullptr, *FString::Printf(TEXT("/VA_ComboSequencerTests/Generated/%s.%s"), Private::AttackActionName, Private::AttackActionName));
		if (!InputSubsystem || !Action)
		{
			return false;
		}

		if (bHold)
		{
			InputSubsystem->StartContinuousInputInjectionForAction(Action, FInputActionValue(true), {}, {});
		}
		else
		{
			InputSubsystem->StopContinuousInputInjectionForAction(Action);
		}
		return true;
	}

	void FComboInputActions::PressAttack()
	{
		PerformAction(Private::FPressAction(Private::AttackActionName));
	}

	void FComboInputActions::PressAlt()
	{
		PerformAction(Private::FPressAction(Private::AltActionName));
	}

	FLogLineCapture::~FLogLineCapture()
	{
		Stop();
	}

	void FLogLineCapture::Start()
	{
		if (!bRegistered && GLog)
		{
			GLog->AddOutputDevice(this);
			bRegistered = true;
		}
	}

	void FLogLineCapture::Stop()
	{
		if (bRegistered && GLog)
		{
			GLog->RemoveOutputDevice(this);
		}
		bRegistered = false;
	}

	TArray<FString> FLogLineCapture::GetLines() const
	{
		FScopeLock Lock(&LinesLock);
		return Lines;
	}

	void FLogLineCapture::Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category)
	{
		if (Message && FCString::Strstr(Message, *Text))
		{
			FScopeLock Lock(&LinesLock);
			Lines.Add(Message);
		}
	}
} // namespace VA_ComboTests
