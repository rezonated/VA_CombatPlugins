// Copyright (c) 2026 Vanan Andreas.

#include "ActorComponents/VA_ComboComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "CQTest.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "InputAction.h"
#include "Net/UnrealNetwork.h"
#include "Net/VA_ComboStep.h"
#include "VA_ComboSequencerTags.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestGameMode.h"
#include "VA_ComboTestNetwork.h"
#include "VA_ComboTestPayload.h"
#include "VA_ComboTestWorld.h"

#if ENABLE_PIE_NETWORK_TEST

namespace VA_ComboNetTests
{
	using namespace VA_ComboTests;

	constexpr EAutomationTestFlags ComboTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
	const TCHAR* TimingReason = TEXT("earlier than the timing budget allows");
	const TCHAR* PriorityReason = TEXT("an earlier rule with the same trigger passes");
	const TCHAR* HoldReason = TEXT("held shorter than the timing budget allows");
	const TCHAR* EventReason = TEXT("event not seen on the server");

	UAnimInstance* GetAnimInstance(const AVA_ComboTestCharacter* Character)
	{
		const USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
		return Mesh ? Mesh->GetAnimInstance() : nullptr;
	}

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

	// The section 7 cases, shared by the Generic and Iris classes
	template <typename Derived, typename AsserterType, bool bIris> struct TNetCases : public TComboNetTest<Derived, AsserterType, bIris, AVA_ComboTestGameMode>
	{
		TUniquePtr<FComboInputActions> OwnerInput;

		// Lines Iris logs for structs without a NetSerializer, captured from before the session starts
		FLogLineCapture DescriptorWarnings{TEXT("Generating descriptor for struct")};

		virtual void PrepareSession(const FString& CaseName) override { DescriptorWarnings.Start(); }
		// Undoes GuardBasic's edit of CG_VA_Basic
		TFunction<void()> RestoreGraph;

		virtual void RestoreSession() override
		{
			DescriptorWarnings.Stop();
			if (RestoreGraph)
			{
				RestoreGraph();
				RestoreGraph = nullptr;
			}
		}

		// Client 1 starts Graph and gets an input helper for its pawn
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

		// Waits until the server accepts a step, and fails on a reject
		void AwaitServerStep()
		{
			this->Network
				.UntilServer(TEXT("OnStepStarted on the server"),
					[this](FNetState&) { return !this->ServerListener->StartedSteps.IsEmpty() || !this->ServerListener->ServerRejectReasons.IsEmpty(); })
				.ThenServer(
					[this](FNetState&)
					{
						ASSERT_THAT(
							IsTrue(this->ServerListener->ServerRejectReasons.IsEmpty(), FString::Join(this->ServerListener->ServerRejectReasons, TEXT(", "))));
					});
		}

		void RunOwnerStepAccepted()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			const int32 A = FindNode(*Basic, TEXT("A"));

			StartOnOwner(Basic);
			AwaitServerStep();
			this->Network.ThenServer(
				[this, Basic, A](FNetState& State)
				{
					ASSERT_THAT(AreEqual(A, static_cast<int32>(this->ServerListener->StartedSteps[0].Data.CurrentNodeIndex), TEXT("the step is A")));
					ASSERT_THAT(IsTrue(this->ServerCombo(State)->GetActiveNodeGuid() == Basic->GetNodeGuid(A), TEXT("the authoritative node is A")));
				});
		}

		void RunSimProxyPlays()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			UAnimMontage* MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
			ASSERT_THAT(IsTrue(Basic && MontageA));

