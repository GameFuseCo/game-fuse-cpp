// Test-only: direct connections between players that live in one process, for the
// standalone tests of the P2P direct link. A fake peer does what a WebRTC peer connection
// with one data channel does as far as the link can tell: offer, answer, open, text
// messages, closed. The "session description" is just the peer's number. Everything else
// (the GameFuse room, sync, the connection messages) is the real thing against the test stack.
// The real WebRTC peers are tested inside Unreal (GameFuse.P2P automation tests).

#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "GFP2PPeer.h"
#include "PosixPlatform.h"

namespace GameFuseMPTest {

class FFakePeer;

/** Every fake peer alive in this process, by number. */
inline std::map<uint64_t, std::weak_ptr<FFakePeer>>& FakePeerRegistry()
{
	static std::map<uint64_t, std::weak_ptr<FFakePeer>> Registry;
	return Registry;
}

class FFakePeer : public GameFuseMP::IP2PPeer, public std::enable_shared_from_this<FFakePeer>
{
public:

	FFakePeer(std::shared_ptr<FEventLoop> InLoop, GameFuseMP::FP2PPeerEvents InEvents) :
		Loop(std::move(InLoop)), Events(std::move(InEvents))
	{
		static uint64_t Next = 1;
		Number = Next++;
	}

	void Register() { FakePeerRegistry()[Number] = shared_from_this(); }

	void CreateOffer(FSdpDone Done) override
	{
		const std::string Sdp = "fake-offer:" + std::to_string(Number);
		Loop->Post([Done, Sdp]() { Done(Sdp, std::string()); });
	}

	void AcceptOffer(const std::string& OfferSdp, FSdpDone Done) override
	{
		if (OfferSdp.rfind("fake-offer:", 0) != 0) {
			Loop->Post([Done]() { Done(std::string(), "not an offer"); });
			return;
		}
		Remote = std::stoull(OfferSdp.substr(11));
		const std::string Sdp = "fake-answer:" + std::to_string(Number);
		Loop->Post([Done, Sdp]() { Done(Sdp, std::string()); });
	}

	void AcceptAnswer(const std::string& AnswerSdp) override
	{
		if (bClosed || bDeaf || AnswerSdp.rfind("fake-answer:", 0) != 0) {
			return;
		}
		Remote = std::stoull(AnswerSdp.substr(12));
		std::shared_ptr<FFakePeer> Other = Find(Remote);
		if (!Other || Other->bClosed || Other->Remote != Number) {
			return; // the other side is gone: this try never opens
		}
		Open();
		Other->Open();
	}

	bool Send(const std::string& Text) override
	{
		std::shared_ptr<FFakePeer> Other = Find(Remote);
		if (!bOpen || bClosed || !Other || !Other->bOpen) {
			return false;
		}
		if (FailSends > 0) {
			--FailSends;
			return false;
		}
		++Sent;
		std::weak_ptr<FFakePeer> Weak = Other;
		Loop->Post([Weak, Text]() {
			std::shared_ptr<FFakePeer> Strong = Weak.lock();
			if (!Strong || Strong->bClosed) {
				return;
			}
			if (Strong->DropIncoming > 0) {
				--Strong->DropIncoming;
				return;
			}
			if (Strong->Events.OnMessage) {
				Strong->Events.OnMessage(Text);
			}
		});
		return true;
	}

	/** Closing tells the other side, as closing a data channel does. */
	void Close() override
	{
		if (bClosed) {
			return;
		}
		bClosed = true;
		TellOtherClosed();
	}

	/** Test hook: the connection breaks, and both sides see it close (as both ends of a lost data channel do). */
	void Break()
	{
		TellOtherClosed();
		if (!bOpen || bClosed) {
			return;
		}
		bOpen = false;
		std::weak_ptr<FFakePeer> Weak = shared_from_this();
		Loop->Post([Weak]() {
			std::shared_ptr<FFakePeer> Strong = Weak.lock();
			if (Strong && !Strong->bClosed) {
				Strong->bClosed = true;
				if (Strong->Events.OnClosed) {
					Strong->Events.OnClosed();
				}
			}
		});
	}

	uint64_t Number = 0;
	int Sent = 0;
	/** Test hook: this many of the next sends fail (Send returns false) though the channel is open. */
	int FailSends = 0;
	/** Test hook: this many of the next messages that arrive here are lost. */
	int DropIncoming = 0;
	/** Test hook: this peer never opens, like one on a network that blocks direct connections. */
	bool bDeaf = false;

private:

	std::shared_ptr<FEventLoop> Loop;
	GameFuseMP::FP2PPeerEvents Events;
	uint64_t Remote = 0;
	bool bOpen = false;
	bool bClosed = false;

	static std::shared_ptr<FFakePeer> Find(uint64_t Which)
	{
		const auto Found = FakePeerRegistry().find(Which);
		return Found == FakePeerRegistry().end() ? nullptr : Found->second.lock();
	}

	void Open()
	{
		bOpen = true;
		std::weak_ptr<FFakePeer> Weak = shared_from_this();
		Loop->Post([Weak]() {
			std::shared_ptr<FFakePeer> Strong = Weak.lock();
			if (Strong && !Strong->bClosed && Strong->Events.OnOpen) {
				Strong->Events.OnOpen();
			}
		});
	}

