// P2P Multiplayer tests (game-fuse-rails/multiplayer/P2P-CONTRACT.md).
//
// Unit tests: the session (roles, frames, shared state, events) over a fake link.
// Integration tests: real sessions against the shared GameFuse test stack, the real thing end
// to end (the multiplayer server and its built-in relay room code, which only forwards).

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "GFMPJson.h"
#include "GFP2PClient.h"
#include "GFP2PSession.h"
#include "IntegrationSupport.h"
#include "PosixPlatform.h"
#include "TestFramework.h"

using namespace GameFuseMP;
using namespace GameFuseMPTest;

namespace {

Value J(const std::string& Text)
{
	Value Parsed;
	std::string Problem;
	if (!Json::Parse(Text, Parsed, &Problem)) {
		std::fprintf(stderr, "    bad JSON in a test: %s (%s)\n", Text.c_str(), Problem.c_str());
	}
	return Parsed;
}

// ---- a fake link: sessions in one process, frames handed over at once ----

struct FFakeHub;

struct FFakeLink : public IP2PLink
{
	FFakeHub* Hub = nullptr;
	FP2PPlayer MePlayer;
	FP2PLinkEvents Events;
	std::vector<std::string> Calls; // lock / kick / end / leave, as text
	bool bUp = true;
	double Clock = 0; // what Now() says
	size_t FrameMax = 0; // when set: a frame longer than this is refused, as a real link refuses one over 64 KB

	std::string Transport() const override { return "fake"; }
	std::string Code() const override { return "ABC234"; }
	FP2PPlayer Me() const override { return MePlayer; }
	void Start(FP2PLinkEvents InEvents) override { Events = std::move(InEvents); }
	bool IsWaitingInQueue() const override { return false; }
	bool IsConnectedToHost() const override { return bUp; }
	double Now() const override { return Clock; }
	bool SendFrame(int64_t To, const Value& Frame, std::string* Error) override;
	bool BroadcastFrame(const Value& Frame, int64_t Except, std::string* Error) override;
	void Lock() override { Calls.push_back("lock"); }
	void Kick(int64_t PlayerId, const std::string& Reason) override { Calls.push_back("kick " + std::to_string(PlayerId) + " " + Reason); }
	void End(const Value& Results, const Value& Metadata) override { Calls.push_back("end " + Json::Write(Results) + " " + Json::Write(Metadata)); }
	void Leave() override
	{
		Calls.push_back("leave");
		if (Events.OnClosed) {
			Events.OnClosed("left", "");
		}
	}
};

struct FFakeHub
{
	std::map<int64_t, std::shared_ptr<FFakeLink>> Links;
	std::vector<std::string> Wire; // every frame sent: "<from>><to> <json>"

	std::shared_ptr<FFakeLink> Add(int64_t Id, const std::string& Name, int Seat)
	{
		auto Link = std::make_shared<FFakeLink>();
		Link->Hub = this;
		Link->MePlayer.Id = Id;
		Link->MePlayer.Name = Name;
		Link->MePlayer.Seat = Seat;
		Links[Id] = Link;
		return Link;
	}

	std::vector<FP2PPlayer> Players() const
	{
		std::vector<FP2PPlayer> List;
		for (const auto& Pair : Links) {
			List.push_back(Pair.second->MePlayer);
		}
		return List;
	}

	/** Tells everyone the player list and who the host is; the host then hears that each other player is ready. */
	void SetHost(int64_t HostId)
	{
		for (const auto& Pair : Links) {
			Pair.second->Events.OnPlayers(Players());
			Pair.second->Events.OnHost(HostId);
		}
		for (const auto& Pair : Links) {
			if (Pair.first != HostId) {
				Links[HostId]->Events.OnPeerReady(Pair.first);
			}
		}
	}
};

bool FFakeLink::SendFrame(int64_t To, const Value& Frame, std::string* Error)
{
	if (FrameMax && Json::Write(Frame).size() > FrameMax) {
		if (Error) {
			*Error = "too long for one frame";
		}
		return false;
	}
	Hub->Wire.push_back(std::to_string(MePlayer.Id) + ">" + std::to_string(To) + " " + Json::Write(Frame));
	const auto Found = Hub->Links.find(To);
	if (Found != Hub->Links.end() && Found->second->Events.OnFrame) {
		Found->second->Events.OnFrame(MePlayer.Id, Frame);
	}
	return true;
}

bool FFakeLink::BroadcastFrame(const Value& Frame, int64_t Except, std::string* Error)
{
	if (FrameMax && Json::Write(Frame).size() > FrameMax) {
		if (Error) {
			*Error = "too long for one frame";
		}
		return false;
	}
	for (const auto& Pair : Hub->Links) {
		if (Pair.first != MePlayer.Id && Pair.first != Except) {
			SendFrame(Pair.first, Frame, nullptr);
		}
	}
	return true;
}

/** What one session's game saw. */
struct FSeen
{
	std::vector<std::string> Messages; // "<type> <data json> from <id>"
	std::vector<std::string> States;   // "<state json> | <patch json or whole>"
	std::vector<std::string> Hosts;    // "<id> me" / "<id>"
	std::vector<std::vector<FP2PPlayer>> Players;
	std::vector<Value> Rounds;
	std::vector<std::string> Closed; // "<reason>" or "<reason>: <detail>"
	std::vector<std::string> Failed; // "<call>: <error>"
	int Reconnecting = 0;
	int Reconnected = 0;

	void Listen(const std::shared_ptr<FP2PSession>& Session)
	{
		Session->OnMessage([this](const std::string& Type, const Value& Data, const FP2PPlayer& From) {
			Messages.push_back(Type + " " + Json::Write(Data) + " from " + std::to_string(From.Id));
		});
		Session->OnState([this](const Value& State, const Value* Patch) {
			States.push_back(Json::Write(State) + " | " + (Patch ? Json::Write(*Patch) : std::string("whole")));
		});
		Session->OnHost([this](const FP2PPlayer& Host, bool bIsMe) {
			Hosts.push_back(std::to_string(Host.Id) + (bIsMe ? " me" : ""));
		});
		Session->OnPlayers([this](const std::vector<FP2PPlayer>& List) { Players.push_back(List); });
		Session->OnRound([this](const Value& Round) { Rounds.push_back(Round); });
		Session->OnCallFailed([this](const std::string& Call, const std::string& Error) { Failed.push_back(Call + ": " + Error); });
		Session->OnReconnecting([this]() { ++Reconnecting; });
		Session->OnReconnected([this]() { ++Reconnected; });
		Session->OnClosed([this](const std::string& Reason, const std::string& Detail) {
			Closed.push_back(Detail.empty() ? Reason : Reason + ": " + Detail);
		});
	}

	bool HasMessage(const std::string& Text) const
	{
		for (const std::string& Message : Messages) {
			if (Message == Text) {
				return true;
			}
		}
		return false;
	}
};

} // namespace

// ---- unit tests ----

UNIT_TEST("p2p merge patch: objects merge key by key, null removes, arrays and other values replace (RFC 7396)")
{
	CHECK(P2P::MergePatch(J("{\"a\":\"b\"}"), J("{\"a\":\"c\"}")) == J("{\"a\":\"c\"}"));
	CHECK(P2P::MergePatch(J("{\"a\":\"b\"}"), J("{\"b\":\"c\"}")) == J("{\"a\":\"b\",\"b\":\"c\"}"));
	CHECK(P2P::MergePatch(J("{\"a\":\"b\"}"), J("{\"a\":null}")) == J("{}"));
	CHECK(P2P::MergePatch(J("{\"a\":\"b\",\"b\":\"c\"}"), J("{\"a\":null}")) == J("{\"b\":\"c\"}"));
	CHECK(P2P::MergePatch(J("{\"a\":[\"b\"]}"), J("{\"a\":\"c\"}")) == J("{\"a\":\"c\"}"));
	CHECK(P2P::MergePatch(J("{\"a\":\"c\"}"), J("{\"a\":[\"b\"]}")) == J("{\"a\":[\"b\"]}"));
	CHECK(P2P::MergePatch(J("{\"a\":{\"b\":\"c\"}}"), J("{\"a\":{\"b\":\"d\",\"c\":null}}")) == J("{\"a\":{\"b\":\"d\"}}"));
	CHECK(P2P::MergePatch(J("{\"a\":[{\"b\":\"c\"}]}"), J("{\"a\":[1]}")) == J("{\"a\":[1]}"));
	CHECK(P2P::MergePatch(J("[\"a\",\"b\"]"), J("[\"c\",\"d\"]")) == J("[\"c\",\"d\"]"));
	CHECK(P2P::MergePatch(J("{\"a\":\"b\"}"), J("[\"c\"]")) == J("[\"c\"]"));
	CHECK(P2P::MergePatch(J("{\"a\":\"foo\"}"), J("null")) == J("null"));
	CHECK(P2P::MergePatch(J("{\"a\":\"foo\"}"), J("\"bar\"")) == J("\"bar\""));
	CHECK(P2P::MergePatch(J("{\"e\":null}"), J("{\"a\":1}")) == J("{\"e\":null,\"a\":1}"));
	CHECK(P2P::MergePatch(J("[1,2]"), J("{\"a\":\"b\",\"c\":null}")) == J("{\"a\":\"b\"}"));
	CHECK(P2P::MergePatch(J("{}"), J("{\"a\":{\"bb\":{\"ccc\":null}}}")) == J("{\"a\":{\"bb\":{}}}"));
	// nested: untouched keys stay
	CHECK(P2P::MergePatch(J("{\"p\":{\"1\":{\"x\":1,\"y\":2},\"2\":{\"x\":5}},\"round\":1}"), J("{\"p\":{\"1\":{\"x\":9}}}")) == J("{\"p\":{\"1\":{\"x\":9,\"y\":2},\"2\":{\"x\":5}},\"round\":1}"));
}

