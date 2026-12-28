/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#pragma once

#include "CoreMinimal.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Interfaces/IHttpRequest.h"
#include "Library/GameFuseEnumLibrary.h"
#include "Library/GameFuseStructLibrary.h"

class GAMEFUSE_API GameFuseUtilities
{
public:

	static void ConvertJsonToMap(TMap<FString, FString>& InMap, const FString& JsonString);


#pragma region Struct => JSON Conversion
	/**
	 * Converts a GameRound into a JSON object
	 * @param GameRound The GameRound to convert
	 * @param JsonObject The JSON object to store the data
	 * @return true if successful
	 */
	static bool ConvertGameRoundToJson(const FGFGameRound& GameRound, const TSharedPtr<FJsonObject>& JsonObject);

	/**
	 * Converts a Group into a JSON object
	 * @param Group The Group to convert
	 * @param JsonObject The JSON object to store the data
	 * @return true if successful
	 */
	static bool ConvertGroupToJson(const FGFGroup& Group, const TSharedPtr<FJsonObject>& JsonObject);

	/**
	 * Converts a Message into a JSON object
	 * @param Message The Message to convert
	 * @param JsonObject The JSON object to store the data
	 * @return true if successful
	 */
	static bool ConvertMessageToJson(const FGFMessage& Message, const TSharedPtr<FJsonObject>& JsonObject);

	/**
	 * Converts a Chat into a JSON object
	 * @param Chat The Chat to convert
	 * @param JsonObject The JSON object to store the data
	 * @return true if successful
	 */
	static bool ConvertChatToJson(const FGFChat& Chat, const TSharedPtr<FJsonObject>& JsonObject);

#pragma endregion
#pragma region JSON => Struct Conversion
	static bool ConvertJsonToGameData(FGFGameData& InGameData, const FString& JsonString);
	/**
	 * Converts a JSON object into GameData
	 * @param InGameData GameData struct to store converted data
	 * @param JsonObject The JSON object to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToGameData(FGFGameData& InGameData, const TSharedPtr<FJsonObject>& JsonObject);

	/**
	 * Converts a JSON string into UserData
	 * @param InUserData UserData struct to store converted data
	 * @param JsonString The JSON string to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToUserData(FGFUserData& InUserData, const FString& JsonString);

	/**
	 * Converts a JSON object into UserData
	 * @param InUserData UserData struct to store converted data
	 * @param JsonObject The JSON object to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToUserData(FGFUserData& InUserData, const TSharedPtr<FJsonObject>& JsonObject);

	/**
	 * Converts a JSON value into a StoreItem
	 * @param InStoreItem StoreItem struct to store converted data
	 * @param JsonValue The JSON value to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToStoreItem(FGFStoreItem& InStoreItem, const TSharedPtr<FJsonValue>& JsonValue);

	static bool ConvertJsonStringToStringMap(const FString& String, TMap<FString, FString>& Map);

	/**
	 * A JSON value as text: text as it is, whole numbers without a decimal point (13069), other
	 * numbers without trailing zeros (1.5), booleans as true / false, null as empty text, objects
	 * and lists as compact JSON text.
	 */
	static FString JsonValueToText(const TSharedPtr<FJsonValue>& Value);

