// Copyright (c) 2026 Vanan Andreas.

#include "Execution/VA_ComboExecutor_Ability.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Abilities/GameplayAbility.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Abilities/VA_ComboAbility.h"
#include "ActorComponents/VA_ComboComponent.h"
#include "CoreGlobals.h"
#include "Engine/World.h"
#include "Execution/VA_ComboNodeAbilitySettings.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameplayEffect.h"
#include "GameplayPrediction.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Net/VA_ComboAbilityTargetData.h"
#include "TimerManager.h"
#include "VA_ComboProfiling.h"
#include "VA_ComboSequencerGASLog.h"
#include "VA_ComboSequencerGASTags.h"
#include "VA_ComboSequencerTags.h"

DECLARE_CYCLE_STAT(TEXT("Ability ExecuteNode"), STAT_VA_Combo_AbilityExecuteNode, STATGROUP_VA_Combo);
DECLARE_CYCLE_STAT(TEXT("Ability Activated"), STAT_VA_Combo_AbilityActivated, STATGROUP_VA_Combo);
DECLARE_CYCLE_STAT(TEXT("Ability Ended"), STAT_VA_Combo_AbilityEnded, STATGROUP_VA_Combo);

namespace VA_ComboExecutor_AbilityPrivate
{
	// Ability classes already reported, so each warning or ensure shows once per class and session
	TSet<const UClass*> WarnedNotPredicted;
	TSet<const UClass*> WarnedNoValidation;
	TSet<const UClass*> WarnedUnvalidatedActivation;
	TSet<const UClass*> ReportedMissingGuardTag;

	const UVA_GraphNodeInfo* GetStepNodeInfo(const FVA_ComboStep& Step)
	{
		return Step.GraphAsset ? Cast<UVA_GraphNodeInfo>(Step.GraphAsset->GetNodeInfo(Step.Data.CurrentNodeIndex)) : nullptr;
	}

	// Only asset data decides this, so a client cannot trigger the ensure
	void EnsureGuardTag(const UClass* AbilityClass)
	{
		const UGameplayAbility* AbilityCDO = AbilityClass ? AbilityClass->GetDefaultObject<UGameplayAbility>() : nullptr;
		if (!AbilityCDO || AbilityCDO->GetAssetTags().HasTagExact(VA_ComboSequencerGASTags::Ability_ComboStep)
			|| ReportedMissingGuardTag.Contains(AbilityClass))
		{
			return;
		}

		ReportedMissingGuardTag.Add(AbilityClass);
		ensureAlwaysMsgf(false,
			TEXT(
				"%s runs combo nodes but lacks the VA_ComboSequencer.Ability.ComboStep asset tag, so a client can activate it outside a validated combo step."),
			*GetNameSafe(AbilityClass));
	}
} // namespace VA_ComboExecutor_AbilityPrivate

TSubclassOf<UVA_ComboNodeExecutionSettings> UVA_ComboExecutor_Ability::GetNodeSettingsClass() const
{
	return UVA_ComboNodeAbilitySettings::StaticClass();
}

TSubclassOf<UGameplayAbility> UVA_ComboExecutor_Ability::GetAbilityClass(const UVA_GraphNodeInfo& NodeInfo)
{
	const UVA_ComboNodeAbilitySettings* Settings = Cast<UVA_ComboNodeAbilitySettings>(NodeInfo.ExecutionSettings);
	return Settings && Settings->AbilityClass ? Settings->AbilityClass : TSubclassOf<UGameplayAbility>(UVA_ComboAbility::StaticClass());
}

FGameplayTag UVA_ComboExecutor_Ability::GetTriggerTag(const UVA_GraphNodeInfo& NodeInfo)
{
	const UVA_ComboNodeAbilitySettings* Settings = Cast<UVA_ComboNodeAbilitySettings>(NodeInfo.ExecutionSettings);
	return Settings && Settings->AbilityTriggerTag.IsValid() ? Settings->AbilityTriggerTag : FGameplayTag(VA_ComboSequencerGASTags::Ability_Attack);
}

void UVA_ComboExecutor_Ability::Initialize()
{
	Super::Initialize();

	TryBindAbilitySystem();
}

void UVA_ComboExecutor_Ability::Deinitialize()
{
	RemoveGraphBindings();
	UnbindAbilitySystem();

	Super::Deinitialize();
}

void UVA_ComboExecutor_Ability::TryBindAbilitySystem()
{
	// A run keeps the path it started on
	if (!GetComponent()->IsGraphRunning())
	{
		UpdateAbilitySystemBinding();
	}
}

void UVA_ComboExecutor_Ability::UpdateAbilitySystemBinding()
{
	const ACharacter* Character = GetComponent()->GetOwnerCharacter();
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetComponent()->GetOwner());
	if (!ASC && Character)
	{
		ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Character->GetPlayerState());
	}

	// A destroyed ASC reads as null like a missing one, so only a live match skips the unbind that clears its stale state
	if (ASC && ASC == AbilitySystem.Get())
	{
		return;
	}

	UnbindAbilitySystem();
	if (ASC)
	{
		BindAbilitySystem(*ASC);
	}
}

