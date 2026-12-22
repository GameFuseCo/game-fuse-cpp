/**
 *  Copyright (c) 2026 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#if WITH_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Library/GameFuseStructLibrary.h"
#include "Library/GameFuseUtilities.h"

// Reading answers and writing log lines. These tests need no server.
BEGIN_DEFINE_SPEC(GameFuseUtilitiesSpec, "GameFuseTests.GameFuseUtilities",
				  EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(GameFuseUtilitiesSpec);

void GameFuseUtilitiesSpec::Define()
{
	Describe("Leaderboard extra data", [this]() {
		It("keeps every entry, whatever form its extra data has", [this]() {
			// 1: JSON text wrapped once (Unity, Unreal)   2: wrapped as text twice (older JavaScript entries)
			// 3: a plain object   4: null   5: missing   6: text that is not JSON   7: numbers and booleans, wrapped three times
			const FString Json = TEXT(R"JSON({"leaderboard_entries":[
				{"username":"one","score":10,"leaderboard_name":"solo","game_user_id":1,"created_at":"2026-01-01","metadata":"{\"time_ms\":13069,\"client\":\"unity\"}"},
				{"username":"two","score":20,"leaderboard_name":"solo","game_user_id":2,"created_at":"2026-01-01","metadata":"\"{\\\"time_ms\\\":13069,\\\"client\\\":\\\"js\\\"}\""},
				{"username":"three","score":30,"leaderboard_name":"solo","game_user_id":3,"created_at":"2026-01-01","metadata":{"time_ms":"13084","client":"cpp"}},
				{"username":"four","score":40,"leaderboard_name":"solo","game_user_id":4,"created_at":"2026-01-01","metadata":null},
				{"username":"five","score":50,"leaderboard_name":"solo","game_user_id":5,"created_at":"2026-01-01"},
				{"username":"six","score":60,"leaderboard_name":"solo","game_user_id":6,"created_at":"2026-01-01","metadata":"not json at all"},
				{"username":"seven","score":70,"leaderboard_name":"solo","game_user_id":7,"created_at":"2026-01-01","metadata":"\"\\\"{\\\\\\\"ratio\\\\\\\":1.5,\\\\\\\"clean\\\\\\\":true,\\\\\\\"lost\\\\\\\":false,\\\\\\\"hits\\\\\\\":0}\\\"\""}
			]})JSON");

			TArray<FGFLeaderboardEntry> Entries;
			TestTrue("the list is read", GameFuseUtilities::ConvertJsonToLeaderboardEntries(Entries, Json));
			TestEqual("no entry is dropped", Entries.Num(), 7);
			if (Entries.Num() != 7) {
				return;
			}

			TestEqual("username", Entries[1].Username, FString(TEXT("two")));
			TestEqual("score", Entries[1].Score, 20);

			TestEqual("wrapped once: number without trailing zeros", Entries[0].Metadata.FindRef(TEXT("time_ms")), FString(TEXT("13069")));
			TestEqual("wrapped once: text", Entries[0].Metadata.FindRef(TEXT("client")), FString(TEXT("unity")));

			TestEqual("wrapped twice: number", Entries[1].Metadata.FindRef(TEXT("time_ms")), FString(TEXT("13069")));
			TestEqual("wrapped twice: text", Entries[1].Metadata.FindRef(TEXT("client")), FString(TEXT("js")));

			TestEqual("object: text value", Entries[2].Metadata.FindRef(TEXT("time_ms")), FString(TEXT("13084")));
			TestEqual("object: two values", Entries[2].Metadata.Num(), 2);

			TestEqual("null gives an empty map", Entries[3].Metadata.Num(), 0);
			TestEqual("missing gives an empty map", Entries[4].Metadata.Num(), 0);
			TestEqual("unreadable gives an empty map", Entries[5].Metadata.Num(), 0);

			TestEqual("wrapped three times: fraction", Entries[6].Metadata.FindRef(TEXT("ratio")), FString(TEXT("1.5")));
			TestEqual("boolean true", Entries[6].Metadata.FindRef(TEXT("clean")), FString(TEXT("true")));
			TestEqual("boolean false", Entries[6].Metadata.FindRef(TEXT("lost")), FString(TEXT("false")));
			TestEqual("zero", Entries[6].Metadata.FindRef(TEXT("hits")), FString(TEXT("0")));
		});

		It("reads a game round whose extra data holds numbers, is text, or is null", [this]() {
			FGFGameRound WithNumbers;
			TestTrue("object with numbers", GameFuseUtilities::ConvertJsonToGameRound(WithNumbers, TEXT(R"JSON({"id":1,"game_user_id":2,"score":5,"place":null,"game_type":"solo","metadata":{"time_ms":13069,"clean":true}})JSON")));
			TestEqual("number as text", WithNumbers.Metadata.FindRef(TEXT("time_ms")), FString(TEXT("13069")));
			TestEqual("boolean as text", WithNumbers.Metadata.FindRef(TEXT("clean")), FString(TEXT("true")));

			FGFGameRound AsText;
			TestTrue("JSON text", GameFuseUtilities::ConvertJsonToGameRound(AsText, TEXT(R"JSON({"id":1,"game_user_id":2,"metadata":"{\"laps\":3}"})JSON")));
			TestEqual("text is unwrapped", AsText.Metadata.FindRef(TEXT("laps")), FString(TEXT("3")));

			FGFGameRound Null;
			TestTrue("null", GameFuseUtilities::ConvertJsonToGameRound(Null, TEXT(R"JSON({"id":1,"game_user_id":2,"metadata":null})JSON")));
			TestEqual("null gives an empty map", Null.Metadata.Num(), 0);

			FGFGameRound Unreadable;
			TestTrue("unreadable", GameFuseUtilities::ConvertJsonToGameRound(Unreadable, TEXT(R"JSON({"id":1,"game_user_id":2,"metadata":"oops"})JSON")));
			TestEqual("unreadable gives an empty map", Unreadable.Metadata.Num(), 0);
		});
	});

	Describe("The sign-in token in the log", [this]() {
		It("shows only the first 4 characters", [this]() {
			const FString Token = TEXT("abcd1234efgh5678");

			TestEqual("header line",
					  GameFuseUtilities::RedactAuthToken(TEXT("authentication-token: ") + Token),
					  FString(TEXT("authentication-token: abcd...")));

			TestEqual("address",
					  GameFuseUtilities::RedactAuthToken(TEXT("https://gamefuse.co/api/v3/games/1/leaderboard_entries?authentication_token=") + Token + TEXT("&leaderboard_name=solo&limit=5")),
					  FString(TEXT("https://gamefuse.co/api/v3/games/1/leaderboard_entries?authentication_token=abcd...&leaderboard_name=solo&limit=5")));

			TestEqual("address, last parameter",
					  GameFuseUtilities::RedactAuthToken(TEXT("/users/1?authentication_token=") + Token),
					  FString(TEXT("/users/1?authentication_token=abcd...")));

			TestEqual("JSON body",
					  GameFuseUtilities::RedactAuthToken(TEXT("{\"id\":7,\"authentication_token\":\"") + Token + TEXT("\",\"username\":\"dune\"}")),
					  FString(TEXT("{\"id\":7,\"authentication_token\":\"abcd...\",\"username\":\"dune\"}")));

			TestEqual("JSON body with spaces",
					  GameFuseUtilities::RedactAuthToken(TEXT("{ \"authentication_token\" : \"") + Token + TEXT("\" }")),
					  FString(TEXT("{ \"authentication_token\" : \"abcd...\" }")));

			TestEqual("JSON kept as text",
					  GameFuseUtilities::RedactAuthToken(TEXT("\"{\\\"authentication_token\\\":\\\"") + Token + TEXT("\\\"}\"")),
					  FString(TEXT("\"{\\\"authentication_token\\\":\\\"abcd...\\\"}\"")));

			const FString Twice = GameFuseUtilities::RedactAuthToken(TEXT("authentication-token: ") + Token + TEXT("\n/x?authentication_token=") + Token);
			TestFalse("both places in one text", Twice.Contains(Token));

			TestEqual("text without a token is unchanged",
					  GameFuseUtilities::RedactAuthToken(TEXT("{\"error\":\"Invalid email or password\"}")),
					  FString(TEXT("{\"error\":\"Invalid email or password\"}")));

			TestEqual("the name alone is unchanged",
					  GameFuseUtilities::RedactAuthToken(TEXT("authentication_token is missing")),
					  FString(TEXT("authentication_token is missing")));

			TestEqual("null is unchanged",
					  GameFuseUtilities::RedactAuthToken(TEXT("{\"authentication_token\":null}")),
					  FString(TEXT("{\"authentication_token\":null}")));
		});
	});

	Describe("A password, an email and the game's API token in the log", [this]() {
		It("hides the password and email and shows 4 characters of the API token", [this]() {
			TestEqual("sign-up body",
					  GameFuseUtilities::RedactAuthToken(TEXT("{\"email\":\"a@example.com\",\"password\":\"secret-1\",\"password_confirmation\":\"secret-1\",\"username\":\"dune\"}")),
					  FString(TEXT("{\"email\":\"...\",\"password\":\"...\",\"password_confirmation\":\"...\",\"username\":\"dune\"}")));

			TestEqual("address",
					  GameFuseUtilities::RedactAuthToken(TEXT("/games/verify?game_token=abcd1234efgh&game_id=7")),
					  FString(TEXT("/games/verify?game_token=abcd...&game_id=7")));
		});
	});

	Describe("The reason for a failed request", [this]() {
		It("is the server's plain words", [this]() {
			TestEqual("plain text", GameFuseUtilities::ExtractErrorMessage(TEXT("Invalid email or password"), 401), FString(TEXT("Invalid email or password")));
			TestEqual("error field", GameFuseUtilities::ExtractErrorMessage(TEXT("{\"error\":\"Must pass a user_id or username!\"}"), 422), FString(TEXT("Must pass a user_id or username!")));
			TestEqual("message field", GameFuseUtilities::ExtractErrorMessage(TEXT("{\"message\":\"Group not found\"}"), 404), FString(TEXT("Group not found")));
			TestEqual("list of errors", GameFuseUtilities::ExtractErrorMessage(TEXT("{\"errors\":[\"Name is taken\",\"Name is too short\"]}"), 422), FString(TEXT("Name is taken, Name is too short")));
			TestEqual("a web page", GameFuseUtilities::ExtractErrorMessage(TEXT("<!DOCTYPE html><html><body>Not found</body></html>"), 404), FString(TEXT("The request failed (HTTP 404)")));
			TestEqual("nothing", GameFuseUtilities::ExtractErrorMessage(TEXT(""), 500), FString(TEXT("The request failed (HTTP 500)")));
		});
	});

	Describe("Friends and chats", [this]() {
		It("reads each list of friend requests from its own field", [this]() {
			const FString Json = TEXT(R"JSON({"friends":[{"id":1,"username":"amy"}],
				"outgoing_friend_requests":[{"friendship_id":11,"id":2,"username":"bob"}],
				"incoming_friend_requests":[{"friendship_id":12,"id":3,"username":"cy"},{"friendship_id":13,"id":4,"username":"di"}]})JSON");

			TArray<FGFFriendRequest> Outgoing;
			TArray<FGFFriendRequest> Incoming;
			TestTrue("outgoing", GameFuseUtilities::ConvertJsonToFriendRequests(Outgoing, Json, TEXT("outgoing_friend_requests")));
			TestTrue("incoming", GameFuseUtilities::ConvertJsonToFriendRequests(Incoming, Json, TEXT("incoming_friend_requests")));
			TestEqual("one outgoing", Outgoing.Num(), 1);
			TestEqual("two incoming", Incoming.Num(), 2);
			if (Outgoing.Num() == 1) {
				TestEqual("outgoing friendship id", Outgoing[0].FriendshipId, 11);
			}
		});

		It("fills the group of a chat", [this]() {
			FGFChat FromField;
			TestTrue("group_id", GameFuseUtilities::ConvertJsonToChat(FromField, FString(TEXT("{\"id\":5,\"group_id\":42,\"creator_id\":9,\"creator_type\":\"User\"}"))));
			TestEqual("from group_id", FromField.GroupId, 42);

			FGFChat FromCreator;
			TestTrue("creator", GameFuseUtilities::ConvertJsonToChat(FromCreator, FString(TEXT("{\"id\":5,\"creator_id\":42,\"creator_type\":\"Group\"}"))));
			TestEqual("from the creator when a group made the chat", FromCreator.GroupId, 42);

			FGFChat Direct;
			TestTrue("direct", GameFuseUtilities::ConvertJsonToChat(Direct, FString(TEXT("{\"id\":5,\"creator_id\":9,\"creator_type\":\"User\"}"))));
			TestEqual("0 for a chat between players", Direct.GroupId, 0);
		});
	});
}

#endif