	/**
	 * Fills a text map from extra data ("metadata") in any form a library saved it: a JSON object,
	 * the JSON text of one, or that text wrapped as text again (unwrapped up to 3 times). Every
	 * value becomes text (see JsonValueToText).
	 * @param Value The JSON value of the field; may be null or missing (invalid pointer)
	 * @param OutMap Emptied first; stays empty when there is no readable object
	 * @return true when an object was found
	 */
	static bool ConvertJsonValueToStringMap(const TSharedPtr<FJsonValue>& Value, TMap<FString, FString>& OutMap);
	/**
	 * Converts a JSON value into a LeaderboardEntry
	 * @param InLeaderboardItem LeaderboardEntry struct to store converted data
	 * @param JsonValue The JSON value to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToLeaderboardEntry(FGFLeaderboardEntry& InLeaderboardItem, const TSharedPtr<FJsonValue>& JsonValue);

	static bool ConvertJsonToLeaderboardEntries(TArray<FGFLeaderboardEntry>& InLeaderboardArray, const FString& JsonString);
	/**
	 * Converts a JSON value into list of LeaderboardEntries
	 * @param InLeaderboardItem LeaderboardEntry struct to store converted data
	 * @param JsonValue The JSON value to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToLeaderboardEntries(TArray<FGFLeaderboardEntry>& InLeaderboardArray, const TSharedPtr<FJsonObject>& JsonObject);

	/**
	 * Converts a LeaderboardEntry into a JSON object
	 * @param LeaderboardItem The LeaderboardEntry to convert
	 * @param JsonObject The JSON object to store the data
	 * @return true if successful
	 */
	static bool ConvertLeaderboardItemToJson(const FGFLeaderboardEntry& LeaderboardItem, TSharedPtr<FJsonObject>& JsonObject);

	/**
	 * Converts a JSON object into a single friend request
	 * @param OutRequest FriendRequest struct to store converted data
	 * @param JsonObject The JSON object to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToFriendRequest(FGFFriendRequest& OutRequest, const TSharedPtr<FJsonObject>& JsonObject);

	/**
	 * Converts a JSON string into a Message
	 * @param InMessage Message struct to store converted data
	 * @param JsonString The JSON string to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToMessage(FGFMessage& InMessage, const FString& JsonString);

	/**
	 * Converts a JSON object into a Message
	 * @param InMessage Message struct to store converted data
	 * @param JsonObject The JSON object to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToMessage(FGFMessage& InMessage, const TSharedPtr<FJsonObject>& JsonObject);

	/**
	 * Converts a JSON string into a Chat
	 * @param InChat Chat struct to store converted data
	 * @param JsonString The JSON string to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToChat(FGFChat& InChat, const FString& JsonString);

	/**
	 * Converts a JSON object into a Chat
	 * @param InChat Chat struct to store converted data
	 * @param JsonObject The JSON object to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToChat(FGFChat& InChat, const TSharedPtr<FJsonObject>& JsonObject);

	/**
	 * Converts a JSON string into an array of Chats
	 * @param OutChats Array to store the converted chats
	 * @param JsonString The JSON string to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToChats(TArray<FGFChat>& OutChats, const FString& JsonString);

	/**
	 * Converts a JSON string into an array of Messages
	 * @param OutMessages Array to store the converted messages
	 * @param JsonString The JSON string to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToMessages(TArray<FGFMessage>& OutMessages, const FString& JsonString);

#pragma endregion

#pragma region Game Rounds

	/**
	 * Converts a JSON string into a GameRound
	 * @param InGameRound GameRound struct to store converted data
	 * @param JsonString The JSON string to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToGameRound(FGFGameRound& InGameRound, const FString& JsonString);

	/**
	 * Converts a JSON object into a GameRound
	 * @param InGameRound GameRound struct to store converted data
	 * @param JsonObject The JSON object to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToGameRound(FGFGameRound& InGameRound, const TSharedPtr<FJsonObject>& JsonObject);


	/**
	 * Converts a JSON array into an array of GameRounds
	 * @param GameRounds Array to store converted data
	 * @param JsonString The JSON string to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToGameRounds(TArray<FGFGameRound>& GameRounds, const FString& JsonString);


	/**
	 * Converts a JSON array into an array of GameRoundRankings
	 * @param JsonRankings The JSON array to convert
	 * @param OutRankings Array to store converted data
	 * @return true if successful
	 */
	static bool ConvertJsonArrayToGameRoundRankings(const TArray<TSharedPtr<FJsonValue>>* JsonRankings, TArray<FGFGameRoundRanking>& OutRankings);


#pragma endregion

#pragma region Friends
	/**
	 * @brief Converts a JSON string to a friend request
	 * @param OutRequest The output friend request
	 * @param JsonString The JSON string to convert
	 * @return True if the conversion was successful
	 */
	static bool ConvertJsonToFriendRequest(FGFFriendRequest& OutRequest, const FString& JsonString);
	/**
	 * Converts a JSON array into a list of friend requests
	 * @param OutRequests Array to store the converted friend requests
	 * @param JsonString The JSON string to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToFriendRequests(TArray<FGFFriendRequest>& OutRequests, const FString& JsonString);

	/**
	 * Converts one named list of friend requests ("incoming_friend_requests" or
	 * "outgoing_friend_requests") out of an answer that may hold both, as GET /friendships does.
	 * An empty FieldName takes whichever list is there (incoming first).
	 */
	static bool ConvertJsonToFriendRequests(TArray<FGFFriendRequest>& OutRequests, const FString& JsonString, const FString& FieldName);

