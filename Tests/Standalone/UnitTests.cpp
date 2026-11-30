// Unit tests for the multiplayer core: msgpack, frames, JSON, URLs, and the room state
// machine driven through fake HTTP / WebSocket / clock implementations.

#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "GFMPClient.h"
#include "GFMPJson.h"
#include "GFMPMsgPack.h"
#include "GFMPProtocol.h"
#include "GFMPRoom.h"
#include "TestFramework.h"

using namespace GameFuseMP;

namespace {

using FBytes = std::vector<uint8_t>;

FBytes Pack(const Value& InValue)
{
	return MsgPack::Encode(InValue);
}

Value Unpack(const FBytes& Bytes)
{
	Value Out;
	MsgPack::Decode(Bytes, Out);
	return Out;
}

Value ParseJson(const std::string& Text)
{
	Value Out;
	Json::Parse(Text, Out);
	return Out;
}

// ---- fakes ----

class FFakeScheduler : public IScheduler
{
public:

	double Time = 0;
	struct FTimer
	{
		double At;
		std::function<void()> Callback;
	};
	std::map<uint64_t, FTimer> Timers;
	uint64_t Next = 1;

	double Now() override { return Time; }
	uint64_t After(double Seconds, std::function<void()> Callback) override
	{
		Timers[Next] = FTimer{Time + Seconds, std::move(Callback)};
		return Next++;
	}
	void Cancel(uint64_t TimerId) override { Timers.erase(TimerId); }

	/** Moves the clock forward, firing timers in order. */
	void Advance(double Seconds)
	{
		const double Target = Time + Seconds;
		while (true) {
			auto Due = Timers.end();
			for (auto It = Timers.begin(); It != Timers.end(); ++It) {
				if (It->second.At <= Target + 1e-9 && (Due == Timers.end() || It->second.At < Due->second.At)) {
					Due = It;
				}
			}
			if (Due == Timers.end()) {
				break;
			}
			Time = std::max(Time, Due->second.At);
			std::function<void()> Callback = std::move(Due->second.Callback);
			Timers.erase(Due);
			Callback();
		}
		Time = Target;
	}
};

struct FFakeCall : public IHttpCall
{
	std::string Url;
	FHeaders Headers;
	std::string Body;
	FHttpDone Done;
	bool bCancelled = false;
	bool bAnswered = false;
	void Cancel() override { bCancelled = true; }

	std::string Header(const std::string& Name) const
	{
		for (const auto& Pair : Headers) {
			if (Pair.first == Name) {
				return Pair.second;
			}
		}
		return std::string();
	}
	void Respond(int Status, const std::string& ResponseBody)
	{
		bAnswered = true;
		FHttpResponse Response;
		Response.bConnected = true;
		Response.Status = Status;
		Response.Body = ResponseBody;
		Done(Response);
	}
	void Unreachable()
	{
		bAnswered = true;
		Done(FHttpResponse());
	}
};

class FFakeHttp : public IHttp
{
public:

	std::vector<std::shared_ptr<FFakeCall>> Calls;
	std::shared_ptr<IHttpCall> Post(const std::string& Url, const FHeaders& Headers, const std::string& Body, FHttpDone Done) override
	{
		auto Call = std::make_shared<FFakeCall>();
		Call->Url = Url;
		Call->Headers = Headers;
		Call->Body = Body;
		Call->Done = std::move(Done);
		Calls.push_back(Call);
		return Call;
	}
	std::shared_ptr<FFakeCall> Last() { return Calls.empty() ? nullptr : Calls.back(); }
};

class FFakeSocket : public IWebSocket
{
public:

	std::string Url;
	FWebSocketEvents Events;
	std::vector<FBytes> Sent;
	bool bConnectCalled = false;
	int CloseCalledWith = 0;

	void Connect() override { bConnectCalled = true; }
	void Send(const std::vector<uint8_t>& Data) override { Sent.push_back(Data); }
	void Close(int Code, const std::string&) override { CloseCalledWith = Code; }

	void Receive(const FBytes& Bytes) { Events.OnMessage(Bytes); }
	void ServerSends(const std::string& Type, const Value& Data) { Receive(Frames::RoomData(Type, &Data)); }
	void ServerCloses(int Code) { Events.OnClosed(Code, ""); }
};

class FFakeSockets : public IWebSocketFactory
{
public:

	std::vector<std::shared_ptr<FFakeSocket>> Made;
	std::shared_ptr<IWebSocket> Create(const std::string& Url, FWebSocketEvents Events) override
	{
		auto Socket = std::make_shared<FFakeSocket>();
		Socket->Url = Url;
		Socket->Events = std::move(Events);
		Made.push_back(Socket);
		return Socket;
	}
	std::shared_ptr<FFakeSocket> Last() { return Made.empty() ? nullptr : Made.back(); }
};

struct FWorld
{
	std::shared_ptr<FFakeScheduler> Clock = std::make_shared<FFakeScheduler>();
	std::shared_ptr<FFakeHttp> Http = std::make_shared<FFakeHttp>();
	std::shared_ptr<FFakeSockets> Sockets = std::make_shared<FFakeSockets>();
	std::shared_ptr<FMemoryStorage> Storage = std::make_shared<FMemoryStorage>();
	std::shared_ptr<FMemoryStorage> Session = std::make_shared<FMemoryStorage>();
	std::shared_ptr<FClient> Client;

