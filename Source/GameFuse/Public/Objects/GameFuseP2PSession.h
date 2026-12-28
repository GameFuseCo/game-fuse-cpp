/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UObject/Object.h"

#include "Library/GameFuseP2PTypes.h"

#include <memory>
#include <string>

#include "GameFuseP2PSession.generated.h"

namespace GameFuseMP {
class FP2PSession;
class Value;
}

/**
 * A P2P session you are in. Get one from UGameFuseP2PMultiplayer (Join Queue, Create Room,
 * Join Room). One player's game is the host: it holds the shared state, and every other
 * player talks only to it. Bind the events, send messages, and Leave when done.
 *
 * What arrives before anything is bound to an event (messages, the host, the player list,
 * the state, the round) is kept and delivered once something is bound, so nothing is lost
 * between joining and binding. All events fire on the game thread.
 */
UCLASS(BlueprintType, Category = "GameFuse|P2P Multiplayer")
class GAMEFUSE_API UGameFuseP2PSession : public UObject
{
	GENERATED_BODY()

public:

#pragma region Events

	/** The player list changed (someone joined, connected, dropped or left) */
	UPROPERTY(BlueprintAssignable, Category = "GameFuse|P2P Multiplayer")
	FGFP2PPlayersEvent OnPlayers;

	/** The host is known, or changed. Is Host is already right when this fires. */
	UPROPERTY(BlueprintAssignable, Category = "GameFuse|P2P Multiplayer")
	FGFP2PHostEvent OnHost;

	/** A message: its type, its data as JSON text, and the player who sent it */
	UPROPERTY(BlueprintAssignable, Category = "GameFuse|P2P Multiplayer")
	FGFP2PMessageEvent OnMessage;

	/** The shared state changed (on the host too). PatchJson is empty when the whole state was replaced. */
	UPROPERTY(BlueprintAssignable, Category = "GameFuse|P2P Multiplayer")
	FGFP2PStateEvent OnState;

	/** The game round was made (when the second player joined), or a player was added to it */
	UPROPERTY(BlueprintAssignable, Category = "GameFuse|P2P Multiplayer")
	FGFP2PRoundEvent OnRound;

	/** Lost the host; the plugin is getting back to it, or the host is changing */
	UPROPERTY(BlueprintAssignable, Category = "GameFuse|P2P Multiplayer")
	FGFRoomEvent OnReconnecting;

	/** Connected again after On Reconnecting */
	UPROPERTY(BlueprintAssignable, Category = "GameFuse|P2P Multiplayer")
	FGFRoomEvent OnReconnected;

	/** The session closed for this player: "ended" | "kicked" | "left" | "lost" | "no_match" */
	UPROPERTY(BlueprintAssignable, Category = "GameFuse|P2P Multiplayer")
	FGFRoomClosedEvent OnClosed;

	/**
	 * End did not go through: GameFuse could not be reached (after three tries) or refused the
	 * results. Nobody was told the session ended and it is still open: call End again, or Leave.
	 * (When End works, On Closed fires with "ended" instead.) Error is also in Get Last Error.
	 */
	UPROPERTY(BlueprintAssignable, Category = "GameFuse|P2P Multiplayer")
	FGFP2PEndFailedEvent OnEndFailed;

	/**
	 * On the host only, P2P setup only: a player was matched and has been in the room for 20 seconds,
	 * but their direct connection to this game never opened (a strict NAT or a VPN can block it).
	 * Fires once for that player; again only if they connected later and then got stuck again.
	 * The session stays open and the player may still get through: wait, Kick them, or go on without them.
	 * Never fires on a client or with the relay setup.
	 */
	UPROPERTY(BlueprintAssignable, Category = "GameFuse|P2P Multiplayer")
	FGFP2PConnectFailedEvent OnConnectFailed;

