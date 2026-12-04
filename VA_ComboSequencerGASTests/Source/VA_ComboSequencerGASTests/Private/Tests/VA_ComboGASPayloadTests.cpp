// Copyright (c) 2026 Vanan Andreas.

#include "AbilitySystemComponent.h"
#include "ActorComponents/VA_ComboComponent.h"
#include "CQTest.h"
#include "Execution/VA_ComboExecutor_Ability.h"
#include "GameplayEffect.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Payloads/VA_ComboPayload_ApplyEffect.h"
#include "Payloads/VA_ComboPayload_CancelAbilities.h"
#include "Payloads/VA_ComboPayload_GrantTags.h"
#include "Payloads/VA_ComboPayload_ModifyAttribute.h"
#include "Payloads/VA_ComboPayload_RemoveEffects.h"
#include "Payloads/VA_ComboPayload_SendGameplayEvent.h"
#include "VA_ComboGASTestUtils.h"
#include "VA_ComboSequencerGASTags.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_ComboTestAbilitySystemComponent.h"
#include "VA_ComboTestAttributeSet.h"
#include "VA_ComboTestCharacterGAS.h"
#include "VA_ComboTestChargingEffect.h"
#include "VA_ComboTestWorld.h"

namespace VA_ComboGASPayloadTests
{
	using namespace VA_ComboGASTests;
	using namespace VA_ComboTests;

	// The GAS operations on an AI owner in a unit world, which is the server, run with the Authority role unless a case passes OwningClient
	TEST_CLASS_WITH_FLAGS(Payloads, "VA.ComboSequencer.GAS", ComboTestFlags)
	{
		FTestWorld World;
		AVA_ComboTestCharacterGAS* Owner = nullptr;
		AVA_ComboTestCharacterGAS* Target = nullptr;
		UVA_GraphNodeInfo* InfoA = nullptr;
		FVA_ComboStep StepA;

		BEFORE_EACH()
		{
			Owner = CastChecked<AVA_ComboTestCharacterGAS>(
				&World.SpawnCharacter(FVector::ZeroVector, FRotator::ZeroRotator, AVA_ComboTestCharacterGAS::StaticClass()));
			Target = CastChecked<AVA_ComboTestCharacterGAS>(
				&World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0), AVA_ComboTestCharacterGAS::StaticClass()));

