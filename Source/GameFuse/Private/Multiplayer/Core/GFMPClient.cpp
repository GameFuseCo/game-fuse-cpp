/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "GFMPClient.h"

#include "GFMPJson.h"

namespace GameFuseMP {

// A /join request that may stay open while matchmaking; LeaveQueue cancels it.
struct FClient::FWaiting
{
	bool bFinished = false;
	std::shared_ptr<IHttpCall> Call;
	FJoinDone Done;
};

namespace ClientDetail {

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

std::string CouldNotReach(const std::string& Address)
{
	return "Could not reach " + Url::Origin(Address) + ". Check your connection, and that the address is right.";
}

const double ResumeWaits[] = {0, 0.5, 1};
const int ResumeTries = 3;

} // namespace ClientDetail

std::shared_ptr<FClient> FClient::Create(FClientConfig Config, FPlatform Platform)
{
	return std::make_shared<FClient>(std::move(Config), std::move(Platform));
}

FClient::FClient(FClientConfig InConfig, FPlatform Platform) :
	ClientConfig(std::move(InConfig))
{
	while (!ClientConfig.ApiUrl.empty() && ClientConfig.ApiUrl.back() == '/') {
		ClientConfig.ApiUrl.pop_back();
	}
	if (!Platform.Storage) {
		Platform.Storage = std::make_shared<FMemoryStorage>();
	}
	if (!Platform.SessionStorage) {
		Platform.SessionStorage = std::make_shared<FMemoryStorage>();
	}
	Context = std::make_shared<FSessionContext>();
	Context->Platform = std::move(Platform);
	Context->bAutoReconnect = ClientConfig.bAutoReconnect;
	Context->SessionKey = SessionKey();
}

FClient::~FClient()
{
	if (Waiting && Waiting->Call) {
		Waiting->Call->Cancel();
	}
}

std::string FClient::GuestKey() const
{
	return "gamefuse.guest." + std::to_string(ClientConfig.GameId);
}

std::string FClient::SessionKey() const
{
	return "gamefuse.room." + std::to_string(ClientConfig.GameId);
}

void FClient::SetAutoReconnect(bool bInAutoReconnect)
{
	ClientConfig.bAutoReconnect = bInAutoReconnect;
	Context->bAutoReconnect = bInAutoReconnect; // rooms read it when their connection drops
}

void FClient::PostJson(const std::string& Address, const FHeaders& Headers, const std::string& Body, FHttpDone Done, std::shared_ptr<IHttpCall>* OutCall)
{
	FHeaders All{{"Content-Type", "application/json"}, {"Accept", "application/json"}};
	All.insert(All.end(), Headers.begin(), Headers.end());
	std::shared_ptr<IHttpCall> Call = Context->Platform.Http->Post(Address, All, Body, std::move(Done));
	if (OutCall) {
		*OutCall = Call;
	}
}

// ---- signing in ----

void FClient::SignInAsGuest(FDone Done)
{
	bIsGuest = true;
	if (ClientConfig.GameId == 0) {
		Done(ClientDetail::MakeError("GameFuse Multiplayer needs the game id and token (both are on the game's page on the GameFuse dashboard)."));
		return;
	}
	std::string Saved;
	if (Context->Platform.Storage->Get(GuestKey(), Saved) && !Saved.empty()) {
		AuthToken = Saved;
		Done(FError());
		return;
	}
	Value Body = Value::MakeObject();
	Body.Set("game_id", ClientConfig.GameId);
	Body.Set("game_token", ClientConfig.GameToken);
	std::weak_ptr<FClient> Weak = shared_from_this();
	PostJson(ClientConfig.ApiUrl + "/api/v3/users/guest", {}, Json::Write(Body), [Weak, Done](const FHttpResponse& Response) {
		std::shared_ptr<FClient> Self = Weak.lock();
		if (!Self) {
			return;
		}
		if (!Response.bConnected) {
			Done(ClientDetail::MakeError(ClientDetail::CouldNotReach(Self->ClientConfig.ApiUrl)));
			return;
		}
		const Value Answer = ClientDetail::ParseBody(Response.Body);
		const std::string& Token = Answer.Get("authentication_token").AsString();
		if (!ClientDetail::IsOk(Response) || Token.empty()) {
			const std::string& Message = Answer.Get("error").AsString();
			Done(ClientDetail::MakeError(!Message.empty() ? Message : "GameFuse could not make a guest player (" + std::to_string(Response.Status) + "). Check the game id and token.", std::string(), Response.Status));
			return;
		}
		Self->AuthToken = Token;
		Self->Context->Platform.Storage->Set(Self->GuestKey(), Token);
		Done(FError());
	});
}

void FClient::RenewGuest(FDone Done)
{
	Context->Platform.Storage->Remove(GuestKey());
	AuthToken.clear();
	SignInAsGuest(std::move(Done));
}

void FClient::UseToken(const std::string& AuthenticationToken)
{
	bIsGuest = false;
	AuthToken = AuthenticationToken;
}

// ---- tickets ----

void FClient::RequestTicket(std::function<void(const FHttpResponse& Response)> Done)
{
	PostJson(ClientConfig.ApiUrl + "/api/v3/multiplayer/tickets", {{"authentication-token", AuthToken}}, std::string(), std::move(Done));
}

void FClient::FetchTicket(FTicketDone Done)
{
	if (AuthToken.empty()) {
		Done(false, std::string(), std::string(), ClientDetail::MakeError("Sign in before joining: call SignInAsGuest() or UseToken(AuthenticationToken)."));
		return;
	}
	std::weak_ptr<FClient> Weak = shared_from_this();
	auto Finish = [Weak, Done](const FHttpResponse& Response) {
		std::shared_ptr<FClient> Self = Weak.lock();
		if (!Self) {
			return;
		}
		if (!Response.bConnected) {
			Done(false, std::string(), std::string(), ClientDetail::MakeError(ClientDetail::CouldNotReach(Self->ClientConfig.ApiUrl)));
			return;
		}
		const Value Answer = ClientDetail::ParseBody(Response.Body);
		if (!ClientDetail::IsOk(Response)) {
			const std::string& Message = Answer.Get("error").AsString();
			Done(false, std::string(), std::string(), ClientDetail::MakeError(!Message.empty() ? Message : "GameFuse refused to give a join ticket (" + std::to_string(Response.Status) + ").", std::string(), Response.Status));
			return;
		}
		Done(true, Answer.Get("ticket").AsString(), Answer.Get("host_url").AsString(), FError());
	};
	RequestTicket([Weak, Finish, Done](const FHttpResponse& Response) {
		std::shared_ptr<FClient> Self = Weak.lock();
		if (!Self) {
			return;
		}
		if (Response.bConnected && Response.Status == 401 && Self->bIsGuest) {
			// The saved guest no longer exists (the game's players were reset?). Make a new one and try once more.
			Self->Context->Platform.Storage->Remove(Self->GuestKey());
			Self->AuthToken.clear();
			Self->SignInAsGuest([Weak, Finish, Done](const FError& Error) {
				std::shared_ptr<FClient> Inner = Weak.lock();
				if (!Inner) {
					return;
				}
				if (Error.IsSet()) {
					Done(false, std::string(), std::string(), Error);
					return;
				}
				Inner->RequestTicket(Finish);
			});
			return;
		}
		Finish(Response);
	});
}

// ---- joining ----

void FClient::JoinQueue(const std::string& Queue, const Value& Options, FJoinDone Done)
{
	Value Request = Value::MakeObject();
	Request.Set("mode", "queue");
	Request.Set("queue", Queue);
	Join(std::move(Request), Options, std::move(Done));
}

void FClient::CreateRoom(const std::string& GameMode, const Value& Options, FJoinDone Done)
{
	Value Request = Value::MakeObject();
	Request.Set("mode", "create");
	if (!GameMode.empty()) {
		Request.Set("gameMode", GameMode);
	}
	Join(std::move(Request), Options, std::move(Done));
}

void FClient::JoinRoom(const std::string& Code, const Value& Options, FJoinDone Done)
{
	Value Request = Value::MakeObject();
	Request.Set("mode", "code");
	Request.Set("code", Code);
	Join(std::move(Request), Options, std::move(Done));
}

void FClient::LeaveQueue()
{
	std::shared_ptr<FWaiting> Current = Waiting;
	Waiting = nullptr;
	if (!Current || Current->bFinished) {
		return;
	}
	Current->bFinished = true;
	if (Current->Call) {
		Current->Call->Cancel(); // closing the request takes this player out of the queue
	}
	FJoinDone Done = std::move(Current->Done);
	if (Done) {
		Done(nullptr, ClientDetail::MakeError("You left the queue.", "cancelled"));
	}
}

void FClient::Join(Value Request, const Value& Options, FJoinDone Done)
{
	Value JoinOptions = Options.IsObject() ? Options : Value::MakeObject();
	if (!JoinOptions.Find("clientVersion") && !ClientConfig.ClientVersion.empty()) {
		JoinOptions.Set("clientVersion", ClientConfig.ClientVersion);
	}
	std::weak_ptr<FClient> Weak = shared_from_this();
	FetchTicket([Weak, Request, JoinOptions, Done](bool bOk, const std::string& Ticket, const std::string& HostUrl, const FError& TicketError) {
		std::shared_ptr<FClient> Self = Weak.lock();
		if (!Self) {
			return;
		}
		if (!bOk) {
			Done(nullptr, TicketError);
			return;
		}
		Value Body = Request;
		Body.Set("ticket", Ticket);
		if (const Value* Version = JoinOptions.Find("clientVersion")) {
			Body.Set("clientVersion", *Version);
		}
		Body.Set("options", JoinOptions);

		std::shared_ptr<FWaiting> Pending = std::make_shared<FWaiting>();
		Pending->Done = Done;
		Self->Waiting = Pending;
		const std::string JoinAddress = Url::ToHttp(HostUrl) + "/join";
		Self->PostJson(JoinAddress, {}, Json::Write(Body), [Weak, Pending, HostUrl, JoinAddress](const FHttpResponse& Response) {
			std::shared_ptr<FClient> Inner = Weak.lock();
			if (!Inner || Pending->bFinished) {
				return; // (LeaveQueue already answered)
			}
			Pending->bFinished = true;
			if (Inner->Waiting == Pending) {
				Inner->Waiting = nullptr;
			}
			FJoinDone Finish = std::move(Pending->Done);
			if (!Response.bConnected) {
				Finish(nullptr, ClientDetail::MakeError(ClientDetail::CouldNotReach(JoinAddress)));
				return;
			}
			const Value Answer = ClientDetail::ParseBody(Response.Body);
			if (!ClientDetail::IsOk(Response)) {
				// Code: 'no_match' | 'rejected' | 'cancelled' from matchmaking, 'busy' at the usage limit, else empty
				const std::string& Message = Answer.Get("error").AsString();
				Finish(nullptr, ClientDetail::MakeError(!Message.empty() ? Message : "The multiplayer server refused the join.", Answer.Get("reason").AsString(), Response.Status));
				return;
			}
			std::shared_ptr<FRoom> Room = std::make_shared<FRoom>(Inner->Context, HostUrl);
			std::weak_ptr<FRoom> WeakRoom = Room;
			Room->Enter(Answer.Get("reservation"), [WeakRoom, Finish](const FError& Error) {
				if (Error.IsSet()) {
					Finish(nullptr, Error);
					return;
				}
				Finish(WeakRoom.lock(), FError());
			});
		}, &Pending->Call);
	});
}

// ---- resume ----

void FClient::Resume(FJoinDone Done)
{
	std::string SavedText;
	Value Saved;
	if (!Context->Platform.SessionStorage->Get(SessionKey(), SavedText) || !Json::Parse(SavedText, Saved) || Saved.Get("hostUrl").AsString().empty() || Saved.Get("token").AsString().empty()) {
		Done(nullptr, FError());
		return;
	}
	ResumeTry(Saved.Get("hostUrl").AsString(), Saved.Get("token").AsString(), 0, std::move(Done));
}

void FClient::ResumeTry(std::string HostUrl, std::string Token, int Try, FJoinDone Done)
{
	// The server may still be noticing that the old connection went away; give it a moment.
	std::weak_ptr<FClient> Weak = shared_from_this();
	Context->Platform.Scheduler->After(ClientDetail::ResumeWaits[Try], [Weak, HostUrl, Token, Try, Done]() {
		std::shared_ptr<FClient> Self = Weak.lock();
		if (!Self) {
			return;
		}
		std::shared_ptr<FRoom> Room = std::make_shared<FRoom>(Self->Context, HostUrl);
		std::weak_ptr<FRoom> WeakRoom = Room;
		Room->EnterWithToken(Token, [Weak, WeakRoom, HostUrl, Token, Try, Done](const FError& Error, bool bRoomGone) {
			std::shared_ptr<FClient> Inner = Weak.lock();
			if (!Inner) {
				return;
			}
			if (!Error.IsSet()) {
				Done(WeakRoom.lock(), FError());
				return;
			}
			if (bRoomGone || Try + 1 >= ClientDetail::ResumeTries) {
				Inner->Context->Platform.SessionStorage->Remove(Inner->SessionKey());
				Done(nullptr, FError());
				return;
			}
			Inner->ResumeTry(HostUrl, Token, Try + 1, Done);
		});
	});
}

} // namespace GameFuseMP
