/**
 *  Copyright (c) 2026 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "Subsystems/GameFuseFriends.h"
#include "Library/GameFuseLog.h"
#include "Subsystems/GameFuseUser.h"
#include "Library/GameFuseUtilities.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

void UGameFuseFriends::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	RequestHandler = NewObject<UFriendsAPIHandler>();
}

void UGameFuseFriends::Deinitialize()
{
	Super::Deinitialize();
}

void UGameFuseFriends::StoreBlueprintCallback(const FGuid& RequestId, const FBP_GFApiCallback& Callback)
{
	if (Callback.IsBound()) {
		BlueprintCallbacks.Add(RequestId, Callback);
	}
}

void UGameFuseFriends::ExecuteBlueprintCallback(const FGFAPIResponse& Response)
{
	if (BlueprintCallbacks.Contains(Response.RequestId)) {
		BlueprintCallbacks[Response.RequestId].ExecuteIfBound(Response);
		BlueprintCallbacks.Remove(Response.RequestId);
	}
}

FGuid UGameFuseFriends::SendFriendRequest(const FString& Username, FGFFriendRequestCallback TypedCallback)
{
	UGameFuseUser* GameFuseUser = GetGameInstance()->GetSubsystem<UGameFuseUser>();
	if (!GameFuseUser || !GameFuseUser->IsSignedIn()) {
		UE_LOG(LogGameFuse, Error, TEXT("User must be signed in to send friend request"));
		return FGuid();
	}

	FGFApiCallback InternalCallback;
	InternalCallback.AddLambda([this](const FGFAPIResponse& Response) {
		HandleFriendRequestResponse(Response);
	});

	FGuid RequestId = RequestHandler->SendFriendRequest(Username, GameFuseUser->GetCurrentUserData(), InternalCallback);
	if (TypedCallback.IsBound()) {
		FriendRequestCallbacks.Add(RequestId, TypedCallback);
	}
	return RequestId;
}

FGuid UGameFuseFriends::AcceptFriendRequest(const int32 FriendshipId, FGFFriendActionCallback TypedCallback)
{
	UGameFuseUser* GameFuseUser = GetGameInstance()->GetSubsystem<UGameFuseUser>();
	if (!GameFuseUser || !GameFuseUser->IsSignedIn()) {
		UE_LOG(LogGameFuse, Error, TEXT("User must be signed in to accept friend request"));
		return FGuid();
	}

	FGFApiCallback InternalCallback;
	InternalCallback.AddLambda([this](const FGFAPIResponse& Response) {
		HandleFriendActionResponse(Response);
	});

	FGuid RequestId = RequestHandler->RespondToFriendRequest(FriendshipId, EGFInviteRequestStatus::Accepted, GameFuseUser->GetCurrentUserData(), InternalCallback);
	if (TypedCallback.IsBound()) {
		FriendActionCallbacks.Add(RequestId, TypedCallback);
	}
	return RequestId;
}

FGuid UGameFuseFriends::DeclineFriendRequest(const int32 FriendshipId, FGFFriendActionCallback TypedCallback)
{
	UGameFuseUser* GameFuseUser = GetGameInstance()->GetSubsystem<UGameFuseUser>();
	if (!GameFuseUser || !GameFuseUser->IsSignedIn()) {
		UE_LOG(LogGameFuse, Error, TEXT("User must be signed in to decline friend request"));
		return FGuid();
	}

	FGFApiCallback InternalCallback;
	InternalCallback.AddLambda([this](const FGFAPIResponse& Response) {
		HandleFriendActionResponse(Response);
	});

	FGuid RequestId = RequestHandler->RespondToFriendRequest(FriendshipId, EGFInviteRequestStatus::Declined, GameFuseUser->GetCurrentUserData(), InternalCallback);
	if (TypedCallback.IsBound()) {
		FriendActionCallbacks.Add(RequestId, TypedCallback);
	}
	return RequestId;
}

FGuid UGameFuseFriends::CancelFriendRequest(const int32 FriendshipId, FGFFriendActionCallback TypedCallback)
{
	UGameFuseUser* GameFuseUser = GetGameInstance()->GetSubsystem<UGameFuseUser>();
	if (!GameFuseUser || !GameFuseUser->IsSignedIn()) {
		UE_LOG(LogGameFuse, Error, TEXT("User must be signed in to cancel friend request"));
		return FGuid();
	}

	FGFApiCallback InternalCallback;
	InternalCallback.AddLambda([this](const FGFAPIResponse& Response) {
		HandleFriendActionResponse(Response);
	});

	FGuid RequestId = RequestHandler->CancelFriendRequest(FriendshipId, GameFuseUser->GetCurrentUserData(), InternalCallback);
	if (TypedCallback.IsBound()) {
		FriendActionCallbacks.Add(RequestId, TypedCallback);
	}
	return RequestId;
}

FGuid UGameFuseFriends::UnfriendPlayer(const int32 UserId, FGFFriendActionCallback TypedCallback)
{
	UGameFuseUser* GameFuseUser = GetGameInstance()->GetSubsystem<UGameFuseUser>();
	if (!GameFuseUser || !GameFuseUser->IsSignedIn()) {
		UE_LOG(LogGameFuse, Error, TEXT("User must be signed in to unfriend player"));
		return FGuid();
	}

	FGFApiCallback InternalCallback;
	InternalCallback.AddLambda([this](const FGFAPIResponse& Response) {
		HandleFriendActionResponse(Response);
	});

	FGuid RequestId = RequestHandler->UnfriendPlayer(UserId, GameFuseUser->GetCurrentUserData(), InternalCallback);
	if (TypedCallback.IsBound()) {
		FriendActionCallbacks.Add(RequestId, TypedCallback);
	}
	return RequestId;
}

FGuid UGameFuseFriends::FetchFriendshipData(FGFFriendsCallback TypedCallback)
{
	UGameFuseUser* GameFuseUser = GetGameInstance()->GetSubsystem<UGameFuseUser>();
	if (!GameFuseUser || !GameFuseUser->IsSignedIn()) {
		UE_LOG(LogGameFuse, Error, TEXT("User must be signed in to fetch friendship data"));
		return FGuid();
	}

	FGFApiCallback InternalCallback;
	InternalCallback.AddLambda([this](const FGFAPIResponse& Response) {
		HandleFriendshipDataResponse(Response);
	});

	FGuid RequestId = RequestHandler->GetFriendshipData(GameFuseUser->GetCurrentUserData(), InternalCallback);
	if (TypedCallback.IsBound()) {
		FriendsCallbacks.Add(RequestId, TypedCallback);
	}
	return RequestId;
}

FGuid UGameFuseFriends::FetchMyFriendsList(FGFFriendsCallback TypedCallback)
{
	UGameFuseUser* GameFuseUser = GetGameInstance()->GetSubsystem<UGameFuseUser>();
	if (!GameFuseUser || !GameFuseUser->IsSignedIn()) {
		UE_LOG(LogGameFuse, Error, TEXT("User must be signed in to fetch friends list"));
		return FGuid();
	}

	FGFApiCallback InternalCallback;
	InternalCallback.AddLambda([this](const FGFAPIResponse& Response) {
		HandleFriendsListResponse(Response);
	});

	FGuid RequestId = RequestHandler->GetMyFriendsList(GameFuseUser->GetCurrentUserData(), InternalCallback);
	if (TypedCallback.IsBound()) {
		FriendsCallbacks.Add(RequestId, TypedCallback);
	}
	return RequestId;
}

FGuid UGameFuseFriends::FetchUserFriendsList(const int32 UserId, FGFFriendsCallback TypedCallback)
{
	UGameFuseUser* GameFuseUser = GetGameInstance()->GetSubsystem<UGameFuseUser>();
	if (!GameFuseUser || !GameFuseUser->IsSignedIn())
	{
		UE_LOG(LogGameFuse, Error, TEXT("User must be signed in to fetch another user's friends list"));
		return FGuid();
	}

	FGFApiCallback InternalCallback;
	InternalCallback.AddLambda([this](const FGFAPIResponse& Response)
	{
		HandleUserFriendsListResponse(Response);
	});

	FGuid RequestId = RequestHandler->GetUserFriendsList(UserId, GameFuseUser->GetCurrentUserData(), InternalCallback);
	if (TypedCallback.IsBound())
	{
		FriendsCallbacks.Add(RequestId, TypedCallback);
	}
	return RequestId;
}

FGuid UGameFuseFriends::FetchSteamFriends(FGFSteamFriendsCallback TypedCallback, const bool bForce)
{
	return FetchSteamFriendsInternal(TypedCallback, FBP_GFApiCallback(), bForce);
}

FGuid UGameFuseFriends::FetchSteamFriendsInternal(const FGFSteamFriendsCallback& TypedCallback, const FBP_GFApiCallback& BlueprintCallback, const bool bForce)
{
	UGameFuseUser* GameFuseUser = GetGameInstance()->GetSubsystem<UGameFuseUser>();
	if (!GameFuseUser || !GameFuseUser->IsSignedIn()) {
		// Nothing is sent, but the caller is still told: a UI must not wait forever
		const FString Reason = TEXT("User must be signed in to fetch Steam friends");
		UE_LOG(LogGameFuse, Error, TEXT("%s"), *Reason);
		RequestHandler->SetLastError(Reason);
		TypedCallback.ExecuteIfBound(false, TArray<FGFUserData>(), false);
		BlueprintCallback.ExecuteIfBound(FGFAPIResponse(false, Reason));
		return FGuid();
	}

	const int32 UserId = GameFuseUser->GetCurrentUserData().Id;

	// A fetch is under way: wait for its answer instead of sending a second one
	if (SteamFriendsRequestInFlight.IsValid() && RequestHandler->IsRequestActive(SteamFriendsRequestInFlight)) {
		if (TypedCallback.IsBound()) {
			SteamFriendsCallbacks.FindOrAdd(SteamFriendsRequestInFlight).Add(TypedCallback);
		}
		if (BlueprintCallback.IsBound()) {
			SteamFriendsBlueprintCallbacks.FindOrAdd(SteamFriendsRequestInFlight).Add(BlueprintCallback);
		}
		return SteamFriendsRequestInFlight;
	}

	// The kept answer is young enough
	if (!bForce && bSteamFriendsCached && SteamFriendsCachedUserId == UserId
		&& FPlatformTime::Seconds() - SteamFriendsCachedAt < SteamFriendsCacheSeconds) {
		RequestHandler->ClearLastError();
		// Copies: a callback may start a fetch that changes the kept values
		const TArray<FGFUserData> Friends = SteamFriendsList;
		const bool bPrivate = bSteamFriendsListPrivate;
		const FGFAPIResponse Response = SteamFriendsCachedResponse;
		TypedCallback.ExecuteIfBound(true, Friends, bPrivate);
		BlueprintCallback.ExecuteIfBound(Response);
		return FGuid();
	}

	const int32 Generation = SteamFriendsGeneration;
	FGFApiCallback InternalCallback;
	InternalCallback.AddLambda([this, Generation, UserId](const FGFAPIResponse& Response) {
		HandleSteamFriendsResponse(Response, Generation, UserId);
	});

	const FGuid RequestId = RequestHandler->GetSteamFriends(GameFuseUser->GetCurrentUserData(), InternalCallback);
	if (!RequestId.IsValid()) {
		const FString Reason = TEXT("The Steam friends request could not be sent");
		RequestHandler->SetLastError(Reason);
		TypedCallback.ExecuteIfBound(false, TArray<FGFUserData>(), false);
		BlueprintCallback.ExecuteIfBound(FGFAPIResponse(false, Reason));
		return RequestId;
	}

	SteamFriendsRequestInFlight = RequestId;
	if (TypedCallback.IsBound()) {
		SteamFriendsCallbacks.FindOrAdd(RequestId).Add(TypedCallback);
	}
	if (BlueprintCallback.IsBound()) {
		SteamFriendsBlueprintCallbacks.FindOrAdd(RequestId).Add(BlueprintCallback);
	}
	return RequestId;
}

void UGameFuseFriends::ClearSteamFriendsCache()
{
	bSteamFriendsCached = false;
	SteamFriendsCachedAt = 0.0;
	SteamFriendsCachedUserId = 0;
	SteamFriendsCachedResponse = FGFAPIResponse();
	SteamFriendsList.Empty();
	bSteamFriendsListPrivate = false;
	SteamFriendsUnavailableReason.Reset();
	// The answer of a fetch under way is for the player before this: it is not kept,
	// and the next call sends a new request
	SteamFriendsRequestInFlight.Invalidate();
	++SteamFriendsGeneration;
}

FGuid UGameFuseFriends::FetchOutgoingFriendRequests(FGFFriendRequestsCallback TypedCallback)
{
	UGameFuseUser* GameFuseUser = GetGameInstance()->GetSubsystem<UGameFuseUser>();
	if (!GameFuseUser || !GameFuseUser->IsSignedIn()) {
		UE_LOG(LogGameFuse, Error, TEXT("User must be signed in to fetch outgoing friend requests"));
		return FGuid();
	}

	FGFApiCallback InternalCallback;
	InternalCallback.AddLambda([this](const FGFAPIResponse& Response) {
		HandleOutgoingRequestsResponse(Response);
	});

	FGuid RequestId = RequestHandler->GetOutgoingFriendRequests(GameFuseUser->GetCurrentUserData(), InternalCallback);
	if (TypedCallback.IsBound()) {
		FriendRequestsCallbacks.Add(RequestId, TypedCallback);
	}
	return RequestId;
}

FGuid UGameFuseFriends::FetchIncomingFriendRequests(FGFFriendRequestsCallback TypedCallback)
{
	UGameFuseUser* GameFuseUser = GetGameInstance()->GetSubsystem<UGameFuseUser>();
	if (!GameFuseUser || !GameFuseUser->IsSignedIn()) {
		UE_LOG(LogGameFuse, Error, TEXT("User must be signed in to fetch incoming friend requests"));
		return FGuid();
	}

	FGFApiCallback InternalCallback;
	InternalCallback.AddLambda([this](const FGFAPIResponse& Response) {
		HandleIncomingRequestsResponse(Response);
	});
	FGuid RequestId = RequestHandler->GetIncomingFriendRequests(GameFuseUser->GetCurrentUserData(), InternalCallback);

	if (TypedCallback.IsBound()) {
		FriendRequestsCallbacks.Add(RequestId, TypedCallback);
	}

	return RequestId;
}

void UGameFuseFriends::HandleFriendshipDataResponse(FGFAPIResponse Response)
{
	if (!Response.bSuccess) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to handle friendship data response: %s"), *Response.ResponseStr);
		if (FriendsCallbacks.Contains(Response.RequestId)) {
			FriendsCallbacks[Response.RequestId].ExecuteIfBound(TArray<FGFUserData>());
			FriendsCallbacks.Remove(Response.RequestId);
		}
		// Execute the blueprint callback after handling the error
		ExecuteBlueprintCallback(Response);
		return;
	}

	// Parse friends list
	if (!GameFuseUtilities::ConvertJsonToFriendsList(FriendsList, Response.ResponseStr)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to parse friends list from friendship data"));
		if (FriendsCallbacks.Contains(Response.RequestId)) {
			FriendsCallbacks[Response.RequestId].ExecuteIfBound(TArray<FGFUserData>());
			FriendsCallbacks.Remove(Response.RequestId);
		}
		// Execute the blueprint callback after handling the error
		ExecuteBlueprintCallback(Response);
		return;
	}

	// The same answer holds both lists of requests: fill each from its own list
	if (!GameFuseUtilities::ConvertJsonToFriendRequests(OutgoingRequests, Response.ResponseStr, TEXT("outgoing_friend_requests"))) {
		OutgoingRequests.Empty();
		UE_LOG(LogGameFuse, Warning, TEXT("Failed to parse outgoing requests from friendship data"));
	}

	if (!GameFuseUtilities::ConvertJsonToFriendRequests(IncomingRequests, Response.ResponseStr, TEXT("incoming_friend_requests"))) {
		IncomingRequests.Empty();
		UE_LOG(LogGameFuse, Warning, TEXT("Failed to parse incoming requests from friendship data"));
	}

	if (FriendsCallbacks.Contains(Response.RequestId)) {
		FriendsCallbacks[Response.RequestId].ExecuteIfBound(FriendsList);
		FriendsCallbacks.Remove(Response.RequestId);
	}

	// Execute the blueprint callback after all processing is done
	ExecuteBlueprintCallback(Response);
}

void UGameFuseFriends::HandleFriendsListResponse(FGFAPIResponse Response)
{
	if (!Response.bSuccess) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to handle friends list response: %s"), *Response.ResponseStr);
		if (FriendsCallbacks.Contains(Response.RequestId)) {
			FriendsCallbacks[Response.RequestId].ExecuteIfBound(TArray<FGFUserData>());
			FriendsCallbacks.Remove(Response.RequestId);
		}
		// Execute the blueprint callback after handling the error
		ExecuteBlueprintCallback(Response);
		return;
	}

	if (!GameFuseUtilities::ConvertJsonToFriendsList(FriendsList, Response.ResponseStr)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to parse friends list"));
		if (FriendsCallbacks.Contains(Response.RequestId)) {
			FriendsCallbacks[Response.RequestId].ExecuteIfBound(TArray<FGFUserData>());
			FriendsCallbacks.Remove(Response.RequestId);
		}
		// Execute the blueprint callback after handling the error
		ExecuteBlueprintCallback(Response);
		return;
	}

	if (FriendsCallbacks.Contains(Response.RequestId)) {
		FriendsCallbacks[Response.RequestId].ExecuteIfBound(FriendsList);
		FriendsCallbacks.Remove(Response.RequestId);
	}

	// Execute the blueprint callback after all processing is done
	ExecuteBlueprintCallback(Response);
}

void UGameFuseFriends::HandleSteamFriendsResponse(FGFAPIResponse Response, const int32 Generation, const int32 UserId)
{
	// Everyone who waits for this fetch. Taken out first: a callback may start a new fetch.
	TArray<FGFSteamFriendsCallback> TypedCallbacks;
	SteamFriendsCallbacks.RemoveAndCopyValue(Response.RequestId, TypedCallbacks);
	TArray<FBP_GFApiCallback> BlueprintWaiting;
	SteamFriendsBlueprintCallbacks.RemoveAndCopyValue(Response.RequestId, BlueprintWaiting);
	if (SteamFriendsRequestInFlight == Response.RequestId) {
		SteamFriendsRequestInFlight.Invalidate();
	}

	bool bSuccess = Response.bSuccess;
	TArray<FGFUserData> Friends;
	bool bPrivate = false;

	if (!bSuccess) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to handle Steam friends response: %s"), *Response.ResponseStr);
	} else if (Generation != SteamFriendsGeneration) {
		// The player signed out or in while the fetch was under way: this is not their list
		bSuccess = false;
		Response.bSuccess = false;
		RequestHandler->SetLastError(TEXT("The signed-in player changed while Steam friends were fetched"), Response.ResponseCode);
		UE_LOG(LogGameFuse, Warning, TEXT("Steam friends answer dropped: the signed-in player changed"));
	} else {
		FString UnavailableReason;
		if (GameFuseUtilities::ConvertJsonToSteamFriendsList(Friends, bPrivate, UnavailableReason, Response.ResponseStr)) {
			SteamFriendsList = Friends;
			bSteamFriendsListPrivate = bPrivate;
			SteamFriendsUnavailableReason = UnavailableReason;
			bSteamFriendsCached = true;
			SteamFriendsCachedAt = FPlatformTime::Seconds();
			SteamFriendsCachedUserId = UserId;
			SteamFriendsCachedResponse = Response;
		} else {
			bSuccess = false;
			Response.bSuccess = false;
			Friends.Empty();
			bPrivate = false;
			RequestHandler->SetLastError(TEXT("The server's answer could not be read as a Steam friends list"), Response.ResponseCode);
			UE_LOG(LogGameFuse, Error, TEXT("Failed to parse Steam friends list"));
		}
	}

	for (const FGFSteamFriendsCallback& Callback : TypedCallbacks) {
		Callback.ExecuteIfBound(bSuccess, Friends, bPrivate);
	}
	for (const FBP_GFApiCallback& Callback : BlueprintWaiting) {
		Callback.ExecuteIfBound(Response);
	}
}

void UGameFuseFriends::HandleOutgoingRequestsResponse(FGFAPIResponse Response)
{
	if (!Response.bSuccess) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to handle outgoing requests response: %s"), *Response.ResponseStr);
		if (FriendRequestsCallbacks.Contains(Response.RequestId)) {
			FriendRequestsCallbacks[Response.RequestId].ExecuteIfBound(TArray<FGFFriendRequest>());
			FriendRequestsCallbacks.Remove(Response.RequestId);
		}
		// Execute the blueprint callback after handling the error
		ExecuteBlueprintCallback(Response);
		return;
	}

	if (!GameFuseUtilities::ConvertJsonToFriendRequests(OutgoingRequests, Response.ResponseStr)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to parse outgoing requests"));
		if (FriendRequestsCallbacks.Contains(Response.RequestId)) {
			FriendRequestsCallbacks[Response.RequestId].ExecuteIfBound(TArray<FGFFriendRequest>());
			FriendRequestsCallbacks.Remove(Response.RequestId);
		}
		// Execute the blueprint callback after handling the error
		ExecuteBlueprintCallback(Response);
		return;
	}

	if (FriendRequestsCallbacks.Contains(Response.RequestId)) {
		FriendRequestsCallbacks[Response.RequestId].ExecuteIfBound(OutgoingRequests);
		FriendRequestsCallbacks.Remove(Response.RequestId);
	}

	// Execute the blueprint callback after all processing is done
	ExecuteBlueprintCallback(Response);
}

void UGameFuseFriends::HandleIncomingRequestsResponse(FGFAPIResponse Response)
{
	if (!Response.bSuccess) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to handle incoming requests response: %s"), *Response.ResponseStr);
		if (FriendRequestsCallbacks.Contains(Response.RequestId)) {
			FriendRequestsCallbacks[Response.RequestId].ExecuteIfBound(TArray<FGFFriendRequest>());
			FriendRequestsCallbacks.Remove(Response.RequestId);
		}
		// Execute the blueprint callback after handling the error
		ExecuteBlueprintCallback(Response);
		return;
	}

	if (!GameFuseUtilities::ConvertJsonToFriendRequests(IncomingRequests, Response.ResponseStr)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to parse incoming requests"));
		if (FriendRequestsCallbacks.Contains(Response.RequestId)) {
			FriendRequestsCallbacks[Response.RequestId].ExecuteIfBound(TArray<FGFFriendRequest>());
			FriendRequestsCallbacks.Remove(Response.RequestId);
		}
		// Execute the blueprint callback after handling the error
		ExecuteBlueprintCallback(Response);
		return;
	}

	if (FriendRequestsCallbacks.Contains(Response.RequestId)) {
		FriendRequestsCallbacks[Response.RequestId].ExecuteIfBound(IncomingRequests);
		FriendRequestsCallbacks.Remove(Response.RequestId);
	}

	// Execute the blueprint callback after all processing is done
	ExecuteBlueprintCallback(Response);
}

void UGameFuseFriends::HandleFriendRequestResponse(FGFAPIResponse Response)
{
	if (!Response.bSuccess) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to handle friend request response: %s"), *Response.ResponseStr);
		if (FriendRequestCallbacks.Contains(Response.RequestId)) {
			FriendRequestCallbacks[Response.RequestId].ExecuteIfBound(FGFFriendRequest());
			FriendRequestCallbacks.Remove(Response.RequestId);
		}
		// Execute the blueprint callback after handling the error
		ExecuteBlueprintCallback(Response);
		return;
	}

	FGFFriendRequest FriendRequest;
	if (!GameFuseUtilities::ConvertJsonToFriendRequest(FriendRequest, Response.ResponseStr)) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to parse friend request"));
		if (FriendRequestCallbacks.Contains(Response.RequestId)) {
			FriendRequestCallbacks[Response.RequestId].ExecuteIfBound(FGFFriendRequest());
			FriendRequestCallbacks.Remove(Response.RequestId);
		}
		// Execute the blueprint callback after handling the error
		ExecuteBlueprintCallback(Response);
		return;
	}

	// Update cached data
	OutgoingRequests.Add(FriendRequest);

	if (FriendRequestCallbacks.Contains(Response.RequestId)) {
		FriendRequestCallbacks[Response.RequestId].ExecuteIfBound(FriendRequest);
		FriendRequestCallbacks.Remove(Response.RequestId);
	}

	// Execute the blueprint callback after all processing is done
	ExecuteBlueprintCallback(Response);
}

void UGameFuseFriends::HandleFriendActionResponse(FGFAPIResponse Response)
{
	if (FriendActionCallbacks.Contains(Response.RequestId)) {
		FriendActionCallbacks[Response.RequestId].ExecuteIfBound(Response.bSuccess);
		FriendActionCallbacks.Remove(Response.RequestId);
	}

	// Execute the blueprint callback after all processing is done
	ExecuteBlueprintCallback(Response);
}

void UGameFuseFriends::HandleUserFriendsListResponse(FGFAPIResponse Response)
{
	TArray<FGFUserData> UserFriendsList;
	if (!Response.bSuccess)
	{
		UE_LOG(LogGameFuse, Error, TEXT("Failed to handle user friends list response: %s"), *Response.ResponseStr);
		if (FriendsCallbacks.Contains(Response.RequestId))
		{
			FriendsCallbacks[Response.RequestId].ExecuteIfBound(UserFriendsList);
			FriendsCallbacks.Remove(Response.RequestId);
		}
		ExecuteBlueprintCallback(Response);
		return;
	}

	if (!GameFuseUtilities::ConvertJsonToFriendsList(UserFriendsList, Response.ResponseStr))
	{
		UE_LOG(LogGameFuse, Error, TEXT("Failed to parse user friends list"));
		if (FriendsCallbacks.Contains(Response.RequestId))
		{
			FriendsCallbacks[Response.RequestId].ExecuteIfBound(TArray<FGFUserData>());
			FriendsCallbacks.Remove(Response.RequestId);
		}
		ExecuteBlueprintCallback(Response);
		return;
	}

	if (FriendsCallbacks.Contains(Response.RequestId))
	{
		FriendsCallbacks[Response.RequestId].ExecuteIfBound(UserFriendsList);
		FriendsCallbacks.Remove(Response.RequestId);
	}

	ExecuteBlueprintCallback(Response);
}

void UGameFuseFriends::BP_SendFriendRequest(const FString& Username, const FBP_GFApiCallback& Callback)
{
	FGFFriendRequestCallback TypedCallback;
	FGuid RequestId = SendFriendRequest(Username, TypedCallback);
	StoreBlueprintCallback(RequestId, Callback);
}

void UGameFuseFriends::BP_AcceptFriendRequest(int32 FriendshipId, const FBP_GFApiCallback& Callback)
{
	FGFFriendActionCallback TypedCallback;
	FGuid RequestId = AcceptFriendRequest(FriendshipId, TypedCallback);
	StoreBlueprintCallback(RequestId, Callback);
}

void UGameFuseFriends::BP_DeclineFriendRequest(int32 FriendshipId, const FBP_GFApiCallback& Callback)
{
	FGFFriendActionCallback TypedCallback;
	FGuid RequestId = DeclineFriendRequest(FriendshipId, TypedCallback);
	StoreBlueprintCallback(RequestId, Callback);
}

void UGameFuseFriends::BP_CancelFriendRequest(int32 FriendshipId, const FBP_GFApiCallback& Callback)
{
	FGFFriendActionCallback TypedCallback;
	FGuid RequestId = CancelFriendRequest(FriendshipId, TypedCallback);
	StoreBlueprintCallback(RequestId, Callback);
}

void UGameFuseFriends::BP_UnfriendPlayer(int32 UserId, const FBP_GFApiCallback& Callback)
{
	FGFFriendActionCallback TypedCallback;
	FGuid RequestId = UnfriendPlayer(UserId, TypedCallback);
	StoreBlueprintCallback(RequestId, Callback);
}

void UGameFuseFriends::BP_FetchFriendshipData(const FBP_GFApiCallback& Callback)
{
	FGFFriendsCallback TypedCallback;
	FGuid RequestId = FetchFriendshipData(TypedCallback);
	StoreBlueprintCallback(RequestId, Callback);
}

void UGameFuseFriends::BP_FetchMyFriendsList(const FBP_GFApiCallback& Callback)
{
	FGFFriendsCallback TypedCallback;
	FGuid RequestId = FetchMyFriendsList(TypedCallback);
	StoreBlueprintCallback(RequestId, Callback);
}

void UGameFuseFriends::BP_FetchSteamFriends(const FBP_GFApiCallback& Callback, const bool bForce)
{
	// The callback also runs when nothing is sent (nobody signed in, or the kept answer is used)
	FetchSteamFriendsInternal(FGFSteamFriendsCallback(), Callback, bForce);
}

void UGameFuseFriends::BP_FetchUserFriendsList(const int32 UserId, const FBP_GFApiCallback& Callback)
{
	FGFFriendsCallback TypedCallback;
	FGuid RequestId = FetchUserFriendsList(UserId, TypedCallback);
	StoreBlueprintCallback(RequestId, Callback);
}

void UGameFuseFriends::BP_FetchOutgoingFriendRequests(const FBP_GFApiCallback& Callback)
{
	FGFFriendRequestsCallback TypedCallback;
	FGuid RequestId = FetchOutgoingFriendRequests(TypedCallback);
	StoreBlueprintCallback(RequestId, Callback);
}

void UGameFuseFriends::BP_FetchIncomingFriendRequests(const FBP_GFApiCallback& Callback)
{
	FGFFriendRequestsCallback TypedCallback;
	FGuid RequestId = FetchIncomingFriendRequests(TypedCallback);
	StoreBlueprintCallback(RequestId, Callback);
}