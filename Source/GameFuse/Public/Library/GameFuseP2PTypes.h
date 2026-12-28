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
#include "Dom/JsonValue.h"

#include "Library/GameFuseMultiplayerTypes.h"

#include "GameFuseP2PTypes.generated.h"

class UGameFuseP2PSession;

/** A player in a P2P session. */
USTRUCT(BlueprintType, Category = "GameFuse|P2P Multiplayer")
struct GAMEFUSE_API FGFP2PPlayer
{
	GENERATED_BODY()

	/** The player's GameFuse user id */
	UPROPERTY(BlueprintReadOnly, Category = "GameFuse|P2P Multiplayer")
	int64 Id = 0;

	/** The player's GameFuse username */
	UPROPERTY(BlueprintReadOnly, Category = "GameFuse|P2P Multiplayer")
	FString Name;

	/** Seat number in the room: 0, 1, 2... (the lowest free seat when they joined) */
	UPROPERTY(BlueprintReadOnly, Category = "GameFuse|P2P Multiplayer")
	int32 Seat = 0;

	/** True for the host itself, and for a player the host has an open connection to */
	UPROPERTY(BlueprintReadOnly, Category = "GameFuse|P2P Multiplayer")
	bool bConnected = true;

	/** What the player joined with, as JSON text, e.g. {"skin":"red"}. Every player's options are here, on the P2P setup and on the relay setup. */
	UPROPERTY(BlueprintReadOnly, Category = "GameFuse|P2P Multiplayer")
	FString OptionsJson = TEXT("{}");

	/** C++: the same options as a JSON object */
	TSharedPtr<FJsonObject> Options;
};

/** How to join: the room size, the client version and this player's options. */
USTRUCT(BlueprintType, Category = "GameFuse|P2P Multiplayer")
struct GAMEFUSE_API FGFP2PJoinOptions
{
	GENERATED_BODY()

	/** How many players the room holds: 2 to 16 (relay setup: up to 32). Join Room does not use it. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "GameFuse|P2P Multiplayer")
	int32 MaxPlayers = 2;

	/** Join Queue: only players with the same client version are matched. Empty = the one from Set Client Version. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "GameFuse|P2P Multiplayer")
	FString ClientVersion;

	/** What the other players see as this player's options: a JSON object as text, e.g. {"skin":"red"} (at most 4 KB). Empty = {}. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "GameFuse|P2P Multiplayer")
	FString OptionsJson;

	/** C++: the options as a JSON object. Used instead of OptionsJson when set. */
	TSharedPtr<FJsonObject> Options;
};

/** The game round GameFuse made for a P2P session (when the second player joined). */
USTRUCT(BlueprintType, Category = "GameFuse|P2P Multiplayer")
struct GAMEFUSE_API FGFP2PRound
{
	GENERATED_BODY()

	/** False until there is a round (a session with one player has none) */
	UPROPERTY(BlueprintReadOnly, Category = "GameFuse|P2P Multiplayer")
	bool bHasRound = false;

	/** The multiplayer game round all players share */
	UPROPERTY(BlueprintReadOnly, Category = "GameFuse|P2P Multiplayer")
	int64 MultiplayerGameRoundId = 0;

	/** Each player's own game round: player id -> game round id */
	UPROPERTY(BlueprintReadOnly, Category = "GameFuse|P2P Multiplayer")
	TMap<int64, int64> GameRoundIds;
};

/** One player's result, for End. */
USTRUCT(BlueprintType, Category = "GameFuse|P2P Multiplayer")
struct GAMEFUSE_API FGFP2PResult
{
	GENERATED_BODY()

