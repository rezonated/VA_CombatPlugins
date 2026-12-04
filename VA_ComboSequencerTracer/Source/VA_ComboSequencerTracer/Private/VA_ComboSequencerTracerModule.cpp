// Copyright (c) 2026 Vanan Andreas.

#include "Animation/AnimMontage.h"
#include "Graph/VA_ComboHitWindows.h"
#include "Modules/ModuleManager.h"
#include "VA_AnimNotifyState_TraceWindow.h"

namespace VA_ComboTracerModulePrivate
{
	// The montage's VA Trace Window notify states, for the combo's validation and frame data
	void GetTraceWindows(const UAnimMontage& Montage, TArray<FVA_ComboHitWindow>& OutWindows)
	{
		for (const FAnimNotifyEvent& Notify : Montage.Notifies)
		{
			if (const UVA_AnimNotifyState_TraceWindow* NotifyState = Cast<UVA_AnimNotifyState_TraceWindow>(Notify.NotifyStateClass))
			{
				FVA_ComboHitWindow& Window = OutWindows.AddDefaulted_GetRef();
				Window.StartTime = Notify.GetTriggerTime();
				Window.EndTime = Notify.GetEndTriggerTime();
				Window.EventTag = NotifyState->WindowTag;
			}
		}
	}
} // namespace VA_ComboTracerModulePrivate

class FVA_ComboSequencerTracerModule : public IModuleInterface
{
public:
	virtual void StartupModule() override { FVA_ComboHitWindows::GetHitWindows.BindStatic(&VA_ComboTracerModulePrivate::GetTraceWindows); }

	virtual void ShutdownModule() override { FVA_ComboHitWindows::GetHitWindows.Unbind(); }
};

IMPLEMENT_MODULE(FVA_ComboSequencerTracerModule, VA_ComboSequencerTracer)
