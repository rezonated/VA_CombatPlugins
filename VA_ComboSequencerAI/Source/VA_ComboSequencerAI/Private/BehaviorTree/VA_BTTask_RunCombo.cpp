// Copyright (c) 2026 Vanan Andreas.

#include "BehaviorTree/VA_BTTask_RunCombo.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Object.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "Graph/VA_GraphAsset.h"
#include "VA_ComboAIUtils.h"
#include "VA_ComboSequencerLog.h"
#include "VisualLogger/VisualLogger.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VA_BTTask_RunCombo)

namespace
{
	// Per behavior tree component: the component whose run the task waits for and the binding to the run's end
	struct FRunComboMemory
	{
		TWeakObjectPtr<UVA_ComboComponent> Combo;
		FDelegateHandle FinishedHandle;
	};

	void StopWaiting(FRunComboMemory& Memory)
	{
		if (UVA_ComboComponent* Combo = Memory.Combo.Get())
		{
			Combo->OnComboGraphFinishedNative.Remove(Memory.FinishedHandle);
		}
		Memory.Combo.Reset();
		Memory.FinishedHandle.Reset();
	}
} // namespace

UVA_BTTask_RunCombo::UVA_BTTask_RunCombo(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	NodeName = TEXT("Run Combo");
	INIT_TASK_NODE_NOTIFY_FLAGS();

	TargetKey.AddObjectFilter(this, GET_MEMBER_NAME_CHECKED(UVA_BTTask_RunCombo, TargetKey), AActor::StaticClass());
	TargetKey.AllowNoneAsValue(true);
}

void UVA_BTTask_RunCombo::InitializeFromAsset(UBehaviorTree& Asset)
{
	Super::InitializeFromAsset(Asset);

	if (const UBlackboardData* Blackboard = GetBlackboardAsset())
	{
		TargetKey.ResolveSelectedKey(*Blackboard);
	}
}

EBTNodeResult::Type UVA_BTTask_RunCombo::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	UVA_ComboComponent* Combo = VA_ComboAI::FindComboComponent(OwnerComp.GetOwner());
	if (!Combo)
	{
		UE_VLOG(OwnerComp.GetOwner(), LogVA_ComboSequencer, Warning, TEXT("Run Combo: the pawn has no VA_ComboComponent"));
		return EBTNodeResult::Failed;
	}

	const UBlackboardComponent* Blackboard = OwnerComp.GetBlackboardComponent();
	AActor* Target = Blackboard && !TargetKey.IsNone() ? Cast<AActor>(Blackboard->GetValue<UBlackboardKeyType_Object>(TargetKey.GetSelectedKeyID())) : nullptr;
	if (!VA_ComboAI::StartCombo(*Combo, ComboAsset, ComboTag, Target))
	{
		return EBTNodeResult::Failed;
	}

	// A run whose nodes all completed at once has already ended
	if (!Combo->IsGraphRunning())
	{
		return EBTNodeResult::Succeeded;
	}

	FRunComboMemory* Memory = CastInstanceNodeMemory<FRunComboMemory>(NodeMemory);
	Memory->Combo = Combo;
	Memory->FinishedHandle =
		Combo->OnComboGraphFinishedNative.AddWeakLambda(&OwnerComp, [this, &OwnerComp]() { FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded); });
	return EBTNodeResult::InProgress;
}

EBTNodeResult::Type UVA_BTTask_RunCombo::AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	// Unbound before the stop, so the run's end does not finish the task a second time
	FRunComboMemory* Memory = CastInstanceNodeMemory<FRunComboMemory>(NodeMemory);
	UVA_ComboComponent* Combo = Memory->Combo.Get();
	StopWaiting(*Memory);
	if (Combo)
	{
		Combo->StopGraph();
	}
	return EBTNodeResult::Aborted;
}

void UVA_BTTask_RunCombo::OnTaskFinished(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTNodeResult::Type TaskResult)
{
	StopWaiting(*CastInstanceNodeMemory<FRunComboMemory>(NodeMemory));
	Super::OnTaskFinished(OwnerComp, NodeMemory, TaskResult);
}

uint16 UVA_BTTask_RunCombo::GetInstanceMemorySize() const
{
	return sizeof(FRunComboMemory);
}

void UVA_BTTask_RunCombo::InitializeMemory(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTMemoryInit::Type InitType) const
{
	InitializeNodeMemory<FRunComboMemory>(NodeMemory, InitType);
}

void UVA_BTTask_RunCombo::CleanupMemory(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTMemoryClear::Type CleanupType) const
{
	// A tree torn down while the task waits leaves no binding on the combo component
	StopWaiting(*CastInstanceNodeMemory<FRunComboMemory>(NodeMemory));
	CleanupNodeMemory<FRunComboMemory>(NodeMemory, CleanupType);
}

FString UVA_BTTask_RunCombo::GetStaticDescription() const
{
	const FString Combo = ComboAsset ? GetNameSafe(ComboAsset) : ComboTag.ToString();
	return TargetKey.SelectedKeyName.IsNone()
			 ? FString::Printf(TEXT("%s: %s"), *Super::GetStaticDescription(), *Combo)
			 : FString::Printf(TEXT("%s: %s at %s"), *Super::GetStaticDescription(), *Combo, *TargetKey.SelectedKeyName.ToString());
}
