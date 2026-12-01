/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// GameFuse Multiplayer core: MessagePack, enough to round-trip JSON-like values with the
// multiplayer host (which packs with msgpackr): nil, bool, every int width, float32/64,
// str, bin, array, map. Extension values (msgpackr writes `undefined` as fixext1 0/0)
// decode as null.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "GFMPValue.h"

namespace GameFuseMP {
namespace MsgPack {

/** Appends the encoding of InValue to Out. Map keys are written as strings. */
void Encode(const Value& InValue, std::vector<uint8_t>& Out);

/** The encoding of InValue. */
std::vector<uint8_t> Encode(const Value& InValue);

/**
 * Decodes one value starting at Data[Offset] and moves Offset past it.
 * Returns false (and leaves OutValue null) if the bytes are cut short or not valid;
 * Error then says what was wrong. Map keys that are not strings are turned into strings.
 */
bool Decode(const uint8_t* Data, size_t Size, size_t& Offset, Value& OutValue, std::string* Error = nullptr);

/** Decodes all of Bytes as one value. Fails if anything is left over. */
bool Decode(const std::vector<uint8_t>& Bytes, Value& OutValue, std::string* Error = nullptr);

} // namespace MsgPack
} // namespace GameFuseMP