UNIT_TEST("p2p session: Send, SendTo and Broadcast reach the right players, with the sender, through the host")
{
	FFakeHub Hub;
	auto Host = FP2PSession::Create(Hub.Add(1, "Ann", 0));
	auto Bob = FP2PSession::Create(Hub.Add(2, "Bob", 1));
	auto Cat = FP2PSession::Create(Hub.Add(3, "Cat", 2));
	Hub.SetHost(1);
	FSeen SeenHost;
	FSeen SeenBob;
	FSeen SeenCat;
	SeenHost.Listen(Host);
	SeenBob.Listen(Bob);
	SeenCat.Listen(Cat);
	CHECK(Host->IsHost());
	CHECK(!Bob->IsHost());
	CHECK_EQ(Bob->Host().Id, 1);
	CHECK_EQ(Bob->Host().Name, std::string("Ann"));
	CHECK_EQ(SeenBob.Hosts, std::vector<std::string>({"1"}));
	CHECK_EQ(SeenHost.Hosts, std::vector<std::string>({"1 me"}));
	Hub.Wire.clear();

	// client -> host
	CHECK(Bob->Send("move", J("{\"x\":1}")));
	CHECK_EQ(Hub.Wire.back(), std::string("2>1 [\"m\",\"move\",{\"x\":1}]"));
	CHECK(SeenHost.HasMessage("move {\"x\":1} from 2"));
	// on the host, Send is delivered to itself
	CHECK(Host->Send("tick", Value(7)));
	CHECK(SeenHost.HasMessage("tick 7 from 1"));
	// client -> another client, through the host
	CHECK(Bob->SendTo(3, "hi", Value("cat")));
	CHECK(SeenCat.HasMessage("hi \"cat\" from 2"));
	CHECK(!SeenHost.HasMessage("hi \"cat\" from 2"));
	// client -> the host by id
	CHECK(Cat->SendTo(1, "hey", Value()));
	CHECK(SeenHost.HasMessage("hey null from 3"));
	// host -> one client
	CHECK(Host->SendTo(2, "you", J("[1,2]")));
	CHECK_EQ(Hub.Wire.back(), std::string("1>2 [\"m\",1,\"you\",[1,2]]"));
	CHECK(SeenBob.HasMessage("you [1,2] from 1"));
	CHECK(!SeenCat.HasMessage("you [1,2] from 1"));
	// a client broadcasts: the host's game and the other clients get it, the sender does not
	CHECK(Bob->Broadcast("all", Value(true)));
	CHECK(SeenHost.HasMessage("all true from 2"));
	CHECK(SeenCat.HasMessage("all true from 2"));
	CHECK(!SeenBob.HasMessage("all true from 2"));
	// the host broadcasts: every client gets it, the host does not
	CHECK(Host->Broadcast("go", Value("now")));
	CHECK(SeenBob.HasMessage("go \"now\" from 1"));
	CHECK(SeenCat.HasMessage("go \"now\" from 1"));
	CHECK(!SeenHost.HasMessage("go \"now\" from 1"));
	// frames with an unknown first element are ignored
	Hub.Links[1]->SendFrame(2, J("[\"zzz\",1]"), nullptr);
	Hub.Links[2]->SendFrame(1, J("[\"zzz\",1]"), nullptr);
	// a client does not take frames from a player who is not the host
	Hub.Links[3]->SendFrame(2, J("[\"m\",3,\"fake\",1]"), nullptr);
	CHECK(!SeenBob.HasMessage("fake 1 from 3"));
}

UNIT_TEST("p2p session: the host sets and changes the state; clients follow it, and ask for the whole state when a change does not fit")
{
	FFakeHub Hub;
	auto Host = FP2PSession::Create(Hub.Add(1, "Ann", 0));
	auto Bob = FP2PSession::Create(Hub.Add(2, "Bob", 1));
	Hub.SetHost(1);
	FSeen SeenHost;
	FSeen SeenBob;
	SeenHost.Listen(Host);
	SeenBob.Listen(Bob);
	CHECK(Bob->State() == J("{}"));
	CHECK_EQ(Bob->StateVersion(), 0);

	CHECK(Host->SetState(J("{\"score\":{\"1\":0,\"2\":0},\"items\":[1,2,3],\"round\":1}")));
	CHECK_EQ(Hub.Wire.back(), std::string("1>2 [\"s\",1,{\"score\":{\"1\":0,\"2\":0},\"items\":[1,2,3],\"round\":1}]"));
	CHECK(Bob->State() == Host->State());
	CHECK_EQ(SeenHost.States.back(), std::string("{\"score\":{\"1\":0,\"2\":0},\"items\":[1,2,3],\"round\":1} | whole"));
	CHECK_EQ(SeenBob.States.back(), SeenHost.States.back());

	CHECK(Host->UpdateState(J("{\"score\":{\"2\":5},\"items\":[9],\"round\":null,\"new\":{\"a\":1}}")));
	CHECK_EQ(Hub.Wire.back(), std::string("1>2 [\"d\",2,{\"score\":{\"2\":5},\"items\":[9],\"round\":null,\"new\":{\"a\":1}}]"));
	CHECK(Host->State() == J("{\"score\":{\"1\":0,\"2\":5},\"items\":[9],\"new\":{\"a\":1}}"));
	CHECK(Bob->State() == Host->State());
	CHECK_EQ(Bob->StateVersion(), 2);
	CHECK_EQ(SeenBob.States.back(), std::string("{\"score\":{\"1\":0,\"2\":5},\"items\":[9],\"new\":{\"a\":1}} | {\"score\":{\"2\":5},\"items\":[9],\"round\":null,\"new\":{\"a\":1}}"));
	CHECK_EQ(SeenHost.States.back(), SeenBob.States.back());

	// a change whose version is not the last one + 1 is not applied: the client asks the host
	// for the whole state (a resync frame), and the host answers with it
	const size_t Before = SeenBob.States.size();
	Hub.Links[1]->SendFrame(2, J("[\"d\",5,{\"score\":null}]"), nullptr);
	CHECK_EQ(Hub.Wire[Hub.Wire.size() - 2], std::string("2>1 [\"resync\"]"));
	CHECK_EQ(Hub.Wire.back(), std::string("1>2 [\"s\",2," + Json::Write(Host->State()) + "]"));
	CHECK(Bob->State() == Host->State());
	CHECK_EQ(Bob->StateVersion(), 2);
	CHECK_EQ(SeenBob.States.size(), Before + 1);
	CHECK(SeenBob.States.back().find("| whole") != std::string::npos);
	// ...at most once a second
	auto Resyncs = [&]() {
		size_t Count = 0;
		for (const std::string& Line : Hub.Wire) {
			Count += Line == "2>1 [\"resync\"]" ? 1 : 0;
		}
		return Count;
	};
	CHECK_EQ(Resyncs(), size_t(1));
	Hub.Links[1]->SendFrame(2, J("[\"d\",7,{\"score\":null}]"), nullptr);
	CHECK_EQ(Resyncs(), size_t(1));
	Hub.Links[2]->Clock = 1.0;
	Hub.Links[1]->SendFrame(2, J("[\"d\",7,{\"score\":null}]"), nullptr);
	CHECK_EQ(Resyncs(), size_t(2));
	CHECK(Bob->State() == Host->State());
	// a whole state is always taken
	Hub.Links[1]->SendFrame(2, J("[\"s\",9,{\"fresh\":true}]"), nullptr);
	CHECK(Bob->State() == J("{\"fresh\":true}"));
	CHECK_EQ(Bob->StateVersion(), 9);

	// a player who is ready later gets the whole state
	auto Cat = FP2PSession::Create(Hub.Add(3, "Cat", 2));
	Hub.Links[3]->Events.OnHost(1);
	Hub.Links[1]->Events.OnPeerReady(3);
	CHECK(Cat->State() == Host->State());
	CHECK_EQ(Cat->StateVersion(), Host->StateVersion());
}

