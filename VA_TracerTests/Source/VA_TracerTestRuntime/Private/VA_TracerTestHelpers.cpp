// Copyright (c) 2026 Vanan Andreas.

#include "VA_TracerTestHelpers.h"

#include "Algo/Count.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimTypes.h"
#include "Animation/Skeleton.h"
#include "HAL/IConsoleManager.h"
#include "VA_AnimNotifyState_TraceWindow.h"
#include "VA_TracerComponent.h"

namespace VA_TracerTesting
{
	FTracerHitLog::FTracerHitLog()
	{
		Handle = UVA_TracerComponent::OnAnyHit.AddLambda(
			[this](UVA_TracerComponent&, const FVA_TraceHit& Hit)
			{
				FEntry& Entry = Entries.AddDefaulted_GetRef();
				Entry.Actor = Hit.Hit.GetActor();
				Entry.Component = Hit.Hit.GetComponent();
				Entry.ImpactPoint = Hit.Hit.ImpactPoint;
				Entry.ShapeIndex = Hit.ShapeIndex;
				Entry.WindowId = Hit.WindowId;
				Entry.TargetId = Hit.TargetId;
				Entry.bFirstHitOfWindow = Hit.bFirstHitOfWindow;
			});
	}

	FTracerHitLog::~FTracerHitLog()
	{
		UVA_TracerComponent::OnAnyHit.Remove(Handle);
	}

	int32 FTracerHitLog::CountHits(const AActor* Actor) const
	{
		return Algo::CountIf(Entries, [Actor](const FEntry& Entry) { return Entry.Actor.Get() == Actor; });
	}

	const FTracerHitLog::FEntry* FTracerHitLog::FindFirst(const AActor* Actor) const
	{
		return Entries.FindByPredicate([Actor](const FEntry& Entry) { return Entry.Actor.Get() == Actor; });
	}

	FScopedConsoleValue::FScopedConsoleValue(const TCHAR* Name, int32 Value)
	{
		Variable = IConsoleManager::Get().FindConsoleVariable(Name);
		if (Variable)
		{
			Previous = Variable->GetString();
			Variable->Set(*FString::FromInt(Value), ECVF_SetByCode);
		}
	}

	FScopedConsoleValue::~FScopedConsoleValue()
	{
		if (Variable)
		{
			Variable->Set(*Previous, ECVF_SetByCode);
		}
	}

	FVA_TraceShapeSettings MakeShape(EVA_TraceShape Type, FName ComponentTag, FName StartSocket, FName EndSocket, float Radius)
	{
		FVA_TraceShapeSettings Shape;
		Shape.Shape = Type;
		Shape.ComponentTag = ComponentTag;
		Shape.StartSocket = StartSocket;
		Shape.EndSocket = EndSocket;
		Shape.Radius = Radius;
		return Shape;
	}

	FVA_TraceSettings MakeSettings(const FVA_TraceShapeSettings& Shape)
	{
		FVA_TraceSettings Settings;
		Settings.Shapes = {Shape};
		return Settings;
	}

	UAnimMontage* MakeJogMontage()
	{
		UAnimSequence* Source = LoadObject<UAnimSequence>(nullptr, TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Jog/MF_Unarmed_Jog_Fwd.MF_Unarmed_Jog_Fwd"));
		if (!Source)
		{
			return nullptr;
		}

		// Without blends, the live pose is the montage's pose from the first frame to the last
		return UAnimMontage::CreateSlotAnimationAsDynamicMontage(Source, FAnimSlotGroup::DefaultSlotName, 0.f, 0.f);
	}

	// UAnimMontage::CalculateOffsetForNotify, which only editor builds have: a notify at the start triggers just after it, and one at the end or at
	// a section's start just before it
	static EAnimEventTriggerOffsets::Type CalculateNotifyOffset(const UAnimMontage& Montage, float Time)
	{
		if (Time == 0.f)
		{
			return EAnimEventTriggerOffsets::OffsetAfter;
		}
		if (Time == Montage.GetPlayLength())
		{
			return EAnimEventTriggerOffsets::OffsetBefore;
		}
		for (const FCompositeSection& Section : Montage.CompositeSections)
		{
			if (FMath::IsNearlyEqual(Section.GetTime(), Time))
			{
				return EAnimEventTriggerOffsets::OffsetBefore;
			}
		}
		return EAnimEventTriggerOffsets::NoOffset;
	}

	UAnimMontage* MakeTraceMontage(float StartFraction, float EndFraction, const FVA_TraceSettings& Settings, FGameplayTag WindowTag)
	{
		UAnimMontage* Montage = MakeJogMontage();
		if (!Montage)
		{
			return nullptr;
		}

		UVA_AnimNotifyState_TraceWindow* Window = NewObject<UVA_AnimNotifyState_TraceWindow>(Montage);
		Window->WindowTag = WindowTag;
		Window->Settings = Settings;

		// The event that the editor's UAnimationBlueprintLibrary::AddAnimationNotifyStateEvent adds, made with runtime calls
		UAnimSequenceBase& Sequence = *Montage;
		const float Length = Sequence.GetPlayLength();
		const float Start = StartFraction * Length;
		FAnimNotifyEvent& Event = Sequence.Notifies.AddDefaulted_GetRef();
		Event.Link(&Sequence, Start);
		Event.TriggerTimeOffset = GetTriggerTimeOffsetForType(CalculateNotifyOffset(*Montage, Start));
		Event.NotifyStateClass = Window;
		Event.NotifyName = FName(*Window->GetNotifyName());
		Event.SetDuration((EndFraction - StartFraction) * Length);
		Event.EndLink.Link(&Sequence, Event.EndLink.GetTime());
#if WITH_EDITORONLY_DATA
		// The editor files every notify under a named track
		Event.Guid = FGuid::NewGuid();
		Event.TrackIndex = Sequence.AnimNotifyTracks.Num();
		Sequence.AnimNotifyTracks.AddDefaulted_GetRef().TrackName = TEXT("Trace");
#endif
		Sequence.RefreshCacheData();
		return Montage;
	}

	bool GetTraceWindowTimes(const UAnimMontage& Montage, float& OutStart, float& OutEnd)
	{
		for (const FAnimNotifyEvent& Event : Montage.Notifies)
		{
			if (Cast<UVA_AnimNotifyState_TraceWindow>(Event.NotifyStateClass))
			{
				OutStart = Event.GetTriggerTime();
				OutEnd = Event.GetEndTriggerTime();
				return true;
			}
		}
		return false;
	}
} // namespace VA_TracerTesting
