// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboPreviewScene.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/AnimationAsset.h"
#include "Animation/DebugSkelMeshComponent.h"
#include "Components/ArrowComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedPlayerInput.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_GraphValidation.h"
#include "InputAction.h"
#include "InputKeyEventArgs.h"
#include "InputMappingContext.h"
#include "UObject/Package.h"
#include "VA_ComboGraphPresentation.h"
#include "VA_ComboPreviewCharacter.h"
#include "VA_ComboPreviewInputSubsystem.h"

#if WITH_GAMEPLAY_DEBUGGER
#include "GameplayDebuggerCategoryReplicator.h"
#endif

#define LOCTEXT_NAMESPACE "VA_ComboPreviewScene"

namespace VA_ComboPreviewScenePrivate
{
	// In front of the playground character, beyond the reach of a root motion step
	constexpr float TargetDummyDistance = 300.f;

	FName GetSlotName(const UAnimMontage& Montage)
	{
		return Montage.SlotAnimTracks.IsEmpty() ? NAME_None : Montage.SlotAnimTracks[0].SlotName;
	}

	UAnimMontage* FindFirstMontage(const UVA_GraphAsset& Asset)
	{
		for (const FVA_GraphNode& Node : Asset.Nodes)
		{
			const UVA_GraphNodeInfo* Info = Node.NodeType == EVA_GraphNodeType::ComboNode ? Cast<UVA_GraphNodeInfo>(Node.NodeInfo) : nullptr;
			if (Info && Info->Montage)
			{
				return Info->Montage;
			}
		}
		return nullptr;
	}

	FText MakeWaitingText(const UVA_GraphAsset& Asset)
	{
		const FText Action = Asset.ActivationInput ? FText::FromName(Asset.ActivationInput->GetFName()) : LOCTEXT("NoActivationInput", "no activation input");
		return FText::Format(LOCTEXT("PlaygroundWaiting", "Input: waiting for {0}. Esc releases the keys."), Action);
	}

	// A character's mesh stands on the floor and faces the actor's forward, as skeletal meshes import facing +Y
	void PlaceOnFloor(ACharacter& Character, const FVector2D& Location)
	{
		const float HalfHeight = Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		Character.SetActorLocation(FVector(Location, HalfHeight));
		Character.GetMesh()->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -HalfHeight), FRotator(0.f, -90.f, 0.f));
	}
} // namespace VA_ComboPreviewScenePrivate

FVA_ComboPreviewScene::FVA_ComboPreviewScene()
	: FAdvancedPreviewScene(FPreviewScene::ConstructionValues().SetTransactional(false).ForceUseMovementComponentInNonGameWorld(true))
{
	Mesh = NewObject<UDebugSkelMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
	AddComponent(Mesh, FTransform::Identity);
	StatusText = LOCTEXT("SelectNodes", "Select combo nodes to preview them");

	// The playground character's movement finds a floor only on an owned component, as in the PoseSearch database preview scene
	AActor* FloorActor = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity);
	FloorMeshComponent->Rename(nullptr, FloorActor);
	FloorActor->SetRootComponent(FloorMeshComponent);
}

FVA_ComboPreviewScene::~FVA_ComboPreviewScene()
{
	StopPlayground();

	// A world that began play for the playground ends play before FPreviewScene cleans it up
	UWorld* World = GetWorld();
	if (World && World->GetBegunPlay())
	{
		World->EndPlay(EEndPlayReason::RemovedFromWorld);
	}
}

void FVA_ComboPreviewScene::SetAnimClass(TSubclassOf<UAnimInstance> InAnimClass)
{
	AnimClass = InAnimClass.Get();
}

UAnimSingleNodeInstance* FVA_ComboPreviewScene::GetAnimInstance() const
{
	return Mesh ? Mesh->GetSingleNodeInstance() : nullptr;
}