UNIT_TEST("p2p session: host-only calls fail on a client with a clear error, and so do messages over 48 KB")
{
	FFakeHub Hub;
	auto Host = FP2PSession::Create(Hub.Add(1, "Ann", 0));
	auto Bob = FP2PSession::Create(Hub.Add(2, "Bob", 1));
	Hub.SetHost(1);
	std::string Error;
	CHECK(!Bob->SetState(J("{}"), &Error));
	CHECK(Error.find("Only the host can set the state") == 0);
	CHECK(!Bob->UpdateState(J("{\"a\":1}"), &Error));
	CHECK(Error.find("Only the host can change the state") == 0);
	CHECK(!Bob->Lock(&Error));
	CHECK(Error.find("Only the host can lock the room") == 0);
	CHECK(!Bob->Kick(1, "no", &Error));
	CHECK(Error.find("Only the host can kick a player") == 0);
	CHECK(!Bob->End(Value(), Value(), &Error));
	CHECK(Error.find("Only the host can end the session") == 0);
	CHECK(Hub.Links[2]->Calls.empty());

	CHECK(Host->Lock());
	CHECK(Host->Kick(2, "afk"));
	CHECK(Host->End(J("[{\"userId\":1,\"score\":3,\"place\":1}]"), J("{\"map\":\"x\"}")));
	CHECK_EQ(Hub.Links[1]->Calls, std::vector<std::string>({"lock", "kick 2 afk", "end [{\"userId\":1,\"score\":3,\"place\":1}] {\"map\":\"x\"}"}));
	CHECK(!Host->Kick(1, "", &Error));
	CHECK(Error.find("the host cannot kick itself") != std::string::npos);
	CHECK(!Host->SetState(J("[1]"), &Error));
	CHECK(Error.find("must be a JSON object") != std::string::npos);

	// 48 KB
	const Value Big = Value::MakeObject().Set("blob", std::string(49 * 1024, 'x'));
	const size_t Sent = Hub.Wire.size();
	CHECK(!Bob->Send("big", Big, &Error));
	CHECK(Error.find("the limit is 49152 (48 KB)") != std::string::npos);
	CHECK(!Host->Broadcast("big", Big, &Error));
	CHECK(!Host->SendTo(2, "big", Big, &Error));
	CHECK(!Host->SetState(Big, &Error));
	CHECK(Error.find("the limit is 49152 (48 KB)") != std::string::npos);
	CHECK(Host->SetState(J("{\"a\":\"small\"}")));
	CHECK(!Host->UpdateState(Big, &Error));
	CHECK(Host->State() == J("{\"a\":\"small\"}"));
	CHECK_EQ(Hub.Wire.size(), Sent + 1); // only the small state went out
	const Value Fits = Value::MakeObject().Set("blob", std::string(47 * 1024, 'x'));
	CHECK(Bob->Send("fits", Fits, &Error));
	CHECK(!Bob->Send("", Value(1), &Error));
	CHECK(Error.find("the message type must be a non-empty string") != std::string::npos);
}

UNIT_TEST("p2p session: when the host changes, the new host keeps the state under a new version and the others get all of it")
{
	FFakeHub Hub;
	auto Ann = FP2PSession::Create(Hub.Add(1, "Ann", 0));
	auto Bob = FP2PSession::Create(Hub.Add(2, "Bob", 1));
	auto Cat = FP2PSession::Create(Hub.Add(3, "Cat", 2));
	Hub.SetHost(1);
	FSeen SeenBob;
	FSeen SeenCat;
	SeenBob.Listen(Bob);
	SeenCat.Listen(Cat);
	CHECK(Ann->SetState(J("{\"score\":3}")));
	CHECK(Ann->UpdateState(J("{\"lap\":2}")));
	CHECK_EQ(Bob->StateVersion(), 2);

	// Ann goes; Bob takes over. Cat missed nothing here, but pretend it missed the last change.
	Hub.Links.erase(1);
	bool bWasHostInEvent = false;
	Bob->OnHost([&](const FP2PPlayer& Host, bool bIsMe) { bWasHostInEvent = bIsMe && Bob->IsHost() && Host.Id == 2; });
	Hub.SetHost(2);
	CHECK(bWasHostInEvent); // IsHost flips before the host event fires
	CHECK(Bob->IsHost());
	CHECK(!Cat->IsHost());
	CHECK_EQ(Cat->Host().Id, 2);
	CHECK(Bob->State() == J("{\"score\":3,\"lap\":2}"));
	CHECK_EQ(Bob->StateVersion(), 3);
	CHECK_EQ(Cat->StateVersion(), 3);
	CHECK(Cat->State() == Bob->State());
	CHECK_EQ(SeenCat.Hosts, std::vector<std::string>({"1", "2"}));
	CHECK_EQ(SeenBob.Hosts, std::vector<std::string>({"1", "2 me"}));
	// and the new host can change it
	std::string Error;
	CHECK(Bob->UpdateState(J("{\"score\":4}"), &Error));
	CHECK(Cat->State() == J("{\"score\":4,\"lap\":2}"));
	CHECK(!Cat->UpdateState(J("{\"score\":5}"), &Error));
}

UNIT_TEST("p2p session: what arrives before a listener is added is kept for the first one")
{
	FFakeHub Hub;
	auto Host = FP2PSession::Create(Hub.Add(1, "Ann", 0));
	auto Bob = FP2PSession::Create(Hub.Add(2, "Bob", 1));
	Hub.SetHost(1);
	Host->SetState(J("{\"a\":1}"));
	Host->UpdateState(J("{\"b\":2}"));
	Host->SendTo(2, "one", Value(1));
	Host->Broadcast("two", Value(2));
	Hub.Links[2]->Events.OnRound(J("{\"multiplayerGameRoundId\":5,\"gameRoundIds\":{\"1\":6,\"2\":7}}"));

	FSeen Seen;
	Seen.Listen(Bob);
	CHECK_EQ(Seen.Messages, std::vector<std::string>({"one 1 from 1", "two 2 from 1"}));
	CHECK_EQ(Seen.States, std::vector<std::string>({"{\"a\":1,\"b\":2} | whole"}));
	CHECK_EQ(Seen.Hosts, std::vector<std::string>({"1"}));
	CHECK_EQ(Seen.Players.size(), size_t(1));
	CHECK_EQ(Seen.Rounds.size(), size_t(1));
	// a second listener gets only what is new
	FSeen Second;
	Second.Listen(Bob);
	CHECK(Second.Messages.empty() && Second.States.empty() && Second.Hosts.empty() && Second.Players.empty());
	Host->SendTo(2, "three", Value(3));
	CHECK_EQ(Second.Messages, std::vector<std::string>({"three 3 from 1"}));
	CHECK_EQ(Seen.Messages.size(), size_t(3));

	// Off removes a listener
	int Count = 0;
	const FP2PSession::FListenerId Id = Bob->OnMessage([&](const std::string&, const Value&, const FP2PPlayer&) { ++Count; });
	Host->SendTo(2, "four", Value(4));
	Bob->Off(Id);
	Host->SendTo(2, "five", Value(5));
	CHECK_EQ(Count, 1);

	// Leave closes with 'left'; nothing is sent after closing
	Bob->Leave();
	CHECK_EQ(Seen.Closed, std::vector<std::string>({"left"}));
	CHECK(Bob->IsClosed());
	const size_t Sent = Hub.Wire.size();
	CHECK(Bob->Send("late", Value(1)));
	CHECK_EQ(Hub.Wire.size(), Sent);
}

