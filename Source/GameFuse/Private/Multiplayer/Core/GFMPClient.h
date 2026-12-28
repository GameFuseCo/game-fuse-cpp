/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// GameFuse Multiplayer core: the entry point (the C++ twin of GameFuseMultiplayer in the
// browser client, game-fuse-rails/multiplayer/client/gamefuse-multiplayer.js).
//
//   auto Client = FClient::Create(Config, Platform);
//   Client->SignInAsGuest([](const FError& Error) { ... });     // or Client->UseToken(Token)
//   Client->JoinQueue("1v1", Options, [](std::shared_ptr<FRoom> Room, const FError& Error) { ... });

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "GFMPRoom.h"
#include "GFMPTransport.h"
#include "GFMPValue.h"

namespace GameFuseMP {

struct FClientConfig
{
	/** Only for pointing at another GameFuse, e.g. http://localhost:3000. */
	std::string ApiUrl = "https://gamefuse.co";
	int64_t GameId = 0;
	std::string GameToken;
	/** false: a dropped connection closes the room with 'lost' at once. */
	bool bAutoReconnect = true;
	/** Sent as clientVersion when the join options do not have one (empty = none). */
	std::string ClientVersion;
};

class FClient : public std::enable_shared_from_this<FClient>
{
public:

	/** Room on success; on failure Room is null and Error is set. (Resume: both empty = nothing to resume.) */
	using FJoinDone = std::function<void(std::shared_ptr<FRoom> Room, const FError& Error)>;
	using FDone = std::function<void(const FError& Error)>;

	static std::shared_ptr<FClient> Create(FClientConfig Config, FPlatform Platform);

	FClient(FClientConfig InConfig, FPlatform Platform);
	~FClient();

	FClient(const FClient&) = delete;
	FClient& operator=(const FClient&) = delete;

	/**
	 * Plays as a guest. The first call makes a guest player; later calls (and later runs,
	 * through the platform's storage) reuse it, so a guest keeps their scores.
	 */
	void SignInAsGuest(FDone Done);

	/** Forgets the saved guest and makes a new one (for when the server no longer knows the saved one). */
	void RenewGuest(FDone Done);

	/** Plays as a signed-in player: the authentication token GameFuse gave them. */
	void UseToken(const std::string& AuthenticationToken);

	const std::string& Token() const { return AuthToken; }
	bool IsGuest() const { return bIsGuest; }
	bool IsSignedIn() const { return !AuthToken.empty(); }
	const FClientConfig& Config() const { return ClientConfig; }
	const FPlatform& Platform() const { return Context->Platform; }
	void SetAutoReconnect(bool bInAutoReconnect);

	/**
	 * Waits in a queue room until matched. Queue is the game mode name. Errors with Code
	 * 'no_match' (nobody found in time), 'rejected' (findRoom turned you away), 'cancelled'
	 * (LeaveQueue) or 'busy' (the game is at its usage limit).
	 */
	void JoinQueue(const std::string& Queue, const Value& Options, FJoinDone Done);

	/** Stops waiting in a queue: a JoinQueue still waiting to be placed fails with 'cancelled'. */
	void LeaveQueue();

	/** Opens a private room. GameMode empty = the "default" mode's room code. Share Room->Code(). */
	void CreateRoom(const std::string& GameMode, const Value& Options, FJoinDone Done);

	/** Joins a private room by its 6-character code. */
	void JoinRoom(const std::string& Code, const Value& Options, FJoinDone Done);

	/** Gets back into the room this game was in, if its seat is still held. */
	void Resume(FJoinDone Done);

	std::string GuestKey() const;
	std::string SessionKey() const;

private:

	struct FWaiting;

	FClientConfig ClientConfig;
	std::shared_ptr<FSessionContext> Context;
	std::string AuthToken;
	bool bIsGuest = false;
	std::shared_ptr<FWaiting> Waiting;

	using FTicketDone = std::function<void(bool bOk, const std::string& Ticket, const std::string& HostUrl, const FError& Error)>;

	void Join(Value Request, const Value& Options, FJoinDone Done);
	void FetchTicket(FTicketDone Done);
	void RequestTicket(std::function<void(const FHttpResponse& Response)> Done);
	void PostJson(const std::string& Address, const FHeaders& Headers, const std::string& Body, FHttpDone Done, std::shared_ptr<IHttpCall>* OutCall = nullptr);
	void ResumeTry(std::string HostUrl, std::string Token, int Try, FJoinDone Done);
};

} // namespace GameFuseMP
