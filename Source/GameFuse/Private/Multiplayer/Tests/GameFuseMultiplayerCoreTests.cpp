/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// Unreal automation tests for the multiplayer core (Session Frontend > Automation,
// "GameFuse.Multiplayer.Core"). The full suite, including tests against a live multiplayer
// host, is the standalone one in Tests/Standalone (run_tests.sh); these repeat its basics
// inside the engine to show the core builds and behaves the same there.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Multiplayer/Core/GFMPJson.h"
#include "Multiplayer/Core/GFMPMsgPack.h"
#include "Multiplayer/Core/GFMPProtocol.h"
#include "Multiplayer/Core/GFMPRoom.h"
#include "Multiplayer/GameFuseMultiplayerPlatform.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGameFuseMultiplayerMsgPackTest, "GameFuse.Multiplayer.Core.MsgPack", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGameFuseMultiplayerMsgPackTest::RunTest(const FString& Parameters)
{
	GameFuseMP::Value Data = GameFuseMP::Value::MakeObject();
	Data.Set("x", 12);
	Data.Set("y", -3.75);
	Data.Set("list", GameFuseMP::Value::MakeArray({1, "two", true, GameFuseMP::Value()}));
	Data.Set("big", static_cast<long long>(4000000000LL));
	const std::vector<uint8_t> Bytes = GameFuseMP::MsgPack::Encode(Data);
	GameFuseMP::Value Back;
	TestTrue(TEXT("decodes"), GameFuseMP::MsgPack::Decode(Bytes, Back));
	TestTrue(TEXT("round-trips"), Back == Data);
	TestTrue(TEXT("fixint"), GameFuseMP::MsgPack::Encode(GameFuseMP::Value(5)) == std::vector<uint8_t>({0x05}));
	TestTrue(TEXT("uint16"), GameFuseMP::MsgPack::Encode(GameFuseMP::Value(65535)) == std::vector<uint8_t>({0xcd, 0xff, 0xff}));
	GameFuseMP::Value Undefined;
	TestTrue(TEXT("msgpackr undefined is null"), GameFuseMP::MsgPack::Decode(std::vector<uint8_t>({0xd4, 0x00, 0x00}), Undefined) && Undefined.IsNull());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGameFuseMultiplayerFramesTest, "GameFuse.Multiplayer.Core.Frames", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGameFuseMultiplayerFramesTest::RunTest(const FString& Parameters)
{
	GameFuseMP::FFrame Frame;
	TestTrue(TEXT("JOIN_ROOM decodes"), GameFuseMP::Frames::Decode(GameFuseMP::Frames::ServerJoinRoom("abc", "none"), Frame));
	TestEqual(TEXT("token"), GameFuseMPUnreal::ToFString(Frame.ReconnectionToken), FString(TEXT("abc")));
	GameFuseMP::Value Payload = GameFuseMP::Value::MakeArray({"move", 1});
	TestTrue(TEXT("ROOM_DATA decodes"), GameFuseMP::Frames::Decode(GameFuseMP::Frames::RoomData("m", &Payload), Frame));
	TestTrue(TEXT("ROOM_DATA payload"), Frame.Type == "m" && Frame.Payload == Payload);
	std::vector<uint8_t> Length;
	GameFuseMP::Frames::WriteSchemaString(std::string(300, 'y'), Length);
	TestTrue(TEXT("schema str16 is little-endian"), Length[0] == 0xda && Length[1] == 0x2c && Length[2] == 0x01);
	TestTrue(TEXT("retry schedule"), GameFuseMP::Reconnect::Schedule(3) == std::vector<double>({0.5, 1, 2, 3}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGameFuseMultiplayerJsonTest, "GameFuse.Multiplayer.Core.Json", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGameFuseMultiplayerJsonTest::RunTest(const FString& Parameters)
{
	GameFuseMP::Value Parsed;
	TestTrue(TEXT("parses"), GameFuseMP::Json::Parse("{\"a\":[1,2.5,\"x\",null,true],\"o\":{\"k\":\"v\"}}", Parsed));
	const TSharedPtr<FJsonValue> Unreal = GameFuseMPUnreal::ToJsonValue(Parsed);
	TestTrue(TEXT("to FJsonValue"), Unreal.IsValid() && Unreal->Type == EJson::Object);
	TestEqual(TEXT("nested string"), Unreal->AsObject()->GetObjectField(TEXT("o"))->GetStringField(TEXT("k")), FString(TEXT("v")));
	TestTrue(TEXT("back from FJsonValue"), GameFuseMPUnreal::FromJsonValue(Unreal) == Parsed);
	TestEqual(TEXT("UTF-8 round trip"), GameFuseMPUnreal::ToFString(GameFuseMPUnreal::ToStd(TEXT("héllo"))), FString(TEXT("héllo")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
