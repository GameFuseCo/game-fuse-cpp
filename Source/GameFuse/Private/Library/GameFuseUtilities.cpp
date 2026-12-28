/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "Library/GameFuseUtilities.h"
#include "Interfaces/IHttpResponse.h"
#include "Library/GameFuseEnumLibrary.h"
#include "Library/GameFuseLog.h"
#include "Library/GameFuseStructLibrary.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"


#pragma region Struct => JSON Conversion

bool GameFuseUtilities::ConvertGameRoundToJson(const FGFGameRound& GameRound, const TSharedPtr<FJsonObject>& JsonObject)
{
	// required fields
	JsonObject->SetNumberField(TEXT("game_user_id"), GameRound.GameUserId);

	if (GameRound.StartTime != FDateTime()) {
		JsonObject->SetStringField(TEXT("start_time"), GameRound.StartTime.ToIso8601());
	}
	if (GameRound.EndTime != FDateTime()) {
		JsonObject->SetStringField(TEXT("end_time"), GameRound.EndTime.ToIso8601());
	}

	JsonObject->SetNumberField(TEXT("score"), GameRound.Score);

	if (GameRound.Place >= 0) {
		JsonObject->SetNumberField(TEXT("place"), GameRound.Place);
	}

	if (!GameRound.GameType.IsEmpty()) {
		JsonObject->SetStringField(TEXT("game_type"), GameRound.GameType);
	} else { // special case since it's marked as not required, but the request will fail without it
		UE_LOG(LogGameFuse, Warning, TEXT("GameRoundToJson: Missing required field 'game_type', adding default value"));
		JsonObject->SetStringField(TEXT("game_type"), TEXT("default"));
	}

	if (GameRound.bMultiplayer) {
		JsonObject->SetBoolField(TEXT("multiplayer"), GameRound.bMultiplayer);
	}
	if (GameRound.MultiplayerGameRoundId >= 0) {
		JsonObject->SetNumberField(TEXT("multiplayer_game_round_id"), GameRound.MultiplayerGameRoundId);
	}

	if (!GameRound.Metadata.IsEmpty()) {
		JsonObject->SetObjectField(TEXT("metadata"), ConvertMapToJsonObject(GameRound.Metadata));
	}

	return true;
}

bool GameFuseUtilities::ConvertGroupToJson(const FGFGroup& Group, const TSharedPtr<FJsonObject>& JsonObject)
{
	JsonObject->SetStringField(TEXT("name"), Group.Name);
	JsonObject->SetStringField(TEXT("group_type"), Group.GroupType);
	JsonObject->SetNumberField(TEXT("max_group_size"), Group.MaxGroupSize);
	JsonObject->SetBoolField(TEXT("can_auto_join"), Group.bCanAutoJoin);
	JsonObject->SetBoolField(TEXT("is_invite_only"), Group.bIsInviteOnly);
	JsonObject->SetBoolField(TEXT("searchable"), Group.bSearchable);
	JsonObject->SetBoolField(TEXT("admins_only_can_create_attributes"), Group.bAdminsOnlyCanCreateAttributes);

	return true;
}

bool GameFuseUtilities::ConvertMessageToJson(const FGFMessage& Message, const TSharedPtr<FJsonObject>& JsonObject)
{
	if (Message.Text.IsEmpty()) {
		UE_LOG(LogGameFuse, Error, TEXT("Message text is required"));
		return false;
	}

	JsonObject->SetStringField(TEXT("text"), Message.Text);

	if (Message.Id > 0) {
		JsonObject->SetNumberField(TEXT("id"), Message.Id);
	}

	if (Message.UserId > 0) {
		JsonObject->SetNumberField(TEXT("user_id"), Message.UserId);
	}

	if (Message.CreatedAt != FDateTime()) {
		JsonObject->SetStringField(TEXT("created_at"), Message.CreatedAt.ToIso8601());
	}

	if (!Message.ReadBy.IsEmpty()) {
		TArray<TSharedPtr<FJsonValue>> ReadByArray;
		for (const int32 UserId : Message.ReadBy) {
			ReadByArray.Add(MakeShared<FJsonValueNumber>(UserId));
		}
		JsonObject->SetArrayField(TEXT("read_by"), ReadByArray);
	}

	JsonObject->SetBoolField(TEXT("read"), Message.bRead);

	return true;
}

bool GameFuseUtilities::ConvertChatToJson(const FGFChat& Chat, const TSharedPtr<FJsonObject>& JsonObject)
{
	if (Chat.CreatorId <= 0) {
		UE_LOG(LogGameFuse, Error, TEXT("Creator ID is required"));
		return false;
	}

	if (Chat.Id > 0) {
		JsonObject->SetNumberField(TEXT("id"), Chat.Id);
	}

	JsonObject->SetNumberField(TEXT("creator_id"), Chat.CreatorId);
	JsonObject->SetStringField(TEXT("creator_type"), Chat.CreatorType);

	// Convert messages array
	if (!Chat.Messages.IsEmpty()) {
		TArray<TSharedPtr<FJsonValue>> MessagesArray;
		for (const FGFMessage& Message : Chat.Messages) {
			TSharedPtr<FJsonObject> MessageObject = MakeShared<FJsonObject>();
			if (ConvertMessageToJson(Message, MessageObject)) {
				MessagesArray.Add(MakeShared<FJsonValueObject>(MessageObject));
			}
		}
		JsonObject->SetArrayField(TEXT("messages"), MessagesArray);
	}

	// Convert participants array
	if (!Chat.Participants.IsEmpty()) {
		TArray<TSharedPtr<FJsonValue>> ParticipantsArray;
		for (const FGFUserData& User : Chat.Participants) {
			TSharedPtr<FJsonObject> UserObject = MakeShared<FJsonObject>();
			UserObject->SetNumberField(TEXT("id"), User.Id);
			UserObject->SetStringField(TEXT("username"), User.Username);
			UserObject->SetNumberField(TEXT("credits"), User.Credits);
			UserObject->SetNumberField(TEXT("score"), User.Score);
			ParticipantsArray.Add(MakeShared<FJsonValueObject>(UserObject));
		}
		JsonObject->SetArrayField(TEXT("participants"), ParticipantsArray);
	}

	return true;
}

#pragma endregion

#pragma region JSON => Struct Conversion

bool GameFuseUtilities::ConvertJsonToGameData(FGFGameData& InGameData, const FString& JsonString)
{
	if (JsonString.IsEmpty()) {
		UE_LOG(LogGameFuse, Warning, TEXT("ConvertJsonToGameData: Empty JSON string"));
		return false;
	}

	TSharedPtr<FJsonObject> JsonObject;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Warning, TEXT("ConvertJsonToGameData: Failed to parse JSON string: %s"), *JsonString);
		return false;
	}

	return ConvertJsonToGameData(InGameData, JsonObject);
}


bool GameFuseUtilities::ConvertJsonToGameData(FGFGameData& InGameData, const TSharedPtr<FJsonObject>& JsonObject)
{
	if (!JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Invalid JSON object for GameData conversion"));
		return false;
	}

	JsonObject->TryGetNumberField(TEXT("id"), InGameData.Id);
	JsonObject->TryGetStringField(TEXT("token"), InGameData.Token);
	JsonObject->TryGetStringField(TEXT("name"), InGameData.Name);
	JsonObject->TryGetStringField(TEXT("description"), InGameData.Description);

	return true;
}

bool GameFuseUtilities::ConvertJsonToUserData(FGFUserData& InUserData, const FString& JsonString)
{
	TSharedPtr<FJsonObject> JsonObject;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Warning, TEXT("ConvertJsonToUserData: Failed to parse JSON string: %s"), *RedactAuthToken(JsonString));
		return false;
	}

	return ConvertJsonToUserData(InUserData, JsonObject);
}