	explicit FWorld(bool bAutoReconnect = true)
	{
		FClientConfig Config;
		Config.ApiUrl = "http://api.test/";
		Config.GameId = 7;
		Config.GameToken = "game-token";
		Config.bAutoReconnect = bAutoReconnect;
		FPlatform Platform;
		Platform.Http = Http;
		Platform.Sockets = Sockets;
		Platform.Scheduler = Clock;
		Platform.Storage = Storage;
		Platform.SessionStorage = Session;
		Client = FClient::Create(Config, Platform);
	}
};

Value Reservation(const std::string& RoomId)
{
	Value Room = Value::MakeObject();
	Room.Set("processId", "proc1");
	Room.Set("roomId", RoomId);
	Room.Set("name", "gf");
	Value Out = Value::MakeObject();
	Out.Set("room", Room);
	Out.Set("sessionId", "sess1");
	return Out;
}

Value Hello(int64_t Id, int Seat, int ReconnectSeconds)
{
	Value Me = Value::MakeObject();
	Me.Set("id", Id);
	Me.Set("name", "Guest-" + std::to_string(Id));
	Me.Set("seat", Seat);
	Value Out = Value::MakeObject();
	Out.Set("me", Me);
	Out.Set("code", "ABC123");
	Out.Set("reconnectSeconds", ReconnectSeconds);
	return Out;
}

struct FJoinOutcome
{
	bool bDone = false;
	std::shared_ptr<FRoom> Room;
	FError Error;
};

FClient::FJoinDone Capture(FJoinOutcome& Outcome)
{
	return [&Outcome](std::shared_ptr<FRoom> Room, const FError& Error) {
		Outcome.bDone = true;
		Outcome.Room = Room;
		Outcome.Error = Error;
	};
}

/** Takes a fake client through a whole queue join. */
std::shared_ptr<FRoom> JoinFake(FWorld& World, int ReconnectSeconds = 3)
{
	World.Client->UseToken("user-token");
	FJoinOutcome Outcome;
	World.Client->JoinQueue("1v1", Value::MakeObject(), Capture(Outcome));
	World.Http->Last()->Respond(200, R"({"ticket":"T1","host_url":"ws://host.test:2567","expires_in":60})");
	World.Http->Last()->Respond(200, Json::Write(Value::MakeObject().Set("reservation", Reservation("room1"))));
	auto Socket = World.Sockets->Last();
	Socket->Receive(Frames::ServerJoinRoom("tok1", "none"));
	Socket->ServerSends("hello", Hello(11, 0, ReconnectSeconds));
	return Outcome.Room;
}

struct FEvents
{
	std::vector<std::pair<std::string, Value>> Messages;
	std::vector<std::string> Closed;
	std::string Detail;
	int Reconnecting = 0;
	int Reconnected = 0;
	std::vector<FPlayer> Players;

	void Listen(const std::shared_ptr<FRoom>& Room)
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
};

} // namespace

// ---- msgpack ----

UNIT_TEST("msgpack encodes each type in its smallest form")
{
	CHECK(Pack(Value()) == FBytes({0xc0}));
	CHECK(Pack(true) == FBytes({0xc3}));
	CHECK(Pack(false) == FBytes({0xc2}));
	CHECK(Pack(5) == FBytes({0x05}));
	CHECK(Pack(127) == FBytes({0x7f}));
	CHECK(Pack(128) == FBytes({0xcc, 0x80}));
	CHECK(Pack(65535) == FBytes({0xcd, 0xff, 0xff}));
	CHECK(Pack(70000) == FBytes({0xce, 0x00, 0x01, 0x11, 0x70}));
	CHECK(Pack(static_cast<int64_t>(1) << 40) == FBytes({0xcf, 0, 0, 0x01, 0, 0, 0, 0, 0}));
	CHECK(Pack(-1) == FBytes({0xff}));
	CHECK(Pack(-32) == FBytes({0xe0}));
	CHECK(Pack(-33) == FBytes({0xd0, 0xdf}));
	CHECK(Pack(-200) == FBytes({0xd1, 0xff, 0x38}));
	CHECK(Pack(-40000) == FBytes({0xd2, 0xff, 0xff, 0x63, 0xc0}));
	CHECK(Pack(-(static_cast<int64_t>(1) << 40)) == FBytes({0xd3, 0xff, 0xff, 0xff, 0, 0, 0, 0, 0}));
	CHECK(Pack(1.5) == FBytes({0xcb, 0x3f, 0xf8, 0, 0, 0, 0, 0, 0}));
	CHECK(Pack("hi") == FBytes({0xa2, 'h', 'i'}));
	CHECK(Pack(std::string(40, 'x'))[0] == 0xd9);
	CHECK(Pack(std::string(40, 'x'))[1] == 40);
	FBytes Long = Pack(std::string(300, 'x'));
	CHECK(Long[0] == 0xda && Long[1] == 0x01 && Long[2] == 0x2c && Long.size() == 303);
	FBytes Huge = Pack(std::string(70000, 'x'));
	CHECK(Huge[0] == 0xdb && Huge.size() == 70005);
	CHECK(Pack(Value::MakeBinary({1, 2})) == FBytes({0xc4, 0x02, 1, 2}));
	CHECK(Pack(Value::MakeArray({1, "a"})) == FBytes({0x92, 0x01, 0xa1, 'a'}));
	Value Sixteen = Value::MakeArray();
	for (int Index = 0; Index < 16; ++Index) {
		Sixteen.Push(Index);
	}
	FBytes Array16 = Pack(Sixteen);
	CHECK(Array16[0] == 0xdc && Array16[1] == 0x00 && Array16[2] == 0x10);
	CHECK(Pack(Value::MakeObject().Set("a", 1)) == FBytes({0x81, 0xa1, 'a', 0x01}));
}

UNIT_TEST("msgpack decodes msgpackr output: float32, u64, int widths, undefined")
{
	CHECK(Unpack({0xca, 0x3f, 0xc0, 0x00, 0x00}).AsDouble() == 1.5);
	CHECK(Unpack({0xca, 0x3f, 0xc0, 0x00, 0x00}).IsFloat());
	CHECK(Unpack({0xcf, 0, 0, 0, 0x01, 0, 0, 0, 0}).AsInt() == (static_cast<int64_t>(1) << 32));
	CHECK(Unpack({0xcc, 0xff}).AsInt() == 255);
	CHECK(Unpack({0xd0, 0x80}).AsInt() == -128);
	CHECK(Unpack({0xd1, 0x80, 0x00}).AsInt() == -32768);
	CHECK(Unpack({0xd2, 0x80, 0, 0, 0}).AsInt() == -2147483648LL);
	CHECK(Unpack({0xe0}).AsInt() == -32);
	CHECK(Unpack({0xd4, 0x00, 0x00}).IsNull()); // msgpackr's undefined
	CHECK(Unpack({0xc4, 0x02, 9, 8}).AsBinary() == FBytes({9, 8}));
	CHECK(Unpack({0xd9, 0x02, 'o', 'k'}).AsString() == "ok");
	CHECK(Unpack({0xde, 0x00, 0x01, 0xa1, 'k', 0xc3}).Get("k").AsBool());
	CHECK(Unpack({0x81, 0x01, 0xa1, 'v'}).Get("1").AsString() == "v"); // a number key becomes a string
}

UNIT_TEST("msgpack round-trips nested JSON-like values")
{
	Value Inner = Value::MakeObject();
	Inner.Set("list", Value::MakeArray({1, -2, 3.25, "x", true, false, Value()}));
	Inner.Set("deep", Value::MakeObject().Set("big", static_cast<int64_t>(9007199254740991LL)).Set("neg", -123456789));
	Value Root = Value::MakeObject();
	Root.Set("inner", Inner);
	Root.Set("unicode", "h\xc3\xa9llo \xf0\x9f\x8d\x93");
	Root.Set("empty", Value::MakeArray());
	Root.Set("emptyObject", Value::MakeObject());
	Value Back;
	CHECK(MsgPack::Decode(Pack(Root), Back));
	CHECK(Back == Root);
	CHECK(Back.Get("inner").Get("list").At(2).IsFloat());
	CHECK(Back.Get("inner").Get("list").At(1).IsInt());
}

UNIT_TEST("msgpack rejects cut-short data and leftover bytes")
{
	Value Out;
	std::string Error;
	CHECK(!MsgPack::Decode(FBytes({0x92, 0x01}), Out, &Error));
	CHECK(!Error.empty());
	CHECK(!MsgPack::Decode(FBytes({0xa5, 'a'}), Out));
	CHECK(!MsgPack::Decode(FBytes({0xcd, 0x01}), Out));
	CHECK(!MsgPack::Decode(FBytes({0x01, 0x02}), Out));
	CHECK(!MsgPack::Decode(FBytes(), Out));
	CHECK(!MsgPack::Decode(FBytes({0xc1}), Out)); // never used
}

// ---- frames ----

UNIT_TEST("frames: JOIN_ROOM is read and acknowledged with [10]")
{
	FBytes Join = Frames::ServerJoinRoom("abc", "none");
	CHECK(Join == FBytes({10, 3, 'a', 'b', 'c', 4, 'n', 'o', 'n', 'e'}));
	Join.push_back(0x99); // a handshake: ignored
	FFrame Frame;
	CHECK(Frames::Decode(Join, Frame));
	CHECK(Frame.Code == Protocol::JoinRoom);
	CHECK(Frame.ReconnectionToken == "abc");
	CHECK(Frame.SerializerId == "none");
	CHECK(Frames::JoinAck() == FBytes({10}));
	CHECK(Frames::Leave() == FBytes({12}));
	CHECK(!Frames::Decode(FBytes({10, 5, 'a'}), Frame));
	CHECK(!Frames::Decode(FBytes(), Frame));
}

UNIT_TEST("frames: ROOM_DATA with a string type and msgpack payload")
{
	Value Payload = Value::MakeArray({"move", Value::MakeObject().Set("x", 1)});
	FBytes Bytes = Frames::RoomData("m", &Payload);
	CHECK(Bytes[0] == 13 && Bytes[1] == 0xa1 && Bytes[2] == 'm');
	FFrame Frame;
	CHECK(Frames::Decode(Bytes, Frame));
	CHECK(Frame.Type == "m" && !Frame.bTypeIsNumber && Frame.bHasPayload);
	CHECK(Frame.Payload == Payload);

	FBytes NoPayload = Frames::RoomData("ping", nullptr);
	CHECK(NoPayload == FBytes({13, 0xa4, 'p', 'i', 'n', 'g'}));
	CHECK(Frames::Decode(NoPayload, Frame));
	CHECK(!Frame.bHasPayload && Frame.Payload.IsNull());
}

UNIT_TEST("frames: schema string lengths are little-endian; numeric types decode")
{
	FBytes Out;
	Frames::WriteSchemaString(std::string(300, 'y'), Out);
	CHECK(Out[0] == 0xda && Out[1] == 0x2c && Out[2] == 0x01); // 300 = 0x012c, low byte first
	Out.clear();
	Frames::WriteSchemaString(std::string(40, 'y'), Out);
	CHECK(Out[0] == 0xd9 && Out[1] == 40);
	Out.clear();
	Frames::WriteSchemaNumber(300, Out);
	CHECK(Out == FBytes({0xcd, 0x2c, 0x01}));

	// A 300-character type, then a payload.
	FBytes Frame{13, 0xda, 0x2c, 0x01};
	Frame.insert(Frame.end(), 300, 'y');
	Frame.push_back(0x2a);
	FFrame Decoded;
	CHECK(Frames::Decode(Frame, Decoded));
	CHECK(Decoded.Type.size() == 300 && Decoded.Payload.AsInt() == 42);

	FBytes Numeric = Frames::RoomData(static_cast<int64_t>(7), nullptr);
	CHECK(Numeric == FBytes({13, 7}));
	CHECK(Frames::Decode(Numeric, Decoded));
	CHECK(Decoded.bTypeIsNumber && Decoded.TypeNumber == 7);
	CHECK(Frames::Decode(FBytes({13, 0xcd, 0x2c, 0x01}), Decoded));
	CHECK(Decoded.bTypeIsNumber && Decoded.TypeNumber == 300);
}

UNIT_TEST("frames: ERROR, LEAVE_ROOM and state frames")
{
	FFrame Frame;
	CHECK(Frames::Decode(Frames::ServerError(4212, "gone"), Frame));
	CHECK(Frame.Code == Protocol::RoomError && Frame.ErrorCode == 4212 && Frame.ErrorMessage == "gone");
	CHECK(Frames::Decode(FBytes({12}), Frame) && Frame.Code == Protocol::LeaveRoom);
	CHECK(Frames::Decode(FBytes({14, 1, 2, 3}), Frame) && Frame.Code == Protocol::RoomState);
	CHECK(!Frames::Decode(FBytes({13, 0xa1, 'm', 0x92, 0x01}), Frame)); // payload cut short
}

// ---- JSON ----

UNIT_TEST("JSON parses and writes objects, arrays, numbers, strings, escapes")
{
	Value Parsed = ParseJson(R"( {"a": [1, -2, 3.5, 1e3, true, false, null], "s": "q\"\\\/\né🍓", "big": 9007199254740993, "o": {}} )");
	CHECK(Parsed.IsObject());
	CHECK(Parsed.Get("a").At(0).IsInt() && Parsed.Get("a").At(0).AsInt() == 1);
	CHECK(Parsed.Get("a").At(1).AsInt() == -2);
	CHECK(Parsed.Get("a").At(2).IsFloat() && Parsed.Get("a").At(2).AsDouble() == 3.5);
	CHECK(Parsed.Get("a").At(3).AsDouble() == 1000);
	CHECK(Parsed.Get("a").At(4).AsBool() && !Parsed.Get("a").At(5).AsBool() && Parsed.Get("a").At(6).IsNull());
	CHECK(Parsed.Get("s").AsString() == "q\"\\/\n\xc3\xa9\xf0\x9f\x8d\x93");
	CHECK(Parsed.Get("big").AsInt() == 9007199254740993LL);
	CHECK(Parsed.Get("o").IsObject() && Parsed.Get("o").Size() == 0);

