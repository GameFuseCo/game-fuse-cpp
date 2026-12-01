/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "GFMPMsgPack.h"

#include <cstring>
#include <utility>

namespace GameFuseMP {
namespace MsgPack {

// (Helpers live in a named namespace, not an anonymous one, so Unreal's unity builds
// cannot collide them with another file's.)
namespace MsgPackDetail {

const int MaxDepth = 64;

void PutBigEndian(std::vector<uint8_t>& Out, uint64_t Number, int Bytes)
{
	for (int Shift = (Bytes - 1) * 8; Shift >= 0; Shift -= 8) {
		Out.push_back(static_cast<uint8_t>((Number >> Shift) & 0xff));
	}
}

void PutLength(std::vector<uint8_t>& Out, size_t Length, uint8_t Fix, uint8_t FixMax, uint8_t Code8, uint8_t Code16, uint8_t Code32)
{
	if (Fix != 0 && Length <= FixMax) {
		Out.push_back(static_cast<uint8_t>(Fix | Length));
	} else if (Code8 != 0 && Length <= 0xff) {
		Out.push_back(Code8);
		Out.push_back(static_cast<uint8_t>(Length));
	} else if (Length <= 0xffff) {
		Out.push_back(Code16);
		PutBigEndian(Out, Length, 2);
	} else {
		Out.push_back(Code32);
		PutBigEndian(Out, Length, 4);
	}
}

void PutString(std::vector<uint8_t>& Out, const std::string& Text)
{
	PutLength(Out, Text.size(), 0xa0, 31, 0xd9, 0xda, 0xdb);
	Out.insert(Out.end(), Text.begin(), Text.end());
}

void PutInt(std::vector<uint8_t>& Out, int64_t Number)
{
	if (Number >= 0) {
		const uint64_t Unsigned = static_cast<uint64_t>(Number);
		if (Unsigned < 0x80) {
			Out.push_back(static_cast<uint8_t>(Unsigned));
		} else if (Unsigned <= 0xff) {
			Out.push_back(0xcc);
			PutBigEndian(Out, Unsigned, 1);
		} else if (Unsigned <= 0xffff) {
			Out.push_back(0xcd);
			PutBigEndian(Out, Unsigned, 2);
		} else if (Unsigned <= 0xffffffffULL) {
			Out.push_back(0xce);
			PutBigEndian(Out, Unsigned, 4);
		} else {
			Out.push_back(0xcf);
			PutBigEndian(Out, Unsigned, 8);
		}
		return;
	}
	if (Number >= -32) {
		Out.push_back(static_cast<uint8_t>(Number & 0xff));
	} else if (Number >= -128) {
		Out.push_back(0xd0);
		PutBigEndian(Out, static_cast<uint64_t>(Number), 1);
	} else if (Number >= -32768) {
		Out.push_back(0xd1);
		PutBigEndian(Out, static_cast<uint64_t>(Number), 2);
	} else if (Number >= -2147483648LL) {
		Out.push_back(0xd2);
		PutBigEndian(Out, static_cast<uint64_t>(Number), 4);
	} else {
		Out.push_back(0xd3);
		PutBigEndian(Out, static_cast<uint64_t>(Number), 8);
	}
}

void PutDouble(std::vector<uint8_t>& Out, double Number)
{
	uint64_t Bits = 0;
	std::memcpy(&Bits, &Number, sizeof(Bits));
	Out.push_back(0xcb);
	PutBigEndian(Out, Bits, 8);
}

void EncodeValue(const Value& InValue, std::vector<uint8_t>& Out)
{
	switch (InValue.Kind()) {
		case Value::EKind::Null:
			Out.push_back(0xc0);
			break;
		case Value::EKind::Bool:
			Out.push_back(InValue.AsBool() ? 0xc3 : 0xc2);
			break;
		case Value::EKind::Int:
			PutInt(Out, InValue.AsInt());
			break;
		case Value::EKind::Float:
			PutDouble(Out, InValue.AsDouble());
			break;
		case Value::EKind::String:
			PutString(Out, InValue.AsString());
			break;
		case Value::EKind::Binary: {
			const std::vector<uint8_t>& Bytes = InValue.AsBinary();
			PutLength(Out, Bytes.size(), 0, 0, 0xc4, 0xc5, 0xc6);
			Out.insert(Out.end(), Bytes.begin(), Bytes.end());
			break;
		}
		case Value::EKind::Array:
			PutLength(Out, InValue.Size(), 0x90, 15, 0, 0xdc, 0xdd);
			for (const Value& Item : InValue.Items()) {
				EncodeValue(Item, Out);
			}
			break;
		case Value::EKind::Object:
			PutLength(Out, InValue.Size(), 0x80, 15, 0, 0xde, 0xdf);
			for (size_t Index = 0; Index < InValue.Size(); ++Index) {
				PutString(Out, InValue.Keys()[Index]);
				EncodeValue(InValue.Items()[Index], Out);
			}
			break;
	}
}

struct FReader
{
	const uint8_t* Data;
	size_t Size;
	size_t& Offset;
	std::string Problem;