bool GameFuseUtilities::ConvertJsonToUserData(FGFUserData& InUserData, const TSharedPtr<FJsonObject>& JsonObject)
{
	if (!JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Invalid JSON object for UserData conversion"));
		return false;
	}

	// Extract basic user data
	JsonObject->TryGetNumberField(TEXT("id"), InUserData.Id);
	JsonObject->TryGetStringField(TEXT("username"), InUserData.Username);
	JsonObject->TryGetNumberField(TEXT("number_of_logins"), InUserData.NumberOfLogins);
	JsonObject->TryGetStringField(TEXT("authentication_token"), InUserData.AuthenticationToken);
	JsonObject->TryGetNumberField(TEXT("score"), InUserData.Score);
	JsonObject->TryGetNumberField(TEXT("credits"), InUserData.Credits);
	JsonObject->TryGetStringField(TEXT("last_login"), InUserData.LastLogin);

	// Only there for a player with a Steam account. steam_id comes for the signed-in player's own
	// object and for Steam friends only; other players have the name and the picture.
	JsonObject->TryGetStringField(TEXT("steam_id"), InUserData.SteamId);
	JsonObject->TryGetStringField(TEXT("steam_name"), InUserData.SteamName);
	JsonObject->TryGetStringField(TEXT("steam_avatar_url"), InUserData.SteamAvatarUrl);

	return true;
}

bool GameFuseUtilities::ConvertJsonToStoreItem(FGFStoreItem& InStoreItem, const TSharedPtr<FJsonValue>& JsonValue)
{
	if (JsonValue->Type != EJson::Object) {
		UE_LOG(LogGameFuse, Error, TEXT("Fetching Store Items Failed to parse JSON Items"));
		return false;
	}

	const TSharedPtr<FJsonObject> JsonObject = JsonValue->AsObject();

	JsonObject->TryGetStringField(TEXT("name"), InStoreItem.Name);
	JsonObject->TryGetStringField(TEXT("category"), InStoreItem.Category);
	JsonObject->TryGetStringField(TEXT("description"), InStoreItem.Description);
	JsonObject->TryGetStringField(TEXT("icon_url"), InStoreItem.IconUrl);

	JsonObject->TryGetNumberField(TEXT("id"), InStoreItem.Id);
	JsonObject->TryGetNumberField(TEXT("cost"), InStoreItem.Cost);

	return true;
}

bool GameFuseUtilities::ConvertJsonStringToStringMap(const FString& String, TMap<FString, FString>& Map)
{
	TSharedPtr<FJsonObject> JsonObject;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(String);

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		// Not an object as it stands: it may be an object wrapped as text again
		return ConvertJsonValueToStringMap(MakeShared<FJsonValueString>(String), Map);
	}

	return ConvertJsonObjectToStringMap(JsonObject, Map);
}

FString GameFuseUtilities::JsonValueToText(const TSharedPtr<FJsonValue>& Value)
{
	if (!Value.IsValid()) {
		return FString();
	}

	switch (Value->Type) {
		case EJson::String:
			return Value->AsString();
		case EJson::Boolean:
			return Value->AsBool() ? TEXT("true") : TEXT("false");
		case EJson::Number: {
			double Number = 0.0;
			if (!Value->TryGetNumber(Number)) {
				return FString();
			}
			// Whole numbers without a decimal point: 13069, not 13069.000000
			if (FMath::IsFinite(Number) && Number == FMath::RoundToDouble(Number) && FMath::Abs(Number) < 1e15) {
				return FString::Printf(TEXT("%lld"), static_cast<int64>(Number));
			}
			return FString::SanitizeFloat(Number, 0);
		}
		case EJson::Object:
		case EJson::Array: {
			FString Text;
			const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
			FJsonSerializer::Serialize(Value, FString(), Writer);
			return Text;
		}
		default: // null
			return FString();
	}
}

bool GameFuseUtilities::ConvertJsonValueToStringMap(const TSharedPtr<FJsonValue>& Value, TMap<FString, FString>& OutMap)
{
	OutMap.Empty();

	// The value is an object, or the JSON text of one, or that text wrapped as text again
	// (entries saved by older libraries). Unwrap text up to 3 times until it is an object.
	TSharedPtr<FJsonValue> Current = Value;
	for (int32 Unwraps = 0; Unwraps < 3 && Current.IsValid() && Current->Type == EJson::String; ++Unwraps) {
		const FString Text = Current->AsString().TrimStartAndEnd();
		Current.Reset();
		if (Text.IsEmpty()) {
			break;
		}
		// Unreal's JSON reader only starts at an object or a list, so read the text as the one item of a list
		TArray<TSharedPtr<FJsonValue>> Wrapped;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(TEXT("[") + Text + TEXT("]"));
		if (FJsonSerializer::Deserialize(Reader, Wrapped) && Wrapped.Num() == 1) {
			Current = Wrapped[0];
		}
	}

	if (!Current.IsValid() || Current->Type != EJson::Object) {
		return false;
	}

	const TSharedPtr<FJsonObject> Object = Current->AsObject();
	if (!Object.IsValid()) {
		return false;
	}
	for (const auto& Pair : Object->Values) {
		OutMap.Add(FString(*Pair.Key), JsonValueToText(Pair.Value)); // (FString(*Key): the key is an FString before UE 5.8 and a UE::FSharedString from 5.8)
	}
	return true;
}

bool GameFuseUtilities::ConvertJsonToLeaderboardEntry(FGFLeaderboardEntry& InLeaderboardItem, const TSharedPtr<FJsonValue>& JsonValue)
{
	if (JsonValue->Type != EJson::Object) {
		return false;
	}

	const TSharedPtr<FJsonObject>& JsonObject = JsonValue->AsObject();

	JsonObject->TryGetStringField(TEXT("leaderboard_name"), InLeaderboardItem.LeaderboardName);
	JsonObject->TryGetStringField(TEXT("username"), InLeaderboardItem.Username);
	JsonObject->TryGetNumberField(TEXT("score"), InLeaderboardItem.Score);
	JsonObject->TryGetNumberField(TEXT("game_user_id"), InLeaderboardItem.GameUserId);
	JsonObject->TryGetStringField(TEXT("created_at"), InLeaderboardItem.DateTime);

	// The extra data arrives as an object, as the JSON text of one, or as that text wrapped as
	// text again (entries saved by other libraries). An entry is never dropped because of it:
	// missing, null or unreadable extra data gives an empty map.
	ConvertJsonValueToStringMap(JsonObject->TryGetField(TEXT("metadata")), InLeaderboardItem.Metadata);

	return true;
}

bool GameFuseUtilities::ConvertJsonToLeaderboardEntries(TArray<FGFLeaderboardEntry>& InLeaderboardArray, const FString& JsonString)
{
	if (JsonString.IsEmpty()) {
		UE_LOG(LogGameFuse, Warning, TEXT("ConvertJsonToGameRound: Empty JSON string"));
		return false;
	}

	TSharedPtr<FJsonObject> JsonObject = MakeShareable(new FJsonObject());
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Warning, TEXT("ConvertJsonToGameRound: Failed to parse JSON string: %s"), *JsonString);
		return false;
	}

	return ConvertJsonToLeaderboardEntries(InLeaderboardArray, JsonObject);
}

