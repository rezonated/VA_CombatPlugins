// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Execution/VA_ComboExecutor_Montage.h"
#include "Execution/VA_ComboNodePlayback.h"
#include "ActiveGameplayEffectHandle.h"
#include "GameplayAbilitySpecHandle.h"
#include "GameplayTagContainer.h"
#include "Net/VA_ComboStep.h"
#include "Templates/SubclassOf.h"
#include "VA_ComboExecutor_Ability.generated.h"

class UAbilitySystemComponent;
class UAnimInstance;
class UAnimMontage;
class UGameplayAbility;
class UVA_GraphNodeInfo;
struct FAbilityEndedData;
struct FGameplayAbilitySpec;
struct FGameplayEventData;

// Executor of every combo component while the bridge is enabled, so server and clients always select the same class.
// It binds the owner's ability system component lazily, from the pawn or its PlayerState, at Initialize, at each graph start and on each
// controller change. Bound, it runs nodes as abilities that carry the step to the server with their prediction key, and GAS replicates the
// montage to simulated proxies. Unbound, it runs the inherited montage path.
// Bound, it forwards the ASC's gameplay events and tags into the component and mirrors the component's events and loose tags onto the ASC.
UCLASS()
class VA_COMBOSEQUENCERGAS_API UVA_ComboExecutor_Ability : public UVA_ComboExecutor_Montage
{
	GENERATED_BODY()

public:
	//~ Begin UVA_ComboExecutor interface
	virtual int32 GetPriority() const override { return 100; }
	virtual bool CanExecuteFor(const UVA_ComboComponent& Component) const override { return true; }
	virtual TSubclassOf<UVA_ComboNodeExecutionSettings> GetNodeSettingsClass() const override;
	virtual void Initialize() override;
	virtual void Deinitialize() override;
	virtual void OnComboAssetAdded(UVA_GraphAsset& Asset) override;
	virtual void OnComboAssetRemoved(UVA_GraphAsset& Asset) override;
	virtual void OnConditionTagsChanged() override;
	virtual void OnGraphStarted(const UVA_GraphAsset& Asset) override;
	virtual void OnGraphLinked(const UVA_GraphAsset& Asset) override;
	virtual void OnGraphStopped() override;
	virtual void OnControllerChanged() override;
	virtual EVA_NodeExecuteResult ExecuteNode(const FVA_ComboStep& Step) override;
	virtual void InterruptNode(float BlendOutTime) override;
	virtual bool HandlesStepTransport() const override { return AbilitySystem.IsValid(); }
	virtual bool ReplicatesSimulatedPlayback() const override { return AbilitySystem.IsValid(); }

	// Bound, it runs node payloads in the activation callback, inside the ability's prediction window
	virtual bool HandlesNodePayloads() const override { return AbilitySystem.IsValid(); }
	virtual void OnComboEvent(FGameplayTag EventTag) override;
	virtual void OnLooseTagChanged(FGameplayTag Tag, int32 NewCount) override;
	virtual void OnChargeStarted(const UVA_GraphNodeInfo& NodeInfo) override;
	virtual void OnChargeEnded() override;
	//~ End UVA_ComboExecutor interface

	// Binds the ASC the owner or its PlayerState has now, or unbinds when there is none. Does nothing while a graph runs.
	void TryBindAbilitySystem();

	// Called by UVA_ComboAbilityLibrary::ValidateComboEvent on the server. The activation of AbilityClass in the same frame accepts Step.
	// Also lifts the ComboStep block for that one activation.
	void StashValidatedStep(const UClass* AbilityClass, const FVA_ComboStep& Step);

	// ValidateComboEvent rejected a remote step this frame, so the guard blocking its activation is expected and not a missing validation
	void NoteRejectedStep();

	UAbilitySystemComponent* GetAbilitySystemComponent() const { return AbilitySystem.Get(); }

	static TSubclassOf<UGameplayAbility> GetAbilityClass(const UVA_GraphNodeInfo& NodeInfo);
	static FGameplayTag GetTriggerTag(const UVA_GraphNodeInfo& NodeInfo);

private:
	struct FAbilityGrant
	{
		TSubclassOf<UGameplayAbility> AbilityClass;
		FGameplayAbilitySpecHandle Handle;
		int32 NumAssets = 0;
		bool bGrantedHere = false;
	};

	struct FTagBinding
	{
		FGameplayTag Tag;
		FDelegateHandle Handle;
	};

	struct FMirroredTag
	{
		FGameplayTag Tag;
		int32 Count = 0;
	};

	void UpdateAbilitySystemBinding();
	void BindAbilitySystem(UAbilitySystemComponent& ASC);
	void UnbindAbilitySystem();

	void GrantAbilities(const UVA_GraphAsset& Asset);
	void ReleaseAbilities(const UVA_GraphAsset& Asset);
	void ClearGrants();