void UVA_ComboExecutor_Ability::BindAbilitySystem(UAbilitySystemComponent& ASC)
{
	UVA_ComboComponent* Component = GetComponent();
	AbilitySystem = &ASC;
	bWarnedAvatarMismatch = false;

	Component->RegisterTagSource(&ASC);

	// Window-gated interrupts can open from a gameplay effect tag as well as from the montage notify
	TransitionWindowHandle = ASC.RegisterGameplayTagEvent(VA_ComboSequencerTags::State_TransitionWindow, EGameplayTagEventType::NewOrRemoved)
								 .AddUObject(this, &UVA_ComboExecutor_Ability::HandleTagChanged);

	AbilityActivatedHandle = ASC.AbilityActivatedCallbacks.AddUObject(this, &UVA_ComboExecutor_Ability::HandleAbilityActivated);
	AbilityFailedHandle = ASC.AbilityFailedCallbacks.AddUObject(this, &UVA_ComboExecutor_Ability::HandleAbilityFailed);
	AbilityEndedHandle = ASC.OnAbilityEnded.AddUObject(this, &UVA_ComboExecutor_Ability::HandleAbilityEnded);

	const TArray<FGameplayTag>& LooseTagKeys = Component->GetLooseTagKeys();
	const TArray<int32>& LooseTagCounts = Component->GetLooseTagCounts();
	for (int32 TagIndex = 0; TagIndex < LooseTagKeys.Num(); ++TagIndex)
	{
		OnLooseTagChanged(LooseTagKeys[TagIndex], LooseTagCounts[TagIndex]);
	}

	if (Component->GetOwnerRole() == ROLE_Authority)
	{
		for (const UVA_GraphAsset* Asset : Component->GetComboAssets())
		{
			GrantAbilities(*Asset);
		}
	}

	BindServerTagEvents();
	UpdateGuard();
}

void UVA_ComboExecutor_Ability::UnbindAbilitySystem()
{
	WatchAnimInstance(nullptr);
	bAwaitingNodeMontage = false;

	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	if (!ASC)
	{
		// The ASC is gone, and with it everything bound to it
		AbilitySystem.Reset();
		Grants.Reset();
		MirroredTags.Reset();
		bGuardBlocked = false;
		bGuardLifted = false;
		bHasStashedStep = false;
		ConditionTagBindings.Reset();
		ServerEventTags.Reset();
		ServerEventHandle.Reset();
		ServerEventTagBindings.Reset();
		ChargingEffectHandle.Invalidate();

		if (ActiveHandle.IsValid())
		{
			ActiveHandle = FGameplayAbilitySpecHandle();
			AbilityPlayback.End();
			GetComponent()->HandleNodeFinished(ActiveStepId, true);
		}
		return;
	}

	RemoveGuard();

	ASC->AbilityActivatedCallbacks.Remove(AbilityActivatedHandle);
	ASC->AbilityFailedCallbacks.Remove(AbilityFailedHandle);
	ASC->OnAbilityEnded.Remove(AbilityEndedHandle);
	ASC->UnregisterGameplayTagEvent(TransitionWindowHandle, VA_ComboSequencerTags::State_TransitionWindow, EGameplayTagEventType::NewOrRemoved);
	AbilityActivatedHandle.Reset();
	AbilityFailedHandle.Reset();
	AbilityEndedHandle.Reset();
	TransitionWindowHandle.Reset();
	UnbindServerTagEvents();
	OnChargeEnded();

	for (const FMirroredTag& Mirrored : MirroredTags)
	{
		ASC->RemoveLooseGameplayTag(Mirrored.Tag, Mirrored.Count);
	}
	MirroredTags.Reset();

	GetComponent()->UnregisterTagSource(ASC);

	// The ability's end is no longer heard, so its node ends here, for example on the server copy when the pawn is unpossessed
	if (ActiveHandle.IsValid())
	{
		ActiveHandle = FGameplayAbilitySpecHandle();
		AbilityPlayback.End();
		GetComponent()->HandleNodeFinished(ActiveStepId, true);
	}
	bHasStashedStep = false;

	ClearGrants();
	AbilitySystem.Reset();
}

void UVA_ComboExecutor_Ability::OnComboAssetAdded(UVA_GraphAsset& Asset)
{
	if (AbilitySystem.IsValid() && GetComponent()->GetOwnerRole() == ROLE_Authority)
	{
		GrantAbilities(Asset);
	}
}

void UVA_ComboExecutor_Ability::OnComboAssetRemoved(UVA_GraphAsset& Asset)
{
	if (AbilitySystem.IsValid() && GetComponent()->GetOwnerRole() == ROLE_Authority)
	{
		ReleaseAbilities(Asset);
	}
}

void UVA_ComboExecutor_Ability::OnConditionTagsChanged()
{
	BindServerTagEvents();
}