void FVA_ComboPreviewScene::Play(FVA_ComboPreviewPlan&& InPlan)
{
	Stop();
	Plan = MoveTemp(InPlan);
	if (Plan.Steps.IsEmpty())
	{
		StatusText = Plan.Error.IsEmpty() ? LOCTEXT("SelectNodes", "Select combo nodes to preview them") : Plan.Error;
		return;
	}

	if (Mesh->GetSkeletalMeshAsset() != Plan.Mesh)
	{
		Mesh->SetSkeletalMesh(Plan.Mesh);
	}
	UClass* Class = Plan.Mesh ? GetUsableAnimClass(*Plan.Mesh) : nullptr;
	if (Mesh->GetAnimClass() != Class)
	{
		// Without a class the debug mesh goes back to its preview instance (UDebugSkelMeshComponent::InitAnim)
		Mesh->SetAnimInstanceClass(Class);
		if (!Class)
		{
			Mesh->InitAnim(true);
		}
	}
	Replay();
}

void FVA_ComboPreviewScene::Replay()
{
	if (Plan.Steps.IsEmpty())
	{
		return;
	}

	Mesh->SetRelativeTransform(FTransform::Identity);
	StartStep(0);
}

void FVA_ComboPreviewScene::Stop()
{
	UAnimInstance* Instance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	const UAnimMontage* Montage = IsPlaying() ? Plan.Steps[StepIndex].Montage.Get() : nullptr;
	if (Instance && Montage && Instance->Montage_IsPlaying(Montage))
	{
		Instance->Montage_Stop(Montage->GetDefaultBlendOutTime(), Montage);
	}

	StepIndex = INDEX_NONE;
	StatusText = Plan.Steps.IsEmpty() ? LOCTEXT("SelectNodes", "Select combo nodes to preview them") : LOCTEXT("Stopped", "Stopped");
}

void FVA_ComboPreviewScene::StartStep(int32 Index)
{
	using namespace VA_ComboPreviewScenePrivate;

	StepIndex = Index;
	StepTime = 0.f;
	const FVA_ComboPreviewStep& Step = Plan.Steps[Index];
	StatusText = Step.StatusText;

	UAnimInstance* Instance = Mesh->GetAnimInstance();
	if (!Instance)
	{
		return;
	}

	// UVA_ComboExecutor_Montage::PlayStep ends the node before it, which stops a montage that has not started its blend-out over the entry rule's
	// blend-in time, or over its own blend-out time
	const UAnimMontage* Previous = Index > 0 ? Plan.Steps[Index - 1].Montage.Get() : nullptr;
	if (Previous && Instance->Montage_IsPlaying(Previous))
	{
		Instance->Montage_Stop(Step.BlendInTime >= 0.f ? Step.BlendInTime : Previous->GetDefaultBlendOutTime(), Previous);
	}

	UAnimMontage* Montage = Step.Montage;
	if (!Montage)
	{
		return;
	}

	// An anim class plays every montage as the executor does. The single node instance's asset starts at full weight without a blend-in, later
	// montages start as the executor starts them, and the new montage's blend-in stops the others in its group.
	// shortcut: without an anim class, a montage on another slot than the one before it starts without a blend, because the preview instance
	// evaluates one slot. Setting PreviewAnimClass on the asset removes the limit.
	UAnimSingleNodeInstance* SingleNode = Cast<UAnimSingleNodeInstance>(Instance);
	const UAnimMontage* Current = SingleNode ? Cast<UAnimMontage>(SingleNode->GetAnimationAsset()) : nullptr;
	if (SingleNode && (Index == 0 || !Current || GetSlotName(*Current) != GetSlotName(*Montage)))
	{
		SingleNode->SetAnimationAsset(Montage, false, Step.Speed);
		if (Step.StartPosition > 0.f)
		{
			SingleNode->SetPosition(Step.StartPosition, false);
		}
	}
	else
	{
		FAlphaBlendArgs BlendIn(Montage->BlendIn);
		if (Step.BlendInTime >= 0.f)
		{
			BlendIn.BlendTime = Step.BlendInTime;
		}
		Instance->Montage_PlayWithBlendIn(Montage, BlendIn, Step.Speed, EMontagePlayReturnType::MontageLength, Step.StartPosition);
	}
}