bool GameFuseUtilities::ConvertJsonToLeaderboardEntries(TArray<FGFLeaderboardEntry>& InLeaderboardArray, const TSharedPtr<FJsonObject>& JsonObject)
{
	if (!JsonObject->HasField(TEXT("leaderboard_entries"))) {
		UE_LOG(LogGameFuse, Error, TEXT("Invalid JSON object for LeaderboardEntries conversion"));
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* JsonArray;
	if (!JsonObject->TryGetArrayField(TEXT("leaderboard_entries"), JsonArray)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to get leaderboard_entries array from JSON"));
		return false;
	}

	for (const TSharedPtr<FJsonValue>& JsonValue : *JsonArray) {
		FGFLeaderboardEntry LeaderboardEntry;
		if (ConvertJsonToLeaderboardEntry(LeaderboardEntry, JsonValue)) {
			InLeaderboardArray.Add(LeaderboardEntry);
		}
	}

	return true;
}

bool GameFuseUtilities::ConvertLeaderboardItemToJson(const FGFLeaderboardEntry& LeaderboardItem, TSharedPtr<FJsonObject>& JsonObject)
{
	if (LeaderboardItem.LeaderboardName.IsEmpty()) {
		UE_LOG(LogGameFuse, Error, TEXT("Leaderboard name is required"));
		return false;
	}
	JsonObject->SetStringField(TEXT("leaderboard_name"), LeaderboardItem.LeaderboardName);
	JsonObject->SetNumberField(TEXT("score"), LeaderboardItem.Score);
	// Convert metadata to JSON
	if (!LeaderboardItem.Metadata.IsEmpty()) {
		TSharedPtr<FJsonObject> MetadataObject = ConvertMapToJsonObject(LeaderboardItem.Metadata);
		JsonObject->SetObjectField(TEXT("metadata"), MetadataObject);
	}

	return true;
}

bool GameFuseUtilities::ConvertJsonToFriendRequests(TArray<FGFFriendRequest>& OutRequests, const FString& JsonString)
{
	return ConvertJsonToFriendRequests(OutRequests, JsonString, FString());
}

bool GameFuseUtilities::ConvertJsonToFriendRequests(TArray<FGFFriendRequest>& OutRequests, const FString& JsonString, const FString& FieldName)
{
	TSharedPtr<FJsonObject> JsonObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to deserialize JSON string to JSON object"));
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* JsonArray;
	if (!FieldName.IsEmpty()) {
		// One named list (GET /friendships answers both lists together)
		if (!JsonObject->TryGetArrayField(FieldName, JsonArray)) {
			UE_LOG(LogGameFuse, Error, TEXT("Failed to get %s array from JSON"), *FieldName);
			return false;
		}
	} else if (!JsonObject->TryGetArrayField(TEXT("incoming_friend_requests"), JsonArray) &&
		!JsonObject->TryGetArrayField(TEXT("outgoing_friend_requests"), JsonArray)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to get friend_requests array from JSON"));
		return false;
	}

	OutRequests.Empty();
	for (const TSharedPtr<FJsonValue>& JsonValue : *JsonArray) {
		if (const TSharedPtr<FJsonObject> RequestObject = JsonValue->AsObject()) {
			FGFFriendRequest Request;
			if (ConvertJsonToFriendRequest(Request, RequestObject)) {
				OutRequests.Add(Request);
			}
		}
	}

	return true;
}

bool GameFuseUtilities::ConvertJsonToFriendsList(TArray<FGFUserData>& OutFriends, const FString& JsonString)
{
	TSharedPtr<FJsonObject> JsonObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to deserialize JSON string to JSON object"));
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* JsonArray;
	if (!JsonObject->TryGetArrayField(TEXT("friends"), JsonArray)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to get friends array from JSON"));
		return false;
	}

	OutFriends.Empty();
	for (const TSharedPtr<FJsonValue>& JsonValue : *JsonArray) {
		if (const TSharedPtr<FJsonObject> FriendObject = JsonValue->AsObject()) {
			FGFUserData Friend;
			if (ConvertJsonToUserData(Friend, FriendObject)) {
				OutFriends.Add(Friend);
			}
		}
	}

	return true;
}

bool GameFuseUtilities::ConvertJsonToSteamFriendsList(TArray<FGFUserData>& OutFriends, bool& bOutPrivate, FString& OutUnavailableReason, const FString& JsonString)
{
	TSharedPtr<FJsonObject> JsonObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to deserialize JSON string to JSON object"));
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* JsonArray;
	if (!JsonObject->TryGetArrayField(TEXT("steam_friends"), JsonArray)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to get steam_friends array from JSON"));
		return false;
	}

	OutFriends.Empty();
	for (const TSharedPtr<FJsonValue>& JsonValue : *JsonArray) {
		if (const TSharedPtr<FJsonObject> FriendObject = JsonValue->AsObject()) {
			FGFUserData Friend;
			if (ConvertJsonToUserData(Friend, FriendObject)) {
				OutFriends.Add(Friend);
			}
		}
	}

	bOutPrivate = false;
	JsonObject->TryGetBoolField(TEXT("steam_friends_private"), bOutPrivate);

	// null (or not there) when the list could be read from Steam
	OutUnavailableReason.Reset();
	JsonObject->TryGetStringField(TEXT("steam_friends_unavailable"), OutUnavailableReason);

	return true;
}

bool GameFuseUtilities::ConvertJsonToFriendRequest(FGFFriendRequest& OutRequest, const TSharedPtr<FJsonObject>& JsonObject)
{

	if (!JsonObject.IsValid()) {
		return false;
	}

	// Get the friendship ID
	JsonObject->TryGetNumberField(TEXT("friendship_id"), OutRequest.FriendshipId);

	// Get the status if present
	FString StatusStr;
	if (JsonObject->TryGetStringField(TEXT("status"), StatusStr)) {
		if (StatusStr == TEXT("accepted")) {
			OutRequest.Status = EGFInviteRequestStatus::Accepted;
		} else if (StatusStr == TEXT("declined")) {
			OutRequest.Status = EGFInviteRequestStatus::Declined;
		}

	} else {
		OutRequest.Status = EGFInviteRequestStatus::None;
	}

	// Get the request creation time
	FString CreatedAtStr;
	if (JsonObject->TryGetStringField(TEXT("created_at"), CreatedAtStr)) {
		OutRequest.RequestCreatedAt = StringToDateTime(CreatedAtStr);
	}

	// Create and populate the OtherUser data

	if (!ConvertJsonToUserData(OutRequest.OtherUser, JsonObject)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to parse OtherUser data from JSON"));
		return false;
	}

	return true;
}

bool GameFuseUtilities::ConvertJsonToMessage(FGFMessage& InMessage, const FString& JsonString)
{
	TSharedPtr<FJsonObject> JsonObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to deserialize JSON string to JSON object"));
		return false;
	}

	return ConvertJsonToMessage(InMessage, JsonObject);
}

bool GameFuseUtilities::ConvertJsonToMessage(FGFMessage& InMessage, const TSharedPtr<FJsonObject>& JsonObject)
{
	if (!JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Invalid JSON object for Message conversion"));
		return false;
	}

	JsonObject->TryGetNumberField(TEXT("id"), InMessage.Id);
	JsonObject->TryGetStringField(TEXT("text"), InMessage.Text);
	JsonObject->TryGetNumberField(TEXT("user_id"), InMessage.UserId);
	JsonObject->TryGetBoolField(TEXT("read"), InMessage.bRead);

	FString CreatedAtStr;
	if (JsonObject->TryGetStringField(TEXT("created_at"), CreatedAtStr)) {
		InMessage.CreatedAt = StringToDateTime(CreatedAtStr);
	}

	// Convert read_by array
	const TArray<TSharedPtr<FJsonValue>>* ReadByArray;
	if (JsonObject->TryGetArrayField(TEXT("read_by"), ReadByArray)) {
		InMessage.ReadBy.Empty();
		for (const auto& JsonValue : *ReadByArray) {
			if (JsonValue->Type == EJson::Number) {
				InMessage.ReadBy.Add(static_cast<int32>(JsonValue->AsNumber()));
			}
		}
	}

	return true;
}

bool GameFuseUtilities::ConvertJsonToChat(FGFChat& InChat, const FString& JsonString)
{
	TSharedPtr<FJsonObject> JsonObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to deserialize JSON string to JSON object"));
		return false;
	}

	return ConvertJsonToChat(InChat, JsonObject);
}