void UVA_ComboExecutor_Ability::GrantAbilities(const UVA_GraphAsset& Asset)
{
	UAbilitySystemComponent* ASC = AbilitySystem.Get();

	TArray<TSubclassOf<UGameplayAbility>, TInlineAllocator<4>> AbilityClasses;
	for (const FVA_GraphNode& Node : Asset.Nodes)
	{
		const UVA_GraphNodeInfo* NodeInfo = Cast<UVA_GraphNodeInfo>(Node.NodeInfo);
		if (Node.NodeType == EVA_GraphNodeType::ComboNode && NodeInfo)
		{
			AbilityClasses.AddUnique(GetAbilityClass(*NodeInfo));
		}
	}

	for (const TSubclassOf<UGameplayAbility>& AbilityClass : AbilityClasses)
	{
		if (FAbilityGrant* Grant = Grants.FindByPredicate([&AbilityClass](const FAbilityGrant& Entry) { return Entry.AbilityClass == AbilityClass; }))
		{
			++Grant->NumAssets;
			continue;
		}

		const UGameplayAbility* AbilityCDO = AbilityClass->GetDefaultObject<UGameplayAbility>();
		if (AbilityCDO->GetNetExecutionPolicy() != EGameplayAbilityNetExecutionPolicy::LocalPredicted
			&& !VA_ComboExecutor_AbilityPrivate::WarnedNotPredicted.Contains(AbilityClass))
		{
			VA_ComboExecutor_AbilityPrivate::WarnedNotPredicted.Add(AbilityClass);
			UE_LOG(LogVA_ComboSequencerGAS, Warning, TEXT("%s runs combo nodes but is not LocalPredicted, so clients do not predict the steps it runs."),
				*GetNameSafe(AbilityClass));
		}

		// An asset added while the guard is up. UpdateGuard checks the assets that were there when it applied the guard.
		if (bGuardBlocked)
		{
			VA_ComboExecutor_AbilityPrivate::EnsureGuardTag(AbilityClass);
		}

		// Adopts a spec this component or the game granted. A spec the game granted is never cleared here.
		FAbilityGrant& Grant = Grants.AddDefaulted_GetRef();
		Grant.AbilityClass = AbilityClass;
		Grant.NumAssets = 1;
		if (const FGameplayAbilitySpec* ExistingSpec = FindComboSpec(*ASC, AbilityClass))
		{
			Grant.Handle = ExistingSpec->Handle;
			Grant.bGrantedHere = ExistingSpec->SourceObject.Get() == GetComponent();
		}
		else
		{
			Grant.Handle = ASC->GiveAbility(FGameplayAbilitySpec(AbilityClass, 1, INDEX_NONE, GetComponent()));
			Grant.bGrantedHere = true;
		}
	}
}

void UVA_ComboExecutor_Ability::ReleaseAbilities(const UVA_GraphAsset& Asset)
{
	UAbilitySystemComponent* ASC = AbilitySystem.Get();

	TArray<TSubclassOf<UGameplayAbility>, TInlineAllocator<4>> AbilityClasses;
	for (const FVA_GraphNode& Node : Asset.Nodes)
	{
		const UVA_GraphNodeInfo* NodeInfo = Cast<UVA_GraphNodeInfo>(Node.NodeInfo);
		if (Node.NodeType == EVA_GraphNodeType::ComboNode && NodeInfo)
		{
			AbilityClasses.AddUnique(GetAbilityClass(*NodeInfo));
		}
	}

	for (const TSubclassOf<UGameplayAbility>& AbilityClass : AbilityClasses)
	{
		const int32 GrantIndex = Grants.IndexOfByPredicate([&AbilityClass](const FAbilityGrant& Entry) { return Entry.AbilityClass == AbilityClass; });
		if (GrantIndex == INDEX_NONE || --Grants[GrantIndex].NumAssets > 0)
		{
			continue;
		}

		if (Grants[GrantIndex].bGrantedHere)
		{
			ASC->ClearAbility(Grants[GrantIndex].Handle);
		}
		Grants.RemoveAtSwap(GrantIndex);
	}
}

void UVA_ComboExecutor_Ability::ClearGrants()
{
	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	if (ASC && GetComponent()->GetOwnerRole() == ROLE_Authority)
	{
		for (const FAbilityGrant& Grant : Grants)
		{
			if (Grant.bGrantedHere)
			{
				ASC->ClearAbility(Grant.Handle);
			}
		}
	}

	Grants.Reset();
}

const FGameplayAbilitySpec* UVA_ComboExecutor_Ability::FindComboSpec(const UAbilitySystemComponent& ASC, TSubclassOf<UGameplayAbility> AbilityClass) const
{
	// A PlayerState ASC outlives pawns and can hold the specs of several combo components
	const FGameplayAbilitySpec* GameSpec = nullptr;
	for (const FGameplayAbilitySpec& Spec : ASC.GetActivatableAbilities())
	{
		if (!Spec.Ability || Spec.Ability->GetClass() != AbilityClass)
		{
			continue;
		}

		const UObject* SourceObject = Spec.SourceObject.Get();
		if (SourceObject == GetComponent())
		{
			return &Spec;
		}

		if (!GameSpec && !Cast<UVA_ComboComponent>(SourceObject))
		{
			GameSpec = &Spec;
		}
	}

	return GameSpec;
}

void UVA_ComboExecutor_Ability::OnGraphStarted(const UVA_GraphAsset& Asset)
{
	RemoveGraphBindings();

	// The run has not executed a node yet, so it can still switch between the ability and montage paths
	UpdateAbilitySystemBinding();

	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	if (!ASC)
	{
		return;
	}

	// A client can init a PlayerState ASC before the player state's owner replicates, which leaves its actor info without the player controller,
	// and LocalPredicted triggers then fail as not locally controlled
	const APawn* Pawn = Cast<APawn>(GetComponent()->GetOwner());
	const FGameplayAbilityActorInfo* ActorInfo = ASC->AbilityActorInfo.Get();
	if (Pawn && ActorInfo && ASC->GetAvatarActor() == Pawn && ActorInfo->PlayerController.Get() != Cast<APlayerController>(Pawn->GetController()))
	{
		ASC->RefreshAbilityActorInfo();
	}

	BindGraphEvents(Asset);
}