			StartOnOwner(Basic);
			this->Network.UntilClient(TEXT("client 2's P1 plays AM_VA_Test_A"), Client2,
				[MontageA](FNetState& State)
				{
					const AVA_ComboTestCharacter* P1 = GetOtherCharacter(State.World);
					const FVA_ComboPlaybackRep* PlaybackRep = P1 ? GetPlaybackRep(*P1->GetComboComponent()) : nullptr;
					const UAnimInstance* AnimInstance = GetAnimInstance(P1);
					return PlaybackRep && PlaybackRep->Montage == MontageA && AnimInstance && AnimInstance->Montage_IsPlaying(MontageA);
				});
		}

		void RunEarlyStepRejected()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));

			this->Network
				.ThenServer(
					[](FNetState& State)
					{
						UVA_ComboComponent* Combo = TNetCases::ServerCombo(State);
						Combo->StepTimingBurst = 0.f;
						Combo->StepTimingTolerance = 0.05f;
					})
				.ThenClient(Client1, [this](FNetState&) { this->SendStepsEarly(); });
			StartOnOwner(Basic);
			PressAttackOnOwner();
			this->Network.UntilServer(TEXT("OnServerStepRejected"), [this](FNetState&) { return !this->ServerListener->ServerRejectReasons.IsEmpty(); })
				.ThenServer([this](FNetState&) { ASSERT_THAT(AreEqual(FString(TimingReason), this->ServerListener->ServerRejectReasons[0])); })
				.UntilClient(TEXT("OnStepRejected on client 1"), Client1, [this](FNetState&) { return !this->OwnerListener->RejectedStepIds.IsEmpty(); })
				.ThenClient(
					Client1, [this](FNetState& State) { ASSERT_THAT(IsFalse(this->OwnerCombo(State)->IsGraphRunning(), TEXT("client 1's graph stops"))); });
		}

		void RunHonestBurstAccepted()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			const TArray<int32> Expected({FindNode(*Basic, TEXT("A")), FindNode(*Basic, TEXT("B")), FindNode(*Basic, TEXT("C"))});
			const int32 B = Expected[1];
			TSharedRef<bool> bDropped = MakeShared<bool>(false);

			this->Network.ThenClient(Client1,
				[this, B, bDropped](FNetState& State)
				{
					TWeakObjectPtr<UNetDriver> NetDriver = State.World->GetNetDriver();
					SetPacketSimulation(NetDriver.Get(), 150, 0);

					// The packet that carries B's step is lost, so B is resent and arrives close to C
					this->OwnerCombo(State)->OnStepStarted.AddWeakLambda(this->OwnerListener.Get(),
						[NetDriver, B, bDropped](const UVA_ComboComponent&, const FVA_ComboStep& Step)
						{
							if (Step.Data.CurrentNodeIndex == B && !*bDropped)
							{
								SetPacketSimulation(NetDriver.Get(), 150, 100);
								*bDropped = true;
							}
						});
				});
			StartOnOwner(Basic);

			// Each press waits for the window and interrupts at its opening
			PressAttackOnOwner();
			this->Network.UntilClient(TEXT("B starts on client 1"), Client1, [this](FNetState&) { return this->OwnerListener->StartedSteps.Num() >= 2; })
				.ThenClient(Client1,
					[this](FNetState& State)
					{
						SetPacketSimulation(State.World->GetNetDriver(), 150, 0);
						OwnerInput->PressAttack();
					})
				.UntilServer(
					TEXT("the server accepts A, B and C"),
					[this](FNetState&) { return this->ServerListener->StartedSteps.Num() >= 3 || !this->ServerListener->ServerRejectReasons.IsEmpty(); },
					FTimespan::FromSeconds(15.0))
				.ThenServer(
					[this, Expected, bDropped](FNetState&)
					{
						ASSERT_THAT(IsTrue(*bDropped, TEXT("the packet with B's step was dropped")));
						ASSERT_THAT(
							IsTrue(this->ServerListener->ServerRejectReasons.IsEmpty(), FString::Join(this->ServerListener->ServerRejectReasons, TEXT(", "))));
						TArray<int32> Accepted;
						for (const UVA_ComboTestListener::FStartedStep& Step : this->ServerListener->StartedSteps)
						{
							Accepted.Add(Step.Data.CurrentNodeIndex);
						}
						ASSERT_THAT(IsTrue(Accepted == Expected, TEXT("A, B and C are accepted")));
					})
				.ThenClient(Client1, [this](FNetState&) { ASSERT_THAT(IsTrue(this->OwnerListener->RejectedStepIds.IsEmpty(), TEXT("no rejection"))); });
		}

		// CG_VA_Basic where A's rule starts B at S2 of AM_VA_Test_Sections with a 0.05 s blend-in, and B's rule waits for B's end. From S2, B
		// plays 1 s less than from its start. The asset is shared by every role and restored at teardown.
		UVA_GraphAsset* SectionBasic(UAnimMontage*& OutSections)
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			OutSections = LoadMontage(TEXT("AM_VA_Test_Sections"));
			UVA_GraphNodeInfo* InfoA = Basic ? Cast<UVA_GraphNodeInfo>(Basic->GetNodeInfo(FindNode(*Basic, TEXT("A")))) : nullptr;
			UVA_GraphNodeInfo* InfoB = Basic ? Cast<UVA_GraphNodeInfo>(Basic->GetNodeInfo(FindNode(*Basic, TEXT("B")))) : nullptr;
			if (!OutSections || !InfoA || !InfoB || InfoA->Transitions.IsEmpty() || InfoB->Transitions.IsEmpty())
			{
				return nullptr;
			}

			RestoreGraph = [WeakGraph = TWeakObjectPtr<UVA_GraphAsset>(Basic), WeakA = TWeakObjectPtr<UVA_GraphNodeInfo>(InfoA),
							   WeakB = TWeakObjectPtr<UVA_GraphNodeInfo>(InfoB), RulesA = InfoA->Transitions, RulesB = InfoB->Transitions,
							   MontageB = TWeakObjectPtr<UAnimMontage>(InfoB->Montage.Get()), SpeedB = InfoB->Speed]()
			{
				UVA_GraphAsset* RestoredGraph = WeakGraph.Get();
				UVA_GraphNodeInfo* RestoredA = WeakA.Get();
				UVA_GraphNodeInfo* RestoredB = WeakB.Get();
				if (RestoredGraph && RestoredA && RestoredB)
				{
					RestoredA->Transitions = RulesA;
					RestoredB->Transitions = RulesB;
					RestoredB->Montage = MontageB.Get();
					RestoredB->Speed = SpeedB;
					RestoredGraph->RebuildLookups();
				}
			};

			FVA_NodeTransitionRule& Entry = InfoA->Transitions[0];
			Entry.StartSection = TEXT("S2");
			Entry.bOverrideBlendIn = true;
			Entry.BlendInTime = 0.05f;
			InfoB->Montage = OutSections;
			InfoB->Speed = 1.f;
			InfoB->Transitions[0].bTransitionInterrupts = false;
			Basic->RebuildLookups();
			return Basic;
		}

		// The server times B's rule from S2, so the step at B's end passes with no timing credit to spare. Client 1, the server and client 2's
		// proxy play B from S2 with the rule's blend-in, and client 1's A blends out over the same time.
		void RunSectionEntryHonest()
		{
			UAnimMontage* Sections = nullptr;
			UVA_GraphAsset* Basic = SectionBasic(Sections);
			UAnimMontage* MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
			ASSERT_THAT(IsTrue(Basic && MontageA));
			const TArray<int32> Expected({FindNode(*Basic, TEXT("A")), FindNode(*Basic, TEXT("B")), FindNode(*Basic, TEXT("C"))});
			const int32 B = Expected[1];

			// Client 1's anim instance in the frame B starts: B's position and blend-in time, then A's blend-out time
			TSharedRef<FVector3f> OwnerEntry = MakeShared<FVector3f>(-1.f, -1.f, -1.f);
			this->Network
				.ThenServer(
					[](FNetState& State)
					{
						UVA_ComboComponent* Combo = TNetCases::ServerCombo(State);
						Combo->StepTimingBurst = 0.f;
						Combo->StepTimingTolerance = 0.1f;
					})
				.ThenClient(Client1,
					[this, B, Sections, MontageA, OwnerEntry](FNetState& State)
					{
						this->OwnerCombo(State)->OnStepStarted.AddWeakLambda(this->OwnerListener.Get(),
							[B, Sections, MontageA, OwnerEntry](const UVA_ComboComponent& Combo, const FVA_ComboStep& Step)
							{
								const UAnimInstance* AnimInstance = GetAnimInstance(Cast<AVA_ComboTestCharacter>(Combo.GetOwner()));
								const FAnimMontageInstance* Leaving = AnimInstance ? AnimInstance->GetInstanceForMontage(MontageA) : nullptr;
								if (Step.Data.CurrentNodeIndex == B && Leaving)
								{
									*OwnerEntry = FVector3f(
										AnimInstance->Montage_GetPosition(Sections), AnimInstance->Montage_GetBlendTime(Sections), Leaving->GetBlendTime());
								}
							});
					});
			StartOnOwner(Basic);

			// The first press leaves A as its window opens, the second waits for B's end
			PressAttackOnOwner();
			this->Network.UntilClient(TEXT("B starts on client 1"), Client1, [this](FNetState&) { return this->OwnerListener->StartedSteps.Num() >= 2; })
				.ThenClient(Client1, [this](FNetState&) { OwnerInput->PressAttack(); })
				.UntilServer(TEXT("the server plays B"),
					[Sections](FNetState& State)
					{
						const UAnimInstance* AnimInstance = GetAnimInstance(GetServerCharacter(State, Client1));
						return AnimInstance && AnimInstance->Montage_IsPlaying(Sections);
					})
				.ThenServer(
					[this, Sections](FNetState& State)
					{
						const UAnimInstance* AnimInstance = GetAnimInstance(GetServerCharacter(State, Client1));
						const FVA_ComboPlaybackRep* PlaybackRep = GetPlaybackRep(*this->ServerCombo(State));
						ASSERT_THAT(IsTrue(AnimInstance->Montage_GetPosition(Sections) >= 1.f, TEXT("the server plays B from S2")));
						ASSERT_THAT(IsTrue(PlaybackRep && PlaybackRep->StartPosition == 1.f && PlaybackRep->BlendInTime == 0.05f,
							TEXT("the playback state carries S2 and the blend-in")));
					})
				.UntilClient(TEXT("client 2's P1 plays B"), Client2,
					[Sections](FNetState& State)
					{
						const UAnimInstance* AnimInstance = GetAnimInstance(GetOtherCharacter(State.World));
						return AnimInstance && AnimInstance->Montage_IsPlaying(Sections);
					})
				.ThenClient(Client2,
					[this, Sections](FNetState& State)
					{
						const UAnimInstance* AnimInstance = GetAnimInstance(GetOtherCharacter(State.World));
						ASSERT_THAT(IsTrue(AnimInstance->Montage_GetPosition(Sections) >= 1.f, TEXT("client 2's proxy plays B from S2")));
						ASSERT_THAT(IsNear(0.05f, AnimInstance->Montage_GetBlendTime(Sections), 1e-4f, TEXT("with the rule's blend-in")));
					})
				.UntilServer(
					TEXT("the server accepts A, B and C"),
					[this](FNetState&) { return this->ServerListener->StartedSteps.Num() >= 3 || !this->ServerListener->ServerRejectReasons.IsEmpty(); },
					FTimespan::FromSeconds(10.0))
				.ThenServer(
					[this, Expected](FNetState&)
					{
						ASSERT_THAT(
							IsTrue(this->ServerListener->ServerRejectReasons.IsEmpty(), FString::Join(this->ServerListener->ServerRejectReasons, TEXT(", "))));
						TArray<int32> Accepted;
						for (const UVA_ComboTestListener::FStartedStep& Step : this->ServerListener->StartedSteps)
						{
							Accepted.Add(Step.Data.CurrentNodeIndex);
						}
						ASSERT_THAT(IsTrue(Accepted == Expected, TEXT("A, B and C are accepted")));
					})
				.ThenClient(Client1,
					[this, OwnerEntry](FNetState&)
					{
						ASSERT_THAT(IsNear(1.f, OwnerEntry->X, 1e-4f, TEXT("client 1 plays B from S2")));
						ASSERT_THAT(IsNear(0.05f, OwnerEntry->Y, 1e-4f, TEXT("B blends in over the rule's time")));
						ASSERT_THAT(IsNear(0.05f, OwnerEntry->Z, 1e-4f, TEXT("A blends out over the same time")));
					});
		}

		// A step sent early in B is rejected, and the server's required time is B's end from S2
		void RunSectionEntryEarlyRejected()
		{
			UAnimMontage* Sections = nullptr;
			UVA_GraphAsset* Basic = SectionBasic(Sections);
			ASSERT_THAT(IsNotNull(Basic));
			const double FromS2 = UVA_GraphAsset::GetBlendOutStartTime(Sections, 1.f, 1.f);

			this->Network.ThenServer(
				[](FNetState& State)
				{
					UVA_ComboComponent* Combo = TNetCases::ServerCombo(State);
					Combo->StepTimingBurst = 0.f;
					Combo->StepTimingTolerance = 0.1f;
				});
			StartOnOwner(Basic);
			PressAttackOnOwner();
			this->Network.UntilClient(TEXT("B starts on client 1"), Client1, [this](FNetState&) { return this->OwnerListener->StartedSteps.Num() >= 2; })
				.ThenClient(Client1,
					[this](FNetState&)
					{
						this->SendStepsEarly();
						OwnerInput->PressAttack();
					})
				.UntilServer(TEXT("OnServerStepRejected"), [this](FNetState&) { return !this->ServerListener->ServerRejectReasons.IsEmpty(); })
				.ThenServer(
					[this, FromS2](FNetState& State)
					{
						ASSERT_THAT(AreEqual(FString(TimingReason), this->ServerListener->ServerRejectReasons[0]));
						ASSERT_THAT(AreEqual(2, this->ServerListener->StartedSteps.Num(), TEXT("A and B were accepted")));
						FVA_ComboDebugState Debug;
						this->ServerCombo(State)->GetDebugState(Debug);
						ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(Debug.LastRequiredTime, FromS2, 0.001),
							FString::Printf(TEXT("the server required %.3f s, B's end from S2 is %.3f s"), Debug.LastRequiredTime, FromS2)));
					});
		}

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

		void RunRulePriorityRejected()
		{
			UVA_GraphAsset* Basic = GuardBasic();
			ASSERT_THAT(IsNotNull(Basic));

			// Only the server's P1 has the tag, so client 1 takes the else rule, which the guarded rule outranks on the server
			this->Network.ThenServer([](FNetState& State) { TNetCases::ServerCombo(State)->AddLooseTag(VA_ComboSequencerTestTags::State_Allowed); });
			StartOnOwner(Basic);
			PressAttackOnOwner();
			this->Network.UntilServer(TEXT("OnServerStepRejected"), [this](FNetState&) { return !this->ServerListener->ServerRejectReasons.IsEmpty(); })
				.ThenServer(
					[this](FNetState&)
					{
						ASSERT_THAT(AreEqual(FString(PriorityReason), this->ServerListener->ServerRejectReasons[0]));
						ASSERT_THAT(AreEqual(1, this->ServerListener->StartedSteps.Num(), TEXT("the server accepted only A")));
					})
				.UntilClient(TEXT("OnStepRejected on client 1"), Client1, [this](FNetState&) { return !this->OwnerListener->RejectedStepIds.IsEmpty(); })
				.ThenClient(
					Client1, [this](FNetState& State) { ASSERT_THAT(IsFalse(this->OwnerCombo(State)->IsGraphRunning(), TEXT("client 1's graph stops"))); });
		}

		void RunRulePriorityHonest()
		{
			UVA_GraphAsset* Basic = GuardBasic();
			ASSERT_THAT(IsNotNull(Basic));
			const int32 B = FindNode(*Basic, TEXT("B"));
			const int32 C = FindNode(*Basic, TEXT("C"));

			// The second run starts as soon as the first ends, which the timing check would charge
			this->Network.ThenServer([](FNetState& State) { TNetCases::ServerCombo(State)->bValidateStepTiming = false; });

			// Without the tag on either copy of P1 the press takes B
			StartOnOwner(Basic);
			PressAttackOnOwner();
			this->Network
				.UntilServer(TEXT("the server accepts A and B"),
					[this](FNetState&) { return this->ServerListener->StartedSteps.Num() >= 2 || !this->ServerListener->ServerRejectReasons.IsEmpty(); })
				.ThenServer(
					[this, B](FNetState&)
					{
						ASSERT_THAT(
							IsTrue(this->ServerListener->ServerRejectReasons.IsEmpty(), FString::Join(this->ServerListener->ServerRejectReasons, TEXT(", "))));
						ASSERT_THAT(AreEqual(B, static_cast<int32>(this->ServerListener->StartedSteps[1].Data.CurrentNodeIndex)));
					})
				.UntilClient(
					TEXT("client 1's first run ends"), Client1, [this](FNetState& State) { return !this->OwnerCombo(State)->IsGraphRunning(); },
					FTimespan::FromSeconds(5.0));

			// With the tag on both copies it takes C
			this->Network.ThenServer([](FNetState& State) { TNetCases::ServerCombo(State)->AddLooseTag(VA_ComboSequencerTestTags::State_Allowed); })
				.ThenClient(Client1, [this](FNetState& State) { this->OwnerCombo(State)->AddLooseTag(VA_ComboSequencerTestTags::State_Allowed); });
			StartOnOwner(Basic);
			PressAttackOnOwner();
			this->Network
				.UntilServer(TEXT("the server accepts A and C"),
					[this](FNetState&) { return this->ServerListener->StartedSteps.Num() >= 4 || !this->ServerListener->ServerRejectReasons.IsEmpty(); })
				.ThenServer(
					[this, C](FNetState&)
					{
						ASSERT_THAT(
							IsTrue(this->ServerListener->ServerRejectReasons.IsEmpty(), FString::Join(this->ServerListener->ServerRejectReasons, TEXT(", "))));
						ASSERT_THAT(AreEqual(C, static_cast<int32>(this->ServerListener->StartedSteps[3].Data.CurrentNodeIndex)));
					});
		}

		// CG_VA_Basic with a copy of A's press rule ahead of it that requires movement input away from the camera and goes to C. The step carries
		// the direction client 1 saw, so the server checks rule priority against it: C with the input held, B without it.
		void RunDirectionCarried()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));
			const int32 A = FindNode(*Basic, TEXT("A"));
			const int32 B = FindNode(*Basic, TEXT("B"));
			const int32 C = FindNode(*Basic, TEXT("C"));
			FVA_NodeTransitionRule BackRule = CastChecked<UVA_GraphNodeInfo>(Basic->GetNodeInfo(A))->Transitions[0];
			BackRule.Direction = EVA_ComboInputDirection::Back;
			RestoreGraph = InsertRule(*Basic, A, BackRule, C);

			// The second run starts as soon as the first ends, which the timing check would charge
			this->Network.ThenServer([](FNetState& State) { TNetCases::ServerCombo(State)->bValidateStepTiming = false; });

			// Client 1 adds movement input away from its camera each frame from the press until C starts
			const auto MoveBack = [](FNetState& State)
			{
				AVA_ComboTestCharacter* Character = GetLocalCharacter(State.World);
				const FRotator CameraYaw(0.0, Character->GetControlRotation().Yaw, 0.0);
				Character->AddMovementInput(-CameraYaw.Vector());
			};
			StartOnOwner(Basic);
			this->Network
				.ThenClient(Client1,
					[this, MoveBack](FNetState& State)
					{
						MoveBack(State);
						OwnerInput->PressAttack();
					})
				.UntilClient(TEXT("C starts on client 1"), Client1,
					[this, MoveBack](FNetState& State)
					{
						MoveBack(State);
						return this->OwnerListener->StartedSteps.Num() >= 2;
					})
				.UntilServer(TEXT("the server accepts A and C"),
					[this](FNetState&) { return this->ServerListener->StartedSteps.Num() >= 2 || !this->ServerListener->ServerRejectReasons.IsEmpty(); })
				.ThenServer(
					[this, C](FNetState&)
					{
						ASSERT_THAT(
							IsTrue(this->ServerListener->ServerRejectReasons.IsEmpty(), FString::Join(this->ServerListener->ServerRejectReasons, TEXT(", "))));
						const FVA_ComboStepData& Step = this->ServerListener->StartedSteps[1].Data;
						ASSERT_THAT(AreEqual(C, static_cast<int32>(Step.CurrentNodeIndex)));
						ASSERT_THAT(
							IsTrue(Step.Input.GetDirection(EVA_ComboDirectionSpace::Camera) == EVA_ComboInputDirection::Back, TEXT("the step carries Back")));
					})
				.UntilClient(
					TEXT("client 1's first run ends"), Client1, [this](FNetState& State) { return !this->OwnerCombo(State)->IsGraphRunning(); },
					FTimespan::FromSeconds(5.0));

			StartOnOwner(Basic);
			PressAttackOnOwner();
			this->Network
				.UntilServer(TEXT("the server accepts A and B"),
					[this](FNetState&) { return this->ServerListener->StartedSteps.Num() >= 4 || !this->ServerListener->ServerRejectReasons.IsEmpty(); })
				.ThenServer(
					[this, B](FNetState&)
					{
						ASSERT_THAT(
							IsTrue(this->ServerListener->ServerRejectReasons.IsEmpty(), FString::Join(this->ServerListener->ServerRejectReasons, TEXT(", "))));
						const FVA_ComboStepData& Step = this->ServerListener->StartedSteps[3].Data;
						ASSERT_THAT(AreEqual(B, static_cast<int32>(Step.CurrentNodeIndex)));
						ASSERT_THAT(IsTrue(Step.Input == FVA_ComboInputState(), TEXT("the step carries Neutral")));
					});
		}

		// "if State.Allowed then C, else B" on A's press, with 150 ms lag each way. The server gains the tag as client 1's window opens, and client
		// 1, which never gets it, presses at once. Its else step arrives within the grace window and passes. The same press in a second run, well
		// after the change, is rejected.
		void RunConditionGraceWindow()
		{
			UVA_GraphAsset* Basic = GuardBasic();
			ASSERT_THAT(IsNotNull(Basic));
			const int32 B = FindNode(*Basic, TEXT("B"));

			this->Network
				.ThenServer(
					[](FNetState& State)
					{
						SetPacketSimulation(State.World->GetNetDriver(), 150, 0);
						UVA_ComboComponent* Combo = TNetCases::ServerCombo(State);
						Combo->bValidateStepTiming = false;

						// GuardBasic edited the asset after the server registered it
						Combo->RefreshConditionTags();
					})
				.ThenClient(Client1, [](FNetState& State) { SetPacketSimulation(State.World->GetNetDriver(), 150, 0); })
				.UntilServer(
					TEXT("the server measures the round trip"), [](FNetState& State) { return TNetCases::ServerCombo(State)->GetConditionGraceWindow() > 0.2; },
					FTimespan::FromSeconds(10.0));
			StartOnOwner(Basic);
			this->Network
				.UntilClient(TEXT("A's window opens on client 1"), Client1,
					[this](FNetState& State) { return this->OwnerCombo(State)->HasOwnerTag(VA_ComboSequencerTags::State_TransitionWindow); })
				.ThenServer([](FNetState& State) { TNetCases::ServerCombo(State)->AddLooseTag(VA_ComboSequencerTestTags::State_Allowed); });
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

		void RunServerCancel()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));

			StartOnOwner(Basic);
			AwaitServerStep();
			this->Network.ThenServer([](FNetState& State) { TNetCases::ServerCombo(State)->CancelCombo(); })
				.UntilClient(TEXT("client 1's graph stops and finishes"), Client1,
					[this](FNetState& State) { return !this->OwnerCombo(State)->IsGraphRunning() && this->OwnerListener->NumFinished > 0; })
				.ThenClient(Client1, [this](FNetState&)
					{ ASSERT_THAT(IsFalse(this->OwnerListener->RejectedStepIds.IsEmpty(), TEXT("the stop came from Client_CancelCombo"))); });
		}

		// The characters client 2 has, so FindJoined finds the one the server spawns next
		static void RecordKnown(const UWorld* World, TArray<const AVA_ComboTestCharacter*>& Known)
		{
			for (TActorIterator<AVA_ComboTestCharacter> It(World); It; ++It)
			{
				Known.Add(*It);
			}
		}

		static const AVA_ComboTestCharacter* FindJoined(const UWorld* World, const TArray<const AVA_ComboTestCharacter*>& Known)
		{
			for (TActorIterator<AVA_ComboTestCharacter> It(World); It; ++It)
			{
				if (!Known.Contains(*It))
				{
					return *It;
				}
			}
			return nullptr;
		}

		// A new character on the server reaches client 2 as it reaches a client that joins then
		static AVA_ComboTestCharacter* SpawnJoined(UWorld& World)
		{
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			return World.SpawnActor<AVA_ComboTestCharacter>(FVector(0.0, 400.0, 100.0), FRotator::ZeroRotator, SpawnParams);
		}

		// A character reaches client 2 while its montage plays, as for a client that joins then, and starts the montage where the server's is
		void RunLateJoinPosition()
		{
			UAnimMontage* MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
			ASSERT_THAT(IsNotNull(MontageA));
			TSharedRef<TWeakObjectPtr<UWorld>> ServerWorld = MakeShared<TWeakObjectPtr<UWorld>>();
			TSharedRef<double> SpawnTime = MakeShared<double>(0.0);
			TSharedRef<TArray<const AVA_ComboTestCharacter*>> Known = MakeShared<TArray<const AVA_ComboTestCharacter*>>();

			this->Network.ThenServer([ServerWorld](FNetState& State) { *ServerWorld = State.World; })
				.ThenClient(Client2, [Known](FNetState& State) { RecordKnown(State.World, *Known); })
				.ThenServer(
					[this, MontageA, SpawnTime](FNetState& State)
					{
						// The server's montage has played for 0.2 s
						AVA_ComboTestCharacter* Joined = SpawnJoined(*State.World);
						UAnimInstance* AnimInstance = GetAnimInstance(Joined);
						ASSERT_THAT(IsNotNull(AnimInstance));
						*SpawnTime = State.World->GetTimeSeconds();
						AnimInstance->Montage_Play(MontageA, 1.f, EMontagePlayReturnType::MontageLength, 0.2f * MontageA->RateScale);
						Joined->GetComboComponent()->SetPlaybackRep(MontageA, 1.f, static_cast<float>(*SpawnTime - 0.2));
					})
				.UntilClient(TEXT("client 2 receives the new character with AM_VA_Test_A playing"), Client2,
					[Known](FNetState& State)
					{
						const AVA_ComboTestCharacter* Joined = FindJoined(State.World, *Known);
						return Joined && !Joined->GetMontageStarts().IsEmpty();
					})
				.ThenClient(Client2,
					[this, Known, MontageA, ServerWorld, SpawnTime](FNetState& State)
					{
						// The montage starts between where the server's was at the spawn and where it is now
						const AVA_ComboTestCharacter::FMontageStart& Start = FindJoined(State.World, *Known)->GetMontageStarts()[0];
						const float Lowest = 0.2f * MontageA->RateScale - 0.01f;
						const double SinceSpawn = (*ServerWorld)->GetTimeSeconds() - *SpawnTime;
						const float Highest = static_cast<float>(0.2 + SinceSpawn) * MontageA->RateScale + 0.01f;
						ASSERT_THAT(IsTrue(Start.MontageName == MontageA->GetFName(), TEXT("the first montage is AM_VA_Test_A")));
						ASSERT_THAT(IsTrue(Start.bBeforeBeginPlay, TEXT("the character's first replication starts it")));
						ASSERT_THAT(IsTrue(Start.Position >= Lowest && Start.Position <= Highest,
							FString::Printf(TEXT("the late joiner starts at %.3f s, between %.3f and %.3f s"), Start.Position, Lowest, Highest)));
					});
		}

		// A character reaches client 2 after its montage stopped on the server, and the montage does not start there
		void RunLateJoinAfterStop()
		{
			UAnimMontage* MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
			ASSERT_THAT(IsNotNull(MontageA));
			TSharedRef<TArray<const AVA_ComboTestCharacter*>> Known = MakeShared<TArray<const AVA_ComboTestCharacter*>>();

			this->Network.ThenClient(Client2, [Known](FNetState& State) { RecordKnown(State.World, *Known); })
				.ThenServer(
					[this, MontageA](FNetState& State)
					{
						// PlaybackRep keeps a montage that does not play on the server, as after a remote player's last attack
						AVA_ComboTestCharacter* Joined = SpawnJoined(*State.World);
						ASSERT_THAT(IsNotNull(Joined));
						Joined->GetComboComponent()->SetPlaybackRep(MontageA, 1.f, static_cast<float>(State.World->GetTimeSeconds() - 0.2));
					})
				.UntilClient(TEXT("client 2's new character begins play"), Client2,
					[Known](FNetState& State)
					{
						const AVA_ComboTestCharacter* Joined = FindJoined(State.World, *Known);
						return Joined && Joined->HasActorBegunPlay();
					})
				.ThenClient(Client2,
					[this, Known](FNetState& State)
					{
						const AVA_ComboTestCharacter* Joined = FindJoined(State.World, *Known);
						ASSERT_THAT(IsTrue(Joined->GetMontageStarts().IsEmpty(), TEXT("the stopped montage does not start")));
					});
		}

		// A montage replicated to a character the client already has starts from its start position, whatever its start time says
		void RunLiveStartPosition()
		{
			UAnimMontage* MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
			ASSERT_THAT(IsNotNull(MontageA));

			this->Network
				.ThenClient(Client2,
					[this](FNetState& State)
					{
						UAnimInstance* AnimInstance = GetAnimInstance(GetOtherCharacter(State.World));
						ASSERT_THAT(IsNotNull(AnimInstance));
						this->ObserverListener->ListenMontages(*AnimInstance);
					})
				.ThenServer(
					[MontageA](FNetState& State)
					{
						// 0.5 s back, so the server sends a PlaybackElapsed of 0.5 s, which only a client receiving the owner for the first time uses
						const double ServerNow = State.World->GetTimeSeconds();
						TNetCases::ServerCombo(State)->SetPlaybackRep(MontageA, 1.f, static_cast<float>(ServerNow - 0.5));
					})
				.UntilClient(TEXT("client 2's P1 starts AM_VA_Test_A"), Client2,
					[this, MontageA](FNetState&) { return this->ObserverListener->HasMontageStart(MontageA); })
				.ThenClient(Client2,
					[this, MontageA](FNetState& State)
					{
						const float Position = this->ObserverListener->MontageStarts[0].Position;
						ASSERT_THAT(IsNear(0.f, Position, 0.001f, FString::Printf(TEXT("the montage starts at %.3f s, not 0"), Position)));
					});
		}

		void RunLossAndLag()
		{
			UVA_GraphAsset* Auto = LoadGraph(TEXT("CG_VA_Auto"));
			ASSERT_THAT(IsNotNull(Auto));

			this->Network
				.ThenServer(
					[Auto](FNetState& State)
					{
						TNetCases::ServerCombo(State)->AddComboAsset(Auto);
						SetPacketSimulation(State.World->GetNetDriver(), 100, 10);
					})
				.ThenClients([](FNetState& State) { SetPacketSimulation(State.World->GetNetDriver(), 100, 10); })
				.ThenClient(Client1, [Auto](FNetState& State) { TNetCases::OwnerCombo(State)->AddComboAsset(Auto); });
			StartOnOwner(Auto);
			this->Network
				.UntilClient(
					TEXT("CG_VA_Auto completes on client 1"), Client1, [this](FNetState&) { return this->OwnerListener->NumFinished > 0; },
					FTimespan::FromSeconds(20.0))
				.UntilServer(
					TEXT("the server accepts 2 steps"),
					[this](FNetState&) { return this->ServerListener->StartedSteps.Num() >= 2 || !this->ServerListener->ServerRejectReasons.IsEmpty(); },
					FTimespan::FromSeconds(20.0))
				.ThenServer(
					[this](FNetState&)
					{
						ASSERT_THAT(AreEqual(2, this->ServerListener->StartedSteps.Num()));
						ASSERT_THAT(IsTrue(this->ServerListener->ServerRejectReasons.IsEmpty(), TEXT("no rejection")));
					});
		}

		void RunAttackersOwnerOnly()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));

			// P1's node A targets P2, and the server's playback adds P1 to P2's attackers while A runs
			StartOnOwner(Basic);
			this->Network
				.UntilClient(TEXT("client 2 sees P1 in its pawn's Attackers"), Client2,
					[](FNetState& State)
					{
						const AVA_ComboTestCharacter* P2 = GetLocalCharacter(State.World);
						const AVA_ComboTestCharacter* P1 = GetOtherCharacter(State.World);
						return P1 && P2
							&& P2->GetComboComponent()->GetAttackers().ContainsByPredicate(
								[P1](const TObjectPtr<AActor>& Attacker) { return Attacker.Get() == P1; });
					})
				.ThenClient(Client1,
					[this](FNetState& State)
					{
						const AVA_ComboTestCharacter* P2 = GetOtherCharacter(State.World);
						ASSERT_THAT(IsTrue(P2 && P2->GetComboComponent()->GetAttackers().IsEmpty(), TEXT("client 1's simulated P2 has empty Attackers")));
					});
		}

		void RunTeamIdReplicates()
		{
			this->Network.ThenServer([](FNetState& State) { TNetCases::ServerCombo(State)->SetTeamID(7); })
				.UntilClient(TEXT("client 1 reads 7"), Client1, [](FNetState& State) { return TNetCases::OwnerCombo(State)->GetTeamID() == 7; })
				.UntilClient(TEXT("client 2 reads 7"), Client2, [](FNetState& State) { return TNetCases::ObserverCombo(State)->GetTeamID() == 7; });
		}

		void RunPushBasedProperties()
		{
			UClass* ComponentClass = UVA_ComboComponent::StaticClass();
			ComponentClass->SetUpRuntimeReplicationData();
			TArray<FLifetimeProperty> LifetimeProperties;
			GetDefault<UVA_ComboComponent>()->GetLifetimeReplicatedProps(LifetimeProperties);

			const auto Find = [ComponentClass, &LifetimeProperties](const TCHAR* Name) -> const FLifetimeProperty*
			{
				return LifetimeProperties.FindByPredicate(
					[ComponentClass, Name](const FLifetimeProperty& Property)
					{
						return ComponentClass->ClassReps.IsValidIndex(Property.RepIndex)
							&& ComponentClass->ClassReps[Property.RepIndex].Property->GetFName() == FName(Name);
					});
			};

			const FLifetimeProperty* PlaybackRep = Find(TEXT("PlaybackRep"));
			const FLifetimeProperty* Attackers = Find(TEXT("Attackers"));
			const FLifetimeProperty* TeamID = Find(TEXT("TeamID"));
			ASSERT_THAT(IsTrue(PlaybackRep && Attackers && TeamID, TEXT("the three properties replicate")));
			ASSERT_THAT(IsTrue(PlaybackRep->Condition == COND_SkipOwner && PlaybackRep->bIsPushBased, TEXT("PlaybackRep")));
			ASSERT_THAT(IsTrue(Attackers->Condition == COND_OwnerOnly && Attackers->bIsPushBased, TEXT("Attackers")));
			ASSERT_THAT(IsTrue(TeamID->Condition == COND_None && TeamID->bIsPushBased, TEXT("TeamID")));
		}

		// Registers CG_VA_Charge on the server's P1 and on client 1's P1, where it wins the activation press, and gets client 1's input helper
		UVA_GraphAsset* UseCharge()
		{
			UVA_GraphAsset* Charge = LoadGraph(TEXT("CG_VA_Charge"));
			this->Network.ThenServer([Charge](FNetState& State) { TNetCases::ServerCombo(State)->AddComboAsset(Charge); })
				.ThenClient(Client1,
					[this, Charge](FNetState& State)
					{
						OwnerInput = MakeUnique<FComboInputActions>(GetLocalCharacter(State.World));
						this->OwnerCombo(State)->AddComboAsset(Charge);
					});
			return Charge;
		}

		// Client 1 holds the attack for Seconds of its world time, which starts CG_VA_Charge and charges A
		void HoldOnOwner(float Seconds)
		{
			TSharedRef<double> PressTime = MakeShared<double>(0.0);
			this->Network
				.ThenClient(Client1,
					[this, PressTime](FNetState& State)
					{
						*PressTime = State.World->GetTimeSeconds();
						ASSERT_THAT(IsTrue(HoldAttack(GetLocalCharacter(State.World), true)));
					})
				.UntilClient(TEXT("the hold time passes"), Client1,
					[PressTime, Seconds](FNetState& State) { return State.World->GetTimeSeconds() >= *PressTime + Seconds; })
				.ThenClient(Client1, [](FNetState& State) { HoldAttack(GetLocalCharacter(State.World), false); });
		}

		// Waits until the server accepted NumSteps steps, and fails on a reject
		void AwaitServerSteps(int32 NumSteps)
		{
			this->Network
				.UntilServer(
					TEXT("the server accepts the run"), [this, NumSteps](FNetState&)
					{ return this->ServerListener->StartedSteps.Num() >= NumSteps || !this->ServerListener->ServerRejectReasons.IsEmpty(); },
					FTimespan::FromSeconds(15.0))
				.ThenServer(
					[this](FNetState&)
					{
						ASSERT_THAT(
							IsTrue(this->ServerListener->ServerRejectReasons.IsEmpty(), FString::Join(this->ServerListener->ServerRejectReasons, TEXT(", "))));
					});
		}

		// 150 ms lag and 5 % loss each way. Client 1 holds 0.7 s, then 1.2 s: the server accepts A and C, then A and D.
		void RunChargeHonest()
		{
			UVA_GraphAsset* Charge = UseCharge();
			ASSERT_THAT(IsNotNull(Charge));
			const TArray<int32> Expected(
				{FindNode(*Charge, TEXT("A")), FindNode(*Charge, TEXT("C")), FindNode(*Charge, TEXT("A")), FindNode(*Charge, TEXT("D"))});

			this->Network.ThenServer([](FNetState& State) { SetPacketSimulation(State.World->GetNetDriver(), 150, 5); })
				.ThenClient(Client1, [](FNetState& State) { SetPacketSimulation(State.World->GetNetDriver(), 150, 5); });
			HoldOnOwner(0.7f);
			AwaitServerSteps(2);
			this->Network.UntilClient(
				TEXT("client 1's first run ends"), Client1, [this](FNetState& State) { return !this->OwnerCombo(State)->IsGraphRunning(); },
				FTimespan::FromSeconds(10.0));
			HoldOnOwner(1.2f);
			AwaitServerSteps(4);
			this->Network.ThenServer(
				[this, Expected](FNetState&)
				{
					TArray<int32> Accepted;
					for (const UVA_ComboTestListener::FStartedStep& Step : this->ServerListener->StartedSteps)
					{
						Accepted.Add(Step.Data.CurrentNodeIndex);
					}
					ASSERT_THAT(IsTrue(Accepted == Expected, TEXT("A, C, A and D are accepted")));
				});
		}

		// With ClaimLongHolds a one-frame press claims the 1.0 s level, about 1 s more than the server measured, which the credit cannot pay
		void RunClaimLongHoldsRejected()
		{
			UVA_GraphAsset* Charge = UseCharge();
			ASSERT_THAT(IsNotNull(Charge));
			const int32 D = FindNode(*Charge, TEXT("D"));

			this->Network.ThenClient(Client1, [this](FNetState&) { this->ClaimLongHolds(); });
			PressAttackOnOwner();
			this->Network.UntilServer(TEXT("OnServerStepRejected"), [this](FNetState&) { return !this->ServerListener->ServerRejectReasons.IsEmpty(); })
				.ThenServer(
					[this](FNetState&)
					{
						ASSERT_THAT(AreEqual(FString(HoldReason), this->ServerListener->ServerRejectReasons[0]));
						ASSERT_THAT(AreEqual(1, this->ServerListener->StartedSteps.Num(), TEXT("the server accepted only A")));
					})
				.UntilClient(TEXT("OnStepRejected on client 1"), Client1, [this](FNetState&) { return !this->OwnerListener->RejectedStepIds.IsEmpty(); })
				.ThenClient(Client1,
					[this, D](FNetState& State)
					{
						ASSERT_THAT(
							AreEqual(D, static_cast<int32>(this->OwnerListener->StartedSteps.Last().Data.CurrentNodeIndex), TEXT("client 1 claimed D")));
						ASSERT_THAT(IsFalse(this->OwnerCombo(State)->IsGraphRunning(), TEXT("client 1's graph stops")));
					});
		}

		// Client 2 sees client 1's charge on its simulated P1: State.Charging, then the 0.5 s level tag, and both gone after the release
		void RunSimProxySeesCharging()
		{
			using namespace VA_ComboSequencerTestTags;
			ASSERT_THAT(IsNotNull(UseCharge()));

			this->Network.ThenClient(Client1, [this](FNetState& State) { ASSERT_THAT(IsTrue(HoldAttack(GetLocalCharacter(State.World), true))); })
				.UntilClient(TEXT("client 2's P1 has State.Charging"), Client2,
					[](FNetState& State) { return TNetCases::ObserverCombo(State)->HasOwnerTag(VA_ComboSequencerTags::State_Charging); })
				.UntilClient(TEXT("client 2's P1 reaches the 0.5 s level"), Client2,
					[](FNetState& State)
					{
						const UVA_ComboComponent* Combo = TNetCases::ObserverCombo(State);
						return Combo->GetChargeState().Level == 1 && Combo->HasOwnerTag(State_ChargeHalf);
					})
				.ThenClient(Client1, [](FNetState& State) { HoldAttack(GetLocalCharacter(State.World), false); })
				.UntilClient(TEXT("client 2's P1 loses both tags"), Client2,
					[](FNetState& State)
					{
						const UVA_ComboComponent* Combo = TNetCases::ObserverCombo(State);
						return !Combo->HasOwnerTag(VA_ComboSequencerTags::State_Charging) && !Combo->HasOwnerTag(State_ChargeHalf);
					})
				.ThenClient(Client2,
					[this](FNetState&)
					{
						const TArray<UVA_ComboTestListener::FChargeChange>& Changes = this->ObserverListener->ChargeChanges;
						ASSERT_THAT(IsTrue(Changes.Num() >= 3 && !Changes.Last().bCharging, TEXT("OnChargeChanged fires on the simulated proxy")));
					});
		}

		// Client 1 presses 0.15 s before it starts CG_VA_Charge and releases when its own charge reaches the 0.5 s level, five runs in a row. The
		// press reaches the server at its own time, so the measured hold matches and every run passes. In this case CG_VA_Charge has no
		// activation input and is the only graph client 1 keeps, so the press starts nothing.
		void RunEarlyPressFiveRuns()
		{
			UVA_GraphAsset* Charge = LoadGraph(TEXT("CG_VA_Charge"));
			ASSERT_THAT(IsNotNull(Charge));
			UInputAction* Activation = Charge->ActivationInput;
			Charge->ActivationInput = nullptr;
			RestoreGraph = [WeakCharge = TWeakObjectPtr<UVA_GraphAsset>(Charge), Activation]()
			{
				if (UVA_GraphAsset* Graph = WeakCharge.Get())
				{
					Graph->ActivationInput = Activation;
				}
			};
			const int32 A = FindNode(*Charge, TEXT("A"));
			const int32 C = FindNode(*Charge, TEXT("C"));

			UseCharge();
			this->Network.ThenClient(Client1,
				[Charge](FNetState& State)
				{
					UVA_ComboComponent* Combo = TNetCases::OwnerCombo(State);
					for (UVA_GraphAsset* Asset : TArray<UVA_GraphAsset*>(Combo->GetComboAssets()))
					{
						if (Asset != Charge)
						{
							Combo->RemoveComboAsset(Asset);
						}
					}
				});

			for (int32 Run = 0; Run < 5; ++Run)
			{
				TSharedRef<double> PressTime = MakeShared<double>(0.0);
				this->Network
					.ThenClient(Client1,
						[this, PressTime](FNetState& State)
						{
							*PressTime = State.World->GetTimeSeconds();
							ASSERT_THAT(IsTrue(HoldAttack(GetLocalCharacter(State.World), true)));
						})
					.UntilClient(TEXT("0.15 s pass"), Client1, [PressTime](FNetState& State) { return State.World->GetTimeSeconds() >= *PressTime + 0.15; })
					.ThenClient(Client1, [this, Charge](FNetState& State) { ASSERT_THAT(IsTrue(this->OwnerCombo(State)->TryStartGraph(Charge))); })
					.UntilClient(TEXT("client 1 reaches the 0.5 s level"), Client1,
						[](FNetState& State) { return TNetCases::OwnerCombo(State)->GetChargeState().Level >= 1; })
					.ThenClient(Client1, [](FNetState& State) { HoldAttack(GetLocalCharacter(State.World), false); })
					.UntilClient(
						TEXT("the run ends"), Client1, [](FNetState& State) { return !TNetCases::OwnerCombo(State)->IsGraphRunning(); },
						FTimespan::FromSeconds(10.0));
			}

			AwaitServerSteps(10);
			this->Network.ThenServer(
				[this, A, C](FNetState&)
				{
					for (int32 Index = 0; Index < this->ServerListener->StartedSteps.Num(); ++Index)
					{
						ASSERT_THAT(AreEqual(Index % 2 == 0 ? A : C, static_cast<int32>(this->ServerListener->StartedSteps[Index].Data.CurrentNodeIndex)));
					}
				});
		}

		// Registers CG_VA_Confirm on both copies of P1. With lag on both net drivers it waits until the server has measured the round trip, which
		// sets the grace window. Timing is not under test.
		UVA_GraphAsset* UseConfirm(int32 LagMilliseconds)
		{
			UVA_GraphAsset* Confirm = LoadGraph(TEXT("CG_VA_Confirm"));
			this->Network
				.ThenServer(
					[Confirm, LagMilliseconds](FNetState& State)
					{
						SetPacketSimulation(State.World->GetNetDriver(), LagMilliseconds, 0);
						UVA_ComboComponent* Combo = TNetCases::ServerCombo(State);
						Combo->bValidateStepTiming = false;
						Combo->AddComboAsset(Confirm);
					})
				.ThenClient(Client1,
					[Confirm, LagMilliseconds](FNetState& State)
					{
						SetPacketSimulation(State.World->GetNetDriver(), LagMilliseconds, 0);
						TNetCases::OwnerCombo(State)->AddComboAsset(Confirm);
					});
			if (LagMilliseconds > 0)
			{
				this->Network.UntilServer(
					TEXT("the server measures the round trip"), [](FNetState& State) { return TNetCases::ServerCombo(State)->GetConditionGraceWindow() > 0.2; },
					FTimespan::FromSeconds(10.0));
			}
			return Confirm;
		}

		// Game code raises Confirm, which takes A's rule to B at once
		void RaiseConfirmOnOwner()
		{
			this->Network.ThenClient(Client1, [](FNetState& State) { TNetCases::OwnerCombo(State)->SendComboEvent(VA_ComboSequencerTestTags::Event_Confirm); });
		}

		void RaiseConfirmOnServer()
		{
			this->Network.ThenServer([](FNetState& State) { TNetCases::ServerCombo(State)->SendComboEvent(VA_ComboSequencerTestTags::Event_Confirm); });
		}

		void AwaitOwnerRunEnd(const TCHAR* Description)
		{
			this->Network.UntilClient(
				Description, Client1, [](FNetState& State) { return !TNetCases::OwnerCombo(State)->IsGraphRunning(); }, FTimespan::FromSeconds(5.0));
		}

		void ExpectNoRejection()
		{
			this->Network
				.ThenServer(
					[this](FNetState&)
					{
						ASSERT_THAT(
							IsTrue(this->ServerListener->ServerRejectReasons.IsEmpty(), FString::Join(this->ServerListener->ServerRejectReasons, TEXT(", "))));
					})
				.ThenClient(Client1, [this](FNetState&) { ASSERT_THAT(IsTrue(this->OwnerListener->RejectedStepIds.IsEmpty(), TEXT("no rollback"))); });
		}

		// Game code raises Confirm on both copies of P1 with 150 ms lag each way. In the first run the server sees it before B's step arrives,
		// in the second right after it accepted B, inside the grace window. Both runs pass.
		void RunEventSeenOnServer()
		{
			UVA_GraphAsset* Confirm = UseConfirm(150);
			ASSERT_THAT(IsNotNull(Confirm));

			StartOnOwner(Confirm);
			this->Network.UntilServer(TEXT("the server accepts A"), [this](FNetState&) { return !this->ServerListener->StartedSteps.IsEmpty(); });
			RaiseConfirmOnServer();
			RaiseConfirmOnOwner();
			AwaitServerSteps(2);
			AwaitOwnerRunEnd(TEXT("client 1's first run ends"));

			StartOnOwner(Confirm);
			RaiseConfirmOnOwner();
			AwaitServerSteps(4);
			RaiseConfirmOnServer();
			AwaitOwnerRunEnd(TEXT("client 1's second run ends"));
			ExpectNoRejection();
		}

		// Game code raises Confirm only on client 1. The server cancels the combo when the grace window after B's step ends, and client 1 rolls
		// back.
		void RunEventOnlyOnClient()
		{
			UVA_GraphAsset* Confirm = UseConfirm(0);
			ASSERT_THAT(IsNotNull(Confirm));
			this->TestRunner->AddExpectedMessagePlain(
				TEXT("was not raised on the server"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

			StartOnOwner(Confirm);
			RaiseConfirmOnOwner();
			this->Network
				.UntilServer(
					TEXT("OnServerStepRejected"), [this](FNetState&) { return !this->ServerListener->ServerRejectReasons.IsEmpty(); },
					FTimespan::FromSeconds(5.0))
				.ThenServer(
					[this](FNetState&)
					{
						ASSERT_THAT(AreEqual(FString(EventReason), this->ServerListener->ServerRejectReasons[0]));
						ASSERT_THAT(AreEqual(2, this->ServerListener->StartedSteps.Num(), TEXT("the server accepted A and B before the cancel")));
					})
				.UntilClient(TEXT("OnStepRejected on client 1"), Client1, [this](FNetState&) { return !this->OwnerListener->RejectedStepIds.IsEmpty(); })
				.ThenClient(
					Client1, [this](FNetState& State) { ASSERT_THAT(IsFalse(this->OwnerCombo(State)->IsGraphRunning(), TEXT("client 1's graph stops"))); });
		}

		// With bValidateStepEvents off, a Confirm that only client 1 raises passes
		void RunEventCheckOff()
		{
			UVA_GraphAsset* Confirm = UseConfirm(0);
			ASSERT_THAT(IsNotNull(Confirm));
			this->Network.ThenServer([](FNetState& State) { TNetCases::ServerCombo(State)->bValidateStepEvents = false; });

			StartOnOwner(Confirm);
			RaiseConfirmOnOwner();
			AwaitServerSteps(2);
			AwaitOwnerRunEnd(TEXT("client 1's run ends"));
			ExpectNoRejection();
		}

		// B of CG_VA_Confirm carries a server-only and a predicted test payload. The server runs both once, client 1 only the predicted one.
		void RunPayloadsByNetMode()
		{
			UVA_GraphAsset* Confirm = UseConfirm(0);
			UVA_GraphNodeInfo* InfoB = Confirm ? Cast<UVA_GraphNodeInfo>(Confirm->GetNodeInfo(FindNode(*Confirm, TEXT("B")))) : nullptr;
			ASSERT_THAT(IsNotNull(InfoB));
			for (const EVA_ComboPayloadNetMode NetMode : {EVA_ComboPayloadNetMode::ServerOnly, EVA_ComboPayloadNetMode::Predicted})
			{
				UVA_ComboTestPayload* Payload = NewObject<UVA_ComboTestPayload>(InfoB);
				Payload->Label = NetMode == EVA_ComboPayloadNetMode::ServerOnly ? TEXT("Server") : TEXT("Predicted");
				Payload->NetMode = NetMode;
				InfoB->Payloads.Add(Payload);
			}

			// The asset is shared by every role
			RestoreGraph = [WeakInfo = TWeakObjectPtr<UVA_GraphNodeInfo>(InfoB)]()
			{
				if (UVA_GraphNodeInfo* Info = WeakInfo.Get())
				{
					Info->Payloads.Reset();
				}
			};

			this->Network.ThenServer([](FNetState&) { UVA_ComboTestPayload::GetRuns().Reset(); });
			StartOnOwner(Confirm);
			this->Network.UntilServer(TEXT("the server accepts A"), [this](FNetState&) { return !this->ServerListener->StartedSteps.IsEmpty(); });
			RaiseConfirmOnServer();
			RaiseConfirmOnOwner();
			AwaitServerSteps(2);
			this->Network
				.ThenServer(
					[this](FNetState& State)
					{
						ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("Server"), State.World), TEXT("server-only on the server")));
						ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("Predicted"), State.World), TEXT("predicted on the server")));
					})
				.ThenClient(Client1,
					[this](FNetState& State)
					{
						ASSERT_THAT(AreEqual(0, UVA_ComboTestPayload::CountRuns(TEXT("Server"), State.World), TEXT("server-only never on client 1")));
						ASSERT_THAT(AreEqual(1, UVA_ComboTestPayload::CountRuns(TEXT("Predicted"), State.World), TEXT("predicted on client 1")));
					});
		}

		// Registers CG_VA_Link on the server's P1 and on client 1's P1, which registers CG_VA_LinkTarget with it
		UVA_GraphAsset* UseLink()
		{
			UVA_GraphAsset* Link = LoadGraph(TEXT("CG_VA_Link"));
			this->Network.ThenServer([Link](FNetState& State) { TNetCases::ServerCombo(State)->AddComboAsset(Link); })
				.ThenClient(Client1, [Link](FNetState& State) { TNetCases::OwnerCombo(State)->AddComboAsset(Link); });
			return Link;
		}

		// Client 1's press interrupts A into the link to CG_VA_LinkTarget's F1. The server accepts the step, which names CG_VA_Link as the asset it
		// left, and its node becomes F1.
		void RunLinkHonest()
		{
			UVA_GraphAsset* Link = UseLink();
			UVA_GraphAsset* LinkTarget = LoadGraph(TEXT("CG_VA_LinkTarget"));
			ASSERT_THAT(IsTrue(Link && LinkTarget));
			const int32 A = FindNode(*Link, TEXT("A"));
			const int32 F1 = FindNode(*LinkTarget, TEXT("F1"));

			StartOnOwner(Link);
			AwaitServerStep();
			PressAttackOnOwner();
			AwaitServerSteps(2);
			this->Network.ThenServer(
				[this, Link, LinkTarget, A, F1](FNetState& State)
				{
					const UVA_ComboTestListener::FStartedStep& Step = this->ServerListener->StartedSteps[1];
					ASSERT_THAT(IsTrue(Step.GraphAsset.Get() == LinkTarget && Step.OriginGraphAsset.Get() == Link, TEXT("the step names both assets")));
					ASSERT_THAT(IsTrue(
						Step.Data.PreviousNodeIndex == A && Step.Data.TransitionIndex == 0 && Step.Data.CurrentNodeIndex == F1, TEXT("A's rule 1 enters F1")));
					ASSERT_THAT(IsTrue(this->ServerCombo(State)->GetActiveNodeGuid() == LinkTarget->GetNodeGuid(F1), TEXT("the authoritative node is F1")));
				});
		}

		// After A, client 1 sends a step that claims A's rule 1 entered CG_VA_LinkTarget's F2. Rule 1 links to F1, so the server rejects it.
		void RunLinkForgedRejected()
		{
			UVA_GraphAsset* Link = UseLink();
			UVA_GraphAsset* LinkTarget = LoadGraph(TEXT("CG_VA_LinkTarget"));
			ASSERT_THAT(IsTrue(Link && LinkTarget));
			const int32 A = FindNode(*Link, TEXT("A"));
			const int32 F2 = FindNode(*LinkTarget, TEXT("F2"));

			StartOnOwner(Link);
			AwaitServerStep();
			this->Network
				.ThenClient(Client1,
					[Link, LinkTarget, A, F2](FNetState& State)
					{
						FVA_ComboStep Forged = MakeStep(LinkTarget, A, F2, 0, nullptr, 1);
						Forged.OriginGraphAsset = Link;
						TNetCases::OwnerCombo(State)->Server_ExecuteStep(Forged);
					})
				.UntilServer(TEXT("OnServerStepRejected"), [this](FNetState&) { return !this->ServerListener->ServerRejectReasons.IsEmpty(); })
				.ThenServer(
					[this](FNetState&) { ASSERT_THAT(AreEqual(FString(TEXT("no link for the transition")), this->ServerListener->ServerRejectReasons[0])); });
		}

		void RunNoDescriptorWarnings()
		{
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Basic));

			// A run sends a step, so every descriptor the step protocol needs exists by the end
			StartOnOwner(Basic);
			AwaitServerStep();
			this->Network.ThenServer(
				[this](FNetState& State)
				{
					ASSERT_THAT(IsTrue(State.World->GetNetDriver()->IsUsingIrisReplication(), TEXT("the session uses Iris")));
					for (const FString& Line : DescriptorWarnings.GetLines())
					{
						ASSERT_THAT(IsFalse(Line.Contains(TEXT("VA_ComboStepData")) || Line.Contains(TEXT("VA_ComboAbilityTargetData")), Line));
					}
				});
		}
	};

	template <typename Derived, typename AsserterType> using TGenericNetCases = TNetCases<Derived, AsserterType, false>;
	template <typename Derived, typename AsserterType> using TIrisNetCases = TNetCases<Derived, AsserterType, true>;

	// clang-format off: it reads a class body that starts with TEST_METHOD as a braced initializer
	TEST_CLASS_WITH_BASE_AND_FLAGS(Generic, "VA.ComboSequencer.Net", TGenericNetCases, ComboTestFlags)
	{
		TEST_METHOD(OwnerStepAccepted) { RunOwnerStepAccepted(); }
		TEST_METHOD(SimProxyPlays) { RunSimProxyPlays(); }
		TEST_METHOD(EarlyStepRejected) { RunEarlyStepRejected(); }
		TEST_METHOD(HonestBurstAccepted) { RunHonestBurstAccepted(); }
		TEST_METHOD(ServerCancel) { RunServerCancel(); }
		TEST_METHOD(LateJoinPosition) { RunLateJoinPosition(); }
		TEST_METHOD(LateJoinAfterStop) { RunLateJoinAfterStop(); }
		TEST_METHOD(LiveStartPosition) { RunLiveStartPosition(); }
		TEST_METHOD(LossAndLag) { RunLossAndLag(); }
		TEST_METHOD(AttackersOwnerOnly) { RunAttackersOwnerOnly(); }
		TEST_METHOD(TeamIdReplicates) { RunTeamIdReplicates(); }
		TEST_METHOD(PushBasedProperties) { RunPushBasedProperties(); }
		TEST_METHOD(RulePriorityRejected) { RunRulePriorityRejected(); }
		TEST_METHOD(RulePriorityHonest) { RunRulePriorityHonest(); }
		TEST_METHOD(DirectionCarried) { RunDirectionCarried(); }
		TEST_METHOD(SectionEntryHonest) { RunSectionEntryHonest(); }
		TEST_METHOD(SectionEntryEarlyRejected) { RunSectionEntryEarlyRejected(); }
		TEST_METHOD(ConditionGraceWindow) { RunConditionGraceWindow(); }
		TEST_METHOD(ChargeHonest) { RunChargeHonest(); }
		TEST_METHOD(ClaimLongHoldsRejected) { RunClaimLongHoldsRejected(); }
		TEST_METHOD(SimProxySeesCharging) { RunSimProxySeesCharging(); }
		TEST_METHOD(EarlyPressFiveRuns) { RunEarlyPressFiveRuns(); }
		TEST_METHOD(EventSeenOnServer) { RunEventSeenOnServer(); }
		TEST_METHOD(EventOnlyOnClient) { RunEventOnlyOnClient(); }
		TEST_METHOD(EventCheckOff) { RunEventCheckOff(); }
		TEST_METHOD(PayloadsByNetMode) { RunPayloadsByNetMode(); }
		TEST_METHOD(LinkHonest) { RunLinkHonest(); }
		TEST_METHOD(LinkForgedRejected) { RunLinkForgedRejected(); }
	};

	TEST_CLASS_WITH_BASE_AND_FLAGS(Iris, "VA.ComboSequencer.Net", TIrisNetCases, ComboTestFlags)
	{
		TEST_METHOD(OwnerStepAccepted) { RunOwnerStepAccepted(); }
		TEST_METHOD(SimProxyPlays) { RunSimProxyPlays(); }
		TEST_METHOD(EarlyStepRejected) { RunEarlyStepRejected(); }
		TEST_METHOD(HonestBurstAccepted) { RunHonestBurstAccepted(); }
		TEST_METHOD(ServerCancel) { RunServerCancel(); }
		TEST_METHOD(LateJoinPosition) { RunLateJoinPosition(); }
		TEST_METHOD(LateJoinAfterStop) { RunLateJoinAfterStop(); }
		TEST_METHOD(LiveStartPosition) { RunLiveStartPosition(); }
		TEST_METHOD(LossAndLag) { RunLossAndLag(); }
		TEST_METHOD(AttackersOwnerOnly) { RunAttackersOwnerOnly(); }
		TEST_METHOD(TeamIdReplicates) { RunTeamIdReplicates(); }
		TEST_METHOD(PushBasedProperties) { RunPushBasedProperties(); }
		TEST_METHOD(RulePriorityRejected) { RunRulePriorityRejected(); }
		TEST_METHOD(RulePriorityHonest) { RunRulePriorityHonest(); }
		TEST_METHOD(DirectionCarried) { RunDirectionCarried(); }
		TEST_METHOD(SectionEntryHonest) { RunSectionEntryHonest(); }
		TEST_METHOD(SectionEntryEarlyRejected) { RunSectionEntryEarlyRejected(); }
		TEST_METHOD(ConditionGraceWindow) { RunConditionGraceWindow(); }
		TEST_METHOD(ChargeHonest) { RunChargeHonest(); }
		TEST_METHOD(ClaimLongHoldsRejected) { RunClaimLongHoldsRejected(); }
		TEST_METHOD(SimProxySeesCharging) { RunSimProxySeesCharging(); }
		TEST_METHOD(EarlyPressFiveRuns) { RunEarlyPressFiveRuns(); }
		TEST_METHOD(EventSeenOnServer) { RunEventSeenOnServer(); }
		TEST_METHOD(EventOnlyOnClient) { RunEventOnlyOnClient(); }
		TEST_METHOD(EventCheckOff) { RunEventCheckOff(); }
		TEST_METHOD(PayloadsByNetMode) { RunPayloadsByNetMode(); }
		TEST_METHOD(NoDescriptorWarnings) { RunNoDescriptorWarnings(); }
		TEST_METHOD(LinkHonest) { RunLinkHonest(); }
		TEST_METHOD(LinkForgedRejected) { RunLinkForgedRejected(); }
	};

	// Network cost of the step protocol. RunComboTests.ps1 -Suite Stress runs it. The prefix VA.ComboStress keeps it out of the Gauntlet editor
	// session. CQTest registers a test under its class name alone, so the names differ from the classes above.
	TEST_CLASS_WITH_BASE_AND_FLAGS(NetGeneric, "VA.ComboStress", TGenericNetCases, ComboTestFlags)
	{
		TEST_METHOD(NetCost) { RunNetCost(); }
	};

	TEST_CLASS_WITH_BASE_AND_FLAGS(NetIris, "VA.ComboStress", TIrisNetCases, ComboTestFlags)
	{
		TEST_METHOD(NetCost) { RunNetCost(); }
	};
// clang-format on
} // namespace VA_ComboNetTests

#endif
