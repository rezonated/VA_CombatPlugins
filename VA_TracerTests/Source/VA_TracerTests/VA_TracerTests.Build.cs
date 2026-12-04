// Copyright (c) 2026 Vanan Andreas.

using UnrealBuildTool;

public class VA_TracerTests : ModuleRules
{
	public VA_TracerTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"CQTest",
			"Engine",
			"GameplayTags",
			"MassEntity",
			"UnrealEd",
			"VA_Tracer",
			"VA_TracerTestRuntime"
		});
	}
}