void UVA_ComboExecutor_Ability::OnGraphLinked(const UVA_GraphAsset& Asset)
{
	// Mid-run the executor keeps its ASC, so only the events and tags of the rules change
	RemoveGraphBindings();
	BindGraphEvents(Asset);
}

void UVA_ComboExecutor_Ability::BindGraphEvents(const UVA_GraphAsset& Asset)
{
	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	if (!ASC)
	{
		return;
	}

	for (const FVA_GraphNode& Node : Asset.Nodes)
	{
		if (const UVA_GraphNodeInfo* NodeInfo = Cast<UVA_GraphNodeInfo>(Node.NodeInfo))
		{
			for (const FVA_NodeTransitionRule& Rule : NodeInfo->Transitions)
			{
				if (Rule.GameplayEvent.IsValid())
				{
					GraphEventTags.AddTag(Rule.GameplayEvent);
				}
			}
		}
	}

	if (GraphEventTags.IsEmpty())
	{
		return;
	}

	// Events match the filter hierarchically, tag events also fire for the rule tag when a child tag is added
	GraphEventHandle = ASC->AddGameplayEventTagContainerDelegate(
		GraphEventTags, FGameplayEventTagMulticastDelegate::FDelegate::CreateUObject(this, &UVA_ComboExecutor_Ability::HandleGameplayEvent));

	for (const FGameplayTag& Tag : GraphEventTags)
	{
		if (!Tag.MatchesTagExact(VA_ComboSequencerTags::State_TransitionWindow))
		{
			GraphTagBindings.Add(
				{Tag, ASC->RegisterGameplayTagEvent(Tag, EGameplayTagEventType::NewOrRemoved).AddUObject(this, &UVA_ComboExecutor_Ability::HandleTagChanged)});
		}
	}
}

void UVA_ComboExecutor_Ability::OnGraphStopped()
{
	RemoveGraphBindings();
}

void UVA_ComboExecutor_Ability::OnControllerChanged()
{
	// Possession sets the PlayerState before this runs, and unpossession clears it, so a PlayerState ASC binds and unbinds here
	TryBindAbilitySystem();

	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	if (ASC && ASC->GetAvatarActor() == GetComponent()->GetOwner())
	{
		ASC->RefreshAbilityActorInfo();
	}

	// The pawn may have switched between a local or AI driver and a remote client
	BindServerTagEvents();
	UpdateGuard();
}

void UVA_ComboExecutor_Ability::UpdateGuard()
{
	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	UVA_ComboComponent* Component = GetComponent();
	const bool bWantGuard = ASC && Component->GetOwnerRole() == ROLE_Authority && !Component->IsDriver();
	if (bWantGuard == bGuardBlocked)
	{
		return;
	}

	if (!bWantGuard)
	{
		RemoveGuard();
		return;
	}

	ASC->BlockAbilitiesWithTags(FGameplayTagContainer(VA_ComboSequencerGASTags::Ability_ComboStep));
	bGuardBlocked = true;
	bGuardLifted = false;

	for (const UVA_GraphAsset* Asset : Component->GetComboAssets())
	{
		for (const FVA_GraphNode& Node : Asset->Nodes)
		{
			const UVA_GraphNodeInfo* NodeInfo = Cast<UVA_GraphNodeInfo>(Node.NodeInfo);
			if (Node.NodeType == EVA_GraphNodeType::ComboNode && NodeInfo)
			{
				VA_ComboExecutor_AbilityPrivate::EnsureGuardTag(GetAbilityClass(*NodeInfo));
			}
		}
	}
}

void UVA_ComboExecutor_Ability::RemoveGuard()
{
	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	if (ASC && bGuardBlocked && !bGuardLifted)
	{
		ASC->UnBlockAbilitiesWithTags(FGameplayTagContainer(VA_ComboSequencerGASTags::Ability_ComboStep));
	}

	bGuardBlocked = false;
	bGuardLifted = false;
}

void UVA_ComboExecutor_Ability::LiftGuard()
{
	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	if (!ASC || !bGuardBlocked || bGuardLifted)
	{
		return;
	}

	ASC->UnBlockAbilitiesWithTags(FGameplayTagContainer(VA_ComboSequencerGASTags::Ability_ComboStep));
	bGuardLifted = true;

	// The activation or failure callback restores the block in this call stack. This covers an activation that ends without either.
	if (UWorld* World = GetComponent()->GetWorld())
	{
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]() { RestoreGuard(); }));
	}
}

void UVA_ComboExecutor_Ability::RestoreGuard()
{
	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	if (ASC && bGuardBlocked && bGuardLifted)
	{
		ASC->BlockAbilitiesWithTags(FGameplayTagContainer(VA_ComboSequencerGASTags::Ability_ComboStep));
		bGuardLifted = false;
	}
}

