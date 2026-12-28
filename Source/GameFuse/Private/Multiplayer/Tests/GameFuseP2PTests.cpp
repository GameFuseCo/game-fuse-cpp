/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// Unreal automation tests for P2P Multiplayer inside the engine: real WebRTC data channels
// (the engine's WebRTC module) between two sessions, and between one session and a player of
// another GameFuse SDK. They use UGameFuseP2PMultiplayer and UGameFuseP2PSession, the classes
// a game uses. The rest of the P2P tests are the standalone ones (Tests/Standalone).
//
// They need the GameFuse multiplayer test stack (game-fuse-rails/multiplayer/scripts/test-stack.mjs)
// and are told where it is on the command line; without that they do nothing:
//
//   -GameFuseP2PApi=http://localhost:3191 -GameFuseP2PGameId=<p2pGameId> -GameFuseP2PGameToken=<p2pGameToken>
//   -GameFuseP2PQueue=<queue>     only for GameFuse.P2P.Direct.Interop: the queue the other SDK's player joins
//
// Tests/Interop/run_unreal_p2p_tests.sh starts the stack and runs them.
//
// GameFuse.P2P.Session.ConnectFailed needs no stack: it puts a UGameFuseP2PSession on a link made
// in the test and checks that On Connect Failed reaches the host's game.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UObject/StrongObjectPtr.h"

#include "Multiplayer/Core/GFMPClient.h"
#include "Multiplayer/Core/GFP2PSession.h"
#include "Multiplayer/GameFuseMultiplayerPlatform.h"
#include "Objects/GameFuseP2PSession.h"
#include "Subsystems/GameFuseP2PMultiplayer.h"

namespace GameFuseP2PTestsDetail {

struct FStack
{
	FString ApiUrl;
	int32 GameId = 0;
	FString GameToken;
	FString Queue;
};

bool ReadStack(FStack& Stack)
{
	FParse::Value(FCommandLine::Get(), TEXT("GameFuseP2PApi="), Stack.ApiUrl);
	FParse::Value(FCommandLine::Get(), TEXT("GameFuseP2PGameId="), Stack.GameId);
	FParse::Value(FCommandLine::Get(), TEXT("GameFuseP2PGameToken="), Stack.GameToken);
	FParse::Value(FCommandLine::Get(), TEXT("GameFuseP2PQueue="), Stack.Queue);
	return !Stack.ApiUrl.IsEmpty() && Stack.GameId != 0 && !Stack.GameToken.IsEmpty();
}

struct FHeardMessage
{
	FString Type;
	TSharedPtr<FJsonValue> Data;
	int64 From = 0;
};

/** One player: its own subsystem (as if it were its own game), and what its session said. */
struct FSide
{
	TStrongObjectPtr<UGameInstance> Instance;
	TStrongObjectPtr<UGameFuseP2PMultiplayer> P2P;
	TStrongObjectPtr<UGameFuseP2PSession> Session;
	std::shared_ptr<GameFuseMP::FClient> GuestMaker;

	bool bSignedIn = false;
	bool bJoinDone = false;
	FString Problem; // a sign-in or join that failed
	TArray<FHeardMessage> Messages;
	int32 PlayersEvents = 0;
	int32 HostEvents = 0;
	int32 StateEvents = 0;
	int32 RoundEvents = 0;
	bool bLastStateHadPatch = false;
	bool bClosed = false;
	FString ClosedReason;
	int32 EndFailedEvents = 0;
	int32 ConnectFailedEvents = 0;
	bool bOffGameThread = false;

	void Heard()
	{
		if (!IsInGameThread()) {
			bOffGameThread = true;
		}
	}

	const FHeardMessage* Find(const FString& Type) const
	{
		return Messages.FindByPredicate([&Type](const FHeardMessage& Message) { return Message.Type == Type; });
	}

	bool AllConnected(int32 Count) const
	{
		if (!Session.IsValid()) {
			return false;
		}
		const TArray<FGFP2PPlayer> Players = Session->GetPlayers();
		if (Players.Num() != Count || Session->GetHost().Id == 0) {
			return false;
		}
		for (const FGFP2PPlayer& Player : Players) {
			if (!Player.bConnected) {
				return false;
			}
		}
		return true;
	}

