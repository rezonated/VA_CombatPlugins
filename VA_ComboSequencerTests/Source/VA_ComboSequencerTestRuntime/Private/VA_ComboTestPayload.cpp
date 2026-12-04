// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboTestPayload.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Engine/World.h"

TArray<UVA_ComboTestPayload::FRun>& UVA_ComboTestPayload::GetRuns()
{
	static TArray<FRun> Runs;
	return Runs;
}

int32 UVA_ComboTestPayload::CountRuns(FName Label, const UWorld* World)
{
	int32 Count = 0;
	for (const FRun& Run : GetRuns())
	{
		Count += Run.Label == Label && (!World || Run.World.Get() == World) ? 1 : 0;
	}
	return Count;
}

void UVA_ComboTestPayload::Execute_Implementation(const FVA_ComboPayloadContext& Context) const
{
	FRun& Run = GetRuns().AddDefaulted_GetRef();
	Run.Label = Label;
	Run.World = Context.Component ? Context.Component->GetWorld() : nullptr;
	Run.Target = Context.Target;
	Run.NodeIndex = Context.NodeIndex;
	Run.ChargeLevel = Context.ChargeLevel;
	Run.RuleHoldTime = Context.RuleHoldTime;
	Run.Role = Context.Role;
	Run.HitResult = Context.HitResult;
}
