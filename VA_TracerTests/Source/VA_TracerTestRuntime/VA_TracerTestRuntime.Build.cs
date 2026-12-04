// Copyright (c) 2026 Vanan Andreas.

using UnrealBuildTool;

public class VA_TracerTestRuntime : ModuleRules
{
	public VA_TracerTestRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayTags",
			"VA_Tracer"
		});
	}
}
