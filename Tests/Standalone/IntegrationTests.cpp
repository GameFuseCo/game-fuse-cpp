// Integration tests: the core plus the POSIX platform against the shared GameFuse test
// stack (fake Rails + the real multiplayer host, game-fuse-rails/multiplayer/scripts/test-stack.mjs).
// SDK test room: 2 players; echo/broadcast; 'end' -> closed 'ended'; 'kickme' -> closed
// 'kicked'; 'whoami' -> 'you'; joined/dropped/returned/left broadcasts; reconnectSeconds 3.

#include <memory>
#include <set>
#include <string>
#include <vector>

#include "GFMPClient.h"
#include "GFMPJson.h"
#include "IntegrationSupport.h"
#include "PosixPlatform.h"
#include "TestFramework.h"

using namespace GameFuseMP;
using namespace GameFuseMPTest;

namespace {

const double Timeout = 15;

struct FPlayerHarness
{
	std::shared_ptr<FPosixHttp> Http;
	std::shared_ptr<FPosixWebSocketFactory> Sockets;
	std::shared_ptr<FMemoryStorage> Storage;
	std::shared_ptr<FMemoryStorage> Session;
	std::shared_ptr<FClient> Client;
	std::shared_ptr<FRoom> Room;

	std::vector<std::pair<std::string, Value>> Messages;
	std::vector<std::string> Closed;
	std::string Detail;
	int Reconnecting = 0;
	int Reconnected = 0;
	std::vector<FPlayer> Players;

	void Listen()
	{
		Room->OnMessage([this](const std::string& Type, const Value& Data) { Messages.emplace_back(Type, Data); });
		Room->OnPlayers([this](const std::vector<FPlayer>& List) { Players = List; });
		Room->OnReconnecting([this]() { ++Reconnecting; });
		Room->OnReconnected([this]() { ++Reconnected; });
		Room->OnClosed([this](const std::string& Reason, const std::string& InDetail) {
			Closed.push_back(Reason);
			Detail = InDetail;
		});
	}

	/** The first message of Type that matches (waiting for it). */
	const Value* WaitFor(const std::string& Type, std::function<bool(const Value&)> Matches = nullptr)
	{
		const Value* Found = nullptr;
		Loop()->RunUntil([&]() {
			for (const auto& Message : Messages) {
				if (Message.first == Type && (!Matches || Matches(Message.second))) {
					Found = &Message.second;
					return true;
				}
			}
			return false;
		}, Timeout);
		return Found;
	}