	CHECK(Json::Write(Parsed.Get("a")) == "[1,-2,3.5,1000,true,false,null]");
	CHECK(Json::Write(Value("tab\there\x01")) == "\"tab\\there\\u0001\"");
	CHECK(Json::Write(Value::MakeObject().Set("k", 0.1)) == "{\"k\":0.1}");
	Value Back;
	CHECK(Json::Parse(Json::Write(Parsed), Back) && Back == Parsed);
}

UNIT_TEST("JSON rejects broken text")
{
	Value Out;
	std::string Error;
	CHECK(!Json::Parse("{\"a\":}", Out, &Error));
	CHECK(!Error.empty());
	CHECK(!Json::Parse("[1,2", Out));
	CHECK(!Json::Parse("{} extra", Out));
	CHECK(!Json::Parse("", Out));
	CHECK(!Json::Parse("\"open", Out));
	CHECK(!Json::Parse("tru", Out));
}

// ---- timing and URLs ----

UNIT_TEST("reconnect retry schedule: 0.5, 1, 2, 3, 4, 5... until reconnectSeconds + 6")
{
	CHECK(Reconnect::DelayFor(0) == 0.5);
	CHECK(Reconnect::DelayFor(1) == 1);
	CHECK(Reconnect::DelayFor(5) == 5);
	CHECK(Reconnect::DelayFor(50) == 5);
	CHECK(Reconnect::Schedule(3) == std::vector<double>({0.5, 1, 2, 3}));		   // 6.5 s of 9
	CHECK(Reconnect::Schedule(15) == std::vector<double>({0.5, 1, 2, 3, 4, 5, 5})); // 20.5 s of 21
	CHECK(Reconnect::Schedule(0) == std::vector<double>({0.5, 1, 2}));
}

