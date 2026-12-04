// Copyright (c) 2026 Vanan Andreas.

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "ToolsetRegistry/UToolsetRegistry.h"
#include "VA_ComboGraphToolset.h"

// Registers the combo graph tools with the toolset registry, which the Unreal MCP server serves
class FVA_ComboSequencerMCPModule : public IModuleInterface
{
public:
	virtual void StartupModule() override { UToolsetRegistry::RegisterToolsetClass(UVA_ComboGraphToolset::StaticClass()); }

	virtual void ShutdownModule() override { UToolsetRegistry::UnregisterToolsetClass(UVA_ComboGraphToolset::StaticClass()); }
};

IMPLEMENT_MODULE(FVA_ComboSequencerMCPModule, VA_ComboSequencerMCP)
