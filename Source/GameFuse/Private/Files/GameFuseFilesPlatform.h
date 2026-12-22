/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// What the game files core (Files/Core/GFFiles.h) needs from the platform, implemented with
// Unreal: FHttpModule for the GET and IFileManager / FFileHelper for the copies on the device.

#pragma once

#include "CoreMinimal.h"

#include <memory>

#include "Files/Core/GFFiles.h"

namespace GameFuseFilesUnreal {

std::shared_ptr<GameFuseFiles::IHttp> MakeUnrealHttp();
std::shared_ptr<GameFuseFiles::IDisk> MakeUnrealDisk();

/** <ProjectSavedDir>/GameFuse/Files/<game id> as a full path, or empty for game id 0. */
FString StoreRoot(int32 GameId);

} // namespace GameFuseFilesUnreal
