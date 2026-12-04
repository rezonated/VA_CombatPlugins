// Copyright (c) 2026 Vanan Andreas.

using UnrealBuildTool;

public class VA_ComboSequencerAITestRuntime : ModuleRules
{
	public VA_ComboSequencerAITestRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"AIModule",
			"Core",
			"CoreUObject",
			"Engine",
			"Gauntlet",
			"StateTreeModule",
			"VA_ComboSequencer",
			"VA_ComboSequencerAI",
			"VA_ComboSequencerTestRuntime"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"GameplayStateTreeModule"
		});
	}
}