bool GameFuseUtilities::ConvertJsonToChat(FGFChat& InChat, const TSharedPtr<FJsonObject>& JsonObject)
{
	if (!JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Invalid JSON object for Chat conversion"));
		return false;
	}

	JsonObject->TryGetNumberField(TEXT("id"), InChat.Id);
	JsonObject->TryGetNumberField(TEXT("creator_id"), InChat.CreatorId);
	JsonObject->TryGetStringField(TEXT("creator_type"), InChat.CreatorType);

	// The group a group chat belongs to: group_id when the server sends it, else the creator of a chat made by a group
	InChat.GroupId = 0;
	if (!JsonObject->TryGetNumberField(TEXT("group_id"), InChat.GroupId) || InChat.GroupId <= 0) {
		InChat.GroupId = InChat.CreatorType.Equals(TEXT("Group"), ESearchCase::IgnoreCase) ? InChat.CreatorId : 0;
	}

	// Convert messages array
	const TArray<TSharedPtr<FJsonValue>>* MessagesArray;
	if (JsonObject->TryGetArrayField(TEXT("messages"), MessagesArray)) {
		InChat.Messages.Empty();
		for (const auto& JsonValue : *MessagesArray) {
			if (JsonValue->Type == EJson::Object) {
				FGFMessage Message;
				if (ConvertJsonToMessage(Message, JsonValue->AsObject())) {
					InChat.Messages.Add(Message);
				}
			}
		}
	}

	// Convert participants array
	const TArray<TSharedPtr<FJsonValue>>* ParticipantsArray;
	if (JsonObject->TryGetArrayField(TEXT("participants"), ParticipantsArray)) {
		InChat.Participants.Empty();
		for (const auto& JsonValue : *ParticipantsArray) {
			if (JsonValue->Type == EJson::Object) {
				FGFUserData User;
				if (ConvertJsonToUserData(User, JsonValue->AsObject())) {
					InChat.Participants.Add(User);
				}
			}
		}
	}

	return true;
}

bool GameFuseUtilities::ConvertJsonToChats(TArray<FGFChat>& OutChats, const FString& JsonString)
{
	TSharedPtr<FJsonObject> JsonObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to deserialize JSON string to JSON object"));
		return false;
	}

	// Try to get direct chats
	const TArray<TSharedPtr<FJsonValue>>* DirectChatsArray;
	if (JsonObject->TryGetArrayField(TEXT("direct_chats"), DirectChatsArray)) {
		for (const auto& JsonValue : *DirectChatsArray) {
			if (JsonValue->Type == EJson::Object) {
				FGFChat Chat;
				if (ConvertJsonToChat(Chat, JsonValue->AsObject())) {
					OutChats.Add(Chat);
				}
			}
		}
	}

	// Try to get group chats
	const TArray<TSharedPtr<FJsonValue>>* GroupChatsArray;
	if (JsonObject->TryGetArrayField(TEXT("group_chats"), GroupChatsArray)) {
		for (const auto& JsonValue : *GroupChatsArray) {
			if (JsonValue->Type == EJson::Object) {
				FGFChat Chat;
				if (ConvertJsonToChat(Chat, JsonValue->AsObject())) {
					OutChats.Add(Chat);
				}
			}
		}
	}

	return true;
}

bool GameFuseUtilities::ConvertJsonToMessages(TArray<FGFMessage>& OutMessages, const FString& JsonString)
{
	TSharedPtr<FJsonObject> JsonObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);
	if (!FJsonSerializer::Deserialize(Reader, JsonObject)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to parse messages JSON string"));
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* JsonMessages;
	if (!JsonObject->TryGetArrayField(TEXT("messages"), JsonMessages)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to get messages array from JSON"));
		return false;
	}

	OutMessages.Empty();
	for (const TSharedPtr<FJsonValue>& JsonValue : *JsonMessages) {
		const TSharedPtr<FJsonObject>& MessageObject = JsonValue->AsObject();
		if (!MessageObject.IsValid()) {
			UE_LOG(LogGameFuse, Error, TEXT("Invalid message object in JSON array"));
			continue;
		}

		FGFMessage Message;
		if (ConvertJsonToMessage(Message, MessageObject)) {
			OutMessages.Add(Message);
		}
	}

	return true;
}

#pragma endregion

#pragma region Game Rounds

bool GameFuseUtilities::ConvertJsonToGameRound(FGFGameRound& InGameRound, const FString& JsonString)
{
	if (JsonString.IsEmpty()) {
		UE_LOG(LogGameFuse, Warning, TEXT("ConvertJsonToGameRound: Empty JSON string"));
		return false;
	}

	TSharedPtr<FJsonObject> JsonObject = MakeShareable(new FJsonObject());
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Warning, TEXT("ConvertJsonToGameRound: Failed to parse JSON string: %s"), *JsonString);
		return false;
	}

	return ConvertJsonToGameRound(InGameRound, JsonObject);
}

bool GameFuseUtilities::ConvertJsonToGameRound(FGFGameRound& InGameRound, const TSharedPtr<FJsonObject>& JsonObject)
{
	if (!JsonObject->HasField(TEXT("id")) || !JsonObject->HasField(TEXT("game_user_id"))) {
		UE_LOG(LogGameFuse, Warning, TEXT("ConvertJsonToGameRound: Missing required fields"));
		return false;
	}

	JsonObject->TryGetNumberField(TEXT("id"), InGameRound.Id);
	JsonObject->TryGetNumberField(TEXT("game_user_id"), InGameRound.GameUserId);

	// Optional fields with default values
	FString StartTime;
	if (JsonObject->TryGetStringField(TEXT("start_time"), StartTime)) {
		InGameRound.StartTime = StringToDateTime(StartTime);
	}

	FString EndTime;
	if (JsonObject->TryGetStringField(TEXT("end_time"), EndTime)) {
		InGameRound.EndTime = StringToDateTime(EndTime);
	}

	JsonObject->TryGetNumberField(TEXT("score"), InGameRound.Score);
	JsonObject->TryGetNumberField(TEXT("place"), InGameRound.Place);
	JsonObject->TryGetStringField(TEXT("game_type"), InGameRound.GameType);

	// Same tolerance as leaderboard entries: an object, JSON text of one, or nothing; a round is never dropped because of it
	ConvertJsonValueToStringMap(JsonObject->TryGetField(TEXT("metadata")), InGameRound.Metadata);

	JsonObject->TryGetNumberField(TEXT("multiplayer_game_round_id"), InGameRound.MultiplayerGameRoundId);

	if (InGameRound.MultiplayerGameRoundId > 0) {
		// A list of rounds carries no rankings; only one round read on its own does
		const TArray<TSharedPtr<FJsonValue>>* RankingArray = nullptr;
		if (JsonObject->TryGetArrayField(TEXT("rankings"), RankingArray) && RankingArray && !ConvertJsonArrayToGameRoundRankings(RankingArray, InGameRound.Rankings)) {
			UE_LOG(LogGameFuse, Warning, TEXT("ConvertJsonToGameRound: Failed to convert rankings to array"));
			return false;
		}
	}

	return true;
}


bool GameFuseUtilities::ConvertJsonArrayToGameRoundRankings(const TArray<TSharedPtr<FJsonValue>>* JsonRankings,
															TArray<FGFGameRoundRanking>& OutRankings)
{
	if (!JsonRankings) {
		return true;
	}
	for (const auto& JsonRanking : *JsonRankings) {
		const TSharedPtr<FJsonObject>* RankingObj = nullptr;
		if (JsonRanking.IsValid() && JsonRanking->TryGetObject(RankingObj)) {
			FGFGameRoundRanking Ranking;

			if (!(*RankingObj)->TryGetNumberField(TEXT("place"), Ranking.Place)) {
				// null represented with -1;
				UE_LOG(LogGameFuse, Log, TEXT("null place represented with -1"));
				Ranking.Place = -1;
			}
			(*RankingObj)->TryGetNumberField(TEXT("score"), Ranking.Score);

			FString StartTimeStr, EndTimeStr;
			if ((*RankingObj)->TryGetStringField(TEXT("start_time"), StartTimeStr)) {
				Ranking.StartTime = StringToDateTime(StartTimeStr);
			}
			if ((*RankingObj)->TryGetStringField(TEXT("end_time"), EndTimeStr)) {
				Ranking.EndTime = StringToDateTime(EndTimeStr);
			}

			// Parse user data
			const TSharedPtr<FJsonObject>* UserObj;
			if ((*RankingObj)->TryGetObjectField(TEXT("user"), UserObj)) {
				ConvertJsonToUserData(Ranking.User, *UserObj);
			}

			OutRankings.Emplace(Ranking);
		} else {
			UE_LOG(LogGameFuse, Warning, TEXT("ConvertJsonArrayToGameRoundRankings: Invalid ranking object"));
			return false;
		}
	}
	return true;
}