UNIT_TEST("p2p session: a frame the link refuses as too long fails the call with the reason; a failed Lock, Kick or End is reported and the session stays open")
{
	FFakeHub Hub;
	auto Host = FP2PSession::Create(Hub.Add(1, "Ann", 0));
	auto Bob = FP2PSession::Create(Hub.Add(2, "Bob", 1));
	Hub.SetHost(1);
	FSeen SeenHost;
	SeenHost.Listen(Host);

	// the whole frame is measured where it is written, and a refusal comes back to the caller
	Hub.Links[2]->FrameMax = 40;
	std::string Error;
	const size_t Sent = Hub.Wire.size();
	CHECK(!Bob->Send("move", J("{\"text\":\"0123456789012345678901234567890123456789\"}"), &Error));
	CHECK_EQ(Error, std::string("too long for one frame"));
	CHECK(!Bob->Broadcast("move", J("{\"text\":\"0123456789012345678901234567890123456789\"}"), &Error));
	CHECK(!Bob->SendTo(1, "move", J("{\"text\":\"0123456789012345678901234567890123456789\"}"), &Error));
	CHECK_EQ(Hub.Wire.size(), Sent);
	CHECK(Bob->Send("ok", Value(1), &Error));

	// a patch too long for one frame goes out as the whole state instead
	CHECK(Host->SetState(J("{\"a\":1,\"b\":2,\"c\":3,\"d\":4,\"e\":5}")));
	Hub.Links[1]->FrameMax = 30;
	CHECK(Host->UpdateState(J("{\"a\":null,\"b\":null,\"c\":null,\"d\":null,\"e\":null}"), &Error));
	CHECK_EQ(Hub.Wire.back(), std::string("1>2 [\"s\",2,{}]"));
	CHECK(Bob->State() == J("{}"));
	CHECK_EQ(Bob->StateVersion(), 2);

	// the link says End did not go through: the game hears it, and nothing closed
	CHECK(Host->End(Value(), Value(), &Error));
	Hub.Links[1]->Events.OnCallFailed("end", "GameFuse did not save the results.");
	Hub.Links[1]->Events.OnCallFailed("lock", "Could not reach GameFuse.");
	CHECK_EQ(SeenHost.Failed, std::vector<std::string>({"end: GameFuse did not save the results.", "lock: Could not reach GameFuse."}));
	CHECK(!Host->IsClosed() && SeenHost.Closed.empty());
}

UNIT_TEST("p2p session: a state listener that changes the state keeps reading the state it was given; many small patches add up right")
{
	FFakeHub Hub;
	auto Host = FP2PSession::Create(Hub.Add(1, "Ann", 0));
	auto Bob = FP2PSession::Create(Hub.Add(2, "Bob", 1));
	Hub.SetHost(1);
	std::vector<std::string> Given;
	Host->OnState([&](const Value& State, const Value*) {
		const std::string Before = Json::Write(State);
		if (State.Get("n").AsInt() == 1) {
			CHECK(Host->UpdateState(J("{\"n\":2,\"extra\":true}")));
		}
		CHECK_EQ(Json::Write(State), Before); // the change went to a new copy
		Given.push_back(Before);
	});
	CHECK(Host->SetState(J("{\"n\":1}")));
	CHECK(Host->State() == J("{\"n\":2,\"extra\":true}"));
	CHECK(Bob->State() == Host->State());
	CHECK_EQ(Given, std::vector<std::string>({"{\"n\":2,\"extra\":true}", "{\"n\":1}"}));

	// patches applied in place give the same state as merging copies (RFC 7396), on both sides
	Value Expected = Host->State();
	for (int Index = 0; Index < 200; ++Index) {
		const Value Patch = J("{\"p\":{\"k" + std::to_string(Index % 7) + "\":" + std::to_string(Index) + ",\"gone\":" + (Index % 2 ? "null" : "[1,2]") + "},\"n\":" + std::to_string(Index) + "}");
		Expected = P2P::MergePatch(Expected, Patch);
		CHECK(Host->UpdateState(Patch));
	}
	CHECK(Host->State() == Expected);
	CHECK(Bob->State() == Expected);
	CHECK_EQ(Bob->StateVersion(), Host->StateVersion());

	// the 48 KB limit still holds when the size is only known as an upper bound
	std::string Error;
	const std::string Big(20 * 1024, 'x');
	CHECK(Host->UpdateState(J("{\"big\":\"" + Big + "\"}"), &Error));
	CHECK(Host->UpdateState(J("{\"big\":\"" + Big + "y\"}"), &Error)); // replaces: still about 20 KB
	CHECK(Host->UpdateState(J("{\"big\":\"" + Big + "z\"}"), &Error));
	CHECK(Host->UpdateState(J("{\"big2\":\"" + Big + "\"}"), &Error)); // about 40 KB
	CHECK(!Host->UpdateState(J("{\"big3\":\"" + Big + "\"}"), &Error)); // would be about 60 KB
	CHECK(Error.find("UpdateState: the state would be") == 0);
	CHECK(Host->State().Get("big3").IsNull());
	CHECK(Bob->State() == Host->State());
}

// ---- integration tests ----

// ---- the client's own calls, with GameFuse faked ----

namespace {

struct FCannedCall : public IHttpCall
{
	void Cancel() override {}
};

/** Answers each call from a list, in order, on the spot. */
class FCannedHttp : public IHttp
{
public:

	struct FAnswer
	{
		int Status;
		std::string Body;
	};
	std::vector<FAnswer> Answers;
	std::vector<std::string> Urls;

	std::shared_ptr<IHttpCall> Post(const std::string& Url, const FHeaders&, const std::string&, FHttpDone Done) override { return Answer(Url, std::move(Done)); }
	std::shared_ptr<IHttpCall> Get(const std::string& Url, const FHeaders&, FHttpDone Done) override { return Answer(Url, std::move(Done)); }

private:

	std::shared_ptr<IHttpCall> Answer(const std::string& Url, FHttpDone Done)
	{
		FHttpResponse Response;
		if (Urls.size() < Answers.size()) {
			Response.bConnected = true;
			Response.Status = Answers[Urls.size()].Status;
			Response.Body = Answers[Urls.size()].Body;
		}
		Urls.push_back(Url);
		Done(Response);
		return std::make_shared<FCannedCall>();
	}
};

} // namespace

UNIT_TEST("p2p client: what GameFuse says about the game's setup decides the join: refused with its reason as the Code, not switched on, not set up for P2P, a way of connecting this version does not have")
{
	auto Http = std::make_shared<FCannedHttp>();
	FPlatform Platform;
	Platform.Http = Http;
	FP2PClientConfig Config;
	Config.ApiUrl = "http://api.test";
	Config.GameId = 7;
	Config.GameToken = "game-token";
	auto Client = FP2PClient::Create(Config, Platform);

	FError Error;
	bool bDone = false;
	auto Done = [&](std::shared_ptr<FP2PSession> Session, const FError& JoinError) {
		bDone = true;
		Error = JoinError;
		CHECK(!Session);
	};
	Client->CreateRoom(FP2PJoinOptions(), Done);
	CHECK(bDone && Error.Code.empty() && Error.Message.find("Sign in") != std::string::npos);
	CHECK(Http->Urls.empty());

	Client->UseToken("player-token");
	const std::string Relay = "{\"enabled\":true,\"kind\":\"relay\",\"transport\":\"relay\",\"ice_servers\":[],\"max_players\":32}";
	const std::vector<std::string> OnlyConfig = {"http://api.test/api/v3/p2p/config"};

	// too many calls: the limit answers 429 without a reason, to the config call or to the join ticket
	Http->Answers = {{429, "Retry later"}};
	bDone = false;
	Client->JoinQueue("1v1", FP2PJoinOptions(), Done);
	CHECK(bDone);
	CHECK_EQ(Error.Code, std::string("busy"));
	CHECK_EQ(Error.Status, 429);
	CHECK(Error.Message.find("too many calls") != std::string::npos);
	CHECK_EQ(Http->Urls, OnlyConfig);
	Http->Answers = {{200, Relay}, {429, "Retry later"}};
	Http->Urls.clear();
	bDone = false;
	Client->JoinQueue("1v1", FP2PJoinOptions(), Done);
	CHECK(bDone);
	CHECK_EQ(Error.Code, std::string("busy"));
	CHECK_EQ(Error.Status, 429);
	// a game set up for P2P Multiplayer joins through the multiplayer server: a join ticket is the next call, and no room is asked of GameFuse
	CHECK_EQ(Http->Urls, std::vector<std::string>({"http://api.test/api/v3/p2p/config", "http://api.test/api/v3/multiplayer/tickets"}));

	// the config call can be refused with a reason
	Http->Answers = {{403, "{\"error\":\"Multiplayer is not available in your country.\",\"reason\":\"country_not_allowed\"}"}};
	Http->Urls.clear();
	bDone = false;
	Client->JoinRoom("K7M2QX", Value::MakeObject(), Done);
	CHECK(bDone);
	CHECK_EQ(Error.Code, std::string("country_not_allowed"));
	CHECK_EQ(Error.Message, std::string("Multiplayer is not available in your country."));

	// multiplayer switched off
	Http->Answers = {{200, "{\"enabled\":false,\"kind\":null,\"transport\":null}"}};
	Http->Urls.clear();
	bDone = false;
	Client->CreateRoom(FP2PJoinOptions(), Done);
	CHECK(bDone);
	CHECK_EQ(Error.Code, std::string("not_enabled"));
	CHECK_EQ(Http->Urls, OnlyConfig);

	// the game runs room code on the servers: one P2P Multiplayer setup is named, nothing about a relay setup
	Http->Answers = {{200, "{\"enabled\":true,\"kind\":\"servers\",\"transport\":null,\"ice_servers\":[],\"max_players\":32}"}};
	Http->Urls.clear();
	bDone = false;
	Client->JoinQueue("1v1", FP2PJoinOptions(), Done);
	CHECK(bDone);
	CHECK_EQ(Error.Code, std::string("wrong_setup"));
	CHECK(Error.Message.find("choose the P2P Multiplayer setup") != std::string::npos);
	CHECK(Error.Message.find("relay") == std::string::npos);
	CHECK_EQ(Http->Urls, OnlyConfig);

	// a way of connecting this version does not have: the join fails and says so, and nothing is tried
	for (const std::string Transport : {"direct", "something-new"}) {
		Http->Answers = {{200, "{\"enabled\":true,\"kind\":\"p2p\",\"transport\":\"" + Transport + "\",\"ice_servers\":[{\"urls\":[\"stun:stun.test:3478\"]}],\"max_players\":16}"}, {200, "{\"room\":{\"id\":1}}"}};
		Http->Urls.clear();
		bDone = false;
		Client->JoinQueue("1v1", FP2PJoinOptions(), Done);
		CHECK(bDone);
		CHECK_EQ(Error.Code, std::string("wrong_setup"));
		CHECK(Error.Message.find("\"" + Transport + "\"") != std::string::npos);
		CHECK(Error.Message.find("Update the plugin") != std::string::npos);
		CHECK_EQ(Http->Urls, OnlyConfig);
	}

	// the size of the room is checked before anything more is asked for: 2 to 32
	for (const int Players : {1, 33}) {
		Http->Answers = {{200, Relay}};
		Http->Urls.clear();
		FP2PJoinOptions Wrong;
		Wrong.MaxPlayers = Players;
		bDone = false;
		Client->CreateRoom(Wrong, Done);
		CHECK(bDone && Error.Message.find("MaxPlayers must be from 2 to 32") != std::string::npos);
		CHECK_EQ(Http->Urls, OnlyConfig);
	}

	// GameFuse cannot be reached
	Http->Answers.clear();
	bDone = false;
	Client->CreateRoom(FP2PJoinOptions(), Done);
	CHECK(bDone && Error.Code.empty() && Error.Message.find("Could not reach http://api.test") != std::string::npos);
}