	bool WaitClosed()
	{
		return Loop()->RunUntil([this]() { return !Closed.empty(); }, Timeout);
	}
};

std::unique_ptr<FPlayerHarness> MakePlayer(bool bAutoReconnect = true, std::shared_ptr<FMemoryStorage> Storage = nullptr, std::shared_ptr<FMemoryStorage> Session = nullptr)
{
	auto Player = std::make_unique<FPlayerHarness>();
	Player->Http = std::make_shared<FPosixHttp>(Loop());
	Player->Sockets = std::make_shared<FPosixWebSocketFactory>(Loop());
	Player->Storage = Storage ? Storage : std::make_shared<FMemoryStorage>();
	Player->Session = Session ? Session : std::make_shared<FMemoryStorage>();
	FClientConfig Config;
	Config.ApiUrl = Stack().ApiUrl;
	Config.GameId = Stack().GameId;
	Config.GameToken = Stack().GameToken;
	Config.bAutoReconnect = bAutoReconnect;
	FPlatform Platform;
	Platform.Http = Player->Http;
	Platform.Sockets = Player->Sockets;
	Platform.Scheduler = std::make_shared<FLoopScheduler>(Loop());
	Platform.Storage = Player->Storage;
	Platform.SessionStorage = Player->Session;
	Player->Client = FClient::Create(Config, Platform);
	return Player;
}

bool SignIn(FPlayerHarness& Player)
{
	bool bDone = false;
	FError Result;
	Player.Client->SignInAsGuest([&](const FError& Error) {
		bDone = true;
		Result = Error;
	});
	Loop()->RunUntil([&]() { return bDone; }, Timeout);
	return bDone && !Result.IsSet();
}

struct FOutcome
{
	bool bDone = false;
	std::shared_ptr<FRoom> Room;
	FError Error;
};

FClient::FJoinDone Into(FOutcome& Outcome)
{
	return [&Outcome](std::shared_ptr<FRoom> Room, const FError& Error) {
		Outcome.bDone = true;
		Outcome.Room = Room;
		Outcome.Error = Error;
	};
}

bool Wait(FOutcome& Outcome)
{
	return Loop()->RunUntil([&]() { return Outcome.bDone; }, Timeout);
}

std::string UniqueQueue()
{
	static int Count = 0;
	return "sdk-cpp-" + std::to_string(++Count) + "-" + std::to_string(static_cast<long long>(Loop()->Now() * 1000));
}

/** Two signed-in guests matched in a fresh queue, listening. */
bool MatchTwo(std::unique_ptr<FPlayerHarness>& A, std::unique_ptr<FPlayerHarness>& B, bool bAutoReconnectA = true)
{
	A = MakePlayer(bAutoReconnectA);
	B = MakePlayer();
	if (!SignIn(*A) || !SignIn(*B)) {
		return false;
	}
	const std::string Queue = UniqueQueue();
	FOutcome JoinA;
	FOutcome JoinB;
	A->Client->JoinQueue(Queue, Value::MakeObject().Set("clientVersion", "1").Set("skin", "red"), Into(JoinA));
	B->Client->JoinQueue(Queue, Value::MakeObject().Set("clientVersion", "1").Set("skin", "blue"), Into(JoinB));
	Loop()->RunUntil([&]() { return JoinA.bDone && JoinB.bDone; }, Timeout);
	if (!JoinA.Room || !JoinB.Room) {
		std::fprintf(stderr, "    join failed: %s / %s\n", JoinA.Error.Message.c_str(), JoinB.Error.Message.c_str());
		return false;
	}
	A->Room = JoinA.Room;
	B->Room = JoinB.Room;
	A->Listen();
	B->Listen();
	return true;
}

Value NestedData()
{
	Value Data = Value::MakeObject();
	Data.Set("pos", Value::MakeObject().Set("x", 12).Set("y", -3.75));
	Data.Set("list", Value::MakeArray({1, "two", true, false, Value(), Value::MakeArray({Value::MakeObject().Set("deep", "yes")})}));
	Data.Set("big", static_cast<int64_t>(4000000000LL));
	Data.Set("neg", -70000);
	Data.Set("text", "h\xc3\xa9llo");
	Data.Set("nothing", Value());
	Data.Set("ok", true);
	return Data;
}

} // namespace

INTEGRATION_TEST("not signed in: joining fails with a clear error")
{
	auto Player = MakePlayer();
	FOutcome Outcome;
	Player->Client->JoinQueue("1v1", Value::MakeObject(), Into(Outcome));
	REQUIRE(Wait(Outcome));
	CHECK(!Outcome.Room);
	CHECK(Outcome.Error.Message.find("Sign in before joining") == 0);
	CHECK(Player->Http->Requests->empty());
}

INTEGRATION_TEST("guest sign-in makes a guest once, then reuses the saved one")
{
	auto First = MakePlayer();
	REQUIRE(SignIn(*First));
	CHECK(!First->Client->Token().empty());
	CHECK(First->Client->IsGuest());
	CHECK(First->Http->Requests->size() == 1);
	std::string Saved;
	CHECK(First->Storage->Get("gamefuse.guest." + std::to_string(Stack().GameId), Saved) && Saved == First->Client->Token());

	auto Again = MakePlayer(true, First->Storage);
	REQUIRE(SignIn(*Again));
	CHECK(Again->Client->Token() == First->Client->Token());
	CHECK(Again->Http->Requests->empty());
}

