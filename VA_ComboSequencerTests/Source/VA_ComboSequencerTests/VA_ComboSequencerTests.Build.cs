// Copyright (c) 2026 Vanan Andreas.

using UnrealBuildTool;

public class VA_ComboSequencerTests : ModuleRules
{
	public VA_ComboSequencerTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"CQTest",
			"CQTestEnhancedInput",
			"Engine",
			"EnhancedInput",
			"NetCore",
			"UnrealEd",
			"VA_ComboSequencer",
			"VA_ComboSequencerTestRuntime"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"AnimationBlueprintLibrary",
			"ApplicationCore",
			"AutomationDriver",
			"GameplayTags",
			"GraphEditor",
			"ImageCore",
			"InputCore",
			"Json",
			"MessageLog",
			"MotionWarping",
			"PropertyEditor",
			"Slate",
			"SlateCore",
			"VA_ComboSequencerEditor"
		});

		// The Iris serializer tests and the PIE network component
		SetupIrisSupport(Target, true);

		// The catalog's capture of the VA_Combo Gameplay Debugger category
		SetupGameplayDebuggerSupport(Target);
	}
}
