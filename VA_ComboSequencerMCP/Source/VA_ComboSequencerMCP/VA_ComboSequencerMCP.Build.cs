// Copyright (c) 2026 Vanan Andreas.

using UnrealBuildTool;

public class VA_ComboSequencerMCP : ModuleRules
{
	public VA_ComboSequencerMCP(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"JsonUtilities",
			"ToolsetRegistry"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"AssetRegistry",
			"Engine",
			"Json",
			"UnrealEd",
			"VA_ComboSequencer",
			"VA_ComboSequencerEditor"
		});
	}
}