	void Shutdown()
	{
		if (Session.IsValid() && !Session->IsClosed()) {
			Session->Leave();
		}
		Session.Reset();
		if (P2P.IsValid()) {
			P2P->Deinitialize();
		}
		P2P.Reset();
		Instance.Reset();
		GuestMaker.reset();
	}
};

/** A subsystem of its own, pointed at the stack. (Made by hand: the test has no running game.) */
TSharedRef<FSide> MakeSide(const FStack& Stack)
{
	TSharedRef<FSide> Side = MakeShared<FSide>();
	Side->Instance.Reset(NewObject<UGameInstance>(GEngine));
	Side->P2P.Reset(NewObject<UGameFuseP2PMultiplayer>(Side->Instance.Get()));
	Side->P2P->SetApiUrl(Stack.ApiUrl);
	Side->P2P->SetGame(Stack.GameId, Stack.GameToken);
	return Side;
}

/** A new guest for this side. (Not SignInAsGuest: that keeps one guest for the device, and each side must be its own player.) */
void SignIn(const TSharedRef<FSide>& Side, const FStack& Stack)
{
	GameFuseMP::FPlatform Platform = GameFuseMPUnreal::MakeUnrealPlatform();
	Platform.Storage = std::make_shared<GameFuseMP::FMemoryStorage>();
	Platform.SessionStorage = Platform.Storage;
	GameFuseMP::FClientConfig Config;
	Config.ApiUrl = GameFuseMPUnreal::ToStd(Stack.ApiUrl);
	Config.GameId = Stack.GameId;
	Config.GameToken = GameFuseMPUnreal::ToStd(Stack.GameToken);
	Side->GuestMaker = GameFuseMP::FClient::Create(Config, Platform);
	Side->GuestMaker->SignInAsGuest([Side](const GameFuseMP::FError& Error) {
		if (Error.IsSet()) {
			Side->Problem = TEXT("guest sign-in failed: ") + GameFuseMPUnreal::ToFString(Error.Message);
		} else {
			Side->P2P->UseToken(GameFuseMPUnreal::ToFString(Side->GuestMaker->Token()));
		}
		Side->bSignedIn = true;
	});
}

void Listen(const TSharedRef<FSide>& Side)
{
	UGameFuseP2PSession* Session = Side->Session.Get();
	Session->OnPlayersNative.AddLambda([Side](const TArray<FGFP2PPlayer>&) {
		Side->Heard();
		++Side->PlayersEvents;
	});
	Session->OnHostNative.AddLambda([Side](const FGFP2PPlayer&, bool) {
		Side->Heard();
		++Side->HostEvents;
	});
	Session->OnMessageNative.AddLambda([Side](const FString& Type, const TSharedPtr<FJsonValue>& Data, const FGFP2PPlayer& From) {
		Side->Heard();
		Side->Messages.Add({Type, Data, From.Id});
	});
	Session->OnStateNative.AddLambda([Side](const TSharedPtr<FJsonObject>&, const TSharedPtr<FJsonObject>& Patch) {
		Side->Heard();
		++Side->StateEvents;
		Side->bLastStateHadPatch = Patch.IsValid();
	});
	Session->OnRoundNative.AddLambda([Side](const FGFP2PRound&) {
		Side->Heard();
		++Side->RoundEvents;
	});
	Session->OnEndFailedNative.AddLambda([Side](const FString&) {
		Side->Heard();
		++Side->EndFailedEvents;
	});
	Session->OnConnectFailedNative.AddLambda([Side](const FGFP2PPlayer&) {
		Side->Heard();
		++Side->ConnectFailedEvents;
	});
	Session->OnClosedNative.AddLambda([Side](const FString& Reason, const FString&) {
		Side->Heard();
		Side->bClosed = true;
		Side->ClosedReason = Reason;
	});
}

void JoinQueue(const TSharedRef<FSide>& Side, const FString& Queue, const FString& OptionsJson)
{
	FGFP2PJoinOptions Options;
	Options.MaxPlayers = 2;
	Options.ClientVersion = TEXT("1");
	Options.OptionsJson = OptionsJson;
	Side->P2P->JoinQueue(Queue, Options, FGFP2PJoinCallback::CreateLambda([Side](bool bSuccess, UGameFuseP2PSession* Session, const FGFMultiplayerError& Error) {
		Side->Heard();
		if (bSuccess && Session) {
			Side->Session.Reset(Session);
			Listen(Side);
		} else {
			Side->Problem = FString::Printf(TEXT("join failed: %s [%s]"), *Error.Message, *Error.Code);
		}
		Side->bJoinDone = true;
	}));
}

double NumberIn(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key)
{
	double Number = -1;
	if (Object.IsValid()) {
		Object->TryGetNumberField(Key, Number);
	}
	return Number;
}

FString TextIn(const TSharedPtr<FJsonValue>& InValue, const TCHAR* Key)
{
	FString Text;
	const TSharedPtr<FJsonObject>* Object = nullptr;
	if (InValue.IsValid() && InValue->TryGetObject(Object) && Object && Object->IsValid()) {
		(*Object)->TryGetStringField(Key, Text);
	}
	return Text;
}

/** Steps run one after another, each waiting (a frame at a time) until it is done or out of time. */
class FScript : public IAutomationLatentCommand
{
public:

