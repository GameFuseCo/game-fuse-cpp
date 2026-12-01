/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// The multiplayer core's platform interfaces implemented with Unreal: FHttpModule for HTTP,
// FWebSocketsModule (IWebSocket, binary messages) for room sockets, FTSTicker for timers and
// GConfig (GameUserSettings.ini) for the saved guest token and room session. Every callback
// into the core is queued to the game thread, never run inside the call that started it.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

#include <string>

#include "Multiplayer/Core/GFMPTransport.h"
#include "Multiplayer/Core/GFMPValue.h"

namespace GameFuseMPUnreal {

/** The platform the subsystem gives its core client. */
GameFuseMP::FPlatform MakeUnrealPlatform();

std::string ToStd(const FString& Text);
FString ToFString(const std::string& Text);

/** Core value <-> Unreal JSON value. Numbers that are whole and fit in 2^53 become integers. */
TSharedPtr<FJsonValue> ToJsonValue(const GameFuseMP::Value& InValue);
GameFuseMP::Value FromJsonValue(const TSharedPtr<FJsonValue>& InValue);

} // namespace GameFuseMPUnreal
