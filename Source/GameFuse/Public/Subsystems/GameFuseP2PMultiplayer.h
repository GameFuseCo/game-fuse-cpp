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

#include "Library/GameFuseP2PTypes.h"
#include "Objects/GameFuseP2PSession.h"

#include <memory>

#include "GameFuseP2PMultiplayer.generated.h"

namespace GameFuseMP {
class FP2PClient;
class FP2PSession;
struct FError;
}

/**
 * GameFuse P2P Multiplayer: GameFuse matches the players and makes the game round. One player's
 * game is the host and holds the shared state; the others talk only to it. Every message passes
 * through a GameFuse multiplayer server that only forwards it, so there is nothing to upload and
 * it works on every network.
 *
 *   1. Set up the game as usual (UGameFuseManager::SetUpGame) - this subsystem uses its game id and token.
 *      On the GameFuse dashboard, on the game's Multiplayer tab, choose the P2P Multiplayer setup.
 *   2. Sign in: SignInAsGuest, or UseGameFuseUserToken after signing in with UGameFuseUser, or UseToken.
 *   3. JoinQueue / CreateRoom / JoinRoom -> a UGameFuseP2PSession.
 *   4. Bind the session's events, Send messages, and on the host SetState / UpdateState. Leave when done.
 *
 * Access it with GetGameInstance()->GetSubsystem<UGameFuseP2PMultiplayer>(). Call it on the game thread;
 * every callback and event fires on the game thread.
 */
UCLASS()
class GAMEFUSE_API UGameFuseP2PMultiplayer : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

#pragma region Settings

	/** Only for pointing at another GameFuse, e.g. http://localhost:3000. Default https://gamefuse.co. Set before signing in. */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|P2P Multiplayer")
	void SetApiUrl(const FString& InApiUrl);

	UFUNCTION(BlueprintPure, Category = "GameFuse|P2P Multiplayer")
	FString GetApiUrl() const;

	/** Use this game id and token instead of the ones from UGameFuseManager::SetUpGame. Set before signing in. */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|P2P Multiplayer")
	void SetGame(int32 InGameId, const FString& InGameToken);

	/** Sent as the client version when the join options do not have one; Join Queue only matches players with the same version. */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|P2P Multiplayer")
	void SetClientVersion(const FString& InClientVersion);

#pragma endregion

#pragma region Signing in

	/** Whether there is a player to join as. */
	UFUNCTION(BlueprintPure, Category = "GameFuse|P2P Multiplayer")
	bool IsSignedIn() const;

	/**
	 * The authentication token of the player this subsystem plays as (a guest's too), or empty when
	 * nobody is signed in. Send it as the authentication-token header to call the GameFuse API as
	 * this player, for example to read a leaderboard as a guest.
	 */
	UFUNCTION(BlueprintPure, Category = "GameFuse|P2P Multiplayer")
	FString GetAuthenticationToken() const;

	/** Whether the player this subsystem plays as is a guest (made by Sign In As Guest). False when nobody is signed in. */
	UFUNCTION(BlueprintPure, Category = "GameFuse|P2P Multiplayer")
	bool IsGuest() const;

	/**
	 * Plays as a guest. The first call makes a guest player; later calls (and later runs of the game)
	 * reuse it, so a guest keeps their scores. The token is saved in GameUserSettings.ini.
	 */
	void SignInAsGuest(FGFMultiplayerCallback Callback);

	/** DO NOT USE FROM C++. Blueprint version of SignInAsGuest. */
	UFUNCTION(BlueprintCallable, DisplayName = "Sign In As Guest", Category = "GameFuse|P2P Multiplayer")
	void BP_SignInAsGuest(const FBP_GFMultiplayerCallback& Callback);

	/** Plays as the player signed in with UGameFuseUser (SignIn / SignUp). Returns false if nobody is signed in. */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|P2P Multiplayer")
	bool UseGameFuseUserToken();

	/** Plays as a signed-in player: the authentication token GameFuse gave them. */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|P2P Multiplayer")
	void UseToken(const FString& AuthenticationToken);

