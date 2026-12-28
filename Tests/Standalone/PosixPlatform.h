// Test-only: the core's platform interfaces (HTTP, WebSocket, timers) on plain POSIX
// sockets, for the standalone tests. Network work happens on background threads; every
// callback into the core is posted to an FEventLoop and runs on the thread that calls
// FEventLoop::RunUntil, the same single-thread model Unreal's game thread gives the plugin.

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "GFMPTransport.h"

namespace GameFuseMPTest {

class FEventLoop : public std::enable_shared_from_this<FEventLoop>
{
public:

	/** Thread-safe: runs Task on the loop thread. */
	void Post(std::function<void()> Task);

	double Now() const;
	uint64_t After(double Seconds, std::function<void()> Task);
	void Cancel(uint64_t TimerId);

	/** Runs tasks and timers until Done() is true or TimeoutSeconds pass. Returns Done(). */
	bool RunUntil(const std::function<bool()>& Done, double TimeoutSeconds);
	/** Runs tasks and timers for Seconds. */
	void RunFor(double Seconds);

private:

	struct FTimer
	{
		double At;
		std::function<void()> Task;
	};

	std::mutex Mutex;
	std::condition_variable Wake;
	std::vector<std::function<void()>> Tasks;
	std::map<uint64_t, FTimer> Timers;
	uint64_t NextTimer = 1;
	std::chrono::steady_clock::time_point Start = std::chrono::steady_clock::now();

	void RunOnce(double MaxWait);
};

class FLoopScheduler : public GameFuseMP::IScheduler
{
public:

	explicit FLoopScheduler(std::shared_ptr<FEventLoop> InLoop) :
		Loop(std::move(InLoop)) {}
	double Now() override { return Loop->Now(); }
	uint64_t After(double Seconds, std::function<void()> Callback) override { return Loop->After(Seconds, std::move(Callback)); }
	void Cancel(uint64_t TimerId) override { Loop->Cancel(TimerId); }

private:

	std::shared_ptr<FEventLoop> Loop;
};

/** HTTP/1.1 POST over a TCP socket, one thread per request (http:// only). */
class FPosixHttp : public GameFuseMP::IHttp
{
public:

	explicit FPosixHttp(std::shared_ptr<FEventLoop> InLoop) :
		Loop(std::move(InLoop)) {}
	std::shared_ptr<GameFuseMP::IHttpCall> Post(const std::string& Url, const GameFuseMP::FHeaders& Headers, const std::string& Body, GameFuseMP::FHttpDone Done) override;
	std::shared_ptr<GameFuseMP::IHttpCall> Get(const std::string& Url, const GameFuseMP::FHeaders& Headers, GameFuseMP::FHttpDone Done) override;

	struct FRecord
	{
		std::string Url;
		std::string Body;
		int Status = 0;
	};
	/** Every request made through this object (for tests), in order. */
	std::shared_ptr<std::vector<FRecord>> Requests = std::make_shared<std::vector<FRecord>>();

private:

	std::shared_ptr<FEventLoop> Loop;
	std::shared_ptr<GameFuseMP::IHttpCall> Send(const char* Verb, const std::string& Url, const GameFuseMP::FHeaders& Headers, const std::string& Body, GameFuseMP::FHttpDone Done);
};

/** A WebSocket client (ws:// only) with a reader thread. */
class FPosixWebSocket : public GameFuseMP::IWebSocket, public std::enable_shared_from_this<FPosixWebSocket>
{
public:

	FPosixWebSocket(std::shared_ptr<FEventLoop> InLoop, std::string InUrl, GameFuseMP::FWebSocketEvents InEvents);
	~FPosixWebSocket() override;

	void Connect() override;
	void Send(const std::vector<uint8_t>& Data) override;
	void Close(int Code, const std::string& Reason) override;

	/** Test hook: cuts the TCP connection without a close frame, like a network drop. */
	void ForceDrop();

	const std::string& Url() const { return SocketUrl; }

	struct FShared;

private:

	std::shared_ptr<FEventLoop> Loop;
	std::string SocketUrl;
	std::shared_ptr<FShared> Shared;
};

class FPosixWebSocketFactory : public GameFuseMP::IWebSocketFactory
{
public:

	explicit FPosixWebSocketFactory(std::shared_ptr<FEventLoop> InLoop) :
		Loop(std::move(InLoop)) {}
	std::shared_ptr<GameFuseMP::IWebSocket> Create(const std::string& Url, GameFuseMP::FWebSocketEvents Events) override;

	/** The most recently made socket that is still alive. */
	std::shared_ptr<FPosixWebSocket> Latest();

	std::vector<std::weak_ptr<FPosixWebSocket>> Made;

private:

	std::shared_ptr<FEventLoop> Loop;
};

/** The shared GameFuse test stack (fake Rails + real multiplayer host), run with node. */
class FTestStack
{
public:

	~FTestStack();
	/** Starts it and waits for its ready line. Returns false (with Error) if it did not start. */
	bool Start(const std::string& MultiplayerDir, int RailsPort, int HostPort, std::string& Error);
	void Stop();

	std::string ApiUrl;
	std::string HostUrl;
	int64_t GameId = 0;
	std::string GameToken;
	/** The game set up for P2P Multiplayer (players connect directly), and the one for its relay setup. */
	int64_t P2PGameId = 0;
	std::string P2PGameToken;
	int64_t RelayGameId = 0;
	std::string RelayGameToken;

private:

	int Pid = -1;
	int StdinFd = -1;
	int StdoutFd = -1;
};

} // namespace GameFuseMPTest