namespace {

const double Timeout = 20;

/** A player's HTTP that the test can cut: after Cut() no call leaves and no answer comes back. */
class FCuttableHttp : public IHttp
{
public:

	FCuttableHttp(std::shared_ptr<FPosixHttp> InInner) :
		Inner(std::move(InInner)) {}

	std::shared_ptr<IHttpCall> Post(const std::string& Url, const FHeaders& Headers, const std::string& Body, FHttpDone Done) override
	{
		if (*CutFlag) {
			return nullptr;
		}
		std::shared_ptr<bool> Flag = CutFlag;
		return Inner->Post(Url, Headers, Body, [Flag, Done](const FHttpResponse& Response) {
			if (!*Flag) {
				Done(Response);
			}
		});
	}

	std::shared_ptr<IHttpCall> Get(const std::string& Url, const FHeaders& Headers, FHttpDone Done) override
	{
		if (*CutFlag) {
			return nullptr;
		}
		std::shared_ptr<bool> Flag = CutFlag;
		return Inner->Get(Url, Headers, [Flag, Done](const FHttpResponse& Response) {
			if (!*Flag) {
				Done(Response);
			}
		});
	}

	void Cut() { *CutFlag = true; }

private:

	std::shared_ptr<FPosixHttp> Inner;
	std::shared_ptr<bool> CutFlag = std::make_shared<bool>(false);
};

struct FP2PHarness
{
	std::shared_ptr<FPosixHttp> RawHttp;
	std::shared_ptr<FCuttableHttp> Http;
	std::shared_ptr<FPosixWebSocketFactory> Sockets;
	std::shared_ptr<FP2PClient> Client;
	std::shared_ptr<FP2PSession> Session;
	FSeen Seen;

	int64_t Id() const { return Session ? Session->Me().Id : 0; }

	bool WaitMessage(const std::string& Text)
	{
		return Loop()->RunUntil([&]() { return Seen.HasMessage(Text); }, Timeout);
	}
	bool WaitState(const std::string& StateJson)
	{
		const Value Wanted = J(StateJson);
		return Loop()->RunUntil([&]() { return Session->State() == Wanted; }, Timeout);
	}
	bool WaitClosed()
	{
		return Loop()->RunUntil([&]() { return !Seen.Closed.empty(); }, Timeout);
	}
	bool WaitPlayers(size_t Count, bool bAllConnected = true)
	{
		return Loop()->RunUntil([&]() {
			if (Session->Players().size() != Count) {
				return false;
			}
			for (const FP2PPlayer& Player : Session->Players()) {
				if (bAllConnected && !Player.bConnected) {
					return false;
				}
			}
			return true;
		}, Timeout);
	}

	/** Makes this player vanish: nothing more leaves its game, and nobody is told. */
	void Vanish()
	{
		Http->Cut();
		for (const std::weak_ptr<FPosixWebSocket>& Weak : Sockets->Made) {
			if (std::shared_ptr<FPosixWebSocket> Socket = Weak.lock()) {
				Socket->ForceDrop();
			}
		}
		Session.reset();
		Client.reset();
	}
};

std::unique_ptr<FP2PHarness> MakeP2P()
{
	auto Player = std::make_unique<FP2PHarness>();
	Player->RawHttp = std::make_shared<FPosixHttp>(Loop());
	Player->Http = std::make_shared<FCuttableHttp>(Player->RawHttp);
	Player->Sockets = std::make_shared<FPosixWebSocketFactory>(Loop());
	FP2PClientConfig Config;
	Config.ApiUrl = Stack().ApiUrl;
	Config.GameId = Stack().P2PGameId;
	Config.GameToken = Stack().P2PGameToken;
	FPlatform Platform;
	Platform.Http = Player->Http;
	Platform.Sockets = Player->Sockets;
	Platform.Scheduler = std::make_shared<FLoopScheduler>(Loop());
	Platform.Storage = std::make_shared<FMemoryStorage>();
	if (std::getenv("GFMP_VERBOSE")) {
		Platform.Log = [](const std::string& Line) { std::fprintf(stderr, "      %s\n", Line.c_str()); };
	}
	Player->Client = FP2PClient::Create(Config, Platform);
	return Player;
}

bool SignIn(FP2PHarness& Player)
{
	bool bDone = false;
	FError Result;
	Player.Client->SignInAsGuest([&](const FError& Error) {
		bDone = true;
		Result = Error;
	});
	Loop()->RunUntil([&]() { return bDone; }, Timeout);
	if (Result.IsSet()) {
		std::fprintf(stderr, "    sign-in failed: %s\n", Result.Message.c_str());
	}
	return bDone && !Result.IsSet();
}

struct FJoin
{
	bool bDone = false;
	std::shared_ptr<FP2PSession> Session;
	FError Error;
};

FP2PClient::FJoinDone Into(FJoin& Outcome)
{
	return [&Outcome](std::shared_ptr<FP2PSession> Session, const FError& Error) {
		Outcome.bDone = true;
		Outcome.Session = Session;
		Outcome.Error = Error;
	};
}

bool Wait(FJoin& Outcome)
{
	return Loop()->RunUntil([&]() { return Outcome.bDone; }, Timeout);
}

bool Adopt(FP2PHarness& Player, FJoin& Outcome)
{
	if (!Wait(Outcome) || !Outcome.Session) {
		std::fprintf(stderr, "    join failed: %s [%s]\n", Outcome.Error.Message.c_str(), Outcome.Error.Code.c_str());
		return false;
	}
	Player.Session = Outcome.Session;
	Player.Seen.Listen(Player.Session);
	return true;
}

std::string UniqueQueue()
{
	static int Count = 0;
	return "p2p-cpp-" + std::to_string(++Count) + "-" + std::to_string(static_cast<long long>(Loop()->Now() * 1000));
}

FP2PJoinOptions Size(int MaxPlayers, const std::string& OptionsJson = "{}")
{
	FP2PJoinOptions Options;
	Options.MaxPlayers = MaxPlayers;
	Options.ClientVersion = "1";
	Options.Options = J(OptionsJson);
	return Options;
}

/** A private room of Count players (2 or 3), everyone connected. Players[0] made it and is the host. */
bool MakeRoom(int Count, int MaxPlayers, std::vector<std::unique_ptr<FP2PHarness>>& Players)
{
	for (int Index = 0; Index < Count; ++Index) {
		Players.push_back(MakeP2P());
		if (!SignIn(*Players.back())) {
			return false;
		}
		FJoin Outcome;
		if (Index == 0) {
			Players[0]->Client->CreateRoom(Size(MaxPlayers, "{\"skin\":\"red\"}"), Into(Outcome));
		} else {
			Players.back()->Client->JoinRoom(Players[0]->Session->Code(), J("{\"skin\":\"p" + std::to_string(Index) + "\"}"), Into(Outcome));
		}
		if (!Adopt(*Players.back(), Outcome)) {
			return false;
		}
	}
	for (auto& Player : Players) {
		if (!Player->WaitPlayers(static_cast<size_t>(Count))) {
			std::fprintf(stderr, "    the players did not all connect\n");
			return false;
		}
	}
	return true;
}

void LeaveAll(std::vector<std::unique_ptr<FP2PHarness>>& Players)
{
	for (auto& Player : Players) {
		if (Player && Player->Session) {
			Player->Session->Leave();
		}
	}
	Loop()->RunFor(0.3);
}

std::string Str(int64_t Number)
{
	return std::to_string(Number);
}

} // namespace