	struct FStep
	{
		FString Name;
		double TimeoutSeconds = 20;
		TFunction<void()> Start;
		TFunction<bool()> IsDone;
	};

	FScript(FAutomationTestBase* InTest, TArray<TSharedRef<FSide>> InSides) :
		Test(InTest), Sides(MoveTemp(InSides)) {}

	void Add(const FString& Name, double TimeoutSeconds, TFunction<void()> Start, TFunction<bool()> IsDone)
	{
		Steps.Add({Name, TimeoutSeconds, MoveTemp(Start), MoveTemp(IsDone)});
	}

	virtual bool Update() override
	{
		while (Index < Steps.Num()) {
			FStep& Step = Steps[Index];
			if (!bStepStarted) {
				bStepStarted = true;
				StepStartedAt = FPlatformTime::Seconds();
				if (Step.Start) {
					Step.Start();
				}
			}
			for (const TSharedRef<FSide>& Side : Sides) {
				if (!Side->Problem.IsEmpty()) {
					Test->AddError(FString::Printf(TEXT("%s: %s"), *Step.Name, *Side->Problem));
					return Finish();
				}
			}
			if (!Step.IsDone || Step.IsDone()) {
				Test->AddInfo(FString::Printf(TEXT("ok: %s (%.1f s)"), *Step.Name, FPlatformTime::Seconds() - StepStartedAt));
				++Index;
				bStepStarted = false;
				continue;
			}
			if (FPlatformTime::Seconds() - StepStartedAt > Step.TimeoutSeconds) {
				Test->AddError(FString::Printf(TEXT("%s: not done after %.0f seconds"), *Step.Name, Step.TimeoutSeconds));
				return Finish();
			}
			return false; // look again next frame
		}
		return Finish();
	}

private:

	FAutomationTestBase* Test;
	TArray<TSharedRef<FSide>> Sides;
	TArray<FStep> Steps;
	int32 Index = 0;
	bool bStepStarted = false;
	double StepStartedAt = 0;