	/** C++ twins: they fire at the same moment as the events above and take a lambda (AddLambda) */
	FGFP2PPlayersNative OnPlayersNative;
	FGFP2PHostNative OnHostNative;
	/** C++: the data as an FJsonValue */
	FGFP2PMessageNative OnMessageNative;
	/** C++: the state and the patch as JSON objects (Patch is null when the whole state was replaced) */
	FGFP2PStateNative OnStateNative;
	FGFP2PRoundNative OnRoundNative;
	FGFRoomEventNative OnReconnectingNative;
	FGFRoomEventNative OnReconnectedNative;
	FGFRoomClosedNative OnClosedNative;
	FGFP2PEndFailedNative OnEndFailedNative;
	FGFP2PConnectFailedNative OnConnectFailedNative;

#pragma endregion

#pragma region The session

	/** The room's 6-character code (share it so friends can Join Room) */
	UFUNCTION(BlueprintPure, Category = "GameFuse|P2P Multiplayer")
	FString GetCode() const;

	/** How the players are connected: "direct" (to each other) or "relay" (through the GameFuse multiplayer server) */
	UFUNCTION(BlueprintPure, Category = "GameFuse|P2P Multiplayer")
	FString GetTransport() const;

	/** This player: id, name, seat */
	UFUNCTION(BlueprintPure, Category = "GameFuse|P2P Multiplayer")
	FGFP2PPlayer GetMe() const;

	/** The latest player list */
	UFUNCTION(BlueprintPure, Category = "GameFuse|P2P Multiplayer")
	TArray<FGFP2PPlayer> GetPlayers() const;

	/** The host player */
	UFUNCTION(BlueprintPure, Category = "GameFuse|P2P Multiplayer")
	FGFP2PPlayer GetHost() const;

	/** Whether this player's game is the host */
	UFUNCTION(BlueprintPure, Category = "GameFuse|P2P Multiplayer")
	bool IsHost() const;

	/** The shared state as JSON text. Read it anywhere; only the host changes it. */
	UFUNCTION(BlueprintPure, DisplayName = "Get State (JSON)", Category = "GameFuse|P2P Multiplayer")
	FString GetStateJson() const;

	/** C++: the shared state as a JSON object. Read it only: the same object is handed out until the state next changes. */
	TSharedPtr<FJsonObject> GetState() const;

	/** The game round GameFuse made for this session (Has Round is false while there is only one player) */
	UFUNCTION(BlueprintPure, Category = "GameFuse|P2P Multiplayer")
	FGFP2PRound GetRound() const;

	UFUNCTION(BlueprintPure, Category = "GameFuse|P2P Multiplayer")
	bool IsReconnecting() const;

	UFUNCTION(BlueprintPure, Category = "GameFuse|P2P Multiplayer")
	bool IsClosed() const;

	/**
	 * Why the last call on this session returned false, in words (empty when it did not).
	 * Also set when a Lock, Kick or End that returned true did not go through afterwards
	 * (GameFuse could not be reached or refused it); that is logged as a warning too.
	 */
	UFUNCTION(BlueprintPure, Category = "GameFuse|P2P Multiplayer")
	FString GetLastError() const;

#pragma endregion

#pragma region Messages

	/**
	 * Sends a message to the host (on the host: delivered to itself).
	 * @param Type Non-empty message type, e.g. "move"
	 * @param DataJson The data as JSON text, e.g. {"x":1}. Empty = null.
	 * @return False if Type is empty, DataJson is not valid JSON, the data is over 48 KB, or the type and data together are over 64 KB (see Get Last Error).
	 *         (On a client while reconnecting nothing is sent, and this returns true.)
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Send (JSON)", Category = "GameFuse|P2P Multiplayer")
	bool SendJson(const FString& Type, const FString& DataJson);

	/** Sends a message to one player. */
	UFUNCTION(BlueprintCallable, DisplayName = "Send To (JSON)", Category = "GameFuse|P2P Multiplayer")
	bool SendToJson(int64 PlayerId, const FString& Type, const FString& DataJson);

	/** Sends a message to everyone else. */
	UFUNCTION(BlueprintCallable, DisplayName = "Broadcast (JSON)", Category = "GameFuse|P2P Multiplayer")
	bool BroadcastJson(const FString& Type, const FString& DataJson);

	/** C++: the same three with any JSON value as the data (nullptr = null). */
	bool Send(const FString& Type, const TSharedPtr<FJsonValue>& Data);
	bool SendTo(int64 PlayerId, const FString& Type, const TSharedPtr<FJsonValue>& Data);
	bool Broadcast(const FString& Type, const TSharedPtr<FJsonValue>& Data);

#pragma endregion

#pragma region Host only

