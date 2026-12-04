// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboAIUtils.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "VA_ComboBlueprintLibrary.h"

namespace VA_ComboAI
{
	UVA_ComboComponent* FindComboComponent(const AActor* Actor)
	{
		if (const AController* Controller = Cast<AController>(Actor))
		{
			Actor = Controller->GetPawn();
		}
		return UVA_ComboBlueprintLibrary::GetComboComponent(Actor);
	}

	bool StartCombo(UVA_ComboComponent& Combo, UVA_GraphAsset* Graph, FGameplayTag Tag, AActor* Target)
	{
		if (Target)
		{
			Combo.SetCurrentTarget(Target);
		}
		return Graph ? Combo.TryStartGraph(Graph) : Combo.TryStartComboByTag(Tag);
	}
} // namespace VA_ComboAI
