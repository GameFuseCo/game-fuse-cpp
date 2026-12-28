/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// GameFuse P2P Multiplayer core: the direct link (P2P-CONTRACT.md sections 1 and 2).
//
// The room lives in GameFuse (the /api/v3/p2p routes); this link calls the room's `sync`
// (which carries the connection messages) while players are still connecting, and connects
// the players with IP2PPeer: each client has one connection, to the host. The client offers,
// the host answers. Once everyone is connected and the room is locked, nobody calls GameFuse
// until a connection drops.

#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "GFMPTransport.h"
#include "GFMPValue.h"
#include "GFP2PPeer.h"
#include "GFP2PSession.h"

namespace GameFuseMP {

struct FP2PDirectConfig
{
	std::string ApiUrl;
	std::string AuthToken;
	std::vector<FP2PIceServer> IceServers;
	/** How often to sync: while a player is not connected yet; as the host of a room that still takes players. (Not at all once everyone is connected and the room is locked.) */
	double FastSeconds = 1;
	double OpenSeconds = 2;
	/** End: how many times GameFuse is asked before the game is told it failed. */
	int EndTries = 3;
	/** A queue session still alone after this long leaves and closes with 'no_match'. */
	double NoMatchSeconds = 180;
	/** A channel not open this long after the offer: offer again. */
	double OfferSeconds = 15;
	/** Offers in a row before giving up with 'lost'. */
	int OfferTries = 3;
	/** Not connected again this long after losing the host: 'lost'. */
	double LostSeconds = 30;
	/** How long a connection may stay 'disconnected' before it counts as lost. */
	double DisconnectedSeconds = 5;
	/** On the host: a player who is in the room and there this long with no open connection to the host is reported (connect failed). */
	double ConnectFailedSeconds = 20;
};

class FP2PDirectLink : public IP2PLink, public std::enable_shared_from_this<FP2PDirectLink>
{
public:

	/** Room: the room object GameFuse answered the join with. */
	FP2PDirectLink(FPlatform InPlatform, FP2PDirectConfig InConfig, const Value& Room);
	~FP2PDirectLink() override;

	std::string Transport() const override { return "direct"; }
	std::string Code() const override { return RoomCode; }
	FP2PPlayer Me() const override { return MePlayer; }
	void Start(FP2PLinkEvents InEvents) override;
	bool IsConnectedToHost() const override { return bHost || bHostOpen; }
	double Now() const override { return Platform.Scheduler ? Platform.Scheduler->Now() : 0.0; }
	bool SendFrame(int64_t To, const Value& Frame, std::string* Error) override;
	bool BroadcastFrame(const Value& Frame, int64_t Except, std::string* Error) override;
	void Lock() override;
	void Kick(int64_t PlayerId, const std::string& Reason) override;
	void End(const Value& Results, const Value& Metadata) override;
	void Leave() override;

	bool IsWaitingInQueue() const override { return bQueue && !bMatched && !bClosed; }
	int64_t Epoch() const { return RoomEpoch; }

private:

	struct FPeerSlot
	{
		std::shared_ptr<IP2PPeer> Peer;
		bool bOpen = false;
		bool bAnswered = false;
		bool bResend = false; // a send to this client failed: it gets the whole state on the next tick
		bool bResending = false;
		bool bFailedAgain = false;
		uint64_t DisconnectTimer = 0;
		uint64_t CloseTimer = 0;
	};

	FPlatform Platform;
	FP2PDirectConfig Config;
	FP2PLinkEvents Events;

	int64_t RoomId = 0;
	std::string RoomCode;
	FP2PPlayer MePlayer;
	bool bQueue = false;
	bool bMatched = false;
	std::string RoomStatus;
	int64_t RoomEpoch = 0;
	int64_t HostId = 0;
	Value RoomPlayers = Value::MakeArray(); // as GameFuse lists them
	Value RoundRaw; // the round as GameFuse names it (what the `round` frame carries)
	Value RoundInfo;

	bool bStarted = false;
	bool bClosed = false;
	bool bHost = false;

