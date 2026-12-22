/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonValue.h"

#include "GameFuseMultiplayerTypes.generated.h"

class UGameFuseRoom;

/** A player in a multiplayer room. */
USTRUCT(BlueprintType, Category = "GameFuse|Multiplayer")
struct GAMEFUSE_API FGFMultiplayerPlayer
{
	GENERATED_BODY()

	/** The player's GameFuse user id */
	UPROPERTY(BlueprintReadOnly, Category = "GameFuse|Multiplayer")
	int64 Id = 0;

	/** The player's GameFuse username */
	UPROPERTY(BlueprintReadOnly, Category = "GameFuse|Multiplayer")
	FString Name;

	/** Seat number in the room: 0, 1, 2... (the lowest free seat when they joined) */
	UPROPERTY(BlueprintReadOnly, Category = "GameFuse|Multiplayer")
	int32 Seat = 0;

	/** False while the player's connection is down and the room is holding their seat */
	UPROPERTY(BlueprintReadOnly, Category = "GameFuse|Multiplayer")
	bool bConnected = true;
};

/** Why a multiplayer call failed. */
USTRUCT(BlueprintType, Category = "GameFuse|Multiplayer")
struct GAMEFUSE_API FGFMultiplayerError
{
	GENERATED_BODY()

	/** What went wrong, in words (empty when nothing did) */
	UPROPERTY(BlueprintReadOnly, Category = "GameFuse|Multiplayer")
	FString Message;

	/** From matchmaking: "no_match" | "rejected" | "cancelled" | "busy"; otherwise empty */
	UPROPERTY(BlueprintReadOnly, Category = "GameFuse|Multiplayer")
	FString Code;

	/** The HTTP status when a server answered with an error, else 0 */
	UPROPERTY(BlueprintReadOnly, Category = "GameFuse|Multiplayer")
	int32 Status = 0;
};

// ---- Room events (bind in Blueprints or with AddDynamic) ----

/** A message from room code: its type and its data as JSON text */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FGFRoomMessageEvent, const FString&, Type, const FString&, DataJson);

/** The player list changed */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGFRoomPlayersEvent, const TArray<FGFMultiplayerPlayer>&, Players);

/** Reconnecting / Reconnected */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FGFRoomEvent);

/** The room closed. Reason: "left" | "ended" | "kicked" | "lost" | "error" | "no_match". Detail: room code's words, if any */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FGFRoomClosedEvent, const FString&, Reason, const FString&, Detail);

/** C++ only: a message with its data as a JSON value (null when there is none) */
DECLARE_MULTICAST_DELEGATE_TwoParams(FGFRoomMessageNative, const FString& /*Type*/, const TSharedPtr<FJsonValue>& /*Data*/);

/** C++ twins of the room events above: bind with AddLambda / AddUObject, no UFUNCTION needed */
DECLARE_MULTICAST_DELEGATE_OneParam(FGFRoomPlayersNative, const TArray<FGFMultiplayerPlayer>& /*Players*/);
DECLARE_MULTICAST_DELEGATE(FGFRoomEventNative);
DECLARE_MULTICAST_DELEGATE_TwoParams(FGFRoomClosedNative, const FString& /*Reason*/, const FString& /*Detail*/);

// ---- Callbacks ----

/** C++: sign-in finished */
DECLARE_DELEGATE_TwoParams(FGFMultiplayerCallback, bool /*bSuccess*/, const FGFMultiplayerError& /*Error*/);

/** C++: a join / create / resume finished. Room is null on failure (and for a Resume with nothing to resume, where Error is empty) */
DECLARE_DELEGATE_ThreeParams(FGFMultiplayerJoinCallback, bool /*bSuccess*/, UGameFuseRoom* /*Room*/, const FGFMultiplayerError& /*Error*/);

/** Blueprint: sign-in finished */
DECLARE_DYNAMIC_DELEGATE_TwoParams(FBP_GFMultiplayerCallback, bool, bSuccess, const FGFMultiplayerError&, Error);

/** Blueprint: a join / create / resume finished */
DECLARE_DYNAMIC_DELEGATE_ThreeParams(FBP_GFMultiplayerJoinCallback, bool, bSuccess, UGameFuseRoom*, Room, const FGFMultiplayerError&, Error);
