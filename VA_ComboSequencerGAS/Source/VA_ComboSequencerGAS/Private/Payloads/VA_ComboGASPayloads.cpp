// Copyright (c) 2026 Vanan Andreas.

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "ActorComponents/VA_ComboComponent.h"
#include "Execution/VA_ComboExecutor_Ability.h"
#include "GameplayPrediction.h"
#include "Payloads/VA_ComboPayload_ApplyEffect.h"
#include "Payloads/VA_ComboPayload_CancelAbilities.h"
#include "Payloads/VA_ComboPayload_GameplayCue.h"
#include "Payloads/VA_ComboPayload_GrantTags.h"
#include "Payloads/VA_ComboPayload_ModifyAttribute.h"
#include "Payloads/VA_ComboPayload_RemoveEffects.h"
#include "Payloads/VA_ComboPayload_SendGameplayEvent.h"
#include "VA_ComboSequencerGASTags.h"

namespace VA_ComboGASPayloadsPrivate
{
	// The ability system component the GAS executor bound for the owner, on the character or on its player state
	UAbilitySystemComponent* GetOwnerAbilitySystem(const FVA_ComboPayloadContext& Context)
	{
		const UVA_ComboExecutor_Ability* Executor = Context.Component ? Cast<UVA_ComboExecutor_Ability>(Context.Component->GetExecutor()) : nullptr;
		return Executor ? Executor->GetAbilitySystemComponent() : nullptr;
	}

	UAbilitySystemComponent* GetRecipient(const FVA_ComboPayloadContext& Context, EVA_ComboPayloadRecipient Recipient)
	{
		return Recipient == EVA_ComboPayloadRecipient::Self ? GetOwnerAbilitySystem(Context)
															: UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Context.Target);
	}

	// A predicted payload applies with the node ability's prediction key, so the server's copy replaces the owning client's. A server-only
	// payload applies without one, so the owning client does not take the replicated effect for its own prediction.
	FPredictionKey GetPredictionKey(const UAbilitySystemComponent& AbilitySystem, const UVA_ComboPayload& Payload)
	{
		return Payload.IsServerOnly() ? FPredictionKey() : AbilitySystem.GetPredictionKeyForNewAction();
	}

	// Cues, events and cancels read the scoped prediction key themselves. A server-only payload runs them outside the ability's window.
	template <typename FuncType> void RunOnServerOnlyTerms(UAbilitySystemComponent& AbilitySystem, const UVA_ComboPayload& Payload, FuncType&& Func)
	{
		if (Payload.IsServerOnly() && AbilitySystem.IsOwnerActorAuthoritative())
		{
			FScopedPredictionWindow NoPrediction(&AbilitySystem, FPredictionKey(), false);
			Func();
			return;
		}
		Func();
	}

	FGameplayEffectSpecHandle MakeSpec(
		const UAbilitySystemComponent& AbilitySystem, TSubclassOf<UGameplayEffect> Effect, float Level, const FVA_ComboPayloadContext& Context)
	{
		FGameplayEffectContextHandle EffectContext = AbilitySystem.MakeEffectContext();
		EffectContext.AddSourceObject(Context.Component);

		// A Hit payload's hit, for effects and cues that read where and what was hit
		if (Context.HitResult.HasValidHitObjectHandle())
		{
			EffectContext.AddHitResult(Context.HitResult);
		}
		FGameplayEffectSpecHandle Spec = AbilitySystem.MakeOutgoingSpec(Effect, Level, EffectContext);
		if (Spec.IsValid())
		{
			Spec.Data->SetSetByCallerMagnitude(VA_ComboSequencerGASTags::SetByCaller_ChargeLevel, static_cast<float>(Context.ChargeLevel));
			Spec.Data->SetSetByCallerMagnitude(VA_ComboSequencerGASTags::SetByCaller_ChargeHold, Context.RuleHoldTime);
		}
		return Spec;
	}
} // namespace VA_ComboGASPayloadsPrivate

