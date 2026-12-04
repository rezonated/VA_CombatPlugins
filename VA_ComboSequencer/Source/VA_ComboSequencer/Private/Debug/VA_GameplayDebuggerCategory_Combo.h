// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"

#if WITH_GAMEPLAY_DEBUGGER_MENU

#include "GameplayDebuggerCategory.h"

class AActor;
class APlayerController;

// "VA_Combo": the debug actor's combo state. The part this machine sees is read where it draws. The server's view of a remote driver (its
// node, timing credit, event claims and last reject) is collected on the server and replicated, so a client shows both side by side.
class FVA_GameplayDebuggerCategory_Combo : public FGameplayDebuggerCategory
{
public:
	FVA_GameplayDebuggerCategory_Combo();

	virtual void CollectData(APlayerController* OwnerPC, AActor* DebugActor) override;
	virtual void DrawData(APlayerController* OwnerPC, FGameplayDebuggerCanvasContext& CanvasContext) override;

	static TSharedRef<FGameplayDebuggerCategory> MakeInstance();

	static constexpr const TCHAR* CategoryName = TEXT("VA_Combo");

private:
	struct FRepData
	{
		FString ServerText;

		void Serialize(FArchive& Ar) { Ar << ServerText; }
	};
	FRepData DataPack;
};

#endif // WITH_GAMEPLAY_DEBUGGER_MENU