	bool Finish()
	{
		for (const TSharedRef<FSide>& Side : Sides) {
			if (Side->bOffGameThread) {
				Test->AddError(TEXT("a callback or event fired off the game thread"));
			}
			Side->Shutdown();
		}
		return true;
	}
};

} // namespace GameFuseP2PTestsDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGameFuseP2PDirectTwoSessionsTest, "GameFuse.P2P.Direct.TwoSessions", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGameFuseP2PDirectTwoSessionsTest::RunTest(const FString& Parameters)
{
	using namespace GameFuseP2PTestsDetail;
	FStack Stack;
	if (!ReadStack(Stack)) {
		AddInfo(TEXT("Not run: no test stack on the command line (-GameFuseP2PApi= -GameFuseP2PGameId= -GameFuseP2PGameToken=)."));
		return true;
	}
	TestTrue(TEXT("this build can connect players directly"), UGameFuseP2PMultiplayer::IsDirectSupported());
	// (The client's SetStateJson below fails on purpose, and says so in the log.)
	AddExpectedError(TEXT("Only the host can set the state"), EAutomationExpectedErrorFlags::Contains, 1);

	const TSharedRef<FSide> A = MakeSide(Stack);
	const TSharedRef<FSide> B = MakeSide(Stack);
	const FString Queue = FString::Printf(TEXT("unreal%lld"), FDateTime::UtcNow().GetTicks() % 100000000);
	const TSharedRef<FScript> Script = MakeShared<FScript>(this, TArray<TSharedRef<FSide>>({A, B}));

	Script->Add(TEXT("two guests sign in"), 20, [A, B, Stack]() {
		SignIn(A, Stack);
		SignIn(B, Stack); }, [A, B]() { return A->bSignedIn && B->bSignedIn; });

	Script->Add(TEXT("the first player joins the queue and is the host"), 20, [A, Queue]() { JoinQueue(A, Queue, TEXT("{\"skin\":\"red\"}")); }, [this, A]() {
		if (!A->bJoinDone) {
			return false;
		}
		TestEqual(TEXT("Get Authentication Token gives the player's token"), A->P2P->GetAuthenticationToken(), GameFuseMPUnreal::ToFString(A->GuestMaker->Token()));
		TestTrue(TEXT("the token is not empty"), !A->P2P->GetAuthenticationToken().IsEmpty());
		TestTrue(TEXT("a player given by Use Token is not a guest of this subsystem"), !A->P2P->IsGuest());
		TestTrue(TEXT("the first player is the host"), A->Session->IsHost());
		TestEqual(TEXT("transport"), A->Session->GetTransport(), FString(TEXT("direct")));
		TestEqual(TEXT("the code has 6 characters"), A->Session->GetCode().Len(), 6);
		return true;
	});

	Script->Add(TEXT("the second player joins the same queue as a client"), 20, [B, Queue]() { JoinQueue(B, Queue, TEXT("{\"skin\":\"blue\"}")); }, [this, A, B]() {
		if (!B->bJoinDone) {
			return false;
		}
		TestFalse(TEXT("the second player is not the host"), B->Session->IsHost());
		TestEqual(TEXT("the same room"), B->Session->GetCode(), A->Session->GetCode());
		return true;
	});

	Script->Add(TEXT("the two connect over WebRTC: both list two connected players and know the host"), 40, nullptr, [A, B]() {
		return A->AllConnected(2) && B->AllConnected(2) && B->Session->GetHost().Id == A->Session->GetMe().Id && A->HostEvents > 0 && B->HostEvents > 0 && A->PlayersEvents > 0 && B->PlayersEvents > 0;
	});

	Script->Add(TEXT("the host sees the other player's options, and both have the game round"), 20, nullptr, [this, A, B]() {
		if (!A->Session->GetRound().bHasRound || !B->Session->GetRound().bHasRound) {
			return false;
		}
		for (const FGFP2PPlayer& Player : A->Session->GetPlayers()) {
			if (Player.Id == B->Session->GetMe().Id) {
				TestEqual(TEXT("the client's options on the host"), Player.OptionsJson, FString(TEXT("{\"skin\":\"blue\"}")));
			}
		}
		for (const FGFP2PPlayer& Player : B->Session->GetPlayers()) {
			if (Player.Id == A->Session->GetMe().Id) {
				TestEqual(TEXT("the host's options on the client"), Player.OptionsJson, FString(TEXT("{\"skin\":\"red\"}")));
			}
		}
		TestTrue(TEXT("the client has its own game round id"), B->Session->GetRound().GameRoundIds.Contains(B->Session->GetMe().Id));
		TestEqual(TEXT("the same round"), A->Session->GetRound().MultiplayerGameRoundId, B->Session->GetRound().MultiplayerGameRoundId);
		TestTrue(TEXT("a game round for each player"), A->Session->GetRound().GameRoundIds.Contains(A->Session->GetMe().Id) && A->Session->GetRound().GameRoundIds.Contains(B->Session->GetMe().Id));
		return true;
	});

	Script->Add(TEXT("the host sets the state and the client sends it a message"), 20, [this, A, B]() {
		TestTrue(TEXT("SetStateJson"), A->Session->SetStateJson(TEXT("{\"score\":1,\"list\":[1,2]}")));
		TestTrue(TEXT("SendJson"), B->Session->SendJson(TEXT("hello"), TEXT("{\"n\":1}")));
		TestFalse(TEXT("a client cannot set the state"), B->Session->SetStateJson(TEXT("{\"score\":9}")));
		TestTrue(TEXT("and is told why"), B->Session->GetLastError().Contains(TEXT("Only the host can"))); }, [this, A, B]() {
		const FHeardMessage* Hello = A->Find(TEXT("hello"));
		if (!Hello || NumberIn(B->Session->GetState(), TEXT("score")) != 1) {
			return false;
		}
		TestEqual(TEXT("the sender"), Hello->From, B->Session->GetMe().Id);
		TestEqual(TEXT("the data"), B->Session->GetStateJson(), FString(TEXT("{\"score\":1,\"list\":[1,2]}")));
		TestTrue(TEXT("Get State hands out one object until the state changes"), B->Session->GetState() == B->Session->GetState());
		TestTrue(TEXT("the host heard its own state change"), A->StateEvents > 0);
		return true;
	});

	Script->Add(TEXT("the host broadcasts, sends to one player and changes part of the state"), 20, [this, A, B]() {
		TestTrue(TEXT("BroadcastJson"), A->Session->BroadcastJson(TEXT("all"), TEXT("{\"ok\":true}")));
		TestTrue(TEXT("SendToJson"), A->Session->SendToJson(B->Session->GetMe().Id, TEXT("one"), TEXT("\"hi\"")));
		TestTrue(TEXT("UpdateStateJson"), A->Session->UpdateStateJson(TEXT("{\"score\":2,\"list\":null}"))); }, [this, A, B]() {
		const FHeardMessage* All = B->Find(TEXT("all"));
		const FHeardMessage* One = B->Find(TEXT("one"));
		if (!All || !One || NumberIn(B->Session->GetState(), TEXT("score")) != 2) {
			return false;
		}
		TestEqual(TEXT("the sender of the broadcast"), All->From, A->Session->GetMe().Id);
		TestEqual(TEXT("the data sent to one player"), One->Data.IsValid() ? One->Data->AsString() : FString(), FString(TEXT("hi")));
		TestEqual(TEXT("null removed the key"), B->Session->GetStateJson(), FString(TEXT("{\"score\":2}")));
		TestTrue(TEXT("the client got the change as a patch"), B->bLastStateHadPatch);
		return true;
	});

	Script->Add(TEXT("the host ends the session with results and both close with 'ended'"), 20, [this, A, B]() {
		FGFP2PResult First;
		First.UserId = A->Session->GetMe().Id;
		First.Score = 3;
		First.Place = 1;
		FGFP2PResult Second;
		Second.UserId = B->Session->GetMe().Id;
		Second.Score = 1;
		Second.Place = 2;
		TestTrue(TEXT("End"), A->Session->End({First, Second}, TEXT("{\"map\":\"test\"}"))); }, [this, A, B]() {
		if (!A->bClosed || !B->bClosed) {
			return false;
		}
		TestEqual(TEXT("the host's reason"), A->ClosedReason, FString(TEXT("ended")));
		TestEqual(TEXT("End went through, so On End Failed did not fire"), A->EndFailedEvents, 0);
		TestEqual(TEXT("the client connected in time, so On Connect Failed did not fire on the host"), A->ConnectFailedEvents, 0);
		TestEqual(TEXT("On Connect Failed never fires on a client"), B->ConnectFailedEvents, 0);
		TestEqual(TEXT("the client's reason"), B->ClosedReason, FString(TEXT("ended")));
		return true;
	});

	FAutomationTestFramework::Get().EnqueueLatentCommand(Script);
	return true;
}