EVA_NodeExecuteResult UVA_ComboExecutor_Ability::ExecuteNode(const FVA_ComboStep& Step)
{
	VA_COMBO_SCOPE(AbilityExecuteNode);

	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	if (!ASC)
	{
		return Super::ExecuteNode(Step);
	}

	UVA_ComboComponent* Component = GetComponent();
	if (ASC->GetAvatarActor() != Component->GetOwner())
	{
		if (!bWarnedAvatarMismatch)
		{
			bWarnedAvatarMismatch = true;
			UE_LOG(LogVA_ComboSequencerGAS, Warning,
				TEXT("%s: the ability system component's avatar is %s, combo nodes fail until InitAbilityActorInfo sets this pawn as the avatar."),
				*GetNameSafe(Component->GetOwner()), *GetNameSafe(ASC->GetAvatarActor()));
		}
		return EVA_NodeExecuteResult::Failed;
	}

	const UVA_GraphNodeInfo* NodeInfo = VA_ComboExecutor_AbilityPrivate::GetStepNodeInfo(Step);
	if (!NodeInfo)
	{
		return EVA_NodeExecuteResult::Failed;
	}

	const TSubclassOf<UGameplayAbility> AbilityClass = GetAbilityClass(*NodeInfo);
	const FGameplayAbilitySpec* Spec = FindComboSpec(*ASC, AbilityClass);
	if (!Spec)
	{
		// On a client the granted spec may not have replicated yet
		UE_LOG(LogVA_ComboSequencerGAS, Verbose, TEXT("%s has no spec for %s, combo node %d of %s does not run."), *GetNameSafe(Component->GetOwner()),
			*GetNameSafe(AbilityClass), static_cast<int32>(Step.Data.CurrentNodeIndex), *GetNameSafe(Step.GraphAsset));
		return EVA_NodeExecuteResult::Failed;
	}

	const FGameplayTag TriggerTag = GetTriggerTag(*NodeInfo);

	FGameplayEventData EventData;
	EventData.EventTag = TriggerTag;
	EventData.Instigator = Component->GetOwner();
	EventData.Target = Component->GetOwner();
	EventData.TargetData.Add(new FVA_ComboAbilityTargetData(Step));

	ExecutingStep = &Step;
	ExecutingHandle = Spec->Handle;
	ExecutingStepId = Step.Data.StepId;
	bEndedWhileExecuting = false;
	bCancelledWhileExecuting = false;

	// True once ActivateAbility ran, also when the ability already ended inside it
	bool bActivated = false;
	{
		TGuardValue<bool> ExecutingGuard(bExecuting, true);
		bActivated = ASC->TriggerAbilityFromGameplayEvent(ExecutingHandle, ASC->AbilityActorInfo.Get(), TriggerTag, &EventData, *ASC);
	}
	ExecutingStep = nullptr;

	if (!bActivated)
	{
		return EVA_NodeExecuteResult::Failed;
	}

	if (bEndedWhileExecuting)
	{
		return bCancelledWhileExecuting ? EVA_NodeExecuteResult::Failed : EVA_NodeExecuteResult::CompletedImmediately;
	}

	return ActiveHandle == ExecutingHandle ? EVA_NodeExecuteResult::Started : EVA_NodeExecuteResult::CompletedImmediately;
}

void UVA_ComboExecutor_Ability::InterruptNode(float BlendOutTime)
{
	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	const FGameplayAbilitySpecHandle Handle = ActiveHandle;
	if (ASC && Handle.IsValid())
	{
		// Replicated: the server cancels a client's predicted ability, a client's cancel reaches the server ability. The ability's montage task
		// stops its montage with the montage's own blend-out time.
		ASC->CancelAbilityHandle(Handle);
		return;
	}

	Super::InterruptNode(BlendOutTime);
}

void UVA_ComboExecutor_Ability::StashValidatedStep(const UClass* AbilityClass, const FVA_ComboStep& Step)
{
	StashedStep = Step;
	StashedClass = AbilityClass;
	StashedFrame = GFrameCounter;
	bHasStashedStep = AbilityClass != nullptr;
	ValidatedFrame = GFrameCounter;
	ValidatedStepId = Step.Data.StepId;

	// CanActivateAbility runs right after ShouldAbilityRespondToEvent, so the block is lifted only for this activation
	LiftGuard();
}

