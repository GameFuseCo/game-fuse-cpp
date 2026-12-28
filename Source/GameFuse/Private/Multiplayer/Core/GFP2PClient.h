/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// GameFuse P2P Multiplayer core: the entry point (P2P-CONTRACT.md section 5).
//
// GameFuse matches the players and makes the game round; the players then send game data to
// each other. One player's game is the host. The client asks GameFuse how this game's
// players connect (GET /api/v3/p2p/config): "direct" (WebRTC data channels) or "relay"
// (through the GameFuse multiplayer server). Game code is the same for both.
//
//   auto P2P = FP2PClient::Create(Config, Platform);
//   P2P->SignInAsGuest([](const FError& Error) { ... });     // or P2P->UseToken(Token)
//   P2P->JoinQueue("1v1", Options, [](std::shared_ptr<FP2PSession> Session, const FError& Error) { ... });

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "GFMPClient.h"
#include "GFMPTransport.h"
#include "GFMPValue.h"
#include "GFP2PPeer.h"
#include "GFP2PSession.h"

namespace GameFuseMP {

struct FP2PClientConfig
{
	/** Only for pointing at another GameFuse, e.g. http://localhost:3000. */
	std::string ApiUrl = "https://gamefuse.co";
	int64_t GameId = 0;
	std::string GameToken;
	/** Sent as the client version when the join options do not have one (empty = none). */
	std::string ClientVersion;
	/** The game's own STUN / TURN servers for direct connections. Empty = the ones GameFuse gives. */
	std::vector<FP2PIceServer> IceServers;
	/** Direct: a queue session still alone after this many seconds leaves and closes with 'no_match'. */
	double NoMatchSeconds = 180;
	/** Direct: how often to sync while players are connecting, in seconds; 0 = what GameFuse says (1 and 2). For tests. */
	double SyncFastSeconds = 0;
	double SyncOpenSeconds = 0;
};

struct FP2PJoinOptions
{
	/** How many players the room holds: 2 to 16 (relay: up to 32). */
	int MaxPlayers = 2;
	/** Only players with the same client version are matched in a queue. Empty = the config's. */
	std::string ClientVersion;
	/** What the other players see as this player's Options (an object of at most 4 KB). */
	Value Options = Value::MakeObject();
};

class FP2PClient : public std::enable_shared_from_this<FP2PClient>
{
public:

	/** Session on success; on failure Session is null and Error is set (Error.Code says why). */
	using FJoinDone = std::function<void(std::shared_ptr<FP2PSession> Session, const FError& Error)>;
	using FDone = std::function<void(const FError& Error)>;

	static std::shared_ptr<FP2PClient> Create(FP2PClientConfig Config, FPlatform Platform);

	FP2PClient(FP2PClientConfig InConfig, FPlatform InPlatform);
	~FP2PClient();

	FP2PClient(const FP2PClient&) = delete;
	FP2PClient& operator=(const FP2PClient&) = delete;

	/** Plays as a guest (made once, then reused, also by later runs). */
	void SignInAsGuest(FDone Done);
	/** Plays as a signed-in player: the authentication token GameFuse gave them. */
	void UseToken(const std::string& AuthenticationToken);
	const std::string& Token() const { return Inner->Token(); }
	bool IsGuest() const { return Inner->IsGuest(); }
	bool IsSignedIn() const { return Inner->IsSignedIn(); }
	const FP2PClientConfig& Config() const { return ClientConfig; }
	void SetNoMatchSeconds(double Seconds) { ClientConfig.NoMatchSeconds = Seconds; }
	void SetIceServers(std::vector<FP2PIceServer> Servers) { ClientConfig.IceServers = std::move(Servers); }

	/**
	 * Joins the oldest open room of this queue (same client version and size), or opens one
	 * and waits in it as its host. The session comes back at once, also when nobody else is
	 * there yet. Errors carry a Code: 'not_enabled', 'wrong_setup', 'country_not_allowed',
	 * 'not_found', 'full', 'no_direct', 'cancelled', 'busy', 'no_match'.
	 */
	void JoinQueue(const std::string& Queue, const FP2PJoinOptions& Options, FJoinDone Done);
	/** Opens a private room, this player is its host. Share Session->Code(). */
	void CreateRoom(const FP2PJoinOptions& Options, FJoinDone Done);
	/** Joins a private room by its 6-character code. */
	void JoinRoom(const std::string& Code, const Value& Options, FJoinDone Done);
	/** Stops waiting: a queue session nobody else has joined closes with 'left'; a JoinQueue still on its way fails with 'cancelled'. */
	void LeaveQueue();

private:

	struct FPending;
	enum class EMode
	{
		Queue,
		Create,
		Code
	};
	struct FRequest
	{
		EMode Mode = EMode::Queue;
		std::string Argument; // queue name or room code
		FP2PJoinOptions Options;
	};

	FP2PClientConfig ClientConfig;
	FPlatform Platform;
	std::shared_ptr<FClient> Inner; // the sign-in, and the room-code client the relay setup uses
	std::vector<std::shared_ptr<FPending>> PendingJoins;
	std::vector<std::weak_ptr<FP2PSession>> QueueSessions;

	using FCallDone = std::function<void(const FHttpResponse& Response)>;
	/** A GameFuse API call as this player (Body empty = GET). A guest the server no longer knows is replaced once. */
	void Call(const std::string& Path, const std::string& Body, FCallDone Done, bool bRetried = false);
	void Join(FRequest Request, FJoinDone Done);
	void JoinDirect(const std::shared_ptr<FPending>& Pending, const FRequest& Request, const Value& Setup);
	void JoinRelay(const std::shared_ptr<FPending>& Pending, const FRequest& Request);
	void Finish(const std::shared_ptr<FPending>& Pending, std::shared_ptr<FP2PSession> Session, const FError& Error);
};

} // namespace GameFuseMP
