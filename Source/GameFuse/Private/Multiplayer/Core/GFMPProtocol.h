/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// GameFuse Multiplayer core: the Colyseus 0.16 frames a room socket carries, and the
// numbers the GameFuse host uses. The first byte of every binary frame is a protocol code.
//
//   server JOIN_ROOM  [10, len8, reconnectionToken, len8, serializerId, ...handshake]  -> client answers [10]
//   ROOM_DATA         [13, type, msgpack payload (absent = no payload)]                both ways
//                     type is a schema string (fixstr 0xa0|len, 0xd9 len8, 0xda len16 LE,
//                     0xdb len32 LE) or a schema number
//   client LEAVE_ROOM [12]                                                              server then closes with 4000
//   server ERROR      [11, schema number code, schema string message]
//   14 / 15           room state: GameFuse rooms keep none, so these are ignored

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "GFMPValue.h"

namespace GameFuseMP {

namespace Protocol {

const uint8_t Handshake = 9;
const uint8_t JoinRoom = 10;
const uint8_t RoomError = 11;
const uint8_t LeaveRoom = 12;
const uint8_t RoomData = 13;
const uint8_t RoomState = 14;
const uint8_t RoomStatePatch = 15;
const uint8_t RoomDataSchema = 16;
const uint8_t RoomDataBytes = 17;

} // namespace Protocol

/** WebSocket close codes the host uses, and Colyseus's "that room is gone". */
namespace CloseCode {

const int Left = 4000;	  // the client left on purpose
const int Ended = 4100;	  // room code called room.end()
const int Kicked = 4101;  // room code kicked this player
const int Error = 4102;	  // the host closed the room (room code crashed or went over a limit)
const int NoMatch = 4103; // nobody else joined a queue room in time
const int RoomGone = 4212; // (a matchmaking error code, not a close code) the room no longer exists

} // namespace CloseCode

/** One decoded server frame. */
struct FFrame
{
	uint8_t Code = 0;

	// JOIN_ROOM
	std::string ReconnectionToken;
	std::string SerializerId;

	// ROOM_DATA / ROOM_DATA_BYTES
	bool bTypeIsNumber = false;
	std::string Type;
	double TypeNumber = 0;
	bool bHasPayload = false;
	Value Payload; // for ROOM_DATA_BYTES: a binary value

	// ERROR
	int ErrorCode = 0;
	std::string ErrorMessage;
};

namespace Frames {

/** Decodes a frame from the server. Returns false if it is empty or broken. */
bool Decode(const uint8_t* Data, size_t Size, FFrame& OutFrame, std::string* Error = nullptr);
bool Decode(const std::vector<uint8_t>& Bytes, FFrame& OutFrame, std::string* Error = nullptr);

/** [10]: the client's answer to JOIN_ROOM. */
std::vector<uint8_t> JoinAck();

/** [12]: leaving on purpose. */
std::vector<uint8_t> Leave();

/** [13, type, msgpack(Payload)]. Pass nullptr for no payload. */
std::vector<uint8_t> RoomData(const std::string& Type, const Value* Payload);

/** [13, numeric type, msgpack(Payload)]. */
std::vector<uint8_t> RoomData(int64_t Type, const Value* Payload);

/** Schema-encoded string and number (used inside frames; exposed for tests). */
void WriteSchemaString(const std::string& Text, std::vector<uint8_t>& Out);
void WriteSchemaNumber(double Number, std::vector<uint8_t>& Out);

/** A JOIN_ROOM frame as the server writes it (for tests and fakes). */
std::vector<uint8_t> ServerJoinRoom(const std::string& ReconnectionToken, const std::string& SerializerId);

/** An ERROR frame as the server writes it (for tests and fakes). */
std::vector<uint8_t> ServerError(int Code, const std::string& Message);

} // namespace Frames

} // namespace GameFuseMP