	/**
	 * Converts a JSON array into a list of friends
	 * @param OutFriends Array to store the converted friends list
	 * @param JsonString The JSON string to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToFriendsList(TArray<FGFUserData>& OutFriends, const FString& JsonString);

	/**
	 * Converts the answer of GET /steam_friends into a list of players
	 * @param OutFriends Array to store the player's Steam friends who also play this game
	 * @param bOutPrivate Set to true when the player's Steam friends list is private (the list is then empty)
	 * @param OutUnavailableReason The answer's "steam_friends_unavailable": empty when Steam friends could be read,
	 *        else why the list is empty ("not_steam_player": the player has no Steam account linked;
	 *        "steam_not_set_up": the game has no Steam App ID and Web API key on the dashboard)
	 * @param JsonString The JSON string to convert
	 * @return true if successful. The out values are only changed when it is.
	 */
	static bool ConvertJsonToSteamFriendsList(TArray<FGFUserData>& OutFriends, bool& bOutPrivate, FString& OutUnavailableReason, const FString& JsonString);

#pragma endregion

#pragma region Groups

	/**
	 * Converts a JSON object into a GroupAttribute
	 * @param InAttribute GroupAttribute struct to store converted data
	 * @param JsonObject The JSON object to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToGroupAttribute(FGFGroupAttribute& InAttribute, const TSharedPtr<FJsonObject>& JsonObject);

	/**
	 * Converts a JSON object into a GroupConnection
	 * @param InConnection GroupConnection struct to store converted data
	 * @param JsonObject The JSON object to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToGroupConnection(FGFGroupConnection& InConnection, const TSharedPtr<FJsonObject>& JsonObject);

	/**
	 * Converts a JSON string into a GroupConnection
	 * @param InConnection GroupConnection struct to store converted data
	 * @param JsonString The JSON string to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToGroupConnection(FGFGroupConnection& InConnection, const FString& JsonString);

	/**
	 * Converts a JSON array to an Array of GroupConnections
	 * @param InConnections Array to store converted data
	 * @param JsonArray Json Values to Parse
	 * @return true if successful
	 */
	static bool ConvertJsonArrayToGroupConnections(TArray<FGFGroupConnection>& InConnections, const TArray<TSharedPtr<FJsonValue>>* JsonArray);

	/**
	 * Converts a JSON array into an array of GroupAttributes
	 * @param InAttributes Array to store converted data
	 * @param JsonArray The JSON array to convert
	 * @return true if successful
	 */
	static bool ConvertJsonArrayToGroupAttributes(TArray<FGFGroupAttribute>& InAttributes, const TArray<TSharedPtr<FJsonValue>>* JsonArray);

