// Copyright (c) 2026 Vanan Andreas.

#include "AbilitySystemComponent.h"
#include "ActorComponents/VA_ComboComponent.h"
#include "CQTest.h"
#include "GameplayEffect.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Payloads/VA_ComboPayload_ApplyEffect.h"
#include "VA_ComboGASTestUtils.h"
#include "VA_ComboTestAbilitySystemComponent.h"
#include "VA_ComboTestCharacterGAS.h"
#include "VA_ComboTestChargingEffect.h"
#include "VA_ComboTestWorld.h"

namespace VA_ComboGASHitContextTests
{
	using namespace VA_ComboGASTests;
	using namespace VA_ComboTests;

	TEST_CLASS_WITH_FLAGS(HitContext, "VA.ComboSequencer.GAS", ComboTestFlags)
	{
		FTestWorld World;

		// An Apply Effect to Target payload with Trigger Hit on node A. A reported hit puts its hit result in the effect context.
		TEST_METHOD(ApplyEffectCarriesTheHitResult)
		{
			AVA_ComboTestCharacterGAS* Owner = CastChecked<AVA_ComboTestCharacterGAS>(
				&World.SpawnCharacter(FVector::ZeroVector, FRotator::ZeroRotator, AVA_ComboTestCharacterGAS::StaticClass()));
			AVA_ComboTestCharacterGAS* Target = CastChecked<AVA_ComboTestCharacterGAS>(
				&World.SpawnCharacter(FVector(200.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0), AVA_ComboTestCharacterGAS::StaticClass()));

			// A copy, so the payload stays out of the generated asset
			UVA_GraphAsset* Auto = CopyGraph(TEXT("CG_VA_Auto"));
			ASSERT_THAT(IsNotNull(Auto));
			const int32 A = FindNode(*Auto, TEXT("A"));
			UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(Auto->GetNodeInfo(A));
			ASSERT_THAT(IsNotNull(InfoA));
			UVA_ComboPayload_ApplyEffectToTarget* ToTarget = NewObject<UVA_ComboPayload_ApplyEffectToTarget>(InfoA);
			ToTarget->Effect = UVA_ComboTestChargingEffect::StaticClass();
			ToTarget->Trigger = EVA_ComboPayloadTrigger::Hit;
			InfoA->Payloads.Add(ToTarget);

			UVA_ComboComponent* Combo = Owner->GetComboComponent();
			Combo->RunNodePayloads(MakeStep(Auto, FindNodeOfType(*Auto, EVA_GraphNodeType::StartNode), A, 0, nullptr), EVA_ComboPayloadRole::Authority);
			FHitResult Hit(Target, nullptr, FVector(190.0, 5.0, 40.0), -FVector::XAxisVector);
			Hit.Item = 9;
			Combo->ReportHit(Hit);

			const UAbilitySystemComponent* AbilitySystem = Target->GetAbilitySystem();
			const TArray<FActiveGameplayEffectHandle> Handles = AbilitySystem->GetActiveEffects(FGameplayEffectQuery());
			ASSERT_THAT(AreEqual(1, Handles.Num()));
			const FActiveGameplayEffect* Active = AbilitySystem->GetActiveGameplayEffect(Handles[0]);
			ASSERT_THAT(IsNotNull(Active));
			const FHitResult* ContextHit = Active->Spec.GetContext().GetHitResult();
			ASSERT_THAT(IsNotNull(ContextHit));
			ASSERT_THAT(AreEqual(9, ContextHit->Item));
			ASSERT_THAT(IsTrue(ContextHit->GetActor() == Target));
			ASSERT_THAT(IsTrue(ContextHit->ImpactPoint.Equals(FVector(190.0, 5.0, 40.0))));
		}
	};
} // namespace VA_ComboGASHitContextTests
