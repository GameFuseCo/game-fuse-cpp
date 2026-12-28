/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// GameFuse Multiplayer core: a room (the C++ twin of GameFuseRoom in the browser client,
// game-fuse-rails/multiplayer/client/gamefuse-multiplayer.js).

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "GFMPTransport.h"
#include "GFMPValue.h"

namespace GameFuseMP {

/** Why a join, resume or sign-in failed. */
struct FError
{
	std::string Message;
	/** 'no_match' | 'rejected' | 'cancelled' | 'busy' from matchmaking, else empty. */
	std::string Code;
	/** HTTP status when the server answered with an error, else 0. */
	int Status = 0;

	bool IsSet() const { return !Message.empty(); }
};

struct FPlayer
{
	/** The player's GameFuse user id. */
	int64_t Id = 0;
	std::string Name;
	int Seat = 0;
	bool bConnected = true;
	/** What the player joined with. Only a relay room (P2P Multiplayer) lists it; null otherwise. */
	Value Options;
};

/** Retry timing for getting back into a room after a dropped connection. */
namespace Reconnect {

/** Seconds to wait before each try; the last value repeats. */
const double RetrySeconds[] = {0.5, 1, 2, 3, 4, 5};
const int RetrySecondsCount = 6;
/** The server can take a few seconds to notice a silent connection; keep trying this much longer than reconnectSeconds. */
const double ServerNoticeSeconds = 6;
/** How long to wait for the room's hello after connecting. */
const double HelloTimeoutSeconds = 10;
/** How long one socket connection may take before it counts as a failed try. */
const double ConnectTimeoutSeconds = 10;
/** Messages kept for a message listener that has not been added yet. */
const size_t BufferedMessagesMax = 200;
/** The host drops bigger messages. */
const size_t MessageMaxBytes = 4096;

/** The wait before try number Attempt (0-based). */
double DelayFor(int Attempt);

/**
 * The waits the client goes through for a room that holds seats ReconnectSeconds:
 * it stops before a wait that would end after ReconnectSeconds + ServerNoticeSeconds.
 * (Assumes each try fails at once; real tries take time, so there may be fewer.)
 */
std::vector<double> Schedule(double ReconnectSeconds);

} // namespace Reconnect

/** Shared by a client and its rooms. */
struct FSessionContext
{
	FPlatform Platform;
	std::string SessionKey; // gamefuse.room.<gameId>
	bool bAutoReconnect = true;

	void Log(const std::string& Line) const
	{
		if (Platform.Log) {
			Platform.Log(Line);
		}
	}
};

/** Small URL helpers (exposed for tests). */
namespace Url {

/** "ws://host:1/x" -> "http://host:1/x", "wss://..." -> "https://..." (http(s) is left alone). */
std::string ToHttp(const std::string& HostUrl);
/** "http://host:1/x/y" -> "http://host:1". */
std::string Origin(const std::string& AnyUrl);
/** The room socket address for a Colyseus seat reservation. */
std::string RoomSocket(const std::string& HostUrl, const Value& Reservation, const std::string& ReconnectionToken);

} // namespace Url

/**
 * A room you are in. Get one from FClient::JoinQueue / CreateRoom / JoinRoom / Resume.
 * Use it on one thread (the one that drives the platform callbacks).
 */
class FRoom : public std::enable_shared_from_this<FRoom>
{
public:

	using FListenerId = uint64_t;
	using FMessageListener = std::function<void(const std::string& Type, const Value& Data)>;
	using FPlayersListener = std::function<void(const std::vector<FPlayer>& Players)>;
	using FEventListener = std::function<void()>;
	using FClosedListener = std::function<void(const std::string& Reason, const std::string& Detail)>;

	/** Internal: made by FClient. */
	FRoom(std::shared_ptr<FSessionContext> InContext, std::string InHostUrl);
	~FRoom();

	FRoom(const FRoom&) = delete;
	FRoom& operator=(const FRoom&) = delete;

	/** The room's 6-character code (set for queue rooms too). */
	const std::string& Code() const { return RoomCode; }
	/** This player: id, name, seat. */
	const FPlayer& Me() const { return MePlayer; }
	/** The latest player list. */
	const std::vector<FPlayer>& Players() const { return PlayerList; }
	/** How long the room holds a seat after a drop (from the room code's config). */
	int ReconnectSeconds() const { return RoomReconnectSeconds; }
	bool IsReconnecting() const { return bReconnecting; }
	bool IsClosed() const { return bClosed; }
	/** The Colyseus "roomId:token" used to get back in (changes on every connect). */
	const std::string& ReconnectionToken() const;

