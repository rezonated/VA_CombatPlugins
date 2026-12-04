// Copyright (c) 2026 Vanan Andreas.

using UnrealBuildTool;

public class VA_Tracer : ModuleRules
{
	public VA_Tracer(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayTags"
		});

		// MassEntity and MassCore are engine runtime modules, so no plugin needs enabling
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"MassCore",
			"MassEntity"
		});
	}
}