	/**
	 * Converts a JSON object into a Group
	 * @param InGroup Group struct to store converted data
	 * @param JsonObject The JSON object to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToGroup(FGFGroup& InGroup, const TSharedPtr<FJsonObject>& JsonObject);

	/**
	 * Converts a JSON string into a Group
	 * @param InGroup Group struct to store converted data
	 * @param JsonString The JSON string to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToGroup(FGFGroup& InGroup, const FString& JsonString);

	/**
	 * @brief Converts a JSON string to an array of groups
	 * @param InGroups The output array of groups
	 * @param JsonString The JSON string to convert
	 * @return True if the conversion was successful
	 */
	static bool ConvertJsonToGroups(TArray<FGFGroup>& InGroups, const FString& JsonString);

	/**
	 * @brief Converts a JSON string to a group attributes array
	 * @param OutAttributes The output array of group attributes
	 * @param JsonString The JSON string to convert
	 * @return True if the conversion was successful
	 */
	static bool ConvertJsonToGroupAttributes(TArray<FGFGroupAttribute>& OutAttributes, const FString& JsonString);

	/**
	 * Converts a JSON string into a GroupAttributeResponse
	 * @param OutAttributes Array to store the converted group attributes
	 * @param JsonString The JSON string to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToGroupAttributeResponse(TArray<FGFGroupAttribute>& OutAttributes, const FString& JsonString);

#pragma endregion

#pragma region Utility Functions

	/**
	 * Converts a map to a JSON string
	 * @param OurMap The map to convert
	 * @return The JSON string
	 */
	static FString ConvertMapToJsonStr(const TMap<FString, FString>& OurMap);

	/**
	 * Creates a request body string with authentication and map data
	 * @param AuthenticationToken The authentication token
	 * @param MapBody The map body key
	 * @param OurMap The map data
	 * @return The request body string
	 */
	static FString MakeStrRequestBody(const FString& AuthenticationToken, const FString& MapBody, const TMap<FString, FString>& OurMap);

	/**
	 * Determines the type of core API response from a JSON object
	 * @param JsonObject The JSON object to analyze
	 * @return The response type
	 */
	static EGFCoreAPIResponseType DetermineCoreAPIResponseType(const TSharedPtr<FJsonObject>& JsonObject);

	/**
	 * Determines the type of user API response from a JSON object
	 * @param JsonObject The JSON object to analyze
	 * @return The response type
	 */
	static EGFUserAPIResponseType DetermineUserAPIResponseType(const TSharedPtr<FJsonObject>& JsonObject);

	/**
	 * Hides the player's sign-in token in text that is about to be logged: wherever
	 * authentication_token or authentication-token is followed by a value (a header line, a URL
	 * parameter, a JSON field), only the first 4 characters of the value are kept, then "...".
	 * The plugin passes everything it logs about requests and responses through this.
	 */
	static FString RedactAuthToken(const FString& Text);

	/**
	 * Turns the bytes of a Steam session ticket into the hex text that SignInWithSteam and LinkSteam take
	 * (two characters for each byte, for example bytes 0x14 0x00 0xAB give "1400ab").
	 * With the Steamworks SDK: SteamTicketToHex(Response->m_rgubTicket, Response->m_cubTicket)
	 * inside the GetTicketForWebApiResponse_t callback. Send the ticket straight away, and cancel it
	 * (SteamUser()->CancelAuthTicket) when GameFuse has answered.
	 * @param Ticket The first byte of the ticket
	 * @param Length How many bytes the ticket has
	 * @return The hex text; empty when Ticket is null or Length is 0 or less
	 */
	static FString SteamTicketToHex(const uint8* Ticket, int32 Length);

	/** The same for a ticket kept in an array of bytes. */
	static FString SteamTicketToHex(const TArray<uint8>& Ticket);

	/**
	 * The reason for a failed request in plain words: the server's text as it is, or the value of
	 * "error" / "message" / "errors" when the server answered JSON. A web page or an empty answer
	 * gives "The request failed (HTTP <code>)".
	 */
	static FString ExtractErrorMessage(const FString& ResponseBody, int32 ResponseCode);

