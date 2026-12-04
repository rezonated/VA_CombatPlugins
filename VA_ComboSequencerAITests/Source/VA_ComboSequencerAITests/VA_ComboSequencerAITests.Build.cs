// Copyright (c) 2026 Vanan Andreas.

using UnrealBuildTool;

public class VA_ComboSequencerAITests : ModuleRules
{
	public VA_ComboSequencerAITests(ReadOnlyTargetRules Target) : base(Target)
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
			"EnhancedInput",
			"GameplayStateTreeModule",
			"GameplayTags",
			"PropertyBindingUtils",
			"StateTreeEditorModule",
			"StateTreeModule",
			"VA_ComboSequencer",
			"VA_ComboSequencerAI",
			"VA_ComboSequencerAITestRuntime",
			"VA_ComboSequencerTestRuntime",
			"VA_ComboSequencerTests"
		});
	}
}
