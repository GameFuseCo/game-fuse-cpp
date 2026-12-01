/**
 *  Copyright (c) 2026 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

using UnrealBuildTool;

public class GameFuseTests : ModuleRules {
	public GameFuseTests(ReadOnlyTargetRules Target) : base(Target) {
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new[] {
				"Core", 
				"GameFuse", 
				"Json", 
				"JsonUtilities",
				"HTTP"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new[] {
				"CoreUObject",
				"Engine",
				"Slate",
				"SlateCore",
				"FunctionalTesting"
			}
		);

		// This is required for automation tests
		bTreatAsEngineModule = true;
		bUseUnity = false;
	}
}