	// The spec this component granted for AbilityClass, otherwise one the game granted. Never another combo component's spec.
	const FGameplayAbilitySpec* FindComboSpec(const UAbilitySystemComponent& ASC, TSubclassOf<UGameplayAbility> AbilityClass) const;

	// The server blocks the ComboStep asset tag for a remote driver, so its client can only activate combo abilities through a validated step
	void UpdateGuard();
	void RemoveGuard();
	void LiftGuard();
	void RestoreGuard();

	void HandleAbilityActivated(UGameplayAbility* Ability);
	void HandleAbilityFailed(const UGameplayAbility* Ability, const FGameplayTagContainer& FailureTags);
	void HandleAbilityEnded(const FAbilityEndedData& EndedData);
	void HandleActivationRejected(uint8 StepId);
	void BeginAbilityNode(FGameplayAbilitySpecHandle Handle, const FVA_ComboStep& Step, bool bAuthority);

	// Server only, for a remote driver. The first montage a remote step's ability starts sets the component's step timing for that node.
	void WatchAnimInstance(UAnimInstance* AnimInstance);

	UFUNCTION()
	void HandleMontageStarted(UAnimMontage* Montage);

	void HandleGameplayEvent(FGameplayTag EventTag, const FGameplayEventData* Payload);
	void HandleTagChanged(const FGameplayTag Tag, int32 NewCount);

	// The bound ASC reports the gameplay events and tag changes of the running graph's rules
	void BindGraphEvents(const UVA_GraphAsset& Asset);
	void RemoveGraphBindings();

	// Server: the ASC reports changes of the component's condition tags, which feed its grace window for remote steps. For a remote driver it
	// also reports the gameplay events and tag adds of the component's event tags, which feed its event check.
	void BindServerTagEvents();
	void UnbindServerTagEvents();
	void HandleConditionTagChanged(const FGameplayTag Tag, int32 NewCount);

	TWeakObjectPtr<UAbilitySystemComponent> AbilitySystem;

	FDelegateHandle AbilityActivatedHandle;
	FDelegateHandle AbilityFailedHandle;
	FDelegateHandle AbilityEndedHandle;

	// The block counts once while blocked and not lifted, so BlockAbilitiesWithTags and UnBlockAbilitiesWithTags stay balanced
	bool bGuardBlocked = false;
	bool bGuardLifted = false;
	FDelegateHandle TransitionWindowHandle;
	FGameplayTagContainer GraphEventTags;
	FDelegateHandle GraphEventHandle;
	TArray<FTagBinding> GraphTagBindings;
	TArray<FTagBinding> ConditionTagBindings;
	FGameplayTagContainer ServerEventTags;
	FDelegateHandle ServerEventHandle;
	TArray<FTagBinding> ServerEventTagBindings;
	uint64 RejectedFrame = 0;

	// Authority only. A class keeps its grant while any registered asset uses it.
	TArray<FAbilityGrant> Grants;

	// Loose tag counts this executor added to the ASC, so mirroring adds and removes deltas instead of overwriting counts other sources own
	TArray<FMirroredTag> MirroredTags;

	// Side effects of the active ability node, separate from the inherited montage path's
	FVA_ComboNodePlayback AbilityPlayback;

	FGameplayAbilitySpecHandle ActiveHandle;
	uint8 ActiveStepId = 0;

	// Frame the server accepted the active remote step in. A cancelled end in that frame means ActivateAbility failed, unless a newer step was
	// validated in the same frame.
	uint64 AcceptFrame = 0;

	// Frame and step id of the last remote step ValidateComboEvent passed
	uint64 ValidatedFrame = 0;
	uint8 ValidatedStepId = 0;

	// The active remote step, for OnServerStepRejected when its ability fails in the accept frame
	UPROPERTY(Transient)
	FVA_ComboStep AcceptedStep;

	// Anim instance whose OnMontageStarted is bound, and whether the active remote node has not started a montage yet
	TWeakObjectPtr<UAnimInstance> WatchedAnimInstance;
	bool bAwaitingNodeMontage = false;

	// Step ValidateComboEvent passed, waiting for its activation in the same frame
	UPROPERTY(Transient)
	FVA_ComboStep StashedStep;

	TWeakObjectPtr<const UClass> StashedClass;
	uint64 StashedFrame = 0;
	bool bHasStashedStep = false;

	// Set while ExecuteNode triggers the ability, which activates and can end before the trigger returns
	const FVA_ComboStep* ExecutingStep = nullptr;
	FGameplayAbilitySpecHandle ExecutingHandle;
	uint8 ExecutingStepId = 0;
	bool bExecuting = false;
	bool bEndedWhileExecuting = false;
	bool bCancelledWhileExecuting = false;

	// Authority only. The ChargingEffect of the node the owner charges on.
	FActiveGameplayEffectHandle ChargingEffectHandle;

	// One warning per bind while the ASC's avatar is another actor
	bool bWarnedAvatarMismatch = false;
};
