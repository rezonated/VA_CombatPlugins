// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "AdvancedPreviewScene.h"
#include "CoreMinimal.h"
#include "Templates/SubclassOf.h"
#include "VA_ComboPreviewPlan.h"

class ACharacter;
class APlayerController;
class AVA_ComboPreviewCharacter;
class UAnimInstance;
class UAnimMontage;
class UAnimSingleNodeInstance;
class UDebugSkelMeshComponent;
class USkeletalMeshComponent;
class UVA_ComboComponent;
struct FVA_ComboChargeState;
class UVA_ComboPreviewInputSubsystem;
class UVA_GraphAsset;
struct FInputKeyEventArgs;

// The overlay's key prompt for the input playground's running node: one line per transition with its key. An invalid guid asks for the
// prompt while the playground waits for the activation input.
using FVA_ComboPromptProvider = TFunction<FText(const FGuid& NodeGuid)>;

// The Preview tab's scene. A debug skeletal mesh plays a plan's montages as UVA_ComboExecutor_Montage plays them, and its root motion moves it.
// Without an anim class, its preview instance evaluates the slot of the montage it was given, which blends every montage playing on that slot.
// The input playground instead runs an asset through a live UVA_ComboComponent on a preview character, driven by the viewport's keys.
class VA_COMBOSEQUENCEREDITOR_API FVA_ComboPreviewScene : public FAdvancedPreviewScene
{
public:
	FVA_ComboPreviewScene();
	virtual ~FVA_ComboPreviewScene() override;

	// The anim class Play and the playground run on the preview mesh, from the asset's PreviewAnimClass. A class whose target skeleton does not
	// fit the mesh is not used. Applies from the next Play or StartPlayground.
	void SetAnimClass(TSubclassOf<UAnimInstance> InAnimClass);

	// Plays Plan from its first step. A plan without steps stops the preview and shows its error, if any, in the overlay.
	void Play(FVA_ComboPreviewPlan&& InPlan);

	// Plays the current plan again from its first step, with the mesh back at the origin
	void Replay();

	// Stops the current montage with its blend-out and the plan with it
	void Stop();

	bool IsPlaying() const { return StepIndex != INDEX_NONE; }

	// A looping preview starts again after the last montage blended out. On by default.
	void SetLoop(bool bInLoop) { bLoop = bInLoop; }
	bool IsLooping() const { return bLoop; }

	const FVA_ComboPreviewPlan& GetPlan() const { return Plan; }

	// The playing step, INDEX_NONE when stopped or after the last step without loop
	int32 GetStepIndex() const { return StepIndex; }

	UDebugSkelMeshComponent* GetMeshComponent() const { return Mesh; }
	UAnimSingleNodeInstance* GetAnimInstance() const;

	// The overlay's lines: the playing node or the preview's state, and one line per transition. While the playground runs, the second is the
	// key prompt of its running node.
	const FText& GetStatusText() const { return StatusText; }
	const FText& GetTransitionsText() const { return IsPlaygroundActive() ? PromptText : Plan.TransitionsText; }

	// Input playground: stops the anim preview, spawns an AVA_ComboPreviewCharacter on Mesh whose combo component runs Asset, and a local
	// player controller that possesses it. The asset's mapping contexts apply to the controller's player input. Input capture stays as it was.
	// False when Asset has no combo node with a montage.
	bool StartPlayground(UVA_GraphAsset& Asset, USkeletalMesh& PlaygroundMesh);

	// Destroys the playground's actors and shows the anim preview mesh again. Safe to call when the playground is off.
	void StopPlayground();

	bool IsPlaygroundActive() const { return PlaygroundCharacter != nullptr; }

	// While the playground captures input, the viewport hands its keys and axes to the playground and its camera follows the character.
	// Releasing the capture releases every key the controller holds.
	void SetCaptureInput(bool bInCaptureInput);
	bool IsCapturingInput() const { return bCaptureInput && IsPlaygroundActive(); }

