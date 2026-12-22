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

#include "Library/GameFuseMultiplayerTypes.h"

#include <memory>

#include "GameFuseRoom.generated.h"

namespace GameFuseMP {
class FRoom;
}

/** Internal: a message kept until something listens. */
struct FGFHeldRoomMessage
{
	FString Type;
	FString DataJson;
	TSharedPtr<FJsonValue> Data;
};

/**
 * A multiplayer room you are in. Get one from UGameFuseMultiplayer (Join Queue, Create Room,
 * Join Room, Resume). Bind its events, Send messages, and Leave when done.
 *
 * Messages that arrive before anything is bound to OnMessage / OnMessageNative are kept (up
 * to 200) and delivered once something is bound, so nothing is lost between joining and
 * binding. All events fire on the game thread.
 */
UCLASS(BlueprintType, Category = "GameFuse|Multiplayer")
class GAMEFUSE_API UGameFuseRoom : public UObject
{
	GENERATED_BODY()

public:

	/** A message from room code (room.send / room.broadcast): its type and its data as JSON text */
	UPROPERTY(BlueprintAssignable, Category = "GameFuse|Multiplayer")
	FGFRoomMessageEvent OnMessage;

	/** The player list changed (someone joined, dropped, came back or left) */
	UPROPERTY(BlueprintAssignable, Category = "GameFuse|Multiplayer")
	FGFRoomPlayersEvent OnPlayers;

	/** This player's connection dropped; the plugin is trying to get back in */
	UPROPERTY(BlueprintAssignable, Category = "GameFuse|Multiplayer")
	FGFRoomEvent OnReconnecting;

	/** Back in after a drop */
	UPROPERTY(BlueprintAssignable, Category = "GameFuse|Multiplayer")
	FGFRoomEvent OnReconnected;

	/** The room closed for this player: "left" | "ended" | "kicked" | "lost" | "error" | "no_match" */
	UPROPERTY(BlueprintAssignable, Category = "GameFuse|Multiplayer")
	FGFRoomClosedEvent OnClosed;

	/** C++: a message with its data as an FJsonValue */
	FGFRoomMessageNative OnMessageNative;

	/** C++: the player list changed. Fires at the same moment as OnPlayers; takes a lambda (AddLambda). */
	FGFRoomPlayersNative OnPlayersNative;

	/** C++: this player's connection dropped. Fires at the same moment as OnReconnecting. */
	FGFRoomEventNative OnReconnectingNative;

	/** C++: back in after a drop. Fires at the same moment as OnReconnected. */
	FGFRoomEventNative OnReconnectedNative;

	/** C++: the room closed for this player (Reason, Detail). Fires at the same moment as OnClosed. */
	FGFRoomClosedNative OnClosedNative;

	/** The room's 6-character code (share it so friends can Join Room) */
	UFUNCTION(BlueprintPure, Category = "GameFuse|Multiplayer")
	FString GetCode() const;

	/** This player: id, name, seat */
	UFUNCTION(BlueprintPure, Category = "GameFuse|Multiplayer")
	FGFMultiplayerPlayer GetMe() const;

	/** The latest player list */
	UFUNCTION(BlueprintPure, Category = "GameFuse|Multiplayer")
	TArray<FGFMultiplayerPlayer> GetPlayers() const;

	/** How long the room holds a seat after a dropped connection (seconds) */
	UFUNCTION(BlueprintPure, Category = "GameFuse|Multiplayer")
	int32 GetReconnectSeconds() const;

	UFUNCTION(BlueprintPure, Category = "GameFuse|Multiplayer")
	bool IsReconnecting() const;

	UFUNCTION(BlueprintPure, Category = "GameFuse|Multiplayer")
	bool IsClosed() const;

	/**
	 * Sends a message to the room code's message(room, player, type, data).
	 * @param Type Non-empty message type, e.g. "move"
	 * @param DataJson The data as JSON text, e.g. {"x":1}. Empty = null.
	 * @return False if Type is empty, DataJson is not valid JSON, or the message is over 4 KB.
	 *         (While reconnecting nothing is sent, and this returns true.)
	 */
	UFUNCTION(BlueprintCallable, DisplayName = "Send (JSON)", Category = "GameFuse|Multiplayer")
	bool SendJson(const FString& Type, const FString& DataJson);

	/** C++: sends a message with any JSON value as its data (nullptr = null). */
	bool Send(const FString& Type, const TSharedPtr<FJsonValue>& Data);

	/** C++: sends a message with a JSON object as its data. */
	bool SendObject(const FString& Type, const TSharedPtr<FJsonObject>& Data);

	/** Leaves on purpose: room code hears playerLeft(..., "quit"), then OnClosed fires with "left". */
	UFUNCTION(BlueprintCallable, Category = "GameFuse|Multiplayer")
	void Leave();

	/** Internal: wraps a core room (called by UGameFuseMultiplayer). */
	void Init(std::shared_ptr<GameFuseMP::FRoom> InRoom);

	/** Fired once when the room closes (UGameFuseMultiplayer uses it to stop keeping the room alive). */
	DECLARE_MULTICAST_DELEGATE_OneParam(FGFRoomClosedInternal, UGameFuseRoom*);
	FGFRoomClosedInternal OnClosedInternal;

	virtual void BeginDestroy() override;

private:

	std::shared_ptr<GameFuseMP::FRoom> Room;

	TArray<FGFHeldRoomMessage> HeldMessages;
	FTSTicker::FDelegateHandle FlushTicker;

	bool HasMessageListeners() const;
	void DeliverMessage(const FGFHeldRoomMessage& Message);
	bool FlushHeldMessages(float DeltaTime);
	void StopFlushTicker();
};
