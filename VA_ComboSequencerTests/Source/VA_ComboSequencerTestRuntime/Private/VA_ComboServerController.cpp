// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboServerController.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Net/VA_ComboStep.h"
#include "VA_ComboSequencerTestsLog.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestPayload.h"

namespace VA_ComboServerControllerPrivate
{
	constexpr int32 SmokeSteps = 15;

	// Event: one B per honest run, the cheater's dropped
	constexpr int32 EventPayloadRuns = 5;

	// Float rounding between the component's credit and this model
	constexpr double CreditEpsilon = 1e-3;
} // namespace VA_ComboServerControllerPrivate

void UVA_ComboServerController::OnInit()
{
	Super::OnInit();

	FParse::Value(FCommandLine::Get(), TEXT("VAComboClients="), NumExpectedClients);
	WorldTickHandle = FWorldDelegates::OnWorldTickStart.AddUObject(this, &UVA_ComboServerController::HandleWorldTickStart);
}

void UVA_ComboServerController::BeginDestroy()
{
	FWorldDelegates::OnWorldTickStart.Remove(WorldTickHandle);

	Super::BeginDestroy();
}

double UVA_ComboServerController::GetServerTime() const
{
	// The clock the component's timing budget uses
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	return GameState ? GameState->GetServerWorldTimeSeconds() : World ? World->GetTimeSeconds() : 0.0;
}

void UVA_ComboServerController::BindComponents()
{
	for (TActorIterator<AVA_ComboTestCharacter> It(GetWorld()); It; ++It)
	{
		UVA_ComboComponent* Component = It->GetComboComponent();
		if (!It->IsPlayerControlled() || !Component
			|| Models.ContainsByPredicate([Component](const FTimingModel& Model) { return Model.Component.Get() == Component; }))
		{
			continue;
		}

		if (Scenario == EVA_ComboGauntletScenario::Charge || Scenario == EVA_ComboGauntletScenario::Event)
		{
			UVA_GraphAsset* ScenarioGraph = LoadScenarioGraph();
			if (!ScenarioGraph)
			{
				Finish(2, TEXT("the scenario's graph is missing"));
				return;
			}
			Component->AddComboAsset(ScenarioGraph);

			// The honest attacker's B steps run it once the server has its report. The cheater's claims expire, which drops it.
			UVA_GraphNodeInfo* InfoB = Cast<UVA_GraphNodeInfo>(ScenarioGraph->GetNodeInfo(ScenarioGraph->FindNodeIndexByName(TEXT("B"))));
			if (Scenario == EVA_ComboGauntletScenario::Event && InfoB && !bAddedEventPayload)
			{
				bAddedEventPayload = true;
				UVA_ComboTestPayload* Payload = NewObject<UVA_ComboTestPayload>(InfoB);
				Payload->Label = TEXT("ConfirmB");
				InfoB->Payloads.Add(Payload);
			}
		}

		Component->OnStepStarted.AddUObject(this, &UVA_ComboServerController::HandleStepAccepted);
		Component->OnServerStepRejected.AddUObject(this, &UVA_ComboServerController::HandleStepRejected);

		FTimingModel& Model = Models.AddDefaulted_GetRef();
		Model.Component = Component;
		Model.Credit = Component->StepTimingBurst;
		for (UVA_GraphAsset* Asset : Component->GetComboAssets())
		{
			for (int32 NodeIndex = 0; NodeIndex < Asset->Nodes.Num(); ++NodeIndex)
			{
				for (int32 Output = 0; Output < Asset->Nodes[NodeIndex].NumOutputs; ++Output)
				{
					const FVA_GraphNode* Target = Asset->GetNode(Asset->GetOutputTarget(NodeIndex, Output));
					if (Target && Target->NodeType == EVA_GraphNodeType::ComboNode)
					{
						Model.Shapes.Add(
							{Asset, static_cast<int16>(NodeIndex), static_cast<int16>(Asset->GetOutputTarget(NodeIndex, Output)), static_cast<int8>(Output)});
					}
				}
			}
		}
		RefreshRequired(Model);
		Report(TEXT("bound"), FString::Printf(TEXT("%s shapes %d"), *It->GetName(), Model.Shapes.Num()));
	}
}

void UVA_ComboServerController::RefreshRequired(FTimingModel& Model)
{
	const UVA_ComboComponent* Component = Model.Component.Get();
	if (!Component)
	{
		return;
	}

	for (FStepShape& Shape : Model.Shapes)
	{
		FVA_ComboStep Step;
		Step.GraphAsset = Shape.Asset;
		Step.Target = Component->GetCurrentTarget();
		Step.Data.PreviousNodeIndex = Shape.Previous;
		Step.Data.CurrentNodeIndex = Shape.Current;
		Step.Data.TransitionIndex = Shape.Transition;
		Shape.Required = Component->GetStepRequiredTime(Step);
		Shape.Shortfall = Component->GetStepChargeShortfall(Step, &Shape.HoldEnd);
	}
}

void UVA_ComboServerController::HandleWorldTickStart(UWorld* World, ELevelTick TickType, float DeltaSeconds)
{
	// Before this tick receives the clients' steps
	if (World == GetWorld())
	{
		for (FTimingModel& Model : Models)
		{
			RefreshRequired(Model);
		}
	}
}

