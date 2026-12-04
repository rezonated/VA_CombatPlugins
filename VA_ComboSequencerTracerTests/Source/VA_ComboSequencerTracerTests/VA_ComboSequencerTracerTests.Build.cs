// Copyright (c) 2026 Vanan Andreas.

using UnrealBuildTool;

public class VA_ComboSequencerTracerTests : ModuleRules
{
	public VA_ComboSequencerTracerTests(ReadOnlyTargetRules Target) : base(Target)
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
			"AnimationBlueprintLibrary",
			"CQTest",
			"GameplayTags",
			"VA_ComboSequencer",
			"VA_ComboSequencerEditor",
			"VA_ComboSequencerTestRuntime",
			"VA_ComboSequencerTests",
			"VA_ComboSequencerTracer",
			"VA_Tracer"
		});
	}
}
