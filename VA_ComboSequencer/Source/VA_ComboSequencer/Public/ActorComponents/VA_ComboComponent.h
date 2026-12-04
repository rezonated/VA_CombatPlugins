// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/TimerHandle.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayTagContainer.h"
#include "Graph/VA_GraphRuntimeState.h"
#include "Net/VA_ComboChargeState.h"
#include "Net/VA_ComboStep.h"
#include "Payloads/VA_ComboPayload.h"
#include "UObject/ScriptInterface.h"
#include "UObject/WeakInterfacePtr.h"
#include "VA_ComboComponent.generated.h"

class ACharacter;
class AController;
class APawn;
class APlayerController;
class UAnimInstance;
class UAnimMontage;
class UEnhancedInputComponent;
class UEnhancedInputLocalPlayerSubsystem;
class UInputAction;
class UInputMappingContext;
class UVA_ComboComponent;
class UVA_ComboExecutor;
class UVA_GraphAsset;
class UVA_GraphNodeInfo;
struct FInputActionInstance;
struct FVA_NodeTransitionRule;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FVA_OnComboGraphFinished);
DECLARE_MULTICAST_DELEGATE(FVA_OnComboGraphFinishedNative);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FVA_OnTargetChanged, AActor*, NewTarget);
DECLARE_MULTICAST_DELEGATE_TwoParams(FVA_OnLooseTagChanged, FGameplayTag /*Tag*/, int32 /*NewCount*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FVA_OnComboEventSent, FGameplayTag /*EventTag*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FVA_OnStepStarted, const UVA_ComboComponent& /*Component*/, const FVA_ComboStep& /*Step*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FVA_OnStepRejected, uint8 /*StepId*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FVA_OnServerStepRejected, const FVA_ComboStep& /*Step*/, const TCHAR* /*Reason*/);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FVA_OnChargeChanged, const FVA_ComboChargeState&, ChargeState);
#if WITH_EDITOR
DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FVA_OnDebugNodeChanged, const UVA_ComboComponent* /*Component*/, const UVA_GraphAsset* /*Asset*/, const FGuid& /*NodeGuid*/);
#endif

// A snapshot of a combo component for debugging, which the "VA_Combo" gameplay debugger category shows. Strings are filled on request.
struct FVA_ComboDebugState
{
	// This machine's copy
	FString Graph;
	FString Node;
	FString PendingTrigger;
	FString Executor;
	FString Target;
	float ChargeHold = 0.f;
	int32 ChargeLevel = 0;
	bool bDriver = false;
	bool bWindowOpen = false;

	// The server's view of a remote driver, filled on authority
	FString ServerNode;
	FString ServerPreviousNode;
	FString LastRejectReason;
	TArray<FString> Claims;
	double TimingCredit = 0.0;
	double LastRequiredTime = 0.0;
	double LastElapsedTime = 0.0;
	double GraceWindow = 0.0;
	int32 NumReceipts = 0;
	uint8 ServerStepId = 0;
	bool bAuthority = false;
};