	bool Need(size_t Count)
	{
		if (Offset > Size || Size - Offset < Count) {
			Problem = "msgpack: the data ends in the middle of a value";
			return false;
		}
		return true;
	}

	bool ReadBigEndian(int Bytes, uint64_t& Number)
	{
		if (!Need(static_cast<size_t>(Bytes))) {
			return false;
		}
		Number = 0;
		for (int Index = 0; Index < Bytes; ++Index) {
			Number = (Number << 8) | Data[Offset++];
		}
		return true;
	}

	bool ReadString(size_t Length, Value& OutValue)
	{
		if (!Need(Length)) {
			return false;
		}
		OutValue = Value(std::string(reinterpret_cast<const char*>(Data + Offset), Length));
		Offset += Length;
		return true;
	}

	bool ReadBinary(size_t Length, Value& OutValue)
	{
		if (!Need(Length)) {
			return false;
		}
		OutValue = Value::MakeBinary(std::vector<uint8_t>(Data + Offset, Data + Offset + Length));
		Offset += Length;
		return true;
	}

	bool ReadArray(size_t Count, Value& OutValue, int Depth)
	{
		OutValue = Value::MakeArray();
		for (size_t Index = 0; Index < Count; ++Index) {
			Value Item;
			if (!ReadValue(Item, Depth + 1)) {
				return false;
			}
			OutValue.Push(std::move(Item));
		}
		return true;
	}

	bool ReadMap(size_t Count, Value& OutValue, int Depth)
	{
		OutValue = Value::MakeObject();
		for (size_t Index = 0; Index < Count; ++Index) {
			Value Key;
			Value Item;
			if (!ReadValue(Key, Depth + 1) || !ReadValue(Item, Depth + 1)) {
				return false;
			}
			std::string KeyText;
			if (Key.IsString()) {
				KeyText = Key.AsString();
			} else if (Key.IsInt()) {
				KeyText = std::to_string(Key.AsInt());
			} else if (Key.IsFloat()) {
				KeyText = std::to_string(Key.AsDouble());
			} else if (Key.IsBool()) {
				KeyText = Key.AsBool() ? "true" : "false";
			} else {
				KeyText = "null";
			}
			OutValue.Set(KeyText, std::move(Item));
		}
		return true;
	}

	// Extension values: skipped, read as null. (msgpackr's `undefined` is fixext1 type 0.)
	bool SkipExtension(size_t Length, Value& OutValue)
	{
		if (!Need(1 + Length)) {
			return false;
		}
		Offset += 1 + Length;
		OutValue = Value();
		return true;
	}