void UVA_ComboPayload_ApplyEffectBase::ApplyTo(const FVA_ComboPayloadContext& Context, UAbilitySystemComponent* Recipient) const
{
	using namespace VA_ComboGASPayloadsPrivate;

	UAbilitySystemComponent* Source = GetOwnerAbilitySystem(Context);
	if (!Source || !Recipient || !Effect)
	{
		return;
	}

	const float EffectLevel = Level + (bAddChargeLevel ? static_cast<float>(Context.ChargeLevel) : 0.f);
	FGameplayEffectSpecHandle Spec = MakeSpec(*Source, Effect, EffectLevel, Context);
	if (!Spec.IsValid())
	{
		return;
	}

	Spec.Data->SetStackCount(Stacks);
	for (const FVA_ComboSetByCallerValue& Value : SetByCallerValues)
	{
		if (Value.Tag.IsValid())
		{
			Spec.Data->SetSetByCallerMagnitude(Value.Tag, Value.Value);
		}
	}

	// ApplyGameplayEffectSpecToTarget drops the key for every recipient when target prediction is off, so self goes through ToSelf
	const FPredictionKey PredictionKey = GetPredictionKey(*Source, *this);
	if (Recipient == Source)
	{
		Source->ApplyGameplayEffectSpecToSelf(*Spec.Data, PredictionKey);
	}
	else
	{
		Source->ApplyGameplayEffectSpecToTarget(*Spec.Data, Recipient, PredictionKey);
	}
}

UVA_ComboPayload_ApplyEffectToSelf::UVA_ComboPayload_ApplyEffectToSelf()
{
	NetMode = EVA_ComboPayloadNetMode::Predicted;
}

void UVA_ComboPayload_ApplyEffectToSelf::Execute_Implementation(const FVA_ComboPayloadContext& Context) const
{
	ApplyTo(Context, VA_ComboGASPayloadsPrivate::GetOwnerAbilitySystem(Context));
}

void UVA_ComboPayload_ApplyEffectToTarget::Execute_Implementation(const FVA_ComboPayloadContext& Context) const
{
	ApplyTo(Context, UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Context.Target));
}

UVA_ComboEffect_GrantTags::UVA_ComboEffect_GrantTags()
{
	DurationPolicy = EGameplayEffectDurationType::HasDuration;
	FSetByCallerFloat Duration;
	Duration.DataTag = VA_ComboSequencerGASTags::SetByCaller_Duration;
	DurationMagnitude = FGameplayEffectModifierMagnitude(Duration);
}

UVA_ComboPayload_GrantTags::UVA_ComboPayload_GrantTags()
{
	NetMode = EVA_ComboPayloadNetMode::Predicted;
}

void UVA_ComboPayload_GrantTags::Execute_Implementation(const FVA_ComboPayloadContext& Context) const
{
	using namespace VA_ComboGASPayloadsPrivate;

	UAbilitySystemComponent* Source = GetOwnerAbilitySystem(Context);
	if (!Source || Tags.IsEmpty())
	{
		return;
	}

	FGameplayEffectSpecHandle Spec = MakeSpec(*Source, UVA_ComboEffect_GrantTags::StaticClass(), 1.f, Context);
	if (Spec.IsValid())
	{
		Spec.Data->SetSetByCallerMagnitude(VA_ComboSequencerGASTags::SetByCaller_Duration, Seconds);
		Spec.Data->DynamicGrantedTags.AppendTags(Tags);
		Source->ApplyGameplayEffectSpecToSelf(*Spec.Data, GetPredictionKey(*Source, *this));
	}
}

void UVA_ComboPayload_RemoveEffects::Execute_Implementation(const FVA_ComboPayloadContext& Context) const
{
	UAbilitySystemComponent* RecipientSystem = VA_ComboGASPayloadsPrivate::GetRecipient(Context, Recipient);
	if (!RecipientSystem)
	{
		return;
	}

	// Owning tags are the tags an effect grants, effect tags are its asset tags
	if (!GrantedTags.IsEmpty())
	{
		RecipientSystem->RemoveActiveEffects(FGameplayEffectQuery::MakeQuery_MatchAnyOwningTags(GrantedTags), Stacks);
	}
	if (!AssetTags.IsEmpty())
	{
		RecipientSystem->RemoveActiveEffects(FGameplayEffectQuery::MakeQuery_MatchAnyEffectTags(AssetTags), Stacks);
	}
}