	/**
	 * The server's fixed name for a failure: the text of "code" when the server answered a JSON
	 * object such as {"error": "Steam refused the ticket", "code": "steam_ticket_refused"}.
	 * Empty when the answer is not a JSON object or has no "code" text.
	 */
	static FString ExtractErrorName(const FString& ResponseBody);

	/**
	 * Whether this player has a Steam account on their GameFuse player: true when SteamId or
	 * SteamName is not empty. (SteamId is only filled for the signed-in player and for Steam
	 * friends; other players carry SteamName.)
	 */
	static bool IsSteamUser(const FGFUserData& UserData);

	/**
	 * Logs HTTP request details
	 * @param HttpRequest The request to log
	 */
	static void LogRequest(FHttpRequestPtr HttpRequest);

	/**
	 * Logs HTTP response details
	 * @param HttpResponse The response to log
	 */
	static void LogResponse(FHttpResponsePtr HttpResponse);

	/**
	 * Logs HTTP headers
	 * @param Headers The headers to log
	 */
	static void LogHeaders(const TMap<FString, FString>& Headers);

	/**
	 * Convert FDateTime to ISO8601 string format
	 * @param DateTime The datetime to convert
	 * @return The ISO8601 formatted string
	 */
	static FString DateTimeToString(const FDateTime& DateTime);

	/**
	 * Convert ISO8601 string to FDateTime
	 * @param DateTimeStr The string to convert
	 * @return The parsed FDateTime
	 */
	static FDateTime StringToDateTime(const FString& DateTimeStr);

	/**
	 * Convert a map to a JSON object
	 * @param Map The map to convert
	 * @return The JSON object
	 */
	static TSharedPtr<FJsonObject> ConvertMapToJsonObject(const TMap<FString, FString>& Map);

	/**
	 * Converts a json object into a TMap<FString, FString>
	 * @param JsonObject Json Data
	 * @param InMap Map to store converted data
	 * @param FieldKey optional, if the data is nested in a field
	 * @return true if successful, or FieldKey is a null field (no data to convert)
	 */
	static bool ConvertJsonObjectToStringMap(const TSharedPtr<FJsonObject>& JsonObject, TMap<FString, FString>& InMap, const FString& FieldKey = "");

	/**
	 * Converts a JSON string into list of store items
	 * @param InStoreItems Array to store the converted store items
	 * @param JsonString The JSON string to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToStoreItems(TArray<FGFStoreItem>& InStoreItems, const FString& JsonString);


	/**
	 * Converts a JSON string into attributes
	 * @param InAttributes AttributeList struct to store converted data
	 * @param JsonString The JSON string to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToAttributes(FGFAttributeList& InAttributes, const FString& JsonString);

	static bool ConvertJsonArrayToAttributes(FGFAttributeList& InAttributes, const TArray<TSharedPtr<FJsonValue>>* Array);

	/**
	 * Parses game variables from a JSON object and adds them to the provided map
	 * @param OutVariables The map to store the parsed variables
	 * @param JsonObject The JSON object containing the game variables
	 * @return True if parsing was successful, false otherwise
	 */
	static bool ConvertJsonToGameVariables(TMap<FString, FString>& OutVariables, const TSharedPtr<FJsonObject>& JsonObject);

	/**
	 * Parses game variables from a JSON string and adds them to the provided map
	 * @param OutVariables The map to store the parsed variables
	 * @param JsonString The JSON string containing the game variables
	 * @return True if parsing was successful, false otherwise
	 */
	static bool ConvertJsonToGameVariables(TMap<FString, FString>& OutVariables, const FString& JsonString);

	/**
	 * Converts a JSON string into ServerTime
	 * @param OutServerTime String to store the converted server time
	 * @param JsonString The JSON string to convert
	 * @return true if successful
	 */
	static bool ConvertJsonToServerTime(FString& OutServerTime, const FString& JsonString);

#pragma endregion
};