			// A copy, so the payloads stay out of the generated asset
			UVA_GraphAsset* Auto = CopyGraph(TEXT("CG_VA_Auto"));
			if (Auto)
			{
				const int32 A = FindNode(*Auto, TEXT("A"));
				InfoA = Cast<UVA_GraphNodeInfo>(Auto->GetNodeInfo(A));
				StepA = MakeStep(Auto, FindNodeOfType(*Auto, EVA_GraphNodeType::StartNode), A, 0, Target);
			}
		}

		template <typename PayloadType> PayloadType& Add()
		{
			PayloadType* Payload = NewObject<PayloadType>(InfoA);
			InfoA->Payloads.Add(Payload);
			return *Payload;
		}

		void Run(EVA_ComboPayloadRole Role = EVA_ComboPayloadRole::Authority)
		{
			Owner->GetComboComponent()->RunNodePayloads(StepA, Role);
		}

		static int32 CountTestEffects(const AVA_ComboTestCharacterGAS& Character)
		{
			return Character.GetAbilitySystem()->GetGameplayEffectCount(UVA_ComboTestChargingEffect::StaticClass(), nullptr);
		}

		TEST_METHOD(ApplyEffect)
		{
			const UVA_ComboExecutor_Ability* Executor = GetAbilityExecutor(*Owner);
			ASSERT_THAT(IsTrue(InfoA && Executor && Executor->GetAbilitySystemComponent() == Owner->GetAbilitySystem()));

			UVA_ComboPayload_ApplyEffectToSelf& ToSelf = Add<UVA_ComboPayload_ApplyEffectToSelf>();
			ToSelf.Effect = UVA_ComboTestChargingEffect::StaticClass();
			ToSelf.Level = 2.f;
			ToSelf.SetByCallerValues.Add({VA_ComboSequencerTestTags::Event_Hit, 7.f});
			UVA_ComboPayload_ApplyEffectToTarget& ToTarget = Add<UVA_ComboPayload_ApplyEffectToTarget>();
			ToTarget.Effect = UVA_ComboTestChargingEffect::StaticClass();
			ASSERT_THAT(IsTrue(ToSelf.NetMode == EVA_ComboPayloadNetMode::Predicted, TEXT("self is predicted by default")));
			ASSERT_THAT(IsTrue(ToTarget.NetMode == EVA_ComboPayloadNetMode::ServerOnly, TEXT("target is server only by default")));

			Run();
			ASSERT_THAT(AreEqual(1, CountTestEffects(*Owner), TEXT("the owner has the effect")));
			ASSERT_THAT(AreEqual(1, CountTestEffects(*Target), TEXT("the target has the effect")));

			const UAbilitySystemComponent* AbilitySystem = Owner->GetAbilitySystem();
			const TArray<FActiveGameplayEffectHandle> Handles = AbilitySystem->GetActiveEffects(FGameplayEffectQuery());
			ASSERT_THAT(AreEqual(1, Handles.Num()));
			const FActiveGameplayEffect* Active = AbilitySystem->GetActiveGameplayEffect(Handles[0]);
			ASSERT_THAT(IsNotNull(Active));
			ASSERT_THAT(IsNear(2.f, Active->Spec.GetLevel(), 1e-4f, TEXT("Level")));
			ASSERT_THAT(IsNear(7.f, Active->Spec.GetSetByCallerMagnitude(VA_ComboSequencerTestTags::Event_Hit, false), 1e-4f, TEXT("a set-by-caller value")));
			ASSERT_THAT(IsNear(0.f, Active->Spec.GetSetByCallerMagnitude(VA_ComboSequencerGASTags::SetByCaller_ChargeLevel, false, -1.f), 1e-4f,
				TEXT("the charge level of a rule without a hold time")));
		}

		TEST_METHOD(GrantTagsThenRemove)
		{
			ASSERT_THAT(IsNotNull(InfoA));
			UVA_ComboPayload_GrantTags& Grant = Add<UVA_ComboPayload_GrantTags>();
			Grant.Tags.AddTag(VA_ComboSequencerTestTags::State_Allowed);
			Grant.Seconds = 5.f;
			Run();
			UAbilitySystemComponent* AbilitySystem = Owner->GetAbilitySystem();
			ASSERT_THAT(IsTrue(AbilitySystem->HasMatchingGameplayTag(VA_ComboSequencerTestTags::State_Allowed), TEXT("granted")));
			ASSERT_THAT(IsTrue(Owner->GetComboComponent()->HasOwnerTag(VA_ComboSequencerTestTags::State_Allowed), TEXT("rule conditions see it")));

			InfoA->Payloads.Reset();
			UVA_ComboPayload_RemoveEffects& Remove = Add<UVA_ComboPayload_RemoveEffects>();
			Remove.GrantedTags.AddTag(VA_ComboSequencerTestTags::State_Allowed);
			Run(EVA_ComboPayloadRole::OwningClient);
			ASSERT_THAT(IsTrue(AbilitySystem->HasMatchingGameplayTag(VA_ComboSequencerTestTags::State_Allowed), TEXT("removal never runs on a client")));
			Run();
			ASSERT_THAT(IsFalse(AbilitySystem->HasMatchingGameplayTag(VA_ComboSequencerTestTags::State_Allowed), TEXT("removed on the server")));

			// The effect ends with its duration
			InfoA->Payloads.Reset();
			UVA_ComboPayload_GrantTags& Short = Add<UVA_ComboPayload_GrantTags>();
			Short.Tags.AddTag(VA_ComboSequencerTestTags::State_Allowed);
			Short.Seconds = 0.5f;
			Run();
			ASSERT_THAT(IsTrue(AbilitySystem->HasMatchingGameplayTag(VA_ComboSequencerTestTags::State_Allowed)));
			World.Tick(0.6f);
			ASSERT_THAT(IsFalse(AbilitySystem->HasMatchingGameplayTag(VA_ComboSequencerTestTags::State_Allowed), TEXT("gone after 0.5 s")));
		}

		TEST_METHOD(SendGameplayEvent)
		{
			ASSERT_THAT(IsNotNull(InfoA));
			UVA_ComboPayload_SendGameplayEvent& Send = Add<UVA_ComboPayload_SendGameplayEvent>();
			Send.EventTag = VA_ComboSequencerTestTags::Event_Confirm;
			Send.Recipient = EVA_ComboPayloadRecipient::Target;

			int32 NumReceived = 0;
			UAbilitySystemComponent* TargetSystem = Target->GetAbilitySystem();
			const FDelegateHandle Handle = TargetSystem->GenericGameplayEventCallbacks.FindOrAdd(VA_ComboSequencerTestTags::Event_Confirm)
											   .AddLambda([&NumReceived](const FGameplayEventData*) { ++NumReceived; });
			Run();
			TargetSystem->GenericGameplayEventCallbacks.FindOrAdd(VA_ComboSequencerTestTags::Event_Confirm).Remove(Handle);
			ASSERT_THAT(AreEqual(1, NumReceived, TEXT("the target's ability system gets the event")));
		}

		// The node ability carries VA_ComboSequencer.Ability.Attack and ComboStep. Cancelling Attack abilities spares it.
		TEST_METHOD(CancelAbilitiesSparesComboSteps)
		{
			ASSERT_THAT(IsNotNull(InfoA));
			UVA_ComboComponent* Combo = Owner->GetComboComponent();
			Combo->SetCurrentTarget(Target);
			UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsTrue(Basic && Combo->TryStartGraph(Basic)));
			const auto HasActiveAbility = [this]()
			{
				return Owner->GetAbilitySystem()->GetActivatableAbilities().ContainsByPredicate(
					[](const FGameplayAbilitySpec& Spec) { return Spec.IsActive(); });
			};
			ASSERT_THAT(IsTrue(HasActiveAbility(), TEXT("A runs as an ability")));

			Add<UVA_ComboPayload_CancelAbilities>().AbilityTags.AddTag(VA_ComboSequencerGASTags::Ability_Attack);
			Run();
			ASSERT_THAT(IsTrue(HasActiveAbility(), TEXT("the combo step ability is spared")));
			ASSERT_THAT(IsTrue(Combo->IsGraphRunning()));
		}

		TEST_METHOD(ModifyAttributeOnServerOnly)
		{
			ASSERT_THAT(IsNotNull(InfoA));
			UVA_ComboPayload_ModifyAttribute& Modify = Add<UVA_ComboPayload_ModifyAttribute>();
			Modify.Attribute = UVA_ComboTestAttributeSet::GetRageAttribute();
			Modify.Magnitude = 10.f;
			Modify.NetMode = EVA_ComboPayloadNetMode::Predicted;
			const UAbilitySystemComponent* AbilitySystem = Owner->GetAbilitySystem();
			ASSERT_THAT(IsTrue(AbilitySystem->HasAttributeSetForAttribute(UVA_ComboTestAttributeSet::GetRageAttribute())));

			Run(EVA_ComboPayloadRole::OwningClient);
			ASSERT_THAT(IsNear(0.f, AbilitySystem->GetNumericAttribute(UVA_ComboTestAttributeSet::GetRageAttribute()), 1e-4f,
				TEXT("never on a client, whatever NetMode says")));
			Run();
			ASSERT_THAT(IsNear(10.f, AbilitySystem->GetNumericAttribute(UVA_ComboTestAttributeSet::GetRageAttribute()), 1e-4f));
		}
	};
} // namespace VA_ComboGASPayloadTests
