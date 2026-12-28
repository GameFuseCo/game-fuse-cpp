/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// GameFuse P2P Multiplayer core: a session (game-fuse-rails/multiplayer/P2P-CONTRACT.md).
//
// One player's game is the host and holds the shared state; the others are clients and talk
// only to the host. The session does the part that is the same however the players are
// connected: who is host, the frames of contract section 3, the shared state (JSON merge
// patch, RFC 7396) and the events. How frames travel is behind IP2PLink, which has two
// kinds: direct (GFP2PDirectLink, WebRTC data channels) and relay (GFP2PRelayLink, through
// the GameFuse multiplayer server).

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "GFMPRoom.h"
#include "GFMPValue.h"

namespace GameFuseMP {

namespace P2P {

/** One message's data, or the whole state, as JSON. */
const size_t MessageMaxBytes = 48 * 1024;
/** One whole frame as JSON text. A longer one is not sent, and one that arrives is dropped before it is parsed. */
const size_t FrameMaxBytes = 64 * 1024;
/** Messages kept for a message listener that has not been added yet. */
const size_t BufferedMessagesMax = 200;

/** JSON merge patch (RFC 7396): objects merge key by key, null removes a key, anything else (arrays included) replaces. */
Value MergePatch(const Value& Target, const Value& Patch);
/** The same, changing Target in place (nothing but the changed keys is copied). */
void MergePatchInto(Value& Target, const Value& Patch);

} // namespace P2P

struct FP2PPlayer
{
	/** The player's GameFuse user id. */
	int64_t Id = 0;
	std::string Name;
	int Seat = 0;
	/** The host itself, or a player the host has an open connection to. */
	bool bConnected = true;
	/** What the player joined with. */
	Value Options = Value::MakeObject();
};

struct FP2PLinkEvents
{
	/** Who the host is: when first known and whenever it changes. */
	std::function<void(int64_t HostId)> OnHost;
	std::function<void(const std::vector<FP2PPlayer>& Players)> OnPlayers;
	/** A frame (contract section 3: m, to, all, resync, s, d) from another player. */
	std::function<void(int64_t From, const Value& Frame)> OnFrame;
	/** On the host: this player can now be sent to, and needs the whole state. */
	std::function<void(int64_t PlayerId)> OnPeerReady;
	/** null, or { multiplayerGameRoundId, gameRoundIds }. */
	std::function<void(const Value& Round)> OnRound;
	std::function<void()> OnReconnecting;
	std::function<void()> OnReconnected;
	std::function<void(const std::string& Reason, const std::string& Detail)> OnClosed;
	/** On the host: Lock, Kick or End did not go through. Call: "lock" | "kick" | "end". The session stays open. */
	std::function<void(const std::string& Call, const std::string& Error)> OnCallFailed;
	/** On the host, direct only: this player was matched and is there, but their connection to the host has not opened in time. */
	std::function<void(const FP2PPlayer& Player)> OnConnectFailed;
};

/** How a session's frames travel, and the room it is in. */
class IP2PLink
{
public:

	virtual ~IP2PLink() = default;
	/** "direct" or "relay". */
	virtual std::string Transport() const = 0;
	virtual std::string Code() const = 0;
	virtual FP2PPlayer Me() const = 0;
	/** Starts reporting. Events for what is already known are called from inside Start. */
	virtual void Start(FP2PLinkEvents Events) = 0;
	/** True in a queue room nobody else has joined yet. */
	virtual bool IsWaitingInQueue() const = 0;
	/** On a client: whether a frame for the host can go out now. */
	virtual bool IsConnectedToHost() const = 0;
	/** Seconds on the link's clock (the scheduler's). */
	virtual double Now() const = 0;
	/** Sends a frame to one player (a client can only send to the host). False, with Error, only when the frame is too long to send. */
	virtual bool SendFrame(int64_t To, const Value& Frame, std::string* Error) = 0;
	/** On the host: sends a frame to every connected player but Except (0 = nobody left out). False, with Error, only when the frame is too long to send. */
	virtual bool BroadcastFrame(const Value& Frame, int64_t Except, std::string* Error) = 0;
	// On the host:
	virtual void Lock() = 0;
	virtual void Kick(int64_t PlayerId, const std::string& Reason) = 0;
	/** Results: an array of { userId, score?, place?, metadata? }. Closed 'ended' follows, or OnCallFailed("end"). */
	virtual void End(const Value& Results, const Value& Metadata) = 0;
	virtual void Leave() = 0;
};

/**
 * A P2P session you are in. Get one from FP2PClient::JoinQueue / CreateRoom / JoinRoom.
 * Use it on one thread (the one that drives the platform callbacks).
 */
class FP2PSession : public std::enable_shared_from_this<FP2PSession>
{
public:

