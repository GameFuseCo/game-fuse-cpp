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
#include "Kismet/GameplayStatics.h"
#include "Objects/GameFuseSignData.h"
#include "Subsystems/GameFuseUser.h"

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

	Describe("Sign in with Steam", [this]() {
		It("turns the bytes of a Steam ticket into hex text", [this]() {
			const uint8 Bytes[] = {0x14, 0x00, 0x00, 0x00, 0xAB, 0xCD, 0xEF, 0x09, 0xFF, 0x7F, 0x80};
			TestEqual("pointer and length",
					  GameFuseUtilities::SteamTicketToHex(Bytes, 11),
					  FString(TEXT("14000000abcdef09ff7f80")));

			TestEqual("only the first bytes when the length is shorter",
					  GameFuseUtilities::SteamTicketToHex(Bytes, 2),
					  FString(TEXT("1400")));

			TArray<uint8> Array;
			Array.Append(Bytes, 11);
			TestEqual("array of bytes", GameFuseUtilities::SteamTicketToHex(Array), FString(TEXT("14000000abcdef09ff7f80")));

			TArray<uint8> Every;
			for (int32 Value = 0; Value < 256; ++Value) {
				Every.Add(static_cast<uint8>(Value));
			}
			const FString EveryHex = GameFuseUtilities::SteamTicketToHex(Every);
			TestEqual("two characters for each byte", EveryHex.Len(), 512);
			TestTrue("starts with 000102", EveryHex.StartsWith(TEXT("000102"), ESearchCase::CaseSensitive));
			TestTrue("ends with fdfeff", EveryHex.EndsWith(TEXT("fdfeff"), ESearchCase::CaseSensitive));

			TestEqual("no bytes", GameFuseUtilities::SteamTicketToHex(TArray<uint8>()), FString());
			TestEqual("null pointer", GameFuseUtilities::SteamTicketToHex(nullptr, 8), FString());
			TestEqual("length 0", GameFuseUtilities::SteamTicketToHex(Bytes, 0), FString());
			TestEqual("length below 0", GameFuseUtilities::SteamTicketToHex(Bytes, -3), FString());
		});

		It("reads the Steam fields of a player", [this]() {
			FGFUserData Steam;
			TestTrue("sign in with Steam answer", GameFuseUtilities::ConvertJsonToUserData(Steam, FString(TEXT(R"JSON({"id":7,"username":"dune","credits":5,"score":9,"email":"steam-76561198000000001@example.com","is_new_user":true,"last_login":"2026-12-28","number_of_logins":1,"authentication_token":"abcd1234","steam_id":"76561198000000001","steam_name":"Dune Rider","steam_avatar_url":"https://avatars.steamstatic.com/abc_full.jpg"})JSON"))));
			TestEqual("id", Steam.Id, 7);
			TestEqual("username", Steam.Username, FString(TEXT("dune")));
			TestEqual("token", Steam.AuthenticationToken, FString(TEXT("abcd1234")));
			TestEqual("Steam ID keeps all its digits", Steam.SteamId, FString(TEXT("76561198000000001")));
			TestEqual("Steam name", Steam.SteamName, FString(TEXT("Dune Rider")));
			TestEqual("Steam avatar", Steam.SteamAvatarUrl, FString(TEXT("https://avatars.steamstatic.com/abc_full.jpg")));

			FGFUserData Plain;
			TestTrue("a player who did not sign in with Steam", GameFuseUtilities::ConvertJsonToUserData(Plain, FString(TEXT(R"JSON({"id":8,"username":"amy","credits":0,"score":0})JSON"))));
			TestEqual("no Steam ID", Plain.SteamId, FString());
			TestEqual("no Steam name", Plain.SteamName, FString());
			TestEqual("no Steam avatar", Plain.SteamAvatarUrl, FString());

			FGFUserData Nulls;
			TestTrue("null Steam fields", GameFuseUtilities::ConvertJsonToUserData(Nulls, FString(TEXT(R"JSON({"id":9,"username":"bob","steam_id":"76561198000000002","steam_name":null,"steam_avatar_url":null})JSON"))));
			TestEqual("Steam ID", Nulls.SteamId, FString(TEXT("76561198000000002")));
			TestEqual("null name is empty", Nulls.SteamName, FString());
			TestEqual("null avatar is empty", Nulls.SteamAvatarUrl, FString());
		});

		It("reads the list of Steam friends", [this]() {
			TArray<FGFUserData> Friends;
			bool bPrivate = true;
			FString Unavailable = TEXT("old");
			TestTrue("two friends", GameFuseUtilities::ConvertJsonToSteamFriendsList(Friends, bPrivate, Unavailable, TEXT(R"JSON({"steam_friends":[
				{"id":1,"username":"amy","credits":3,"score":4,"email":"a@example.com","is_new_user":false,"steam_id":"76561198000000001","steam_name":"Amy","steam_avatar_url":"https://avatars.steamstatic.com/a.jpg"},
				{"id":2,"username":"bob","credits":0,"score":0,"email":"b@example.com","is_new_user":false,"steam_id":"76561198000000002","steam_name":"Bob","steam_avatar_url":"https://avatars.steamstatic.com/b.jpg"}],
				"steam_friends_private":false,"steam_friends_unavailable":null})JSON")));
			TestEqual("two friends in the list", Friends.Num(), 2);
			TestFalse("not private", bPrivate);
			TestEqual("null unavailable reason is empty", Unavailable, FString());
			if (Friends.Num() == 2) {
				TestEqual("first id", Friends[0].Id, 1);
				TestEqual("first credits", Friends[0].Credits, 3);
				TestEqual("first Steam name", Friends[0].SteamName, FString(TEXT("Amy")));
				TestEqual("second username", Friends[1].Username, FString(TEXT("bob")));
				TestEqual("second Steam ID", Friends[1].SteamId, FString(TEXT("76561198000000002")));
				TestEqual("second Steam avatar", Friends[1].SteamAvatarUrl, FString(TEXT("https://avatars.steamstatic.com/b.jpg")));
			}

			TestTrue("private list", GameFuseUtilities::ConvertJsonToSteamFriendsList(Friends, bPrivate, Unavailable, TEXT(R"JSON({"steam_friends":[],"steam_friends_private":true})JSON")));
			TestEqual("private: the old list is emptied", Friends.Num(), 0);
			TestTrue("private", bPrivate);
			TestEqual("private: no unavailable reason", Unavailable, FString());

			TestTrue("empty list", GameFuseUtilities::ConvertJsonToSteamFriendsList(Friends, bPrivate, Unavailable, TEXT(R"JSON({"steam_friends":[]})JSON")));
			TestEqual("empty", Friends.Num(), 0);
			TestFalse("not private when the field is missing", bPrivate);
			TestEqual("no reason when the field is missing", Unavailable, FString());

			TestTrue("not a Steam player", GameFuseUtilities::ConvertJsonToSteamFriendsList(Friends, bPrivate, Unavailable, TEXT(R"JSON({"steam_friends":[],"steam_friends_private":false,"steam_friends_unavailable":"not_steam_player"})JSON")));
			TestEqual("not a Steam player: empty", Friends.Num(), 0);
			TestEqual("not a Steam player: reason", Unavailable, FString(TEXT("not_steam_player")));

			TestTrue("Steam not set up", GameFuseUtilities::ConvertJsonToSteamFriendsList(Friends, bPrivate, Unavailable, TEXT(R"JSON({"steam_friends":[],"steam_friends_unavailable":"steam_not_set_up"})JSON")));
			TestEqual("Steam not set up: reason", Unavailable, FString(TEXT("steam_not_set_up")));

			TestFalse("an error answer is not a list", GameFuseUtilities::ConvertJsonToSteamFriendsList(Friends, bPrivate, Unavailable, TEXT(R"JSON({"error":"nope"})JSON")));
			TestFalse("text that is not JSON", GameFuseUtilities::ConvertJsonToSteamFriendsList(Friends, bPrivate, Unavailable, TEXT("oops")));
			TestEqual("a failed read leaves the reason as it was", Unavailable, FString(TEXT("steam_not_set_up")));
		});

		It("reads another player's Steam name without a Steam ID", [this]() {
			FGFUserData Other;
			TestTrue("another player", GameFuseUtilities::ConvertJsonToUserData(Other, FString(TEXT(R"JSON({"id":12,"username":"cy","credits":1,"score":2,"steam_name":"Cy","steam_avatar_url":"https://avatars.steamstatic.com/c.jpg"})JSON"))));
			TestEqual("no Steam ID", Other.SteamId, FString());
			TestEqual("Steam name", Other.SteamName, FString(TEXT("Cy")));
			TestTrue("still a Steam user", GameFuseUtilities::IsSteamUser(Other));
		});

		It("reads a sign in with Steam answer with an empty email", [this]() {
			FGFUserData Steam;
			TestTrue("full sign-in answer", GameFuseUtilities::ConvertJsonToUserData(Steam, FString(TEXT(R"JSON({"id":7,"username":"dune","credits":5,"score":9,"email":"","is_new_user":true,"last_login":"2026-12-28","number_of_logins":3,"authentication_token":"abcd1234","steam_id":"76561198000000001","steam_name":"Dune Rider","steam_avatar_url":"https://avatars.steamstatic.com/abc_full.jpg"})JSON"))));
			TestEqual("id", Steam.Id, 7);
			TestEqual("number of logins", Steam.NumberOfLogins, 3);
			TestEqual("token", Steam.AuthenticationToken, FString(TEXT("abcd1234")));
			TestEqual("Steam ID", Steam.SteamId, FString(TEXT("76561198000000001")));
		});

		It("tells who is a Steam user", [this]() {
			FGFUserData Plain;
			TestFalse("no Steam fields", GameFuseUtilities::IsSteamUser(Plain));
			TestFalse("no Steam fields (Blueprint node)", UGameFuseUser::IsSteamUser(Plain));

			FGFUserData WithId;
			WithId.SteamId = TEXT("76561198000000001");
			TestTrue("Steam ID only", GameFuseUtilities::IsSteamUser(WithId));
			TestTrue("Steam ID only (Blueprint node)", UGameFuseUser::IsSteamUser(WithId));

			FGFUserData WithName;
			WithName.SteamName = TEXT("Amy");
			TestTrue("Steam name only", GameFuseUtilities::IsSteamUser(WithName));

			FGFUserData AvatarOnly;
			AvatarOnly.SteamAvatarUrl = TEXT("https://avatars.steamstatic.com/a.jpg");
			TestFalse("a picture alone does not count", GameFuseUtilities::IsSteamUser(AvatarOnly));
		});

		It("keeps the Steam fields in the saved sign in", [this]() {
			const FString Slot = TEXT("GameFuseSteamSpecSlot");
			UGameFuseSaveData* Saved = Cast<UGameFuseSaveData>(UGameplayStatics::CreateSaveGameObject(UGameFuseSaveData::StaticClass()));
			Saved->UserData.Id = 7;
			Saved->UserData.Username = TEXT("dune");
			Saved->UserData.AuthenticationToken = TEXT("abcd1234");
			Saved->UserData.SteamId = TEXT("76561198000000001");
			Saved->UserData.SteamName = TEXT("Dune Rider");
			Saved->UserData.SteamAvatarUrl = TEXT("https://avatars.steamstatic.com/abc_full.jpg");
			TestTrue("saved", UGameplayStatics::SaveGameToSlot(Saved, Slot, 0));

			const UGameFuseSaveData* Loaded = Cast<UGameFuseSaveData>(UGameplayStatics::LoadGameFromSlot(Slot, 0));
			TestNotNull("loaded", Loaded);
			if (Loaded) {
				TestEqual("id", Loaded->UserData.Id, 7);
				TestEqual("token", Loaded->UserData.AuthenticationToken, FString(TEXT("abcd1234")));
				TestEqual("Steam ID", Loaded->UserData.SteamId, FString(TEXT("76561198000000001")));
				TestEqual("Steam name", Loaded->UserData.SteamName, FString(TEXT("Dune Rider")));
				TestEqual("Steam avatar", Loaded->UserData.SteamAvatarUrl, FString(TEXT("https://avatars.steamstatic.com/abc_full.jpg")));
				TestTrue("still a Steam user after the restart", GameFuseUtilities::IsSteamUser(Loaded->UserData));
			}
			UGameplayStatics::DeleteGameInSlot(Slot, 0);
		});

		It("keeps the Steam ticket out of the log", [this]() {
			TestEqual("sign in with Steam body",
					  GameFuseUtilities::RedactAuthToken(TEXT("{\"ticket\":\"14000000abcdef\",\"identity\":\"gamefuse\"}")),
					  FString(TEXT("{\"ticket\":\"...\",\"identity\":\"gamefuse\"}")));

			TestEqual("the server's words about a ticket are unchanged",
					  GameFuseUtilities::RedactAuthToken(TEXT("{\"error\":\"ticket must be the Steam session ticket as a hex string\"}")),
					  FString(TEXT("{\"error\":\"ticket must be the Steam session ticket as a hex string\"}")));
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

		It("comes with the server's fixed name when the answer has one", [this]() {
			const FString Body = TEXT("{\"error\":\"Steam refused the ticket\",\"code\":\"steam_ticket_refused\"}");
			TestEqual("the words, not the JSON", GameFuseUtilities::ExtractErrorMessage(Body, 401), FString(TEXT("Steam refused the ticket")));
			TestEqual("the name", GameFuseUtilities::ExtractErrorName(Body), FString(TEXT("steam_ticket_refused")));
			TestEqual("linked already", GameFuseUtilities::ExtractErrorName(TEXT(" {\"error\":\"This Steam account is linked to another player\",\"code\":\"steam_already_linked\"} ")), FString(TEXT("steam_already_linked")));

			TestEqual("no code field", GameFuseUtilities::ExtractErrorName(TEXT("{\"error\":\"Must pass a user_id or username!\"}")), FString());
			TestEqual("a number is not a name", GameFuseUtilities::ExtractErrorName(TEXT("{\"error\":\"nope\",\"code\":42}")), FString());
			TestEqual("null", GameFuseUtilities::ExtractErrorName(TEXT("{\"error\":\"nope\",\"code\":null}")), FString());
			TestEqual("plain text (429)", GameFuseUtilities::ExtractErrorName(TEXT("Retry later")), FString());
			TestEqual("a web page", GameFuseUtilities::ExtractErrorName(TEXT("<html>code</html>")), FString());
			TestEqual("broken JSON", GameFuseUtilities::ExtractErrorName(TEXT("{\"code\":")), FString());
			TestEqual("nothing", GameFuseUtilities::ExtractErrorName(TEXT("")), FString());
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