namespace GameFuseP2PTestsDetail {

/** A link made in the test: it sends nothing, and the test calls its events by hand. */
struct FHandLink : public GameFuseMP::IP2PLink
{
	GameFuseMP::FP2PPlayer MePlayer;
	GameFuseMP::FP2PLinkEvents Events;

	virtual std::string Transport() const override { return "direct"; }
	virtual std::string Code() const override { return "ABC234"; }
	virtual GameFuseMP::FP2PPlayer Me() const override { return MePlayer; }
	virtual void Start(GameFuseMP::FP2PLinkEvents InEvents) override { Events = MoveTemp(InEvents); }
	virtual bool IsWaitingInQueue() const override { return false; }
	virtual bool IsConnectedToHost() const override { return true; }
	virtual double Now() const override { return 0.0; }
	virtual bool SendFrame(int64_t, const GameFuseMP::Value&, std::string*) override { return true; }
	virtual bool BroadcastFrame(const GameFuseMP::Value&, int64_t, std::string*) override { return true; }
	virtual void Lock() override {}
	virtual void Kick(int64_t, const std::string&) override {}
	virtual void End(const GameFuseMP::Value&, const GameFuseMP::Value&) override {}
	virtual void Leave() override
	{
		if (Events.OnClosed) {
			Events.OnClosed("left", "");
		}
	}
};

/** A UGameFuseP2PSession for player MeId on a hand link, with HostId as the host. */
TStrongObjectPtr<UGameFuseP2PSession> MakeHandSession(int64 MeId, int64 HostId, std::shared_ptr<FHandLink>& OutLink)
{
	OutLink = std::make_shared<FHandLink>();
	OutLink->MePlayer.Id = MeId;
	OutLink->MePlayer.Name = "me";
	const std::shared_ptr<GameFuseMP::FP2PSession> Core = GameFuseMP::FP2PSession::Create(OutLink);
	OutLink->Events.OnHost(HostId);
	TStrongObjectPtr<UGameFuseP2PSession> Session(NewObject<UGameFuseP2PSession>());
	Session->Init(Core);
	return Session;
}

} // namespace GameFuseP2PTestsDetail

