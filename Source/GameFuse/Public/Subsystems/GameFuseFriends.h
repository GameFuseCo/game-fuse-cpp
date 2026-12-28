/**
 *  Copyright (c) 2026 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Library/GameFuseStructLibrary.h"
#include "API/FriendsAPIHandler.h"

#include "GameFuseFriends.generated.h"

// Single-cast delegates for user callbacks
DECLARE_DELEGATE_OneParam(FGFFriendRequestCallback, const FGFFriendRequest&);
DECLARE_DELEGATE_OneParam(FGFFriendRequestsCallback, const TArray<FGFFriendRequest>&);
DECLARE_DELEGATE_OneParam(FGFFriendsCallback, const TArray<FGFUserData>&);
DECLARE_DELEGATE_OneParam(FGFFriendActionCallback, bool);
/**
 * Whether the fetch worked, the player's Steam friends who also play this game, and whether their
 * Steam friends list is private (the list is then empty). bSuccess is false when the request
 * failed, when its answer could not be read and when nobody is signed in.
 */
DECLARE_DELEGATE_ThreeParams(FGFSteamFriendsCallback, bool /*bSuccess*/, const TArray<FGFUserData>& /*SteamFriends*/, bool /*bPrivate*/);

// Blueprint callback is now using the standard FBP_GFApiCallback