INTEGRATION_TEST("p2p: two players in a queue: transport relay, host, players and their options, the round, Send / SendTo / Broadcast, Leave")
{
	auto A = MakeP2P();
	auto B = MakeP2P();
	REQUIRE(SignIn(*A) && SignIn(*B));
	const std::string Queue = UniqueQueue();
	FJoin JoinA;
	A->Client->JoinQueue(Queue, Size(2, "{\"skin\":\"red\"}"), Into(JoinA));
	REQUIRE(Adopt(*A, JoinA));
	// alone in the queue room: the host, with nobody else yet
	CHECK_EQ(A->Session->Transport(), std::string("relay"));
	CHECK(A->Session->IsHost());
	CHECK_EQ(A->Session->Host().Id, A->Id());
	CHECK_EQ(A->Session->Code().size(), size_t(6));
	CHECK_EQ(A->Session->Me().Seat, 0);
	CHECK(A->Session->Round().IsNull());

	FJoin JoinB;
	B->Client->JoinQueue(Queue, Size(2, "{\"skin\":\"blue\"}"), Into(JoinB));
	REQUIRE(Adopt(*B, JoinB));
	CHECK_EQ(B->Session->Code(), A->Session->Code());
	CHECK(!B->Session->IsHost());
	CHECK_EQ(B->Session->Host().Id, A->Id());
	CHECK_EQ(B->Session->Me().Seat, 1);
	REQUIRE(A->WaitPlayers(2) && B->WaitPlayers(2));
	CHECK_EQ(B->Session->Players()[0].Id, A->Id());
	CHECK_EQ(B->Session->Players()[1].Id, B->Id());
	CHECK_EQ(B->Session->Host().Name, A->Session->Me().Name);
	CHECK_EQ(A->Seen.Hosts, std::vector<std::string>({Str(A->Id()) + " me"}));
	CHECK_EQ(B->Seen.Hosts, std::vector<std::string>({Str(A->Id())}));
	CHECK_EQ(B->Session->Transport(), std::string("relay"));
	// each player's game sees what the other joined with
	CHECK(A->Session->Players()[1].Options == J("{\"skin\":\"blue\"}"));
	CHECK(B->Session->Players()[0].Options == J("{\"skin\":\"red\"}"));

	// the round: made when the second player joined, with a game round for each
	REQUIRE(Loop()->RunUntil([&]() { return !A->Session->Round().IsNull() && !B->Session->Round().IsNull(); }, Timeout));
	CHECK(A->Session->Round() == B->Session->Round());
	CHECK(A->Session->Round().Get("multiplayerGameRoundId").AsInt() > 0);
	CHECK(A->Session->Round().Get("gameRoundIds").Get(Str(A->Id())).AsInt() > 0);
	CHECK(A->Session->Round().Get("gameRoundIds").Get(Str(B->Id())).AsInt() > 0);
	CHECK_EQ(A->Seen.Rounds.size(), size_t(1));
	CHECK_EQ(B->Seen.Rounds.size(), size_t(1));

	// messages both ways, with nested data
	const std::string Data = "{\"pos\":{\"x\":12,\"y\":-3.75},\"list\":[1,\"two\",true,null,[{\"deep\":\"yes\"}]],\"text\":\"h\xc3\xa9llo\"}";
	CHECK(B->Session->Send("move", J(Data)));
	CHECK(A->WaitMessage("move " + Json::Write(J(Data)) + " from " + Str(B->Id())));
	CHECK(A->Session->SendTo(B->Id(), "you", Value(1)));
	CHECK(B->WaitMessage("you 1 from " + Str(A->Id())));
	CHECK(A->Session->Broadcast("go", Value("now")));
	CHECK(B->WaitMessage("go \"now\" from " + Str(A->Id())));
	CHECK(B->Session->Broadcast("back", Value(2)));
	CHECK(A->WaitMessage("back 2 from " + Str(B->Id())));
	CHECK(A->Session->Send("self", Value(3)));
	CHECK(A->Seen.HasMessage("self 3 from " + Str(A->Id())));
	Loop()->RunFor(0.3);
	CHECK(!B->Seen.HasMessage("back 2 from " + Str(B->Id())));
	CHECK(!A->Seen.HasMessage("go \"now\" from " + Str(A->Id())));

	// a third player asking for the same queue gets a room of their own: this one is full
	auto C = MakeP2P();
	REQUIRE(SignIn(*C));
	FJoin JoinC;
	C->Client->JoinQueue(Queue, Size(2), Into(JoinC));
	REQUIRE(Adopt(*C, JoinC));
	CHECK(C->Session->Code() != A->Session->Code());
	CHECK(C->Session->IsHost());

	// leaving: 'left' for the one who leaves
	B->Session->Leave();
	REQUIRE(B->WaitClosed());
	CHECK_EQ(B->Seen.Closed, std::vector<std::string>({"left"}));
	CHECK(A->WaitPlayers(1));
	A->Session->Leave();
	C->Session->Leave();
	Loop()->RunFor(0.3);
	CHECK_EQ(A->Seen.Closed, std::vector<std::string>({"left"}));
	// of GameFuse's P2P routes only the setup is asked for: rooms live on the multiplayer server
	size_t SetupCalls = 0;
	for (const FP2PHarness* Player : {A.get(), B.get(), C.get()}) {
		for (const FPosixHttp::FRecord& Record : *Player->RawHttp->Requests) {
			if (Record.Url.find("/api/v3/p2p/") != std::string::npos) {
				CHECK(Record.Url.find("/api/v3/p2p/config") != std::string::npos);
				++SetupCalls;
			}
		}
	}
	CHECK_EQ(SetupCalls, size_t(3)); // one before each join
}

INTEGRATION_TEST("p2p: three players: messages reach the right players through the host; 48 KB limit")
{
	std::vector<std::unique_ptr<FP2PHarness>> P;
	REQUIRE(MakeRoom(3, 3, P));
	FP2PHarness& A = *P[0];
	FP2PHarness& B = *P[1];
	FP2PHarness& C = *P[2];
	CHECK(A.Session->IsHost() && !B.Session->IsHost() && !C.Session->IsHost());
	CHECK_EQ(C.Session->Host().Id, A.Id());
	CHECK_EQ(C.Session->Me().Seat, 2);
	CHECK_EQ(A.Session->Code(), C.Session->Code());

	// client to client goes through the host, and only to that client
	CHECK(B.Session->SendTo(C.Id(), "psst", J("{\"n\":1}")));
	CHECK(C.WaitMessage("psst {\"n\":1} from " + Str(B.Id())));
	// client broadcast: the host and the other client, not the sender
	CHECK(C.Session->Broadcast("hello", Value("all")));
	CHECK(A.WaitMessage("hello \"all\" from " + Str(C.Id())));
	CHECK(B.WaitMessage("hello \"all\" from " + Str(C.Id())));
	// host broadcast: both clients
	CHECK(A.Session->Broadcast("start", Value(1)));
	CHECK(B.WaitMessage("start 1 from " + Str(A.Id())));
	CHECK(C.WaitMessage("start 1 from " + Str(A.Id())));
	// host to one client; client to the host
	CHECK(A.Session->SendTo(C.Id(), "only-c", Value(true)));
	CHECK(C.WaitMessage("only-c true from " + Str(A.Id())));
	CHECK(B.Session->Send("input", Value(5)));
	CHECK(A.WaitMessage("input 5 from " + Str(B.Id())));
	// a client can address the host by id too
	CHECK(C.Session->SendTo(A.Id(), "to-host", Value(6)));
	CHECK(A.WaitMessage("to-host 6 from " + Str(C.Id())));
	Loop()->RunFor(0.3);
	CHECK(!A.Seen.HasMessage("psst {\"n\":1} from " + Str(B.Id())));
	CHECK(!C.Seen.HasMessage("hello \"all\" from " + Str(C.Id())));
	CHECK(!B.Seen.HasMessage("only-c true from " + Str(A.Id())));
	CHECK(!A.Seen.HasMessage("start 1 from " + Str(A.Id())));

	// a message of 40 KB gets through; one over 48 KB is refused with a clear error
	const Value Big = Value::MakeObject().Set("blob", std::string(40000, 'x'));
	std::string Error;
	CHECK(A.Session->Broadcast("big", Big, &Error));
	CHECK(B.WaitMessage("big " + Json::Write(Big) + " from " + Str(A.Id())));
	CHECK(C.Session->Send("big-up", Big, &Error));
	CHECK(A.WaitMessage("big-up " + Json::Write(Big) + " from " + Str(C.Id())));
	const Value TooBig = Value::MakeObject().Set("blob", std::string(50000, 'x'));
	CHECK(!C.Session->Send("too-big", TooBig, &Error));
	CHECK(Error.find("\"too-big\" message is 50011 bytes as JSON; the limit is 49152 (48 KB)") != std::string::npos);
	LeaveAll(P);
}