void UVA_ComboServerController::HandleStepAccepted(const UVA_ComboComponent& Component, const FVA_ComboStep& Step)
{
	++NumAccepted;

	FTimingModel* Model = Models.FindByPredicate([&Component](const FTimingModel& Entry) { return Entry.Component.Get() == &Component; });
	const FStepShape* Shape = Model ? Model->Shapes.FindByPredicate(
										  [&Step](const FStepShape& Entry)
										  {
											  return Entry.Asset == Step.GraphAsset && Entry.Previous == Step.Data.PreviousNodeIndex
												  && Entry.Current == Step.Data.CurrentNodeIndex && Entry.Transition == Step.Data.TransitionIndex;
										  })
									: nullptr;
	if (!Shape)
	{
		++NumUnknownShapes;
		UE_LOG(LogVA_ComboSequencerTests, Display, TEXT("VA_COMBO_STEP accepted a step with no known shape: %s %d -> %d over %d"),
			*GetNameSafe(Step.GraphAsset), Step.Data.PreviousNodeIndex, Step.Data.CurrentNodeIndex, Step.Data.TransitionIndex);
		return;
	}

	const double Now = GetServerTime();
	const double Elapsed = Model->bAccepted ? Now - Model->LastAcceptTime : UE_BIG_NUMBER;
	const double Spent = Model->bAccepted ? FMath::Max(Shape->Required, Shape->HoldEnd - Model->LastAcceptTime) : Shape->Required;
	Model->Credit = FMath::Min(static_cast<double>(Component.StepTimingBurst), Model->Credit + Elapsed - Spent) - Shape->Shortfall;
	const bool bEarly = Component.bValidateStepTiming && Model->Credit < -Component.StepTimingTolerance - VA_ComboServerControllerPrivate::CreditEpsilon;
	NumEarlyAccepted += bEarly ? 1 : 0;
	UE_LOG(LogVA_ComboSequencerTests, Display,
		TEXT("VA_COMBO_STEP accepted%s: %s id %u, %d -> %d, required %.3f s, elapsed %.3f s, hold shortfall %.3f s, credit %.3f s"),
		bEarly ? TEXT(" too early") : TEXT(""), *GetNameSafe(Component.GetOwner()), static_cast<uint32>(Step.Data.StepId), Step.Data.PreviousNodeIndex,
		Step.Data.CurrentNodeIndex, Shape->Required, FMath::Min(Elapsed, 999.0), Shape->Shortfall, Model->Credit);
	Model->LastAcceptTime = Now;
	Model->bAccepted = true;

	// A step that arrives in the same tick is timed against the state this step left
	RefreshRequired(*Model);
}

void UVA_ComboServerController::HandleStepRejected(const FVA_ComboStep& Step, const TCHAR* Reason)
{
	++NumRejected;
	++RejectReasons.FindOrAdd(Reason ? Reason : TEXT(""));
	UE_LOG(LogVA_ComboSequencerTests, Display, TEXT("VA_COMBO_STEP rejected: id %u, %d -> %d, %s"), static_cast<uint32>(Step.Data.StepId),
		Step.Data.PreviousNodeIndex, Step.Data.CurrentNodeIndex, Reason ? Reason : TEXT(""));
}

void UVA_ComboServerController::TickRole(double Now)
{
	UWorld* World = GetWorld();
	AGameModeBase* GameMode = World ? World->GetAuthGameMode() : nullptr;
	if (!GameMode)
	{
		return;
	}

	BindComponents();

	const int32 NumPlayers = GameMode->GetNumPlayers();
	PeakPlayers = FMath::Max(PeakPlayers, NumPlayers);
	if (PeakPlayers < NumExpectedClients || NumPlayers > 0)
	{
		return;
	}

	bool bPassed = NumEarlyAccepted == 0 && NumUnknownShapes == 0;
	if (Scenario == EVA_ComboGauntletScenario::Smoke)
	{
		bPassed &= NumAccepted == VA_ComboServerControllerPrivate::SmokeSteps && NumRejected == 0;
	}
	else if (Scenario == EVA_ComboGauntletScenario::Cheat || Scenario == EVA_ComboGauntletScenario::Charge)
	{
		bPassed &= NumRejected >= 1;
	}
	else if (Scenario == EVA_ComboGauntletScenario::Event)
	{
		bPassed &= RejectReasons.FindRef(TEXT("event not seen on the server")) >= 1;
		bPassed &= UVA_ComboTestPayload::CountRuns(TEXT("ConfirmB"), GetWorld()) == VA_ComboServerControllerPrivate::EventPayloadRuns;
	}

	Finish(bPassed ? 0 : 1, Scenario == EVA_ComboGauntletScenario::Smoke    ? TEXT("smoke: 15 accepted, 0 rejected, none early")
							: Scenario == EVA_ComboGauntletScenario::Cheat  ? TEXT("cheat: at least 1 rejected, none accepted early")
							: Scenario == EVA_ComboGauntletScenario::Charge ? TEXT("charge: the cheater rejected at least once, none accepted early")
							: Scenario == EVA_ComboGauntletScenario::Event
								? TEXT("event: a step cancelled for an event not seen on the server, B's server payload ran 5 times, none accepted early")
								: TEXT("no step accepted earlier than the timing budget allows"));
}

void UVA_ComboServerController::ReportResults()
{
	Report(TEXT("peak_players"), PeakPlayers);
	Report(TEXT("accepted"), NumAccepted);
	Report(TEXT("rejected"), NumRejected);
	Report(TEXT("accepted_early"), NumEarlyAccepted);
	Report(TEXT("unknown_shapes"), NumUnknownShapes);
	if (Scenario == EVA_ComboGauntletScenario::Event)
	{
		Report(TEXT("payload_runs"), UVA_ComboTestPayload::CountRuns(TEXT("ConfirmB"), GetWorld()));
	}
	for (const TPair<FString, int32>& Reason : RejectReasons)
	{
		Report(TEXT("reject_reason"), FString::Printf(TEXT("%d x %s"), Reason.Value, *Reason.Key));
	}
}
