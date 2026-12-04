// Copyright (c) 2026 Vanan Andreas.

using UnrealBuildTool;

public class VA_ComboSequencer : ModuleRules
{
	public VA_ComboSequencer(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayTags",
			"EnhancedInput",
			"NetCore"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"InputCore",
			"MotionWarping",
			"Projects"
		});

		// Graph validation finds the combo assets that link to an asset through the asset registry
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("AssetRegistry");
		}

		// The public Iris serializer header includes IrisCore headers.
		SetupIrisSupport(Target, true);

		// The VA_Combo gameplay debugger category. Builds without the gameplay debugger, such as shipping, compile it out.
		SetupGameplayDebuggerSupport(Target);
	}
}