UCLASS()
class GAMEFUSE_API UGameFuseFriends : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	//> Blueprint Callable Functions
	/**
	 * Sends a friend request to a user by username (Blueprint version)
	 * @param Username The username to send the request to
	 * @param Callback Blueprint callback executed when the request completes
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Send Friend Request", Category = "GameFuse|Friends")
	void BP_SendFriendRequest(const FString& Username, const FBP_GFApiCallback& Callback);

	/**
	 * Accepts a friend request (Blueprint version)
	 * @param FriendshipId The ID of the friendship request to accept
	 * @param Callback Blueprint callback executed when the request completes
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Accept Friend Request", Category = "GameFuse|Friends")
	void BP_AcceptFriendRequest(int32 FriendshipId, const FBP_GFApiCallback& Callback);

	/**
	 * Declines a friend request (Blueprint version)
	 * @param FriendshipId The ID of the friendship request to decline
	 * @param Callback Blueprint callback executed when the request completes
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Decline Friend Request", Category = "GameFuse|Friends")
	void BP_DeclineFriendRequest(int32 FriendshipId, const FBP_GFApiCallback& Callback);

	/**
	 * Cancels a sent friend request (Blueprint version)
	 * @param FriendshipId The ID of the friendship request to cancel
	 * @param Callback Blueprint callback executed when the request completes
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Cancel Friend Request", Category = "GameFuse|Friends")
	void BP_CancelFriendRequest(int32 FriendshipId, const FBP_GFApiCallback& Callback);

	/**
	 * Removes a user from friends list (Blueprint version)
	 * @param UserId The ID of the user to unfriend
	 * @param Callback Blueprint callback executed when the request completes
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Unfriend Player", Category = "GameFuse|Friends")
	void BP_UnfriendPlayer(int32 UserId, const FBP_GFApiCallback& Callback);

	/**
	 * Retrieves the list of friends, outgoing, and incoming friendship requests for the current user (Blueprint version).
	 * When the callback runs, Get Friends List, Get Outgoing Requests and Get Incoming Requests hold all three lists.
	 * @param Callback Blueprint callback executed when the request completes
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Fetch Friendship Data", Category = "GameFuse|Friends")
	void BP_FetchFriendshipData(const FBP_GFApiCallback& Callback);

	/**
	 * Fetches a list of all your friends (Blueprint version)
	 * @param Callback Blueprint callback executed when the request completes
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Fetch My Friends List", Category = "GameFuse|Friends")
	void BP_FetchMyFriendsList(const FBP_GFApiCallback& Callback);

	/**
	 * Fetches a list of all friends for a specific user (Blueprint version)
	 * @param UserId The ID of the user to fetch friends for
	 * @param Callback Blueprint callback executed when the request completes
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Fetch User Friends List", Category = "GameFuse|Friends")
	void BP_FetchUserFriendsList(int32 UserId, const FBP_GFApiCallback& Callback);

	/**
	 * Fetches the player's Steam friends who also play this game (Blueprint version).
	 * When the callback runs with Success, Get Steam Friends List holds the list, Is Steam Friends
	 * List Private tells whether the player's Steam friends list is private (the list is then empty)
	 * and Get Steam Friends Unavailable Reason tells why the list is empty when the player has no
	 * Steam account ("not_steam_player") or the game has no Steam settings ("steam_not_set_up").
	 * The callback always runs: with Success false when the request fails and when nobody is signed
	 * in (Get Last Error then says why).
	 * The last answer is kept for 60 seconds: a call in that time runs the callback at once with
	 * the kept answer and sends nothing. A call while a fetch is under way waits for that fetch.
	 * @param Callback Blueprint callback executed when the request completes
	 * @param bForce True to ask the server even when the kept answer is younger than 60 seconds
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Fetch Steam Friends", Category = "GameFuse|Friends")
	void BP_FetchSteamFriends(const FBP_GFApiCallback& Callback, bool bForce = false);

	/**
	 * Fetches outgoing friend requests for the current user (Blueprint version)
	 * @param Callback Blueprint callback executed when the request completes
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Fetch Outgoing Friend Requests", Category = "GameFuse|Friends")
	void BP_FetchOutgoingFriendRequests(const FBP_GFApiCallback& Callback);

	/**
	 * Fetches incoming friend requests for the current user (Blueprint version)
	 * @param Callback Blueprint callback executed when the request completes
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Fetch Incoming Friend Requests", Category = "GameFuse|Friends")
	void BP_FetchIncomingFriendRequests(const FBP_GFApiCallback& Callback);

	// C++ callable functions with typed callbacks
	/**
	 * Sends a friend request to a user by username
	 * @param Username The username to send the request to
	 * @param TypedCallback Callback executed when the request completes
	 * @return Request ID for tracking
	 */
	FGuid SendFriendRequest(const FString& Username, FGFFriendRequestCallback TypedCallback);
	
	/**
	 * Accepts a friend request
	 * @param FriendshipId The ID of the friendship request to accept
	 * @param TypedCallback Callback executed when the request completes
	 * @return Request ID for tracking
	 */
	FGuid AcceptFriendRequest(const int32 FriendshipId, FGFFriendActionCallback TypedCallback);
	
	/**
	 * Declines a friend request
	 * @param FriendshipId The ID of the friendship request to decline
	 * @param TypedCallback Callback executed when the request completes
	 * @return Request ID for tracking
	 */
	FGuid DeclineFriendRequest(const int32 FriendshipId, FGFFriendActionCallback TypedCallback);
	
	/**
	 * Cancels a sent friend request
	 * @param FriendshipId The ID of the friendship request to cancel
	 * @param TypedCallback Callback executed when the request completes
	 * @return Request ID for tracking
	 */
	FGuid CancelFriendRequest(const int32 FriendshipId, FGFFriendActionCallback TypedCallback);
	
	/**
	 * Removes a user from friends list
	 * @param UserId The ID of the user to unfriend
	 * @param TypedCallback Callback executed when the request completes
	 * @return Request ID for tracking
	 */
	FGuid UnfriendPlayer(const int32 UserId, FGFFriendActionCallback TypedCallback);

	/**
	 * Retrieves the friends, the outgoing requests and the incoming requests of the current user in one call.
	 * The callback gets the friends; when it runs, GetFriendsList(), GetOutgoingRequests() and
	 * GetIncomingRequests() hold all three lists.
	 */
	FGuid FetchFriendshipData(FGFFriendsCallback TypedCallback);
	
	/** Fetch a list of all your friends */
	FGuid FetchMyFriendsList(FGFFriendsCallback TypedCallback);
	
	/** Fetch a list of all friends for a specific user */
	FGuid FetchUserFriendsList(int32 UserId, FGFFriendsCallback TypedCallback);

	/**
	 * Fetches the player's Steam friends who also play this game (at most 200).
	 *
	 * The callback always runs, with (bSuccess, SteamFriends, bPrivate):
	 * - bSuccess false: the request failed, its answer could not be read, or nobody is signed in.
	 *   GetLastError(), GetLastErrorCode() and GetLastErrorName() say why. The list is empty.
	 * - bSuccess true: SteamFriends is the list. It is empty when the player's Steam friends list is
	 *   private (bPrivate is true), and when Steam friends are not there for this player:
	 *   GetSteamFriendsUnavailableReason() is then "not_steam_player" (no Steam account linked) or
	 *   "steam_not_set_up" (the game has no Steam settings on the dashboard).
	 * After a success GetSteamFriendsList(), IsSteamFriendsListPrivate() and
	 * GetSteamFriendsUnavailableReason() hold the same.
	 *
	 * The last answer is kept for 60 seconds: a call in that time runs the callback at once, before
	 * this function returns, with the kept answer, and sends nothing. A call while a fetch is under
	 * way sends nothing either: its callback runs when that fetch is answered. The kept answer is
	 * dropped on sign in, on LogOut and when a Steam account is linked. (The server allows 12 fetches
	 * a minute for each player and itself keeps Steam's answer for 5 minutes.)
	 *
	 * @param TypedCallback Callback executed when the request completes
	 * @param bForce True to ask the server even when the kept answer is younger than 60 seconds
	 * @return Request ID for tracking; the ID of the fetch under way when one is; not valid when
	 *         nothing was sent (kept answer used, or nobody signed in)
	 */
	FGuid FetchSteamFriends(FGFSteamFriendsCallback TypedCallback, bool bForce = false);

	/**
	 * Drops the kept Steam friends answer, so the next FetchSteamFriends asks the server.
	 * The answer of a fetch that is under way is then not kept, and its callbacks get bSuccess false.
	 * The plugin calls this on sign in, on LogOut and when a Steam account is linked.
	 */
	void ClearSteamFriendsCache();
	
	/**
	 * Fetches outgoing friend requests for the current user
	 * @param TypedCallback Callback executed when the request completes
	 * @return Request ID for tracking
	 */
	FGuid FetchOutgoingFriendRequests(FGFFriendRequestsCallback TypedCallback);
	
	/**
	 * Fetches incoming friend requests for the current user
	 * @param TypedCallback Callback executed when the request completes
	 * @return Request ID for tracking
	 */
	FGuid FetchIncomingFriendRequests(FGFFriendRequestsCallback TypedCallback);

	/**
	 * Gets the cached list of friends
	 * @return The last fetched friends list
	 */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|Friends")
	const TArray<FGFUserData>& GetFriendsList() const
	{
		return FriendsList;
	}

	/**
	 * Gets the cached list of Steam friends who also play this game
	 * @return The last fetched Steam friends list
	 */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|Friends")
	const TArray<FGFUserData>& GetSteamFriendsList() const
	{
		return SteamFriendsList;
	}

	/**
	 * Whether the player's Steam friends list was private at the last Fetch Steam Friends
	 * (Steam then gives no friends, so the list is empty)
	 */
	UFUNCTION(BlueprintPure, Category = "GameFuse|Friends")
	bool IsSteamFriendsListPrivate() const
	{
		return bSteamFriendsListPrivate;
	}

	/**
	 * Why the last fetched Steam friends list is empty though the fetch worked: the server's
	 * "steam_friends_unavailable". Empty when Steam friends could be read; "not_steam_player" when
	 * the player has no Steam account on their GameFuse player (sign in with Steam or link one);
	 * "steam_not_set_up" when the game has no Steam App ID and Web API key on the dashboard.
	 */
	UFUNCTION(BlueprintPure, Category = "GameFuse|Friends")
	FString GetSteamFriendsUnavailableReason() const
	{
		return SteamFriendsUnavailableReason;
	}

	/**
	 * Gets the cached list of outgoing friend requests
	 * @return Last fetched list of outgoing friend requests
	 */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|Friends")
	const TArray<FGFFriendRequest>& GetOutgoingRequests() const
	{
		return OutgoingRequests;
	}

	/**
	 * Gets the cached list of incoming friend requests
	 * @return Last fetched list of incoming friend requests
	 */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|Friends")
	const TArray<FGFFriendRequest>& GetIncomingRequests() const
	{
		return IncomingRequests;
	}

	/**
	 * Why the last friends request failed, in plain words (the server's text, for example
	 * "Invalid email or password"). Empty when the last request worked. Cleared when a new
	 * friends request starts; set before that request's callback runs.
	 */
	UFUNCTION(BlueprintPure, Category = "GameFuse|Friends")
	FString GetLastError() const
	{
		return RequestHandler ? RequestHandler->GetLastError() : FString();
	}

	/** The HTTP code of the last failed friends request (422, 404...). 0 when it worked or the server gave no answer. */
	UFUNCTION(BlueprintPure, Category = "GameFuse|Friends")
	int32 GetLastErrorCode() const
	{
		return RequestHandler ? RequestHandler->GetLastErrorCode() : 0;
	}

	/**
	 * The server's fixed name for the last failed request, for example "steam_ticket_refused": the
	 * "code" of a JSON error answer. Compare against this in code; the words of GetLastError() are
	 * for showing. Empty when the last request worked or the server's answer had no "code".
	 */
	UFUNCTION(BlueprintPure, Category = "GameFuse|Friends")
	FString GetLastErrorName() const
	{
		return RequestHandler ? RequestHandler->GetLastErrorName() : FString();
	}

	/**
	 * Gets the request handler for direct API access
	 * @return Pointer to the friends API handler
	 */
	TObjectPtr<UFriendsAPIHandler> GetRequestHandler() const
	{
		return RequestHandler;
	}