	using FListenerId = uint64_t;
	using FPlayersListener = std::function<void(const std::vector<FP2PPlayer>& Players)>;
	using FHostListener = std::function<void(const FP2PPlayer& Host, bool bIsMe)>;
	using FMessageListener = std::function<void(const std::string& Type, const Value& Data, const FP2PPlayer& From)>;
	/** Patch is null when the whole state was replaced. */
	using FStateListener = std::function<void(const Value& State, const Value* Patch)>;
	using FRoundListener = std::function<void(const Value& Round)>;
	using FEventListener = std::function<void()>;
	using FClosedListener = std::function<void(const std::string& Reason, const std::string& Detail)>;
	/** Call: "lock" | "kick" | "end". */
	using FCallFailedListener = std::function<void(const std::string& Call, const std::string& Error)>;
	using FConnectFailedListener = std::function<void(const FP2PPlayer& Player)>;

	static std::shared_ptr<FP2PSession> Create(std::shared_ptr<IP2PLink> InLink);

	/** Internal: use Create. */
	explicit FP2PSession(std::shared_ptr<IP2PLink> InLink);
	~FP2PSession();

	FP2PSession(const FP2PSession&) = delete;
	FP2PSession& operator=(const FP2PSession&) = delete;

	/** The room's 6-character code. */
	std::string Code() const { return Link->Code(); }
	/** "direct" or "relay". */
	std::string Transport() const { return Link->Transport(); }
	const FP2PPlayer& Me() const { return MePlayer; }
	const std::vector<FP2PPlayer>& Players() const { return PlayerList; }
	/** The host player (Id 0 while it is not known yet). */
	FP2PPlayer Host() const { return PlayerFor(HostId); }
	bool IsHost() const { return bIsHost; }
	/** The shared state. Only the host changes it (SetState / UpdateState). */
	const Value& State() const { return *SharedState; }
	int64_t StateVersion() const { return Version; }
	/** null, or { multiplayerGameRoundId, gameRoundIds: { "<player id>": <game round id> } }. */
	const Value& Round() const { return RoundInfo; }
	bool IsReconnecting() const { return bReconnecting; }
	bool IsClosed() const { return bClosed; }

	/**
	 * Events. Each returns an id for Off. What arrived before the first listener of its
	 * kind was added (messages, up to 200; the host; the player list; the state; the round;
	 * closed) is handed to that listener when it is added.
	 *   players      (players)
	 *   host         (host, isMe) when the host is first known and whenever it changes
	 *   message      (type, data, from)
	 *   state        (state, patch) after every change, on the host too
	 *   round        (round)
	 *   reconnecting () lost the host; getting back or changing host
	 *   reconnected  ()
	 *   closed       (reason, detail): 'ended' | 'kicked' | 'left' | 'lost' | 'no_match'
	 *   call failed  (call, error) on the host: GameFuse did not take Lock, Kick or End
	 *                ("lock" | "kick" | "end"). The session stays open; call it again.
	 *   connect failed (player) on the host, direct only: the player was matched and has been
	 *                there for 20 seconds, but their direct connection to the host never opened
	 *                (a strict NAT or a VPN can block it). Once for a player; again only if they
	 *                connected later and then got stuck again. The session stays open.
	 */
	FListenerId OnPlayers(FPlayersListener Listener);
	FListenerId OnHost(FHostListener Listener);
	FListenerId OnMessage(FMessageListener Listener);
	FListenerId OnState(FStateListener Listener);
	FListenerId OnRound(FRoundListener Listener);
	FListenerId OnReconnecting(FEventListener Listener);
	FListenerId OnReconnected(FEventListener Listener);
	FListenerId OnClosed(FClosedListener Listener);
	FListenerId OnCallFailed(FCallFailedListener Listener);
	FListenerId OnConnectFailed(FConnectFailedListener Listener);
	void Off(FListenerId Id);