INTEGRATION_TEST("p2p: SetState and UpdateState (nested merge, null removes, arrays replace) reach clients and a player who joins later")
{
	std::vector<std::unique_ptr<FP2PHarness>> P;
	REQUIRE(MakeRoom(2, 3, P));
	FP2PHarness& A = *P[0];
	FP2PHarness& B = *P[1];
	CHECK(B.Session->State() == J("{}"));

	CHECK(A.Session->SetState(J("{\"score\":{\"a\":0,\"b\":0},\"items\":[1,2,3],\"phase\":\"lobby\",\"temp\":{\"x\":1}}")));
	REQUIRE(B.WaitState("{\"score\":{\"a\":0,\"b\":0},\"items\":[1,2,3],\"phase\":\"lobby\",\"temp\":{\"x\":1}}"));
	CHECK(B.Seen.States.back().find(" | whole") != std::string::npos);
	CHECK(A.Seen.States.back().find(" | whole") != std::string::npos);

	// nested merge, null removes, arrays replace
	CHECK(A.Session->UpdateState(J("{\"score\":{\"b\":7},\"items\":[9],\"temp\":null,\"phase\":\"play\",\"deep\":{\"er\":{\"k\":1}}}")));
	const std::string Merged = "{\"score\":{\"a\":0,\"b\":7},\"items\":[9],\"phase\":\"play\",\"deep\":{\"er\":{\"k\":1}}}";
	REQUIRE(B.WaitState(Merged));
	CHECK(A.Session->State() == J(Merged));
	CHECK(B.Seen.States.back().find(" | {\"score\":{\"b\":7}") != std::string::npos); // the client sees the patch
	CHECK(A.Seen.States.back().find(" | {\"score\":{\"b\":7}") != std::string::npos); // and so does the host
	CHECK(A.Session->UpdateState(J("{\"deep\":{\"er\":{\"k\":null,\"j\":2}}}")));
	const std::string Later = "{\"score\":{\"a\":0,\"b\":7},\"items\":[9],\"phase\":\"play\",\"deep\":{\"er\":{\"j\":2}}}";
	REQUIRE(B.WaitState(Later));
	CHECK_EQ(B.Session->StateVersion(), A.Session->StateVersion());
	CHECK_EQ(A.Session->StateVersion(), 3);

	// a player who joins later gets the whole state
	P.push_back(MakeP2P());
	FP2PHarness& C = *P[2];
	REQUIRE(SignIn(C));
	FJoin JoinC;
	C.Client->JoinRoom(A.Session->Code(), J("{}"), Into(JoinC));
	REQUIRE(Adopt(C, JoinC));
	REQUIRE(C.WaitState(Later));
	CHECK_EQ(C.Session->StateVersion(), 3);
	CHECK(C.Seen.States.back().find(" | whole") != std::string::npos);
	// and follows the changes after that
	CHECK(A.Session->UpdateState(J("{\"phase\":\"end\"}")));
	REQUIRE(C.WaitState("{\"score\":{\"a\":0,\"b\":7},\"items\":[9],\"phase\":\"end\",\"deep\":{\"er\":{\"j\":2}}}"));
	REQUIRE(B.WaitState("{\"score\":{\"a\":0,\"b\":7},\"items\":[9],\"phase\":\"end\",\"deep\":{\"er\":{\"j\":2}}}"));
	// the later player's game round is added to the round
	CHECK(Loop()->RunUntil([&]() { return C.Session->Round().Get("gameRoundIds").Get(Str(C.Id())).AsInt() > 0 && A.Session->Round().Get("gameRoundIds").Get(Str(C.Id())).AsInt() > 0; }, Timeout));

	// a client cannot change the state
	std::string Error;
	CHECK(!B.Session->SetState(J("{\"hacked\":true}"), &Error));
	CHECK(Error.find("Only the host can set the state.") == 0);
	CHECK(!C.Session->UpdateState(J("{\"hacked\":true}"), &Error));
	CHECK(Error.find("Only the host can change the state.") == 0);
	Loop()->RunFor(0.3);
	CHECK(A.Session->State().Find("hacked") == nullptr);
	LeaveAll(P);
}

INTEGRATION_TEST("p2p: Lock, Kick and End with results; host-only calls fail on a client")
{
	std::vector<std::unique_ptr<FP2PHarness>> P;
	REQUIRE(MakeRoom(3, 4, P));
	FP2PHarness& A = *P[0];
	FP2PHarness& B = *P[1];
	FP2PHarness& C = *P[2];
	REQUIRE(Loop()->RunUntil([&]() { return !A.Session->Round().IsNull(); }, Timeout));

	// a client calling a host-only function fails with a clear error, and nothing happens
	std::string Error;
	CHECK(!B.Session->Lock(&Error));
	CHECK(Error.find("Only the host can lock the room.") == 0);
	CHECK(!B.Session->Kick(C.Id(), "no", &Error));
	CHECK(Error.find("Only the host can kick a player.") == 0);
	CHECK(!C.Session->End(Value(), Value(), &Error));
	CHECK(Error.find("Only the host can end the session.") == 0);

	// Lock: the room has a free seat (4), but nobody else may join
	CHECK(A.Session->Lock(&Error));
	Loop()->RunFor(0.7);
	auto D = MakeP2P();
	REQUIRE(SignIn(*D));
	FJoin JoinD;
	D->Client->JoinRoom(A.Session->Code(), J("{}"), Into(JoinD));
	REQUIRE(Wait(JoinD));
	CHECK(!JoinD.Session);
	CHECK_EQ(JoinD.Error.Code, std::string("full"));
	CHECK(JoinD.Error.Message.find("full") != std::string::npos);
	CHECK(B.Seen.Closed.empty() && C.Seen.Closed.empty());

	// Kick: that player closes with 'kicked' and the reason; the others carry on
	CHECK(A.Session->Kick(C.Id(), "afk", &Error));
	REQUIRE(C.WaitClosed());
	CHECK_EQ(C.Seen.Closed, std::vector<std::string>({"kicked: afk"}));
	CHECK(A.WaitPlayers(2));
	CHECK(B.WaitPlayers(2));
	CHECK(B.Seen.Closed.empty());
	CHECK(B.Session->Send("still", Value(1)));
	CHECK(A.WaitMessage("still 1 from " + Str(B.Id())));

	// End with results: everyone closes with 'ended'
	Value Results = Value::MakeArray();
	Results.Push(Value::MakeObject().Set("userId", A.Id()).Set("score", 7).Set("place", 1));
	Results.Push(Value::MakeObject().Set("userId", B.Id()).Set("score", 3).Set("place", 2).Set("metadata", J("{\"hits\":2}")));
	CHECK(A.Session->End(Results, J("{\"map\":\"x\"}"), &Error));
	REQUIRE(A.WaitClosed() && B.WaitClosed());
	CHECK_EQ(A.Seen.Closed, std::vector<std::string>({"ended"}));
	CHECK_EQ(B.Seen.Closed, std::vector<std::string>({"ended"}));
	// nothing can be done with a closed session
	CHECK(!A.Session->SetState(J("{}"), &Error));
	CHECK(Error.find("This session is closed") == 0);
}

