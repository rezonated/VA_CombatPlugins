// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboAIServerController.h"

#include "AIController.h"
#include "ActorComponents/VA_ComboComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/Composites/BTComposite_Sequence.h"
#include "Components/StateTreeAIComponent.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "Graph/VA_GraphAsset.h"
#include "StateTree.h"
#include "VA_ComboAITestBehaviorTree.h"
#include "VA_ComboAITestContent.h"
#include "VA_ComboTestCharacter.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VA_ComboAIServerController)

namespace VA_ComboAIServerControllerPrivate
{
	// Time for the observer to receive the new pawns before their first montage
	constexpr double StartDelaySeconds = 1.0;

	constexpr float RestSeconds = 0.5f;
} // namespace VA_ComboAIServerControllerPrivate

FString VA_ComboAIGauntlet::DescribeMontageStarts(const AVA_ComboTestCharacter& Character)
{
	TArray<FString> Starts;
	for (const AVA_ComboTestCharacter::FMontageStart& Start : Character.GetMontageStarts())
	{
		Starts.Add(FString::Printf(TEXT("%s@%.2f"), *Start.MontageName.ToString(), Start.Position));
	}
	return FString::Join(Starts, TEXT(" "));
}

void UVA_ComboAIServerController::TickRole(double Now)
{
	using namespace VA_ComboAIGauntlet;

	UWorld* World = GetWorld();
	AGameModeBase* GameMode = World ? World->GetAuthGameMode() : nullptr;
	if (!GameMode)
	{
		return;
	}

	const int32 NumPlayers = GameMode->GetNumPlayers();
	PeakPlayers = FMath::Max(PeakPlayers, NumPlayers);

	if (Drivers.IsEmpty())
	{
		// The observer's test character. A listen server's own player, a spectator in the packaged runs, comes first and has none.
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It && !ObserverPawn.IsValid(); ++It)
		{
			const APlayerController* PlayerController = It->Get();
			ObserverPawn = PlayerController ? Cast<AVA_ComboTestCharacter>(PlayerController->GetPawn()) : nullptr;
		}
		if (ObserverPawn.IsValid())
		{
			if (!SpawnDrivers(*World, *GameMode))
			{
				Finish(2, TEXT("the AI pawns, CG_VA_Auto or ST_VA_AI_RunCombo could not be set up"));
				return;
			}
			LogicStartTime = Now + VA_ComboAIServerControllerPrivate::StartDelaySeconds;
		}
		return;
	}

	if (!bStarted && Now >= LogicStartTime)
	{
		bStarted = true;
		if (!StartDrivers())
		{
			Finish(2, TEXT("a tree of the AI pawns did not start"));
			return;
		}
		Report(TEXT("ai_started"), FString::Printf(TEXT("%.3f"), Now));
	}

	if (!bDone && !Drivers.ContainsByPredicate([](const FDriver& Driver) { return Driver.CompleteRuns < RunsPerPawn; }))
	{
		bDone = true;
		WriteMarker(TEXT("ai_done"));
		Report(TEXT("ai_done"), FString::Printf(TEXT("%.3f"), Now));
	}

	if (NumPlayers > 0)
	{
		return;
	}

	bool bPassed = bDone;
	for (const FDriver& Driver : Drivers)
	{
		bPassed &= Driver.CompleteRuns >= RunsPerPawn && Driver.StepsAimedElsewhere == 0;
	}
	Finish(bPassed ? 0 : 1, TEXT("ai: each AI pawn finished 3 runs that started A and B, every step aimed at the observer's pawn"));
}