	// The viewport camera's yaw, which the playground controller takes as its control rotation while it captures input. W, A, S, D and the left
	// stick give the character movement input relative to it.
	void SetViewYaw(double InViewYaw) { ViewYaw = InViewYaw; }

	// Hands a viewport key or axis to the playground's player controller, which processes it in its next tick. False when the playground is off.
	bool InputKey(const FInputKeyEventArgs& EventArgs);

	// A dummy character in front of the playground character, so nodes that require a target can run. On by default.
	void SetTargetDummy(bool bInTargetDummy);
	bool HasTargetDummy() const { return bTargetDummy; }
	ACharacter* GetTargetDummy() const { return TargetDummy; }

	// Called when the playground's running node changes, and by RefreshPrompt
	void SetPromptProvider(FVA_ComboPromptProvider InPromptProvider) { PromptProvider = MoveTemp(InPromptProvider); }
	void RefreshPrompt();

	// The playground character's charge, "Charging: hold 0.5s reached" with the level from its combo component's OnChargeChanged. Empty while
	// it does not charge.
	const FText& GetChargeText() const { return ChargeText; }

	AVA_ComboPreviewCharacter* GetPlaygroundCharacter() const { return PlaygroundCharacter; }
	APlayerController* GetPlaygroundController() const { return PlaygroundController; }
	UVA_ComboComponent* GetPlaygroundCombo() const;
	UVA_GraphAsset* GetPlaygroundAsset() const { return PlaygroundAsset; }

	//~ Begin FTickableEditorObject interface
	virtual void Tick(float DeltaTime) override;
	//~ End FTickableEditorObject interface

	//~ Begin FGCObject interface
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override;
	//~ End FGCObject interface

private:
	void StartStep(int32 Index);
	void AddPlaygroundMovement();
	void HandleDebugNodeChanged(const UVA_ComboComponent* Component, const UVA_GraphAsset* Asset, const FGuid& NodeGuid);
	void HandleChargeChanged(const FVA_ComboChargeState& ChargeState);

	// Spawns the playground's local player: the preview world's begin play, a local player controller with Enhanced Input and a player state,
	// and a possessed AVA_ComboPreviewCharacter on PlaygroundMesh
	AVA_ComboPreviewCharacter* SpawnLocalPlayer(USkeletalMesh& PlaygroundMesh, UAnimMontage& FirstMontage);

	// Gives Component SkeletalMesh with the anim class, or without a usable one the single node instance on FirstMontage's slot
	void SetupMesh(USkeletalMeshComponent& Component, USkeletalMesh& SkeletalMesh, UAnimMontage* FirstMontage) const;
	UClass* GetUsableAnimClass(const USkeletalMesh& SkeletalMesh) const;

	void SpawnTargetDummy();
	void DestroyTargetDummy();

	FVA_ComboPreviewPlan Plan;
	FText StatusText;
	TObjectPtr<UDebugSkelMeshComponent> Mesh = nullptr;
	TObjectPtr<UClass> AnimClass = nullptr;

	// The input playground's objects, all null while it is off
	TObjectPtr<AVA_ComboPreviewCharacter> PlaygroundCharacter = nullptr;
	TObjectPtr<APlayerController> PlaygroundController = nullptr;
	TObjectPtr<UVA_ComboPreviewInputSubsystem> PlaygroundInput = nullptr;
	TObjectPtr<UVA_GraphAsset> PlaygroundAsset = nullptr;
	TObjectPtr<ACharacter> TargetDummy = nullptr;
	FDelegateHandle DebugNodeChangedHandle;

	FVA_ComboPromptProvider PromptProvider;
	FText PromptText;
	FText ChargeText;
	FGuid PlaygroundNodeGuid;

	double ViewYaw = 0.0;

	// World seconds since the playing step started
	float StepTime = 0.f;
	int32 StepIndex = INDEX_NONE;
	bool bLoop = true;
	bool bCaptureInput = false;
	bool bTargetDummy = true;
};
