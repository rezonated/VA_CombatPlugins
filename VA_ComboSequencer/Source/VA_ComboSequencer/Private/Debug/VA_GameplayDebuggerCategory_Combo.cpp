// Copyright (c) 2026 Vanan Andreas.

#include "Debug/VA_GameplayDebuggerCategory_Combo.h"

#if WITH_GAMEPLAY_DEBUGGER_MENU

#include "ActorComponents/VA_ComboComponent.h"
#include "GameFramework/Actor.h"
#include "VA_ComboBlueprintLibrary.h"

FVA_GameplayDebuggerCategory_Combo::FVA_GameplayDebuggerCategory_Combo()
{
	SetDataPackReplication<FRepData>(&DataPack);
}

TSharedRef<FGameplayDebuggerCategory> FVA_GameplayDebuggerCategory_Combo::MakeInstance()
{
	return MakeShared<FVA_GameplayDebuggerCategory_Combo>();
}

void FVA_GameplayDebuggerCategory_Combo::CollectData(APlayerController* OwnerPC, AActor* DebugActor)
{
	const UVA_ComboComponent* Combo = UVA_ComboBlueprintLibrary::GetComboComponent(DebugActor);
	if (!Combo)
	{
		return;
	}

	FVA_ComboDebugState State;
	Combo->GetDebugState(State);
	if (State.bAuthority && !State.bDriver)
	{
		DataPack.ServerText =
			FString::Printf(TEXT("{yellow}Server{white}: node %s from %s, step %u, credit %.2f s (required %.2f s, elapsed %.2f s), grace window %.2f s\n"),
				*State.ServerNode, *State.ServerPreviousNode, static_cast<uint32>(State.ServerStepId), State.TimingCredit, State.LastRequiredTime,
				State.LastElapsedTime, State.GraceWindow);
		DataPack.ServerText += FString::Printf(TEXT("Event claims: %s, receipts %d, last reject: %s"),
			State.Claims.IsEmpty() ? TEXT("none") : *FString::Join(State.Claims, TEXT(", ")), State.NumReceipts, *State.LastRejectReason);
	}

	if (const AActor* Target = Combo->GetCurrentTarget())
	{
		AddShape(FGameplayDebuggerShape::MakeSegment(DebugActor->GetActorLocation(), Target->GetActorLocation(), FColor::Orange, TEXT("combo target")));
	}
}

void FVA_GameplayDebuggerCategory_Combo::DrawData(APlayerController* OwnerPC, FGameplayDebuggerCanvasContext& CanvasContext)
{
	if (const UVA_ComboComponent* Combo = UVA_ComboBlueprintLibrary::GetComboComponent(FindLocalDebugActor()))
	{
		FVA_ComboDebugState State;
		Combo->GetDebugState(State);
		CanvasContext.Printf(TEXT("{yellow}%s{white}: graph %s, node %s, pending %s, window %s"), State.bDriver ? TEXT("Driver") : TEXT("Copy"), *State.Graph,
			*State.Node, *State.PendingTrigger, State.bWindowOpen ? TEXT("{green}open{white}") : TEXT("closed"));
		CanvasContext.Printf(TEXT("Charge level %d, held %.2f s, target %s, executor %s"), State.ChargeLevel, State.ChargeHold, *State.Target, *State.Executor);
	}

	TArray<FString> Lines;
	DataPack.ServerText.ParseIntoArrayLines(Lines);
	for (const FString& Line : Lines)
	{
		CanvasContext.Print(Line);
	}
}

#endif // WITH_GAMEPLAY_DEBUGGER_MENU
