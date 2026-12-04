// Copyright (c) 2026 Vanan Andreas.

using UnrealBuildTool;

public class VA_ComboSequencerEditor : ModuleRules
{
	public VA_ComboSequencerEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"Slate",
			"SlateCore",
			"UnrealEd",
			"GraphEditor",
			"AssetTools",
			"AdvancedPreviewScene",
			"EnhancedInput",
			"VA_ComboSequencer"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"ApplicationCore",
			"AssetRegistry",
			"DesktopPlatform",
			"EditorFramework",
			"GameplayDebugger",
			"GameplayTags",
			"InputCore",
			"Json",
			"JsonUtilities",
			"MessageLog",
			"MotionWarping",
			"Projects",
			"PropertyEditor",
			"ToolMenus"
		});
	}
}