UVA_ComboPayload_GameplayCue::UVA_ComboPayload_GameplayCue()
{
	NetMode = EVA_ComboPayloadNetMode::Predicted;
}

void UVA_ComboPayload_GameplayCue::Execute_Implementation(const FVA_ComboPayloadContext& Context) const
{
	UAbilitySystemComponent* AbilitySystem = VA_ComboGASPayloadsPrivate::GetOwnerAbilitySystem(Context);
	if (!AbilitySystem || !CueTag.IsValid())
	{
		return;
	}

	FGameplayCueParameters Parameters;
	Parameters.Instigator = Context.Component->GetOwner();
	Parameters.EffectCauser = Context.Component->GetOwner();
	Parameters.SourceObject = Context.Component;
	if (bAtTarget && Context.Target)
	{
		Parameters.Location = Context.Target->GetActorLocation();
		Parameters.TargetAttachComponent = Context.Target->GetRootComponent();
	}

	VA_ComboGASPayloadsPrivate::RunOnServerOnlyTerms(
		*AbilitySystem, *this, [AbilitySystem, this, &Parameters]() { AbilitySystem->ExecuteGameplayCue(CueTag, Parameters); });
}

UVA_ComboPayload_SendGameplayEvent::UVA_ComboPayload_SendGameplayEvent()
{
	NetMode = EVA_ComboPayloadNetMode::Predicted;
}

void UVA_ComboPayload_SendGameplayEvent::Execute_Implementation(const FVA_ComboPayloadContext& Context) const
{
	UAbilitySystemComponent* Source = VA_ComboGASPayloadsPrivate::GetOwnerAbilitySystem(Context);
	UAbilitySystemComponent* RecipientSystem = VA_ComboGASPayloadsPrivate::GetRecipient(Context, Recipient);
	if (!Source || !RecipientSystem || !EventTag.IsValid())
	{
		return;
	}

	FGameplayEventData Payload;
	Payload.EventTag = EventTag;
	Payload.Instigator = Context.Component->GetOwner();
	Payload.Target = Recipient == EVA_ComboPayloadRecipient::Self ? Context.Component->GetOwner() : Context.Target.Get();
	VA_ComboGASPayloadsPrivate::RunOnServerOnlyTerms(
		*Source, *this, [RecipientSystem, this, &Payload]() { RecipientSystem->HandleGameplayEvent(EventTag, &Payload); });
}

UVA_ComboPayload_CancelAbilities::UVA_ComboPayload_CancelAbilities()
{
	NetMode = EVA_ComboPayloadNetMode::Predicted;
}

void UVA_ComboPayload_CancelAbilities::Execute_Implementation(const FVA_ComboPayloadContext& Context) const
{
	UAbilitySystemComponent* AbilitySystem = VA_ComboGASPayloadsPrivate::GetOwnerAbilitySystem(Context);
	if (!AbilitySystem || AbilityTags.IsEmpty())
	{
		return;
	}

	const FGameplayTagContainer ComboSteps(VA_ComboSequencerGASTags::Ability_ComboStep);
	VA_ComboGASPayloadsPrivate::RunOnServerOnlyTerms(
		*AbilitySystem, *this, [AbilitySystem, this, &ComboSteps]() { AbilitySystem->CancelAbilities(&AbilityTags, &ComboSteps); });
}

void UVA_ComboPayload_ModifyAttribute::Execute_Implementation(const FVA_ComboPayloadContext& Context) const
{
	UAbilitySystemComponent* AbilitySystem = VA_ComboGASPayloadsPrivate::GetOwnerAbilitySystem(Context);
	if (AbilitySystem && Attribute.IsValid() && AbilitySystem->HasAttributeSetForAttribute(Attribute))
	{
		AbilitySystem->ApplyModToAttribute(Attribute, Operation, Magnitude);
	}
}