void UVA_ComboExecutor_Ability::HandleAbilityActivated(UGameplayAbility* Ability)
{
	VA_COMBO_SCOPE(AbilityActivated);

	// The lifted activation, if any, has passed CanActivateAbility
	RestoreGuard();

	UVA_ComboComponent* Component = GetComponent();
	if (!Ability)
	{
		return;
	}

	const FGameplayAbilitySpecHandle Handle = Ability->GetCurrentAbilitySpecHandle();
	const FGameplayAbilityActivationInfo ActivationInfo = Ability->GetCurrentActivationInfo();

	// The node this driver triggered
	if (bExecuting && ExecutingStep && Handle == ExecutingHandle)
	{
		const bool bAuthority = Ability->HasAuthority(&ActivationInfo);
		BeginAbilityNode(Handle, *ExecutingStep, bAuthority);

		// PreActivate runs inside the activation's prediction window, so effects the payloads apply are predicted
		Component->RunNodePayloads(*ExecutingStep, bAuthority ? EVA_ComboPayloadRole::Authority : EVA_ComboPayloadRole::OwningClient);

		if (!bAuthority)
		{
			FPredictionKey PredictionKey = ActivationInfo.GetActivationPredictionKey();
			PredictionKey.NewRejectedDelegate().BindUObject(this, &UVA_ComboExecutor_Ability::HandleActivationRejected, ExecutingStepId);
		}
		return;
	}

	if (Component->GetOwnerRole() != ROLE_Authority || Component->IsDriver())
	{
		return;
	}

	// A remote client's step that ValidateComboEvent passed this frame
	if (bHasStashedStep && StashedFrame == GFrameCounter && StashedClass.Get() == Ability->GetClass())
	{
		bHasStashedStep = false;
		Component->AcceptStep(StashedStep);
		AcceptFrame = GFrameCounter;
		AcceptedStep = StashedStep;
		BeginAbilityNode(Handle, StashedStep, true);

		// Inside the window of the client's prediction key, which predicted payloads apply their effects with
		Component->RunNodePayloads(AcceptedStep, EVA_ComboPayloadRole::Authority);

		// ActivateAbility runs after this callback and plays the node's montage on the mesh GAS plays montages on
		const FGameplayAbilityActorInfo* ActorInfo = Ability->GetCurrentActorInfo();
		WatchAnimInstance(ActorInfo ? ActorInfo->GetAnimInstance() : nullptr);
		bAwaitingNodeMontage = true;
		return;
	}

	const UClass* AbilityClass = Ability->GetClass();
	const bool bRunsComboNodes = Grants.ContainsByPredicate([AbilityClass](const FAbilityGrant& Grant) { return Grant.AbilityClass == AbilityClass; });
	if (bRunsComboNodes && !VA_ComboExecutor_AbilityPrivate::WarnedNoValidation.Contains(AbilityClass))
	{
		VA_ComboExecutor_AbilityPrivate::WarnedNoValidation.Add(AbilityClass);
		UE_LOG(LogVA_ComboSequencerGAS, Warning,
			TEXT("%s activated for a remote combo step without UVA_ComboAbilityLibrary::ValidateComboEvent in ShouldAbilityRespondToEvent. The server "
				 "does not accept its steps."),
			*GetNameSafe(AbilityClass));
	}
}

void UVA_ComboExecutor_Ability::HandleAbilityFailed(const UGameplayAbility* Ability, const FGameplayTagContainer& FailureTags)
{
	// A failure while lifted is the validated step's own activation, which then never reaches the activated callback
	if (bGuardLifted)
	{
		RestoreGuard();
		if (bHasStashedStep && StashedFrame == GFrameCounter)
		{
			GetComponent()->OnServerStepRejected.Broadcast(StashedStep, TEXT("the ability failed its activation checks"));
		}
		bHasStashedStep = false;
		return;
	}

	// FailureTags names the block only when the project sets ActivateFailTagsBlockedTag, so the block is read from the ASC
	const UAbilitySystemComponent* ASC = AbilitySystem.Get();
	const UClass* AbilityClass = Ability ? Ability->GetClass() : nullptr;
	if (!bGuardBlocked || RejectedFrame == GFrameCounter || !ASC || !AbilityClass
		|| !Ability->GetAssetTags().HasTagExact(VA_ComboSequencerGASTags::Ability_ComboStep) || !ASC->AreAbilityTagsBlocked(Ability->GetAssetTags())
		|| VA_ComboExecutor_AbilityPrivate::WarnedUnvalidatedActivation.Contains(AbilityClass))
	{
		return;
	}

	VA_ComboExecutor_AbilityPrivate::WarnedUnvalidatedActivation.Add(AbilityClass);
	UE_LOG(LogVA_ComboSequencerGAS, Warning,
		TEXT("%s on %s was blocked: an ability with VA_ComboSequencer.Ability.ComboStep runs on a remote client's pawn only from a validated combo "
			 "step. For uses outside combos, use a class without the tag. If this activation was a combo step, the class does not call "
			 "UVA_ComboAbilityLibrary::ValidateComboEvent."),
		*GetNameSafe(AbilityClass), *GetNameSafe(GetComponent()->GetOwner()));
}

void UVA_ComboExecutor_Ability::BeginAbilityNode(FGameplayAbilitySpecHandle Handle, const FVA_ComboStep& Step, bool bAuthority)
{
	ActiveHandle = Handle;
	ActiveStepId = Step.Data.StepId;

	ACharacter* Character = GetComponent()->GetOwnerCharacter();
	const UVA_GraphNodeInfo* NodeInfo = VA_ComboExecutor_AbilityPrivate::GetStepNodeInfo(Step);
	if (Character && NodeInfo)
	{
		// Begin clamps the warp on authority
		AbilityPlayback.Begin(*Character, *NodeInfo, Step.Target, Step.Data, bAuthority);
	}
}

