// Copyright (c) 2026 Vanan Andreas.

#include "Payloads/VA_ComboPayload.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Payloads/VA_ComboPayload_AddLooseTag.h"
#include "Payloads/VA_ComboPayload_SendComboEvent.h"

UVA_ComboPayload_SendComboEvent::UVA_ComboPayload_SendComboEvent()
{
	NetMode = EVA_ComboPayloadNetMode::Predicted;
}

void UVA_ComboPayload_SendComboEvent::Execute_Implementation(const FVA_ComboPayloadContext& Context) const
{
	if (Context.Component)
	{
		Context.Component->SendComboEvent(EventTag);
	}
}

UVA_ComboPayload_AddLooseTag::UVA_ComboPayload_AddLooseTag()
{
	NetMode = EVA_ComboPayloadNetMode::Predicted;
}

void UVA_ComboPayload_AddLooseTag::Execute_Implementation(const FVA_ComboPayloadContext& Context) const
{
	if (Context.Component)
	{
		Context.Component->AddLooseTagFor(Tag, Seconds);
	}
}
