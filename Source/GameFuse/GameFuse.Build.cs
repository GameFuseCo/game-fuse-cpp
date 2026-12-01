/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  All rights reserved.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

using UnrealBuildTool;

public class GameFuse : ModuleRules {
	public GameFuse(ReadOnlyTargetRules Target) : base(Target) {
		PublicDependencyModuleNames.AddRange(new[] { "HTTP", "Json" }); // (Json: public multiplayer headers use FJsonValue)
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(
			new[] {
				"Core",
				"CoreUObject",
				"HTTP",
				"Json",
				"JsonUtilities",
				"Engine",
				"EngineSettings", // UGeneralProjectSettings (project version for error reports)
				"Projects", // IPluginManager (plugin version for error reports)
				"Slate",
				"SlateCore",
				"WebSockets" // multiplayer room sockets (IWebSocket)
			}
		);
	}
}