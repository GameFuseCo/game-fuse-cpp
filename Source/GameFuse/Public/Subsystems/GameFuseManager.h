/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Engine/GameInstance.h"

#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Kismet/BlueprintFunctionLibrary.h"


#include "Library/GameFuseStructLibrary.h"
#include "API/CoreAPIHandler.h"

#include <memory>

#include "GameFuseManager.generated.h"

namespace GameFuseFiles {
class FDownloader;
}

/** C++ callback for DownloadFile */
DECLARE_DELEGATE_OneParam(FGFFileCallback, const FGFFileResult& /*Result*/);

/** Blueprint callback for Download File */
DECLARE_DYNAMIC_DELEGATE_OneParam(FBP_GFFileCallback, const FGFFileResult&, Result);

/**
 * Core subsystem for connecting to the GameFuse server
 */
UCLASS()
class GAMEFUSE_API UGameFuseManager : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;


	UFUNCTION(BlueprintPure, Category = "GameFuse")
	const FGFGameData& GetGameData();

	UFUNCTION(BlueprintPure, Category = "GameFuse")
	int32 GetGameId();

	UFUNCTION(BlueprintPure, Category = "GameFuse")
	FString GetGameName();

	UFUNCTION(BlueprintPure, Category = "GameFuse")
	FString GetGameDescription();

	UFUNCTION(BlueprintPure, Category = "GameFuse")
	FString GetGameToken();

	UFUNCTION(BlueprintPure, Category = "GameFuse")
	const TMap<FString, FString>& GetGameVariables();

	UFUNCTION(BlueprintPure, Category = "GameFuse")
	const TArray<FGFStoreItem>& GetGameStoreItems();

	/**
	 * CPP only usage
	 * @return A reference to the RequestHandler
	 */
	TObjectPtr<UAPIRequestHandler> GetRequestHandler()
	{
		return RequestHandler;
	}

	/**
	 * Why the last game (GameFuse Manager) request failed, in plain words (the server's text, for example
	 * "Invalid email or password"). Empty when the last request worked. Cleared when a new
	 * game (GameFuse Manager) request starts; set before that request's callback runs.
	 */
	UFUNCTION(BlueprintPure, Category = "GameFuse | Manager")
	FString GetLastError() const
	{
		return RequestHandler ? RequestHandler->GetLastError() : FString();
	}

	/** The HTTP code of the last failed game (GameFuse Manager) request (422, 404...). 0 when it worked or the server gave no answer. */
	UFUNCTION(BlueprintPure, Category = "GameFuse | Manager")
	int32 GetLastErrorCode() const
	{
		return RequestHandler ? RequestHandler->GetLastErrorCode() : 0;
	}

	/**
	 * The server's fixed name for the last failed request, for example "steam_ticket_refused": the
	 * "code" of a JSON error answer. Compare against this in code; the words of GetLastError() are
	 * for showing. Empty when the last request worked or the server's answer had no "code".
	 */
	UFUNCTION(BlueprintPure, Category = "GameFuse | Manager")
	FString GetLastErrorName() const
	{
		return RequestHandler ? RequestHandler->GetLastErrorName() : FString();
	}

	/** Returns a TMap of all leaderboards that have been fetched from GameFuse */
	UFUNCTION(BlueprintPure, Category = "GameFuse")
	const TMap<FString, FGFLeaderboard>& GetLeaderboards();

	/** Returns a TArray of all leaderboard entries that have been fetched from GameFuse.
	 *  If LeaderboardEntries have not been fetched, returns an empty TArray. */
	UFUNCTION(BlueprintPure, Category = "GameFuse | Manager")
	const TArray<FGFLeaderboardEntry>& GetLeaderboardEntries(const FString& LeaderboardName);

	UFUNCTION(BlueprintPure, Category = "GameFuse | Manager")
	bool IsSetUp();

	UFUNCTION(NotBlueprintable, Category = "GameFuse | Manager")
	bool SetupCheck();


	UFUNCTION(NotBlueprintable, Category = "GameFuse | Manager")
	void ClearGameData();


	/**
	 * DO NOT USE FROM C++
	 * @brief Registers the GameFuseManager with the GameFuse API.
	 * @param GameId The GameFuse ID of the game.
	 * @param Token The GameFuse API Token of the game.
	 * @param Callback The blueprint delegate to be called when the request is complete. Only bound to the node's delegate pin.
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Set Up Game", Category = "GameFuse | Manager")
	void BP_SetUpGame(const FString& GameId, const FString& Token, const FBP_GFApiCallback& Callback);

	/**
	 * @brief CPP implementation. Registers the GameFuseManager with the GameFuse API.
	 * @param GameId The GameFuse ID of the game.
	 * @param Token The GameFuse API Token of the game.
	 * @param Callback The cpp multicast delegate to be called when the request is complete. Can be bound many times.
	 */
	FGuid SetUpGame(const int GameId, const FString& Token, FGFApiCallback Callback);

	/**
	 * DO NOT USE FROM C++
	 * Sends a password reset email to the specified email address.
	 * @param Email Address to send the password reset email to.
	 * @param Callback Blueprint Dynamic Delegate
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Send Password Reset Email", Category = "GameFuse | Manager")
	void BP_SendPasswordResetEmail(const FString& Email, const FBP_GFApiCallback& Callback);

	/**
	 * Sends a password reset email to the specified email address.
	 * @param Email Address to send the password reset email to.
	 * @param Callback Cpp Multicast Delegate
	 */
	FGuid SendPasswordResetEmail(const FString& Email, FGFApiCallback Callback);

	/**
	 * DO NOT USE FROM C++
	 * Get GameVariables set in GameFuse Dashboard
	 * @param Callback Blueprint Dynamic Delegate
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Fetch Game Variables", Category = "GameFuse | Manager")
	void BP_FetchGameVariables(const FBP_GFApiCallback& Callback);

	/**
	 * Get GameVariables set in GameFuse Dashboard
	 * @param Callback CPP Multicast Delegate
	 */
	FGuid FetchGameVariables(FGFApiCallback Callback);

	/**
	 * DO NOT USE FROM C++
	 * Fetches Leaderboard entries
	 * @param GameFuseUser
	 * @param Limit The number of entries to fetch.
	 * @param bOnePerUser Whether to fetch one entry per user or not.
	 * @param LeaderboardName The name of the leaderboard to fetch entries from.
	 * @param Callback Blueprint Dynamic Delegate
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Fetch Leaderboard Entries", Category = "GameFuse | Manager", meta = (Limit = 100))
	void BP_FetchLeaderboardEntries(const int Limit, bool bOnePerUser, const FString& LeaderboardName, const FBP_GFApiCallback& Callback);

	/**
	 * Fetches Leaderboard entries
	 * @param GameFuseUser
	 * @param Limit The number of entries to fetch.
	 * @param bOnePerUser Whether to fetch one entry per user or not.
	 * @param LeaderboardName The name of the leaderboard to fetch entries from.
	 * @param Callback Blueprint Dynamic Delegate
	 */
	FGuid FetchLeaderboardEntries(const int Limit, bool bOnePerUser, const FString& LeaderboardName, FGFApiCallback Callback);

	/**
	 * DO NOT USE FROM C++
	 * Get Store items from GameFuse Dashboard
	 * @param Callback Blueprint Dynamic Delegate
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Fetch Store Items", Category = "GameFuse | Manager")
	void BP_FetchStoreItems(const FBP_GFApiCallback& Callback);

	/**
	 * Get Store items from GameFuse Dashboard
	 * @param Callback CPP Multicast Delegate
	 */
	FGuid FetchStoreItems(FGFApiCallback Callback);

	/**
	 * DO NOT USE FROM C++
	 * Get the current server time from GameFuse in UTC
	 * @param Callback Blueprint Dynamic Delegate
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Fetch Server Time", Category = "GameFuse | Manager")
	void BP_FetchServerTime(const FBP_GFApiCallback& Callback);

	/**
	 * Get the current server time from GameFuse in UTC.
	 *
	 * Data is stored in GameData
	 * @param Callback CPP Multicast Delegate
	 */
	FGuid FetchServerTime(FGFApiCallback Callback);

	/**
	 * Sends this game's errors and crashes to the Errors tab of the GameFuse dashboard. Call once at start;
	 * it may be called before SetUpGame finishes (events wait until the game id and token are known).
	 * Catches logged errors (UE_LOG Error, as level "error"), fatal errors and crashes (level "crash",
	 * with the call stack), and on desktop builds a game that did not close cleanly last time.
	 * Events are saved to Saved/GameFuse/PendingErrors.json first and sent in batches; what is left
	 * from the last run is sent on the next start. See https://docs.gamefuse.co/Errors/overview/
	 * @param Release Your game's version; empty uses Project Settings > Description > Project Version.
	 * @param bCaptureLoggedErrors Also send lines logged with Error verbosity (fatal errors and crashes are always sent).
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Catch Errors", Category = "GameFuse | Errors")
	static void CatchErrors(const FString& Release = TEXT(""), bool bCaptureLoggedErrors = true);

	/**
	 * Sends one error yourself (level "error", handled). Works without CatchErrors; needs SetUpGame.
	 * @param Message What went wrong (up to 1,000 characters).
	 * @param Context Extra details shown with the error (up to 4 KB as JSON). From C++ pass {} for none.
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Send Error", Category = "GameFuse | Errors", meta = (AutoCreateRefTerm = "Context"))
	static void SendError(const FString& Message, const TMap<FString, FString>& Context);

	/**
	 * DO NOT USE FROM C++
	 * Downloads one of the game files uploaded in the Files tab of the GameFuse dashboard. Needs SetUpGame.
	 * @param Path The file's path, like maps/forest.png.
	 * @param bSaveToDevice Keep a copy on the device. The next call only downloads again when the file changed, and uses the copy when offline.
	 * @param Callback Called once with the result (Bytes, Local Path, From Device, Success, Error).
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Download File", Category = "GameFuse | Files")
	void BP_DownloadFile(const FString& Path, bool bSaveToDevice, const FBP_GFFileCallback& Callback);

	/**
	 * Downloads one of the game files uploaded in the Files tab of the GameFuse dashboard. Needs SetUpGame.
	 *
	 * bSaveToDevice false: the bytes come back in memory and nothing is written.
	 * bSaveToDevice true: a copy is kept in <ProjectSavedDir>/GameFuse/Files/<game id>/<path>. If there already
	 * is one, the server is only asked whether the file changed, and the copy is returned when it did not
	 * (Result.bFromDevice). The copy is also returned when the server cannot be reached.
	 *
	 * The copy is read and written on the game thread.
	 * @param Path The file's path, like maps/forest.png. Paths with "..", a backslash, a slash at the start or end or an empty part are refused.
	 * @param bSaveToDevice Keep a copy on the device.
	 * @param Callback Called once with the result; it may be called before DownloadFile returns when the call cannot start.
	 */
	void DownloadFile(const FString& Path, bool bSaveToDevice, FGFFileCallback Callback);

	/** Whether Download File has kept a copy of this file on the device. */
	UFUNCTION(BlueprintPure, DisplayName = "Is File On Device", Category = "GameFuse | Files")
	bool IsFileOnDevice(const FString& Path);

	/** Deletes the copy of one file from the device. True when there is no copy afterwards. */
	UFUNCTION(BlueprintCallable, DisplayName = "Delete File From Device", Category = "GameFuse | Files")
	bool DeleteFileFromDevice(const FString& Path);

	/** Deletes every copy Download File has kept on the device for this game. True when none are left. */
	UFUNCTION(BlueprintCallable, DisplayName = "Clear Files On Device", Category = "GameFuse | Files")
	bool ClearFilesOnDevice();

	/**
	 * The full address of a game file with the file key on the end (?key=), for things that load from
	 * an address themselves, like a media player. Empty before SetUpGame or for a path that is refused.
	 */
	UFUNCTION(BlueprintPure, DisplayName = "Get File Url", Category = "GameFuse | Files")
	FString GetFileUrl(const FString& Path);