void UVA_ComboExecutor_Ability::WatchAnimInstance(UAnimInstance* AnimInstance)
{
	// Checked at each remote node start, which also follows a mesh or AnimClass swap
	if (WatchedAnimInstance.Get() == AnimInstance)
	{
		return;
	}

	if (UAnimInstance* Previous = WatchedAnimInstance.Get())
	{
		Previous->OnMontageStarted.RemoveDynamic(this, &UVA_ComboExecutor_Ability::HandleMontageStarted);
	}

	WatchedAnimInstance = AnimInstance;
	if (AnimInstance)
	{
		AnimInstance->OnMontageStarted.AddDynamic(this, &UVA_ComboExecutor_Ability::HandleMontageStarted);
	}
}

void UVA_ComboExecutor_Ability::HandleMontageStarted(UAnimMontage* Montage)
{
	// Later montages of the same node keep the first one's timing
	UAnimInstance* AnimInstance = WatchedAnimInstance.Get();
	if (!bAwaitingNodeMontage || !ActiveHandle.IsValid() || !Montage || !AnimInstance)
	{
		return;
	}

	// The position includes a start time. A start section is applied after this broadcast, and the component reads it again later.
	bAwaitingNodeMontage = false;
	GetComponent()->SetServerNodeMontage(
		AnimInstance, Montage, AnimInstance->Montage_GetPlayRate(Montage) * Montage->RateScale, AnimInstance->Montage_GetPosition(Montage));
}

void UVA_ComboExecutor_Ability::HandleAbilityEnded(const FAbilityEndedData& EndedData)
{
	VA_COMBO_SCOPE(AbilityEnded);

	if (!ActiveHandle.IsValid() || EndedData.AbilitySpecHandle != ActiveHandle)
	{
		return;
	}

	const uint8 StepId = ActiveStepId;
	const bool bWasCancelled = EndedData.bWasCancelled;
	ActiveHandle = FGameplayAbilitySpecHandle();
	bAwaitingNodeMontage = false;
	AbilityPlayback.End();

	if (bExecuting && StepId == ExecutingStepId)
	{
		bEndedWhileExecuting = true;
		bCancelledWhileExecuting = bWasCancelled;
		return;
	}

	UVA_ComboComponent* Component = GetComponent();
	UWorld* World = Component->GetWorld();

	// EndAbility replicates as a plain end, so a remote client only learns about a failed ActivateAbility from an explicit reject. The decision waits
	// for the next tick: when packet loss delivers a step, the client's cancel of it and its next step in one frame, the next step is validated
	// after this end, and the cancelled step was not a failed activation.
	if (bWasCancelled && AcceptFrame == GFrameCounter && Component->GetOwnerRole() == ROLE_Authority && !Component->IsDriver() && World)
	{
		const uint64 Frame = GFrameCounter;
		const FVA_ComboStep Step = AcceptedStep;
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this,
			[this, Frame, Step, StepId]()
			{
				const bool bSuperseded = ValidatedFrame == Frame && static_cast<int8>(static_cast<uint8>(ValidatedStepId - StepId)) > 0;
				UVA_ComboComponent* OwningComponent = GetComponent();
				if (!bSuperseded && OwningComponent)
				{
					OwningComponent->OnServerStepRejected.Broadcast(Step, TEXT("the ability was cancelled in the frame its step was accepted"));
					OwningComponent->Client_RejectStep(StepId);
				}
			}));
	}

	// Next tick: the report can start the next node on this ability instance, and EndAbility clears its CurrentEventData after this broadcast
	if (World)
	{
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this,
			[this, StepId, bWasCancelled]()
			{
				if (UVA_ComboComponent* OwningComponent = GetComponent())
				{
					OwningComponent->HandleNodeFinished(StepId, bWasCancelled);
				}
			}));
	}
}

void UVA_ComboExecutor_Ability::HandleActivationRejected(uint8 StepId)
{
	// FPredictionKeyDelegates has no per-binding removal, so this checks that the activation still runs the step
	if (ActiveHandle.IsValid() && ActiveStepId == StepId)
	{
		GetComponent()->HandleStepRejected(StepId);
	}
}

void UVA_ComboExecutor_Ability::OnComboEvent(FGameplayTag EventTag)
{
	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	if (!ASC)
	{
		return;
	}

	FGameplayEventData Payload;
	Payload.EventTag = EventTag;
	Payload.Instigator = GetComponent()->GetOwner();
	Payload.Target = GetComponent()->GetOwner();
	ASC->HandleGameplayEvent(EventTag, &Payload);
}

void UVA_ComboExecutor_Ability::OnLooseTagChanged(FGameplayTag Tag, int32 NewCount)
{
	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	if (!ASC)
	{
		return;
	}

	const int32 MirroredIndex = MirroredTags.IndexOfByPredicate([&Tag](const FMirroredTag& Entry) { return Entry.Tag == Tag; });
	const int32 Delta = NewCount - (MirroredIndex != INDEX_NONE ? MirroredTags[MirroredIndex].Count : 0);

	// Local only, the notifies that change loose tags run on every machine
	if (Delta > 0)
	{
		ASC->AddLooseGameplayTag(Tag, Delta);
	}
	else if (Delta < 0)
	{
		ASC->RemoveLooseGameplayTag(Tag, -Delta);
	}

	if (NewCount <= 0)
	{
		if (MirroredIndex != INDEX_NONE)
		{
			MirroredTags.RemoveAtSwap(MirroredIndex);
		}
	}
	else if (MirroredIndex != INDEX_NONE)
	{
		MirroredTags[MirroredIndex].Count = NewCount;
	}
	else
	{
		MirroredTags.Add({Tag, NewCount});
	}
}

