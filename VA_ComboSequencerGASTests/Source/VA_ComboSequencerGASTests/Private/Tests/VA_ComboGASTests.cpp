// Copyright (c) 2026 Vanan Andreas.

#include "AbilitySystemComponent.h"
#include "Abilities/VA_ComboAbility.h"
#include "Abilities/VA_ComboAbilityLibrary.h"
#include "ActorComponents/VA_ComboComponent.h"
#include "AIController.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "CQTest.h"
#include "Execution/VA_ComboExecutor_Ability.h"
#include "GameFramework/PlayerController.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "VA_ComboGASTestUtils.h"
#include "VA_ComboSequencerGASTags.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_ComboTestAbilities.h"
#include "VA_ComboTestAbilitySystemComponent.h"
#include "VA_ComboTestCharacterGAS.h"
#include "VA_ComboTestListener.h"
#include "VA_ComboTestWorld.h"

namespace VA_ComboGASTests
{
	using namespace VA_ComboTests;

	template <typename CharacterType> CharacterType& Spawn(FTestWorld& World, const FVector& Location, const FRotator& Rotation = FRotator::ZeroRotator)
	{
		return *CastChecked<CharacterType>(&World.SpawnCharacter(Location, Rotation, CharacterType::StaticClass()));
	}

	int32 CountSpecs(const UAbilitySystemComponent& AbilitySystem, const UClass* AbilityClass)
	{
		int32 NumSpecs = 0;
		for (const FGameplayAbilitySpec& Spec : AbilitySystem.GetActivatableAbilities())
		{
			NumSpecs += Spec.Ability && Spec.Ability->GetClass() == AbilityClass ? 1 : 0;
		}
		return NumSpecs;
	}

	const FGameplayAbilitySpec* FindSpecFrom(const UAbilitySystemComponent& AbilitySystem, const UObject* SourceObject)
	{
		for (const FGameplayAbilitySpec& Spec : AbilitySystem.GetActivatableAbilities())
		{
			if (Spec.Ability && Spec.Ability->GetClass() == UVA_ComboAbility::StaticClass() && Spec.SourceObject.Get() == SourceObject)
			{
				return &Spec;
			}
		}
		return nullptr;
	}

	bool HasActiveAbility(const UAbilitySystemComponent& AbilitySystem)
	{
		return AbilitySystem.GetActivatableAbilities().ContainsByPredicate([](const FGameplayAbilitySpec& Spec) { return Spec.IsActive(); });
	}

	// An AI controller whose player state the test supplies, which a unit world without a game mode does not spawn
	AAIController& PossessWith(UWorld& World, APawn& Pawn, APlayerState* PlayerState)
	{
		AAIController* Controller = World.SpawnActor<AAIController>();
		Controller->PlayerState = PlayerState;
		Controller->Possess(&Pawn);
		return *Controller;
	}