INTEGRATION_TEST("a saved guest the server no longer knows (401) is replaced and the join goes through")
{
	auto Storage = std::make_shared<FMemoryStorage>();
	Storage->Set("gamefuse.guest." + std::to_string(Stack().GameId), "not-a-real-token");
	auto Player = MakePlayer(true, Storage);
	REQUIRE(SignIn(*Player));
	CHECK(Player->Client->Token() == "not-a-real-token");
	FOutcome Outcome;
	Player->Client->CreateRoom("", Value::MakeObject(), Into(Outcome));
	REQUIRE(Wait(Outcome));
	CHECK(Outcome.Room != nullptr);
	CHECK(Player->Client->Token() != "not-a-real-token");
	const auto& Requests = *Player->Http->Requests;
	REQUIRE(Requests.size() >= 3);
	CHECK(Requests[0].Status == 401);
	CHECK(Requests[1].Url.find("/api/v3/users/guest") != std::string::npos);
	if (Outcome.Room) {
		Outcome.Room->Leave();
		Loop()->RunFor(0.2);
	}
}

INTEGRATION_TEST("queue: two players matched, hello/me/seat/code, players event, buffered 'started', whoami")
{
	std::unique_ptr<FPlayerHarness> A;
	std::unique_ptr<FPlayerHarness> B;
	REQUIRE(MatchTwo(A, B));
	CHECK(A->Room->Code().size() == 6);
	CHECK(A->Room->Code() == B->Room->Code());
	CHECK(A->Room->Me().Id != B->Room->Me().Id);
	CHECK(A->Room->Me().Id > 0 && B->Room->Me().Id > 0);
	CHECK(!A->Room->Me().Name.empty());
	CHECK(std::set<int>({A->Room->Me().Seat, B->Room->Me().Seat}) == std::set<int>({0, 1}));
	CHECK(A->Room->ReconnectSeconds() == 3);

	CHECK(Loop()->RunUntil([&]() { return A->Players.size() == 2 && B->Players.size() == 2; }, Timeout));
	for (const FPlayer& Player : A->Players) {
		CHECK(Player.bConnected);
		CHECK(!Player.Name.empty());
	}

	// 'started' was broadcast when the second player came in, possibly before A listened.
	const Value* Started = A->WaitFor("started");
	REQUIRE(Started);
	CHECK(Started->Get("roomCode").AsString() == A->Room->Code());
	CHECK(Started->Get("players").Size() == 2);
	CHECK(B->WaitFor("started") != nullptr);

	A->Room->Send("whoami", Value());
	const Value* You = A->WaitFor("you");
	REQUIRE(You);
	CHECK(You->Get("id").AsInt() == A->Room->Me().Id);
	CHECK(You->Get("seat").AsInt() == A->Room->Me().Seat);
	CHECK(You->Get("options").Get("skin").AsString() == "red");
	CHECK(You->Get("options").Get("clientVersion").AsString() == "1");
	A->Room->Leave();
	B->Room->Leave();
	Loop()->RunUntil([&]() { return !A->Closed.empty() && !B->Closed.empty(); }, Timeout);
}

INTEGRATION_TEST("messages round-trip both ways with nested objects, arrays, numbers, strings, booleans, null")
{
	std::unique_ptr<FPlayerHarness> A;
	std::unique_ptr<FPlayerHarness> B;
	REQUIRE(MatchTwo(A, B));
	const Value Data = NestedData();

	CHECK(A->Room->Send("move", Data));
	const Value* AtB = B->WaitFor("move");
	REQUIRE(AtB);
	CHECK(AtB->Get("from").AsInt() == A->Room->Me().Id);
	CHECK(AtB->Get("data") == Data);
	CHECK(AtB->Get("data").Get("pos").Get("y").AsDouble() == -3.75);
	CHECK(AtB->Get("data").Get("big").AsInt() == 4000000000LL);
	CHECK(AtB->Get("data").Get("nothing").IsNull());

	CHECK(B->Room->Send("reply", Value::MakeArray({1, 2.5, "three", Value::MakeObject().Set("four", Value::MakeArray())})));
	const Value* AtA = A->WaitFor("reply");
	REQUIRE(AtA);
	CHECK(AtA->Get("from").AsInt() == B->Room->Me().Id);
	CHECK(AtA->Get("data").At(2).AsString() == "three");
	CHECK(AtA->Get("data").At(1).AsDouble() == 2.5);
	CHECK(AtA->Get("data").At(3).Get("four").IsArray());

	CHECK(A->Room->Send("plain", "just a string"));
	const Value* Plain = B->WaitFor("plain");
	REQUIRE(Plain);
	CHECK(Plain->Get("data").AsString() == "just a string");
	A->Room->Leave();
	B->Room->Leave();
	Loop()->RunUntil([&]() { return !A->Closed.empty() && !B->Closed.empty(); }, Timeout);
}