	// Each of these returns false on a client, with Get Last Error "Only the host can ...".
	// Lock, Kick and End return true once the call is on its way; if GameFuse then does not take
	// it, Get Last Error says why (and for End, On End Failed fires).

	/** Host only: replaces the whole shared state. StateJson: a JSON object as text, at most 48 KB. */
	UFUNCTION(BlueprintCallable, DisplayName = "Set State (JSON)", Category = "GameFuse|P2P Multiplayer")
	bool SetStateJson(const FString& StateJson);

	/**
	 * Host only: changes part of the shared state. PatchJson holds only the keys to change:
	 * objects merge key by key, null removes a key, anything else (lists included) replaces.
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Update State (JSON)", Category = "GameFuse|P2P Multiplayer")
	bool UpdateStateJson(const FString& PatchJson);

	/** C++: the same two with JSON objects. */
	bool SetState(const TSharedPtr<FJsonObject>& State);
	bool UpdateState(const TSharedPtr<FJsonObject>& Patch);

	/** Host only: nobody else may join. */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|P2P Multiplayer")
	bool Lock();

	/** Host only: removes a player; their session closes with "kicked" and Reason as the detail. */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|P2P Multiplayer")
	bool Kick(int64 PlayerId, const FString& Reason);

	/**
	 * Host only: saves the results to the game round and closes the session for everyone ("ended").
	 * GameFuse is asked first. When it has saved the results, On Closed fires with "ended" for
	 * every player. When it cannot be reached (three tries) or refuses, On End Failed fires and
	 * the session stays open.
	 * @param Results One entry for each player (may be empty)
	 * @param MetadataJson Anything else to save with the round, as JSON text. Empty = none.
	 * @return False on a client or with bad JSON (see Get Last Error). True: the call is on its way.
	 */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|P2P Multiplayer")
	bool End(const TArray<FGFP2PResult>& Results, const FString& MetadataJson);

#pragma endregion

	/** Leaves on purpose; On Closed fires with "left". When the host leaves, another player becomes host and keeps the state. */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|P2P Multiplayer")
	void Leave();

	/** Internal: wraps a core session (called by UGameFuseP2PMultiplayer). */
	void Init(std::shared_ptr<GameFuseMP::FP2PSession> InSession);

	/** Fired once when the session closes (UGameFuseP2PMultiplayer uses it to stop keeping the session alive). */
	DECLARE_MULTICAST_DELEGATE_OneParam(FGFP2PSessionClosedInternal, UGameFuseP2PSession*);
	FGFP2PSessionClosedInternal OnClosedInternal;

	virtual void BeginDestroy() override;

private:

	/** An event kept until something is bound to it. */
	struct FHeldEvent
	{
		int32 Kind = 0;
		TFunction<void()> Fire;
	};

	std::shared_ptr<GameFuseMP::FP2PSession> Session;
	TArray<FHeldEvent> HeldEvents;
	FTSTicker::FDelegateHandle FlushTicker;
	FString LastError;
	/** The players as Blueprint structs, by id (so a message does not convert its sender's options again). */
	TMap<int64, FGFP2PPlayer> PlayerCache;
	/** The state converted once for each change, and only when something asks for it. */
	mutable TSharedPtr<FJsonObject> CachedState;
	mutable FString CachedStateJson;
	mutable bool bCachedState = false;
	mutable bool bCachedStateJson = false;

	bool HasListener(int32 Kind) const;
	/** Whether an event of this kind can go to the game now (something is bound and nothing of its kind is waiting). */
	bool CanFireNow(int32 Kind) const;
	/** Fires now when something is bound to this kind of event (and nothing of its kind is waiting); otherwise keeps it. */
	void Deliver(int32 Kind, TFunction<void()> Fire);
	bool FlushHeldEvents(float DeltaTime);
	void StopFlushTicker();
	bool Fail(const FString& Error);
	bool Done(bool bOk, const std::string& Error);
	bool ParseData(const TCHAR* Call, const FString& Json, bool bObject, GameFuseMP::Value& OutValue);
};