void FVA_ComboPreviewScene::Tick(float DeltaTime)
{
	FAdvancedPreviewScene::Tick(DeltaTime);

	// Due steps start before the world advances, as the runtime starts the next node in the frame its time comes. Several can be due at once.
	while (IsPlaying())
	{
		const bool bLastStep = StepIndex == Plan.Steps.Num() - 1;
		if (StepTime < (bLastStep ? Plan.RestartTime : Plan.Steps[StepIndex].NextStartTime))
		{
			break;
		}

		if (!bLastStep)
		{
			StartStep(StepIndex + 1);
		}
		else if (bLoop)
		{
			Replay();
		}
		else
		{
			StepIndex = INDEX_NONE;
			StatusText = LOCTEXT("Finished", "Finished");
		}
	}

	if (IsCapturingInput())
	{
		AddPlaygroundMovement();
	}

	UWorld* World = GetWorld();
	World->Tick(LEVELTICK_All, DeltaTime);
	StepTime += World->GetDeltaSeconds();

	// The runtime moves the character by the montage root motion. The preview moves the mesh.
	const FRootMotionMovementParams RootMotion = static_cast<USkeletalMeshComponent*>(Mesh.Get())->ConsumeRootMotion();
	if (RootMotion.bHasRootMotion)
	{
		Mesh->AddLocalTransform(RootMotion.GetRootMotionTransform());
	}
}

void FVA_ComboPreviewScene::AddPlaygroundMovement()
{
	// As in a game, the control rotation is the camera's, so a rule's camera direction matches the viewport (UVA_ComboComponent::SampleInputState).
	// The keys read as the controller's player input processed them in the last world tick.
	const FRotator ViewRotation(0.0, ViewYaw, 0.0);
	PlaygroundController->SetControlRotation(ViewRotation);

	const APlayerController& Controller = *PlaygroundController;
	const auto Axis = [&Controller](const FKey& Positive, const FKey& Negative, const FKey& Stick)
	{
		return (Controller.IsInputKeyDown(Positive) ? 1.f : 0.f) - (Controller.IsInputKeyDown(Negative) ? 1.f : 0.f) + Controller.GetInputAnalogKeyState(Stick);
	};
	const FVector Input(Axis(EKeys::W, EKeys::S, EKeys::Gamepad_LeftY), Axis(EKeys::D, EKeys::A, EKeys::Gamepad_LeftX), 0.f);
	PlaygroundCharacter->AddMovementInput(ViewRotation.RotateVector(Input.GetClampedToMaxSize(1.0)));
}

void FVA_ComboPreviewScene::AddReferencedObjects(FReferenceCollector& Collector)
{
	FAdvancedPreviewScene::AddReferencedObjects(Collector);
	Collector.AddReferencedObject(Mesh);
	Collector.AddReferencedObject(AnimClass);
	Collector.AddReferencedObject(Plan.Mesh);
	for (FVA_ComboPreviewStep& Step : Plan.Steps)
	{
		Collector.AddReferencedObject(Step.Montage);
	}
	Collector.AddReferencedObject(PlaygroundCharacter);
	Collector.AddReferencedObject(PlaygroundController);
	Collector.AddReferencedObject(PlaygroundInput);
	Collector.AddReferencedObject(PlaygroundAsset);
	Collector.AddReferencedObject(TargetDummy);
}

UClass* FVA_ComboPreviewScene::GetUsableAnimClass(const USkeletalMesh& SkeletalMesh) const
{
	return AnimClass && VA_GraphValidation::FitsPreviewMesh(*AnimClass, SkeletalMesh) ? AnimClass.Get() : nullptr;
}