	/** The player's GameFuse user id */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "GameFuse|P2P Multiplayer")
	int64 UserId = 0;

	/** The player's score. Saved only when Has Score is true. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "GameFuse|P2P Multiplayer")
	float Score = 0.0f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "GameFuse|P2P Multiplayer")
	bool bHasScore = true;

	/** The player's place: 1 for first. 0 = not given. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "GameFuse|P2P Multiplayer")
	int32 Place = 0;

	/** Anything else to save with the player's game round: JSON text. Empty = none. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "GameFuse|P2P Multiplayer")
	FString MetadataJson;
};

/** A STUN or TURN server for direct connections (only needed to use your own instead of the ones GameFuse gives). */
USTRUCT(BlueprintType, Category = "GameFuse|P2P Multiplayer")
struct GAMEFUSE_API FGFP2PIceServer
{
	GENERATED_BODY()

	/** For example stun:stun.example.com:3478 or turn:turn.example.com:3478 */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "GameFuse|P2P Multiplayer")
	TArray<FString> Urls;

	/** For a TURN server */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "GameFuse|P2P Multiplayer")
	FString Username;

	/** For a TURN server */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "GameFuse|P2P Multiplayer")
	FString Credential;
};

// ---- Session events (bind in Blueprints or with AddDynamic) ----

/** The player list changed */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGFP2PPlayersEvent, const TArray<FGFP2PPlayer>&, Players);

/** The host is known, or changed. bIsMe: this player's game is the host now */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FGFP2PHostEvent, const FGFP2PPlayer&, Host, bool, bIsMe);

/** A message from another player (or, on the host, from itself): its type, its data as JSON text, and who sent it */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FGFP2PMessageEvent, const FString&, Type, const FString&, DataJson, const FGFP2PPlayer&, From);

/** The shared state changed. StateJson: the whole state. PatchJson: only what changed (empty when the whole state was replaced) */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FGFP2PStateEvent, const FString&, StateJson, const FString&, PatchJson);

/** The game round was made, or a player was added to it */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGFP2PRoundEvent, const FGFP2PRound&, Round);

/** End did not go through: GameFuse did not save the results, and the session is still open. Error says why, in words */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGFP2PEndFailedEvent, const FString&, Error);

/** On the host: a player was matched but could not connect to the host's game (a strict NAT or a VPN can block direct connections) */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGFP2PConnectFailedEvent, const FGFP2PPlayer&, Player);

// (Reconnecting / Reconnected use FGFRoomEvent; Closed uses FGFRoomClosedEvent, from GameFuseMultiplayerTypes.h.)

/** C++ twins of the events above: bind with AddLambda / AddUObject, no UFUNCTION needed */
DECLARE_MULTICAST_DELEGATE_OneParam(FGFP2PPlayersNative, const TArray<FGFP2PPlayer>& /*Players*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FGFP2PHostNative, const FGFP2PPlayer& /*Host*/, bool /*bIsMe*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FGFP2PMessageNative, const FString& /*Type*/, const TSharedPtr<FJsonValue>& /*Data*/, const FGFP2PPlayer& /*From*/);
/** Patch is null when the whole state was replaced */
DECLARE_MULTICAST_DELEGATE_TwoParams(FGFP2PStateNative, const TSharedPtr<FJsonObject>& /*State*/, const TSharedPtr<FJsonObject>& /*Patch*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FGFP2PRoundNative, const FGFP2PRound& /*Round*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FGFP2PEndFailedNative, const FString& /*Error*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FGFP2PConnectFailedNative, const FGFP2PPlayer& /*Player*/);

// ---- Callbacks ----

/** C++: a join finished. Session is null on failure; Error.Code says why ("not_found", "full", "wrong_setup", "no_direct", "cancelled"...) */
DECLARE_DELEGATE_ThreeParams(FGFP2PJoinCallback, bool /*bSuccess*/, UGameFuseP2PSession* /*Session*/, const FGFMultiplayerError& /*Error*/);

/** Blueprint: a join finished */
DECLARE_DYNAMIC_DELEGATE_ThreeParams(FBP_GFP2PJoinCallback, bool, bSuccess, UGameFuseP2PSession*, Session, const FGFMultiplayerError&, Error);
