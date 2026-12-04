// Copyright (c) 2026 Vanan Andreas.

#include "AbilitySystemComponent.h"
#include "Abilities/VA_ComboAbility.h"
#include "ActorComponents/VA_ComboComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "CQTest.h"
#include "Engine/World.h"
#include "Execution/VA_ComboExecutor_Ability.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Payloads/VA_ComboPayload_ApplyEffect.h"
#include "UObject/StrongObjectPtr.h"
#include "VA_ComboGASTestUtils.h"
#include "VA_ComboSequencerTags.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_ComboTestAbilities.h"
#include "VA_ComboTestAbilitySystemComponent.h"
#include "VA_ComboTestChargingEffect.h"
#include "VA_ComboTestCharacterGAS.h"
#include "VA_ComboTestGameModeGAS.h"
#include "VA_ComboTestListener.h"
#include "VA_ComboTestNetwork.h"
#include "VA_ComboTestPIE.h"
#include "VA_ComboTestWorld.h"

#if ENABLE_PIE_NETWORK_TEST

namespace VA_ComboGASNetTests
{
	using namespace VA_ComboGASTests;
	using namespace VA_ComboTests;

	const TCHAR* TimingReason = TEXT("earlier than the timing budget allows");
	const TCHAR* BlockedWarning = TEXT("was blocked: an ability with VA_ComboSequencer.Ability.ComboStep");
	const TCHAR* PriorityReason = TEXT("an earlier rule with the same trigger passes");
	const TCHAR* HoldReason = TEXT("held shorter than the timing budget allows");
	const TCHAR* EventReason = TEXT("event not seen on the server");

	void SetPacketSimulation(UNetDriver* NetDriver, int32 LagMilliseconds, int32 LossPercent)
	{
		if (NetDriver)
		{
			FPacketSimulationSettings Settings = NetDriver->PacketSimulationSettings;
			Settings.PktLag = LagMilliseconds;
			Settings.PktLoss = LossPercent;
			NetDriver->SetPacketSimulationSettings(Settings);
		}
	}

	// The executor logs the blocked warning once per class and editor session, so only the first DirectActivationBlocked run sees it
	bool bBlockedWarningLogged = false;

	UAnimInstance* GetAnimInstance(const AVA_ComboTestCharacter* Character)
	{
		const USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
		return Mesh ? Mesh->GetAnimInstance() : nullptr;
	}

	// The ability system component a test character's combo nodes run on: its own, or its player state's
	UVA_ComboTestAbilitySystemComponent* GetAbilitySystem(const AVA_ComboTestCharacter* Character)
	{
		if (const AVA_ComboTestCharacterGAS* CharacterGAS = Cast<AVA_ComboTestCharacterGAS>(Character))
		{
			return CharacterGAS->GetAbilitySystem();
		}
		const AVA_ComboTestPlayerStateGAS* PlayerState = Character ? Character->GetPlayerState<AVA_ComboTestPlayerStateGAS>() : nullptr;
		return PlayerState ? PlayerState->GetAbilitySystem() : nullptr;
	}

	// The PIE cases of section 8, shared by the Generic and Iris classes
	template <typename Derived, typename AsserterType, bool bIris, typename GameModeType>
	struct TGASNetCases : public TComboNetTest<Derived, AsserterType, bIris, GameModeType>
	{
		TUniquePtr<FComboInputActions> OwnerInput;
		FNodeOverride NodeOverride;
		FLogLineCapture BlockedWarnings{BlockedWarning};

		virtual void PrepareSession(const FString& CaseName) override
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			if (CaseName == TEXT("NetServerCommitFailureRejects"))
			{
				NodeOverride.SetAbilityClass(Basic, UVA_ComboTestAbility_ServerCommitFails::StaticClass(), TEXT("A"));
			}
			else if (CaseName == TEXT("AnyAbilityClass"))
			{
				NodeOverride.SetAbilityClass(Basic, UVA_ComboTestPlainAbility::StaticClass());
			}
			else if (CaseName == TEXT("MissingValidationWarns"))
			{
				NodeOverride.SetAbilityClass(Basic, UVA_ComboTestPlainAbility_NoValidation::StaticClass(), TEXT("A"));
			}
			else if (CaseName == TEXT("TimingFollowsServerMontage"))
			{
				NodeOverride.SetAbilityClass(Basic, UVA_ComboTestPlainAbility_PlaysB::StaticClass(), TEXT("A"));
			}
			else if (CaseName == TEXT("TimingFollowsServerMontageNodeEmpty"))
			{
				NodeOverride.SetAbilityClass(Basic, UVA_ComboTestPlainAbility_PlaysB::StaticClass(), TEXT("A"));
				NodeOverride.SetMontage(Basic, TEXT("A"), nullptr);
			}
			else if (CaseName == TEXT("TimingFollowsServerMontageFallback"))
			{
				NodeOverride.SetAbilityClass(Basic, UVA_ComboTestPlainAbility_NoMontage::StaticClass(), TEXT("A"));
			}
			else if (CaseName == TEXT("TimingSectionStart"))
			{
				NodeOverride.SetAbilityClass(Basic, UVA_ComboTestAbility_SectionS2::StaticClass(), TEXT("A"));
				NodeOverride.SetMontage(Basic, TEXT("A"), LoadMontage(TEXT("AM_VA_Test_Sections")));
			}
			else if (CaseName == TEXT("ChargingEffect"))
			{
				UVA_GraphAsset* Charge = LoadGraph(TEXT("CG_VA_Charge"));
				NodeOverride.SetAbilityClass(Charge, UVA_ComboAbility::StaticClass(), TEXT("A"));
				const UVA_GraphNodeInfo* InfoA = Charge ? Cast<UVA_GraphNodeInfo>(Charge->GetNodeInfo(FindNode(*Charge, TEXT("A")))) : nullptr;
				if (UVA_ComboNodeAbilitySettings* Settings = InfoA ? Cast<UVA_ComboNodeAbilitySettings>(InfoA->ExecutionSettings) : nullptr)
				{
					Settings->ChargingEffect = UVA_ComboTestChargingEffect::StaticClass();
				}
			}
		}

		virtual void RestoreSession() override
		{
			NodeOverride.Restore();
			BlockedWarnings.Stop();
			if (RestoreGraph)
			{
				RestoreGraph();
				RestoreGraph = nullptr;
			}
		}

		// Undoes GuardBasic's edit of CG_VA_Basic
		TFunction<void()> RestoreGraph;