// Runs combo graphs on an ACharacter owner. The locally controlled owner, or the authority for AI and unpossessed pawns, drives the graph.
// Each executed node becomes a step that the server validates for remote drivers and replays for simulated proxies.
UCLASS(Blueprintable, BlueprintType, ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class VA_COMBOSEQUENCER_API UVA_ComboComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UVA_ComboComponent();

	//~ Begin UActorComponent interface
	virtual void OnRegister() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void PreReplication(IRepChangedPropertyTracker& ChangedPropertyTracker) override;
	virtual void OnReplicationStartedForIris(const FOnReplicationStartedParams& Params) override;
	//~ End UActorComponent interface

	// Combo assets

	UPROPERTY(EditDefaultsOnly, Category = "Combo")
	TArray<TObjectPtr<UVA_GraphAsset>> DefaultCombos;

	UFUNCTION(BlueprintCallable, Category = "Combo")
	void AddComboAsset(UVA_GraphAsset* ComboAsset);

	UFUNCTION(BlueprintCallable, Category = "Combo")
	void RemoveComboAsset(UVA_GraphAsset* AssetToRemove);

	// Registered assets, highest priority first
	const TArray<TObjectPtr<UVA_GraphAsset>>& GetComboAssets() const { return ComboAssets; }

	UFUNCTION(BlueprintPure, Category = "Combo")
	UVA_GraphAsset* GetTopComboAssetByTag(FGameplayTag ComboTag) const;

	// Graph execution

	// Starts the graph from its start node. Fails while another graph runs or when the owner does not drive its combos.
	UFUNCTION(BlueprintCallable, Category = "Combo")
	bool TryStartGraph(UVA_GraphAsset* Graph);

	UFUNCTION(BlueprintCallable, Category = "Combo")
	bool TryStartComboByTag(FGameplayTag Tag);

	UFUNCTION(BlueprintCallable, Category = "Combo")
	void StopGraph();

	// Server cancel. A remote driver receives Client_CancelCombo.
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Combo")
	void CancelCombo();

	// True while a run that started in an asset with this tag runs, or while the run is in an asset with this tag. After a link to another graph,
	// the tags of both assets are active.
	UFUNCTION(BlueprintPure, Category = "Combo")
	bool IsComboActive(FGameplayTag Tag) const;

	UFUNCTION(BlueprintPure, Category = "Combo")
	bool IsGraphRunning() const { return GraphState.GraphAsset != nullptr; }

	UFUNCTION(BlueprintPure, Category = "Combo")
	FVA_GraphRuntimeState GetGraphState() const { return GraphState; }

	// True when this machine walks the graph and creates steps. False for the server copy of a remote client's pawn.
	UFUNCTION(BlueprintPure, Category = "Combo")
	bool IsDriver() const;

	FGuid GetActiveNodeGuid() const;

	UPROPERTY(BlueprintAssignable, Category = "Combo")
	FVA_OnComboGraphFinished OnComboGraphFinished;

	// Broadcast just before OnComboGraphFinished, for C++ listeners that cannot bind a dynamic delegate, such as StateTree tasks
	FVA_OnComboGraphFinishedNative OnComboGraphFinishedNative;

	// Events and tags

	UFUNCTION(BlueprintCallable, Category = "Combo|Events")
	void SendComboEvent(FGameplayTag EventTag);

	// Runs the Hit payloads of the current combo node with HitActor as the context target. The server and the client that drives the pawn run
	// payloads, other machines ignore it. VA_ComboSequencerTracer reports the owner's trace hits.
	UFUNCTION(BlueprintCallable, Category = "Combo|Events")
	void ReportHit(AActor* HitActor);

	// ReportHit with the hit result in the payload context. The hit result's actor is the context target.
	void ReportHit(const FHitResult& Hit);

	// ReportHit for the node of step StepId: the current node, or the node before it for a hit that arrives after the next node started.
	// An older step or -1 runs nothing.
	void ReportHitForStep(const FHitResult& Hit, int32 StepId);

	// The hit result of an actor-only hit names the actor at its location
	void ReportHitForStep(AActor* HitActor, int32 StepId);

	// The step id of the current combo node on this machine, -1 when no node of a running combo started here. The current node is the node
	// whose payloads ran last, so on the server it is still the previous node while OnStepStarted reports a remote driver's next step.
	int32 GetHitStepId() const { return HitSteps[0].bValid ? HitSteps[0].Data.StepId : INDEX_NONE; }

	// Counted. The tag stays while its count is above zero.
	UFUNCTION(BlueprintCallable, Category = "Combo|Tags")
	void AddLooseTag(FGameplayTag Tag);

	UFUNCTION(BlueprintCallable, Category = "Combo|Tags")
	void RemoveLooseTag(FGameplayTag Tag);

	// AddLooseTag now and RemoveLooseTag after Seconds, on this machine only
	UFUNCTION(BlueprintCallable, Category = "Combo|Tags")
	void AddLooseTagFor(FGameplayTag Tag, float Seconds);

	UFUNCTION(BlueprintPure, Category = "Combo|Tags")
	bool HasOwnerTag(FGameplayTag Tag) const;

	// Union of the loose tags, the owner's IGameplayTagAssetInterface and every registered tag source. OutTags is reset first.
	UFUNCTION(BlueprintCallable, Category = "Combo|Tags")
	void GetOwnerTags(FGameplayTagContainer& OutTags) const;

	// Loose tags and their counts, parallel arrays
	const TArray<FGameplayTag>& GetLooseTagKeys() const { return LooseTagKeys; }
	const TArray<int32>& GetLooseTagCounts() const { return LooseTagCounts; }

	void RegisterTagSource(TScriptInterface<IGameplayTagAssetInterface> Source);
	void UnregisterTagSource(TScriptInterface<IGameplayTagAssetInterface> Source);

	// Entry points for an executor that owns another tag and event system, for example the GAS bridge
	void NotifyOwnerTagChanged(FGameplayTag Tag, int32 NewCount);
	void HandleExternalComboEvent(FGameplayTag EventTag);

	// The owner tags the rule conditions of the registered assets use. Tag sources other than the loose tags report changes of these through
	// NoteConditionTagChanged.
	const TArray<FGameplayTag>& GetConditionTags() const { return ConditionTags; }

	// The gameplay events the rules of the registered assets wait for. On the server, a remote driver's events reach the event check through
	// SendComboEvent, HandleExternalComboEvent and NotifyOwnerTagChanged.
	const TArray<FGameplayTag>& GetEventTags() const { return EventTags; }

	// Server: records that a condition tag, or a child of one, was added to or removed from the owner now. A remote step that arrives within the
	// grace window after the change cannot be rejected by a condition on that tag, because its client chose with older tags.
	void NoteConditionTagChanged(FGameplayTag Tag);

	// The owning connection's round trip plus one net update interval of the owner, at most MaxConditionGraceWindow, so a faked ping cannot
	// widen it further. The event check waits as long for an event the server has not seen yet.
	double GetConditionGraceWindow() const;

	static constexpr double MaxConditionGraceWindow = 0.5;

	// Collects the condition tags, the event tags and the input actions with hold times again and tells the executor. Registering or removing an
	// asset does this, so call it only after editing the rules of a registered asset at runtime.
	void RefreshConditionTags();

	FVA_OnLooseTagChanged OnLooseTagChanged;
	FVA_OnComboEventSent OnComboEventSent;

	// Charging. While a charge lasts the owner has the loose tag VA_ComboSequencer.State.Charging and the LevelTag of the charge state.

	UFUNCTION(BlueprintPure, Category = "Combo|Charge")
	const FVA_ComboChargeState& GetChargeState() const { return ChargeState; }

	// On every machine when the charge starts, reaches another level or ends
	UPROPERTY(BlueprintAssignable, Category = "Combo|Charge")
	FVA_OnChargeChanged OnChargeChanged;

	// AI: while set, an AI owner resolves Action's charge levels on each node as a player's release after Seconds of hold does: the highest level
	// at or below Seconds, rule order within a level, lower levels when conditions fail, the tap at 0. Without it AI takes the rules in order.
	// Players are not affected.
	UFUNCTION(BlueprintCallable, Category = "Combo|Charge")
	void SetAIChargeHold(const UInputAction* Action, float Seconds);

	UFUNCTION(BlueprintCallable, Category = "Combo|Charge")
	void ClearAIChargeHold(const UInputAction* Action);

	// The movement input direction and the held modifiers the driver reads now for the running graph's rules (FVA_NodeTransitionRule::Direction
	// and ModifierAction). Empty without a running graph whose rules have such conditions.
	FVA_ComboInputState SampleInputState() const;

	// The same for the rules of Asset, whose modifier list orders the held modifiers
	FVA_ComboInputState SampleInputState(const UVA_GraphAsset* Asset) const;

	// Targeting

	UFUNCTION(BlueprintPure, Category = "Combo|Targeting")
	AActor* GetCurrentTarget() const;

	UFUNCTION(BlueprintCallable, Category = "Combo|Targeting")
	void SetCurrentTarget(AActor* NewTarget);

	UFUNCTION(BlueprintPure, Category = "Combo|Targeting")
	bool IsValidTarget(const AActor* Target) const;

	UPROPERTY(BlueprintAssignable, Category = "Combo|Targeting")
	FVA_OnTargetChanged OnTargetChanged;

	UPROPERTY(EditDefaultsOnly, Category = "Combo|Targeting")
	FGameplayTagContainer TargetMustHaveTags;

	UPROPERTY(EditDefaultsOnly, Category = "Combo|Targeting")
	FGameplayTagContainer TargetMustNotHaveTags;

	UFUNCTION(BlueprintPure, Category = "Combo|Targeting")
	int32 GetTeamID() const { return TeamID; }

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Combo|Targeting")
	void SetTeamID(int32 NewTeamID);

	// Actors currently attacking the owner. Replicated to the owner only.
	const TArray<TObjectPtr<AActor>>& GetAttackers() const { return Attackers; }

	void AddAttacker(AActor* Attacker);
	void RemoveAttacker(AActor* Attacker);

	// Executor

	UVA_ComboExecutor* GetExecutor() const { return Executor; }

	// Replaces the executor chosen at BeginPlay. The executor's outer must be this component.
	void SetExecutor(UVA_ComboExecutor* NewExecutor);

	ACharacter* GetOwnerCharacter() const { return OwnerCharacter; }

	// Step protocol

	// Server check of a step from an untrusted driver. OutRejectReason gets a static string when the step fails, nullptr when it passes.
	bool ValidateStep(const FVA_ComboStep& Step, const TCHAR** OutRejectReason = nullptr) const;

	// Commits the timing credit of a step from a remote driver and records it as the authoritative node
	void AcceptStep(const FVA_ComboStep& Step);

	// Authority only. Seconds the timing check requires before Step may follow the server's last accepted node, 0 when the step's origin is not
	// found.
	double GetStepRequiredTime(const FVA_ComboStep& Step) const;

	// Authority only. Seconds the remote driver's measured hold falls short of the hold time of the step's rule, which the timing credit pays.
	// 0 for a rule without hold time or when the step's origin is not found. OutHoldEnd gets the server time the hold ended, the end message's
	// arrival or now, and the lowest double without a hold.
	double GetStepChargeShortfall(const FVA_ComboStep& Step, double* OutHoldEnd = nullptr) const;

	// The rule that entered Step's node, nullptr for the first node of a run. The driver knows the rule it took, also through transition nodes.
	// For a remote driver's step the server takes the origin rule ValidateStep resolved. Valid for the driver's current node and the server's.
	const FVA_NodeTransitionRule* GetStepEntryRule(const FVA_ComboStep& Step) const;

	// Authority only. The montage the server plays for its current node, its rate in montage seconds per second and its position when it
	// started. The step timing check times the next step against it instead of the node's Montage and Speed. The next accepted step clears it.
	// The start position is read again from AnimInstance after the montage jumps to its start section.
	void SetServerNodeMontage(UAnimInstance* AnimInstance, UAnimMontage* Montage, float EffectivePlayRate, float StartPosition);

	// Rolls back the current run when StepId belongs to it
	void HandleStepRejected(uint8 StepId);

	// Called by the executor when the node started for StepId ends
	void HandleNodeFinished(uint8 StepId, bool bInterrupted);

	// Runs the payloads of the step's node that run on Role. The component calls it after ExecuteNode on the driver and after a remote step's
	// playback on the server, unless the executor handles payloads itself. On the server, the server-only payloads of a step whose event the
	// server has not seen yet wait for the event and are dropped if the claim expires.
	void RunNodePayloads(const FVA_ComboStep& Step, EVA_ComboPayloadRole Role);

	// On the driver once the executor started or completed a combo node's step, and on authority when AcceptStep accepts a remote driver's step
	FVA_OnStepStarted OnStepStarted;

	// Every combo component's OnStepStarted, right after it, for code that serves all combo components
	static FVA_OnStepStarted OnAnyStepStarted;

	// On the driver when a server reject stopped the current run
	FVA_OnStepRejected OnStepRejected;

	// On authority for each rejected step of a remote driver. Reason is a static string.
	FVA_OnServerStepRejected OnServerStepRejected;

	// Fills OutState with this component's driver and server state, for the gameplay debugger and tests
	void GetDebugState(FVA_ComboDebugState& OutState) const;

	UFUNCTION(Server, Reliable)
	void Server_ExecuteStep(const FVA_ComboStep& Step);

	UFUNCTION(Client, Reliable)
	void Client_RejectStep(uint8 StepId);

	UFUNCTION(Client, Reliable)
	void Client_CancelCombo(uint8 StepId);

	// The driver's press (bPressed) and release of an input action with hold times on a registered asset, sent when they happen. The server
	// keeps the last press and release of each action and measures a charged step's hold from their arrivals. A driver that withholds the
	// release stays charging on the server, with its tags, ChargingEffect and the time the timing credit does not earn while it holds, so the
	// claim costs what a real hold costs.
	UFUNCTION(Server, Reliable)
	void Server_ChargeInput(const UInputAction* Action, bool bPressed);

	// Authority only. Replicates montage playback to simulated proxies.
	void SetPlaybackRep(UAnimMontage* Montage, float PlayRate, float ServerStartTime, float StartPosition = 0.f, float BlendInTime = -1.f);
	void ClearPlaybackRep();

	// False skips the server's step timing check
	UPROPERTY(EditAnywhere, Category = "Combo|Network")
	bool bValidateStepTiming = true;

	// False skips the server's event check. A remote step for a rule whose only trigger is a gameplay event needs that event raised on the server
	// as well, from GetConditionGraceWindow before the origin node's step to the same window after this step, or the server cancels the combo.
	// The server must decide the event itself: raising a client's report unchecked lets a cheater report a hit on a miss.
	// Events that a VA_AnimNotify_ComboEvent or VA_AnimNotifyState_Tags on the node montage raises are checked by the step timing instead,
	// because the step stops that montage on the server before its notify can fire. Such a notify sets the earliest follow-up time for its event
	// also when game code raises the same event earlier, so raise each event from one source per montage. Turn it off when the game raises
	// events only on the owning client.
	UPROPERTY(EditAnywhere, Category = "Combo|Network")
	bool bValidateStepEvents = true;

	// Seconds a remote driver can bank by being slower than the earliest transition times, so steps that arrive together after a resend still pass
	UPROPERTY(EditAnywhere, Category = "Combo|Network", meta = (ClampMin = "0"))
	float StepTimingBurst = 0.5f;

	// Seconds the timing credit may go below zero before a step is rejected
	UPROPERTY(EditAnywhere, Category = "Combo|Network", meta = (ClampMin = "0"))
	float StepTimingTolerance = 0.15f;

#if WITH_EDITOR
	// Fires when the driver's current node changes and with an invalid guid when the graph stops
	static FVA_OnDebugNodeChanged OnDebugNodeChanged;
#endif

protected:
	UFUNCTION()
	void OnRep_PlaybackRep();

	UFUNCTION()
	void OnRep_ChargeState(const FVA_ComboChargeState& PreviousState);

	UFUNCTION()
	void HandleControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);

	UFUNCTION()
	void HandlePawnRestarted(APawn* Pawn);

	// 0 means no team. Targets are filtered out only when both components have the same non-zero team.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category = "Combo|Targeting")
	int32 TeamID = 0;