void UVA_ComboExecutor_Ability::OnChargeStarted(const UVA_GraphNodeInfo& NodeInfo)
{
	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	const UVA_ComboNodeAbilitySettings* Settings = Cast<UVA_ComboNodeAbilitySettings>(NodeInfo.ExecutionSettings);
	if (!ASC || !Settings || !Settings->ChargingEffect || GetComponent()->GetOwnerRole() != ROLE_Authority)
	{
		return;
	}

	OnChargeEnded();
	ChargingEffectHandle = ASC->ApplyGameplayEffectToSelf(Settings->ChargingEffect->GetDefaultObject<UGameplayEffect>(), 1.f, ASC->MakeEffectContext());
}

void UVA_ComboExecutor_Ability::OnChargeEnded()
{
	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	if (ASC && ChargingEffectHandle.IsValid())
	{
		ASC->RemoveActiveGameplayEffect(ChargingEffectHandle);
	}
	ChargingEffectHandle.Invalidate();
}

void UVA_ComboExecutor_Ability::HandleGameplayEvent(FGameplayTag EventTag, const FGameplayEventData* Payload)
{
	GetComponent()->HandleExternalComboEvent(EventTag);
}

void UVA_ComboExecutor_Ability::HandleTagChanged(const FGameplayTag Tag, int32 NewCount)
{
	GetComponent()->NotifyOwnerTagChanged(Tag, NewCount);
}

void UVA_ComboExecutor_Ability::BindServerTagEvents()
{
	UnbindServerTagEvents();

	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	const UVA_ComboComponent* Component = GetComponent();
	if (!ASC || Component->GetOwnerRole() != ROLE_Authority)
	{
		return;
	}

	for (const FGameplayTag& Tag : Component->GetConditionTags())
	{
		// The ASC counts a child tag for its parents, so this also fires when a child of Tag comes or goes
		ConditionTagBindings.Add({Tag,
			ASC->RegisterGameplayTagEvent(Tag, EGameplayTagEventType::NewOrRemoved).AddUObject(this, &UVA_ComboExecutor_Ability::HandleConditionTagChanged)});
	}

	// A driver hears its events through the bindings of its run
	const TArray<FGameplayTag>& EventTags = Component->GetEventTags();
	if (Component->IsDriver() || EventTags.IsEmpty())
	{
		return;
	}

	// As in OnGraphStarted. TransitionWindowHandle already reports the window tag.
	ServerEventTags = FGameplayTagContainer::CreateFromArray(EventTags);
	ServerEventHandle = ASC->AddGameplayEventTagContainerDelegate(
		ServerEventTags, FGameplayEventTagMulticastDelegate::FDelegate::CreateUObject(this, &UVA_ComboExecutor_Ability::HandleGameplayEvent));
	for (const FGameplayTag& Tag : EventTags)
	{
		if (!Tag.MatchesTagExact(VA_ComboSequencerTags::State_TransitionWindow))
		{
			ServerEventTagBindings.Add(
				{Tag, ASC->RegisterGameplayTagEvent(Tag, EGameplayTagEventType::NewOrRemoved).AddUObject(this, &UVA_ComboExecutor_Ability::HandleTagChanged)});
		}
	}
}

void UVA_ComboExecutor_Ability::UnbindServerTagEvents()
{
	if (UAbilitySystemComponent* ASC = AbilitySystem.Get())
	{
		for (const FTagBinding& Binding : ConditionTagBindings)
		{
			ASC->UnregisterGameplayTagEvent(Binding.Handle, Binding.Tag, EGameplayTagEventType::NewOrRemoved);
		}

		if (ServerEventHandle.IsValid())
		{
			ASC->RemoveGameplayEventTagContainerDelegate(ServerEventTags, ServerEventHandle);
		}

		for (const FTagBinding& Binding : ServerEventTagBindings)
		{
			ASC->UnregisterGameplayTagEvent(Binding.Handle, Binding.Tag, EGameplayTagEventType::NewOrRemoved);
		}
	}
	ConditionTagBindings.Reset();
	ServerEventTags.Reset();
	ServerEventHandle.Reset();
	ServerEventTagBindings.Reset();
}

void UVA_ComboExecutor_Ability::NoteRejectedStep()
{
	RejectedFrame = GFrameCounter;
}

void UVA_ComboExecutor_Ability::HandleConditionTagChanged(const FGameplayTag Tag, int32 NewCount)
{
	GetComponent()->NoteConditionTagChanged(Tag);
}

void UVA_ComboExecutor_Ability::RemoveGraphBindings()
{
	if (UAbilitySystemComponent* ASC = AbilitySystem.Get())
	{
		if (GraphEventHandle.IsValid())
		{
			ASC->RemoveGameplayEventTagContainerDelegate(GraphEventTags, GraphEventHandle);
		}

		for (const FTagBinding& Binding : GraphTagBindings)
		{
			ASC->UnregisterGameplayTagEvent(Binding.Handle, Binding.Tag, EGameplayTagEventType::NewOrRemoved);
		}
	}

	GraphEventHandle.Reset();
	GraphEventTags.Reset();
	GraphTagBindings.Reset();
}