private:

	UPROPERTY()
	TObjectPtr<UFriendsAPIHandler> RequestHandler;

	// Cached friendship data
	TArray<FGFUserData> FriendsList;
	TArray<FGFFriendRequest> OutgoingRequests;
	TArray<FGFFriendRequest> IncomingRequests;
	TArray<FGFUserData> SteamFriendsList;
	bool bSteamFriendsListPrivate = false;
	FString SteamFriendsUnavailableReason;

	// The Steam friends answer is kept for SteamFriendsCacheSeconds
	static constexpr double SteamFriendsCacheSeconds = 60.0;
	/** True while SteamFriendsList holds a server answer that may be given again without asking */
	bool bSteamFriendsCached = false;
	/** FPlatformTime::Seconds() when that answer came */
	double SteamFriendsCachedAt = 0.0;
	/** The player that answer is for */
	int32 SteamFriendsCachedUserId = 0;
	/** The server's answer as it came, for the Blueprint callback of a call served from the kept answer */
	FGFAPIResponse SteamFriendsCachedResponse;
	/** The fetch under way; not valid when there is none */
	FGuid SteamFriendsRequestInFlight;
	/** Goes up when the kept answer is dropped: an answer to a fetch sent before that is not kept */
	int32 SteamFriendsGeneration = 0;

	// Internal response handlers
	/**
	 * Handles responses for friendship data operations
	 * @param Response The API response to process
	 */
	void HandleFriendshipDataResponse(FGFAPIResponse Response);
	
	/**
	 * Handles responses for friends list operations
	 * @param Response The API response to process
	 */
	void HandleFriendsListResponse(FGFAPIResponse Response);
	
	/**
	 * Handles responses for specific user friends list operations
	 * @param Response The API response to process
	 */
	void HandleUserFriendsListResponse(FGFAPIResponse Response);
	
	/**
	 * Handles responses for the Steam friends list
	 * @param Response The API response to process
	 * @param Generation SteamFriendsGeneration when the request was sent
	 * @param UserId The player the request was sent for
	 */
	void HandleSteamFriendsResponse(FGFAPIResponse Response, int32 Generation, int32 UserId);

	/** Starts or joins a Steam friends fetch for both the C++ and the Blueprint call */
	FGuid FetchSteamFriendsInternal(const FGFSteamFriendsCallback& TypedCallback, const FBP_GFApiCallback& BlueprintCallback, bool bForce);

	/**
	 * Handles responses for outgoing friend requests
	 * @param Response The API response to process
	 */
	void HandleOutgoingRequestsResponse(FGFAPIResponse Response);
	
	/**
	 * Handles responses for incoming friend requests
	 * @param Response The API response to process
	 */
	void HandleIncomingRequestsResponse(FGFAPIResponse Response);
	
	/**
	 * Handles responses for friend request operations
	 * @param Response The API response to process
	 */
	void HandleFriendRequestResponse(FGFAPIResponse Response);
	
	/**
	 * Handles responses for friend action operations
	 * @param Response The API response to process
	 */
	void HandleFriendActionResponse(FGFAPIResponse Response);

	// User callbacks storage
	TMap<FGuid, FGFFriendRequestCallback> FriendRequestCallbacks;
	TMap<FGuid, FGFFriendRequestsCallback> FriendRequestsCallbacks;
	TMap<FGuid, FGFFriendsCallback> FriendsCallbacks;
	TMap<FGuid, FGFFriendActionCallback> FriendActionCallbacks;
	// A Steam friends fetch may have more than one caller waiting for it
	TMap<FGuid, TArray<FGFSteamFriendsCallback>> SteamFriendsCallbacks;
	TMap<FGuid, TArray<FBP_GFApiCallback>> SteamFriendsBlueprintCallbacks;

	/** Map to store blueprint callbacks by request ID */
	TMap<FGuid, FBP_GFApiCallback> BlueprintCallbacks;

	/**
	 * @brief Stores the blueprint callback in the BlueprintCallbacks map
	 * @param RequestId The request ID to associate with the callback
	 * @param Callback The blueprint callback to store
	 */
	void StoreBlueprintCallback(const FGuid& RequestId, const FBP_GFApiCallback& Callback);

	/**
	 * @brief Executes the blueprint callback associated with the given request ID
	 * @param Response The API response to pass to the callback
	 */
	void ExecuteBlueprintCallback(const FGFAPIResponse& Response);
};