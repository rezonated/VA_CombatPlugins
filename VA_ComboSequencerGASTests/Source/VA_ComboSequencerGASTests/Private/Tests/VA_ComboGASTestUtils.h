// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "ActorComponents/VA_ComboComponent.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifyStates/VA_AnimNotifyState_Tags.h"
#include "Execution/VA_ComboExecutor_Ability.h"
#include "Execution/VA_ComboNodeAbilitySettings.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Net/VA_ComboAbilityTargetData.h"
#include "UObject/Package.h"
#include "VA_ComboSequencerTags.h"
#include "VA_ComboSequencerGASTags.h"
#include "VA_ComboTestCharacter.h"
#include "VA_ComboTestWorld.h"

namespace VA_ComboGASTests
{
	constexpr EAutomationTestFlags ComboTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	inline UVA_ComboExecutor_Ability* GetAbilityExecutor(const AVA_ComboTestCharacter& Character)
	{
		return Cast<UVA_ComboExecutor_Ability>(Character.GetComboComponent()->GetExecutor());
	}

	// The event a remote client's ability activation carries for Step
	inline FGameplayEventData MakeStepEvent(const AActor& Owner, const FVA_ComboStep& Step)
	{
		FGameplayEventData EventData;
		EventData.EventTag = VA_ComboSequencerGASTags::Ability_Attack;
		EventData.Instigator = &Owner;
		EventData.Target = &Owner;
		EventData.TargetData.Add(new FVA_ComboAbilityTargetData(Step));
		return EventData;
	}

	// Trigger time of the first TransitionWindow notify state
	inline float GetWindowStart(const UAnimMontage& Montage)
	{
		for (const FAnimNotifyEvent& Event : Montage.Notifies)
		{
			const UVA_AnimNotifyState_Tags* TagsNotify = Cast<UVA_AnimNotifyState_Tags>(Event.NotifyStateClass);
			if (TagsNotify && TagsNotify->Tags.HasTagExact(VA_ComboSequencerTags::State_TransitionWindow))
			{
				return Event.GetTriggerTime();
			}
		}
		return -1.f;
	}

	// Edits combo nodes of a generated graph. Restore puts the original node settings and montages back, also when a test fails.
	struct FNodeOverride
	{
		// Sets AbilityClass on the combo node NodeName, or on every combo node without a name
		void SetAbilityClass(UVA_GraphAsset* Graph, TSubclassOf<UGameplayAbility> AbilityClass, const TCHAR* NodeName = nullptr)
		{
			for (UVA_GraphNodeInfo* NodeInfo : FindNodes(Graph, NodeName))
			{
				SavedSettings.Add({NodeInfo, NodeInfo->ExecutionSettings.Get()});
				UVA_ComboNodeAbilitySettings* Settings = NewObject<UVA_ComboNodeAbilitySettings>(GetTransientPackage());
				Settings->AbilityClass = AbilityClass;
				NodeInfo->ExecutionSettings = Settings;
			}
		}

		void SetMontage(UVA_GraphAsset* Graph, const TCHAR* NodeName, UAnimMontage* Montage)
		{
			for (UVA_GraphNodeInfo* NodeInfo : FindNodes(Graph, NodeName))
			{
				SavedMontages.Add({NodeInfo, NodeInfo->Montage.Get()});
				NodeInfo->Montage = Montage;
			}

			// The transition timing cache holds times of the old montage
			Graph->RebuildLookups();
			EditedGraphs.AddUnique(Graph);
		}

		void Restore()
		{
			for (const TPair<TWeakObjectPtr<UVA_GraphNodeInfo>, UVA_ComboNodeExecutionSettings*>& Entry : SavedSettings)
			{
				if (UVA_GraphNodeInfo* NodeInfo = Entry.Key.Get())
				{
					NodeInfo->ExecutionSettings = Entry.Value;
				}
			}

			for (int32 Index = SavedMontages.Num() - 1; Index >= 0; --Index)
			{
				if (UVA_GraphNodeInfo* NodeInfo = SavedMontages[Index].Key.Get())
				{
					NodeInfo->Montage = SavedMontages[Index].Value;
				}
			}

			for (const TWeakObjectPtr<UVA_GraphAsset>& Graph : EditedGraphs)
			{
				if (Graph.IsValid())
				{
					Graph->RebuildLookups();
				}
			}

			SavedSettings.Reset();
			SavedMontages.Reset();
			EditedGraphs.Reset();
		}

	private:
		static TArray<UVA_GraphNodeInfo*> FindNodes(UVA_GraphAsset* Graph, const TCHAR* NodeName)
		{
			TArray<UVA_GraphNodeInfo*> NodeInfos;
			if (Graph)
			{
				for (const FVA_GraphNode& Node : Graph->Nodes)
				{
					UVA_GraphNodeInfo* NodeInfo = Cast<UVA_GraphNodeInfo>(Node.NodeInfo);
					if (NodeInfo && (!NodeName || NodeInfo->NodeName == FName(NodeName)))
					{
						NodeInfos.Add(NodeInfo);
					}
				}
			}
			return NodeInfos;
		}

		TArray<TPair<TWeakObjectPtr<UVA_GraphNodeInfo>, UVA_ComboNodeExecutionSettings*>> SavedSettings;
		TArray<TPair<TWeakObjectPtr<UVA_GraphNodeInfo>, UAnimMontage*>> SavedMontages;
		TArray<TWeakObjectPtr<UVA_GraphAsset>> EditedGraphs;
	};
} // namespace VA_ComboGASTests
