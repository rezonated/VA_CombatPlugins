// Copyright (c) 2026 Vanan Andreas.

using UnrealBuildTool;

public class VA_ComboSequencerGASTests : ModuleRules
{
	public VA_ComboSequencerGASTests(ReadOnlyTargetRules Target) : base(Target)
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
			"AIModule",
			"CQTest",
			"CQTestEnhancedInput",
			"GameplayAbilities",
			"GameplayTags",
			"GameplayTasks",
			"UnrealEd",
			"VA_ComboSequencer",
			"VA_ComboSequencerGAS",
			"VA_ComboSequencerGASTestRuntime",
			"VA_ComboSequencerTestRuntime",
			"VA_ComboSequencerTests"
		});
	}
}