	TEST_CLASS_WITH_FLAGS(Binding, "VA.ComboSequencer.GAS", ComboTestFlags)
	{
		FTestWorld World;

		TEST_METHOD(ExecutorSelected)
		{
			AVA_ComboTestCharacterGAS& WithAbilitySystem = Spawn<AVA_ComboTestCharacterGAS>(World, FVector::ZeroVector);
			AVA_ComboTestCharacter& Plain = World.SpawnCharacter(FVector(500.0, 0.0, 0.0));
			ASSERT_THAT(IsNotNull(GetAbilityExecutor(WithAbilitySystem), TEXT("a pawn with an ability system component")));
			ASSERT_THAT(IsNotNull(GetAbilityExecutor(Plain), TEXT("a pawn without one")));
		}

		TEST_METHOD(FallbackWithoutASC)
		{
			AVA_ComboTestCharacter& Owner = World.SpawnCharacter(FVector::ZeroVector);
			AVA_ComboTestCharacter& Target = World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			UVA_ComboComponent* Combo = Owner.GetComboComponent();
			Combo->SetCurrentTarget(&Target);
			UVA_ComboExecutor_Ability* Executor = GetAbilityExecutor(Owner);
			ASSERT_THAT(IsNotNull(Executor));
			ASSERT_THAT(IsFalse(Executor->HandlesStepTransport() || Executor->ReplicatesSimulatedPlayback()));

			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			UAnimMontage* MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
			ASSERT_THAT(IsTrue(Basic && MontageA));
			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Basic)));
			const UAnimInstance* AnimInstance = Owner.GetMesh()->GetAnimInstance();
			ASSERT_THAT(IsTrue(AnimInstance && AnimInstance->Montage_IsPlaying(MontageA), TEXT("AM_VA_Test_A plays on the montage path")));

			ASSERT_THAT(IsNull(Executor->GetAbilitySystemComponent()));
			for (TObjectIterator<UAbilitySystemComponent> It; It; ++It)
			{
				ASSERT_THAT(IsFalse(It->GetWorld() == &World.Get() && !It->GetActivatableAbilities().IsEmpty(), TEXT("no ability spec exists in the world")));
			}
		}

		TEST_METHOD(LateBindAtPossession)
		{
			AVA_ComboTestCharacterPSGAS& Pawn = Spawn<AVA_ComboTestCharacterPSGAS>(World, FVector::ZeroVector);
			UVA_ComboComponent* Combo = Pawn.GetComboComponent();
			UVA_ComboExecutor_Ability* Executor = GetAbilityExecutor(Pawn);
			AVA_ComboTestPlayerStateGAS* PlayerState = World.Get().SpawnActor<AVA_ComboTestPlayerStateGAS>();
			UAbilitySystemComponent* AbilitySystem = PlayerState->GetAbilitySystem();
			ASSERT_THAT(IsTrue(Executor && !Executor->GetAbilitySystemComponent(), TEXT("unbound before possession")));
			ASSERT_THAT(IsNull(FindSpecFrom(*AbilitySystem, Combo), TEXT("no combo spec before possession")));

			const FGameplayTag Tag = VA_ComboSequencerTestTags::State_Allowed;
			Combo->AddLooseTag(Tag);
			Combo->AddLooseTag(Tag);

			AAIController& Controller = PossessWith(World.Get(), Pawn, PlayerState);
			ASSERT_THAT(IsTrue(Executor->GetAbilitySystemComponent() == AbilitySystem, TEXT("possession binds the player state ASC")));
			ASSERT_THAT(IsNotNull(FindSpecFrom(*AbilitySystem, Combo), TEXT("a UVA_ComboAbility spec from the component")));
			ASSERT_THAT(AreEqual(2, AbilitySystem->GetTagCount(Tag), TEXT("the loose tag count is mirrored")));

			Controller.UnPossess();
			ASSERT_THAT(IsNull(Executor->GetAbilitySystemComponent(), TEXT("unpossession unbinds")));
			ASSERT_THAT(IsNull(FindSpecFrom(*AbilitySystem, Combo), TEXT("the spec is cleared")));
			ASSERT_THAT(AreEqual(0, AbilitySystem->GetTagCount(Tag), TEXT("the mirrored tags are removed")));
		}

		TEST_METHOD(BindSkippedWhileRunning)
		{
			AVA_ComboTestCharacterPSGAS& Pawn = Spawn<AVA_ComboTestCharacterPSGAS>(World, FVector::ZeroVector);
			AVA_ComboTestCharacter& Target = World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			UVA_ComboComponent* Combo = Pawn.GetComboComponent();
			Combo->SetCurrentTarget(&Target);
			UVA_ComboExecutor_Ability* Executor = GetAbilityExecutor(Pawn);
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsTrue(Executor && Basic));

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Basic), TEXT("the run starts on the montage path")));
			AVA_ComboTestPlayerStateGAS* PlayerState = World.Get().SpawnActor<AVA_ComboTestPlayerStateGAS>();
			PossessWith(World.Get(), Pawn, PlayerState);
			ASSERT_THAT(IsTrue(Combo->IsGraphRunning() && !Executor->GetAbilitySystemComponent(), TEXT("no bind while the run continues")));

			Combo->StopGraph();
			ASSERT_THAT(IsNull(Executor->GetAbilitySystemComponent()));
			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Basic)));
			ASSERT_THAT(IsTrue(Executor->GetAbilitySystemComponent() == PlayerState->GetAbilitySystem(), TEXT("the next run binds at OnGraphStarted")));
		}

		TEST_METHOD(AvatarMismatchFails)
		{
			AVA_ComboTestCharacterPSGAS& Pawn = Spawn<AVA_ComboTestCharacterPSGAS>(World, FVector::ZeroVector);
			AVA_ComboTestCharacter& Other = World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			UVA_ComboComponent* Combo = Pawn.GetComboComponent();
			Combo->SetCurrentTarget(&Other);
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));

			AVA_ComboTestPlayerStateGAS* PlayerState = World.Get().SpawnActor<AVA_ComboTestPlayerStateGAS>();
			PossessWith(World.Get(), Pawn, PlayerState);
			PlayerState->GetAbilitySystem()->InitAbilityActorInfo(PlayerState, &Other);
			ASSERT_THAT(IsTrue(GetAbilityExecutor(Pawn)->GetAbilitySystemComponent() == PlayerState->GetAbilitySystem()));

			TestRunner->AddExpectedMessagePlain(TEXT("InitAbilityActorInfo"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			ASSERT_THAT(IsFalse(Combo->TryStartGraph(Basic), TEXT("first attempt")));
			ASSERT_THAT(IsFalse(Combo->TryStartGraph(Basic), TEXT("second attempt")));
		}
	};

	TEST_CLASS_WITH_FLAGS(Steps, "VA.ComboSequencer.GAS", ComboTestFlags)
	{
		FTestWorld World;

		TEST_METHOD(NativeStepRejectedWhenBound)
		{
			AVA_ComboTestCharacterGAS& Pawn = Spawn<AVA_ComboTestCharacterGAS>(World, FVector::ZeroVector);
			AVA_ComboTestCharacter& Target = World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			UVA_ComboComponent* Combo = Pawn.GetComboComponent();
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsTrue(Basic && GetAbilityExecutor(Pawn)->HandlesStepTransport(), TEXT("the pawn's ASC is bound")));

			TArray<FString> Reasons;
			int32 NumStarted = 0;
			const FDelegateHandle RejectedHandle =
				Combo->OnServerStepRejected.AddLambda([&Reasons](const FVA_ComboStep& Step, const TCHAR* Reason) { Reasons.Add(Reason ? Reason : TEXT("")); });
			const FDelegateHandle StartedHandle =
				Combo->OnStepStarted.AddLambda([&NumStarted](const UVA_ComboComponent&, const FVA_ComboStep&) { ++NumStarted; });

			// Every pawn of a standalone world drives its combos, so the RPC body is called directly
			Combo->Server_ExecuteStep_Implementation(
				MakeStep(Basic, FindNodeOfType(*Basic, EVA_GraphNodeType::StartNode), FindNode(*Basic, TEXT("A")), 0, &Target));
			Combo->OnServerStepRejected.Remove(RejectedHandle);
			Combo->OnStepStarted.Remove(StartedHandle);

			ASSERT_THAT(AreEqual(1, Reasons.Num(), TEXT("OnServerStepRejected fires")));
			ASSERT_THAT(AreEqual(FString(TEXT("native step while the executor carries steps itself")), Reasons[0]));
			ASSERT_THAT(AreEqual(0, NumStarted, TEXT("the step is not accepted")));
		}
	};

	TEST_CLASS_WITH_FLAGS(Grants, "VA.ComboSequencer.GAS", ComboTestFlags)
	{
		FTestWorld World;

		TEST_METHOD(RespawnGrantsPerComponent)
		{
			AVA_ComboTestPlayerStateGAS* PlayerState = World.Get().SpawnActor<AVA_ComboTestPlayerStateGAS>();
			UAbilitySystemComponent* AbilitySystem = PlayerState->GetAbilitySystem();
			AVA_ComboTestCharacterPSGAS& Pawn1 = Spawn<AVA_ComboTestCharacterPSGAS>(World, FVector::ZeroVector);
			AVA_ComboTestCharacterPSGAS& Pawn2 = Spawn<AVA_ComboTestCharacterPSGAS>(World, FVector(500.0, 0.0, 0.0));
			AVA_ComboTestCharacter& Target = World.SpawnCharacter(FVector(700.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			UVA_ComboComponent* Combo2 = Pawn2.GetComboComponent();

			AAIController& Controller = PossessWith(World.Get(), Pawn1, PlayerState);
			ASSERT_THAT(IsNotNull(FindSpecFrom(*AbilitySystem, Pawn1.GetComboComponent()), TEXT("pawn 1 is bound")));
			Controller.UnPossess();
			Controller.Possess(&Pawn2);
			const FGameplayAbilitySpec* Spec2 = FindSpecFrom(*AbilitySystem, Combo2);
			ASSERT_THAT(IsNotNull(Spec2, TEXT("pawn 2 is bound")));
			const FGameplayAbilitySpecHandle Handle2 = Spec2->Handle;

			Pawn1.Destroy();
			ASSERT_THAT(IsNotNull(FindSpecFrom(*AbilitySystem, Combo2), TEXT("pawn 2's spec outlives pawn 1's EndPlay")));

			TArray<FGameplayAbilitySpecHandle> Activated;
			const FDelegateHandle ActivatedHandle = AbilitySystem->AbilityActivatedCallbacks.AddLambda(
				[&Activated](UGameplayAbility* Ability) { Activated.Add(Ability->GetCurrentAbilitySpecHandle()); });
			Combo2->SetCurrentTarget(&Target);
			const bool bStarted = Combo2->TryStartGraph(LoadGraph(TEXT("CG_VA_Basic")));
			AbilitySystem->AbilityActivatedCallbacks.Remove(ActivatedHandle);
			ASSERT_THAT(IsTrue(bStarted && Activated.Num() == 1 && Activated[0] == Handle2, TEXT("pawn 2's ExecuteNode uses its spec")));

			// A spec the game granted without a source object is adopted and never cleared
			AVA_ComboTestPlayerStateGAS* GrantedPlayerState = World.Get().SpawnActor<AVA_ComboTestPlayerStateGAS>();
			UAbilitySystemComponent* GrantedAbilitySystem = GrantedPlayerState->GetAbilitySystem();
			const FGameplayAbilitySpecHandle GameHandle =
				GrantedAbilitySystem->GiveAbility(FGameplayAbilitySpec(UVA_ComboAbility::StaticClass(), 1, INDEX_NONE, nullptr));
			AVA_ComboTestCharacterPSGAS& Pawn3 = Spawn<AVA_ComboTestCharacterPSGAS>(World, FVector(-500.0, 0.0, 0.0));
			AAIController& GrantedController = PossessWith(World.Get(), Pawn3, GrantedPlayerState);
			ASSERT_THAT(IsTrue(GetAbilityExecutor(Pawn3)->GetAbilitySystemComponent() == GrantedAbilitySystem));
			ASSERT_THAT(IsNull(FindSpecFrom(*GrantedAbilitySystem, Pawn3.GetComboComponent()), TEXT("no spec of its own")));
			ASSERT_THAT(AreEqual(1, CountSpecs(*GrantedAbilitySystem, UVA_ComboAbility::StaticClass()), TEXT("the game spec is adopted")));
			GrantedController.UnPossess();
			ASSERT_THAT(IsNotNull(GrantedAbilitySystem->FindAbilitySpecFromHandle(GameHandle), TEXT("the adopted spec is never cleared")));
		}

		TEST_METHOD(GrantRefcount)
		{
			AVA_ComboTestCharacterGAS& Pawn = Spawn<AVA_ComboTestCharacterGAS>(World, FVector::ZeroVector);
			UVA_ComboComponent* Combo = Pawn.GetComboComponent();
			UAbilitySystemComponent* AbilitySystem = Pawn.GetAbilitySystem();
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			UVA_GraphAsset* Event = LoadGraph(TEXT("CG_VA_Event"));
			ASSERT_THAT(IsTrue(Basic && Event));
			const UClass* ComboAbility = UVA_ComboAbility::StaticClass();

			// The test character registers both by default
			Combo->RemoveComboAsset(Basic);
			Combo->RemoveComboAsset(Event);
			ASSERT_THAT(AreEqual(0, CountSpecs(*AbilitySystem, ComboAbility)));

			Combo->AddComboAsset(Basic);
			ASSERT_THAT(AreEqual(1, CountSpecs(*AbilitySystem, ComboAbility), TEXT("add Basic grants")));
			Combo->AddComboAsset(Event);
			ASSERT_THAT(AreEqual(1, CountSpecs(*AbilitySystem, ComboAbility), TEXT("add Event keeps one spec")));
			Combo->RemoveComboAsset(Basic);
			ASSERT_THAT(AreEqual(1, CountSpecs(*AbilitySystem, ComboAbility), TEXT("remove Basic keeps the spec")));
			Combo->RemoveComboAsset(Event);
			ASSERT_THAT(AreEqual(0, CountSpecs(*AbilitySystem, ComboAbility), TEXT("remove Event clears it")));

			const FGameplayAbilitySpecHandle GameHandle =
				AbilitySystem->GiveAbility(FGameplayAbilitySpec(UVA_ComboAbility::StaticClass(), 1, INDEX_NONE, nullptr));
			Combo->AddComboAsset(Basic);
			ASSERT_THAT(AreEqual(1, CountSpecs(*AbilitySystem, ComboAbility), TEXT("the granted class is adopted")));
			Combo->RemoveComboAsset(Basic);
			ASSERT_THAT(IsNotNull(AbilitySystem->FindAbilitySpecFromHandle(GameHandle), TEXT("a class granted by the game is never cleared")));
		}
	};

	TEST_CLASS_WITH_FLAGS(Bridge, "VA.ComboSequencer.GAS", ComboTestFlags)
	{
		FTestWorld World;

		TEST_METHOD(TagBridge)
		{
			AVA_ComboTestCharacterGAS& Pawn = Spawn<AVA_ComboTestCharacterGAS>(World, FVector::ZeroVector);
			UVA_ComboComponent* Combo = Pawn.GetComboComponent();
			UAbilitySystemComponent* AbilitySystem = Pawn.GetAbilitySystem();

			AbilitySystem->AddLooseGameplayTag(VA_ComboSequencerTestTags::State_Allowed);
			ASSERT_THAT(IsTrue(Combo->HasOwnerTag(VA_ComboSequencerTestTags::State_Allowed), TEXT("ASC tags reach the component")));

			const FGameplayTag Tag = VA_ComboSequencerTestTags::Combo_Instant;
			int32 NumChanges = 0;
			const FDelegateHandle Handle =
				Combo->OnLooseTagChanged.AddLambda([&NumChanges, Tag](FGameplayTag ChangedTag, int32) { NumChanges += ChangedTag == Tag ? 1 : 0; });
			Combo->AddLooseTag(Tag);
			const bool bMirrored = AbilitySystem->HasMatchingGameplayTag(Tag);
			const int32 NumAfterAdd = NumChanges;
			Combo->RemoveLooseTag(Tag);
			const bool bRemoved = !AbilitySystem->HasMatchingGameplayTag(Tag);
			Combo->OnLooseTagChanged.Remove(Handle);

			ASSERT_THAT(IsTrue(bMirrored, TEXT("component loose tags reach the ASC")));
			ASSERT_THAT(IsTrue(bRemoved));
			ASSERT_THAT(AreEqual(1, NumAfterAdd, TEXT("one change per add, no echo")));
			ASSERT_THAT(AreEqual(2, NumChanges, TEXT("one change per remove, no echo")));
		}

		TEST_METHOD(EventBridge)
		{
			AVA_ComboTestCharacterGAS& Pawn = Spawn<AVA_ComboTestCharacterGAS>(World, FVector::ZeroVector);
			AVA_ComboTestCharacter& Target = World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			UVA_ComboComponent* Combo = Pawn.GetComboComponent();
			Combo->SetCurrentTarget(&Target);
			UAbilitySystemComponent* AbilitySystem = Pawn.GetAbilitySystem();
			UVA_GraphAsset* Event = LoadGraph(TEXT("CG_VA_Event"));
			ASSERT_THAT(IsNotNull(Event));
			const int32 B = FindNode(*Event, TEXT("B"));

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Event)));
			FGameplayEventData Payload;
			Payload.EventTag = VA_ComboSequencerTestTags::Event_Hit;
			AbilitySystem->HandleGameplayEvent(VA_ComboSequencerTestTags::Event_Hit, &Payload);
			ASSERT_THAT(IsTrue(World.TickUntil([Combo, B]() { return Combo->GetGraphState().CurrentNodeIndex == B; }, 3.f),
				TEXT("the ASC event sets the pending transition, so B follows A")));

			int32 NumReceived = 0;
			FDelegateHandle ListenerHandle = AbilitySystem->GenericGameplayEventCallbacks.FindOrAdd(VA_ComboSequencerTestTags::Event_Hit)
												 .AddLambda([&NumReceived](const FGameplayEventData*) { ++NumReceived; });
			Combo->SendComboEvent(VA_ComboSequencerTestTags::Event_Hit);
			AbilitySystem->GenericGameplayEventCallbacks.FindOrAdd(VA_ComboSequencerTestTags::Event_Hit).Remove(ListenerHandle);
			ASSERT_THAT(AreEqual(1, NumReceived, TEXT("SendComboEvent reaches ASC listeners once")));
		}
	};

	TEST_CLASS_WITH_FLAGS(Abilities, "VA.ComboSequencer.GAS", ComboTestFlags)
	{
		FTestWorld World;
		FNodeOverride NodeOverride;

		AFTER_EACH()
		{
			NodeOverride.Restore();
		}

		TEST_METHOD(InstantThroughAbility)
		{
			AVA_ComboTestCharacterGAS& Pawn = Spawn<AVA_ComboTestCharacterGAS>(World, FVector::ZeroVector);
			AVA_ComboTestCharacter& Target = World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			UVA_ComboComponent* Combo = Pawn.GetComboComponent();
			Combo->SetCurrentTarget(&Target);
			UVA_GraphAsset* Instant = LoadGraph(TEXT("CG_VA_Instant"));
			ASSERT_THAT(IsNotNull(Instant));
			Combo->AddComboAsset(Instant);
			TStrongObjectPtr<UVA_ComboTestListener> Listener(NewObject<UVA_ComboTestListener>());
			Listener->Listen(*Combo);

			int32 NumActivated = 0;
			const FDelegateHandle Handle = Pawn.GetAbilitySystem()->AbilityActivatedCallbacks.AddLambda([&NumActivated](UGameplayAbility*) { ++NumActivated; });
			Combo->TryStartGraph(Instant);
			Pawn.GetAbilitySystem()->AbilityActivatedCallbacks.Remove(Handle);

			ASSERT_THAT(AreEqual(2, NumActivated, TEXT("the ability runs A and B")));
			ASSERT_THAT(IsFalse(Combo->IsGraphRunning(), TEXT("the chain completes")));
			ASSERT_THAT(AreEqual(1, Listener->NumFinished));
			ASSERT_THAT(IsFalse(HasActiveAbility(*Pawn.GetAbilitySystem())));
		}

		TEST_METHOD(AnyAbilityClass)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			NodeOverride.SetAbilityClass(Basic, UVA_ComboTestPlainAbility::StaticClass());

			AVA_ComboTestCharacterGAS& Pawn = Spawn<AVA_ComboTestCharacterGAS>(World, FVector::ZeroVector);
			AVA_ComboTestCharacter& Target = World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			UVA_ComboComponent* Combo = Pawn.GetComboComponent();
			Combo->SetCurrentTarget(&Target);
			TStrongObjectPtr<UVA_ComboTestListener> Listener(NewObject<UVA_ComboTestListener>());
			Listener->Listen(*Combo);
			TArray<int32> StartedNodes;
			const FDelegateHandle Handle = Combo->OnStepStarted.AddLambda(
				[&StartedNodes](const UVA_ComboComponent&, const FVA_ComboStep& Step) { StartedNodes.Add(Step.Data.CurrentNodeIndex); });

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Basic)));
			const bool bFinished = World.TickUntil([Combo]() { return !Combo->IsGraphRunning(); }, 6.f);
			Combo->OnStepStarted.Remove(Handle);

			ASSERT_THAT(IsTrue(bFinished, TEXT("the run ends")));
			ASSERT_THAT(IsTrue(StartedNodes == TArray<int32>({FindNode(*Basic, TEXT("A")), FindNode(*Basic, TEXT("B")), FindNode(*Basic, TEXT("C"))}),
				FString::JoinBy(StartedNodes, TEXT(","), [](int32 NodeIndex) { return FString::FromInt(NodeIndex); })));
			ASSERT_THAT(AreEqual(1, Listener->NumFinished));
		}

		TEST_METHOD(SameInstanceReactivation)
		{
			UVA_GraphAsset* Auto = LoadGraph(TEXT("CG_VA_Auto"));
			ASSERT_THAT(IsNotNull(Auto));
			NodeOverride.SetAbilityClass(Auto, UVA_ComboTestPlainAbility::StaticClass());

			AVA_ComboTestCharacterGAS& Pawn = Spawn<AVA_ComboTestCharacterGAS>(World, FVector::ZeroVector);
			AVA_ComboTestCharacter& Target = World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			UVA_ComboComponent* Combo = Pawn.GetComboComponent();
			Combo->SetCurrentTarget(&Target);
			Combo->AddComboAsset(Auto);
			const int32 B = FindNode(*Auto, TEXT("B"));

			ASSERT_THAT(IsTrue(Combo->TryStartGraph(Auto)));
			const FGameplayAbilitySpec* Spec = Pawn.GetAbilitySystem()->FindAbilitySpecFromClass(UVA_ComboTestPlainAbility::StaticClass());
			UVA_ComboTestPlainAbility* Instance = Spec ? Cast<UVA_ComboTestPlainAbility>(Spec->GetPrimaryInstance()) : nullptr;
			ASSERT_THAT(IsNotNull(Instance, TEXT("A runs on the InstancedPerActor instance")));

			ASSERT_THAT(IsTrue(World.TickUntil([Instance]() { return Instance->ActivationSteps.Num() >= 2; }, 3.f), TEXT("B re-activates the instance")));
			ASSERT_THAT(AreEqual(B, static_cast<int32>(Instance->ActivationSteps[1].Data.CurrentNodeIndex), TEXT("B's activation holds B's step")));

			World.Tick(TickStep);
			const FVA_ComboStep* Step = Instance->GetCurrentEventStep();
			ASSERT_THAT(IsTrue(Step && Step->Data.CurrentNodeIndex == B, TEXT("one tick later CurrentEventData still holds B's step")));
		}

		TEST_METHOD(FailedMontagePlayEnds)
		{
			AVA_ComboTestCharacterGAS& Pawn = Spawn<AVA_ComboTestCharacterGAS>(World, FVector::ZeroVector);
			AVA_ComboTestCharacter& Target = World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			UVA_ComboComponent* Combo = Pawn.GetComboComponent();
			Combo->SetCurrentTarget(&Target);
			Pawn.GetMesh()->SetAnimInstanceClass(nullptr);
			ASSERT_THAT(IsNull(Pawn.GetMesh()->GetAnimInstance()));
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));

			TestRunner->AddExpectedMessagePlain(TEXT("failed to play montage"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			TestRunner->AddExpectedMessagePlain(TEXT("call to PlayMontage failed"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			ASSERT_THAT(IsFalse(Combo->TryStartGraph(Basic)));
			ASSERT_THAT(IsFalse(Combo->IsGraphRunning(), TEXT("the graph stops as an outside interrupt")));
			ASSERT_THAT(
				IsFalse(Pawn.GetAbilitySystem()->HasMatchingGameplayTag(VA_ComboSequencerGASTags::State_Attacking), TEXT("State_Attacking is removed")));
			ASSERT_THAT(IsFalse(HasActiveAbility(*Pawn.GetAbilitySystem()), TEXT("nothing stays active")));
		}

		TEST_METHOD(SingleCancelPerInterrupt)
		{
			// CG_VA_Basic's interrupt needs input from a local player, which a unit world has no way to inject. CG_VA_EventInterrupt's A sends
			// its interrupting event from its own montage inside the window, so the same window interrupt happens without input.
			AVA_ComboTestCharacterGAS& Pawn = Spawn<AVA_ComboTestCharacterGAS>(World, FVector::ZeroVector);
			AVA_ComboTestCharacter& Target = World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			UVA_ComboComponent* Combo = Pawn.GetComboComponent();
			Combo->SetCurrentTarget(&Target);
			UVA_GraphAsset* EventInterrupt = LoadGraph(TEXT("CG_VA_EventInterrupt"));
			ASSERT_THAT(IsNotNull(EventInterrupt));
			Combo->AddComboAsset(EventInterrupt);
			const int32 B = FindNode(*EventInterrupt, TEXT("B"));

			TArray<FGameplayAbilitySpecHandle> Activated;
			UVA_ComboTestAbilitySystemComponent* AbilitySystem = Pawn.GetAbilitySystem();
			const FDelegateHandle Handle = AbilitySystem->AbilityActivatedCallbacks.AddLambda(
				[&Activated](UGameplayAbility* Ability) { Activated.Add(Ability->GetCurrentAbilitySpecHandle()); });
			ASSERT_THAT(IsTrue(Combo->TryStartGraph(EventInterrupt)));
			const bool bReachedB = World.TickUntil([Combo, B]() { return Combo->GetGraphState().CurrentNodeIndex == B; }, 3.f);
			AbilitySystem->AbilityActivatedCallbacks.Remove(Handle);

			ASSERT_THAT(IsTrue(bReachedB && !Activated.IsEmpty(), TEXT("the window interrupt runs B")));
			ASSERT_THAT(AreEqual(1, AbilitySystem->GetCancelCount(Activated[0]), TEXT("one cancel call for A's activation")));
		}

		// The default ability starts the node's montage at the entry rule's section and blends it in over the rule's time. The montage asset keeps
		// its own Blend In.
		TEST_METHOD(EntrySectionAndBlend)
		{
			AVA_ComboTestCharacterGAS& Pawn = Spawn<AVA_ComboTestCharacterGAS>(World, FVector::ZeroVector);
			AVA_ComboTestCharacter& Target = World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			UVA_ComboComponent* Combo = Pawn.GetComboComponent();
			Combo->SetCurrentTarget(&Target);
			UVA_GraphAsset* EventInterrupt = CopyGraph(TEXT("CG_VA_EventInterrupt"));
			UAnimMontage* Sections = LoadMontage(TEXT("AM_VA_Test_Sections"));
			ASSERT_THAT(IsTrue(EventInterrupt && Sections));
			UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(EventInterrupt->GetNodeInfo(FindNode(*EventInterrupt, TEXT("A"))));
			UVA_GraphNodeInfo* InfoB = Cast<UVA_GraphNodeInfo>(EventInterrupt->GetNodeInfo(FindNode(*EventInterrupt, TEXT("B"))));
			ASSERT_THAT(IsTrue(InfoA && InfoB && InfoA->Transitions.Num() > 0));
			FVA_NodeTransitionRule& Entry = InfoA->Transitions[0];
			Entry.StartSection = TEXT("S2");
			Entry.bOverrideBlendIn = true;
			Entry.BlendInTime = 0.05f;
			InfoB->Montage = Sections;
			EventInterrupt->RebuildLookups();
			Combo->AddComboAsset(EventInterrupt);
			const float AssetBlendIn = Sections->BlendIn.GetBlendTime();

			// A's montage raises the interrupting event inside its window
			ASSERT_THAT(IsTrue(Combo->TryStartGraph(EventInterrupt)));
			const UAnimInstance* AnimInstance = Pawn.GetMesh()->GetAnimInstance();
			ASSERT_THAT(IsNotNull(AnimInstance));
			ASSERT_THAT(IsTrue(World.TickUntil([AnimInstance, Sections]() { return AnimInstance->Montage_IsPlaying(Sections); }, 3.f), TEXT("B plays")));
			const float Position = AnimInstance->Montage_GetPosition(Sections);
			ASSERT_THAT(IsTrue(Position >= 1.f && Position < 1.2f, FString::Printf(TEXT("B plays from S2, at %.3f"), Position)));
			ASSERT_THAT(IsNear(0.05f, AnimInstance->Montage_GetBlendTime(Sections), 1e-4f, TEXT("B blends in over the rule's time")));
			ASSERT_THAT(IsTrue(Sections->BlendIn.GetBlendTime() == AssetBlendIn, TEXT("the montage asset keeps its own Blend In")));
		}
	};

	TEST_CLASS_WITH_FLAGS(Timing, "VA.ComboSequencer.GAS", ComboTestFlags)
	{
		FVA_NodeTransitionRule WindowRule;

		BEFORE_EACH()
		{
			WindowRule.bTransitionInterrupts = true;
			WindowRule.bInterruptRequiresTransitionWindow = true;
		}

		TEST_METHOD(TimingSectionStart)
		{
			UAnimMontage* Sections = LoadMontage(TEXT("AM_VA_Test_Sections"));
			ASSERT_THAT(IsNotNull(Sections));
			const float BlendOut = Sections->BlendOutTriggerTime >= 0.f ? Sections->BlendOutTriggerTime : Sections->GetDefaultBlendOutTime();

			ASSERT_THAT(IsNear(0.4f, UVA_GraphAsset::ComputeEarliestTransitionTime(Sections, WindowRule, 1.f, 1.f), 1e-3f, TEXT("window from S2")));
			ASSERT_THAT(IsNear(2.f - BlendOut - 1.f, UVA_GraphAsset::GetBlendOutStartTime(Sections, 1.f, 1.f), 1e-3f, TEXT("blend-out from S2")));
			ASSERT_THAT(IsNear(2.f - BlendOut, UVA_GraphAsset::GetBlendOutStartTime(Sections, 1.f, 0.f), 1e-3f, TEXT("S1 plays into S2")));
			ASSERT_THAT(IsNear(3.f - BlendOut - 2.f, UVA_GraphAsset::GetBlendOutStartTime(Sections, 1.f, 2.f), 1e-3f, TEXT("the looping S3 counts once")));

			UAnimMontage* CustomTrigger = DuplicateObject(Sections, GetTransientPackage());
			CustomTrigger->BlendOutTriggerTime = 0.3f;
			ASSERT_THAT(IsNear(1.f / 2.f - 0.3f, UVA_GraphAsset::GetBlendOutStartTime(CustomTrigger, 2.f, 1.f), 1e-3f, TEXT("rate 2, trigger 0.3")));
			ASSERT_THAT(
				IsNear(0.4f / 2.f, UVA_GraphAsset::ComputeEarliestTransitionTime(CustomTrigger, WindowRule, 2.f, 1.f), 1e-3f, TEXT("window at rate 2")));

			UAnimMontage* NoAutoBlendOut = DuplicateObject(Sections, GetTransientPackage());
			NoAutoBlendOut->bEnableAutoBlendOut = false;
			ASSERT_THAT(IsNear(1.f, UVA_GraphAsset::GetBlendOutStartTime(NoAutoBlendOut, 1.f, 1.f), 1e-3f, TEXT("without auto blend-out")));
		}
	};

	TEST_CLASS_WITH_FLAGS(Guard, "VA.ComboSequencer.GAS", ComboTestFlags)
	{
		FTestWorld World;
		FNodeOverride NodeOverride;

		AFTER_EACH()
		{
			NodeOverride.Restore();
		}

		static int32 GetGuardCount(const AVA_ComboTestCharacterGAS& Pawn)
		{
			return Pawn.GetAbilitySystem()->GetBlockedTagCount(VA_ComboSequencerGASTags::Ability_ComboStep);
		}

		TEST_METHOD(GuardTagMissingEnsures)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			NodeOverride.SetAbilityClass(Basic, UVA_ComboTestPlainAbility_NoGuardTag::StaticClass());

			// A driver is never guarded, so the class raises no ensure
			AVA_ComboTestCharacterGAS& Pawn = Spawn<AVA_ComboTestCharacterGAS>(World, FVector::ZeroVector);
			ASSERT_THAT(IsTrue(Pawn.GetComboComponent()->IsDriver() && GetAbilityExecutor(Pawn)->GetAbilitySystemComponent() == Pawn.GetAbilitySystem()));
			ASSERT_THAT(AreEqual(0, GetGuardCount(Pawn), TEXT("a driver owner is not guarded")));

			// Applying the guard ensures once for the class, applying it again does not. Each ensure logs one header, its condition, message and
			// stack under two categories, and its script stack as a warning.
			TestRunner->AddExpectedErrorPlain(TEXT("Handled ensure"), EAutomationExpectedErrorFlags::Contains, 1);
			TestRunner->AddExpectedErrorPlain(
				TEXT("VA_ComboTestPlainAbility_NoGuardTag runs combo nodes but lacks"), EAutomationExpectedErrorFlags::Contains, 0);
			TestRunner->AddExpectedErrorPlain(TEXT("Ensure condition failed"), EAutomationExpectedErrorFlags::Contains, 0);
			TestRunner->AddExpectedErrorPlain(TEXT("Stack:"), EAutomationExpectedErrorFlags::Contains, 0);
			TestRunner->AddExpectedMessagePlain(TEXT("Script Stack"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
			TestRunner->AddExpectedError(TEXT("\\[Callstack\\]"), EAutomationExpectedErrorFlags::Contains, -1);
			TestRunner->AddExpectedError(TEXT("^$"), EAutomationExpectedErrorFlags::Contains, -1);
			// Logged around the ensure stack only under -CrashForUAT, as in a Gauntlet editor session
			TestRunner->AddExpectedErrorPlain(TEXT("stack for UAT"), EAutomationExpectedErrorFlags::Contains, -1);
			APlayerController& RemotePlayer = PossessAsRemotePlayer(Pawn);
			ASSERT_THAT(AreEqual(1, GetGuardCount(Pawn), TEXT("a remote player's pawn is guarded")));
			RemotePlayer.UnPossess();
			ASSERT_THAT(AreEqual(0, GetGuardCount(Pawn)));
			RemotePlayer.Possess(&Pawn);
			ASSERT_THAT(AreEqual(1, GetGuardCount(Pawn), TEXT("the guard applies again")));
		}

		TEST_METHOD(UntaggedMissingValidationWarns)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			UClass* AbilityClass = UVA_ComboTestPlainAbility_Unguarded::StaticClass();
			NodeOverride.SetAbilityClass(Basic, AbilityClass);

			AVA_ComboTestCharacterGAS& Pawn = Spawn<AVA_ComboTestCharacterGAS>(World, FVector::ZeroVector);
			AVA_ComboTestCharacter& Target = World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			UVA_ComboComponent* Combo = Pawn.GetComboComponent();
			UVA_ComboTestAbilitySystemComponent* AbilitySystem = Pawn.GetAbilitySystem();

			// The guard-tag ensure, with the same log lines as in GuardTagMissingEnsures
			TestRunner->AddExpectedErrorPlain(TEXT("Handled ensure"), EAutomationExpectedErrorFlags::Contains, 1);
			TestRunner->AddExpectedErrorPlain(
				TEXT("VA_ComboTestPlainAbility_Unguarded runs combo nodes but lacks"), EAutomationExpectedErrorFlags::Contains, 0);
			TestRunner->AddExpectedErrorPlain(TEXT("Ensure condition failed"), EAutomationExpectedErrorFlags::Contains, 0);
			TestRunner->AddExpectedErrorPlain(TEXT("Stack:"), EAutomationExpectedErrorFlags::Contains, 0);
			TestRunner->AddExpectedMessagePlain(TEXT("Script Stack"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
			TestRunner->AddExpectedError(TEXT("\\[Callstack\\]"), EAutomationExpectedErrorFlags::Contains, -1);
			TestRunner->AddExpectedError(TEXT("^$"), EAutomationExpectedErrorFlags::Contains, -1);
			// Logged around the ensure stack only under -CrashForUAT, as in a Gauntlet editor session
			TestRunner->AddExpectedErrorPlain(TEXT("stack for UAT"), EAutomationExpectedErrorFlags::Contains, -1);
			PossessAsRemotePlayer(Pawn);
			ASSERT_THAT(IsTrue(!Combo->IsDriver() && GetGuardCount(Pawn) == 1, TEXT("the server copy of a remote client's pawn is guarded")));
			const FGameplayAbilitySpec* Spec = AbilitySystem->FindAbilitySpecFromClass(AbilityClass);
			ASSERT_THAT(IsNotNull(Spec));
			const FGameplayAbilitySpecHandle Handle = Spec->Handle;

			int32 NumAccepted = 0;
			const FDelegateHandle StartedHandle =
				Combo->OnStepStarted.AddLambda([&NumAccepted](const UVA_ComboComponent&, const FVA_ComboStep&) { ++NumAccepted; });
			TestRunner->AddExpectedMessagePlain(
				TEXT("VA_ComboTestPlainAbility_Unguarded activated for a remote combo step without UVA_ComboAbilityLibrary::ValidateComboEvent"),
				ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			const FGameplayEventData EventA =
				MakeStepEvent(Pawn, MakeStep(Basic, FindNodeOfType(*Basic, EVA_GraphNodeType::StartNode), FindNode(*Basic, TEXT("A")), 0, &Target, 1));
			AbilitySystem->ReceiveClientActivation(Handle, &EventA);
			Combo->OnStepStarted.Remove(StartedHandle);

			ASSERT_THAT(IsTrue(AbilitySystem->FindAbilitySpecFromHandle(Handle)->IsActive(), TEXT("the untagged ability activates past the guard")));
			ASSERT_THAT(AreEqual(0, NumAccepted, TEXT("the server does not accept the step")));
			ASSERT_THAT(IsFalse(Combo->GetActiveNodeGuid().IsValid(), TEXT("the authoritative node stays unset")));
		}

		TEST_METHOD(ActiveInstanceStepRejected)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			const int32 Start = FindNodeOfType(*Basic, EVA_GraphNodeType::StartNode);
			const int32 A = FindNode(*Basic, TEXT("A"));
			const int32 B = FindNode(*Basic, TEXT("B"));

			AVA_ComboTestCharacterGAS& Pawn = Spawn<AVA_ComboTestCharacterGAS>(World, FVector::ZeroVector);
			AVA_ComboTestCharacter& Target = World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			PossessAsRemotePlayer(Pawn);
			UVA_ComboTestAbilitySystemComponent* AbilitySystem = Pawn.GetAbilitySystem();
			ASSERT_THAT(
				IsTrue(!Pawn.GetComboComponent()->IsDriver() && GetGuardCount(Pawn) == 1, TEXT("the server copy of a remote client's pawn is guarded")));
			const FGameplayAbilitySpec* Spec = AbilitySystem->FindAbilitySpecFromClass(UVA_ComboAbility::StaticClass());
			ASSERT_THAT(IsNotNull(Spec));
			const FGameplayAbilitySpecHandle Handle = Spec->Handle;

			// The client's first step activates the InstancedPerActor instance
			const FGameplayEventData EventA = MakeStepEvent(Pawn, MakeStep(Basic, Start, A, 0, &Target, 1));
			AbilitySystem->ReceiveClientActivation(Handle, &EventA);
			UGameplayAbility* Instance = AbilitySystem->FindAbilitySpecFromHandle(Handle)->GetPrimaryInstance();
			ASSERT_THAT(IsTrue(Instance && Instance->IsActive(), TEXT("A's step activates the instance")));

			const FGameplayEventData EventB = MakeStepEvent(Pawn, MakeStep(Basic, A, B, 0, &Target, 2));
			ASSERT_THAT(IsFalse(UVA_ComboAbilityLibrary::ValidateComboEvent(Instance, *AbilitySystem->AbilityActorInfo, EventB),
				TEXT("a legal step is rejected while the instance is active")));
			ASSERT_THAT(AreEqual(1, GetGuardCount(Pawn), TEXT("the reject leaves the guard in place")));

			// Another guarded spec, activated directly in the same frame
			const FGameplayAbilitySpecHandle OtherHandle =
				AbilitySystem->GiveAbility(FGameplayAbilitySpec(UVA_ComboTestPlainAbility::StaticClass(), 1, INDEX_NONE, nullptr));
			TestRunner->AddExpectedMessagePlain(TEXT("VA_ComboTestPlainAbility on"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			AbilitySystem->ReceiveClientActivation(OtherHandle, nullptr);
			ASSERT_THAT(IsFalse(AbilitySystem->FindAbilitySpecFromHandle(OtherHandle)->IsActive(), TEXT("the direct activation is still blocked")));
			ASSERT_THAT(AreEqual(1, AbilitySystem->GetActivationFailedCount(OtherHandle)));
		}

		// Packet loss delivers B's step, the client's cancel of B and C's step in one server frame. The cancel in B's accept frame is not a failed
		// activation, because C is validated in the same frame. A step cancelled in its accept frame with no newer step is rejected at the next tick.
		TEST_METHOD(AcceptFrameCancelSuperseded)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			const int32 Start = FindNodeOfType(*Basic, EVA_GraphNodeType::StartNode);
			const int32 A = FindNode(*Basic, TEXT("A"));
			const int32 B = FindNode(*Basic, TEXT("B"));
			const int32 C = FindNode(*Basic, TEXT("C"));

			AVA_ComboTestCharacterGAS& Pawn = Spawn<AVA_ComboTestCharacterGAS>(World, FVector::ZeroVector);
			AVA_ComboTestCharacter& Target = World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			PossessAsRemotePlayer(Pawn);
			UVA_ComboComponent* Combo = Pawn.GetComboComponent();
			Combo->bValidateStepTiming = false;
			TStrongObjectPtr<UVA_ComboTestListener> Listener(NewObject<UVA_ComboTestListener>());
			Listener->Listen(*Combo);
			UVA_ComboTestAbilitySystemComponent* AbilitySystem = Pawn.GetAbilitySystem();
			const FGameplayAbilitySpec* Spec = AbilitySystem->FindAbilitySpecFromClass(UVA_ComboAbility::StaticClass());
			ASSERT_THAT(IsNotNull(Spec));
			const FGameplayAbilitySpecHandle Handle = Spec->Handle;

			const FGameplayEventData EventA = MakeStepEvent(Pawn, MakeStep(Basic, Start, A, 0, &Target, 1));
			AbilitySystem->ReceiveClientActivation(Handle, &EventA);
			World.Tick(TickStep);
			AbilitySystem->CancelAbilityHandle(Handle);
			World.Tick(TickStep);

			const FGameplayEventData EventB = MakeStepEvent(Pawn, MakeStep(Basic, A, B, 0, &Target, 2));
			const FGameplayEventData EventC = MakeStepEvent(Pawn, MakeStep(Basic, B, C, 0, &Target, 3));
			AbilitySystem->ReceiveClientActivation(Handle, &EventB);
			AbilitySystem->CancelAbilityHandle(Handle);
			AbilitySystem->ReceiveClientActivation(Handle, &EventC);
			World.Tick(TickStep);
			ASSERT_THAT(IsTrue(Listener->ServerRejectReasons.IsEmpty(), FString::Join(Listener->ServerRejectReasons, TEXT(", "))));
			ASSERT_THAT(AreEqual(3, Listener->StartedSteps.Num(), TEXT("A, B and C are accepted")));
			ASSERT_THAT(IsTrue(AbilitySystem->FindAbilitySpecFromHandle(Handle)->IsActive(), TEXT("C runs")));

			// C ends outside its accept frame, then a new combo's A is cancelled in its accept frame with nothing after it
			AbilitySystem->CancelAbilityHandle(Handle);
			World.Tick(TickStep);
			const FGameplayEventData EventNewA = MakeStepEvent(Pawn, MakeStep(Basic, Start, A, 0, &Target, 4));
			AbilitySystem->ReceiveClientActivation(Handle, &EventNewA);
			AbilitySystem->CancelAbilityHandle(Handle);
			ASSERT_THAT(IsTrue(Listener->ServerRejectReasons.IsEmpty(), TEXT("the decision waits for the next tick")));
			World.Tick(TickStep);
			ASSERT_THAT(
				IsTrue(Listener->ServerRejectReasons == TArray<FString>({FString(TEXT("the ability was cancelled in the frame its step was accepted"))}),
					FString::Join(Listener->ServerRejectReasons, TEXT(", "))));
		}

		TEST_METHOD(GuardBalanced)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			AVA_ComboTestCharacterGAS& Pawn = Spawn<AVA_ComboTestCharacterGAS>(World, FVector::ZeroVector);
			AVA_ComboTestCharacter& Target = World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
			UVA_ComboTestAbilitySystemComponent* AbilitySystem = Pawn.GetAbilitySystem();
			ASSERT_THAT(IsTrue(GetAbilityExecutor(Pawn)->GetAbilitySystemComponent() == AbilitySystem, TEXT("bound at BeginPlay")));
			ASSERT_THAT(AreEqual(0, GetGuardCount(Pawn), TEXT("bound to an unpossessed pawn, a driver")));

			APlayerController& RemotePlayer = PossessAsRemotePlayer(Pawn);
			ASSERT_THAT(AreEqual(1, GetGuardCount(Pawn), TEXT("a remote player")));
			RemotePlayer.UnPossess();
			ASSERT_THAT(AreEqual(0, GetGuardCount(Pawn), TEXT("unpossessed")));
			AAIController* AIController = World.Get().SpawnActor<AAIController>();
			AIController->Possess(&Pawn);
			ASSERT_THAT(AreEqual(0, GetGuardCount(Pawn), TEXT("an AI controller")));
			AIController->UnPossess();
			RemotePlayer.Possess(&Pawn);
			ASSERT_THAT(AreEqual(1, GetGuardCount(Pawn), TEXT("a remote player again")));

			// A validated step lifts the guard, then CanActivateAbility fails on another blocked tag
			const FGameplayAbilitySpec* Spec = AbilitySystem->FindAbilitySpecFromClass(UVA_ComboAbility::StaticClass());
			ASSERT_THAT(IsNotNull(Spec));
			const FGameplayAbilitySpecHandle Handle = Spec->Handle;
			const FGameplayTagContainer AttackTags(VA_ComboSequencerGASTags::Ability_Attack);
			AbilitySystem->BlockAbilitiesWithTags(AttackTags);
			const FGameplayEventData EventA =
				MakeStepEvent(Pawn, MakeStep(Basic, FindNodeOfType(*Basic, EVA_GraphNodeType::StartNode), FindNode(*Basic, TEXT("A")), 0, &Target, 1));
			AbilitySystem->ReceiveClientActivation(Handle, &EventA);
			AbilitySystem->UnBlockAbilitiesWithTags(AttackTags);
			ASSERT_THAT(IsFalse(AbilitySystem->FindAbilitySpecFromHandle(Handle)->IsActive(), TEXT("CanActivateAbility fails")));
			ASSERT_THAT(AreEqual(1, GetGuardCount(Pawn), TEXT("the failure restores the guard")));

			// Replacing the executor unbinds it
			UseTestExecutor(*Pawn.GetComboComponent());
			ASSERT_THAT(AreEqual(0, GetGuardCount(Pawn), TEXT("unbound")));
		}
	};
} // namespace VA_ComboGASTests