	bool ReadValue(Value& OutValue, int Depth)
	{
		if (Depth > MaxDepth) {
			Problem = "msgpack: values are nested too deeply";
			return false;
		}
		if (!Need(1)) {
			return false;
		}
		const uint8_t Code = Data[Offset++];
		uint64_t Number = 0;

		if (Code <= 0x7f) {
			OutValue = Value(static_cast<int64_t>(Code));
			return true;
		}
		if (Code >= 0xe0) {
			OutValue = Value(static_cast<int64_t>(static_cast<int8_t>(Code)));
			return true;
		}
		if ((Code & 0xe0) == 0xa0) {
			return ReadString(Code & 0x1f, OutValue);
		}
		if ((Code & 0xf0) == 0x90) {
			return ReadArray(Code & 0x0f, OutValue, Depth);
		}
		if ((Code & 0xf0) == 0x80) {
			return ReadMap(Code & 0x0f, OutValue, Depth);
		}

		switch (Code) {
			case 0xc0:
				OutValue = Value();
				return true;
			case 0xc2:
				OutValue = Value(false);
				return true;
			case 0xc3:
				OutValue = Value(true);
				return true;
			case 0xcc:
			case 0xcd:
			case 0xce:
				if (!ReadBigEndian(1 << (Code - 0xcc), Number)) {
					return false;
				}
				OutValue = Value(static_cast<int64_t>(Number));
				return true;
			case 0xcf:
				if (!ReadBigEndian(8, Number)) {
					return false;
				}
				OutValue = Value(static_cast<unsigned long long>(Number));
				return true;
			case 0xd0:
				if (!ReadBigEndian(1, Number)) {
					return false;
				}
				OutValue = Value(static_cast<int64_t>(static_cast<int8_t>(Number)));
				return true;
			case 0xd1:
				if (!ReadBigEndian(2, Number)) {
					return false;
				}
				OutValue = Value(static_cast<int64_t>(static_cast<int16_t>(Number)));
				return true;
			case 0xd2:
				if (!ReadBigEndian(4, Number)) {
					return false;
				}
				OutValue = Value(static_cast<int64_t>(static_cast<int32_t>(Number)));
				return true;
			case 0xd3:
				if (!ReadBigEndian(8, Number)) {
					return false;
				}
				OutValue = Value(static_cast<int64_t>(Number));
				return true;
			case 0xca: {
				if (!ReadBigEndian(4, Number)) {
					return false;
				}
				const uint32_t Bits = static_cast<uint32_t>(Number);
				float Single = 0.0f;
				std::memcpy(&Single, &Bits, sizeof(Single));
				OutValue = Value(static_cast<double>(Single));
				return true;
			}
			case 0xcb: {
				if (!ReadBigEndian(8, Number)) {
					return false;
				}
				double Double = 0.0;
				std::memcpy(&Double, &Number, sizeof(Double));
				OutValue = Value(Double);
				return true;
			}
			case 0xd9:
			case 0xda:
			case 0xdb:
				if (!ReadBigEndian(1 << (Code - 0xd9), Number)) {
					return false;
				}
				return ReadString(static_cast<size_t>(Number), OutValue);
			case 0xc4:
			case 0xc5:
			case 0xc6:
				if (!ReadBigEndian(1 << (Code - 0xc4), Number)) {
					return false;
				}
				return ReadBinary(static_cast<size_t>(Number), OutValue);
			case 0xdc:
			case 0xdd:
				if (!ReadBigEndian(Code == 0xdc ? 2 : 4, Number)) {
					return false;
				}
				return ReadArray(static_cast<size_t>(Number), OutValue, Depth);
			case 0xde:
			case 0xdf:
				if (!ReadBigEndian(Code == 0xde ? 2 : 4, Number)) {
					return false;
				}
				return ReadMap(static_cast<size_t>(Number), OutValue, Depth);
			case 0xd4:
				return SkipExtension(1, OutValue);
			case 0xd5:
				return SkipExtension(2, OutValue);
			case 0xd6:
				return SkipExtension(4, OutValue);
			case 0xd7:
				return SkipExtension(8, OutValue);
			case 0xd8:
				return SkipExtension(16, OutValue);
			case 0xc7:
			case 0xc8:
			case 0xc9:
				if (!ReadBigEndian(1 << (Code - 0xc7), Number)) {
					return false;
				}
				return SkipExtension(static_cast<size_t>(Number), OutValue);
			default:
				Problem = "msgpack: unknown type byte " + std::to_string(Code);
				return false;
		}
	}
};

} // namespace MsgPackDetail

void Encode(const Value& InValue, std::vector<uint8_t>& Out)
{
	MsgPackDetail::EncodeValue(InValue, Out);
}

std::vector<uint8_t> Encode(const Value& InValue)
{
	std::vector<uint8_t> Out;
	MsgPackDetail::EncodeValue(InValue, Out);
	return Out;
}

bool Decode(const uint8_t* Data, size_t Size, size_t& Offset, Value& OutValue, std::string* Error)
{
	MsgPackDetail::FReader Reader{Data, Size, Offset, std::string()};
	Value Result;
	if (!Reader.ReadValue(Result, 0)) {
		OutValue = Value();
		if (Error) {
			*Error = Reader.Problem;
		}
		return false;
	}
	OutValue = std::move(Result);
	return true;
}

bool Decode(const std::vector<uint8_t>& Bytes, Value& OutValue, std::string* Error)
{
	size_t Offset = 0;
	if (!Decode(Bytes.data(), Bytes.size(), Offset, OutValue, Error)) {
		return false;
	}
	if (Offset != Bytes.size()) {
		OutValue = Value();
		if (Error) {
			*Error = "msgpack: there are bytes left over after the value";
		}
		return false;
	}
	return true;
}

} // namespace MsgPack
} // namespace GameFuseMP
