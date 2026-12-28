/**
 *  Copyright (c) 2026 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#pragma once

#include "CoreMinimal.h"
#include "API/APIRequestHandler.h"
#include "UserAPIHandler.generated.h"

/**
 * API Handler for GameFuse User functionality
 */
UCLASS()
class GAMEFUSE_API UUserAPIHandler : public UAPIRequestHandler
{
	GENERATED_BODY()

public:

	FGuid SignUp(const FString& Email, const FString& Password, const FString& PasswordConfirmation, const FString& Username, const int InGameId, const FString& InToken, const FGFApiCallback& Callback);
	FGuid SignIn(const FString& Email, const FString& Password, const int InGameId, const FString& InToken, const FGFApiCallback& Callback);

	/** Sign in with Steam. Ticket is the Steam session ticket as hex text; an empty Identity leaves the server's own ("gamefuse") */
	FGuid SignInWithSteam(const FString& Ticket, const FString& Identity, const int InGameId, const FString& InToken, const FGFApiCallback& Callback);

	/** Link the Steam account of the ticket to the signed-in player (POST /users/steam/link) */
	FGuid LinkSteam(const FString& Ticket, const FString& Identity, const FGFUserData& UserData, const FGFApiCallback& Callback);
	FGuid FetchUser(int32 UserId, const FGFApiCallback& InternalCallback);

	//> User Requests
	FGuid AddCredits(const int32 Credits, const FGFUserData& UserData, const FGFApiCallback& Callback);
	FGuid SetCredits(const int32 Credits, const FGFUserData& UserData, const FGFApiCallback& Callback);
	FGuid AddScore(const int32 Score, const FGFUserData& UserData, const FGFApiCallback& Callback);
	FGuid SetScore(const int32 Score, const FGFUserData& UserData, const FGFApiCallback& Callback);
	FGuid SetAttribute(const FString& Key, const FString& Value, const FGFUserData& UserData, const FGFApiCallback& Callback);
	FGuid SetAttributes(const TMap<FString, FString>& Attributes, const FGFUserData& UserData, const FGFApiCallback& Callback);
	FGuid RemoveAttribute(const FString& Key, const FGFUserData& UserData, const FGFApiCallback& Callback);
	FGuid RemoveAttributes(const TArray<FString>& AttributeKeys, const FGFUserData& UserData, const FGFApiCallback& Callback);
	FGuid PurchaseStoreItem(const int32 StoreItemId, const FGFUserData& UserData, const FGFApiCallback& Callback);
	FGuid RemoveStoreItem(const int32 StoreItemId, const FGFUserData& UserData, const FGFApiCallback& Callback);
	FGuid AddLeaderboardEntry(const FString& LeaderboardName, const int32 Score, const TMap<FString, FString>& Metadata, const FGFUserData& UserData, const FGFApiCallback& Callback);

	/** Extra data as a JSON object, so numbers and booleans are saved as numbers and booleans (null or empty = no extra data) */
	FGuid AddLeaderboardEntry(const FString& LeaderboardName, const int32 Score, const TSharedPtr<FJsonObject>& Metadata, const FGFUserData& UserData, const FGFApiCallback& Callback);

	/**
	 * No Metadata version of AddLeaderboardEntry
	 */
	FGuid AddLeaderboardEntry(const FGFLeaderboardEntry& LeaderboardEntry, const FGFUserData& UserData, const FGFApiCallback& Callback);
	FGuid ClearLeaderboardEntry(const FString& LeaderboardName, const FGFUserData& UserData, const FGFApiCallback& Callback);

	//> Action Requests
	FGuid FetchLeaderboardEntries(const int32 Limit, bool bOnePerUser, const FGFUserData& UserData, const FGFApiCallback& Callback);
	FGuid FetchAttributes(const FGFUserData& UserData, const FGFApiCallback& Callback);
	FGuid FetchPurchasedStoreItems(const FGFUserData& UserData, const FGFApiCallback& Callback);

	//> Helper Functions
	// TFunction<void(FHttpRequestPtr, const FHttpResponsePtr&, bool)> HandleResponseReceived(const FGFApiCallback& Callback);
};