bool GameFuseUtilities::ConvertJsonToGameRounds(TArray<FGFGameRound>& InGameRounds, const FString& JsonString)
{
	if (JsonString.IsEmpty()) {
		UE_LOG(LogGameFuse, Warning, TEXT("ConvertJsonToGameRound: Empty JSON string"));
		return false;
	}

	TSharedPtr<FJsonObject> JsonObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to deserialize game rounds JSON string to JSON object"));
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* JsonArray;
	if (!JsonObject->TryGetArrayField(TEXT("game_rounds"), JsonArray)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to get game rounds array from JSON"));
		return false;
	}

	for (const TSharedPtr<FJsonValue>& JsonValue : *JsonArray) {
		if (JsonValue->Type != EJson::Object) {
			UE_LOG(LogGameFuse, Warning, TEXT("ConvertJsonArrayToGameRounds: Invalid JSON value"));
			return false;
		}

		FGFGameRound GameRound;
		if (ConvertJsonToGameRound(GameRound, JsonValue->AsObject().ToSharedRef())) {
			InGameRounds.Emplace(GameRound);
		} else {
			UE_LOG(LogGameFuse, Warning, TEXT("ConvertJsonArrayToGameRounds: Failed to convert JSON value to GameRound"));
			return false;
		}
	}

	return true;
}

#pragma endregion

#pragma region Groups

bool GameFuseUtilities::ConvertJsonToGroupAttribute(FGFGroupAttribute& InAttribute, const TSharedPtr<FJsonObject>& JsonObject)
{
	if (!JsonObject.IsValid()) {
		return false;
	}

	JsonObject->TryGetNumberField(TEXT("id"), InAttribute.Id);
	JsonObject->TryGetStringField(TEXT("key"), InAttribute.Key);
	JsonObject->TryGetStringField(TEXT("value"), InAttribute.Value);
	JsonObject->TryGetNumberField(TEXT("creator_id"), InAttribute.CreatorId); // Server sends creator_id but it's actually the group ID
	JsonObject->TryGetBoolField(TEXT("can_edit"), InAttribute.bCanEdit);

	return true;
}

bool GameFuseUtilities::ConvertJsonArrayToGroupAttributes(TArray<FGFGroupAttribute>& InAttributes, const TArray<TSharedPtr<FJsonValue>>* JsonArray)
{
	if (!JsonArray) {
		return false;
	}

	InAttributes.Empty();
	for (const auto& JsonValue : *JsonArray) {
		if (JsonValue->Type != EJson::Object) {
			continue;
		}

		FGFGroupAttribute Attribute;
		if (ConvertJsonToGroupAttribute(Attribute, JsonValue->AsObject())) {
			InAttributes.Add(Attribute);
		}
	}

	return true;
}


bool GameFuseUtilities::ConvertJsonArrayToGroupConnections(TArray<FGFGroupConnection>& InConnections, const TArray<TSharedPtr<FJsonValue>>* JsonArray)
{
	if (!JsonArray) {
		return false;
	}

	InConnections.Empty();
	for (const auto& JsonValue : *JsonArray) {
		if (JsonValue->Type != EJson::Object) {
			continue;
		}

		FGFGroupConnection Connection;
		if (ConvertJsonToGroupConnection(Connection, JsonValue->AsObject())) {
			InConnections.Add(Connection);
		}
	}

	return true;
}

bool GameFuseUtilities::ConvertJsonToGroupAttributeResponse(TArray<FGFGroupAttribute>& OutAttributes, const FString& JsonString)
{
	TSharedPtr<FJsonObject> JsonObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to deserialize JSON string to JSON object"));
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* AttributesArray;
	if (!JsonObject->TryGetArrayField(TEXT("attributes"), AttributesArray)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to get attributes array from JSON"));
		return false;
	}

	return ConvertJsonArrayToGroupAttributes(OutAttributes, AttributesArray);
}

bool GameFuseUtilities::ConvertJsonToGroup(FGFGroup& InGroup, const TSharedPtr<FJsonObject>& JsonObject)
{
	if (!JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Invalid JSON object for Group conversion"));
		return false;
	}

	JsonObject->TryGetNumberField(TEXT("id"), InGroup.Id);
	JsonObject->TryGetStringField(TEXT("name"), InGroup.Name);
	JsonObject->TryGetStringField(TEXT("group_type"), InGroup.GroupType);
	JsonObject->TryGetNumberField(TEXT("max_group_size"), InGroup.MaxGroupSize);
	JsonObject->TryGetBoolField(TEXT("can_auto_join"), InGroup.bCanAutoJoin);
	JsonObject->TryGetBoolField(TEXT("is_invite_only"), InGroup.bIsInviteOnly);
	JsonObject->TryGetBoolField(TEXT("searchable"), InGroup.bSearchable);
	JsonObject->TryGetBoolField(TEXT("admins_only_can_create_attributes"), InGroup.bAdminsOnlyCanCreateAttributes);
	JsonObject->TryGetNumberField(TEXT("member_count"), InGroup.MemberCount);

	// Convert members array
	const TArray<TSharedPtr<FJsonValue>>* MembersArray;
	if (JsonObject->TryGetArrayField(TEXT("members"), MembersArray)) {
		InGroup.Members.Empty();
		for (const auto& JsonValue : *MembersArray) {
			if (JsonValue->Type != EJson::Object) {
				continue;
			}

			FGFUserData Member;
			if (ConvertJsonToUserData(Member, JsonValue->AsObject())) {
				InGroup.Members.Add(Member);
			}
		}
	}

	// Convert admins array
	const TArray<TSharedPtr<FJsonValue>>* AdminsArray;
	if (JsonObject->TryGetArrayField(TEXT("admins"), AdminsArray)) {
		InGroup.Admins.Empty();
		for (const auto& JsonValue : *AdminsArray) {
			if (JsonValue->Type != EJson::Object) {
				continue;
			}

			FGFUserData Admin;
			if (ConvertJsonToUserData(Admin, JsonValue->AsObject())) {
				InGroup.Admins.Add(Admin);
			}
		}
	}

	// Convert attributes array
	const TArray<TSharedPtr<FJsonValue>>* AttributesArray;
	if (JsonObject->TryGetArrayField(TEXT("attributes"), AttributesArray)) {
		ConvertJsonArrayToGroupAttributes(InGroup.Attributes, AttributesArray);
	}

	const TArray<TSharedPtr<FJsonValue>>* JoinRequestsArray;
	if (JsonObject->TryGetArrayField(TEXT("join_requests"), JoinRequestsArray)) {
		ConvertJsonArrayToGroupConnections(InGroup.JoinRequests, JoinRequestsArray);
	}

	const TArray<TSharedPtr<FJsonValue>>* InvitesArray;
	if (JsonObject->TryGetArrayField(TEXT("invites"), InvitesArray)) {
		ConvertJsonArrayToGroupConnections(InGroup.Invites, InvitesArray);
	}

	return true;
}

bool GameFuseUtilities::ConvertJsonToGroup(FGFGroup& InGroup, const FString& JsonString)
{
	TSharedPtr<FJsonObject> JsonObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to deserialize JSON string to JSON object"));
		return false;
	}

	return ConvertJsonToGroup(InGroup, JsonObject);
}

