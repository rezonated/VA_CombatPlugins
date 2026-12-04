// Copyright (c) 2026 Vanan Andreas.

#include "VA_AnimNotifyState_TraceWindow.h"

#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"
#include "VA_TracerComponent.h"

namespace VA_TraceWindowPrivate
{
	UVA_TracerComponent* FindTracer(const USkeletalMeshComponent* MeshComp)
	{
		const AActor* Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
		return Owner ? Owner->FindComponentByClass<UVA_TracerComponent>() : nullptr;
	}
} // namespace VA_TraceWindowPrivate

void UVA_AnimNotifyState_TraceWindow::NotifyBegin(
	USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);
	if (UVA_TracerComponent* Tracer = VA_TraceWindowPrivate::FindTracer(MeshComp))
	{
		Tracer->OpenNotifyWindow(*this, *MeshComp, Animation, EventReference.GetNotify());
	}
}

void UVA_AnimNotifyState_TraceWindow::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	if (UVA_TracerComponent* Tracer = VA_TraceWindowPrivate::FindTracer(MeshComp))
	{
		Tracer->CloseNotifyWindow(*this, *MeshComp);
	}
	Super::NotifyEnd(MeshComp, Animation, EventReference);
}

FString UVA_AnimNotifyState_TraceWindow::GetNotifyName_Implementation() const
{
	return WindowTag.IsValid() ? FString::Printf(TEXT("Trace %s"), *WindowTag.ToString()) : FString(TEXT("Trace"));
}