#pragma endregion

#pragma region Joining

	/**
	 * Joins the oldest open room of this queue (same client version and size), or opens one and waits
	 * in it as the host. The session comes back at once, also when nobody else is there yet: On Players
	 * tells when someone joins. A session nobody else joins closes with "no_match" after 180 seconds.
	 * Fails with Error.Code "not_enabled", "wrong_setup", "country_not_allowed", "cancelled" (Leave Queue)
	 * or "busy".
	 */
	void JoinQueue(const FString& Queue, const FGFP2PJoinOptions& Options, FGFP2PJoinCallback Callback);

	/** DO NOT USE FROM C++. */
	UFUNCTION(BlueprintCallable, DisplayName = "Join Queue", Category = "GameFuse|P2P Multiplayer")
	void BP_JoinQueue(const FString& Queue, const FGFP2PJoinOptions& Options, const FBP_GFP2PJoinCallback& Callback);

	/** Opens a private room; this player is the host. Share Session->GetCode(). */
	void CreateRoom(const FGFP2PJoinOptions& Options, FGFP2PJoinCallback Callback);

	/** DO NOT USE FROM C++. */
	UFUNCTION(BlueprintCallable, DisplayName = "Create Room", Category = "GameFuse|P2P Multiplayer")
	void BP_CreateRoom(const FGFP2PJoinOptions& Options, const FBP_GFP2PJoinCallback& Callback);

	/** Joins a private room by its 6-character code. Fails with Error.Code "not_found" or "full". (MaxPlayers and ClientVersion of Options are not used.) */
	void JoinRoom(const FString& Code, const FGFP2PJoinOptions& Options, FGFP2PJoinCallback Callback);

	/** DO NOT USE FROM C++. */
	UFUNCTION(BlueprintCallable, DisplayName = "Join Room", Category = "GameFuse|P2P Multiplayer")
	void BP_JoinRoom(const FString& Code, const FGFP2PJoinOptions& Options, const FBP_GFP2PJoinCallback& Callback);

	/** Stops waiting in a queue: a session nobody else has joined closes with "left"; a Join Queue still on its way fails with Error.Code "cancelled". */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|P2P Multiplayer")
	void LeaveQueue();

	/** Sessions this player is in that have not closed yet. */
	UFUNCTION(BlueprintPure, Category = "GameFuse|P2P Multiplayer")
	TArray<UGameFuseP2PSession*> GetOpenSessions() const;

#pragma endregion

private:

	FString ApiUrl = TEXT("https://gamefuse.co");
	int32 GameIdOverride = 0;
	FString GameTokenOverride;
	FString ClientVersion;

	std::shared_ptr<GameFuseMP::FP2PClient> Client;
	int32 ClientGameId = 0;
	FString ClientGameToken;
	FString ClientApiUrl;

	/** Open sessions, kept alive here until they close (so a session nobody stored does not vanish mid-game). */
	UPROPERTY()
	TArray<TObjectPtr<UGameFuseP2PSession>> OpenSessions;

	/** The core client for the current game; made (or remade, if the game or the address changed) on demand. */
	GameFuseMP::FP2PClient* GetClient();
	void HandleJoined(const std::shared_ptr<GameFuseMP::FP2PSession>& Session, const GameFuseMP::FError& Error, FGFP2PJoinCallback Callback);
	void HandleSessionClosed(UGameFuseP2PSession* Session);
	static FGFP2PJoinCallback FromBlueprint(const FBP_GFP2PJoinCallback& Callback);

	// Mode: 0 queue (Argument = queue name), 1 create, 2 code (Argument = room code)
	void Join(int32 Mode, const FString& Argument, const FGFP2PJoinOptions& Options, FGFP2PJoinCallback Callback);
};