UNIT_TEST("URLs: ws to http, origin, room socket address")
{
	CHECK(Url::ToHttp("ws://localhost:2567") == "http://localhost:2567");
	CHECK(Url::ToHttp("wss://mp.gamefuse.co") == "https://mp.gamefuse.co");
	CHECK(Url::ToHttp("http://x") == "http://x");
	CHECK(Url::Origin("http://localhost:3000/api/v3/users/guest") == "http://localhost:3000");
	CHECK(Url::RoomSocket("ws://localhost:2567/", Reservation("r1"), "") == "ws://localhost:2567/proc1/r1?sessionId=sess1");
	CHECK(Url::RoomSocket("https://mp.test", Reservation("r1"), "tok") == "wss://mp.test/proc1/r1?sessionId=sess1&reconnectionToken=tok");
	Value Public = Reservation("r2");
	Value RoomInfo = Public.Get("room");
	RoomInfo.Set("publicAddress", "node7.mp.test:4000");
	Public.Set("room", RoomInfo);
	CHECK(Url::RoomSocket("wss://mp.test", Public, "") == "wss://node7.mp.test:4000/proc1/r2?sessionId=sess1");
}

// ---- the client and room state machine (fakes) ----

UNIT_TEST("state machine: not signed in -> join fails without any request")
{
	FWorld World;
	FJoinOutcome Outcome;
	World.Client->JoinQueue("1v1", Value::MakeObject(), Capture(Outcome));
	CHECK(Outcome.bDone && !Outcome.Room);
	CHECK(Outcome.Error.Message.find("Sign in before joining") == 0);
	CHECK(World.Http->Calls.empty());
}