INTEGRATION_TEST("createRoom (with a game mode) + joinRoom by code; 'end' closes both with 'ended'")
{
	auto A = MakePlayer();
	auto B = MakePlayer();
	REQUIRE(SignIn(*A));
	REQUIRE(SignIn(*B));
	FOutcome Created;
	A->Client->CreateRoom("superpong", Value::MakeObject(), Into(Created)); // no such mode: runs "default"
	REQUIRE(Wait(Created));
	REQUIRE(Created.Room);
	A->Room = Created.Room;
	A->Listen();
	CHECK(A->Room->Code().size() == 6);
	bool bSentMode = false;
	for (const auto& Request : *A->Http->Requests) {
		if (Request.Url.find("/join") != std::string::npos) {
			Value Body;
			Json::Parse(Request.Body, Body);
			bSentMode = Body.Get("mode").AsString() == "create" && Body.Get("gameMode").AsString() == "superpong";
		}
	}
	CHECK(bSentMode);

	FOutcome Joined;
	B->Client->JoinRoom(A->Room->Code(), Value::MakeObject(), Into(Joined));
	REQUIRE(Wait(Joined));
	REQUIRE(Joined.Room);
	B->Room = Joined.Room;
	B->Listen();
	CHECK(B->Room->Code() == A->Room->Code());
	CHECK(B->Room->Me().Seat != A->Room->Me().Seat);
	CHECK(A->WaitFor("joined", [&](const Value& Data) { return Data.Get("id").AsInt() == B->Room->Me().Id; }) != nullptr);

	A->Room->Send("end", Value::MakeObject().Set("winner", A->Room->Me().Id));
	CHECK(A->WaitClosed());
	CHECK(B->WaitClosed());
	CHECK(A->Closed == std::vector<std::string>({"ended"}));
	CHECK(B->Closed == std::vector<std::string>({"ended"}));
}

INTEGRATION_TEST("joinRoom with a bad code fails with the server's error")
{
	auto Player = MakePlayer();
	REQUIRE(SignIn(*Player));
	FOutcome Outcome;
	Player->Client->JoinRoom("ZZZZZZ", Value::MakeObject(), Into(Outcome));
	REQUIRE(Wait(Outcome));
	CHECK(!Outcome.Room);
	CHECK(Outcome.Error.Status == 404);
	CHECK(Outcome.Error.Message.find("ZZZZZZ") != std::string::npos);
}

INTEGRATION_TEST("leave: closed 'left' here, the other side hears left/quit")
{
	std::unique_ptr<FPlayerHarness> A;
	std::unique_ptr<FPlayerHarness> B;
	REQUIRE(MatchTwo(A, B));
	A->Room->Leave();
	CHECK(A->WaitClosed());
	CHECK(A->Closed == std::vector<std::string>({"left"}));
	const int64_t Id = A->Room->Me().Id;
	const Value* Left = B->WaitFor("left", [Id](const Value& Data) { return Data.Get("id").AsInt() == Id; });
	REQUIRE(Left);
	CHECK(Left->Get("how").AsString() == "quit");
	CHECK(Loop()->RunUntil([&]() { return B->Players.size() == 1; }, Timeout));
	B->Room->Leave();
	B->WaitClosed();
}