private:
	UVA_ComboExecutor* CreateDefaultExecutor();

	bool IsPlayerControlled() const;
	double GetServerWorldTime() const;
	const UVA_GraphNodeInfo* GetCurrentNodeInfo() const;

	bool StartGraph(UVA_GraphAsset* Graph);
	void SetCurrentNode(int32 NodeIndex, int32 TransitionIndex);
	bool ExecuteCurrentNode();
	// After an interrupt the combo requested for a pending press or event, that trigger's rule is taken. Otherwise the node-end order decides.
	void ProceedAfterNode(bool bAfterComboInterrupt);
	bool ValidateTransition(const FVA_NodeTransitionRule& Rule, bool bServerVerification) const;
	bool PassesConditions(const FVA_NodeTransitionRule& Rule) const;
	bool MatchesPendingTrigger(const FVA_NodeTransitionRule& Rule) const;

	// The input a decision on Asset's rules checks them against: the pending trigger's, sampled when it came, else the input now
	FVA_ComboInputState GetDecisionInput(const UVA_GraphAsset* Asset) const;

	// The first rule of the current node that matches the pending trigger and passes its conditions now, INDEX_NONE without one
	int32 FindPendingRule() const;

	// Clears a pending uncharged press older than the node's InputBufferTime
	void DropStalePress(const UVA_GraphNodeInfo& NodeInfo);

	bool PassesMovementModeFilter(const UVA_GraphNodeInfo& NodeInfo) const;
	bool IsInTransitionWindow() const;

	// Rule is the rule the combo interrupts the node for, whose blend-in time the node's montage blends out over
	void RequestInterrupt(const FVA_NodeTransitionRule* Rule = nullptr);
	void ApplyPendingTransition();
	void HandleComboEvent(FGameplayTag EventTag);
	void NotifyLooseTagChanged(FGameplayTag Tag, int32 NewCount);
	void HandleOwnerTagChanged(FGameplayTag Tag, int32 NewCount);
	void BroadcastDebugNodeChanged(const UVA_GraphAsset* Asset, int32 NodeIndex) const;

	// Server validation helpers

	// Unsure when a condition tag that changed within the grace window decides the result. Validators and unchanged tags are checked now.
	enum class EServerConditions : uint8
	{
		Pass,
		Fail,
		Unsure
	};
	EServerConditions EvaluateServerConditions(const UVA_GraphAsset& Asset, const FVA_NodeTransitionRule& Rule) const;
	bool ChangedWithinGraceWindow(const FGameplayTag& Tag) const;

	bool IsHopReachable(const UVA_GraphAsset& Asset, int32 FromNodeIndex, int32 OutputIndex, int32 HopNodeIndex) const;
	bool PassesServerRule(const UVA_GraphAsset& Asset, int32 NodeIndex, int32 RuleIndex) const;

	// True when every trigger of the rule belongs to an earlier rule of the node that passes its conditions on the server, which the driver would
	// have taken instead
	bool SkipsEarlierServerRule(const UVA_GraphAsset& Asset, int32 NodeIndex, int32 RuleIndex) const;

	// True when the rule cannot interrupt and an earlier rule without input or event passes its conditions on the server, which the driver takes
	// at the node end. A rule that can interrupt is not checked, because the server cannot tell an interrupt step from a node-end step.
	bool SkipsEarlierUntriggeredServerRule(const UVA_GraphAsset& Asset, int32 NodeIndex, int32 RuleIndex) const;

	// Finds the node and transition the step leaves, in Step.GetOriginAsset(). OutOriginIndex stays INDEX_NONE for a new combo. Returns the reject
	// reason, or nullptr.
	const TCHAR* ResolveStepOrigin(const FVA_ComboStep& Step, int32& OutOriginIndex, int32& OutOriginTransition) const;

	// Seconds the server's node must run before the step may leave it
	double GetRequiredStepTime(const UVA_GraphAsset& Asset, int32 OriginIndex, int32 OriginTransition) const;

	// The montage position the server's current node started at when no executor reported its montage: the start of its entry rule's section
	float GetServerEntryPosition() const;

	// Timing credit after a step that requires Required seconds: min(Burst, Credit + Elapsed - max(Required, HoldEnd - LastAcceptTime)) - Shortfall.
	// A step without a hold passes the lowest double as HoldEnd and 0 as Shortfall. Below -StepTimingTolerance the step is rejected.
	double ComputeTimingCredit(double Required, double HoldEnd, double Shortfall, double& OutElapsed) const;

	// Authoritative node state, playback replication and the debug broadcast, without the timing credit. EntryNode and EntryRule are the rule that
	// entered the step's node, in the step's origin asset, INDEX_NONE for none.
	void RecordServerStep(const FVA_ComboStep& Step, int32 EntryNode, int32 EntryRule);

	// Reads the server node montage's start position once, after its section jump, from the current position less the time played since
	void FinalizeServerNodeStartPosition() const;

	void ClearAuthoritativeState();

	// Server event check, for a remote driver

	// Records a rule event this server saw. It settles the oldest open claim it matches, or stays as a receipt.
	void NoteServerEvent(FGameplayTag Tag);

	// The event the step's rule waited for when the server must see it raised: the GameplayEvent of a rule whose only trigger is that event and
	// that no notify on the origin montage raises. Invalid otherwise.
	FGameplayTag GetStepEventToSettle(const FVA_ComboStep& Step) const;

	// Consumes the oldest receipt of Event from after OriginStartTime less the grace window, or opens a claim for the step
	void SettleStepEvent(const FVA_ComboStep& Step, FGameplayTag Event, double OriginStartTime);

	void RecordServerReject(const FVA_ComboStep& Step, const TCHAR* Reason);

	// Runs the payloads that wait in a claim the server's event settled
	struct FEventClaim;
	void RunWaitingServerPayloads(const FEventClaim& Claim);

	// Cancels the combo when a claim expired
	void HandleEventClaimTimer();
	void ScheduleEventClaimTimer();
	void ClearEventChecks();

	// Charging

	// Driver: starts a charge on the current node when the held press of an action with hold times counts for it
	void TryStartDriverCharge();

	// Driver: the charged action was released, or the node ended with it held. Its hold resolves the pending rule.
	void ResolveDriverCharge(bool bAtNodeEnd);

	// The rule a charge of Action held for Hold takes: the first rule of the highest level reached that has a rule whose conditions pass
	int32 ResolveChargeRule(const UVA_GraphNodeInfo& NodeInfo, const UInputAction* Action, double Hold) const;

	// The AI charge hold of Action when the owner is AI and Action has levels on NodeInfo, negative otherwise
	float GetAIChargeHold(const UVA_GraphNodeInfo& NodeInfo, const UInputAction* Action) const;

	// Server: starts the remote driver's charge on the server's node when its press counts for that node
	void TryStartServerCharge();

	// Server: ends the charging state of the remote driver's charge, at its release, a step leaving the node, the node end or a stop. The press
	// and release times stay.
	void StopServerCharge();

	void StartCharge(const UVA_GraphNodeInfo& NodeInfo, const UInputAction& Action, double StartTime);
	void StopCharge();
	void UpdateChargeLevel(const UInputAction& Action);
	double GetChargeClock() const;
	void SetChargeState(const FVA_ComboChargeState& NewState);
	void ApplyChargeState(const FVA_ComboChargeState& PreviousState);

	// The shortfall of the measured hold against the hold time of the step's rule and the server time the hold ended, or the reject reason when
	// the remote driver sent no charge start for it or the start does not count for the origin node
	const TCHAR* GetChargeShortfall(const UVA_GraphAsset& Asset, int32 OriginIndex, int32 OriginTransition, double& OutShortfall, double& OutHoldEnd) const;

	// Input
	APlayerController* GetLocalPlayerController() const;
	void RefreshInputBindings();
	void RemoveInputBindings();
	void BindTransitionListeners(const UVA_GraphAsset& Asset);
	void RemoveTransitionListeners();
	void HandleActivationInput(const FInputActionInstance& Instance);
	void HandleTransitionInput(const FInputActionInstance& Instance);
	void HandleChargeInput(const FInputActionInstance& Instance);

	// Targeting
	AActor* PickBestTarget(const UVA_GraphNodeInfo& NodeInfo, FVA_ComboStepData& InOutData);
	AActor* FindBestScoredTarget(const UVA_GraphNodeInfo& NodeInfo);
	FVector ComputeWarpLocation(const AActor& Target, const UVA_GraphNodeInfo& NodeInfo) const;
	void WriteWarpTowards(const AActor& Target, const UVA_GraphNodeInfo& NodeInfo, FVA_ComboStepData& InOutData) const;
	FVector GetGroundLocationBelowOwner(float MaxDistance) const;

	static bool IsStepIdAtOrAfter(uint8 StepId, uint8 ReferenceId) { return static_cast<int8>(static_cast<uint8>(StepId - ReferenceId)) >= 0; }

	UPROPERTY(Transient)
	TObjectPtr<ACharacter> OwnerCharacter = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UVA_ComboExecutor> Executor = nullptr;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UVA_GraphAsset>> ComboAssets;

	// The registered assets that only links from other registered assets registered. RemoveComboAsset removes them once no remaining asset links
	// to them.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UVA_GraphAsset>> LinkedComboAssets;

	UPROPERTY(Transient)
	TObjectPtr<AActor> CurrentTarget = nullptr;

	UPROPERTY(Replicated)
	TArray<TObjectPtr<AActor>> Attackers;

	UPROPERTY(ReplicatedUsing = OnRep_PlaybackRep)
	FVA_ComboPlaybackRep PlaybackRep;

	// How long the montage of PlaybackRep had played on the server at the owner's latest replication, -1 once it stopped. A client receives it
	// only with the owner's first replication, where a late joiner starts the montage from it.
	UPROPERTY(Replicated)
	float PlaybackElapsed = 0.f;

	// Set by the first OnRep_PlaybackRep on a client. PlaybackElapsed counts only there.
	bool bPlaybackElapsedUsed = false;

	// Driver state
	UPROPERTY(Transient)
	FVA_GraphRuntimeState GraphState;

	// The last press or event the current node has a rule for: an input action with its trigger event, or an event tag. The transition
	// resolves it to a rule when it is applied, so the rule's conditions are checked then.
	// A charged press carries its hold in place of the trigger event, and resolves to a level. Time is the GetChargeClock time of an uncharged
	// press, which InputBufferTime limits. Input is the movement direction and held modifiers when the trigger came.
	struct FPendingTrigger
	{
		const UInputAction* Action = nullptr;
		double Time = 0.0;
		FGameplayTag EventTag;
		float ChargeHold = -1.f;
		uint8 TriggerEvent = 0;
		FVA_ComboInputState Input;

		bool IsCharged() const { return ChargeHold >= 0.f; }
		bool HasTrigger() const { return Action || EventTag.IsValid(); }
	};
	FPendingTrigger PendingTrigger;

	// World time the current combo node started
	double NodeStartTime = 0.0;

	// The last press of an action with hold times while it is held, with its world time
	const UInputAction* HeldChargeAction = nullptr;
	double HeldChargePressTime = 0.0;

	int32 CurrentTransitionIndex = INDEX_NONE;
	int32 ChainDepth = 0;

	// The combo node and rule that entered the current node, in EntryAsset. A transition node or link passes them on, Start enters with none.
	UPROPERTY(Transient)
	TObjectPtr<UVA_GraphAsset> EntryAsset = nullptr;

	int32 EntryNodeIndex = INDEX_NONE;
	int32 EntryRuleIndex = INDEX_NONE;

	// The way from the entry to the current node passed a link to another graph, so its step names its origin (FVA_ComboStep::OriginGraphAsset)
	bool bEntryLinked = false;
	uint8 NextStepId = 0;
	uint8 RunFirstStepId = 0;
	uint8 ActiveStepId = 0;
	bool bNodeRunning = false;
	bool bInterruptRequested = false;
	bool bRunExecutedNode = false;
	bool bBroadcastingComboEvent = false;
	bool bBroadcastingLooseTag = false;

	// The charge state comes from the remote driver's charge input on the server
	bool bServerCharge = false;

	// Charge, see GetChargeState. The driver and the server set it, simulated proxies receive it.
	UPROPERTY(ReplicatedUsing = OnRep_ChargeState)
	FVA_ComboChargeState ChargeState;

	// The node info whose levels the charge reads, and the time its hold counts from: world time on the driver, server time on the server
	TWeakObjectPtr<const UVA_GraphNodeInfo> ChargeNodeInfo;
	double ChargeStartTime = 0.0;

	// The next hold time the charge waits for, negative when it has reached the last. The component ticks only while it waits.
	float NextChargeHoldTime = -1.f;

	// Input actions with hold times on a registered asset, collected with the condition tags. The driver listens to their press and release.
	TArray<const UInputAction*> ChargedActions;

	// SetAIChargeHold's holds. The action is only compared, never read.
	struct FAIChargeHold
	{
		const UInputAction* Action = nullptr;
		float Seconds = 0.f;
	};
	TArray<FAIChargeHold> AIChargeHolds;

	// Server, for a remote driver: the last press and release of each input action with hold times, as server arrival times. The release is far
	// in the future while the action is held.
	struct FChargeInput
	{
		const UInputAction* Action = nullptr;
		double PressTime = 0.0;
		double ReleaseTime = TNumericLimits<double>::Max();
	};
	TArray<FChargeInput> ServerChargeInputs;

	// Authoritative state, written by AcceptStep
	UPROPERTY(Transient)
	TObjectPtr<UVA_GraphAsset> ServerGraphAsset = nullptr;

	// Timing budget. Not reset by ClearAuthoritativeState, so a cancel and restart gets no credit beyond the time that passed.
	double TimingCredit = 0.0;

	// Far in the past until the first accepted step, which makes the first elapsed time very large
	double LastAcceptTime = -UE_BIG_NUMBER;

	int32 ServerCurrentNodeIndex = INDEX_NONE;

	// In ServerPreviousAsset, the step's origin asset
	int32 ServerPreviousNodeIndex = INDEX_NONE;
	TWeakObjectPtr<const UVA_GraphAsset> ServerPreviousAsset;

	// The node and rule that entered the server's current node, in ServerEntryAsset, see GetStepEntryRule
	UPROPERTY(Transient)
	TObjectPtr<UVA_GraphAsset> ServerEntryAsset = nullptr;

	int32 ServerEntryNodeIndex = INDEX_NONE;
	int32 ServerEntryRuleIndex = INDEX_NONE;

	// Set by SetServerNodeMontage for the current server node
	double ServerNodeMontageStartTime = 0.0;
	TWeakObjectPtr<UAnimInstance> ServerNodeAnimInstance;
	TWeakObjectPtr<UAnimMontage> ServerNodeMontage;
	float ServerNodePlayRate = 1.f;
	mutable float ServerNodeStartPosition = 0.f;
	mutable bool bStartPositionFinal = false;

	uint8 ServerStepId = 0;
	bool bServerNodeActive = false;
	bool bWarnedUnseenEvent = false;

	// Target the validators see while ValidateStep runs
	mutable AActor* ValidationTarget = nullptr;
	mutable bool bValidatingStep = false;

	// The step's input while ValidateStep checks the rules
	mutable FVA_ComboInputState ValidationInput;

	// Loose tags, counted. LooseTagCounts is parallel to LooseTagKeys.
	FGameplayTagContainer LooseTags;
	TArray<FGameplayTag> LooseTagKeys;
	TArray<int32> LooseTagCounts;

	TArray<TWeakInterfacePtr<IGameplayTagAssetInterface>> TagSources;

	// The registered assets' condition tags and when each last changed on this server, parallel arrays. The set is small.
	TArray<FGameplayTag> ConditionTags;
	TArray<double> ConditionTagChangeTimes;

	// Set while ValidateStep runs: a condition tag that changed after this world time cannot reject the step
	mutable double ConditionChangeCutoff = TNumericLimits<double>::Max();

	// The last step the timing check timed, and the last reject reason on this server, for GetDebugState
	mutable double LastRequiredTime = 0.0;
	mutable double LastElapsedTime = 0.0;
	const TCHAR* LastServerRejectReason = nullptr;

	// The registered assets' rule events, collected with the condition tags. The set is small.
	TArray<FGameplayTag> EventTags;

	// Server, for a remote driver: rule events seen on this server with their server times, oldest first. Each settles one step at most.
	struct FEventReceipt
	{
		double Time = 0.0;
		FGameplayTag Tag;
	};
	static constexpr int32 MaxEventReceipts = 8;
	TArray<FEventReceipt, TInlineAllocator<MaxEventReceipts>> EventReceipts;

	// Server, for a remote driver: accepted steps whose event this server has not seen yet, oldest first. The combo is cancelled when one passes
	// its Deadline. The step's server-only payloads wait in the claim.
	struct FEventClaim
	{
		FVA_ComboStepData Data;
		double Deadline = 0.0;
		TWeakObjectPtr<UVA_GraphAsset> GraphAsset;
		TWeakObjectPtr<UVA_GraphAsset> OriginGraphAsset;
		TWeakObjectPtr<AActor> Target;
		FGameplayTag Event;

		// Hits of the step's node while the claim was open. Their server-only Hit payloads wait as well.
		TArray<FHitResult, TInlineAllocator<2>> Hits;
		bool bServerPayloadsWaiting = false;
	};
	TArray<FEventClaim, TInlineAllocator<2>> EventClaims;
	FTimerHandle EventClaimTimer;

	// The steps of the last two nodes whose payloads ran on this machine, newest first, for ReportHitForStep. A stop of the run clears them.
	struct FHitStep
	{
		FVA_ComboStepData Data;
		TWeakObjectPtr<UVA_GraphAsset> GraphAsset;
		TWeakObjectPtr<UVA_GraphAsset> OriginGraphAsset;
		bool bValid = false;
	};
	FHitStep HitSteps[2];

	// Reused so tag checks do not allocate
	mutable FGameplayTagContainer OwnerTagsScratch;
	mutable FGameplayTagContainer SourceTagsScratch;
	mutable FGameplayTagContainer TargetTagsScratch;

	// Stops recursion when the owner's IGameplayTagAssetInterface asks this component for its tags
	mutable bool bGatheringOwnerTags = false;

	// Input bindings on the local player controller
	TWeakObjectPtr<UEnhancedInputComponent> BoundInputComponent;
	TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> BoundInputSubsystem;
	TArray<TObjectPtr<UInputMappingContext>> AddedMappingContexts;
	TArray<const UInputAction*> ActivationActions;

	// Activation and charge bindings
	TArray<uint32> InputBindingHandles;
	TWeakObjectPtr<UEnhancedInputComponent> ListenerInputComponent;

	struct FTransitionBinding
	{
		const UInputAction* Action = nullptr;
		uint32 Handle = 0;
		uint8 TriggerEvent = 0;
	};
	TArray<FTransitionBinding> TransitionBindings;

	// Targeting scratch
	struct FTargetCandidate
	{
		AActor* Actor = nullptr;
		FVector Location = FVector::ZeroVector;
		float Score = 0.f;
	};
	TArray<FTargetCandidate> TargetCandidates;
	TArray<FOverlapResult> TargetOverlaps;

	// Simulated proxy playback
	TWeakObjectPtr<UAnimMontage> SimulatedMontage;
};
