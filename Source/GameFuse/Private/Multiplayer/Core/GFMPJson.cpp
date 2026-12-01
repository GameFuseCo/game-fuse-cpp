/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "GFMPJson.h"

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace GameFuseMP {
namespace Json {

namespace JsonDetail {

const int MaxDepth = 64;

void WriteString(const std::string& Text, std::string& Out)
{
	Out.push_back('"');
	for (const char Character : Text) {
		const unsigned char Byte = static_cast<unsigned char>(Character);
		switch (Character) {
			case '"':
				Out += "\\\"";
				break;
			case '\\':
				Out += "\\\\";
				break;
			case '\n':
				Out += "\\n";
				break;
			case '\r':
				Out += "\\r";
				break;
			case '\t':
				Out += "\\t";
				break;
			case '\b':
				Out += "\\b";
				break;
			case '\f':
				Out += "\\f";
				break;
			default:
				if (Byte < 0x20) {
					char Escaped[8];
					std::snprintf(Escaped, sizeof(Escaped), "\\u%04x", Byte);
					Out += Escaped;
				} else {
					Out.push_back(Character);
				}
		}
	}
	Out.push_back('"');
}

void WriteDouble(double Number, std::string& Out)
{
	if (!std::isfinite(Number)) {
		Out += "null"; // what JSON.stringify does
		return;
	}
	char Buffer[32];
	// The shortest of %.15g / %.17g that reads back as the same double.
	std::snprintf(Buffer, sizeof(Buffer), "%.15g", Number);
	if (std::strtod(Buffer, nullptr) != Number) {
		std::snprintf(Buffer, sizeof(Buffer), "%.17g", Number);
	}
	// Some C libraries write a comma in some locales; JSON wants a dot.
	for (char* Cursor = Buffer; *Cursor; ++Cursor) {
		if (*Cursor == ',') {
			*Cursor = '.';
		}
	}
	Out += Buffer;
}

void WriteValue(const Value& InValue, std::string& Out)
{
	switch (InValue.Kind()) {
		case Value::EKind::Null:
			Out += "null";
			break;
		case Value::EKind::Bool:
			Out += InValue.AsBool() ? "true" : "false";
			break;
		case Value::EKind::Int:
			Out += std::to_string(InValue.AsInt());
			break;
		case Value::EKind::Float:
			WriteDouble(InValue.AsDouble(), Out);
			break;
		case Value::EKind::String:
			WriteString(InValue.AsString(), Out);
			break;
		case Value::EKind::Binary: {
			Out.push_back('[');
			bool bFirst = true;
			for (const uint8_t Byte : InValue.AsBinary()) {
				if (!bFirst) {
					Out.push_back(',');
				}
				bFirst = false;
				Out += std::to_string(static_cast<int>(Byte));
			}
			Out.push_back(']');
			break;
		}
		case Value::EKind::Array: {
			Out.push_back('[');
			for (size_t Index = 0; Index < InValue.Size(); ++Index) {
				if (Index > 0) {
					Out.push_back(',');
				}
				WriteValue(InValue.Items()[Index], Out);
			}
			Out.push_back(']');
			break;
		}
		case Value::EKind::Object: {
			Out.push_back('{');
			for (size_t Index = 0; Index < InValue.Size(); ++Index) {
				if (Index > 0) {
					Out.push_back(',');
				}
				WriteString(InValue.Keys()[Index], Out);
				Out.push_back(':');
				WriteValue(InValue.Items()[Index], Out);
			}
			Out.push_back('}');
			break;
		}
	}
}

void AppendUtf8(uint32_t CodePoint, std::string& Out)
{
	if (CodePoint < 0x80) {
		Out.push_back(static_cast<char>(CodePoint));
	} else if (CodePoint < 0x800) {
		Out.push_back(static_cast<char>(0xc0 | (CodePoint >> 6)));
		Out.push_back(static_cast<char>(0x80 | (CodePoint & 0x3f)));
	} else if (CodePoint < 0x10000) {
		Out.push_back(static_cast<char>(0xe0 | (CodePoint >> 12)));
		Out.push_back(static_cast<char>(0x80 | ((CodePoint >> 6) & 0x3f)));
		Out.push_back(static_cast<char>(0x80 | (CodePoint & 0x3f)));
	} else {
		Out.push_back(static_cast<char>(0xf0 | (CodePoint >> 18)));
		Out.push_back(static_cast<char>(0x80 | ((CodePoint >> 12) & 0x3f)));
		Out.push_back(static_cast<char>(0x80 | ((CodePoint >> 6) & 0x3f)));
		Out.push_back(static_cast<char>(0x80 | (CodePoint & 0x3f)));
	}
}

struct FParser
{
	const std::string& Text;
	size_t Position = 0;
	std::string Problem;

	bool Fail(const std::string& What)
	{
		if (Problem.empty()) {
			Problem = "JSON: " + What + " at character " + std::to_string(Position);
		}
		return false;
	}

	void SkipSpace()
	{
		while (Position < Text.size() && (Text[Position] == ' ' || Text[Position] == '\t' || Text[Position] == '\n' || Text[Position] == '\r')) {
			++Position;
		}
	}

	bool Literal(const char* Word, Value Result, Value& OutValue)
	{
		const std::string Expected(Word);
		if (Text.compare(Position, Expected.size(), Expected) != 0) {
			return Fail("unexpected text");
		}
		Position += Expected.size();
		OutValue = std::move(Result);
		return true;
	}

	bool ReadHex4(uint32_t& CodeUnit)
	{
		if (Position + 4 > Text.size()) {
			return Fail("a \\u escape is cut short");
		}
		CodeUnit = 0;
		for (int Index = 0; Index < 4; ++Index) {
			const char Digit = Text[Position++];
			CodeUnit <<= 4;
			if (Digit >= '0' && Digit <= '9') {
				CodeUnit |= static_cast<uint32_t>(Digit - '0');
			} else if (Digit >= 'a' && Digit <= 'f') {
				CodeUnit |= static_cast<uint32_t>(Digit - 'a' + 10);
			} else if (Digit >= 'A' && Digit <= 'F') {
				CodeUnit |= static_cast<uint32_t>(Digit - 'A' + 10);
			} else {
				return Fail("a \\u escape has a character that is not hex");
			}
		}
		return true;
	}

	bool ReadString(std::string& Out)
	{
		++Position; // the opening quote
		while (true) {
			if (Position >= Text.size()) {
				return Fail("a string is not closed");
			}
			const char Character = Text[Position++];
			if (Character == '"') {
				return true;
			}
			if (Character != '\\') {
				Out.push_back(Character);
				continue;
			}
			if (Position >= Text.size()) {
				return Fail("a string is not closed");
			}
			const char Escape = Text[Position++];
			switch (Escape) {
				case '"':
					Out.push_back('"');
					break;
				case '\\':
					Out.push_back('\\');
					break;
				case '/':
					Out.push_back('/');
					break;
				case 'b':
					Out.push_back('\b');
					break;
				case 'f':
					Out.push_back('\f');
					break;
				case 'n':
					Out.push_back('\n');
					break;
				case 'r':
					Out.push_back('\r');
					break;
				case 't':
					Out.push_back('\t');
					break;
				case 'u': {
					uint32_t CodeUnit = 0;
					if (!ReadHex4(CodeUnit)) {
						return false;
					}
					if (CodeUnit >= 0xd800 && CodeUnit <= 0xdbff && Position + 1 < Text.size() && Text[Position] == '\\' && Text[Position + 1] == 'u') {
						Position += 2;
						uint32_t Low = 0;
						if (!ReadHex4(Low)) {
							return false;
						}
						if (Low >= 0xdc00 && Low <= 0xdfff) {
							AppendUtf8(0x10000 + ((CodeUnit - 0xd800) << 10) + (Low - 0xdc00), Out);
						} else {
							AppendUtf8(0xfffd, Out);
							AppendUtf8(Low, Out);
						}
					} else {
						AppendUtf8(CodeUnit, Out);
					}
					break;
				}
				default:
					return Fail("unknown escape in a string");
			}
		}
	}

	bool ReadNumber(Value& OutValue)
	{
		const size_t Start = Position;
		bool bInteger = true;
		if (Position < Text.size() && Text[Position] == '-') {
			++Position;
		}
		while (Position < Text.size()) {
			const char Character = Text[Position];
			if (Character >= '0' && Character <= '9') {
				++Position;
			} else if (Character == '.' || Character == 'e' || Character == 'E' || Character == '+' || Character == '-') {
				bInteger = false;
				++Position;
			} else {
				break;
			}
		}
		const std::string Number = Text.substr(Start, Position - Start);
		if (Number.empty() || Number == "-") {
			return Fail("a number is not valid");
		}
		if (bInteger) {
			errno = 0;
			char* End = nullptr;
			const long long Parsed = std::strtoll(Number.c_str(), &End, 10);
			if (errno == 0 && End && *End == '\0') {
				OutValue = Value(static_cast<int64_t>(Parsed));
				return true;
			}
		}
		// strtod follows the C locale's decimal point; JSON always uses '.', so parse by hand
		// when the locale disagrees.
		char* End = nullptr;
		double Parsed = std::strtod(Number.c_str(), &End);
		if (!End || *End != '\0') {
			std::string Swapped = Number;
			for (char& Character : Swapped) {
				if (Character == '.') {
					Character = ',';
				}
			}
			Parsed = std::strtod(Swapped.c_str(), &End);
			if (!End || *End != '\0') {
				return Fail("a number is not valid");
			}
		}
		OutValue = Value(Parsed);
		return true;
	}

	bool ReadValue(Value& OutValue, int Depth)
	{
		if (Depth > MaxDepth) {
			return Fail("values are nested too deeply");
		}
		SkipSpace();
		if (Position >= Text.size()) {
			return Fail("the text ends where a value was expected");
		}
		const char Character = Text[Position];
		if (Character == '{') {
			++Position;
			OutValue = Value::MakeObject();
			SkipSpace();
			if (Position < Text.size() && Text[Position] == '}') {
				++Position;
				return true;
			}
			while (true) {
				SkipSpace();
				if (Position >= Text.size() || Text[Position] != '"') {
					return Fail("expected a member name in quotes");
				}
				std::string Key;
				if (!ReadString(Key)) {
					return false;
				}
				SkipSpace();
				if (Position >= Text.size() || Text[Position] != ':') {
					return Fail("expected ':'");
				}
				++Position;
				Value Item;
				if (!ReadValue(Item, Depth + 1)) {
					return false;
				}
				OutValue.Set(Key, std::move(Item));
				SkipSpace();
				if (Position < Text.size() && Text[Position] == ',') {
					++Position;
					continue;
				}
				if (Position < Text.size() && Text[Position] == '}') {
					++Position;
					return true;
				}
				return Fail("expected ',' or '}'");
			}
		}
		if (Character == '[') {
			++Position;
			OutValue = Value::MakeArray();
			SkipSpace();
			if (Position < Text.size() && Text[Position] == ']') {
				++Position;
				return true;
			}
			while (true) {
				Value Item;
				if (!ReadValue(Item, Depth + 1)) {
					return false;
				}
				OutValue.Push(std::move(Item));
				SkipSpace();
				if (Position < Text.size() && Text[Position] == ',') {
					++Position;
					continue;
				}
				if (Position < Text.size() && Text[Position] == ']') {
					++Position;
					return true;
				}
				return Fail("expected ',' or ']'");
			}
		}
		if (Character == '"') {
			std::string Out;
			if (!ReadString(Out)) {
				return false;
			}
			OutValue = Value(std::move(Out));
			return true;
		}
		if (Character == 't') {
			return Literal("true", Value(true), OutValue);
		}
		if (Character == 'f') {
			return Literal("false", Value(false), OutValue);
		}
		if (Character == 'n') {
			return Literal("null", Value(), OutValue);
		}
		if (Character == '-' || (Character >= '0' && Character <= '9')) {
			return ReadNumber(OutValue);
		}
		return Fail("unexpected character");
	}
};

} // namespace JsonDetail

std::string Write(const Value& InValue)
{
	std::string Out;
	JsonDetail::WriteValue(InValue, Out);
	return Out;
}

bool Parse(const std::string& Text, Value& OutValue, std::string* Error)
{
	JsonDetail::FParser Parser{Text, 0, std::string()};
	Value Result;
	bool bOk = Parser.ReadValue(Result, 0);
	if (bOk) {
		Parser.SkipSpace();
		if (Parser.Position != Text.size()) {
			bOk = Parser.Fail("unexpected text after the value");
		}
	}
	if (!bOk) {
		OutValue = Value();
		if (Error) {
			*Error = Parser.Problem;
		}
		return false;
	}
	OutValue = std::move(Result);
	return true;
}

} // namespace Json
} // namespace GameFuseMP
