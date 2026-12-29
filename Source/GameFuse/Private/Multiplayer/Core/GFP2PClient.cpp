/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "GFP2PClient.h"

#include "GFMPJson.h"
#include "GFP2PRelayLink.h"

namespace GameFuseMP {

// A join on its way; LeaveQueue answers a queue one with 'cancelled'.
struct FP2PClient::FPending
{
	bool bFinished = false;
	bool bQueue = false;
	FJoinDone Done;
};

namespace P2PClientDetail {

const int MaxPlayers = 32;
const double HostKnownSeconds = 10;

FError MakeError(const std::string& Message, const std::string& Code = std::string(), int Status = 0)
{
	FError Error;
	Error.Message = Message;
	Error.Code = Code;
	Error.Status = Status;
	return Error;
}

Value ParseBody(const std::string& Body)
{
	Value Parsed;
	if (!Json::Parse(Body, Parsed) || !Parsed.IsObject()) {
		return Value::MakeObject();
	}
	return Parsed;
}

bool IsOk(const FHttpResponse& Response)
{
	return Response.bConnected && Response.Status >= 200 && Response.Status < 300;
}

FError CouldNotReach(const std::string& ApiUrl)
{
	return MakeError("Could not reach " + ApiUrl + ". Check your connection, and that the address is right.");
}

/** The error of a GameFuse answer that is not a 2xx. */
FError Refused(const FHttpResponse& Response, const std::string& Fallback)
{
	const Value Answer = ParseBody(Response.Body);
	const std::string& Message = Answer.Get("error").AsString();
	std::string Code = Answer.Get("reason").AsString();
	if (Code.empty() && Response.Status == 429) {
		Code = "busy"; // too many calls: try again in a moment
	}
	if (!Message.empty()) {
		return MakeError(Message, Code, Response.Status);
	}
	if (Response.Status == 429) {
		return MakeError("GameFuse is taking too many calls from this player right now. Try again in a moment.", Code, Response.Status);
	}
	return MakeError(Fallback + " (" + std::to_string(Response.Status) + ").", Code, Response.Status);
}

} // namespace P2PClientDetail

std::shared_ptr<FP2PClient> FP2PClient::Create(FP2PClientConfig Config, FPlatform Platform)
{
	return std::make_shared<FP2PClient>(std::move(Config), std::move(Platform));
}

FP2PClient::FP2PClient(FP2PClientConfig InConfig, FPlatform InPlatform) :
	ClientConfig(std::move(InConfig)), Platform(std::move(InPlatform))
{
	while (!ClientConfig.ApiUrl.empty() && ClientConfig.ApiUrl.back() == '/') {
		ClientConfig.ApiUrl.pop_back();
	}
	if (!Platform.Storage) {
		Platform.Storage = std::make_shared<FMemoryStorage>();
	}
	// The relay link must not leave a room-code session behind for Resume: a P2P session cannot be resumed.
	Platform.SessionStorage = std::make_shared<FMemoryStorage>();
	FClientConfig InnerConfig;
	InnerConfig.ApiUrl = ClientConfig.ApiUrl;
	InnerConfig.GameId = ClientConfig.GameId;
	InnerConfig.GameToken = ClientConfig.GameToken;
	Inner = FClient::Create(InnerConfig, Platform);
}

FP2PClient::~FP2PClient() = default;

void FP2PClient::SignInAsGuest(FDone Done)
{
	Inner->SignInAsGuest(std::move(Done));
}

void FP2PClient::UseToken(const std::string& AuthenticationToken)
{
	Inner->UseToken(AuthenticationToken);
}

void FP2PClient::Call(const std::string& Path, const std::string& Body, FCallDone Done, bool bRetried)
{
	const FHeaders Headers{{"Content-Type", "application/json"}, {"Accept", "application/json"}, {"authentication-token", Inner->Token()}};
	std::weak_ptr<FP2PClient> Weak = shared_from_this();
	FHttpDone Answered = [Weak, Path, Body, Done, bRetried](const FHttpResponse& Response) {
		std::shared_ptr<FP2PClient> Self = Weak.lock();
		if (!Self) {
			return;
		}
		if (Response.bConnected && Response.Status == 401 && Self->Inner->IsGuest() && !bRetried) {
			// The saved guest no longer exists (the game's players were reset?). Make a new one and try once more.
			Self->Inner->RenewGuest([Weak, Path, Body, Done, Response](const FError& Error) {
				std::shared_ptr<FP2PClient> Again = Weak.lock();
				if (!Again) {
					return;
				}
				if (Error.IsSet()) {
					Done(Response);
					return;
				}
				Again->Call(Path, Body, Done, true);
			});
			return;
		}
		Done(Response);
	};
	const std::string Address = ClientConfig.ApiUrl + Path;
	if (Body.empty()) {
		Platform.Http->Get(Address, Headers, std::move(Answered));
	} else {
		Platform.Http->Post(Address, Headers, Body, std::move(Answered));
	}
}

// ---- joining ----

void FP2PClient::JoinQueue(const std::string& Queue, const FP2PJoinOptions& Options, FJoinDone Done)
{
	FRequest Request;
	Request.Mode = EMode::Queue;
	Request.Argument = Queue;
	Request.Options = Options;
	Join(std::move(Request), std::move(Done));
}

void FP2PClient::CreateRoom(const FP2PJoinOptions& Options, FJoinDone Done)
{
	FRequest Request;
	Request.Mode = EMode::Create;
	Request.Options = Options;
	Join(std::move(Request), std::move(Done));
}

void FP2PClient::JoinRoom(const std::string& Code, const Value& Options, FJoinDone Done)
{
	FRequest Request;
	Request.Mode = EMode::Code;
	Request.Argument = Code;
	Request.Options.Options = Options;
	Join(std::move(Request), std::move(Done));
}

void FP2PClient::LeaveQueue()
{
	std::shared_ptr<FP2PClient> Self = shared_from_this();
	// Joins still on their way.
	const std::vector<std::shared_ptr<FPending>> Joins = PendingJoins;
	for (const std::shared_ptr<FPending>& Pending : Joins) {
		if (Pending->bQueue && !Pending->bFinished) {
			Finish(Pending, nullptr, P2PClientDetail::MakeError("You left the queue.", "cancelled"));
		}
	}
	Inner->LeaveQueue();
	// Sessions waiting alone in a queue room.
	std::vector<std::weak_ptr<FP2PSession>> Sessions;
	Sessions.swap(QueueSessions);
	for (const std::weak_ptr<FP2PSession>& Weak : Sessions) {
		std::shared_ptr<FP2PSession> Session = Weak.lock();
		if (!Session || Session->IsClosed()) {
			continue;
		}
		if (Session->GetLink()->IsWaitingInQueue()) {
			Session->Leave();
		} else {
			QueueSessions.push_back(Weak);
		}
	}
}

void FP2PClient::Finish(const std::shared_ptr<FPending>& Pending, std::shared_ptr<FP2PSession> Session, const FError& Error)
{
	if (Pending->bFinished) {
		// LeaveQueue already answered: a session that still arrives is left at once.
		if (Session) {
			Session->Leave();
		}
		return;
	}
	Pending->bFinished = true;
	for (size_t Index = 0; Index < PendingJoins.size(); ++Index) {
		if (PendingJoins[Index] == Pending) {
			PendingJoins.erase(PendingJoins.begin() + static_cast<std::ptrdiff_t>(Index));
			break;
		}
	}
	if (Session && Pending->bQueue) {
		QueueSessions.push_back(Session);
	}
	FJoinDone Done = std::move(Pending->Done);
	Pending->Done = nullptr;
	if (Done) {
		Done(std::move(Session), Error);
	}
}

void FP2PClient::Join(FRequest Request, FJoinDone Done)
{
	if (!Inner->IsSignedIn()) {
		Done(nullptr, P2PClientDetail::MakeError("Sign in before joining: call SignInAsGuest() or UseToken(AuthenticationToken)."));
		return;
	}
	if (!Request.Options.Options.IsObject()) {
		Request.Options.Options = Value::MakeObject();
	}
	if (Request.Options.ClientVersion.empty()) {
		Request.Options.ClientVersion = ClientConfig.ClientVersion;
	}
	std::shared_ptr<FPending> Pending = std::make_shared<FPending>();
	Pending->bQueue = Request.Mode == EMode::Queue;
	Pending->Done = std::move(Done);
	PendingJoins.push_back(Pending);

	// The game's multiplayer setup can change on the dashboard, so ask before every join.
	std::weak_ptr<FP2PClient> Weak = shared_from_this();
	Call("/api/v3/p2p/config", std::string(), [Weak, Pending, Request](const FHttpResponse& Response) {
		std::shared_ptr<FP2PClient> Self = Weak.lock();
		if (!Self || Pending->bFinished) {
			return;
		}
		if (!Response.bConnected) {
			Self->Finish(Pending, nullptr, P2PClientDetail::CouldNotReach(Self->ClientConfig.ApiUrl));
			return;
		}
		if (!P2PClientDetail::IsOk(Response)) {
			Self->Finish(Pending, nullptr, P2PClientDetail::Refused(Response, "GameFuse did not give this game's P2P Multiplayer setup"));
			return;
		}
		const Value Setup = P2PClientDetail::ParseBody(Response.Body);
		const std::string& Transport = Setup.Get("transport").AsString();
		if (Transport.empty()) {
			if (!Setup.Get("enabled").AsBool()) {
				Self->Finish(Pending, nullptr, P2PClientDetail::MakeError("Multiplayer is not switched on for this game. Switch it on in the GameFuse dashboard, on the game's Multiplayer tab.", "not_enabled"));
			} else {
				Self->Finish(Pending, nullptr, P2PClientDetail::MakeError("This game is not set up for P2P Multiplayer. In the GameFuse dashboard, on the game's Multiplayer tab, choose the P2P Multiplayer setup. (A game that runs room code on the servers uses GameFuseMultiplayer.)", "wrong_setup"));
			}
			return;
		}
		if (Transport != "relay") {
			// A way of connecting this version does not have: say so rather than try anything.
			Self->Finish(Pending, nullptr, P2PClientDetail::MakeError("GameFuse says this game's players connect by \"" + Transport + "\", which this version of the GameFuse plugin cannot do. Update the plugin.", "wrong_setup"));
			return;
		}
		if (Request.Mode != EMode::Code && (Request.Options.MaxPlayers < 2 || Request.Options.MaxPlayers > P2PClientDetail::MaxPlayers)) {
			Self->Finish(Pending, nullptr, P2PClientDetail::MakeError("MaxPlayers must be from 2 to " + std::to_string(P2PClientDetail::MaxPlayers) + "; it is " + std::to_string(Request.Options.MaxPlayers) + "."));
			return;
		}
		Self->JoinRelay(Pending, Request);
	});
}

void FP2PClient::JoinRelay(const std::shared_ptr<FPending>& Pending, const FRequest& Request)
{
	Value Options = Request.Options.Options;
	std::weak_ptr<FP2PClient> Weak = shared_from_this();
	const Value Mine = Request.Options.Options;
	const bool bQueue = Request.Mode == EMode::Queue;
	FClient::FJoinDone Joined = [Weak, Pending, Mine, bQueue](std::shared_ptr<FRoom> Room, const FError& RoomError) {
		std::shared_ptr<FP2PClient> Self = Weak.lock();
		if (!Self) {
			return;
		}
		if (!Room) {
			FError Error = RoomError;
			if (Error.Code.empty()) {
				// The multiplayer server says these two in words only.
				if (Error.Status == 404) {
					Error.Code = "not_found";
				} else if (Error.Status == 409 && Error.Message.find("full") != std::string::npos) {
					Error.Code = "full";
				} else if (Error.Status == 429) {
					Error.Code = "busy"; // too many calls: try again in a moment
				}
			}
			Self->Finish(Pending, nullptr, Error);
			return;
		}
		std::shared_ptr<FP2PRelayLink> Link = std::make_shared<FP2PRelayLink>(Room, Self->Platform.Scheduler, Mine, bQueue);
		std::shared_ptr<FP2PSession> Session = FP2PSession::Create(Link);
		// The session is handed over once the room has said who the host is, so IsHost is right from the start.
		Link->WhenHostKnown(P2PClientDetail::HostKnownSeconds, [Weak, Pending, Session](const FError& Error) {
			std::shared_ptr<FP2PClient> Again = Weak.lock();
			if (!Again) {
				return;
			}
			if (Error.IsSet()) {
				Session->Leave();
				Again->Finish(Pending, nullptr, Error);
				return;
			}
			Again->Finish(Pending, Session, FError());
		});
	};
	if (Request.Mode == EMode::Queue) {
		Options.Set("maxPlayers", Request.Options.MaxPlayers);
		// (Only rooms of the same size match.)
		Options.Set("clientVersion", Request.Options.ClientVersion + "#" + std::to_string(Request.Options.MaxPlayers));
		Inner->JoinQueue(Request.Argument, Options, std::move(Joined));
	} else if (Request.Mode == EMode::Create) {
		Options.Set("maxPlayers", Request.Options.MaxPlayers);
		Inner->CreateRoom(std::string(), Options, std::move(Joined));
	} else {
		Inner->JoinRoom(Request.Argument, Options, std::move(Joined));
	}
}

} // namespace GameFuseMP