		// CG_VA_Basic with an "if State.Allowed then C, else B" pair on A's press. The asset is shared by every role and restored at teardown.
		UVA_GraphAsset* GuardBasic()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			if (Basic)
			{
				RestoreGraph = InsertGuardedRule(*Basic, FindNode(*Basic, TEXT("A")), FindNode(*Basic, TEXT("C")));
			}
			return Basic;
		}

		// Waits until client 1 has the replicated spec its node runs on
		void AwaitOwnerSpec(UClass* AbilityClass)
		{
			this->Network.UntilClient(TEXT("client 1 has the ability spec"), Client1,
				[AbilityClass](FNetState& State)
				{
					const UAbilitySystemComponent* AbilitySystem = GetAbilitySystem(GetLocalCharacter(State.World));
					return AbilitySystem && AbilitySystem->FindAbilitySpecFromClass(AbilityClass);
				});
		}

		void StartOnOwner(UVA_GraphAsset* Graph)
		{
			this->Network.ThenClient(Client1,
				[this, Graph](FNetState& State)
				{
					OwnerInput = MakeUnique<FComboInputActions>(GetLocalCharacter(State.World));
					ASSERT_THAT(IsTrue(this->OwnerCombo(State)->TryStartGraph(Graph), TEXT("client 1 starts the graph")));
				});
		}

		void PressAttackOnOwner()
		{
			this->Network.ThenClient(Client1, [this](FNetState&) { OwnerInput->PressAttack(); });
		}

		// Registers CG_VA_Charge on the server's P1 and on client 1's P1, where it wins the activation press, and waits for client 1's spec
		UVA_GraphAsset* UseCharge()
		{
			UVA_GraphAsset* Charge = LoadGraph(TEXT("CG_VA_Charge"));
			this->Network.ThenServer([Charge](FNetState& State) { TGASNetCases::ServerCombo(State)->AddComboAsset(Charge); })
				.ThenClient(Client1,
					[this, Charge](FNetState& State)
					{
						OwnerInput = MakeUnique<FComboInputActions>(GetLocalCharacter(State.World));
						this->OwnerCombo(State)->AddComboAsset(Charge);
					});
			AwaitOwnerSpec(UVA_ComboAbility::StaticClass());
			return Charge;
		}

		static bool ASCHasTag(const AVA_ComboTestCharacter* Character, FGameplayTag Tag)
		{
			const UAbilitySystemComponent* AbilitySystem = GetAbilitySystem(Character);
			return AbilitySystem && AbilitySystem->HasMatchingGameplayTag(Tag);
		}

		// Client 1 holds 0.7 s on CG_VA_Charge, whose nodes run as abilities. While it charges, State.Charging is on client 1's and the server's ASC.
		// The server accepts A and C, and the tag leaves both ASCs.
		void RunChargedNodeAbility()
		{
			UVA_GraphAsset* Charge = UseCharge();
			ASSERT_THAT(IsNotNull(Charge));
			const TArray<int32> Expected({FindNode(*Charge, TEXT("A")), FindNode(*Charge, TEXT("C"))});
			TSharedRef<double> PressTime = MakeShared<double>(0.0);

			this->Network
				.ThenClient(Client1,
					[this, PressTime](FNetState& State)
					{
						*PressTime = State.World->GetTimeSeconds();
						ASSERT_THAT(IsTrue(HoldAttack(GetLocalCharacter(State.World), true)));
					})
				.UntilClient(TEXT("State.Charging on client 1's ASC"), Client1,
					[](FNetState& State) { return ASCHasTag(GetLocalCharacter(State.World), VA_ComboSequencerTags::State_Charging); })
				.UntilServer(TEXT("State.Charging on the server's ASC"),
					[](FNetState& State) { return ASCHasTag(GetServerCharacter(State, Client1), VA_ComboSequencerTags::State_Charging); })
				.UntilClient(TEXT("0.7 s pass"), Client1, [PressTime](FNetState& State) { return State.World->GetTimeSeconds() >= *PressTime + 0.7; })
				.ThenClient(Client1, [](FNetState& State) { HoldAttack(GetLocalCharacter(State.World), false); })
				.UntilServer(
					TEXT("the server accepts A and C"),
					[this](FNetState&) { return this->ServerListener->StartedSteps.Num() >= 2 || !this->ServerListener->ServerRejectReasons.IsEmpty(); },
					FTimespan::FromSeconds(10.0))
				.ThenServer(
					[this, Expected](FNetState& State)
					{
						ASSERT_THAT(
							IsTrue(this->ServerListener->ServerRejectReasons.IsEmpty(), FString::Join(this->ServerListener->ServerRejectReasons, TEXT(", "))));
						TArray<int32> Accepted;
						for (const UVA_ComboTestListener::FStartedStep& Step : this->ServerListener->StartedSteps)
						{
							Accepted.Add(Step.Data.CurrentNodeIndex);
						}
						ASSERT_THAT(IsTrue(Accepted == Expected, TEXT("A and C are accepted")));
						ASSERT_THAT(
							IsFalse(ASCHasTag(GetServerCharacter(State, Client1), VA_ComboSequencerTags::State_Charging), TEXT("the server's charge ended")));
					})
				.ThenClient(Client1,
					[this](FNetState& State)
					{
						ASSERT_THAT(IsFalse(ASCHasTag(GetLocalCharacter(State.World), VA_ComboSequencerTags::State_Charging), TEXT("client 1's charge ended")));
					});
		}

		// ClaimLongHolds: a one-frame press claims the 1.0 s level. The server rejects D's activation, and client 1's predicted D ability rolls back.
		void RunChargeRejectRollsBack()
		{
			UVA_GraphAsset* Charge = UseCharge();
			ASSERT_THAT(IsNotNull(Charge));
			const int32 D = FindNode(*Charge, TEXT("D"));

			this->Network.ThenClient(Client1, [this](FNetState&) { this->ClaimLongHolds(); });
			PressAttackOnOwner();
			this->Network
				.UntilClient(TEXT("client 1's prediction is rejected"), Client1,
					[this](FNetState& State) { return !this->OwnerListener->RejectedStepIds.IsEmpty() && !this->OwnerCombo(State)->IsGraphRunning(); })
				.ThenClient(Client1,
					[this, D](FNetState& State)
					{
						ASSERT_THAT(
							AreEqual(D, static_cast<int32>(this->OwnerListener->StartedSteps.Last().Data.CurrentNodeIndex), TEXT("client 1 predicted D")));
						const UAbilitySystemComponent* AbilitySystem = GetAbilitySystem(GetLocalCharacter(State.World));
						const FGameplayAbilitySpec* Spec = AbilitySystem ? AbilitySystem->FindAbilitySpecFromClass(UVA_ComboAbility::StaticClass()) : nullptr;
						ASSERT_THAT(IsTrue(Spec && !Spec->IsActive(), TEXT("the predicted D ability is not active")));
					})
				.ThenServer(
					[this](FNetState&)
					{
						ASSERT_THAT(IsTrue(this->ServerListener->ServerRejectReasons.Contains(HoldReason),
							FString::Join(this->ServerListener->ServerRejectReasons, TEXT(", "))));
					});
		}

		// A's settings carry UVA_ComboTestChargingEffect. The server applies it while client 1 holds and removes it after the release.
		void RunChargingEffect()
		{
			ASSERT_THAT(IsNotNull(UseCharge()));
			const auto CountEffect = [](FNetState& State)
			{
				const UAbilitySystemComponent* AbilitySystem = GetAbilitySystem(GetServerCharacter(State, Client1));
				return AbilitySystem ? AbilitySystem->GetGameplayEffectCount(UVA_ComboTestChargingEffect::StaticClass(), nullptr) : -1;
			};

			this->Network.ThenClient(Client1, [this](FNetState& State) { ASSERT_THAT(IsTrue(HoldAttack(GetLocalCharacter(State.World), true))); })
				.UntilServer(TEXT("the server applies the effect"), [CountEffect](FNetState& State) { return CountEffect(State) == 1; })
				.ThenClient(Client1, [](FNetState& State) { HoldAttack(GetLocalCharacter(State.World), false); })
				.UntilServer(TEXT("the server removes the effect"), [CountEffect](FNetState& State) { return CountEffect(State) == 0; });
		}

		// The core ConditionGraceWindow case with the tag added through the ASC. "if State.Allowed then C, else B" on A's press, with 150 ms lag
		// each way. The server gains the tag as client 1's window opens, and client
		// 1, which never gets it, presses at once. Its else step arrives within the grace window and passes. The same press in a second run, well
		// after the change, is rejected.
		void RunConditionGraceWindowASC()
		{
			UVA_GraphAsset* Basic = GuardBasic();
			ASSERT_THAT(IsNotNull(Basic));
			const int32 B = FindNode(*Basic, TEXT("B"));

			this->Network
				.ThenServer(
					[](FNetState& State)
					{
						SetPacketSimulation(State.World->GetNetDriver(), 150, 0);
						UVA_ComboComponent* Combo = TGASNetCases::ServerCombo(State);
						Combo->bValidateStepTiming = false;

						// GuardBasic edited the asset after the server registered it
						Combo->RefreshConditionTags();
					})
				.ThenClient(Client1, [](FNetState& State) { SetPacketSimulation(State.World->GetNetDriver(), 150, 0); })
				.UntilServer(
					TEXT("the server measures the round trip"),
					[](FNetState& State) { return TGASNetCases::ServerCombo(State)->GetConditionGraceWindow() > 0.2; }, FTimespan::FromSeconds(10.0));
			StartOnOwner(Basic);
			this->Network
				.UntilClient(TEXT("A's window opens on client 1"), Client1,
					[this](FNetState& State) { return this->OwnerCombo(State)->HasOwnerTag(VA_ComboSequencerTags::State_TransitionWindow); })
				.ThenServer(
					[](FNetState& State)
					{
						GetAbilitySystem(Cast<AVA_ComboTestCharacter>(TGASNetCases::ServerCombo(State)->GetOwner()))
							->AddLooseGameplayTag(VA_ComboSequencerTestTags::State_Allowed);
					});
			PressAttackOnOwner();
			this->Network
				.UntilServer(TEXT("the server accepts A and B"),
					[this](FNetState&) { return this->ServerListener->StartedSteps.Num() >= 2 || !this->ServerListener->ServerRejectReasons.IsEmpty(); })
				.ThenServer(
					[this, B](FNetState&)
					{
						ASSERT_THAT(
							IsTrue(this->ServerListener->ServerRejectReasons.IsEmpty(), FString::Join(this->ServerListener->ServerRejectReasons, TEXT(", "))));
						ASSERT_THAT(AreEqual(B, static_cast<int32>(this->ServerListener->StartedSteps[1].Data.CurrentNodeIndex), TEXT("the else step passes")));
					})
				.UntilClient(
					TEXT("client 1's first run ends"), Client1, [this](FNetState& State) { return !this->OwnerCombo(State)->IsGraphRunning(); },
					FTimespan::FromSeconds(5.0));

			// The run took longer than the 0.5 s cap, so the server's tag decides now
			StartOnOwner(Basic);
			PressAttackOnOwner();
			this->Network
				.UntilServer(
					TEXT("OnServerStepRejected"), [this](FNetState&) { return !this->ServerListener->ServerRejectReasons.IsEmpty(); },
					FTimespan::FromSeconds(10.0))
				.ThenServer([this](FNetState&) { ASSERT_THAT(AreEqual(FString(PriorityReason), this->ServerListener->ServerRejectReasons[0])); });
		}

		// Registers CG_VA_Confirm on both copies of P1 and waits for client 1's spec. With lag on both net drivers it waits until the server has
		// measured the round trip, which sets the grace window. Timing is not under test.
		UVA_GraphAsset* UseConfirm(int32 LagMilliseconds)
		{
			UVA_GraphAsset* Confirm = LoadGraph(TEXT("CG_VA_Confirm"));
			this->Network
				.ThenServer(
					[Confirm, LagMilliseconds](FNetState& State)
					{
						SetPacketSimulation(State.World->GetNetDriver(), LagMilliseconds, 0);
						UVA_ComboComponent* Combo = TGASNetCases::ServerCombo(State);
						Combo->bValidateStepTiming = false;
						Combo->AddComboAsset(Confirm);
					})
				.ThenClient(Client1,
					[Confirm, LagMilliseconds](FNetState& State)
					{
						SetPacketSimulation(State.World->GetNetDriver(), LagMilliseconds, 0);
						TGASNetCases::OwnerCombo(State)->AddComboAsset(Confirm);
					});
			AwaitOwnerSpec(UVA_ComboAbility::StaticClass());
			if (LagMilliseconds > 0)
			{
				this->Network.UntilServer(
					TEXT("the server measures the round trip"),
					[](FNetState& State) { return TGASNetCases::ServerCombo(State)->GetConditionGraceWindow() > 0.2; }, FTimespan::FromSeconds(10.0));
			}
			return Confirm;
		}

		// Client 1 starts CG_VA_Confirm and game code raises Confirm, which takes A's rule to B at once. Waits until the server accepted both.
		void RunConfirmOnOwner(UVA_GraphAsset* Confirm, int32 NumServerSteps)
		{
			StartOnOwner(Confirm);
			this->Network
				.ThenClient(Client1, [](FNetState& State) { TGASNetCases::OwnerCombo(State)->SendComboEvent(VA_ComboSequencerTestTags::Event_Confirm); })
				.UntilServer(
					TEXT("the server accepts A and B"), [this, NumServerSteps](FNetState&)
					{ return this->ServerListener->StartedSteps.Num() >= NumServerSteps || !this->ServerListener->ServerRejectReasons.IsEmpty(); },
					FTimespan::FromSeconds(10.0));
		}

		// Game code on the server raises Confirm through the ASC right after the server accepted B, with 150 ms lag each way: as a gameplay event
		// in the first run, as a loose tag in the second. Both settle the step inside the grace window.
		void RunEventFromServerASC()
		{
			UVA_GraphAsset* Confirm = UseConfirm(150);
			ASSERT_THAT(IsNotNull(Confirm));
			const auto ServerASC = [](const FNetState& State)
			{
				return GetAbilitySystem(GetServerCharacter(State, Client1));
			};
			const auto AwaitRunEnd = [this](const TCHAR* Description)
			{
				this->Network.UntilClient(
					Description, Client1, [](FNetState& State) { return !TGASNetCases::OwnerCombo(State)->IsGraphRunning(); }, FTimespan::FromSeconds(5.0));
			};

			RunConfirmOnOwner(Confirm, 2);
			this->Network.ThenServer(
				[ServerASC](FNetState& State)
				{
					FGameplayEventData Payload;
					Payload.EventTag = VA_ComboSequencerTestTags::Event_Confirm;
					ServerASC(State)->HandleGameplayEvent(Payload.EventTag, &Payload);
				});
			AwaitRunEnd(TEXT("client 1's first run ends"));

			RunConfirmOnOwner(Confirm, 4);
			this->Network.ThenServer([ServerASC](FNetState& State) { ServerASC(State)->AddLooseGameplayTag(VA_ComboSequencerTestTags::Event_Confirm); });
			AwaitRunEnd(TEXT("client 1's second run ends"));
			this->Network.ThenServer([ServerASC](FNetState& State) { ServerASC(State)->RemoveLooseGameplayTag(VA_ComboSequencerTestTags::Event_Confirm); })
				.ThenServer(
					[this](FNetState&)
					{
						ASSERT_THAT(
							IsTrue(this->ServerListener->ServerRejectReasons.IsEmpty(), FString::Join(this->ServerListener->ServerRejectReasons, TEXT(", "))));
					})
				.ThenClient(Client1, [this](FNetState&) { ASSERT_THAT(IsTrue(this->OwnerListener->RejectedStepIds.IsEmpty(), TEXT("no rollback"))); });
		}

		// Game code raises Confirm only on client 1. The server cancels B's ability when the grace window ends, and client 1 rolls back.
		void RunEventOnlyOnClientASC()
		{
			UVA_GraphAsset* Confirm = UseConfirm(0);
			ASSERT_THAT(IsNotNull(Confirm));
			this->TestRunner->AddExpectedMessagePlain(
				TEXT("was not raised on the server"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

			RunConfirmOnOwner(Confirm, 2);
			this->Network
				.UntilServer(
					TEXT("OnServerStepRejected"), [this](FNetState&) { return !this->ServerListener->ServerRejectReasons.IsEmpty(); },
					FTimespan::FromSeconds(5.0))
				.ThenServer([this](FNetState&) { ASSERT_THAT(AreEqual(FString(EventReason), this->ServerListener->ServerRejectReasons[0])); })
				.UntilClient(TEXT("OnStepRejected on client 1"), Client1, [this](FNetState&) { return !this->OwnerListener->RejectedStepIds.IsEmpty(); })
				.ThenClient(
					Client1, [this](FNetState& State) { ASSERT_THAT(IsFalse(this->OwnerCombo(State)->IsGraphRunning(), TEXT("client 1's graph stops"))); });
		}

		// CG_VA_Basic with an Apply Effect To Self payload of the test effect on node NodeName. The asset is shared by every role, so the payload
		// is removed at teardown.
		UVA_GraphAsset* BasicWithEffect(const TCHAR* NodeName)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			UVA_GraphNodeInfo* NodeInfo = Basic ? Cast<UVA_GraphNodeInfo>(Basic->GetNodeInfo(FindNode(*Basic, NodeName))) : nullptr;
			if (!NodeInfo)
			{
				return nullptr;
			}

			UVA_ComboPayload_ApplyEffectToSelf* Payload = NewObject<UVA_ComboPayload_ApplyEffectToSelf>(NodeInfo);
			Payload->Effect = UVA_ComboTestChargingEffect::StaticClass();
			NodeInfo->Payloads.Add(Payload);
			RestoreGraph = [WeakInfo = TWeakObjectPtr<UVA_GraphNodeInfo>(NodeInfo)]()
			{
				if (UVA_GraphNodeInfo* Info = WeakInfo.Get())
				{
					Info->Payloads.Reset();
				}
			};
			return Basic;
		}

		static int32 CountTestEffects(const AVA_ComboTestCharacter* Character)
		{
			const UAbilitySystemComponent* AbilitySystem = GetAbilitySystem(Character);
			return AbilitySystem ? AbilitySystem->GetGameplayEffectCount(UVA_ComboTestChargingEffect::StaticClass(), nullptr) : -1;
		}

		// A's payload applies the effect on client 1 at once, inside the activation's prediction window. The server applies its own copy with the
		// same key, which replaces the prediction, so client 1 keeps one copy.
		void RunPredictedEffectApplied()
		{
			UVA_GraphAsset* Basic = BasicWithEffect(TEXT("A"));
			ASSERT_THAT(IsNotNull(Basic));
			AwaitOwnerSpec(UVA_ComboAbility::StaticClass());
			StartOnOwner(Basic);
			TSharedRef<double> AcceptTime = MakeShared<double>(0.0);
			this->Network
				.ThenClient(Client1,
					[this](FNetState& State) { ASSERT_THAT(AreEqual(1, CountTestEffects(GetLocalCharacter(State.World)), TEXT("predicted at once"))); })
				.UntilServer(TEXT("the server accepts A"), [this](FNetState&) { return !this->ServerListener->StartedSteps.IsEmpty(); })
				.ThenServer([this](FNetState& State)
					{ ASSERT_THAT(AreEqual(1, CountTestEffects(GetServerCharacter(State, Client1)), TEXT("the server applies its copy"))); })
				.ThenClient(Client1, [AcceptTime](FNetState& State) { *AcceptTime = State.World->GetTimeSeconds(); })
				.UntilClient(TEXT("0.5 s pass"), Client1, [AcceptTime](FNetState& State) { return State.World->GetTimeSeconds() >= *AcceptTime + 0.5; })
				.ThenClient(Client1, [this](FNetState& State)
					{ ASSERT_THAT(AreEqual(1, CountTestEffects(GetLocalCharacter(State.World)), TEXT("one copy after the server's replicates"))); });
		}

		// B's payload applies the effect on client 1, the server rejects B as too early, and the prediction rolls back on client 1
		void RunPredictedEffectRolledBack()
		{
			UVA_GraphAsset* Basic = BasicWithEffect(TEXT("B"));
			ASSERT_THAT(IsNotNull(Basic));
			TSharedRef<int32> NumAdded = MakeShared<int32>(0);

			this->Network.ThenServer(
				[](FNetState& State)
				{
					UVA_ComboComponent* Combo = TGASNetCases::ServerCombo(State);
					Combo->StepTimingBurst = 0.f;
					Combo->StepTimingTolerance = 0.05f;
				});
			AwaitOwnerSpec(UVA_ComboAbility::StaticClass());
			this->Network.ThenClient(Client1,
				[this, NumAdded](FNetState& State)
				{
					this->SendStepsEarly();
					GetAbilitySystem(GetLocalCharacter(State.World))
						->OnActiveGameplayEffectAddedDelegateToSelf.AddWeakLambda(this->OwnerListener.Get(),
							[NumAdded](UAbilitySystemComponent*, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle)
							{ *NumAdded += Spec.Def && Spec.Def->IsA<UVA_ComboTestChargingEffect>() ? 1 : 0; });
				});
			StartOnOwner(Basic);
			PressAttackOnOwner();
			this->Network
				.UntilClient(TEXT("client 1's prediction is rejected"), Client1,
					[this](FNetState& State) { return !this->OwnerListener->RejectedStepIds.IsEmpty() && !this->OwnerCombo(State)->IsGraphRunning(); })
				.ThenClient(Client1,
					[this, NumAdded](FNetState& State)
					{
						ASSERT_THAT(IsTrue(*NumAdded >= 1, TEXT("B's payload ran on client 1")));
						ASSERT_THAT(AreEqual(0, CountTestEffects(GetLocalCharacter(State.World)), TEXT("the rejection removed it")));
					})
				.ThenServer([this](FNetState& State)
					{ ASSERT_THAT(AreEqual(0, CountTestEffects(GetServerCharacter(State, Client1)), TEXT("the server never ran B"))); });
		}

		// Client 1 plays CG_VA_Basic through C, pressing at each window
		void PlayBasicToC(UVA_GraphAsset* Basic)
		{
			StartOnOwner(Basic);
			PressAttackOnOwner();
			this->Network.UntilClient(TEXT("B starts on client 1"), Client1, [this](FNetState&) { return this->OwnerListener->StartedSteps.Num() >= 2; })
				.ThenClient(Client1, [this](FNetState&) { OwnerInput->PressAttack(); })
				.UntilServer(
					TEXT("the server raises OnStepStarted for A, B and C"),
					[this](FNetState&) { return this->ServerListener->StartedSteps.Num() >= 3 || !this->ServerListener->ServerRejectReasons.IsEmpty(); },
					FTimespan::FromSeconds(15.0));
		}

		void ExpectServerSteps(const TArray<int32>& Expected)
		{
			this->Network.ThenServer(
				[this, Expected](FNetState&)
				{
					ASSERT_THAT(
						IsTrue(this->ServerListener->ServerRejectReasons.IsEmpty(), FString::Join(this->ServerListener->ServerRejectReasons, TEXT(", "))));
					TArray<int32> Started;
					for (const UVA_ComboTestListener::FStartedStep& Step : this->ServerListener->StartedSteps)
					{
						Started.Add(Step.Data.CurrentNodeIndex);
					}
					ASSERT_THAT(IsTrue(Started == Expected, FString::JoinBy(Started, TEXT(","), [](int32 NodeIndex) { return FString::FromInt(NodeIndex); })));
				});
		}

		// The server's required time for the step A -> B over A.T0
		static double GetRequiredTimeForB(const FNetState& State, UVA_GraphAsset* Basic)
		{
			return TGASNetCases::ServerCombo(State)->GetStepRequiredTime(MakeStep(Basic, FindNode(*Basic, TEXT("A")), FindNode(*Basic, TEXT("B")), 0));
		}

		void RunNetOwnerStep()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));

			AwaitOwnerSpec(UVA_ComboAbility::StaticClass());
			StartOnOwner(Basic);
			this->Network
				.UntilServer(TEXT("OnStepStarted on the server"),
					[this](FNetState&) { return !this->ServerListener->StartedSteps.IsEmpty() || !this->ServerListener->ServerRejectReasons.IsEmpty(); })
				.ThenServer(
					[this](FNetState& State)
					{
						const AVA_ComboTestCharacter* P1 = GetServerCharacter(State, Client1);
						ASSERT_THAT(IsTrue(GetAbilityExecutor(*P1)->HandlesStepTransport(), TEXT("the server runs the ability path")));
					});
			ExpectServerSteps({FindNode(*Basic, TEXT("A"))});
		}

		// CG_VA_Link on both copies of P1, which registers CG_VA_LinkTarget with it. Client 1's press interrupts A into the link to
		// CG_VA_LinkTarget's F1, and the server runs both nodes as abilities. The step's target data carries the asset it left.
		void RunNetLinkStep()
		{
			UVA_GraphAsset* Link = LoadGraph(TEXT("CG_VA_Link"));
			UVA_GraphAsset* LinkTarget = LoadGraph(TEXT("CG_VA_LinkTarget"));
			ASSERT_THAT(IsTrue(Link && LinkTarget));

			this->Network.ThenServer([Link](FNetState& State) { TGASNetCases::ServerCombo(State)->AddComboAsset(Link); })
				.ThenClient(Client1, [Link](FNetState& State) { TGASNetCases::OwnerCombo(State)->AddComboAsset(Link); });
			AwaitOwnerSpec(UVA_ComboAbility::StaticClass());
			StartOnOwner(Link);
			this->Network.UntilServer(TEXT("the server accepts A"),
				[this](FNetState&) { return !this->ServerListener->StartedSteps.IsEmpty() || !this->ServerListener->ServerRejectReasons.IsEmpty(); });
			PressAttackOnOwner();
			this->Network.UntilServer(
				TEXT("the server accepts F1"),
				[this](FNetState&) { return this->ServerListener->StartedSteps.Num() >= 2 || !this->ServerListener->ServerRejectReasons.IsEmpty(); },
				FTimespan::FromSeconds(15.0));
			ExpectServerSteps({FindNode(*Link, TEXT("A")), FindNode(*LinkTarget, TEXT("F1"))});
			this->Network.ThenServer(
				[this, Link, LinkTarget](FNetState&)
				{
					const UVA_ComboTestListener::FStartedStep& Step = this->ServerListener->StartedSteps[1];
					ASSERT_THAT(
						IsTrue(Step.GraphAsset.Get() == LinkTarget && Step.OriginGraphAsset.Get() == Link, TEXT("the target data carries both assets")));
				});
		}

		// A character reaches client 2 while its node's ability montage plays on the server, as for a client that joins then. GAS starts the
		// simulated montage at 0 and moves it to the replicated position when the two differ by more than 0.1 s
		// (AbilitySystemComponent_Abilities.cpp:3425), and the core plugin starts nothing, so the montage starts once.
		void RunLateJoinPosition()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			const TSharedRef<TWeakObjectPtr<AVA_ComboTestCharacter>> ServerJoined = MakeShared<TWeakObjectPtr<AVA_ComboTestCharacter>>();
			const TSharedRef<TArray<const AVA_ComboTestCharacter*>> Known = MakeShared<TArray<const AVA_ComboTestCharacter*>>();
			const auto FindJoined = [Known](const UWorld* World) -> const AVA_ComboTestCharacter*
			{
				for (TActorIterator<AVA_ComboTestCharacter> It(World); It; ++It)
				{
					if (!Known->Contains(*It))
					{
						return *It;
					}
				}
				return nullptr;
			};
			const auto GetMontagePosition = [](const AVA_ComboTestCharacter* Character)
			{
				const UAnimInstance* AnimInstance = GetAnimInstance(Character);
				const UAnimMontage* Montage = AnimInstance ? AnimInstance->GetCurrentActiveMontage() : nullptr;
				return Montage ? AnimInstance->Montage_GetPosition(Montage) : -1.f;
			};

			this->Network
				.ThenClient(Client2,
					[Known](FNetState& State)
					{
						for (TActorIterator<AVA_ComboTestCharacter> It(State.World); It; ++It)
						{
							Known->Add(*It);
						}
					})
				.ThenServer(
					[this, Basic, ServerJoined](FNetState& State)
					{
						// It replicates once its montage has played for 0.3 s
						const FTransform Transform(FVector(0.0, 400.0, 100.0));
						AVA_ComboTestCharacterGAS* Joined = State.World->SpawnActorDeferred<AVA_ComboTestCharacterGAS>(
							AVA_ComboTestCharacterGAS::StaticClass(), Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
						ASSERT_THAT(IsNotNull(Joined));
						Joined->SetReplicates(false);
						Joined->FinishSpawning(Transform);
						*ServerJoined = Joined;
						const UVA_ComboExecutor_Ability* Executor = GetAbilityExecutor(*Joined);
						ASSERT_THAT(IsTrue(Executor && Executor->HandlesStepTransport(), TEXT("the new character runs its nodes as abilities")));
						ASSERT_THAT(IsTrue(Joined->GetComboComponent()->TryStartGraph(Basic), TEXT("the server starts CG_VA_Basic on the new character")));
					})
				.UntilServer(TEXT("the server's montage has played for 0.3 s"),
					[ServerJoined, GetMontagePosition](FNetState&) { return GetMontagePosition(ServerJoined->Get()) >= 0.3f; })
				.ThenServer([ServerJoined](FNetState&) { ServerJoined->Get()->SetReplicates(true); })
				.UntilClient(TEXT("client 2 receives the new character with its montage playing"), Client2,
					[FindJoined](FNetState& State)
					{
						const AVA_ComboTestCharacter* Joined = FindJoined(State.World);
						return Joined && !Joined->GetMontageStarts().IsEmpty();
					})
				.ThenClient(Client2,
					[this, FindJoined, GetMontagePosition, ServerJoined](FNetState& State)
					{
						// A montage that stayed where it started, at 0, is a few frames in, well below 0.2 s
						const AVA_ComboTestCharacter* Joined = FindJoined(State.World);
						const float Position = GetMontagePosition(Joined);
						const float ServerPosition = GetMontagePosition(ServerJoined->Get());
						ASSERT_THAT(AreEqual(1, Joined->GetMontageStarts().Num(), TEXT("the montage starts once on client 2")));
						ASSERT_THAT(IsTrue(Position >= 0.2f && Position <= ServerPosition + 0.01f,
							FString::Printf(TEXT("client 2's montage is at %.3f s, between 0.2 s and the server's %.3f s"), Position, ServerPosition)));
					});
		}

		void RunNetPredictionRejected()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));

			this->Network.ThenServer(
				[](FNetState& State)
				{
					UVA_ComboComponent* Combo = TGASNetCases::ServerCombo(State);
					Combo->StepTimingBurst = 0.f;
					Combo->StepTimingTolerance = 0.05f;
				});
			AwaitOwnerSpec(UVA_ComboAbility::StaticClass());
			this->Network.ThenClient(Client1, [this](FNetState&) { this->SendStepsEarly(); });
			StartOnOwner(Basic);
			PressAttackOnOwner();
			this->Network
				.UntilClient(TEXT("client 1's prediction is rejected"), Client1,
					[this](FNetState& State) { return !this->OwnerListener->RejectedStepIds.IsEmpty() && !this->OwnerCombo(State)->IsGraphRunning(); })
				.ThenServer(
					[this](FNetState&)
					{
						ASSERT_THAT(IsTrue(this->ServerListener->ServerRejectReasons.Contains(TimingReason),
							FString::Join(this->ServerListener->ServerRejectReasons, TEXT(", "))));
					});
		}

		void RunNetServerCommitFailureRejects()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			const int32 A = FindNode(*Basic, TEXT("A"));

			AwaitOwnerSpec(UVA_ComboTestAbility_ServerCommitFails::StaticClass());
			StartOnOwner(Basic);
			this->Network
				.UntilClient(TEXT("OnStepRejected on client 1"), Client1, [this](FNetState&) { return !this->OwnerListener->RejectedStepIds.IsEmpty(); })
				.ThenClient(Client1,
					[this, A](FNetState& State)
					{
						const TArray<UVA_ComboTestListener::FStartedStep>& Steps = this->OwnerListener->StartedSteps;
						ASSERT_THAT(IsTrue(Steps.Num() == 1 && Steps[0].Data.CurrentNodeIndex == A, TEXT("B never starts")));
						ASSERT_THAT(AreEqual(static_cast<int32>(Steps[0].Data.StepId), static_cast<int32>(this->OwnerListener->RejectedStepIds[0]),
							TEXT("the reject names A's step")));
						ASSERT_THAT(IsFalse(this->OwnerCombo(State)->IsGraphRunning(), TEXT("client 1's graph stops")));
					});
		}

		void RunAnyAbilityClass()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			const TArray<UAnimMontage*> Montages({LoadMontage(TEXT("AM_VA_Test_A")), LoadMontage(TEXT("AM_VA_Test_B")), LoadMontage(TEXT("AM_VA_Test_C"))});
			ASSERT_THAT(IsTrue(Basic && !Montages.Contains(nullptr)));

			this->Network.ThenClient(Client2,
				[this](FNetState& State)
				{
					UAnimInstance* AnimInstance = GetAnimInstance(GetOtherCharacter(State.World));
					ASSERT_THAT(IsNotNull(AnimInstance));
					this->ObserverListener->ListenMontages(*AnimInstance);
				});
			AwaitOwnerSpec(UVA_ComboTestPlainAbility::StaticClass());
			PlayBasicToC(Basic);
			ExpectServerSteps({FindNode(*Basic, TEXT("A")), FindNode(*Basic, TEXT("B")), FindNode(*Basic, TEXT("C"))});
			this->Network.UntilClient(TEXT("client 2's P1 plays each montage"), Client2,
				[this, Montages](FNetState&)
				{
					return Montages.FindByPredicate([this](const UAnimMontage* Montage) { return !this->ObserverListener->HasMontageStart(Montage); })
						== nullptr;
				});
		}

		void RunMissingValidationWarns()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));

			// The guard blocks the activation, and the blocked warning names the missing call
			this->TestRunner->AddExpectedMessagePlain(
				TEXT("does not call UVA_ComboAbilityLibrary::ValidateComboEvent"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			AwaitOwnerSpec(UVA_ComboTestPlainAbility_NoValidation::StaticClass());
			StartOnOwner(Basic);
			this->Network
				.UntilClient(TEXT("client 1's activation is rejected"), Client1, [this](FNetState&) { return !this->OwnerListener->RejectedStepIds.IsEmpty(); })
				.ThenServer(
					[this](FNetState& State)
					{
						ASSERT_THAT(IsTrue(this->ServerListener->StartedSteps.IsEmpty(), TEXT("the server does not accept the step")));
						ASSERT_THAT(IsFalse(TGASNetCases::ServerCombo(State)->GetActiveNodeGuid().IsValid(), TEXT("the authoritative node stays unset")));
					});
		}

		void RunDirectActivationBlocked()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));

			const bool bExpectWarning = !bBlockedWarningLogged;
			bBlockedWarningLogged = true;
			if (bExpectWarning)
			{
				this->TestRunner->AddExpectedMessagePlain(BlockedWarning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			}
			else
			{
				BlockedWarnings.Start();
			}

			TSharedRef<int32> NumServerActivations = MakeShared<int32>(0);
			TSharedRef<FGameplayAbilitySpecHandle> Handle = MakeShared<FGameplayAbilitySpecHandle>();
			this->Network.ThenServer(
				[this, NumServerActivations](FNetState& State)
				{
					GetAbilitySystem(GetServerCharacter(State, Client1))
						->AbilityActivatedCallbacks.AddWeakLambda(this->ServerListener.Get(), [NumServerActivations](UGameplayAbility* Ability)
							{ *NumServerActivations += Ability && Ability->IsA<UVA_ComboAbility>() ? 1 : 0; });
				});
			AwaitOwnerSpec(UVA_ComboAbility::StaticClass());
			this->Network
				.ThenClient(Client1,
					[Handle](FNetState& State)
					{
						UAbilitySystemComponent* AbilitySystem = GetAbilitySystem(GetLocalCharacter(State.World));
						*Handle = AbilitySystem->FindAbilitySpecFromClass(UVA_ComboAbility::StaticClass())->Handle;
						AbilitySystem->TryActivateAbility(*Handle);
					})
				.UntilClient(TEXT("ClientActivateAbilityFailed reaches client 1"), Client1,
					[Handle](FNetState& State) { return GetAbilitySystem(GetLocalCharacter(State.World))->GetActivationFailedCount(*Handle) > 0; })
				.ThenClient(Client1,
					[this, Handle](FNetState& State)
					{
						const FGameplayAbilitySpec* Spec = GetAbilitySystem(GetLocalCharacter(State.World))->FindAbilitySpecFromHandle(*Handle);
						ASSERT_THAT(IsTrue(Spec && !Spec->IsActive(), TEXT("no predicted instance stays active")));
					})
				.ThenServer(
					[this, NumServerActivations, bExpectWarning](FNetState&)
					{
						ASSERT_THAT(AreEqual(0, *NumServerActivations, TEXT("the server never activates the ability")));
						if (!bExpectWarning)
						{
							ASSERT_THAT(IsTrue(BlockedWarnings.GetLines().IsEmpty(), TEXT("an earlier run already logged the warning for the class")));
						}
					});

			// The guard is back in place for a legal run
			StartOnOwner(Basic);
			this->Network.UntilServer(TEXT("the server accepts A"),
				[this](FNetState&) { return !this->ServerListener->StartedSteps.IsEmpty() || !this->ServerListener->ServerRejectReasons.IsEmpty(); });
			ExpectServerSteps({FindNode(*Basic, TEXT("A"))});
		}

		// Timing of A.T0 when A's ability plays AM_VA_Test_B, which the node's Montage may leave empty
		void RunTimingFollowsServerMontage()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			UAnimMontage* MontageB = LoadMontage(TEXT("AM_VA_Test_B"));
			ASSERT_THAT(IsTrue(Basic && MontageB));

			this->Network.ThenServer(
				[](FNetState& State)
				{
					UVA_ComboComponent* Combo = TGASNetCases::ServerCombo(State);
					Combo->StepTimingBurst = 0.f;
					Combo->StepTimingTolerance = 0.05f;
				});
			AwaitOwnerSpec(UVA_ComboTestPlainAbility_PlaysB::StaticClass());
			this->Network.ThenClient(Client1, [this](FNetState&) { this->SendStepsEarly(); });
			StartOnOwner(Basic);
			this->Network
				.UntilServer(TEXT("the server plays AM_VA_Test_B for A"),
					[this, MontageB](FNetState& State)
					{
						const UAnimInstance* AnimInstance = GetAnimInstance(GetServerCharacter(State, Client1));
						return !this->ServerListener->StartedSteps.IsEmpty() && AnimInstance && AnimInstance->Montage_IsPlaying(MontageB);
					})
				.ThenServer(
					[this, Basic, MontageB](FNetState& State)
					{
						const UAnimInstance* AnimInstance = GetAnimInstance(GetServerCharacter(State, Client1));
						const float Rate = AnimInstance->Montage_GetPlayRate(MontageB) * MontageB->RateScale;
						ASSERT_THAT(IsNear(GetWindowStart(*MontageB) / Rate, static_cast<float>(GetRequiredTimeForB(State, Basic)), 1e-3f,
							TEXT("A.T0 requires AM_VA_Test_B's window start at the server's rate")));
					});
			PressAttackOnOwner();
			this->Network.UntilServer(TEXT("the early step is rejected"), [this](FNetState&) { return !this->ServerListener->ServerRejectReasons.IsEmpty(); })
				.ThenServer([this](FNetState&) { ASSERT_THAT(AreEqual(FString(TimingReason), this->ServerListener->ServerRejectReasons[0])); });
		}

		void RunTimingFollowsServerMontageFallback()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			const UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(Basic->GetNodeInfo(FindNode(*Basic, TEXT("A"))));
			ASSERT_THAT(IsTrue(InfoA && InfoA->Montage));
			const float Expected = GetWindowStart(*InfoA->Montage) / UVA_GraphAsset::GetNodePlayRate(*InfoA);

			AwaitOwnerSpec(UVA_ComboTestPlainAbility_NoMontage::StaticClass());
			StartOnOwner(Basic);
			this->Network
				.UntilServer(TEXT("the server accepts A"),
					[this](FNetState&) { return !this->ServerListener->StartedSteps.IsEmpty() || !this->ServerListener->ServerRejectReasons.IsEmpty(); })
				.ThenServer(
					[this, Basic, Expected](FNetState& State)
					{
						ASSERT_THAT(IsTrue(this->ServerListener->ServerRejectReasons.IsEmpty()));
						ASSERT_THAT(IsNear(Expected, static_cast<float>(GetRequiredTimeForB(State, Basic)), 1e-3f,
							TEXT("without a montage from the ability, A.T0 times the node's Montage")));
					});
		}

		void RunTimingSectionStart()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			UAnimMontage* Sections = LoadMontage(TEXT("AM_VA_Test_Sections"));
			ASSERT_THAT(IsTrue(Basic && Sections));

			this->Network.ThenServer([](FNetState& State) { TGASNetCases::ServerCombo(State)->StepTimingBurst = 0.f; });
			AwaitOwnerSpec(UVA_ComboTestAbility_SectionS2::StaticClass());
			StartOnOwner(Basic);

			// The press waits for the window in S2 and sends B at its opening
			PressAttackOnOwner();
			this->Network
				.UntilServer(TEXT("the server plays AM_VA_Test_Sections for A"),
					[this, Sections](FNetState& State)
					{
						const UAnimInstance* AnimInstance = GetAnimInstance(GetServerCharacter(State, Client1));
						return !this->ServerListener->StartedSteps.IsEmpty() && AnimInstance && AnimInstance->Montage_IsPlaying(Sections);
					})
				.ThenServer(
					[this, Basic, Sections](FNetState& State)
					{
						const UAnimInstance* AnimInstance = GetAnimInstance(GetServerCharacter(State, Client1));
						const float Rate = AnimInstance->Montage_GetPlayRate(Sections) * Sections->RateScale;
						const float Frame = State.World->GetDeltaSeconds();
						ASSERT_THAT(IsNear(0.4f / Rate, static_cast<float>(GetRequiredTimeForB(State, Basic)), Frame + 1e-3f,
							TEXT("the next window step requires 0.4 s from S2's start")));
					})
				.UntilServer(TEXT("the server accepts B"),
					[this](FNetState&) { return this->ServerListener->StartedSteps.Num() >= 2 || !this->ServerListener->ServerRejectReasons.IsEmpty(); });
			ExpectServerSteps({FindNode(*Basic, TEXT("A")), FindNode(*Basic, TEXT("B"))});
		}

		void RunNetPlayerStateASC()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			UAnimMontage* MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
			ASSERT_THAT(IsTrue(Basic && MontageA));
			TSharedRef<int32> BoundAtFirstStep = MakeShared<int32>(INDEX_NONE);

			this->Network
				.ThenServer(
					[this](FNetState& State)
					{
						const AVA_ComboTestCharacter* P1 = GetServerCharacter(State, Client1);
						const AVA_ComboTestPlayerStateGAS* PlayerState = P1->GetPlayerState<AVA_ComboTestPlayerStateGAS>();
						ASSERT_THAT(IsTrue(PlayerState && GetAbilityExecutor(*P1)->GetAbilitySystemComponent() == PlayerState->GetAbilitySystem(),
							TEXT("the server's executor is bound to P1's player state ASC after possession")));
					})
				.ThenClient(Client1,
					[this, BoundAtFirstStep](FNetState& State)
					{
						AVA_ComboTestCharacter* P1 = GetLocalCharacter(State.World);
						P1->GetComboComponent()->OnStepStarted.AddWeakLambda(this->OwnerListener.Get(),
							[P1, BoundAtFirstStep](const UVA_ComboComponent&, const FVA_ComboStep&)
							{
								if (*BoundAtFirstStep == INDEX_NONE)
								{
									const AVA_ComboTestPlayerStateGAS* PlayerState = P1->GetPlayerState<AVA_ComboTestPlayerStateGAS>();
									*BoundAtFirstStep = PlayerState && GetAbilityExecutor(*P1)->GetAbilitySystemComponent() == PlayerState->GetAbilitySystem();
								}
							});
					})
				.ThenClient(Client2,
					[this](FNetState& State)
					{
						UAnimInstance* AnimInstance = GetAnimInstance(GetOtherCharacter(State.World));
						ASSERT_THAT(IsNotNull(AnimInstance));
						this->ObserverListener->ListenMontages(*AnimInstance);
					});
			AwaitOwnerSpec(UVA_ComboAbility::StaticClass());
			PlayBasicToC(Basic);

			// A Server_ExecuteStep to the bound server executor would raise OnServerStepRejected
			ExpectServerSteps({FindNode(*Basic, TEXT("A")), FindNode(*Basic, TEXT("B")), FindNode(*Basic, TEXT("C"))});
			this->Network
				.ThenClient(Client1,
					[this, BoundAtFirstStep](FNetState&) { ASSERT_THAT(AreEqual(1, *BoundAtFirstStep, TEXT("client 1 binds by its first OnGraphStarted"))); })
				.UntilClient(TEXT("client 2's P1 plays AM_VA_Test_A"), Client2,
					[this, MontageA](FNetState&) { return this->ObserverListener->HasMontageStart(MontageA); })
				.ThenClient(Client2,
					[this](FNetState& State)
					{
						const FVA_ComboPlaybackRep* PlaybackRep = GetPlaybackRep(*this->ObserverCombo(State));
						ASSERT_THAT(IsTrue(PlaybackRep && !PlaybackRep->Montage, TEXT("the montage comes from GAS montage replication, not PlaybackRep")));
					})
				.UntilClient(TEXT("client 1's run ends"), Client1, [this](FNetState&) { return this->OwnerListener->NumFinished > 0; })
				.UntilServer(TEXT("the server's C ability ends"),
					[](FNetState& State)
					{
						const UAbilitySystemComponent* AbilitySystem = GetAbilitySystem(GetServerCharacter(State, Client1));
						return AbilitySystem
							&& !AbilitySystem->GetActivatableAbilities().ContainsByPredicate([](const FGameplayAbilitySpec& Spec) { return Spec.IsActive(); });
					});
		}
	};

	// A standalone PIE session of the GAS pawn with one local player
	TEST_CLASS_WITH_FLAGS(PIEInput, "VA.ComboSequencer.GAS", ComboTestFlags)
	{
		TStrongObjectPtr<UVA_ComboTestListener> Listener;
		TUniquePtr<FComboInputActions> InputActions;
		TArray<FGameplayAbilitySpecHandle> Activated;

		BEFORE_EACH()
		{
			Listener.Reset(NewObject<UVA_ComboTestListener>());
			StartStandalonePIE(TestCommandBuilder, AVA_ComboTestGameModeGAS::StaticClass());
		}

		TEST_METHOD(SingleCancelPerInterrupt)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));

			TestCommandBuilder
				.Do(
					[this]()
					{
						AVA_ComboTestCharacterGAS* Pawn = Cast<AVA_ComboTestCharacterGAS>(GetLocalCharacter(GetPIEWorld()));
						ASSERT_THAT(IsNotNull(Pawn));
						Listener->Listen(*Pawn->GetComboComponent());
						Pawn->GetAbilitySystem()->AbilityActivatedCallbacks.AddWeakLambda(
							Listener.Get(), [this](UGameplayAbility* Ability) { Activated.Add(Ability->GetCurrentAbilitySpecHandle()); });

						// The activation press, then a press that waits for A's window
						InputActions = MakeUnique<FComboInputActions>(Pawn);
						InputActions->PressAttack();
					})
				.Until(TEXT("A starts"), [this]() { return !Listener->StartedSteps.IsEmpty(); })
				.Then([this]() { InputActions->PressAttack(); })
				.Until(TEXT("the window interrupt runs B"), [this]() { return Listener->StartedSteps.Num() >= 2; })
				.Then(
					[this, Basic]()
					{
						ASSERT_THAT(AreEqual(FindNode(*Basic, TEXT("B")), static_cast<int32>(Listener->StartedSteps[1].Data.CurrentNodeIndex)));
						ASSERT_THAT(IsFalse(Activated.IsEmpty()));
						const AVA_ComboTestCharacterGAS* Pawn = Cast<AVA_ComboTestCharacterGAS>(GetLocalCharacter(GetPIEWorld()));
						ASSERT_THAT(AreEqual(1, Pawn->GetAbilitySystem()->GetCancelCount(Activated[0]), TEXT("one cancel call for A's activation")));
					});
		}
	};

	template <typename Derived, typename AsserterType> using TGenericCases = TGASNetCases<Derived, AsserterType, false, AVA_ComboTestGameModeGAS>;
	template <typename Derived, typename AsserterType> using TIrisCases = TGASNetCases<Derived, AsserterType, true, AVA_ComboTestGameModeGAS>;
	template <typename Derived, typename AsserterType> using TGenericPlayerStateCases = TGASNetCases<Derived, AsserterType, false, AVA_ComboTestGameModePSGAS>;
	template <typename Derived, typename AsserterType> using TIrisPlayerStateCases = TGASNetCases<Derived, AsserterType, true, AVA_ComboTestGameModePSGAS>;

	// clang-format off: it reads a class body that starts with TEST_METHOD as a braced initializer
	TEST_CLASS_WITH_BASE_AND_FLAGS(PIEGeneric, "VA.ComboSequencer.GAS", TGenericCases, ComboTestFlags)
	{
		TEST_METHOD(NetOwnerStep) { RunNetOwnerStep(); }
		TEST_METHOD(NetPredictionRejected) { RunNetPredictionRejected(); }
		TEST_METHOD(NetServerCommitFailureRejects) { RunNetServerCommitFailureRejects(); }
		TEST_METHOD(AnyAbilityClass) { RunAnyAbilityClass(); }
		TEST_METHOD(MissingValidationWarns) { RunMissingValidationWarns(); }
		TEST_METHOD(DirectActivationBlocked) { RunDirectActivationBlocked(); }
		TEST_METHOD(ConditionGraceWindowASC) { RunConditionGraceWindowASC(); }
		TEST_METHOD(TimingFollowsServerMontage) { RunTimingFollowsServerMontage(); }
		TEST_METHOD(TimingFollowsServerMontageNodeEmpty) { RunTimingFollowsServerMontage(); }
		TEST_METHOD(TimingFollowsServerMontageFallback) { RunTimingFollowsServerMontageFallback(); }
		TEST_METHOD(TimingSectionStart) { RunTimingSectionStart(); }
		TEST_METHOD(ChargedNodeAbility) { RunChargedNodeAbility(); }
		TEST_METHOD(ChargeRejectRollsBack) { RunChargeRejectRollsBack(); }
		TEST_METHOD(ChargingEffect) { RunChargingEffect(); }
		TEST_METHOD(EventFromServerASC) { RunEventFromServerASC(); }
		TEST_METHOD(EventOnlyOnClientASC) { RunEventOnlyOnClientASC(); }
		TEST_METHOD(PredictedEffectApplied) { RunPredictedEffectApplied(); }
		TEST_METHOD(PredictedEffectRolledBack) { RunPredictedEffectRolledBack(); }
		TEST_METHOD(NetLinkStep) { RunNetLinkStep(); }
		TEST_METHOD(LateJoinPosition) { RunLateJoinPosition(); }
	};

	TEST_CLASS_WITH_BASE_AND_FLAGS(PIEIris, "VA.ComboSequencer.GAS", TIrisCases, ComboTestFlags)
	{
		TEST_METHOD(NetOwnerStep) { RunNetOwnerStep(); }
		TEST_METHOD(NetPredictionRejected) { RunNetPredictionRejected(); }
		TEST_METHOD(NetServerCommitFailureRejects) { RunNetServerCommitFailureRejects(); }
		TEST_METHOD(AnyAbilityClass) { RunAnyAbilityClass(); }
		TEST_METHOD(DirectActivationBlocked) { RunDirectActivationBlocked(); }
		TEST_METHOD(ConditionGraceWindowASC) { RunConditionGraceWindowASC(); }
		TEST_METHOD(ChargedNodeAbility) { RunChargedNodeAbility(); }
		TEST_METHOD(ChargeRejectRollsBack) { RunChargeRejectRollsBack(); }
		TEST_METHOD(ChargingEffect) { RunChargingEffect(); }
		TEST_METHOD(EventFromServerASC) { RunEventFromServerASC(); }
		TEST_METHOD(EventOnlyOnClientASC) { RunEventOnlyOnClientASC(); }
		TEST_METHOD(PredictedEffectApplied) { RunPredictedEffectApplied(); }
		TEST_METHOD(PredictedEffectRolledBack) { RunPredictedEffectRolledBack(); }
		TEST_METHOD(NetLinkStep) { RunNetLinkStep(); }
		TEST_METHOD(LateJoinPosition) { RunLateJoinPosition(); }
	};

	TEST_CLASS_WITH_BASE_AND_FLAGS(PIEGenericPlayerState, "VA.ComboSequencer.GAS", TGenericPlayerStateCases, ComboTestFlags)
	{
		TEST_METHOD(NetPlayerStateASC) { RunNetPlayerStateASC(); }
	};

	TEST_CLASS_WITH_BASE_AND_FLAGS(PIEIrisPlayerState, "VA.ComboSequencer.GAS", TIrisPlayerStateCases, ComboTestFlags)
	{
		TEST_METHOD(NetPlayerStateASC) { RunNetPlayerStateASC(); }
	};

	// Network cost of the step protocol on GAS pawns, whose nodes run as abilities. RunComboTests.ps1 -Suite Stress runs it. The prefix
	// VA.ComboStress keeps it out of the Gauntlet editor session. CQTest registers a test under its class name alone, so the names differ from
	// the core plugin's NetGeneric and NetIris.
	TEST_CLASS_WITH_BASE_AND_FLAGS(GASNetGeneric, "VA.ComboStress", TGenericCases, ComboTestFlags)
	{
		TEST_METHOD(NetCost) { RunNetCost(); }
	};

	TEST_CLASS_WITH_BASE_AND_FLAGS(GASNetIris, "VA.ComboStress", TIrisCases, ComboTestFlags)
	{
		TEST_METHOD(NetCost) { RunNetCost(); }
	};
// clang-format on
} // namespace VA_ComboGASNetTests

#endif