	/**
	 * Messages. Each returns false (with Error filled in) if Type is empty, Data is over
	 * 48 KB as JSON, or the whole frame (type and data) is over 64 KB; returns true but sends
	 * nothing after closing, and on a client while reconnecting.
	 */
	/** To the host (on the host: delivered to itself). */
	bool Send(const std::string& Type, const Value& Data, std::string* Error = nullptr);
	/** To one player. */
	bool SendTo(int64_t PlayerId, const std::string& Type, const Value& Data, std::string* Error = nullptr);
	/** To everyone else. */
	bool Broadcast(const std::string& Type, const Value& Data, std::string* Error = nullptr);

	// Host only: each returns false with Error "Only the host can ..." on a client.
	/** Replaces the whole state (a JSON object of at most 48 KB). */
	bool SetState(const Value& NewState, std::string* Error = nullptr);
	/** Changes part of the state: a JSON merge patch. */
	bool UpdateState(const Value& Patch, std::string* Error = nullptr);
	/** Nobody else may join. */
	bool Lock(std::string* Error = nullptr);
	bool Kick(int64_t PlayerId, const std::string& Reason, std::string* Error = nullptr);
	/**
	 * Saves the results to the game round and closes the session for everyone ('ended').
	 * Results: an array of { userId, score?, place?, metadata? }, or null. True means the call
	 * was started: 'closed' with 'ended' follows when GameFuse has saved it, or 'call failed'
	 * with "end" when it could not (the session then stays open and End can be called again).
	 */
	bool End(const Value& Results, const Value& Metadata, std::string* Error = nullptr);

	/** Leaves on purpose; this session closes with 'left'. When the host leaves, another player becomes host. */
	void Leave();

	/** Internal: the link (FP2PClient uses it). */
	const std::shared_ptr<IP2PLink>& GetLink() const { return Link; }

private:

	template <typename T>
	struct FListener
	{
		FListenerId Id;
		T Callback;
	};

	struct FHeldMessage
	{
		std::string Type;
		Value Data;
		FP2PPlayer From;
	};

	std::shared_ptr<IP2PLink> Link;
	FP2PPlayer MePlayer;
	std::vector<FP2PPlayer> PlayerList;
	int64_t HostId = 0;
	bool bIsHost = false;
	// Shared so a listener that is reading the state keeps its copy when the state changes under it.
	std::shared_ptr<Value> SharedState = std::make_shared<Value>(Value::MakeObject());
	/** On the host: the state as JSON is at most this long (so a small patch needs no measuring of the whole state). */
	size_t StateBytesBound = 2;
	int64_t Version = 0;
	double LastResyncAt = -1000;
	Value RoundInfo;
	bool bReconnecting = false;
	bool bClosed = false;
	std::string ClosedReason;
	std::string ClosedDetail;

	std::vector<FListener<FPlayersListener>> PlayersListeners;
	std::vector<FListener<FHostListener>> HostListeners;
	std::vector<FListener<FMessageListener>> MessageListeners;
	std::vector<FListener<FStateListener>> StateListeners;
	std::vector<FListener<FRoundListener>> RoundListeners;
	std::vector<FListener<FEventListener>> ReconnectingListeners;
	std::vector<FListener<FEventListener>> ReconnectedListeners;
	std::vector<FListener<FClosedListener>> ClosedListeners;
	std::vector<FListener<FCallFailedListener>> CallFailedListeners;
	std::vector<FListener<FConnectFailedListener>> ConnectFailedListeners;
	FListenerId NextListenerId = 1;

	// Kept for the first listener of each kind.
	std::vector<FHeldMessage> UnheardMessages;
	bool bUnheardPlayers = false;
	bool bUnheardHost = false;
	bool bUnheardState = false;
	bool bUnheardRound = false;
	bool bUnheardClosed = false;

	void Start();
	FP2PPlayer PlayerFor(int64_t Id) const;
	bool CheckMessage(const char* Call, const std::string& Type, const Value& Data, std::string* Error) const;
	bool CheckHost(const char* What, std::string* Error) const;

	void HandleHost(int64_t NewHostId);
	void HandlePlayers(const std::vector<FP2PPlayer>& Players);
	void HandleFrame(int64_t From, const Value& Frame);
	void HandlePeerReady(int64_t PlayerId);
	void HandleRound(const Value& Round);
	void HandleClosed(const std::string& Reason, const std::string& Detail);
	void HandleCallFailed(const std::string& Call, const std::string& Error);
	void HandleConnectFailed(const FP2PPlayer& Player);
	/** The state to change in place (a copy first when a listener is reading it). */
	Value& MutableState();

	void EmitMessage(const std::string& Type, const Value& Data, int64_t From);
	void EmitState(const Value* Patch);
};

} // namespace GameFuseMP