bool UVA_ComboAIServerController::SpawnDrivers(UWorld& World, const AGameModeBase& GameMode)
{
	using namespace VA_ComboAIGauntlet;

	UVA_GraphAsset* Auto = LoadObject<UVA_GraphAsset>(nullptr, VA_ComboAITests::AutoGraphPath);
	StateTree = LoadObject<UStateTree>(nullptr, *FString::Printf(TEXT("%s.%s"), VA_ComboAITests::StateTreePackageName, VA_ComboAITests::StateTreeName));
	const APawn* Observer = ObserverPawn.Get();
	if (!Auto || !StateTree || !GameMode.DefaultPawnClass || !Observer)
	{
		return false;
	}

	VA_ComboAITests::FBehaviorTreeBuilder Builder;
	UBTComposite_Sequence& Root = Builder.SetRoot<UBTComposite_Sequence>();
	Builder.AddRunCombo(Root, Auto);
	Builder.AddWait(Root, TEXT("Rest"), nullptr, VA_ComboAIServerControllerPrivate::RestSeconds);
	BehaviorTree = Builder.Tree;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (int32 Index = 0; Index < NumPawns; ++Index)
	{
		// The game mode's pawn class, so with ?VAComboPawn=GAS the AI pawns run their nodes as abilities
		const FVector Location = Observer->GetActorLocation() + FVector(300.0, Index == 0 ? -150.0 : 150.0, 0.0);
		APawn* Pawn = World.SpawnActor<APawn>(GameMode.DefaultPawnClass, Location, FRotator(0.0, 180.0, 0.0), SpawnParams);
		AAIController* Controller = World.SpawnActor<AAIController>(AAIController::StaticClass(), Location, FRotator::ZeroRotator, SpawnParams);
		UVA_ComboComponent* Combo = Pawn ? Pawn->FindComponentByClass<UVA_ComboComponent>() : nullptr;
		if (!Combo || !Controller)
		{
			return false;
		}
		Controller->Possess(Pawn);

		FDriver& Driver = Drivers.AddDefaulted_GetRef();
		Driver.Controller = Controller;
		Driver.Pawn = Cast<AVA_ComboTestCharacter>(Pawn);
		Driver.bStateTree = Index == 1;
		Driver.Label = Driver.bStateTree ? TEXT("StateTree") : TEXT("BT");
		Combo->OnStepStarted.AddUObject(this, &UVA_ComboAIServerController::HandleStepStarted, Index);
		Combo->OnComboGraphFinishedNative.AddUObject(this, &UVA_ComboAIServerController::HandleRunFinished, Index);
		Report(TEXT("ai_pawn"), FString::Printf(TEXT("%s %s"), Driver.Label, *Pawn->GetName()));
	}
	return true;
}

bool UVA_ComboAIServerController::StartDrivers()
{
	for (const FDriver& Driver : Drivers)
	{
		AAIController* Controller = Driver.Controller.Get();
		if (!Controller || !Controller->GetPawn())
		{
			return false;
		}

		if (Driver.bStateTree)
		{
			UStateTreeAIComponent* Brain = NewObject<UStateTreeAIComponent>(Controller, TEXT("StateTree"));
			Brain->SetStartLogicAutomatically(false);
			Brain->SetStateTree(StateTree);
			Brain->RegisterComponent();
			Brain->StartLogic();
			if (Brain->GetStateTreeRunStatus() != EStateTreeRunStatus::Running)
			{
				return false;
			}
			continue;
		}

		UBlackboardComponent* Blackboard = nullptr;
		if (!Controller->UseBlackboard(BehaviorTree->BlackboardAsset, Blackboard) || !Blackboard)
		{
			return false;
		}
		Blackboard->SetValueAsObject(VA_ComboAITests::TargetKeyName, ObserverPawn.Get());
		if (!Controller->RunBehaviorTree(BehaviorTree))
		{
			return false;
		}
	}
	return true;
}

void UVA_ComboAIServerController::HandleStepStarted(const UVA_ComboComponent& Component, const FVA_ComboStep& Step, int32 DriverIndex)
{
	FDriver& Driver = Drivers[DriverIndex];
	++Driver.Steps;
	++Driver.StepsInRun;
	Driver.StepsAimedElsewhere += Component.GetCurrentTarget() == ObserverPawn.Get() ? 0 : 1;
}

void UVA_ComboAIServerController::HandleRunFinished(int32 DriverIndex)
{
	FDriver& Driver = Drivers[DriverIndex];
	++Driver.Runs;
	Driver.CompleteRuns += Driver.StepsInRun == VA_ComboAIGauntlet::StepsPerRun ? 1 : 0;
	Driver.StepsInRun = 0;
}

void UVA_ComboAIServerController::ReportResults()
{
	Report(TEXT("peak_players"), PeakPlayers);

	TArray<FString> Runs;
	for (const FDriver& Driver : Drivers)
	{
		Runs.Add(FString::Printf(TEXT("%s %d of %d runs complete, %d steps, %d aimed elsewhere"), Driver.Label, Driver.CompleteRuns, Driver.Runs, Driver.Steps,
			Driver.StepsAimedElsewhere));
	}
	Report(TEXT("ai_runs"), FString::Join(Runs, TEXT(", ")));
	for (const FDriver& Driver : Drivers)
	{
		if (const AVA_ComboTestCharacter* Pawn = Driver.Pawn.Get())
		{
			Report(TEXT("ai_montages"), FString::Printf(TEXT("%s %s"), Driver.Label, *VA_ComboAIGauntlet::DescribeMontageStarts(*Pawn)));
		}
	}
}