bool GameFuseUtilities::ConvertJsonToGroups(TArray<FGFGroup>& InGroups, const FString& JsonString)
{
	TSharedPtr<FJsonObject> JsonObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to deserialize JSON string to JSON object"));
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* JsonArray;
	if (!JsonObject->TryGetArrayField(TEXT("groups"), JsonArray)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to get groups array from JSON"));
		return false;
	}

	InGroups.Empty();
	for (const auto& JsonValue : *JsonArray) {
		if (JsonValue->Type != EJson::Object) {
			continue;
		}

		FGFGroup Group;
		if (ConvertJsonToGroup(Group, JsonValue->AsObject())) {
			InGroups.Add(Group);
		}
	}

	return true;
}

#pragma endregion

#pragma region Group Connections

bool GameFuseUtilities::ConvertJsonToGroupConnection(FGFGroupConnection& InConnection, const TSharedPtr<FJsonObject>& JsonObject)
{
	if (!JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Invalid JSON object for group connection"));
		return false;
	}

	JsonObject->TryGetNumberField(TEXT("id"), InConnection.Id);

	// Convert status string to enum
	FString StatusStr;
	if (JsonObject->TryGetStringField(TEXT("status"), StatusStr)) {
		if (StatusStr == TEXT("accepted")) {
			InConnection.Status = EGFInviteRequestStatus::Accepted;
		} else if (StatusStr == TEXT("declined")) {
			InConnection.Status = EGFInviteRequestStatus::Declined;
		} else if (StatusStr == TEXT("pending")) {
			InConnection.Status = EGFInviteRequestStatus::Pending;
		} else {
			InConnection.Status = EGFInviteRequestStatus::None;
		}
	} else {
		InConnection.Status = EGFInviteRequestStatus::None;
	}

	// Get the user data if present
	const TSharedPtr<FJsonObject>* UserObject;
	if (JsonObject->TryGetObjectField(TEXT("user"), UserObject)) {
		if (!ConvertJsonToUserData(InConnection.User, *UserObject)) {
			UE_LOG(LogGameFuse, Error, TEXT("Failed to parse user data in group connection"));
			return false;
		}
	}

	return true;
}

bool GameFuseUtilities::ConvertJsonToGroupConnection(FGFGroupConnection& InConnection, const FString& JsonString)
{
	TSharedPtr<FJsonObject> JsonObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to deserialize JSON string to JSON object"));
		return false;
	}

	return ConvertJsonToGroupConnection(InConnection, JsonObject);
}

#pragma endregion

#pragma region Utility Functions

TSharedPtr<FJsonObject> GameFuseUtilities::ConvertMapToJsonObject(const TMap<FString, FString>& Map)
{
	if (Map.Num() == 0) {
		return nullptr;
	}


	TSharedPtr<FJsonObject> JsonObject = MakeShareable(new FJsonObject());
	for (const auto& Pair : Map) {
		JsonObject->SetStringField(Pair.Key, Pair.Value);
	}
	return JsonObject;
}

FString GameFuseUtilities::ConvertMapToJsonStr(const TMap<FString, FString>& OurMap)
{
	const TSharedPtr<FJsonObject> JsonObject = MakeShareable(new FJsonObject);

	for (const TPair<FString, FString>& Pair : OurMap) {
		JsonObject->SetStringField(Pair.Key, Pair.Value);
	}

	FString JsonString = "";
	const TSharedRef<TJsonWriter<>> JsonWriter = TJsonWriterFactory<>::Create(&JsonString);
	FJsonSerializer::Serialize(JsonObject.ToSharedRef(), JsonWriter);

	return JsonString;
}

FString GameFuseUtilities::MakeStrRequestBody(const FString& AuthenticationToken, const FString& MapBody, const TMap<FString, FString>& OurMap)
{
	TSharedPtr<FJsonObject> JsonObject = MakeShareable(new FJsonObject());

	// Add the authentication token
	JsonObject->SetStringField(TEXT("authentication_token"), AuthenticationToken);

	// Create an array for attributes
	TArray<TSharedPtr<FJsonValue>> AttributesArray;

	// Populate the array with attributes
	for (const auto& Attribute : OurMap) {
		TSharedPtr<FJsonObject> AttrObject = MakeShareable(new FJsonObject());
		AttrObject->SetStringField(TEXT("key"), Attribute.Key);
		AttrObject->SetStringField(TEXT("value"), Attribute.Value);
		AttributesArray.Add(MakeShareable(new FJsonValueObject(AttrObject)));
	}

	// Add the attributes array to the main JSON object
	JsonObject->SetArrayField(MapBody, AttributesArray);

	FString OutputString;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutputString);
	FJsonSerializer::Serialize(JsonObject.ToSharedRef(), Writer);

	return OutputString;
}

EGFCoreAPIResponseType GameFuseUtilities::DetermineCoreAPIResponseType(const TSharedPtr<FJsonObject>& JsonObject)
{
	if (JsonObject->HasField(TEXT("id")) && JsonObject->HasField(TEXT("game_variables"))) {
		return EGFCoreAPIResponseType::SetUpGame;
	}
	if (JsonObject->HasField(TEXT("leaderboard_entries"))) {
		return EGFCoreAPIResponseType::ListLeaderboardEntries;
	}
	if (JsonObject->HasField(TEXT("store_items"))) {
		return EGFCoreAPIResponseType::ListStoreItems;
	}
	if (JsonObject->HasField(TEXT("mailer_response"))) {
		return EGFCoreAPIResponseType::ForgotPassword;
	}
	return EGFCoreAPIResponseType::None;
}

EGFUserAPIResponseType GameFuseUtilities::DetermineUserAPIResponseType(const TSharedPtr<FJsonObject>& JsonObject)
{
	if (JsonObject->HasField(TEXT("id")) && JsonObject->HasField(TEXT("username")) && JsonObject->HasField(TEXT("authentication_token"))) {
		return EGFUserAPIResponseType::Login;
	}
	if (JsonObject->HasField(TEXT("game_user_attributes"))) {
		return EGFUserAPIResponseType::Attributes;
	}
	if (JsonObject->HasField(TEXT("game_user_store_items"))) {
		return EGFUserAPIResponseType::StoreItems;
	}
	if (JsonObject->HasField(TEXT("leaderboard_entries"))) {
		return EGFUserAPIResponseType::LeaderboardEntries;
	}
	if (JsonObject->HasField(TEXT("credits"))) {
		return EGFUserAPIResponseType::Credits;
	}
	if (JsonObject->HasField(TEXT("score"))) {
		return EGFUserAPIResponseType::Score;
	}
	return EGFUserAPIResponseType::None;
}

