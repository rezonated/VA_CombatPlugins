// Copyright (c) 2026 Vanan Andreas.

#include "Interfaces/IPluginManager.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "VA_ComboSequencerLog.h"

#if WITH_GAMEPLAY_DEBUGGER_MENU
#include "Debug/VA_GameplayDebuggerCategory_Combo.h"
#include "GameplayDebugger.h"
#endif

class FVA_ComboSequencerModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		IPluginManager& PluginManager = IPluginManager::Get();
		if (PluginManager.FindEnabledPlugin(TEXT("GameplayAbilities")) && !PluginManager.FindEnabledPlugin(TEXT("VA_ComboSequencerGAS")))
		{
			UE_LOG(LogVA_ComboSequencer, Display,
				TEXT("GameplayAbilities is enabled but VA_ComboSequencerGAS is not. Combo nodes run on the native montage executor. Enable "
					 "VA_ComboSequencerGAS to run them as gameplay abilities."));
		}

#if WITH_GAMEPLAY_DEBUGGER_MENU
		IGameplayDebugger& GameplayDebugger = IGameplayDebugger::Get();
		GameplayDebugger.RegisterCategory(FVA_GameplayDebuggerCategory_Combo::CategoryName,
			IGameplayDebugger::FOnGetCategory::CreateStatic(&FVA_GameplayDebuggerCategory_Combo::MakeInstance));
		GameplayDebugger.NotifyCategoriesChanged();
#endif
	}

	virtual void ShutdownModule() override
	{
#if WITH_GAMEPLAY_DEBUGGER_MENU
		if (IGameplayDebugger::IsAvailable())
		{
			IGameplayDebugger& GameplayDebugger = IGameplayDebugger::Get();
			GameplayDebugger.UnregisterCategory(FVA_GameplayDebuggerCategory_Combo::CategoryName);
			GameplayDebugger.NotifyCategoriesChanged();
		}
#endif
	}
};

IMPLEMENT_MODULE(FVA_ComboSequencerModule, VA_ComboSequencer)
