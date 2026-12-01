/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include "Library/GameFuseMultiplayerTypes.h"
#include "Objects/GameFuseRoom.h"

#include <memory>

#include "GameFuseMultiplayer.generated.h"

namespace GameFuseMP {
class FClient;
class FRoom;
class Value;
struct FError;
}

/**
 * GameFuse Multiplayer: realtime rooms on the GameFuse multiplayer host (built on Colyseus).
 * The same API as the browser client (gamefuse-multiplayer.js):
 *
 *   1. Set up the game as usual (UGameFuseManager::SetUpGame) - this subsystem uses its game id and token.
 *   2. Sign in: SignInAsGuest, or UseGameFuseUserToken after signing in with UGameFuseUser, or UseToken.
 *   3. JoinQueue / CreateRoom / JoinRoom (or Resume after a restart) -> a UGameFuseRoom.
 *   4. Bind the room's events, Send messages, Leave.
 *
 * Access it with GetGameInstance()->GetSubsystem<UGameFuseMultiplayer>(). Call it on the game thread;
 * every callback and event fires on the game thread.
 */
UCLASS()
class GAMEFUSE_API UGameFuseMultiplayer : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

#pragma region Settings

	/** Only for pointing at another GameFuse, e.g. http://localhost:3000. Default https://gamefuse.co. Set before signing in. */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|Multiplayer")
	void SetApiUrl(const FString& InApiUrl);

	UFUNCTION(BlueprintPure, Category = "GameFuse|Multiplayer")
	FString GetApiUrl() const;

	/** Use this game id and token instead of the ones from UGameFuseManager::SetUpGame. Set before signing in. */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|Multiplayer")
	void SetGame(int32 InGameId, const FString& InGameToken);

	/** On by default. Off: a dropped connection closes the room with "lost" at once instead of retrying. */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|Multiplayer")
	void SetAutoReconnect(bool bInAutoReconnect);

	/** Sent as clientVersion when the join options do not have one; only players with the same version are matched. */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|Multiplayer")
	void SetClientVersion(const FString& InClientVersion);

#pragma endregion

#pragma region Signing in

	/** Whether there is a player to join as. */
	UFUNCTION(BlueprintPure, Category = "GameFuse|Multiplayer")
	bool IsSignedIn() const;

	/**
	 * Plays as a guest. The first call makes a guest player; later calls (and later runs of the game)
	 * reuse it, so a guest keeps their scores. The token is saved in GameUserSettings.ini.
	 */
	void SignInAsGuest(FGFMultiplayerCallback Callback);

	/** DO NOT USE FROM C++. Blueprint version of SignInAsGuest. */
	UFUNCTION(BlueprintCallable, DisplayName = "Sign In As Guest", Category = "GameFuse|Multiplayer")
	void BP_SignInAsGuest(const FBP_GFMultiplayerCallback& Callback);

	/** Plays as the player signed in with UGameFuseUser (SignIn / SignUp). Returns false if nobody is signed in. */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|Multiplayer")
	bool UseGameFuseUserToken();

	/** Plays as a signed-in player: the authentication token GameFuse gave them. */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|Multiplayer")
	void UseToken(const FString& AuthenticationToken);

#pragma endregion

#pragma region Joining

	/**
	 * Waits in a queue room until enough players arrive. The queue name is the game mode (joinQueue("superpong")
	 * runs that mode's room code, or the "default" mode's). Fails with Error.Code "no_match", "rejected",
	 * "cancelled" (LeaveQueue) or "busy".
	 * @param Options Join options room code sees as player.options (clientVersion among them); may be null.
	 */
	void JoinQueue(const FString& Queue, const TSharedPtr<FJsonObject>& Options, FGFMultiplayerJoinCallback Callback);

	/** DO NOT USE FROM C++. OptionsJson: a JSON object as text, e.g. {"clientVersion":"1"}; empty = {}. */
	UFUNCTION(BlueprintCallable, DisplayName = "Join Queue", Category = "GameFuse|Multiplayer")
	void BP_JoinQueue(const FString& Queue, const FString& OptionsJson, const FBP_GFMultiplayerJoinCallback& Callback);

	/** Opens a private room; share Room->GetCode(). GameMode empty = the "default" mode's room code. */
	void CreateRoom(const FString& GameMode, const TSharedPtr<FJsonObject>& Options, FGFMultiplayerJoinCallback Callback);

	/** DO NOT USE FROM C++. */
	UFUNCTION(BlueprintCallable, DisplayName = "Create Room", Category = "GameFuse|Multiplayer")
	void BP_CreateRoom(const FString& GameMode, const FString& OptionsJson, const FBP_GFMultiplayerJoinCallback& Callback);

	/** Joins a private room by its 6-character code. */
	void JoinRoom(const FString& Code, const TSharedPtr<FJsonObject>& Options, FGFMultiplayerJoinCallback Callback);

	/** DO NOT USE FROM C++. */
	UFUNCTION(BlueprintCallable, DisplayName = "Join Room", Category = "GameFuse|Multiplayer")
	void BP_JoinRoom(const FString& Code, const FString& OptionsJson, const FBP_GFMultiplayerJoinCallback& Callback);

	/** Stops waiting in a queue: a JoinQueue still waiting to be placed fails with Error.Code "cancelled". */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|Multiplayer")
	void LeaveQueue();

	/**
	 * Gets back into the room this game was in (after a crash or restart), if its seat is still held.
	 * Succeeds with a room, or fails with an empty Error when there is nothing to go back to.
	 */
	void Resume(FGFMultiplayerJoinCallback Callback);

	/** DO NOT USE FROM C++. */
	UFUNCTION(BlueprintCallable, DisplayName = "Resume", Category = "GameFuse|Multiplayer")
	void BP_Resume(const FBP_GFMultiplayerJoinCallback& Callback);

	/** Rooms this player is in that have not closed yet. */
	UFUNCTION(BlueprintPure, Category = "GameFuse|Multiplayer")
	TArray<UGameFuseRoom*> GetOpenRooms() const;

#pragma endregion

private:

	FString ApiUrl = TEXT("https://gamefuse.co");
	int32 GameIdOverride = 0;
	FString GameTokenOverride;
	bool bAutoReconnect = true;
	FString ClientVersion;

	std::shared_ptr<GameFuseMP::FClient> Client;
	int32 ClientGameId = 0;
	FString ClientGameToken;
	FString ClientApiUrl;

	/** Open rooms, kept alive here until they close (so a room nobody stored does not vanish mid-game). */
	UPROPERTY()
	TArray<TObjectPtr<UGameFuseRoom>> OpenRooms;

	/** The core client for the current game; made (or remade, if the game or address changed) on demand. */
	GameFuseMP::FClient* GetClient();
	UGameFuseRoom* AdoptRoom(const std::shared_ptr<GameFuseMP::FRoom>& Room);
	void HandleJoined(const std::shared_ptr<GameFuseMP::FRoom>& Room, const GameFuseMP::FError& Error, FGFMultiplayerJoinCallback Callback);
	void HandleRoomClosed(UGameFuseRoom* Room);
	static FGFMultiplayerJoinCallback FromBlueprint(const FBP_GFMultiplayerJoinCallback& Callback);
	static bool ParseOptions(const FString& OptionsJson, GameFuseMP::Value& OutOptions, FGFMultiplayerError& OutError);

	// Mode: 0 queue (Argument = queue name), 1 create (Argument = game mode), 2 code (Argument = room code)
	void Join(int32 Mode, const FString& Argument, const GameFuseMP::Value& Options, FGFMultiplayerJoinCallback Callback);
};
