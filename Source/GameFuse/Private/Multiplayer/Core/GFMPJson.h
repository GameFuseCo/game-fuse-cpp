/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// GameFuse Multiplayer core: a minimal JSON reader and writer for the HTTP bodies
// (guest sign-in, tickets, /join, reconnect) and for handing message data to Blueprints.

#pragma once

#include <string>

#include "GFMPValue.h"

namespace GameFuseMP {
namespace Json {

/** Writes InValue as compact JSON. Binary values are written as arrays of byte numbers. */
std::string Write(const Value& InValue);

/**
 * Parses JSON text. Numbers without a fraction or exponent that fit in 64 bits become
 * Int, others Float. Returns false (OutValue null) if the text is not valid JSON;
 * Error then says where.
 */
bool Parse(const std::string& Text, Value& OutValue, std::string* Error = nullptr);

} // namespace Json
} // namespace GameFuseMP