INTEGRATION_TEST("p2p: the host leaves and the next player becomes host with the state kept")
{
	std::vector<std::unique_ptr<FP2PHarness>> P;
	REQUIRE(MakeRoom(3, 3, P));
	FP2PHarness& A = *P[0];
	FP2PHarness& B = *P[1];
	FP2PHarness& C = *P[2];
	CHECK(A.Session->SetState(J("{\"score\":3,\"board\":[1,2]}")));
	CHECK(A.Session->UpdateState(J("{\"turn\":\"b\"}")));
	const std::string Kept = "{\"score\":3,\"board\":[1,2],\"turn\":\"b\"}";
	REQUIRE(B.WaitState(Kept) && C.WaitState(Kept));

	A.Session->Leave();
	REQUIRE(A.WaitClosed());
	CHECK_EQ(A.Seen.Closed, std::vector<std::string>({"left"}));

	// the next seat becomes host, with the state it had
	REQUIRE(Loop()->RunUntil([&]() { return B.Session->IsHost() && C.Session->Host().Id == B.Id(); }, Timeout));
	CHECK(!C.Session->IsHost());
	CHECK(B.Session->State() == J(Kept));
	CHECK_EQ(B.Seen.Hosts, std::vector<std::string>({Str(A.Id()), Str(B.Id()) + " me"}));
	CHECK_EQ(C.Seen.Hosts, std::vector<std::string>({Str(A.Id()), Str(B.Id())}));
	REQUIRE(B.WaitPlayers(2) && C.WaitPlayers(2));
	CHECK(B.Seen.Closed.empty() && C.Seen.Closed.empty());

	// the new host changes the state and the other player follows; messages flow again
	REQUIRE(Loop()->RunUntil([&]() { return C.Session->StateVersion() == B.Session->StateVersion(); }, Timeout));
	CHECK(C.Session->State() == J(Kept));
	std::string Error;
	CHECK(B.Session->UpdateState(J("{\"score\":4}"), &Error));
	REQUIRE(C.WaitState("{\"score\":4,\"board\":[1,2],\"turn\":\"b\"}"));
	CHECK(C.Session->Send("after", Value(1)));
	CHECK(B.WaitMessage("after 1 from " + Str(C.Id())));
	CHECK(B.Session->Broadcast("from-new-host", Value(2)));
	CHECK(C.WaitMessage("from-new-host 2 from " + Str(B.Id())));
	CHECK(!C.Session->UpdateState(J("{\"score\":5}"), &Error));
	LeaveAll(P);
}

INTEGRATION_TEST("p2p: the host vanishes without leaving and the others recover")
{
	std::vector<std::unique_ptr<FP2PHarness>> P;
	REQUIRE(MakeRoom(3, 3, P));
	FP2PHarness& B = *P[1];
	FP2PHarness& C = *P[2];
	const int64_t OldHost = P[0]->Id();
	CHECK(P[0]->Session->SetState(J("{\"score\":3}")));
	REQUIRE(B.WaitState("{\"score\":3}") && C.WaitState("{\"score\":3}"));

	P[0]->Vanish(); // no leave, no goodbye

	REQUIRE(Loop()->RunUntil([&]() { return B.Session->IsHost() && C.Session->Host().Id == B.Id() && C.Session->StateVersion() == B.Session->StateVersion(); }, Timeout));
	CHECK(B.Seen.Closed.empty() && C.Seen.Closed.empty());
	CHECK(B.Session->State() == J("{\"score\":3}"));
	CHECK(C.Session->State() == J("{\"score\":3}"));
	CHECK(B.Session->Host().Id != OldHost);
	// the two who are left carry on
	std::string Error;
	CHECK(B.Session->UpdateState(J("{\"score\":9}"), &Error));
	REQUIRE(C.WaitState("{\"score\":9}"));
	CHECK(C.Session->Send("alive", Value(1)));
	CHECK(B.WaitMessage("alive 1 from " + Str(C.Id())));
	B.Session->Leave();
	C.Session->Leave();
	Loop()->RunFor(0.3);
}

INTEGRATION_TEST("p2p: a private room by its code; join errors carry a Code (not_found, full)")
{
	auto A = MakeP2P();
	REQUIRE(SignIn(*A));

	// a code nobody has
	FJoin Missing;
	A->Client->JoinRoom("ZZZZZZ", J("{}"), Into(Missing));
	REQUIRE(Wait(Missing));
	CHECK(!Missing.Session);
	CHECK_EQ(Missing.Error.Code, std::string("not_found"));
	CHECK_EQ(Missing.Error.Status, 404);
	CHECK(Missing.Error.Message.find("ZZZZZZ") != std::string::npos);

	// a room that is full
	std::vector<std::unique_ptr<FP2PHarness>> P;
	REQUIRE(MakeRoom(2, 2, P));
	FJoin Full;
	A->Client->JoinRoom(P[0]->Session->Code(), J("{}"), Into(Full));
	REQUIRE(Wait(Full));
	CHECK(!Full.Session);
	CHECK_EQ(Full.Error.Code, std::string("full"));
	CHECK_EQ(Full.Error.Status, 409);

	// a room size GameFuse does not take
	FJoin TooMany;
	A->Client->CreateRoom(Size(33), Into(TooMany));
	REQUIRE(Wait(TooMany));
	CHECK(!TooMany.Session);
	CHECK(TooMany.Error.Message.find("MaxPlayers must be from 2 to 32") == 0);

	// not signed in
	auto Nobody = MakeP2P();
	FJoin NotSignedIn;
	Nobody->Client->CreateRoom(Size(2), Into(NotSignedIn));
	REQUIRE(Wait(NotSignedIn));
	CHECK(NotSignedIn.Error.Message.find("Sign in before joining") == 0);
	LeaveAll(P);
}

INTEGRATION_TEST("p2p: LeaveQueue closes a waiting session with 'left' and cancels a join on its way")
{
	auto A = MakeP2P();
	REQUIRE(SignIn(*A));
	FJoin JoinA;
	A->Client->JoinQueue(UniqueQueue(), Size(2), Into(JoinA));
	REQUIRE(Adopt(*A, JoinA));
	CHECK(A->Seen.Closed.empty());
	A->Client->LeaveQueue();
	REQUIRE(A->WaitClosed());
	CHECK_EQ(A->Seen.Closed, std::vector<std::string>({"left"}));

	// a JoinQueue still on its way fails with 'cancelled'
	FJoin Early;
	A->Client->JoinQueue(UniqueQueue(), Size(2), Into(Early));
	A->Client->LeaveQueue();
	REQUIRE(Wait(Early));
	CHECK(!Early.Session);
	CHECK_EQ(Early.Error.Code, std::string("cancelled"));
	Loop()->RunFor(0.5);

	// a matched session is not touched by LeaveQueue
	auto B = MakeP2P();
	auto C = MakeP2P();
	REQUIRE(SignIn(*B) && SignIn(*C));
	const std::string Queue = UniqueQueue();
	FJoin JoinB;
	FJoin JoinC;
	B->Client->JoinQueue(Queue, Size(2), Into(JoinB));
	REQUIRE(Adopt(*B, JoinB));
	C->Client->JoinQueue(Queue, Size(2), Into(JoinC));
	REQUIRE(Adopt(*C, JoinC));
	REQUIRE(B->WaitPlayers(2));
	B->Client->LeaveQueue();
	Loop()->RunFor(0.5);
	CHECK(B->Seen.Closed.empty());
	B->Session->Leave();
	C->Session->Leave();
	Loop()->RunFor(0.3);
}

INTEGRATION_TEST("p2p: a game set up for room code on the servers fails with Code wrong_setup")
{
	auto Player = MakeP2P();
	FP2PClientConfig Config = Player->Client->Config();
	Config.GameId = Stack().GameId;
	Config.GameToken = Stack().GameToken;
	FPlatform Platform;
	Platform.Http = Player->Http;
	Platform.Sockets = Player->Sockets;
	Platform.Scheduler = std::make_shared<FLoopScheduler>(Loop());
	Player->Client = FP2PClient::Create(Config, Platform);
	REQUIRE(SignIn(*Player));
	FJoin Outcome;
	Player->Client->CreateRoom(Size(2), Into(Outcome));
	REQUIRE(Wait(Outcome));
	CHECK(!Outcome.Session);
	CHECK_EQ(Outcome.Error.Code, std::string("wrong_setup"));
	CHECK(Outcome.Error.Message.find("not set up for P2P Multiplayer") != std::string::npos);
	CHECK(Outcome.Error.Message.find("choose the P2P Multiplayer setup") != std::string::npos);
}

INTEGRATION_TEST("p2p: every player's options are in the player list")
{
	std::vector<std::unique_ptr<FP2PHarness>> P;
	REQUIRE(MakeRoom(3, 3, P));
	const std::vector<std::string> Skins = {"red", "p1", "p2"};
	for (auto& Player : P) {
		REQUIRE(Player->Session->Players().size() == 3);
		for (size_t Index = 0; Index < 3; ++Index) {
			CHECK(Player->Session->Players()[Index].Options == J("{\"skin\":\"" + Skins[Index] + "\"}"));
		}
	}
	LeaveAll(P);
}