	// As a client: the one connection, to the host.
	std::shared_ptr<FPeerSlot> HostSlot;
	bool bHostOpen = false;
	bool bEverOpen = false;
	bool bLost = false; // lost the host; getting back or changing host
	int64_t LostEpoch = -1; // the epoch of the host this player lost (what host_lost is about)
	int Tries = 0;
	std::string OfferId; // the newest offer's id: only its answer is taken
	uint64_t OfferTimer = 0;
	uint64_t LostTimer = 0;
	std::string ByeReason;
	std::vector<std::string> Waiting; // frames sent before the first connection opened
	bool bHavePlayersFrame = false;

	// As the host: one connection for each client.
	std::map<int64_t, std::shared_ptr<FPeerSlot>> Clients;
	std::string LastPlayersJson;
	uint64_t ResendTimer = 0;
	/** A player whose connection to this host is not open: the timer that reports them, and whether they were reported. */
	struct FConnectWatch
	{
		uint64_t Timer = 0;
		bool bReported = false; // stays true until their connection opens
	};
	std::map<int64_t, FConnectWatch> ConnectWatches;
	bool bEnding = false;
	int EndTried = 0;
	uint64_t EndTimer = 0;

	// Sync.
	Value OutSignals = Value::MakeArray();
	Value SentSignals = Value::MakeArray(); // in the call that is out now; put back if it fails
	std::string SentConnected; // the connected list in the call that is out now
	std::string AckedConnected; // the connected list GameFuse last answered
	bool bConnectedAcked = false;
	double FailingSince = -1; // when sync calls began to fail in a row
	std::shared_ptr<IHttpCall> SyncCall;
	bool bSyncAgain = false;
	uint64_t SyncTimer = 0;
	uint64_t NoMatchTimer = 0;

	void Log(const std::string& Line) const;
	std::string RoomUrl(const char* Action) const;
	void Post(const char* Action, const Value& Body, FHttpDone Done);
	void CancelTimer(uint64_t& TimerId);

	void ApplyRoom(const Value& Room);
	void HostChanged(int64_t NewHostId, int64_t NewEpoch);
	std::vector<FP2PPlayer> BuildPlayers() const;
	void ReportPlayers();
	bool IsInRoom(int64_t PlayerId) const;

	bool NeedsSync() const;
	Value ConnectedList() const;
	void SetRound(const Value& Raw);
	double SyncEvery() const;
	void ScheduleSync();
	void SyncNow();
	void HandleSyncAnswer(const FHttpResponse& Response);
	void HandleSignal(int64_t From, const Value& Data);
	void QueueSignal(int64_t To, Value Data);

	// client side
	void StartOffer();
	void DropHostSlot();
	void HostChannelOpened(const std::shared_ptr<FPeerSlot>& Slot);
	void HostChannelClosed(const std::shared_ptr<FPeerSlot>& Slot);
	void HostChannelMessage(const std::shared_ptr<FPeerSlot>& Slot, const std::string& Text);
	void BeginLost();
	void EndLost();

	// host side
	void AnswerOffer(int64_t From, const std::string& Sdp, const Value& OfferIdValue);
	void DropClient(int64_t PlayerId);
	void ClientLost(int64_t PlayerId);
	bool SendToClient(const std::shared_ptr<FPeerSlot>& Slot, const std::string& Text);
	void ResendNow();
	void PostEnd(const Value& Body);
	void CallFailed(const char* Call, const std::string& Error);
	void DropAllClients();
	void WatchConnects();
	void StopConnectWatches();
	void ConnectFailed(int64_t PlayerId);

	void DropSlot(const std::shared_ptr<FPeerSlot>& Slot);
	void WatchDisconnect(const std::shared_ptr<FPeerSlot>& Slot, bool bDisconnected, std::function<void()> Lost);
	void Close(const std::string& Reason, const std::string& Detail);
};

/** Reads `ice_servers` from GET /api/v3/p2p/config (also takes a single url as a string). */
std::vector<FP2PIceServer> ReadIceServers(const Value& List);

/** Room round { multiplayer_game_round_id, game_round_ids } -> { multiplayerGameRoundId, gameRoundIds } (null stays null). */
Value ReadP2PRound(const Value& Round);

} // namespace GameFuseMP