UNIT_TEST("state machine: guest sign-in is saved and reused")
{
	FWorld World;
	bool bDone = false;
	World.Client->SignInAsGuest([&](const FError& Error) { bDone = !Error.IsSet(); });
	REQUIRE(World.Http->Calls.size() == 1);
	CHECK(World.Http->Last()->Url == "http://api.test/api/v3/users/guest");
	Value Body = ParseJson(World.Http->Last()->Body);
	CHECK(Body.Get("game_id").AsInt() == 7 && Body.Get("game_token").AsString() == "game-token");
	World.Http->Last()->Respond(200, R"({"id":3,"username":"Guest-0003","authentication_token":"guest-tok","guest":true})");
	CHECK(bDone);
	CHECK(World.Client->Token() == "guest-tok");
	std::string Saved;
	CHECK(World.Storage->Get("gamefuse.guest.7", Saved) && Saved == "guest-tok");

	bDone = false;
	World.Client->SignInAsGuest([&](const FError& Error) { bDone = !Error.IsSet(); });
	CHECK(bDone);
	CHECK(World.Http->Calls.size() == 1); // no second request
}

UNIT_TEST("state machine: a 401 ticket for a guest makes a new guest and retries once")
{
	FWorld World;
	World.Storage->Set("gamefuse.guest.7", "stale");
	World.Client->SignInAsGuest([](const FError&) {});
	FJoinOutcome Outcome;
	World.Client->CreateRoom("", Value::MakeObject(), Capture(Outcome));
	REQUIRE(World.Http->Calls.size() == 1);
	CHECK(World.Http->Last()->Header("authentication-token") == "stale");
	World.Http->Last()->Respond(401, R"({"error":"Sign in first."})");
	REQUIRE(World.Http->Calls.size() == 2);
	CHECK(World.Http->Last()->Url == "http://api.test/api/v3/users/guest");
	World.Http->Last()->Respond(200, R"({"authentication_token":"fresh"})");
	REQUIRE(World.Http->Calls.size() == 3);
	CHECK(World.Http->Last()->Header("authentication-token") == "fresh");
	World.Http->Last()->Respond(401, R"({"error":"Sign in first."})"); // only one retry
	CHECK(Outcome.bDone && Outcome.Error.Message == "Sign in first." && Outcome.Error.Status == 401);
	CHECK(World.Http->Calls.size() == 3);
}

