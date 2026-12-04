// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTCompositeNode.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Object.h"
#include "BehaviorTree/BlackboardData.h"
#include "BehaviorTree/Tasks/BTTask_Wait.h"
#include "BehaviorTree/VA_BTTask_RunCombo.h"
#include "Graph/VA_GraphAsset.h"

namespace VA_ComboAITests
{
	// The blackboard key the Run Combo tasks of built trees read their target from
	inline const FName TargetKeyName = TEXT("Target");

	// Builds a behavior tree in code, with a blackboard that has the actor key Target. The behavior tree manager runs copies of the nodes, so
	// tests find a running node by its name.
	struct FBehaviorTreeBuilder
	{
		UBehaviorTree* Tree = nullptr;

		FBehaviorTreeBuilder()
		{
			Tree = NewObject<UBehaviorTree>(GetTransientPackage());
			UBlackboardData* Blackboard = NewObject<UBlackboardData>(Tree);
			FBlackboardEntry& Entry = Blackboard->Keys.AddDefaulted_GetRef();
			Entry.EntryName = TargetKeyName;
			UBlackboardKeyType_Object* KeyType = NewObject<UBlackboardKeyType_Object>(Blackboard);
			KeyType->BaseClass = AActor::StaticClass();
			Entry.KeyType = KeyType;
			Blackboard->UpdateParentKeys();
			Tree->BlackboardAsset = Blackboard;
		}

		template <typename T> T& SetRoot()
		{
			T* Root = NewObject<T>(Tree);
			Tree->RootNode = Root;
			return *Root;
		}

		template <typename T> T& AddTask(UBTCompositeNode& Parent, UBTDecorator* Decorator = nullptr)
		{
			T* Task = NewObject<T>(Tree);
			FBTCompositeChild& Child = Parent.Children.AddDefaulted_GetRef();
			Child.ChildTask = Task;
			if (Decorator)
			{
				Child.Decorators.Add(Decorator);
			}
			return *Task;
		}

		UVA_BTTask_RunCombo& AddRunCombo(UBTCompositeNode& Parent, UVA_GraphAsset* Graph)
		{
			UVA_BTTask_RunCombo& Run = AddTask<UVA_BTTask_RunCombo>(Parent);
			Run.ComboAsset = Graph;
			Run.TargetKey.SelectedKeyName = TargetKeyName;
			return Run;
		}

		void AddWait(UBTCompositeNode& Parent, const TCHAR* Name, UBTDecorator* Decorator = nullptr, float Seconds = 30.f)
		{
			UBTTask_Wait& Wait = AddTask<UBTTask_Wait>(Parent, Decorator);
			Wait.NodeName = Name;
			Wait.WaitTime = FValueOrBBKey_Float(Seconds);
		}
	};
} // namespace VA_ComboAITests
