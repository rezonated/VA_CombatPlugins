// Copyright (c) 2026 Vanan Andreas.

using UnrealBuildTool;

public class VA_StressScene : ModuleRules
{
	public VA_StressScene(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"ApplicationCore",
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayTags",
			"VA_ComboSequencer",
			"VA_ComboSequencerTestRuntime",
			"VA_Tracer",
			"VA_TracerTestRuntime"
		});
	}
}
