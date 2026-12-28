/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// GameFuse P2P Multiplayer core: what the direct link needs from the platform to connect two
// players (a WebRTC peer connection with one data channel). The Unreal layer implements it
// with the engine's WebRTC module (Private/Multiplayer/GameFuseP2PWebRTC.cpp); the standalone
// tests implement it with fake peers inside one process (Tests/Standalone/FakePeers.h).
//
// Threading: like the rest of the core. Every callback must be called on the thread that
// uses the core, and never from inside the call that started it.

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace GameFuseMP {

/** One STUN or TURN server (an entry of `ice_servers`). */
struct FP2PIceServer
{
	std::vector<std::string> Urls;
	std::string Username;
	std::string Credential;
};

struct FP2PPeerEvents
{
	/** The "gf" data channel is open: both sides can send. */
	std::function<void()> OnOpen;
	/** One whole text message from the other side. */
	std::function<void(const std::string& Text)> OnMessage;
	/** The connection went quiet (true) or came back (false). The link gives it 5 seconds. */
	std::function<void(bool bDisconnected)> OnDisconnected;
	/** The channel closed or the connection failed. Called once; nothing is called after it. */
	std::function<void()> OnClosed;
};

/** One connection to one other player, carrying one reliable, ordered data channel called "gf". */
class IP2PPeer
{
public:

	/** The whole session description (every address found is in it), or Error. */
	using FSdpDone = std::function<void(const std::string& Sdp, const std::string& Error)>;

	virtual ~IP2PPeer() = default;
	/** The side that connects: makes the "gf" channel and an offer. Done is called when address gathering has finished, or after 3 seconds with what it has. */
	virtual void CreateOffer(FSdpDone Done) = 0;
	/** The side that is connected to: takes the offer and makes the answer, with the same wait as CreateOffer. */
	virtual void AcceptOffer(const std::string& OfferSdp, FSdpDone Done) = 0;
	/** The side that connects: takes the answer. */
	virtual void AcceptAnswer(const std::string& AnswerSdp) = 0;
	/** Sends one text message. False if the channel is not open. */
	virtual bool Send(const std::string& Text) = 0;
	/** Closes the connection. No event is called after this. */
	virtual void Close() = 0;
};

class IP2PPeerFactory
{
public:

	virtual ~IP2PPeerFactory() = default;
	/** Empty when direct connections can be made here; otherwise why not, in words. */
	virtual std::string Unavailable() const = 0;
	virtual std::shared_ptr<IP2PPeer> Create(const std::vector<FP2PIceServer>& IceServers, FP2PPeerEvents Events) = 0;
};

} // namespace GameFuseMP