void FVA_ComboPreviewScene::SetupMesh(USkeletalMeshComponent& Component, USkeletalMesh& SkeletalMesh, UAnimMontage* FirstMontage) const
{
	Component.SetSkeletalMesh(&SkeletalMesh);
	if (UClass* Class = GetUsableAnimClass(SkeletalMesh))
	{
		Component.SetAnimInstanceClass(Class);
		return;
	}

	// The single node instance shows montages on the slot of its montage asset, so it takes the asset's first montage, stopped at once
	// shortcut: without an anim class the character stands in the reference pose and only montages on that slot show. Setting
	// PreviewAnimClass on the asset gives an idle pose and every slot.
	Component.SetAnimationMode(EAnimationMode::AnimationSingleNode);
	UAnimSingleNodeInstance* Instance = Component.GetSingleNodeInstance();
	if (Instance && FirstMontage)
	{
		Instance->SetAnimationAsset(FirstMontage, false);
		Instance->StopAllMontages(0.f);
	}
}

AVA_ComboPreviewCharacter* FVA_ComboPreviewScene::SpawnLocalPlayer(USkeletalMesh& PlaygroundMesh, UAnimMontage& FirstMontage)
{
	// A spawned actor initializes its components and begins play only in a world whose actors are initialized and which has begun play
	// (AActor::PostActorConstruction). The preview world is neither, because UWorld::InitializeActorsForPlay and BeginPlay run only for play.
	UWorld* World = GetWorld();
	if (!World->GetBegunPlay())
	{
		World->bActorsInitialized = true;
		for (FActorIterator It(World); It; ++It)
		{
			It->DispatchBeginPlay();
		}
		World->SetBegunPlay(true);
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.ObjectFlags = RF_Transient;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// Without a ULocalPlayer or a net driver, IsLocalController holds only with the local flag (APlayerController::IsLocalController). The
	// player input and input component are Enhanced Input's whatever the project's input settings say.
	APlayerController* Controller = World->SpawnActor<APlayerController>(SpawnParams);
	Controller->SetAsLocalPlayerController();
	Controller->PlayerInput = NewObject<UEnhancedPlayerInput>(Controller);
	UEnhancedInputComponent* ControllerInputComponent = NewObject<UEnhancedInputComponent>(Controller, TEXT("PC_InputComponent0"));
	ControllerInputComponent->RegisterComponent();
	Controller->InputComponent = ControllerInputComponent;
	Controller->InitInputSystem();

	// Without a game mode the controller spawns no player state (AController::InitPlayerState), and a pawn without one is not player controlled
	// (APawn::IsPlayerControlled), so the combo component would treat it as AI
	FActorSpawnParameters PlayerStateParams = SpawnParams;
	PlayerStateParams.Owner = Controller;
	Controller->SetPlayerState(World->SpawnActor<APlayerState>(PlayerStateParams));

	// Facing +Y like the anim preview mesh
	AVA_ComboPreviewCharacter* Character =
		World->SpawnActor<AVA_ComboPreviewCharacter>(AVA_ComboPreviewCharacter::StaticClass(), FVector::ZeroVector, FRotator(0.f, 90.f, 0.f), SpawnParams);
	VA_ComboPreviewScenePrivate::PlaceOnFloor(*Character, FVector2D::ZeroVector);
	SetupMesh(*Character->GetMesh(), PlaygroundMesh, &FirstMontage);

	PlaygroundCharacter = Character;
	PlaygroundController = Controller;
	return Character;
}

bool FVA_ComboPreviewScene::StartPlayground(UVA_GraphAsset& Asset, USkeletalMesh& PlaygroundMesh)
{
	using namespace VA_ComboPreviewScenePrivate;

	const bool bWasCapturing = bCaptureInput;
	StopPlayground();
	UAnimMontage* FirstMontage = FindFirstMontage(Asset);
	if (!FirstMontage)
	{
		return false;
	}

	Stop();
	Mesh->SetVisibility(false);

	AVA_ComboPreviewCharacter* Character = SpawnLocalPlayer(PlaygroundMesh, *FirstMontage);
	Character->OnChargeChanged.AddRaw(this, &FVA_ComboPreviewScene::HandleChargeChanged);
	Character->GetCombo()->AddComboAsset(&Asset);

	// The component adds contexts only through the local player's subsystem, which the preview has not, so the playground adds them
	UVA_ComboPreviewInputSubsystem* Input = NewObject<UVA_ComboPreviewInputSubsystem>(GetTransientPackage(), NAME_None, RF_Transient);
	Input->SetPlayerInput(CastChecked<UEnhancedPlayerInput>(PlaygroundController->PlayerInput));
	FModifyContextOptions ContextOptions;
	ContextOptions.bForceImmediately = true;
	for (const UInputMappingContext* Context : {Asset.InputMappingContext.Get(), Asset.GetKeyDisplayMappingContext()})
	{
		if (Context && !Input->HasMappingContext(Context))
		{
			Input->AddMappingContext(Context, 0, ContextOptions);
		}
	}

	// Possession refreshes the component's input bindings on the controller's input component
	PlaygroundController->Possess(Character);

	PlaygroundInput = Input;
	PlaygroundAsset = &Asset;
	bCaptureInput = bWasCapturing;
	if (bTargetDummy)
	{
		SpawnTargetDummy();
	}
	DebugNodeChangedHandle = UVA_ComboComponent::OnDebugNodeChanged.AddRaw(this, &FVA_ComboPreviewScene::HandleDebugNodeChanged);
	StatusText = MakeWaitingText(Asset);
	PlaygroundNodeGuid.Invalidate();
	RefreshPrompt();
	return true;
}

void FVA_ComboPreviewScene::StopPlayground()
{
	UVA_ComboComponent::OnDebugNodeChanged.Remove(DebugNodeChangedHandle);
	DebugNodeChangedHandle.Reset();
	DestroyTargetDummy();

	// The character first, so its combo component removes its bindings from the controller's input component in EndPlay
	if (PlaygroundCharacter)
	{
		PlaygroundCharacter->Destroy();
	}
	if (PlaygroundController)
	{
#if WITH_GAMEPLAY_DEBUGGER
		// The gameplay debugger gives every player controller a replicator, and destroys it only in its next update after the controller is gone,
		// up to 5 s later (AGameplayDebuggerPlayerManager::UpdateAuthReplicators)
		for (TActorIterator<AGameplayDebuggerCategoryReplicator> It(GetWorld()); It; ++It)
		{
			if (It->GetReplicationOwner() == PlaygroundController)
			{
				It->Destroy();
			}
		}
#endif
		PlaygroundController->Destroy();
	}

	const bool bWasActive = PlaygroundCharacter != nullptr;
	PlaygroundCharacter = nullptr;
	PlaygroundController = nullptr;
	PlaygroundInput = nullptr;
	PlaygroundAsset = nullptr;
	bCaptureInput = false;
	PromptText = FText::GetEmpty();
	ChargeText = FText::GetEmpty();

	if (bWasActive && Mesh)
	{
		Mesh->SetVisibility(true);
		StatusText = LOCTEXT("SelectNodes", "Select combo nodes to preview them");
	}
}

UVA_ComboComponent* FVA_ComboPreviewScene::GetPlaygroundCombo() const
{
	return PlaygroundCharacter ? PlaygroundCharacter->GetCombo() : nullptr;
}

void FVA_ComboPreviewScene::SetCaptureInput(bool bInCaptureInput)
{
	if (bCaptureInput && !bInCaptureInput && PlaygroundController)
	{
		PlaygroundController->FlushPressedKeys();
	}
	bCaptureInput = bInCaptureInput;
}

bool FVA_ComboPreviewScene::InputKey(const FInputKeyEventArgs& EventArgs)
{
	return PlaygroundController && PlaygroundController->InputKey(EventArgs);
}

void FVA_ComboPreviewScene::SetTargetDummy(bool bInTargetDummy)
{
	bTargetDummy = bInTargetDummy;
	if (!bTargetDummy)
	{
		DestroyTargetDummy();
	}
	else if (IsPlaygroundActive() && !TargetDummy)
	{
		SpawnTargetDummy();
	}
}

void FVA_ComboPreviewScene::SpawnTargetDummy()
{
	FActorSpawnParameters SpawnParams;
	SpawnParams.ObjectFlags = RF_Transient;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// A plain character facing the playground character: its capsule is a pawn the combo component's target overlap finds
	// (UVA_ComboComponent::FindBestScoredTarget)
	ACharacter* Dummy = GetWorld()->SpawnActor<ACharacter>(ACharacter::StaticClass(), FVector::ZeroVector, FRotator(0.f, -90.f, 0.f), SpawnParams);
	Dummy->GetCapsuleComponent()->SetVisibility(false);
	if (UArrowComponent* Arrow = Dummy->GetArrowComponent())
	{
		Arrow->SetVisibility(false);
	}
	VA_ComboPreviewScenePrivate::PlaceOnFloor(*Dummy, FVector2D(0.f, VA_ComboPreviewScenePrivate::TargetDummyDistance));
	if (USkeletalMesh* PlaygroundMesh = PlaygroundCharacter ? PlaygroundCharacter->GetMesh()->GetSkeletalMeshAsset() : nullptr)
	{
		SetupMesh(*Dummy->GetMesh(), *PlaygroundMesh, nullptr);
	}
	TargetDummy = Dummy;
}

void FVA_ComboPreviewScene::DestroyTargetDummy()
{
	if (TargetDummy)
	{
		TargetDummy->Destroy();
		TargetDummy = nullptr;
	}
}

void FVA_ComboPreviewScene::RefreshPrompt()
{
	PromptText = IsPlaygroundActive() && PromptProvider ? PromptProvider(PlaygroundNodeGuid) : FText::GetEmpty();
}

void FVA_ComboPreviewScene::HandleDebugNodeChanged(const UVA_ComboComponent* Component, const UVA_GraphAsset* Asset, const FGuid& NodeGuid)
{
	if (Component != GetPlaygroundCombo() || !PlaygroundAsset)
	{
		return;
	}

	const int32 NodeIndex = PlaygroundAsset->FindNodeIndexByGuid(NodeGuid);
	StatusText = NodeIndex == INDEX_NONE ? VA_ComboPreviewScenePrivate::MakeWaitingText(*PlaygroundAsset)
										 : FText::Format(LOCTEXT("PlaygroundNode", "Input: {0}. Esc releases the keys."),
											   VA_GraphValidation::GetNodeLabel(PlaygroundAsset->Nodes, NodeIndex));
	PlaygroundNodeGuid = NodeIndex == INDEX_NONE ? FGuid() : NodeGuid;
	RefreshPrompt();
}

void FVA_ComboPreviewScene::HandleChargeChanged(const FVA_ComboChargeState& ChargeState)
{
	// The level counts the action's hold times reached on the running node, so level N is its Nth shortest hold time
	const UVA_ComboComponent* Combo = GetPlaygroundCombo();
	const int32 NodeIndex = Combo && PlaygroundAsset ? PlaygroundAsset->FindNodeIndexByGuid(Combo->GetActiveNodeGuid()) : INDEX_NONE;
	const UVA_GraphNodeInfo* Info = Cast<UVA_GraphNodeInfo>(PlaygroundAsset ? PlaygroundAsset->GetNodeInfo(NodeIndex) : nullptr);
	if (!ChargeState.IsCharging() || !Info)
	{
		ChargeText = FText::GetEmpty();
		return;
	}

	TArray<float, TInlineAllocator<4>> HoldTimes;
	VA_GraphValidation::GetHoldTimes(Info->Transitions, ChargeState.Action, HoldTimes);
	ChargeText = HoldTimes.IsValidIndex(ChargeState.Level - 1)
				   ? FText::Format(LOCTEXT("ChargeLevel", "Charging: hold {0}s reached"),
						 FText::FromString(VA_ComboGraphPresentation::FormatHoldTime(HoldTimes[ChargeState.Level - 1])))
				   : LOCTEXT("ChargeTap", "Charging: tap");
}

FString FVA_ComboPreviewScene::GetReferencerName() const
{
	return TEXT("FVA_ComboPreviewScene");
}

#undef LOCTEXT_NAMESPACE