// On Connect Failed, from the core to the game: the host's game hears it once for each time the
// link says so, with the player as an FGFP2PPlayer; a client's game never does. (When the link
// says so - 20 seconds, once, the host only, never on relay - is covered by the standalone tests.)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGameFuseP2PSessionConnectFailedTest, "GameFuse.P2P.Session.ConnectFailed", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGameFuseP2PSessionConnectFailedTest::RunTest(const FString& Parameters)
{
	using namespace GameFuseP2PTestsDetail;
	// (The session says it in the log as a warning each time.)
	AddExpectedError(TEXT("was matched but could not connect to the host"), EAutomationExpectedErrorFlags::Contains, 0);

	GameFuseMP::FP2PPlayer Stuck;
	Stuck.Id = 7;
	Stuck.Name = "Bob";
	Stuck.Seat = 1;
	Stuck.bConnected = false;
	Stuck.Options.Set("skin", "blue");

	// the host
	std::shared_ptr<FHandLink> HostLink;
	const TStrongObjectPtr<UGameFuseP2PSession> Host = MakeHandSession(1, 1, HostLink);
	TestTrue(TEXT("this session is the host"), Host->IsHost());
	TArray<FGFP2PPlayer> Heard;
	Host->OnConnectFailedNative.AddLambda([&Heard](const FGFP2PPlayer& Player) { Heard.Add(Player); });
	HostLink->Events.OnConnectFailed(Stuck);
	TestEqual(TEXT("the host's game heard On Connect Failed once"), Heard.Num(), 1);
	if (Heard.Num() == 1) {
		TestEqual(TEXT("the player's id"), Heard[0].Id, static_cast<int64>(7));
		TestEqual(TEXT("the player's name"), Heard[0].Name, FString(TEXT("Bob")));
		TestEqual(TEXT("the player's seat"), Heard[0].Seat, 1);
		TestTrue(TEXT("the player is not connected"), !Heard[0].bConnected);
		TestEqual(TEXT("the player's options"), Heard[0].OptionsJson, FString(TEXT("{\"skin\":\"blue\"}")));
	}
	TestTrue(TEXT("the session stays open"), !Host->IsClosed());
	HostLink->Events.OnConnectFailed(HostLink->MePlayer);
	TestEqual(TEXT("never about the host itself"), Heard.Num(), 1);
	HostLink->Events.OnConnectFailed(Stuck);
	TestEqual(TEXT("each time the link says so"), Heard.Num(), 2);
	Host->Leave();
	HostLink->Events.OnConnectFailed(Stuck);
	TestEqual(TEXT("nothing after the session closed"), Heard.Num(), 2);

	// a client
	std::shared_ptr<FHandLink> ClientLink;
	const TStrongObjectPtr<UGameFuseP2PSession> Client = MakeHandSession(2, 1, ClientLink);
	TestTrue(TEXT("this session is a client"), !Client->IsHost());
	int32 HeardOnClient = 0;
	Client->OnConnectFailedNative.AddLambda([&HeardOnClient](const FGFP2PPlayer&) { ++HeardOnClient; });
	ClientLink->Events.OnConnectFailed(Stuck);
	TestEqual(TEXT("a client's game never hears On Connect Failed"), HeardOnClient, 0);
	Client->Leave();
	return true;
}

