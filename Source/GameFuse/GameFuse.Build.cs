/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

using System.IO;
using Microsoft.Extensions.Logging;
using UnrealBuildTool;

public class GameFuse : ModuleRules {
	private static bool bWarnedNoWebRTC = false;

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

		// P2P Multiplayer's direct connections use the WebRTC library that ships with the engine
		// (data channels only), so the plugin carries no binaries of its own. Where the engine has
		// no WebRTC for the target platform, direct connections report a clear error and the relay
		// setup still works.
		if (EngineHasWebRTC(Target)) {
			AddEngineThirdPartyPrivateStaticDependencies(Target, "WebRTC");
			PrivateDefinitions.Add("GAMEFUSE_WITH_WEBRTC=1");
		} else {
			PrivateDefinitions.Add("GAMEFUSE_WITH_WEBRTC=0");
			// One warning line, so nobody finds out from a player that direct connections are missing from this build.
			if (!bWarnedNoWebRTC) {
				bWarnedNoWebRTC = true;
				Target.Logger.LogWarning("GameFuse: this engine has no WebRTC library for {Platform} ({Architecture}), so in this build a P2P Multiplayer join on the direct (p2p) setup will answer no_direct. The relay setup still works.", Target.Platform, Target.Architecture);
			}
		}
	}

	// The engine's WebRTC folder holds one folder for each version it ships (5414 in UE 5.5 to 5.9).
	// 5414 is tried first; otherwise the newest version folder that has headers is used.
	private static string FindWebRTCRoot(ReadOnlyTargetRules Target) {
		string Folder = Path.Combine(Target.UEThirdPartySourceDirectory, "WebRTC");
		if (!File.Exists(Path.Combine(Folder, "WebRTC.Build.cs"))) {
			return null;
		}
		string First = Path.Combine(Folder, "5414");
		if (Directory.Exists(Path.Combine(First, "Include"))) {
			return First;
		}
		string Best = null;
		foreach (string Candidate in Directory.GetDirectories(Folder)) {
			if (Directory.Exists(Path.Combine(Candidate, "Include")) && Directory.Exists(Path.Combine(Candidate, "Lib")) && (Best == null || string.CompareOrdinal(Path.GetFileName(Candidate), Path.GetFileName(Best)) > 0)) {
				Best = Candidate;
			}
		}
		return Best;
	}

	// The same platforms as the engine's WebRTC module (Engine/Source/ThirdParty/WebRTC/WebRTC.Build.cs):
	// Windows, Linux x64, Mac, iOS and Android, and only when this engine install has the library for
	// the target platform.
	private static bool EngineHasWebRTC(ReadOnlyTargetRules Target) {
		string Root = FindWebRTCRoot(Target);
		if (Root == null) {
			return false;
		}
		string Lib = Path.Combine(Root, "Lib");
		if (Target.Platform.IsInGroup(UnrealPlatformGroup.Windows)) {
			return File.Exists(Path.Combine(Lib, Target.Architecture == UnrealArch.Arm64 ? "WinArm64" : "Win64", "Release", "webrtc.lib"));
		}
		if (Target.IsInPlatformGroup(UnrealPlatformGroup.Unix)) {
			return Target.Architecture == UnrealArch.X64 && File.Exists(Path.Combine(Lib, Target.Platform.ToString(), Target.Architecture.LinuxName, "Release", "libwebrtc.a"));
		}
		if (Target.Platform == UnrealTargetPlatform.Mac || Target.Platform == UnrealTargetPlatform.IOS) {
			return File.Exists(Path.Combine(Lib, Target.Platform.ToString(), "Release", "libwebrtc.a"));
		}
		if (Target.IsInPlatformGroup(UnrealPlatformGroup.Android)) {
			return File.Exists(Path.Combine(Lib, Target.Platform.ToString(), "arm64-v8a", "Release", "libwebrtc.a"));
		}
		return false;
	}
}