private:

	FGFGameData GameData;

	/** Game files: the address and file key from SetUpGame, and the copies on the device. */
	std::shared_ptr<GameFuseFiles::FDownloader> Files;

	/** Gives Files the game, files address and file key (empty ones clear it). */
	void SetFilesGame(const FString& FilesUrl, const FString& FilesKey);

	TArray<FGFStoreItem> StoreItems;
	TMap<FString, FGFLeaderboard> Leaderboards;
	TArray<FGFLeaderboardEntry> EmptyEntries;
	TMap<FString, FString> GameVariables;

	UPROPERTY()
	TObjectPtr<UCoreAPIHandler> RequestHandler;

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

	/**
	 * @brief Handles the response for SetUpGame requests
	 * @param Response The API response
	 */
	void HandleSetUpGameResponse(FGFAPIResponse Response);

	/**
	 * @brief Handles the response for LeaderboardEntries requests
	 * @param Response The API response
	 */
	void HandleLeaderboardEntriesResponse(FGFAPIResponse Response);

	/**
	 * @brief Handles the response for StoreItems requests
	 * @param Response The API response
	 */
	void HandleStoreItemsResponse(FGFAPIResponse Response);

	/**
	 * @brief Handles the response for GameVariables requests
	 * @param Response The API response
	 */
	void HandleGameVariablesResponse(FGFAPIResponse Response);

	/**
	 * @brief Handles the response for ForgotPassword requests
	 * @param Response The API response
	 */
	void HandleForgotPasswordResponse(FGFAPIResponse Response);

	/**
	 * @brief Handles the response for GetServerTime requests
	 * @param Response The API response
	 */
	void HandleGetServerTimeResponse(FGFAPIResponse Response);
};