FString GameFuseUtilities::RedactAuthToken(const FString& Text)
{
	// Finds authentication_token / authentication-token followed by : or = (a header line, a URL
	// parameter, a JSON field, also inside JSON kept as text) and shows only the first 4
	// characters of the value.
	// The same is done for the game's API token (first 4 characters shown) and for a player's
	// password, email and Steam session ticket (nothing shown). A longer name is listed before a
	// shorter one it starts with.
	struct FSecretKey
	{
		const TCHAR* Name;
		int32 Shown;
	};
	static const FSecretKey Keys[] = {
		{TEXT("authentication_token"), 4},
		{TEXT("authentication-token"), 4},
		{TEXT("game_token"), 4},
		{TEXT("password_confirmation"), 0},
		{TEXT("password"), 0},
		{TEXT("email"), 0},
		{TEXT("ticket"), 0},
	};

	FString Out;
	int32 Pos = 0;
	const int32 Len = Text.Len();
	while (Pos < Len) {
		int32 Found = INDEX_NONE;
		int32 KeyLen = 0;
		int32 Shown = 0;
		for (const FSecretKey& Key : Keys) {
			const int32 At = Text.Find(Key.Name, ESearchCase::IgnoreCase, ESearchDir::FromStart, Pos);
			if (At != INDEX_NONE && (Found == INDEX_NONE || At < Found)) {
				Found = At;
				KeyLen = FCString::Strlen(Key.Name);
				Shown = Key.Shown;
			}
		}
		if (Found == INDEX_NONE) {
			break;
		}

		// Between the name and the value: quotes, backslashes, spaces and one : or =
		int32 ValueStart = Found + KeyLen;
		bool bHasSeparator = false;
		while (ValueStart < Len) {
			const TCHAR C = Text[ValueStart];
			if (C == TEXT(':') || C == TEXT('=')) {
				bHasSeparator = true;
			} else if (C != TEXT('"') && C != TEXT('\\') && C != TEXT('\'') && C != TEXT(' ')) {
				break;
			}
			++ValueStart;
		}

		int32 ValueEnd = ValueStart;
		if (bHasSeparator) {
			while (ValueEnd < Len) {
				const TCHAR C = Text[ValueEnd];
				if (C == TEXT('"') || C == TEXT('\\') || C == TEXT('\'') || C == TEXT('&') || C == TEXT(',') || C == TEXT('}') || C == TEXT(']') || C == TEXT('#') || FChar::IsWhitespace(C)) {
					break;
				}
				++ValueEnd;
			}
		}

		Out.Append(Text.Mid(Pos, ValueStart - Pos));
		const FString TokenValue = Text.Mid(ValueStart, ValueEnd - ValueStart);
		if (TokenValue.IsEmpty() || TokenValue == TEXT("null")) {
			Out.Append(TokenValue);
		} else {
			Out.Append(TokenValue.Left(Shown));
			Out.Append(TEXT("..."));
		}
		Pos = ValueEnd;
	}
	Out.Append(Text.Mid(Pos));
	return Out;
}

FString GameFuseUtilities::SteamTicketToHex(const uint8* Ticket, const int32 Length)
{
	if (Ticket == nullptr || Length <= 0) {
		return FString();
	}

	static const TCHAR Digits[] = TEXT("0123456789abcdef");
	FString Hex;
	Hex.Reserve(Length * 2);
	for (int32 Index = 0; Index < Length; ++Index) {
		Hex.AppendChar(Digits[Ticket[Index] >> 4]);
		Hex.AppendChar(Digits[Ticket[Index] & 0x0F]);
	}
	return Hex;
}

FString GameFuseUtilities::SteamTicketToHex(const TArray<uint8>& Ticket)
{
	return SteamTicketToHex(Ticket.GetData(), Ticket.Num());
}

FString GameFuseUtilities::ExtractErrorName(const FString& ResponseBody)
{
	const FString Body = ResponseBody.TrimStartAndEnd();
	if (!Body.StartsWith(TEXT("{"))) {
		return FString();
	}

	TSharedPtr<FJsonObject> JsonObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Body);
	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		return FString();
	}

	// Only a text counts: a number under "code" is not one of the server's names
	const TSharedPtr<FJsonValue> Field = JsonObject->TryGetField(TEXT("code"));
	if (!Field.IsValid() || Field->Type != EJson::String) {
		return FString();
	}
	return Field->AsString();
}

bool GameFuseUtilities::IsSteamUser(const FGFUserData& UserData)
{
	return !UserData.SteamId.IsEmpty() || !UserData.SteamName.IsEmpty();
}

FString GameFuseUtilities::ExtractErrorMessage(const FString& ResponseBody, const int32 ResponseCode)
{
	const FString Body = ResponseBody.TrimStartAndEnd();
	const FString Fallback = FString::Printf(TEXT("The request failed (HTTP %d)"), ResponseCode);

	if (Body.IsEmpty()) {
		return Fallback;
	}

	if (Body.StartsWith(TEXT("{"))) {
		TSharedPtr<FJsonObject> JsonObject;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Body);
		if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid()) {
			for (const TCHAR* Key : {TEXT("error"), TEXT("message"), TEXT("errors")}) {
				const TSharedPtr<FJsonValue> Field = JsonObject->TryGetField(Key);
				if (!Field.IsValid() || Field->Type == EJson::Null) {
					continue;
				}
				FString Words;
				if (Field->Type == EJson::Array) {
					// A list of messages: join them
					TArray<FString> Parts;
					for (const TSharedPtr<FJsonValue>& Item : Field->AsArray()) {
						const FString Part = JsonValueToText(Item);
						if (!Part.IsEmpty()) {
							Parts.Add(Part);
						}
					}
					Words = FString::Join(Parts, TEXT(", "));
				} else {
					Words = JsonValueToText(Field);
				}
				if (!Words.IsEmpty()) {
					return Words;
				}
			}
		}
		return Body;
	}

	// A web page (for example the server's 404 page) is not a reason a player can read
	if (Body.StartsWith(TEXT("<"))) {
		return Fallback;
	}

	// Plain text, as the GameFuse API answers most errors
	return Body;
}

void GameFuseUtilities::LogRequest(FHttpRequestPtr HttpRequest)
{
	if (!HttpRequest.IsValid()) {
		return;
	}

	// The player's sign-in token is never written to the log in full
	UE_LOG(LogGameFuse, Log, TEXT("=========   URL   ========= \n %s"), *RedactAuthToken(HttpRequest->GetURL()));
	UE_LOG(LogGameFuse, Log, TEXT("METHOD == %s"), *(HttpRequest->GetVerb()));
	UE_LOG(LogGameFuse, Log, TEXT("========= HEADERS ========="))
	for (const FString& currHeader : HttpRequest->GetAllHeaders()) {
		UE_LOG(LogGameFuse, Log, TEXT("%s"), *RedactAuthToken(currHeader));
	}

	// Log the content body if it exists
	const TArray<uint8>& ContentArray = HttpRequest->GetContent();
	if (!ContentArray.IsEmpty()) {
		const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(ContentArray.GetData()), ContentArray.Num());
		const FString ContentBody = FString::ConstructFromPtrSize(Converted.Get(), Converted.Length());
		UE_LOG(LogGameFuse, Log, TEXT("========= CONTENT BODY ========="));
		UE_LOG(LogGameFuse, Log, TEXT("%s"), *RedactAuthToken(ContentBody));
	}
}

void GameFuseUtilities::LogResponse(FHttpResponsePtr HttpResponse)
{
	if (!HttpResponse.IsValid()) {
		return;
	}

	UE_LOG(LogGameFuse, Log, TEXT("======== RESPONSE ========="))
	UE_LOG(LogGameFuse, Log, TEXT("=== ResponseCode : %i ===="), HttpResponse->GetResponseCode());
	UE_LOG(LogGameFuse, Log, TEXT("%s"), *RedactAuthToken(HttpResponse->GetContentAsString()));
}

void GameFuseUtilities::LogHeaders(const TMap<FString, FString>& Headers)
{
	UE_LOG(LogGameFuse, Log, TEXT("========= HEADERS ========="))
	for (const auto& Pair : Headers) {
		UE_LOG(LogGameFuse, Log, TEXT("%s"), *RedactAuthToken(Pair.Key + TEXT(" : ") + Pair.Value));
	}
}

FString GameFuseUtilities::DateTimeToString(const FDateTime& DateTime)
{
	return DateTime.ToIso8601();
}

FDateTime GameFuseUtilities::StringToDateTime(const FString& DateTimeStr)
{
	FDateTime Result;
	FDateTime::ParseIso8601(*DateTimeStr, Result);
	return Result;
}

