/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "GFMPValue.h"

#include <utility>

namespace GameFuseMP {

Value::Value() = default;

Value::Value(std::nullptr_t)
{
}

Value::Value(bool bInValue) :
	ValueKind(EKind::Bool), bBool(bInValue)
{
}

Value::Value(int InValue) :
	ValueKind(EKind::Int), IntValue(InValue)
{
}

Value::Value(long InValue) :
	ValueKind(EKind::Int), IntValue(static_cast<int64_t>(InValue))
{
}

Value::Value(long long InValue) :
	ValueKind(EKind::Int), IntValue(static_cast<int64_t>(InValue))
{
}

Value::Value(unsigned InValue) :
	ValueKind(EKind::Int), IntValue(static_cast<int64_t>(InValue))
{
}

Value::Value(unsigned long InValue)
{
	if (static_cast<unsigned long long>(InValue) > static_cast<unsigned long long>(INT64_MAX)) {
		ValueKind = EKind::Float;
		FloatValue = static_cast<double>(InValue);
	} else {
		ValueKind = EKind::Int;
		IntValue = static_cast<int64_t>(InValue);
	}
}

Value::Value(unsigned long long InValue)
{
	if (InValue > static_cast<unsigned long long>(INT64_MAX)) {
		ValueKind = EKind::Float;
		FloatValue = static_cast<double>(InValue);
	} else {
		ValueKind = EKind::Int;
		IntValue = static_cast<int64_t>(InValue);
	}
}

Value::Value(double InValue) :
	ValueKind(EKind::Float), FloatValue(InValue)
{
}

Value::Value(float InValue) :
	ValueKind(EKind::Float), FloatValue(static_cast<double>(InValue))
{
}

Value::Value(const char* InValue) :
	ValueKind(EKind::String), StringValue(InValue ? InValue : "")
{
}

Value::Value(const std::string& InValue) :
	ValueKind(EKind::String), StringValue(InValue)
{
}

Value::Value(std::string&& InValue) :
	ValueKind(EKind::String), StringValue(std::move(InValue))
{
}

Value Value::MakeArray()
{
	Value Result;
	Result.ValueKind = EKind::Array;
	return Result;
}

Value Value::MakeArray(std::vector<Value> InItems)
{
	Value Result;
	Result.ValueKind = EKind::Array;
	Result.Children = std::move(InItems);
	return Result;
}

Value Value::MakeObject()
{
	Value Result;
	Result.ValueKind = EKind::Object;
	return Result;
}

Value Value::MakeBinary(std::vector<uint8_t> Bytes)
{
	Value Result;
	Result.ValueKind = EKind::Binary;
	Result.BinaryValue = std::move(Bytes);
	return Result;
}

const Value& Value::NullValue()
{
	static const Value Null;
	return Null;
}

bool Value::AsBool() const
{
	return ValueKind == EKind::Bool && bBool;
}

int64_t Value::AsInt() const
{
	if (ValueKind == EKind::Int) {
		return IntValue;
	}
	if (ValueKind == EKind::Float) {
		return static_cast<int64_t>(FloatValue);
	}
	return 0;
}

double Value::AsDouble() const
{
	if (ValueKind == EKind::Float) {
		return FloatValue;
	}
	if (ValueKind == EKind::Int) {
		return static_cast<double>(IntValue);
	}
	return 0.0;
}

const std::string& Value::AsString() const
{
	static const std::string Empty;
	return ValueKind == EKind::String ? StringValue : Empty;
}

const std::vector<uint8_t>& Value::AsBinary() const
{
	static const std::vector<uint8_t> Empty;
	return ValueKind == EKind::Binary ? BinaryValue : Empty;
}

size_t Value::Size() const
{
	return (ValueKind == EKind::Array || ValueKind == EKind::Object) ? Children.size() : 0;
}

const Value& Value::At(size_t Index) const
{
	if (ValueKind != EKind::Array || Index >= Children.size()) {
		return NullValue();
	}
	return Children[Index];
}

Value& Value::Push(Value Item)
{
	if (ValueKind == EKind::Null) {
		ValueKind = EKind::Array;
	}
	if (ValueKind == EKind::Array) {
		Children.push_back(std::move(Item));
	}
	return *this;
}

const Value* Value::Find(const std::string& Key) const
{
	if (ValueKind != EKind::Object) {
		return nullptr;
	}
	for (size_t Index = 0; Index < ObjectKeys.size(); ++Index) {
		if (ObjectKeys[Index] == Key) {
			return &Children[Index];
		}
	}
	return nullptr;
}

Value* Value::FindMutable(const std::string& Key)
{
	if (ValueKind != EKind::Object) {
		return nullptr;
	}
	for (size_t Index = 0; Index < ObjectKeys.size(); ++Index) {
		if (ObjectKeys[Index] == Key) {
			return &Children[Index];
		}
	}
	return nullptr;
}

const Value& Value::Get(const std::string& Key) const
{
	const Value* Found = Find(Key);
	return Found ? *Found : NullValue();
}

Value& Value::Set(const std::string& Key, Value Item)
{
	if (ValueKind == EKind::Null) {
		ValueKind = EKind::Object;
	}
	if (ValueKind != EKind::Object) {
		return *this;
	}
	for (size_t Index = 0; Index < ObjectKeys.size(); ++Index) {
		if (ObjectKeys[Index] == Key) {
			Children[Index] = std::move(Item);
			return *this;
		}
	}
	ObjectKeys.push_back(Key);
	Children.push_back(std::move(Item));
	return *this;
}

bool Value::Remove(const std::string& Key)
{
	if (ValueKind != EKind::Object) {
		return false;
	}
	for (size_t Index = 0; Index < ObjectKeys.size(); ++Index) {
		if (ObjectKeys[Index] == Key) {
			ObjectKeys.erase(ObjectKeys.begin() + static_cast<std::ptrdiff_t>(Index));
			Children.erase(Children.begin() + static_cast<std::ptrdiff_t>(Index));
			return true;
		}
	}
	return false;
}

bool Value::operator==(const Value& Other) const
{
	if (IsNumber() && Other.IsNumber()) {
		if (ValueKind == EKind::Int && Other.ValueKind == EKind::Int) {
			return IntValue == Other.IntValue;
		}
		return AsDouble() == Other.AsDouble();
	}
	if (ValueKind != Other.ValueKind) {
		return false;
	}
	switch (ValueKind) {
		case EKind::Null:
			return true;
		case EKind::Bool:
			return bBool == Other.bBool;
		case EKind::String:
			return StringValue == Other.StringValue;
		case EKind::Binary:
			return BinaryValue == Other.BinaryValue;
		case EKind::Array:
			return Children == Other.Children;
		case EKind::Object: {
			if (Children.size() != Other.Children.size()) {
				return false;
			}
			// Member order does not matter.
			for (size_t Index = 0; Index < ObjectKeys.size(); ++Index) {
				const Value* Theirs = Other.Find(ObjectKeys[Index]);
				if (!Theirs || !(Children[Index] == *Theirs)) {
					return false;
				}
			}
			return true;
		}
		default:
			return false;
	}
}

} // namespace GameFuseMP
