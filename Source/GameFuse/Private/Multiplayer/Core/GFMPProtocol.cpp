/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "GFMPProtocol.h"

#include <cmath>
#include <cstring>

#include "GFMPMsgPack.h"

namespace GameFuseMP {
namespace Frames {

// @colyseus/schema writes the lengths and numbers inside a frame header little-endian
// (unlike msgpack proper, which is big-endian).
namespace FrameDetail {

void PutLittleEndian(std::vector<uint8_t>& Out, uint64_t Number, int Bytes)
{
	for (int Index = 0; Index < Bytes; ++Index) {
		Out.push_back(static_cast<uint8_t>((Number >> (8 * Index)) & 0xff));
	}
}

bool ReadLittleEndian(const uint8_t* Data, size_t Size, size_t& Offset, int Bytes, uint64_t& Number)
{
	if (Offset > Size || Size - Offset < static_cast<size_t>(Bytes)) {
		return false;
	}
	Number = 0;
	for (int Index = 0; Index < Bytes; ++Index) {
		Number |= static_cast<uint64_t>(Data[Offset++]) << (8 * Index);
	}
	return true;
}

// decode.stringCheck: fixstr (but not the empty one), str8, str16, str32.
bool IsSchemaString(uint8_t Prefix)
{
	return (Prefix > 0xa0 && Prefix < 0xc0) || Prefix == 0xd9 || Prefix == 0xda || Prefix == 0xdb;
}

bool ReadSchemaString(const uint8_t* Data, size_t Size, size_t& Offset, std::string& Out)
{
	if (Offset >= Size) {
		return false;
	}
	const uint8_t Prefix = Data[Offset++];
	uint64_t Length = 0;
	if (Prefix < 0xc0) {
		Length = Prefix & 0x1f;
	} else if (Prefix == 0xd9) {
		if (!ReadLittleEndian(Data, Size, Offset, 1, Length)) {
			return false;
		}
	} else if (Prefix == 0xda) {
		if (!ReadLittleEndian(Data, Size, Offset, 2, Length)) {
			return false;
		}
	} else if (Prefix == 0xdb) {
		if (!ReadLittleEndian(Data, Size, Offset, 4, Length)) {
			return false;
		}
	} else {
		return false;
	}
	if (Size - Offset < Length) {
		return false;
	}
	Out.assign(reinterpret_cast<const char*>(Data + Offset), static_cast<size_t>(Length));
	Offset += static_cast<size_t>(Length);
	return true;
}

bool ReadSchemaNumber(const uint8_t* Data, size_t Size, size_t& Offset, double& Out)
{
	if (Offset >= Size) {
		return false;
	}
	const uint8_t Prefix = Data[Offset++];
	uint64_t Bits = 0;
	if (Prefix < 0x80) {
		Out = Prefix;
		return true;
	}
	if (Prefix >= 0xe0) {
		Out = static_cast<double>(static_cast<int8_t>(Prefix));
		return true;
	}
	switch (Prefix) {
		case 0xca: {
			if (!ReadLittleEndian(Data, Size, Offset, 4, Bits)) {
				return false;
			}
			const uint32_t Bits32 = static_cast<uint32_t>(Bits);
			float Single = 0.0f;
			std::memcpy(&Single, &Bits32, sizeof(Single));
			Out = Single;
			return true;
		}
		case 0xcb: {
			if (!ReadLittleEndian(Data, Size, Offset, 8, Bits)) {
				return false;
			}
			double Double = 0.0;
			std::memcpy(&Double, &Bits, sizeof(Double));
			Out = Double;
			return true;
		}
		case 0xcc:
		case 0xcd:
		case 0xce:
		case 0xcf:
			if (!ReadLittleEndian(Data, Size, Offset, 1 << (Prefix - 0xcc), Bits)) {
				return false;
			}
			Out = static_cast<double>(Bits);
			return true;
		case 0xd0:
			if (!ReadLittleEndian(Data, Size, Offset, 1, Bits)) {
				return false;
			}
			Out = static_cast<int8_t>(Bits);
			return true;
		case 0xd1:
			if (!ReadLittleEndian(Data, Size, Offset, 2, Bits)) {
				return false;
			}
			Out = static_cast<int16_t>(Bits);
			return true;
		case 0xd2:
			if (!ReadLittleEndian(Data, Size, Offset, 4, Bits)) {
				return false;
			}
			Out = static_cast<int32_t>(Bits);
			return true;
		case 0xd3:
			if (!ReadLittleEndian(Data, Size, Offset, 8, Bits)) {
				return false;
			}
			Out = static_cast<double>(static_cast<int64_t>(Bits));
			return true;
		default:
			return false;
	}
}

std::vector<uint8_t> RoomDataFrame(const std::vector<uint8_t>& Header, const Value* Payload)
{
	std::vector<uint8_t> Out = Header;
	if (Payload) {
		MsgPack::Encode(*Payload, Out);
	}
	return Out;
}

} // namespace FrameDetail

void WriteSchemaString(const std::string& Text, std::vector<uint8_t>& Out)
{
	const size_t Length = Text.size();
	if (Length < 0x20) {
		Out.push_back(static_cast<uint8_t>(0xa0 | Length));
	} else if (Length < 0x100) {
		Out.push_back(0xd9);
		Out.push_back(static_cast<uint8_t>(Length));
	} else if (Length < 0x10000) {
		Out.push_back(0xda);
		FrameDetail::PutLittleEndian(Out, Length, 2);
	} else {
		Out.push_back(0xdb);
		FrameDetail::PutLittleEndian(Out, Length, 4);
	}
	Out.insert(Out.end(), Text.begin(), Text.end());
}

void WriteSchemaNumber(double Number, std::vector<uint8_t>& Out)
{
	if (std::isnan(Number)) {
		Number = 0;
	}
	if (std::floor(Number) != Number || std::fabs(Number) > 9007199254740991.0) {
		uint64_t Bits = 0;
		std::memcpy(&Bits, &Number, sizeof(Bits));
		Out.push_back(0xcb);
		FrameDetail::PutLittleEndian(Out, Bits, 8);
		return;
	}
	const int64_t Integer = static_cast<int64_t>(Number);
	if (Integer >= 0) {
		if (Integer < 0x80) {
			Out.push_back(static_cast<uint8_t>(Integer));
		} else if (Integer < 0x100) {
			Out.push_back(0xcc);
			FrameDetail::PutLittleEndian(Out, static_cast<uint64_t>(Integer), 1);
		} else if (Integer < 0x10000) {
			Out.push_back(0xcd);
			FrameDetail::PutLittleEndian(Out, static_cast<uint64_t>(Integer), 2);
		} else if (Integer < 0x100000000LL) {
			Out.push_back(0xce);
			FrameDetail::PutLittleEndian(Out, static_cast<uint64_t>(Integer), 4);
		} else {
			Out.push_back(0xcf);
			FrameDetail::PutLittleEndian(Out, static_cast<uint64_t>(Integer), 8);
		}
	} else if (Integer >= -0x20) {
		Out.push_back(static_cast<uint8_t>(0xe0 | (Integer + 0x20)));
	} else if (Integer >= -0x80) {
		Out.push_back(0xd0);
		FrameDetail::PutLittleEndian(Out, static_cast<uint64_t>(Integer), 1);
	} else if (Integer >= -0x8000) {
		Out.push_back(0xd1);
		FrameDetail::PutLittleEndian(Out, static_cast<uint64_t>(Integer), 2);
	} else if (Integer >= -0x80000000LL) {
		Out.push_back(0xd2);
		FrameDetail::PutLittleEndian(Out, static_cast<uint64_t>(Integer), 4);
	} else {
		Out.push_back(0xd3);
		FrameDetail::PutLittleEndian(Out, static_cast<uint64_t>(Integer), 8);
	}
}

bool Decode(const uint8_t* Data, size_t Size, FFrame& OutFrame, std::string* Error)
{
	OutFrame = FFrame();
	auto Broken = [Error](const char* What) {
		if (Error) {
			*Error = What;
		}
		return false;
	};
	if (!Data || Size == 0) {
		return Broken("frame: empty");
	}
	OutFrame.Code = Data[0];
	size_t Offset = 1;

	switch (OutFrame.Code) {
		case Protocol::JoinRoom: {
			// [10, len8, token, len8, serializerId, ...handshake]
			for (std::string* Field : {&OutFrame.ReconnectionToken, &OutFrame.SerializerId}) {
				if (Offset >= Size) {
					return Broken("frame: JOIN_ROOM is cut short");
				}
				const size_t Length = Data[Offset++];
				if (Size - Offset < Length) {
					return Broken("frame: JOIN_ROOM is cut short");
				}
				Field->assign(reinterpret_cast<const char*>(Data + Offset), Length);
				Offset += Length;
			}
			return true; // anything after is the serializer's handshake, which gf rooms do not use
		}
		case Protocol::RoomError: {
			double Code = 0;
			if (!FrameDetail::ReadSchemaNumber(Data, Size, Offset, Code)) {
				return Broken("frame: ERROR has no code");
			}
			OutFrame.ErrorCode = static_cast<int>(Code);
			if (Offset < Size && !FrameDetail::ReadSchemaString(Data, Size, Offset, OutFrame.ErrorMessage)) {
				return Broken("frame: ERROR message is broken");
			}
			return true;
		}
		case Protocol::RoomData:
		case Protocol::RoomDataBytes: {
			if (Offset >= Size) {
				return Broken("frame: ROOM_DATA has no type");
			}
			if (FrameDetail::IsSchemaString(Data[Offset])) {
				if (!FrameDetail::ReadSchemaString(Data, Size, Offset, OutFrame.Type)) {
					return Broken("frame: ROOM_DATA type is broken");
				}
			} else {
				OutFrame.bTypeIsNumber = true;
				if (!FrameDetail::ReadSchemaNumber(Data, Size, Offset, OutFrame.TypeNumber)) {
					return Broken("frame: ROOM_DATA type is broken");
				}
			}
			if (Offset < Size) {
				OutFrame.bHasPayload = true;
				if (OutFrame.Code == Protocol::RoomDataBytes) {
					OutFrame.Payload = Value::MakeBinary(std::vector<uint8_t>(Data + Offset, Data + Size));
					return true;
				}
				std::string Problem;
				if (!MsgPack::Decode(Data, Size, Offset, OutFrame.Payload, &Problem)) {
					if (Error) {
						*Error = "frame: ROOM_DATA payload: " + Problem;
					}
					return false;
				}
			}
			return true;
		}
		default:
			// LEAVE_ROOM, state frames and anything newer: the code is all a gf room client needs.
			return true;
	}
}

bool Decode(const std::vector<uint8_t>& Bytes, FFrame& OutFrame, std::string* Error)
{
	return Decode(Bytes.data(), Bytes.size(), OutFrame, Error);
}

std::vector<uint8_t> JoinAck()
{
	return {Protocol::JoinRoom};
}

std::vector<uint8_t> Leave()
{
	return {Protocol::LeaveRoom};
}

std::vector<uint8_t> RoomData(const std::string& Type, const Value* Payload)
{
	std::vector<uint8_t> Header{Protocol::RoomData};
	WriteSchemaString(Type, Header);
	return FrameDetail::RoomDataFrame(Header, Payload);
}

std::vector<uint8_t> RoomData(int64_t Type, const Value* Payload)
{
	std::vector<uint8_t> Header{Protocol::RoomData};
	WriteSchemaNumber(static_cast<double>(Type), Header);
	return FrameDetail::RoomDataFrame(Header, Payload);
}

std::vector<uint8_t> ServerJoinRoom(const std::string& ReconnectionToken, const std::string& SerializerId)
{
	std::vector<uint8_t> Out{Protocol::JoinRoom};
	Out.push_back(static_cast<uint8_t>(ReconnectionToken.size()));
	Out.insert(Out.end(), ReconnectionToken.begin(), ReconnectionToken.end());
	Out.push_back(static_cast<uint8_t>(SerializerId.size()));
	Out.insert(Out.end(), SerializerId.begin(), SerializerId.end());
	return Out;
}

std::vector<uint8_t> ServerError(int Code, const std::string& Message)
{
	std::vector<uint8_t> Out{Protocol::RoomError};
	WriteSchemaNumber(Code, Out);
	WriteSchemaString(Message, Out);
	return Out;
}

} // namespace Frames
} // namespace GameFuseMP