bool GameFuseUtilities::ConvertJsonObjectToStringMap(const TSharedPtr<FJsonObject>& JsonObject, TMap<FString, FString>& InMap, const FString& FieldKey)
{
	InMap.Empty(); // Clear existing metadata

	// if FieldKey is empty, assume the object is the map
	// aka the json object looks like {"key1": "value1", "key2": "value2"}
	if (FieldKey.IsEmpty()) {
		// assume the object is the map
		for (const auto& Pair : JsonObject->Values) {
			if (Pair.Value.IsValid()) {
				InMap.Add(FString(*Pair.Key), JsonValueToText(Pair.Value)); // (FString(*Key): the key is an FString before UE 5.8 and a UE::FSharedString from 5.8)
			}
		}
		return true;
	}


	// if field is null, return success and skip
	if (!JsonObject->HasField(FieldKey)) {
		UE_LOG(LogGameFuse, Log, TEXT("ConvertJsonObjectToStringMap: %s field is null, skipping"), *FieldKey);

		return true;
	}

	// if FieldKey is not empty, assume the object is a field in the map
	// aka the json object looks like {"field_key": {"key1": "value1", "key2": "value2"}}
	const TSharedPtr<FJsonObject>* SrcJsonObject = nullptr;
	if (JsonObject->TryGetObjectField(FieldKey, SrcJsonObject)) {
		if (!SrcJsonObject->IsValid()) {
			UE_LOG(LogGameFuse, Warning, TEXT("ConvertJsonObjectToStringMap: Invalid object value for field: %s"), *FieldKey);
			return false;
		}

		if ((*SrcJsonObject)->Values.Num() == 0) {
			UE_LOG(LogGameFuse, Warning, TEXT("ConvertJsonObjectToStringMap: object was empty: %s"), *FieldKey);
			return true;
		}

		for (const auto& Pair : (*SrcJsonObject)->Values) {
			if (!Pair.Value.IsValid()) {
				UE_LOG(LogGameFuse, Warning, TEXT("ConvertJsonObjectToStringMap: Invalid object value for key: %s"), *Pair.Key);
				continue;
			}

			InMap.Add(FString(*Pair.Key), JsonValueToText(Pair.Value));
		}
		return true;
	}
	return true;
}

bool GameFuseUtilities::ConvertJsonToStoreItems(TArray<FGFStoreItem>& InStoreItems, const FString& JsonString)
{
	TSharedPtr<FJsonObject> JsonObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to parse store items JSON response"));
		return false;
	}

	// Parse store items array
	const TArray<TSharedPtr<FJsonValue>>* StoreItemsArray;
	if (!JsonObject->TryGetArrayField(TEXT("game_user_store_items"), StoreItemsArray)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to find game_user_store_items array in response"));
		return false;
	}

	// Convert each store item
	for (const auto& ItemValue : *StoreItemsArray) {
		FGFStoreItem StoreItem;
		if (ConvertJsonToStoreItem(StoreItem, ItemValue)) {
			InStoreItems.Add(StoreItem);
		}
	}

	return true;
}

bool GameFuseUtilities::ConvertJsonToAttributes(FGFAttributeList& InAttributes, const FString& JsonString)
{
	TSharedPtr<FJsonObject> JsonObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to parse attributes JSON response"));
		return false;
	}


	// Parse attributes object
	const TArray<TSharedPtr<FJsonValue>>* AttributesValues;
	if (!JsonObject->TryGetArrayField(TEXT("game_user_attributes"), AttributesValues)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to find game_user_attributes object in response"));
		return false;
	}

	// Convert attributes to map
	return ConvertJsonArrayToAttributes(InAttributes, AttributesValues);
}

bool GameFuseUtilities::ConvertJsonArrayToAttributes(FGFAttributeList& InAttributes, const TArray<TSharedPtr<FJsonValue>>* Array)
{
	for (const auto& JsonValue : *Array) {
		if (JsonValue->Type != EJson::Object) {
			UE_LOG(LogGameFuse, Error, TEXT("Invalid JSON value in attributes array"));
			return false;
		}

		const TSharedPtr<FJsonObject>& JsonObject = JsonValue->AsObject();
		FString Key, Value;
		if (!JsonObject->HasField(TEXT("key")) || !JsonObject->HasField(TEXT("value"))) {
			UE_LOG(LogGameFuse, Error, TEXT("Missing key or value field in attribute object"));
			return false;
		}

		JsonObject->TryGetStringField(TEXT("key"), Key);
		JsonObject->TryGetStringField(TEXT("value"), Value);
		InAttributes.Attributes.Add(Key, Value);
	}


	return true;
}

bool GameFuseUtilities::ConvertJsonToGameVariables(TMap<FString, FString>& OutVariables, const TSharedPtr<FJsonObject>& JsonObject)
{
	OutVariables.Empty();

	if (!JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Invalid JSON object for game variables"));
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* GameVariablesArray = nullptr;
	if (!JsonObject->TryGetArrayField(TEXT("game_variables"), GameVariablesArray)) {
		UE_LOG(LogGameFuse, Warning, TEXT("No game_variables field found in JSON"));
		return false;
	}

	for (const TSharedPtr<FJsonValue>& JsonValue : *GameVariablesArray) {
		const TSharedPtr<FJsonObject> VariableObject = JsonValue->AsObject();
		if (!VariableObject.IsValid()) {
			continue;
		}

		FString Key = "";
		FString Value = "";

		if (VariableObject->TryGetStringField(TEXT("key"), Key) && VariableObject->TryGetStringField(TEXT("value"), Value)) {
			OutVariables.Add(Key, Value);
		}
	}

	UE_LOG(LogGameFuse, Log, TEXT("Parsed %d game variables"), OutVariables.Num());
	return true;
}

bool GameFuseUtilities::ConvertJsonToGameVariables(TMap<FString, FString>& OutVariables, const FString& JsonString)
{
	OutVariables.Empty();

	if (JsonString.IsEmpty()) {
		UE_LOG(LogGameFuse, Error, TEXT("Empty JSON string for game variables"));
		return false;
	}

	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);
	TSharedPtr<FJsonObject> JsonObject;

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to parse JSON string for game variables"));
		return false;
	}

	return ConvertJsonToGameVariables(OutVariables, JsonObject);
}

bool GameFuseUtilities::ConvertJsonToGroupAttributes(TArray<FGFGroupAttribute>& OutAttributes, const FString& JsonString)
{
	TSharedPtr<FJsonObject> JsonObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);
	if (!FJsonSerializer::Deserialize(Reader, JsonObject)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to parse JSON for group attributes: %s"), *JsonString);
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* AttributesArray;
	if (!JsonObject->TryGetArrayField(TEXT("attributes"), AttributesArray)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to find 'attributes' array in JSON: %s"), *JsonString);
		return false;
	}

	OutAttributes.Empty();
	for (const TSharedPtr<FJsonValue>& JsonValue : *AttributesArray) {
		if (JsonValue->Type != EJson::Object) {
			UE_LOG(LogGameFuse, Warning, TEXT("Skipping non-object attribute in JSON array"));
			continue;
		}

		FGFGroupAttribute Attribute;
		if (ConvertJsonToGroupAttribute(Attribute, JsonValue->AsObject())) {
			OutAttributes.Add(Attribute);
		}
	}

	return true;
}

bool GameFuseUtilities::ConvertJsonToFriendRequest(FGFFriendRequest& OutRequest, const FString& JsonString)
{
	TSharedPtr<FJsonObject> JsonObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);
	if (!FJsonSerializer::Deserialize(Reader, JsonObject)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to parse JSON for friend request: %s"), *JsonString);
		return false;
	}

	return ConvertJsonToFriendRequest(OutRequest, JsonObject);
}

bool GameFuseUtilities::ConvertJsonToServerTime(FString& OutServerTime, const FString& JsonString)
{
	OutServerTime.Empty();

	if (JsonString.IsEmpty()) {
		UE_LOG(LogGameFuse, Error, TEXT("Empty JSON string for server time"));
		return false;
	}

	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);
	TSharedPtr<FJsonObject> JsonObject;

	if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to parse JSON string for server time"));
		return false;
	}

	if (!JsonObject->TryGetStringField(TEXT("server_time"), OutServerTime)) {
		UE_LOG(LogGameFuse, Warning, TEXT("No server_time field found in JSON"));
		return false;
	}

	UE_LOG(LogGameFuse, Log, TEXT("Parsed server time: %s"), *OutServerTime);
	return true;
}

#pragma endregion