UNIT_TEST("state machine: join sends ticket, /join body, connects, acks, waits for hello")
{
	FWorld World;
	World.Client->UseToken("user-token");
	FJoinOutcome Outcome;
	Value Options = Value::MakeObject().Set("clientVersion", "2").Set("skin", "red");
	World.Client->CreateRoom("superpong", Options, Capture(Outcome));
	auto Ticket = World.Http->Last();
	CHECK(Ticket->Url == "http://api.test/api/v3/multiplayer/tickets");
	CHECK(Ticket->Header("authentication-token") == "user-token");
	CHECK(Ticket->Body.empty());
	Ticket->Respond(200, R"({"ticket":"T1","host_url":"ws://host.test:2567","expires_in":60})");
	auto Join = World.Http->Last();
	CHECK(Join->Url == "http://host.test:2567/join");
	Value Body = ParseJson(Join->Body);
	CHECK(Body.Get("mode").AsString() == "create");
	CHECK(Body.Get("gameMode").AsString() == "superpong");
	CHECK(Body.Get("ticket").AsString() == "T1");
	CHECK(Body.Get("clientVersion").AsString() == "2");
	CHECK(Body.Get("options").Get("skin").AsString() == "red");
	Join->Respond(200, Json::Write(Value::MakeObject().Set("reservation", Reservation("room1"))));

	auto Socket = World.Sockets->Last();
	REQUIRE(Socket != nullptr);
	CHECK(Socket->bConnectCalled);
	CHECK(Socket->Url == "ws://host.test:2567/proc1/room1?sessionId=sess1");
	Socket->Receive(Frames::ServerJoinRoom("tok1", "none"));
	REQUIRE(Socket->Sent.size() == 1);
	CHECK(Socket->Sent[0] == FBytes({10}));
	CHECK(!Outcome.bDone); // not until hello

	// Messages and a player list that arrive before anyone listens are kept.
	Value Players = Value::MakeArray({Value::MakeObject().Set("id", 11).Set("name", "A").Set("seat", 0).Set("connected", true)});
	Socket->ServerSends("players", Players);
	Socket->ServerSends("m", Value::MakeArray({"started", Value::MakeObject().Set("n", 1)}));
	Socket->ServerSends("hello", Hello(11, 0, 3));
	REQUIRE(Outcome.bDone && Outcome.Room);
	auto Room = Outcome.Room;
	CHECK(Room->Code() == "ABC123");
	CHECK(Room->Me().Id == 11 && Room->Me().Seat == 0 && Room->Me().Name == "Guest-11");
	CHECK(Room->ReconnectSeconds() == 3);
	CHECK(Room->ReconnectionToken() == "room1:tok1");
	std::string Saved;
	CHECK(World.Session->Get("gamefuse.room.7", Saved));
	CHECK(ParseJson(Saved).Get("token").AsString() == "room1:tok1");

	Socket->ServerSends("m", Value::MakeArray({"second", 2}));
	FEvents Events;
	Events.Listen(Room);
	REQUIRE(Events.Messages.size() == 2);
	CHECK(Events.Messages[0].first == "started" && Events.Messages[0].second.Get("n").AsInt() == 1);
	CHECK(Events.Messages[1].first == "second" && Events.Messages[1].second.AsInt() == 2);
	CHECK(Events.Players.size() == 1 && Events.Players[0].Name == "A");

	// Sending: [13, "m", ["move", data]]
	CHECK(Room->Send("move", Value::MakeObject().Set("x", 1)));
	FFrame Frame;
	CHECK(Frames::Decode(Socket->Sent.back(), Frame));
	CHECK(Frame.Type == "m" && Frame.Payload.At(0).AsString() == "move" && Frame.Payload.At(1).Get("x").AsInt() == 1);
	std::string Error;
	CHECK(!Room->Send("", Value(), &Error) && !Error.empty());
	CHECK(!Room->Send("big", std::string(5000, 'x'), &Error) && Error.find("limit") != std::string::npos);

	// Leaving: [12], then the server closes with 4000.
	Room->Leave();
	CHECK(Socket->Sent.back() == FBytes({12}));
	Socket->ServerCloses(4000);
	CHECK(Events.Closed == std::vector<std::string>({"left"}));
	CHECK(!World.Session->Get("gamefuse.room.7", Saved));
}

UNIT_TEST("state machine: close codes map to reasons, bye detail is passed on")
{
	const std::vector<std::pair<int, std::string>> Cases = {{4000, "left"}, {4100, "ended"}, {4101, "kicked"}, {4102, "error"}, {4103, "no_match"}};
	for (const auto& Case : Cases) {
		FWorld World;
		auto Room = JoinFake(World);
		REQUIRE(Room);
		FEvents Events;
		Events.Listen(Room);
		World.Sockets->Last()->ServerSends("bye", Value::MakeObject().Set("reason", Case.second).Set("detail", "because"));
		World.Sockets->Last()->ServerCloses(Case.first);
		CHECK(Events.Closed == std::vector<std::string>({Case.second}));
		CHECK(Events.Detail == "because");
		CHECK(Events.Reconnecting == 0);
	}
}

UNIT_TEST("state machine: a drop retries at 0.5/1/2/3 s and gives up as 'lost' by reconnectSeconds + 6")
{
	FWorld World;
	auto Room = JoinFake(World, 3);
	REQUIRE(Room);
	FEvents Events;
	Events.Listen(Room);
	const size_t CallsBefore = World.Http->Calls.size();
	World.Sockets->Last()->ServerCloses(1006);
	CHECK(Events.Reconnecting == 1);
	CHECK(Room->IsReconnecting());
	CHECK(Room->Send("x", 1)); // accepted but not sent while down

	std::vector<double> TriedAt;
	for (int Step = 0; Step < 200 && Events.Closed.empty(); ++Step) {
		World.Clock->Advance(0.05);
		if (World.Http->Calls.size() > CallsBefore + TriedAt.size()) {
			TriedAt.push_back(World.Clock->Time);
			auto Call = World.Http->Last();
			CHECK(Call->Url == "http://host.test:2567/matchmake/reconnect/room1");
			CHECK(ParseJson(Call->Body).Get("reconnectionToken").AsString() == "tok1");
			Call->Unreachable();
		}
	}
	REQUIRE(TriedAt.size() == 4);
	CHECK(std::fabs(TriedAt[0] - 0.5) < 0.06);
	CHECK(std::fabs(TriedAt[1] - 1.5) < 0.06);
	CHECK(std::fabs(TriedAt[2] - 3.5) < 0.06);
	CHECK(std::fabs(TriedAt[3] - 6.5) < 0.06);
	CHECK(Events.Closed == std::vector<std::string>({"lost"}));
	CHECK(World.Clock->Time <= 9.0 + 0.06);
}

UNIT_TEST("state machine: a drop then a seat back -> reconnected, with the new token")
{
	FWorld World;
	auto Room = JoinFake(World, 3);
	REQUIRE(Room);
	FEvents Events;
	Events.Listen(Room);
	World.Sockets->Last()->ServerCloses(1006);
	World.Clock->Advance(0.5);
	auto Call = World.Http->Last();
	REQUIRE(Call->Url.find("/matchmake/reconnect/room1") != std::string::npos);
	Value Seat = Reservation("room1");
	Call->Respond(200, Json::Write(Seat));
	auto Socket = World.Sockets->Last();
	CHECK(Socket->Url == "ws://host.test:2567/proc1/room1?sessionId=sess1&reconnectionToken=tok1");
	Socket->Receive(Frames::ServerJoinRoom("tok2", "none"));
	CHECK(Socket->Sent.back() == FBytes({10}));
	CHECK(Events.Reconnected == 0);
	Socket->ServerSends("hello", Hello(11, 0, 3));
	CHECK(Events.Reconnected == 1);
	CHECK(!Room->IsReconnecting());
	CHECK(Room->ReconnectionToken() == "room1:tok2");
	CHECK(Room->Send("after", 1));
	FFrame Frame;
	CHECK(Frames::Decode(Socket->Sent.back(), Frame) && Frame.Payload.At(0).AsString() == "after");
	World.Clock->Advance(30);
	CHECK(Events.Closed.empty());
}

UNIT_TEST("state machine: room gone (4212) stops retrying; autoReconnect off closes at once; leave while reconnecting")
{
	{
		FWorld World;
		auto Room = JoinFake(World, 3);
		FEvents Events;
		Events.Listen(Room);
		World.Sockets->Last()->ServerCloses(1006);
		World.Clock->Advance(0.5);
		World.Http->Last()->Respond(400, R"({"code":4212,"error":"room not found"})");
		CHECK(Events.Closed == std::vector<std::string>({"lost"}));
		CHECK(World.Clock->Time < 1);
	}
	{
		FWorld World(false);
		auto Room = JoinFake(World, 3);
		FEvents Events;
		Events.Listen(Room);
		World.Sockets->Last()->ServerCloses(1006);
		CHECK(Events.Reconnecting == 0);
		CHECK(Events.Closed == std::vector<std::string>({"lost"}));
	}
	{
		FWorld World;
		auto Room = JoinFake(World, 0); // reconnectSeconds 0: no seat is held
		FEvents Events;
		Events.Listen(Room);
		World.Sockets->Last()->ServerCloses(1006);
		CHECK(Events.Closed == std::vector<std::string>({"lost"}));
	}
	{
		FWorld World;
		auto Room = JoinFake(World, 3);
		FEvents Events;
		Events.Listen(Room);
		World.Sockets->Last()->ServerCloses(1006);
		Room->Leave();
		CHECK(Events.Closed == std::vector<std::string>({"left"}));
		const size_t Calls = World.Http->Calls.size();
		World.Clock->Advance(20);
		CHECK(World.Http->Calls.size() == Calls); // no more tries
	}
}

UNIT_TEST("state machine: leaveQueue cancels a waiting join with 'cancelled'; matchmaking error codes")
{
	FWorld World;
	World.Client->UseToken("t");
	FJoinOutcome Outcome;
	World.Client->JoinQueue("1v1", Value::MakeObject(), Capture(Outcome));
	World.Http->Last()->Respond(200, R"({"ticket":"T","host_url":"ws://h:1"})");
	auto Join = World.Http->Last();
	CHECK(!Outcome.bDone);
	World.Client->LeaveQueue();
	CHECK(Outcome.bDone && Outcome.Error.Code == "cancelled" && !Outcome.Room);
	CHECK(Join->bCancelled);
	Join->Respond(499, "{}"); // a late answer is ignored

	FJoinOutcome NoMatch;
	World.Client->JoinQueue("1v1", Value::MakeObject(), Capture(NoMatch));
	World.Http->Last()->Respond(200, R"({"ticket":"T","host_url":"ws://h:1"})");
	World.Http->Last()->Respond(408, R"({"error":"No one is online right now. Try again later.","reason":"no_match"})");
	CHECK(NoMatch.Error.Code == "no_match" && NoMatch.Error.Status == 408);
	CHECK(NoMatch.Error.Message == "No one is online right now. Try again later.");
}

UNIT_TEST("state machine: no hello within 10 s fails the join; socket closing before JOIN_ROOM fails it")
{
	FWorld World;
	World.Client->UseToken("t");
	FJoinOutcome Outcome;
	World.Client->JoinRoom("ABC123", Value::MakeObject(), Capture(Outcome));
	World.Http->Last()->Respond(200, R"({"ticket":"T","host_url":"ws://h:1"})");
	World.Http->Last()->Respond(200, Json::Write(Value::MakeObject().Set("reservation", Reservation("r"))));
	World.Sockets->Last()->Receive(Frames::ServerJoinRoom("tok", "none"));
	World.Clock->Advance(9.9);
	CHECK(!Outcome.bDone);
	World.Clock->Advance(0.2);
	CHECK(Outcome.bDone && !Outcome.Room && Outcome.Error.Message.find("did not answer") != std::string::npos);
	CHECK(World.Sockets->Last()->Sent.back() == FBytes({12}));

	FJoinOutcome Refused;
	World.Client->JoinRoom("ABC123", Value::MakeObject(), Capture(Refused));
	World.Http->Last()->Respond(200, R"({"ticket":"T","host_url":"ws://h:1"})");
	World.Http->Last()->Respond(200, Json::Write(Value::MakeObject().Set("reservation", Reservation("r"))));
	World.Sockets->Last()->ServerCloses(1006);
	CHECK(Refused.bDone && !Refused.Room && Refused.Error.Message.find("Could not connect to the room") == 0);
}

UNIT_TEST("state machine: resume with a saved session, and with none")
{
	FWorld World;
	FJoinOutcome Nothing;
	World.Client->Resume(Capture(Nothing));
	CHECK(Nothing.bDone && !Nothing.Room && !Nothing.Error.IsSet());

	World.Session->Set("gamefuse.room.7", R"({"hostUrl":"ws://h:1","token":"room9:tok9"})");
	FJoinOutcome Outcome;
	World.Client->Resume(Capture(Outcome));
	World.Clock->Advance(0);
	auto Call = World.Http->Last();
	REQUIRE(Call);
	CHECK(Call->Url == "http://h:1/matchmake/reconnect/room9");
	Call->Respond(200, Json::Write(Reservation("room9")));
	auto Socket = World.Sockets->Last();
	CHECK(Socket->Url.find("reconnectionToken=tok9") != std::string::npos);
	Socket->Receive(Frames::ServerJoinRoom("tok10", "none"));
	Socket->ServerSends("hello", Hello(5, 1, 3));
	CHECK(Outcome.bDone && Outcome.Room && Outcome.Room->Me().Seat == 1);

	FWorld Gone;
	Gone.Session->Set("gamefuse.room.7", R"({"hostUrl":"ws://h:1","token":"room9:tok9"})");
	FJoinOutcome GoneOutcome;
	Gone.Client->Resume(Capture(GoneOutcome));
	Gone.Clock->Advance(0);
	Gone.Http->Last()->Respond(400, R"({"code":4212,"error":"gone"})");
	CHECK(GoneOutcome.bDone && !GoneOutcome.Room && !GoneOutcome.Error.IsSet());
	std::string Saved;
	CHECK(!Gone.Session->Get("gamefuse.room.7", Saved));
}

UNIT_TEST("state machine: server LEAVE_ROOM is confirmed; buffered messages are capped at 200")
{
	FWorld World;
	auto Room = JoinFake(World);
	auto Socket = World.Sockets->Last();
	Socket->Receive(FBytes({12}));
	CHECK(Socket->Sent.back() == FBytes({12}));
	for (int Index = 0; Index < 250; ++Index) {
		Socket->ServerSends("m", Value::MakeArray({"n", Index}));
	}
	int Count = 0;
	Room->OnMessage([&Count](const std::string&, const Value&) { ++Count; });
	CHECK(Count == 200);
}