// One Unreal player and one player of another GameFuse SDK (Tests/Interop/node-player.mjs runs the
// JavaScript SDK in Node) meet in a queue. Whichever joined first is the host. Each side does the same:
//   the host sets the state { host: <its sdk> };
//   both broadcast "hello" { sdk }, and answer the other's with SendTo "echo" { sdk, got };
//   the client, once it has the state, the hello and the echo, sends the host "ready";
//   the host then ends the session, and both close with "ended".
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGameFuseP2PDirectInteropTest, "GameFuse.P2P.Direct.Interop", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGameFuseP2PDirectInteropTest::RunTest(const FString& Parameters)
{
	using namespace GameFuseP2PTestsDetail;
	FStack Stack;
	if (!ReadStack(Stack) || Stack.Queue.IsEmpty()) {
		AddInfo(TEXT("Not run: no test stack and queue on the command line (-GameFuseP2PApi= -GameFuseP2PGameId= -GameFuseP2PGameToken= -GameFuseP2PQueue=)."));
		return true;
	}
	const TSharedRef<FSide> Me = MakeSide(Stack);
	const TSharedRef<FScript> Script = MakeShared<FScript>(this, TArray<TSharedRef<FSide>>({Me}));

	Script->Add(TEXT("a guest signs in"), 20, [Me, Stack]() { SignIn(Me, Stack); }, [Me]() { return Me->bSignedIn; });

	Script->Add(TEXT("joins the queue"), 20, [Me, Stack]() { JoinQueue(Me, Stack.Queue, TEXT("{\"sdk\":\"unreal\"}")); }, [this, Me]() {
		if (!Me->bJoinDone) {
			return false;
		}
		AddInfo(FString::Printf(TEXT("in room %s as the %s"), *Me->Session->GetCode(), Me->Session->IsHost() ? TEXT("host") : TEXT("client")));
		return true;
	});

	Script->Add(TEXT("connects to the other SDK's player over WebRTC"), 120, nullptr, [Me]() { return Me->AllConnected(2); });

	Script->Add(TEXT("says hello; the host sets the state"), 20, [this, Me]() {
		if (Me->Session->IsHost()) {
			TestTrue(TEXT("SetStateJson"), Me->Session->SetStateJson(TEXT("{\"host\":\"unreal\"}")));
		}
		TestTrue(TEXT("BroadcastJson"), Me->Session->BroadcastJson(TEXT("hello"), TEXT("{\"sdk\":\"unreal\"}"))); }, nullptr);

	Script->Add(TEXT("hears the other player's hello and answers it"), 30, nullptr, [this, Me]() {
		const FHeardMessage* Hello = Me->Find(TEXT("hello"));
		if (!Hello) {
			return false;
		}
		TestEqual(TEXT("the other SDK"), TextIn(Hello->Data, TEXT("sdk")), FString(TEXT("js")));
		TestTrue(TEXT("SendToJson"), Me->Session->SendToJson(Hello->From, TEXT("echo"), TEXT("{\"sdk\":\"unreal\",\"got\":\"js\"}")));
		return true;
	});

	Script->Add(TEXT("gets its own hello echoed back, and the state"), 30, nullptr, [this, Me]() {
		const FHeardMessage* Echo = Me->Find(TEXT("echo"));
		FString Host;
		Me->Session->GetState()->TryGetStringField(TEXT("host"), Host);
		if (!Echo || Host.IsEmpty()) {
			return false;
		}
		TestEqual(TEXT("the echo"), TextIn(Echo->Data, TEXT("got")), FString(TEXT("unreal")));
		TestEqual(TEXT("the state is the host's"), Host, FString(Me->Session->IsHost() ? TEXT("unreal") : TEXT("js")));
		return true;
	});

	Script->Add(TEXT("the client says it is ready and the host ends the session: closed 'ended'"), 30, [this, Me]() {
		if (!Me->Session->IsHost()) {
			TestTrue(TEXT("SendJson"), Me->Session->SendJson(TEXT("ready"), TEXT("{}")));
		} }, [this, Me]() {
		if (Me->Session->IsHost() && !Me->Session->IsClosed() && Me->Find(TEXT("ready"))) {
			FGFP2PResult Mine;
			Mine.UserId = Me->Session->GetMe().Id;
			Mine.Score = 1;
			Mine.Place = 1;
			TestTrue(TEXT("End"), Me->Session->End({Mine}, FString()));
		}
		if (!Me->bClosed) {
			return false;
		}
		TestEqual(TEXT("the reason"), Me->ClosedReason, FString(TEXT("ended")));
		return true;
	});

	FAutomationTestFramework::Get().EnqueueLatentCommand(Script);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
