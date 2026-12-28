/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// P2P Multiplayer's direct connections: the core's IP2PPeer made with the WebRTC library
// that ships with Unreal Engine (the engine module "WebRTC", data channels only). On a
// platform where the engine has no WebRTC, the factory says so and only the relay setup works.

#pragma once

#include <memory>

#include "Multiplayer/Core/GFP2PPeer.h"

namespace GameFuseMPUnreal {

/** Never null. Its Unavailable() says why when direct connections cannot be made on this platform. */
std::shared_ptr<GameFuseMP::IP2PPeerFactory> MakeP2PPeerFactory();

/** Whether this build has the engine's WebRTC module. */
bool HasWebRTC();

} // namespace GameFuseMPUnreal
