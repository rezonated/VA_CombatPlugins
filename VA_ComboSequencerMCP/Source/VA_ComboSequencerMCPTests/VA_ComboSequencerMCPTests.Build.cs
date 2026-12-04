// Copyright (c) 2026 Vanan Andreas.

using UnrealBuildTool;

public class VA_ComboSequencerMCPTests : ModuleRules
{
	public VA_ComboSequencerMCPTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"CQTest",
			"EnhancedInput",
			"HTTP",
			"HTTPServer",
			"Json",
			"ModelContextProtocol",
			"ModelContextProtocolEngine",
			"ToolsetRegistry",
			"UnrealEd",
			"VA_ComboSequencer",
			"VA_ComboSequencerEditor",
			"VA_ComboSequencerMCP"
		});
	}
}
