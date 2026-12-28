/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// GameFuse Multiplayer core: what the core needs from the platform. The Unreal layer
// implements these with FHttpModule, FWebSocketsModule, FTSTicker and GConfig
// (Private/Multiplayer/GameFuseMultiplayerPlatform.cpp); the standalone tests implement
// them with POSIX sockets (Tests/Standalone/PosixPlatform.cpp).
//
// Threading: the core is single-threaded. Every callback below must be called on the
// thread that uses the core (the game thread in Unreal), and never from inside the call
// that started it (Post, Connect, Send, Close, After).

#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace GameFuseMP {

using FHeaders = std::vector<std::pair<std::string, std::string>>;

struct FHttpResponse
{
	/** False if no answer came back (could not connect, connection lost, cancelled). */
	bool bConnected = false;
	int Status = 0;
	std::string Body;
	/** Why there is no answer, when bConnected is false. */
	std::string Error;
};

using FHttpDone = std::function<void(const FHttpResponse&)>;

/** A request in flight. */
class IHttpCall
{
public:

	virtual ~IHttpCall() = default;
	/** Stops the request (closing its connection). Done may still be called, or not; the core ignores it. */
	virtual void Cancel() = 0;
};

class IHttp
{
public:

	virtual ~IHttp() = default;
	/**
	 * POSTs Body (empty = no body) to Url with Headers. Done is called once with the answer.
	 * There is no time limit beyond the platform's own: a matchmaking /join can wait minutes.
	 */
	virtual std::shared_ptr<IHttpCall> Post(const std::string& Url, const FHeaders& Headers, const std::string& Body, FHttpDone Done) = 0;
	/**
	 * GETs Url with Headers (P2P Multiplayer reads its setup with it). A platform that only
	 * serves the room-code client may leave this out: the answer is then "not connected".
	 */
	virtual std::shared_ptr<IHttpCall> Get(const std::string& Url, const FHeaders& Headers, FHttpDone Done)
	{
		(void)Url;
		(void)Headers;
		FHttpResponse Response;
		Response.Error = "this platform has no HTTP GET";
		Done(Response);
		return nullptr;
	}
};

struct FWebSocketEvents
{
	std::function<void()> OnOpen;
	/** One whole binary message. */
	std::function<void(const std::vector<uint8_t>& Data)> OnMessage;
	/** Called once when the socket is closed for any reason, including failing to connect
	 * (use 1006 when there is no close code). Nothing is called after it. */
	std::function<void(int Code, const std::string& Reason)> OnClosed;
};

class IWebSocket
{
public:

	virtual ~IWebSocket() = default;
	virtual void Connect() = 0;
	/** Sends one binary message. */
	virtual void Send(const std::vector<uint8_t>& Data) = 0;
	virtual void Close(int Code = 1000, const std::string& Reason = std::string()) = 0;
};

class IWebSocketFactory
{
public:

	virtual ~IWebSocketFactory() = default;
	virtual std::shared_ptr<IWebSocket> Create(const std::string& Url, FWebSocketEvents Events) = 0;
};

class IScheduler
{
public:

	virtual ~IScheduler() = default;
	/** Seconds on a steady clock. */
	virtual double Now() = 0;
	/** Calls Callback once, Seconds from now. Returns an id for Cancel (never 0). */
	virtual uint64_t After(double Seconds, std::function<void()> Callback) = 0;
	virtual void Cancel(uint64_t TimerId) = 0;
};

/** Key/value storage, like the browser's localStorage. */
class IStorage
{
public:

	virtual ~IStorage() = default;
	virtual bool Get(const std::string& Key, std::string& OutValue) = 0;
	virtual void Set(const std::string& Key, const std::string& InValue) = 0;
	virtual void Remove(const std::string& Key) = 0;
};

/** Storage that lasts as long as the object. */
class FMemoryStorage : public IStorage
{
public:

	bool Get(const std::string& Key, std::string& OutValue) override
	{
		auto Found = Items.find(Key);
		if (Found == Items.end()) {
			return false;
		}
		OutValue = Found->second;
		return true;
	}

	void Set(const std::string& Key, const std::string& InValue) override
	{
		Items[Key] = InValue;
	}

	void Remove(const std::string& Key) override
	{
		Items.erase(Key);
	}

	std::map<std::string, std::string> Items;
};

class IP2PPeerFactory; // GFP2PPeer.h

/** Everything the core uses from the outside world. */
struct FPlatform
{
	std::shared_ptr<IHttp> Http;
	std::shared_ptr<IWebSocketFactory> Sockets;
	std::shared_ptr<IScheduler> Scheduler;
	/** Kept between runs: the saved guest token (`gamefuse.guest.<gameId>`). */
	std::shared_ptr<IStorage> Storage;
	/** What Resume needs to get back into a room (`gamefuse.room.<gameId>`). */
	std::shared_ptr<IStorage> SessionStorage;
	/** Optional: makes the direct connections of P2P Multiplayer (WebRTC). Without it only its relay setup works. */
	std::shared_ptr<IP2PPeerFactory> Peers;
	/** Optional: diagnostic lines. */
	std::function<void(const std::string& Line)> Log;
};

} // namespace GameFuseMP