	void TellOtherClosed()
	{
		std::shared_ptr<FFakePeer> Other = Find(Remote);
		if (!Other || !Other->bOpen || Other->bClosed) {
			return;
		}
		Other->bOpen = false;
		std::weak_ptr<FFakePeer> Weak = Other;
		Loop->Post([Weak]() {
			std::shared_ptr<FFakePeer> Strong = Weak.lock();
			if (Strong && !Strong->bClosed) {
				Strong->bClosed = true;
				if (Strong->Events.OnClosed) {
					Strong->Events.OnClosed();
				}
			}
		});
	}
};

class FFakePeerFactory : public GameFuseMP::IP2PPeerFactory
{
public:

	explicit FFakePeerFactory(std::shared_ptr<FEventLoop> InLoop) :
		Loop(std::move(InLoop)) {}

	std::string Unavailable() const override { return Why; }

	std::shared_ptr<GameFuseMP::IP2PPeer> Create(const std::vector<GameFuseMP::FP2PIceServer>& IceServers, GameFuseMP::FP2PPeerEvents Events) override
	{
		LastIceServers = IceServers;
		if (bMakeNothing) {
			// A peer that offers but never opens, like a network that blocks direct connections.
			std::shared_ptr<FFakePeer> Deaf = std::make_shared<FFakePeer>(Loop, std::move(Events));
			Deaf->bDeaf = true;
			Made.push_back(Deaf);
			return Deaf;
		}
		std::shared_ptr<FFakePeer> Peer = std::make_shared<FFakePeer>(Loop, std::move(Events));
		Peer->Register();
		Made.push_back(Peer);
		return Peer;
	}

	/** Test hook: every connection of this player breaks (both sides see them close). */
	void BreakAll()
	{
		for (const std::weak_ptr<FFakePeer>& Weak : Made) {
			if (std::shared_ptr<FFakePeer> Peer = Weak.lock()) {
				Peer->Break();
			}
		}
	}

	std::string Why; // set to make direct connections "not available here"
	bool bMakeNothing = false;
	std::vector<std::weak_ptr<FFakePeer>> Made;
	std::vector<GameFuseMP::FP2PIceServer> LastIceServers;

private:

	std::shared_ptr<FEventLoop> Loop;
};

struct FNoCall : public GameFuseMP::IHttpCall
{
	void Cancel() override {}
};

/**
 * HTTP that can be cut, to make a player vanish: once cut, no request leaves and none is answered.
 * It can also stand in for GameFuse being down or refusing: see Fail and bDown.
 */
class FCuttableHttp : public GameFuseMP::IHttp
{
public:

	FCuttableHttp(std::shared_ptr<FPosixHttp> InInner, std::shared_ptr<FEventLoop> InLoop) :
		Inner(std::move(InInner)), Loop(std::move(InLoop)) {}

	/** Test hook: the next Count POSTs whose address contains Text do not reach GameFuse; they are answered with Status and Body (Status 0 = no answer at all). */
	void Fail(const std::string& Text, int Count, int Status, const std::string& Body = std::string())
	{
		FailText = Text;
		FailCount = Count;
		FailStatus = Status;
		FailBody = Body;
	}

	/** How many POSTs whose address contains Text this player made (the failed ones too). */
	int Count(const std::string& Text) const
	{
		int Found = 0;
		for (const std::string& Url : Posts) {
			if (Url.find(Text) != std::string::npos) {
				++Found;
			}
		}
		return Found;
	}

	/** Test hook: while true, GameFuse cannot be reached (every call gets no answer). */
	bool bDown = false;
	std::vector<std::string> Posts;

	std::shared_ptr<GameFuseMP::IHttpCall> Post(const std::string& Url, const GameFuseMP::FHeaders& Headers, const std::string& Body, GameFuseMP::FHttpDone Done) override
	{
		if (bCut) {
			return nullptr;
		}
		Posts.push_back(Url);
		const bool bFail = FailCount > 0 && Url.find(FailText) != std::string::npos;
		if (bDown || bFail) {
			GameFuseMP::FHttpResponse Response;
			if (bFail) {
				--FailCount;
				Response.bConnected = FailStatus != 0;
				Response.Status = FailStatus;
				Response.Body = FailBody;
			}
			std::shared_ptr<bool> Flag = CutFlag;
			Loop->Post([Flag, Done, Response]() {
				if (!*Flag) {
					Done(Response);
				}
			});
			return std::make_shared<FNoCall>();
		}
		std::shared_ptr<bool> Cut = CutFlag;
		return Inner->Post(Url, Headers, Body, [Cut, Done](const GameFuseMP::FHttpResponse& Response) {
			if (!*Cut) {
				Done(Response);
			}
		});
	}

	std::shared_ptr<GameFuseMP::IHttpCall> Get(const std::string& Url, const GameFuseMP::FHeaders& Headers, GameFuseMP::FHttpDone Done) override
	{
		if (bCut) {
			return nullptr;
		}
		std::shared_ptr<bool> Cut = CutFlag;
		return Inner->Get(Url, Headers, [Cut, Done](const GameFuseMP::FHttpResponse& Response) {
			if (!*Cut) {
				Done(Response);
			}
		});
	}

	void Cut()
	{
		bCut = true;
		*CutFlag = true;
	}

	std::shared_ptr<FPosixHttp> Inner;

private:

	std::shared_ptr<FEventLoop> Loop;
	std::string FailText;
	int FailCount = 0;
	int FailStatus = 0;
	std::string FailBody;
	bool bCut = false;
	std::shared_ptr<bool> CutFlag = std::make_shared<bool>(false);
};

} // namespace GameFuseMPTest
