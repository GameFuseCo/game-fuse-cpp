/**
 *  Copyright (c) 2026 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#pragma once

#include "CoreMinimal.h"
#include "Delegates/Delegate.h"
#include "Dom/JsonObject.h"
#include "Interfaces/IHttpRequest.h"

#include "Library/GameFuseStructLibrary.h"

#include "APIRequestHandler.generated.h"


DECLARE_DYNAMIC_DELEGATE_OneParam(FGFSuccessCallback, bool, bSuccess);

// Multicast delegate for internal success callbacks
DECLARE_MULTICAST_DELEGATE_OneParam(FGFInternalSuccessCallback, bool);

/**
 * @brief BP Specific Callback Delegate. Only bound to the Delegate pin on a given node.
 * @param ResponseData - The response data from the API request. See @FGFAPIResponse for response details.
 */
DECLARE_DYNAMIC_DELEGATE_OneParam(FBP_GFApiCallback, FGFAPIResponse, ResponseData);

/**
 * @brief CPP Multicast Delegate wraps the BP_ApiCallback and is bindable anywhere in CPP
 * @param ResponseData - The response data from the API request. See @FGFAPIResponse for response details.
 */
DECLARE_MULTICAST_DELEGATE_OneParam(FGFApiCallback, FGFAPIResponse);

/**
 * @brief UAPIRequestHandler - Centralized class to manage API requests
 */

UCLASS()
class GAMEFUSE_API UAPIRequestHandler : public UObject
{
	GENERATED_BODY()

public:

	// Constructor to initialize default headers
	UAPIRequestHandler();

	void AddCommonHeaders(FHttpRequestPtr HttpRequest);

	// Common headers for all requests
	UPROPERTY()
	TMap<FString, FString> CommonHeaders;

	// Checks if a request is still active
	bool IsRequestActive(const FGuid& RequestId) const
	{
		return ActiveRequests.Contains(RequestId);
	}

	int GetNumActiveRequests() const
	{
		return ActiveRequests.Num();
	}


	static bool VerifyUserData(const FGFUserData& UserData);
	static bool VerifyGameData(const FGFGameData& GameData);

	// Sends an HTTP request with the specified parameters
	FGuid SendRequest(const FString& Endpoint, const FString& HttpMethod, const FGFApiCallback& OnResponseReceived, const TSharedPtr<FJsonObject>& Body = nullptr);

	/**
	 * Why the last request sent through this handler failed, in plain words: the server's text
	 * ("Invalid email or password"), read out of {"error": "..."} / {"message": "..."} when the
	 * server answered JSON. Empty when the last request worked or none was sent. Cleared when a
	 * new request starts, and set before that request's callback runs.
	 */
	const FString& GetLastError() const
	{
		return LastError;
	}

	/** The HTTP code of the last failed request (422, 404...). 0 when the last request worked or the server gave no answer. */
	int32 GetLastErrorCode() const
	{
		return LastErrorCode;
	}

	/**
	 * The server's fixed name for the last failure: the "code" of a JSON error answer
	 * {"error": "...", "code": "steam_ticket_refused"}. The words of GetLastError() may change,
	 * this name does not, so compare against it in code. Empty when the last request worked or
	 * the answer had no "code".
	 */
	const FString& GetLastErrorName() const
	{
		return LastErrorName;
	}

	/** Records a failure found after the server answered (or before anything was sent). */
	void SetLastError(const FString& Message, int32 Code = 0, const FString& Name = FString());

	void ClearLastError();

protected:

	void SetAuthHeader(const FString& AuthToken);

private:

	// Generates a unique Request ID
	static FGuid GenerateRequestId();

	// Map to store active requests and their data by Request ID
	TMap<FGuid, TSharedPtr<IHttpRequest, ESPMode::ThreadSafe>> ActiveRequests;

	// Map to store response delegates by Request ID
	TMap<FGuid, FGFApiCallback> ResponseDelegates;

	// Handles the response received for the HTTP request
	void HandleResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful, const FGuid& RequestId);

	FString LastError;
	int32 LastErrorCode = 0;
	FString LastErrorName;

	// Base URL for the API
	inline static FString BaseUrl = "https://gamefuse.co/api/v3";
};