// Copyright (c) 2026 Vanan Andreas.

using UnrealBuildTool;

public class VA_ComboSequencerGASTestRuntime : ModuleRules
{
	public VA_ComboSequencerGASTestRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayAbilities",
			"GameplayTags",
			"VA_ComboSequencer",
			"VA_ComboSequencerGAS",
			"VA_ComboSequencerTestRuntime"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"GameplayTasks"
		});
	}
}
