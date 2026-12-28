/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// GameFuse Multiplayer core: a small JSON-like value.
//
// The core (everything in Multiplayer/Core) is plain C++17 with no Unreal includes, so the
// standalone tests in Tests/Standalone compile exactly the code the plugin ships. It builds
// without exceptions or RTTI, like an Unreal module.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace GameFuseMP {

/**
 * What travels in a room message: null, bool, integer, float, string, binary, array or
 * object (string keys, in insertion order). Integers and floats are kept apart so that
 * msgpack and JSON round-trip them the way the JavaScript client sees them.
 */
class Value
{
public:

	enum class EKind
	{
		Null,
		Bool,
		Int,
		Float,
		String,
		Binary,
		Array,
		Object
	};

	Value();
	Value(std::nullptr_t);
	Value(bool bInValue);
	Value(int InValue);
	Value(long InValue);
	Value(long long InValue);
	Value(unsigned InValue);
	Value(unsigned long InValue);
	Value(unsigned long long InValue);
	Value(double InValue);
	Value(float InValue);
	Value(const char* InValue);
	Value(const std::string& InValue);
	Value(std::string&& InValue);

	static Value MakeArray();
	static Value MakeArray(std::vector<Value> Items);
	static Value MakeObject();
	static Value MakeBinary(std::vector<uint8_t> Bytes);

	EKind Kind() const { return ValueKind; }
	bool IsNull() const { return ValueKind == EKind::Null; }
	bool IsBool() const { return ValueKind == EKind::Bool; }
	bool IsInt() const { return ValueKind == EKind::Int; }
	bool IsFloat() const { return ValueKind == EKind::Float; }
	bool IsNumber() const { return ValueKind == EKind::Int || ValueKind == EKind::Float; }
	bool IsString() const { return ValueKind == EKind::String; }
	bool IsBinary() const { return ValueKind == EKind::Binary; }
	bool IsArray() const { return ValueKind == EKind::Array; }
	bool IsObject() const { return ValueKind == EKind::Object; }

	/** The value as a bool (false unless it is a bool). */
	bool AsBool() const;
	/** The value as an integer (floats are truncated; 0 for anything that is not a number). */
	int64_t AsInt() const;
	/** The value as a double (0 for anything that is not a number). */
	double AsDouble() const;
	/** The string, or an empty string. */
	const std::string& AsString() const;
	/** The bytes of a binary value, or none. */
	const std::vector<uint8_t>& AsBinary() const;

	/** Number of items in an array or members in an object; 0 otherwise. */
	size_t Size() const;

	// ---- arrays ----
	/** The item at Index, or a null value if this is not an array or Index is out of range. */
	const Value& At(size_t Index) const;
	/** Appends to an array (a null value turns into an empty array first). */
	Value& Push(Value Item);
	const std::vector<Value>& Items() const { return Children; }

	// ---- objects ----
	/** The member called Key, or nullptr. */
	const Value* Find(const std::string& Key) const;
	/** The member called Key, or a null value. */
	const Value& Get(const std::string& Key) const;
	/** The member called Key to change in place, or nullptr. */
	Value* FindMutable(const std::string& Key);
	/** Sets a member (a null value turns into an empty object first). Returns *this for chaining. */
	Value& Set(const std::string& Key, Value Item);
	/** Removes a member; returns whether it was there. */
	bool Remove(const std::string& Key);
	/** Object member names, in order (Children holds the values in the same order). */
	const std::vector<std::string>& Keys() const { return ObjectKeys; }

	/** Deep equality. An Int and a Float holding the same number are equal. */
	bool operator==(const Value& Other) const;
	bool operator!=(const Value& Other) const { return !(*this == Other); }

	/** A null value to return by reference. */
	static const Value& NullValue();

private:

	EKind ValueKind = EKind::Null;
	bool bBool = false;
	int64_t IntValue = 0;
	double FloatValue = 0.0;
	std::string StringValue;
	std::vector<uint8_t> BinaryValue;
	std::vector<std::string> ObjectKeys;
	std::vector<Value> Children;
};

} // namespace GameFuseMP
