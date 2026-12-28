/**
 *  Copyright (c) 2026 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "API/APIRequestHandler.h"

#include "Interfaces/IHttpResponse.h"
#include "HttpModule.h"

#include "Library/GameFuseLog.h"
#include "Library/GameFuseUtilities.h"


UAPIRequestHandler::UAPIRequestHandler()
{
	// // Initialize default headers
	CommonHeaders.Add(TEXT("Content-Type"), TEXT("application/json"));
	CommonHeaders.Add(TEXT("Accept"), TEXT("application/json"));
}


bool UAPIRequestHandler::VerifyUserData(const FGFUserData& UserData)
{
	if (UserData.Id == 0) {
		UE_LOG(LogGameFuse, Error, TEXT("Invalid user ID: %d"), UserData.Id);
		return false;
	}
	return true;
}

bool UAPIRequestHandler::VerifyGameData(const FGFGameData& GameData)
{
	if (GameData.Id == 0) {
		UE_LOG(LogGameFuse, Error, TEXT("Invalid game ID: %d"), GameData.Id);
		return false;
	}
	return true;
}

FGuid UAPIRequestHandler::SendRequest(const FString& Endpoint, const FString& HttpMethod, const FGFApiCallback& OnResponseReceived, const TSharedPtr<FJsonObject>& Body)
{

	// Error Checking
	if (!OnResponseReceived.IsBound()) {
		UE_LOG(LogGameFuse, Error, TEXT("OnResponseReceived is not bound"));
		return FGuid();
	}

	if (Endpoint.IsEmpty() || HttpMethod.IsEmpty()) {
		UE_LOG(LogGameFuse, Error, TEXT("Invalid input parameters for SendRequest"));
		return FGuid();
	}


	// A new request of this subsystem starts: forget the last failure
	ClearLastError();

	// Generate unique ID for the request
	FGuid RequestId = GenerateRequestId();


	// Construct full URL
	FString URL = BaseUrl + Endpoint;

	// Create HTTP Request
	FHttpRequestPtr HttpRequest = FHttpModule::Get().CreateRequest();

	if (!HttpRequest.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Failed to create HTTP request"));
		return RequestId;
	}

	HttpRequest->SetURL(URL);
	HttpRequest->SetVerb(HttpMethod);

	// Serialize JSON object and set as request body if provided
	if (Body.IsValid()) {
		FString RequestBody;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&RequestBody);
		FJsonSerializer::Serialize(Body.ToSharedRef(), Writer);
		HttpRequest->SetContentAsString(RequestBody);
	}

	// Add Default Headers
	AddCommonHeaders(HttpRequest);

	// Capture request in the lambda to prevent collection before handle response is called.
	HttpRequest->OnProcessRequestComplete().BindLambda([this, RequestId](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful) {
		HandleResponse(Request, Response, bWasSuccessful, RequestId);
	});

	UE_LOG(LogGameFuse, Log, TEXT("Sending Request [%s] to endpoint: %s"), *RequestId.ToString(), *GameFuseUtilities::RedactAuthToken(Endpoint));
	GameFuseUtilities::LogRequest(HttpRequest);
	// Store in maps for retrieval in response
	//  Add to ActiveRequests map
	ActiveRequests.Add(RequestId, HttpRequest);

	// Store the response delegate
	if (OnResponseReceived.IsBound()) {
		ResponseDelegates.Add(RequestId, OnResponseReceived);
	} else {
		UE_LOG(LogGameFuse, Error, TEXT("Invalid RequestId or OnResponseReceived callback, request not sent"));
		return RequestId;
	}
	// Execute request asynchronously
	HttpRequest->ProcessRequest();

	return RequestId;
}

void UAPIRequestHandler::SetAuthHeader(const FString& AuthToken)
{
	CommonHeaders.Add(TEXT("authentication-token"), AuthToken);
}

void UAPIRequestHandler::HandleResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, const bool bWasSuccessful, const FGuid& RequestId)
{
	// error checking
	if (!ActiveRequests.Contains(RequestId)) {
		UE_LOG(LogGameFuse, Log, TEXT("Got response without an active request"));
	}

	if (!RequestId.IsValid()) {
		UE_LOG(LogGameFuse, Error, TEXT("Request not found"));
		return;
	}

	if (!Response.IsValid()) {
		// No answer at all (no connection, timeout): code 0
		LastError = TEXT("No answer from the server. Check the internet connection.");
		LastErrorCode = 0;
		LastErrorName.Reset();
		if (ResponseDelegates.Contains(RequestId)) {
			// Copy: a listener may start a new request, which changes the map
			const FGFApiCallback Delegate = ResponseDelegates[RequestId];
			ResponseDelegates.Remove(RequestId);
			FString ResponseContent = TEXT("Bad Response, Request is not valid");
			Delegate.Broadcast(FGFAPIResponse(false, ResponseContent, RequestId, 404));
		}
		GameFuseUtilities::LogRequest(Request);
		ActiveRequests.Remove(RequestId);
		return;
	}

	bool bSuccessfulAndValid = bWasSuccessful && Response.IsValid();
	int ResponseCode = Response->GetResponseCode();
	bool bIsGoodResponse = ResponseCode >= 200 && ResponseCode < 300;

	// Keep the reason for a failure where GetLastError() can read it, before any callback runs
	if (!bSuccessfulAndValid) {
		LastError = TEXT("No answer from the server. Check the internet connection.");
		LastErrorCode = ResponseCode;
		LastErrorName.Reset();
	} else if (!bIsGoodResponse) {
		LastError = GameFuseUtilities::ExtractErrorMessage(Response->GetContentAsString(), ResponseCode);
		LastErrorCode = ResponseCode;
		LastErrorName = GameFuseUtilities::ExtractErrorName(Response->GetContentAsString());
	}

	// Retrieve and execute the response delegate
	if (ResponseDelegates.Contains(RequestId)) {
		// Copy: a listener may start a new request, which changes the map
		const FGFApiCallback Delegate = ResponseDelegates[RequestId];
		ResponseDelegates.Remove(RequestId);
		FString ResponseContent = bSuccessfulAndValid ? Response->GetContentAsString() : TEXT("Request failed or invalid response");
		Delegate.Broadcast(FGFAPIResponse(bSuccessfulAndValid && bIsGoodResponse, ResponseContent, RequestId, ResponseCode));
	}


	if (bSuccessfulAndValid) {

		if (bIsGoodResponse) {
			UE_LOG(LogTemp, Log, TEXT("Request %s succeeded"), *RequestId.ToString());
			GameFuseUtilities::LogResponse(Response);
		} else {
			UE_LOG(LogTemp, Warning, TEXT("Request %s failed"), *RequestId.ToString());
			GameFuseUtilities::LogRequest(Request);
			GameFuseUtilities::LogResponse(Response);
		}
	} else {
		// Handle failure case here
		UE_LOG(LogTemp, Warning, TEXT("Request %s failed"), *RequestId.ToString());
		GameFuseUtilities::LogRequest(Request);
	}

	// Remove from ActiveRequests map
	ActiveRequests.Remove(RequestId);
}

void UAPIRequestHandler::AddCommonHeaders(FHttpRequestPtr HttpRequest)
{

	for (auto Header : CommonHeaders) {

		if (Header.Key.IsEmpty() || Header.Value.IsEmpty()) {
			UE_LOG(LogGameFuse, Error, TEXT("Header Key or Value is empty"));
			continue;
		}
		HttpRequest->SetHeader(Header.Key, Header.Value);
	}
}

void UAPIRequestHandler::SetLastError(const FString& Message, const int32 Code, const FString& Name)
{
	LastError = Message;
	LastErrorCode = Code;
	LastErrorName = Name;
}

void UAPIRequestHandler::ClearLastError()
{
	LastError.Reset();
	LastErrorCode = 0;
	LastErrorName.Reset();
}

// Generate a unique ID for the request
FGuid UAPIRequestHandler::GenerateRequestId()
{
	return FGuid::NewGuid();
}