/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// GameFuse P2P Multiplayer core: the relay link (P2P-CONTRACT.md section 4).
//
// The same host-player model as the direct link, but every frame goes through a room on the
// GameFuse multiplayer server (the built-in relay room code), which only forwards. It is
// built on the room-code client (FRoom): the room tells who the host is ('host'), the game
// round ('round') and passes frames ('r').

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "GFMPRoom.h"
#include "GFMPTransport.h"
#include "GFMPValue.h"
#include "GFP2PSession.h"

namespace GameFuseMP {

namespace P2P {

/** What the multiplayer server takes from a relay game in one message (the frame and its wrapping). */
const size_t RelayMessageMaxBytes = 60 * 1024;

} // namespace P2P

class FP2PRelayLink : public IP2PLink, public std::enable_shared_from_this<FP2PRelayLink>
{
public:

	/** MyOptions: what this player joined with. bInQueue: joined through a queue. */
	FP2PRelayLink(std::shared_ptr<FRoom> InRoom, std::shared_ptr<IScheduler> InScheduler, Value MyOptions, bool bInQueue);
	~FP2PRelayLink() override;

	std::string Transport() const override { return "relay"; }
	std::string Code() const override { return Room->Code(); }
	FP2PPlayer Me() const override;
	void Start(FP2PLinkEvents InEvents) override;
	bool IsWaitingInQueue() const override { return bQueue && !bMatched && !bClosed; }
	bool IsConnectedToHost() const override { return HostId != 0 && !Room->IsReconnecting() && !Room->IsClosed(); }
	double Now() const override { return Scheduler ? Scheduler->Now() : 0.0; }
	bool SendFrame(int64_t To, const Value& Frame, std::string* Error) override;
	bool BroadcastFrame(const Value& Frame, int64_t Except, std::string* Error) override;
	void Lock() override;
	void Kick(int64_t PlayerId, const std::string& Reason) override;
	void End(const Value& Results, const Value& Metadata) override;
	void Leave() override;

	/**
	 * Calls Done once the room has said who the host is (an empty error), or with an error
	 * if the room closed first or said nothing for TimeoutSeconds. Call it after Start.
	 */
	void WhenHostKnown(double TimeoutSeconds, std::function<void(const FError& Error)> Done);

private:

	std::shared_ptr<FRoom> Room;
	std::shared_ptr<IScheduler> Scheduler;
	Value Options;
	FP2PLinkEvents Events;
	bool bQueue = false;
	bool bMatched = false;
	bool bClosed = false;
	int64_t HostId = 0;
	std::vector<FP2PPlayer> Players;
	std::set<int64_t> GivenState; // as the host: the connected players who have the whole state
	std::function<void(const FError& Error)> HostKnown;
	uint64_t HostKnownTimer = 0;

	void HandleMessage(const std::string& Type, const Value& Data);
	void HandlePlayers(const std::vector<FPlayer>& List);
	void HandleClosed(const std::string& Reason, const std::string& Detail);
	void GiveStateToNewPlayers();
	void FinishHostKnown(const FError& Error);
	/** False, with Error, when the room refuses the message (too long). */
	bool SendRoom(const std::string& Type, const Value& Data, std::string* Error);
};

} // namespace GameFuseMP