	/**
	 * Events. Each returns an id for Off. Messages that arrive before the first message
	 * listener is added are kept (up to 200) and handed to it when it is added; a players
	 * listener is called at once with the latest list, if there is one.
	 *   message      (type, data)
	 *   players      (players) whenever the list changes
	 *   reconnecting ()  this player's connection dropped; retrying
	 *   reconnected  ()
	 *   closed       (reason, detail): 'left' | 'ended' | 'kicked' | 'lost' | 'error' | 'no_match'
	 */
	FListenerId OnMessage(FMessageListener Listener);
	FListenerId OnPlayers(FPlayersListener Listener);
	FListenerId OnReconnecting(FEventListener Listener);
	FListenerId OnReconnected(FEventListener Listener);
	FListenerId OnClosed(FClosedListener Listener);
	void Off(FListenerId Id);

	/**
	 * Sends a message to the room code's message(room, player, type, data). Returns false
	 * (with Error filled in) if Type is empty or the message is over 4 KB; returns true but
	 * sends nothing while reconnecting or after closing, like the browser client.
	 */
	bool Send(const std::string& Type, const Value& Data, std::string* Error = nullptr);

	/** The biggest message Send takes, in bytes (4 KB; the relay setup of P2P Multiplayer raises it). */
	void SetMessageMaxBytes(size_t Bytes) { MessageMaxBytes = Bytes; }

	/** Leaves on purpose. Room code hears playerLeft(..., 'quit'); this room closes with 'left'. */
	void Leave();

	// ---- internal (FClient) -------------------------------------------------------------

	using FEnterDone = std::function<void(const FError& Error)>;

	/** Connects with a seat reservation and waits for hello. */
	void Enter(const Value& Reservation, FEnterDone Done);
	/** Asks the host for a seat with a saved "roomId:token", connects, waits for hello. RoomGone: the room no longer exists. */
	void EnterWithToken(const std::string& Token, std::function<void(const FError& Error, bool bRoomGone)> Done);

private:

	struct FLink;
	template <typename T>
	struct FListener
	{
		FListenerId Id;
		T Callback;
	};

	std::shared_ptr<FSessionContext> Context;
	std::string HostUrl;

	std::string RoomCode;
	FPlayer MePlayer;
	std::vector<FPlayer> PlayerList;
	bool bHasPlayers = false;
	int RoomReconnectSeconds = 0;
	bool bReconnecting = false;
	bool bClosed = false;
	bool bReady = false;
	size_t MessageMaxBytes = Reconnect::MessageMaxBytes;
	std::string CloseDetail;
	std::string ByeReason; // from the server's "bye": why it is about to close the socket
	std::string SavedToken; // "roomId:token" of the latest connection

	std::shared_ptr<FLink> Current; // the socket carrying this room (null while between sockets)
	std::shared_ptr<FLink> Pending; // a socket still connecting

	std::vector<FListener<FMessageListener>> MessageListeners;
	std::vector<FListener<FPlayersListener>> PlayersListeners;
	std::vector<FListener<FEventListener>> ReconnectingListeners;
	std::vector<FListener<FEventListener>> ReconnectedListeners;
	std::vector<FListener<FClosedListener>> ClosedListeners;
	FListenerId NextListenerId = 1;
	std::vector<std::pair<std::string, Value>> UnheardMessages;

	// Join / resume in progress (holds this room alive until it is handed over).
	std::shared_ptr<FRoom> KeepAlive;
	FEnterDone EnterDone;
	uint64_t HelloTimer = 0;

	// Reconnecting.
	double GiveUpAt = 0;
	int Attempt = 0;
	uint64_t RetryTimer = 0;
	std::shared_ptr<IHttpCall> ReconnectCall;

	using FLinkJoined = std::function<void(bool bJoined, const std::string& Problem)>;

	void ConnectLink(const Value& Reservation, const std::string& ReconnectTokenPart, FLinkJoined Joined);
	void RequestSeat(const std::string& Token, std::function<void(bool bOk, const Value& Reservation, bool bRoomGone)> Done);
	void HandleFrame(const std::shared_ptr<FLink>& Link, const std::vector<uint8_t>& Bytes);
	void HandleLinkClosed(const std::shared_ptr<FLink>& Link, int Code, const std::string& Reason);
	void HandleRoomData(const std::string& Type, const Value& Data);
	void WaitForHello();
	void FinishEnter(const FError& Error);
	void SocketClosed(int Code);
	void StartReconnecting();
	void ScheduleNextTry();
	void TryReconnect();
	void Close(const std::string& Reason);
	void SaveSession();
	void ClearSession();
	void SendRaw(const std::vector<uint8_t>& Bytes);
	void DropLink(std::shared_ptr<FLink>& Link, bool bSayLeaving);
	void CancelTimer(uint64_t& TimerId);

	void EmitMessage(const std::string& Type, const Value& Data);
	void EmitPlayers();
	void EmitSimple(const std::vector<FListener<FEventListener>>& Listeners);
	void EmitClosed(const std::string& Reason, const std::string& Detail);
};

} // namespace GameFuseMP