INTEGRATION_TEST("'kickme': closed 'kicked' with the room code's reason")
{
	std::unique_ptr<FPlayerHarness> A;
	std::unique_ptr<FPlayerHarness> B;
	REQUIRE(MatchTwo(A, B));
	A->Room->Send("kickme", Value());
	CHECK(A->WaitClosed());
	CHECK(A->Closed == std::vector<std::string>({"kicked"}));
	CHECK(A->Detail == "asked to");
	const int64_t Id = A->Room->Me().Id;
	const Value* Left = B->WaitFor("left", [Id](const Value& Data) { return Data.Get("id").AsInt() == Id; });
	REQUIRE(Left);
	CHECK(Left->Get("how").AsString() == "kicked");
	B->Room->Leave();
	B->WaitClosed();
}

INTEGRATION_TEST("a dropped socket: reconnecting -> reconnected, and messages flow again")
{
	std::unique_ptr<FPlayerHarness> A;
	std::unique_ptr<FPlayerHarness> B;
	REQUIRE(MatchTwo(A, B));
	const std::string TokenBefore = A->Room->ReconnectionToken();
	auto Socket = A->Sockets->Latest();
	REQUIRE(Socket);
	Socket->ForceDrop();
	CHECK(Loop()->RunUntil([&]() { return A->Reconnecting == 1; }, Timeout));
	const int64_t Id = A->Room->Me().Id;
	CHECK(B->WaitFor("dropped", [Id](const Value& Data) { return Data.Get("id").AsInt() == Id; }) != nullptr);
	CHECK(Loop()->RunUntil([&]() { return A->Reconnected == 1; }, Timeout));
	CHECK(A->Closed.empty());
	CHECK(!A->Room->IsReconnecting());
	CHECK(A->Room->ReconnectionToken() != TokenBefore);
	CHECK(B->WaitFor("returned", [Id](const Value& Data) { return Data.Get("id").AsInt() == Id; }) != nullptr);

	A->Room->Send("again", Value::MakeObject().Set("n", 1));
	const Value* AtB = B->WaitFor("again");
	REQUIRE(AtB);
	CHECK(AtB->Get("data").Get("n").AsInt() == 1);
	B->Room->Send("back", 2);
	CHECK(A->WaitFor("back") != nullptr);
	A->Room->Leave();
	B->Room->Leave();
	Loop()->RunUntil([&]() { return !A->Closed.empty() && !B->Closed.empty(); }, Timeout);
}

INTEGRATION_TEST("autoReconnect off: a drop closes with 'lost'; resume() gets back into the held seat")
{
	std::unique_ptr<FPlayerHarness> A;
	std::unique_ptr<FPlayerHarness> B;
	REQUIRE(MatchTwo(A, B, false));
	const std::string Code = A->Room->Code();
	const int64_t Id = A->Room->Me().Id;
	// What a restarted game would find in its session storage.
	auto Saved = std::make_shared<FMemoryStorage>(*A->Session);
	REQUIRE(!Saved->Items.empty());

	A->Sockets->Latest()->ForceDrop();
	CHECK(A->WaitClosed());
	CHECK(A->Closed == std::vector<std::string>({"lost"}));
	CHECK(A->Reconnecting == 0);
	CHECK(A->Session->Items.empty());
	CHECK(B->WaitFor("dropped", [Id](const Value& Data) { return Data.Get("id").AsInt() == Id; }) != nullptr);

	auto Again = MakePlayer(true, A->Storage, Saved);
	REQUIRE(SignIn(*Again));
	FOutcome Resumed;
	Again->Client->Resume(Into(Resumed));
	REQUIRE(Wait(Resumed));
	REQUIRE(Resumed.Room);
	CHECK(Resumed.Room->Code() == Code);
	CHECK(Resumed.Room->Me().Id == Id);
	CHECK(B->WaitFor("returned", [Id](const Value& Data) { return Data.Get("id").AsInt() == Id; }) != nullptr);

	// Nothing to resume -> no room, no error.
	auto Fresh = MakePlayer();
	FOutcome None;
	Fresh->Client->Resume(Into(None));
	REQUIRE(Wait(None));
	CHECK(!None.Room && !None.Error.IsSet());

	Again->Room = Resumed.Room;
	Again->Listen();
	Again->Room->Leave();
	B->Room->Leave();
	Loop()->RunUntil([&]() { return !Again->Closed.empty() && !B->Closed.empty(); }, Timeout);
}
