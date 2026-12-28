/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "GFMPRoom.h"

#include "GFMPJson.h"
#include "GFMPProtocol.h"

namespace GameFuseMP {

// ---- Reconnect timing -------------------------------------------------------------------

namespace Reconnect {

double DelayFor(int InAttempt)
{
	if (InAttempt < 0) {
		InAttempt = 0;
	}
	return RetrySeconds[InAttempt < RetrySecondsCount ? InAttempt : RetrySecondsCount - 1];
}

std::vector<double> Schedule(double ReconnectSecondsValue)
{
	std::vector<double> Waits;
	const double GiveUp = ReconnectSecondsValue + ServerNoticeSeconds;
	double Elapsed = 0;
	for (int Try = 0;; ++Try) {
		const double Wait = DelayFor(Try);
		if (Elapsed + Wait > GiveUp) {
			break;
		}
		Waits.push_back(Wait);
		Elapsed += Wait;
	}
	return Waits;
}

} // namespace Reconnect

// ---- URLs -------------------------------------------------------------------------------

namespace Url {

namespace UrlDetail {

bool StartsWith(const std::string& Text, const char* Prefix)
{
	return Text.rfind(Prefix, 0) == 0;
}

std::string Encode(const std::string& Text)
{
	static const char* Hex = "0123456789ABCDEF";
	std::string Out;
	for (const char Character : Text) {
		const unsigned char Byte = static_cast<unsigned char>(Character);
		if ((Byte >= 'a' && Byte <= 'z') || (Byte >= 'A' && Byte <= 'Z') || (Byte >= '0' && Byte <= '9') || Byte == '-' || Byte == '_' || Byte == '.' || Byte == '~') {
			Out.push_back(Character);
		} else {
			Out.push_back('%');
			Out.push_back(Hex[Byte >> 4]);
			Out.push_back(Hex[Byte & 15]);
		}
	}
	return Out;
}

std::string StripTrailingSlashes(std::string Text)
{
	while (!Text.empty() && Text.back() == '/') {
		Text.pop_back();
	}
	return Text;
}

} // namespace UrlDetail

std::string ToHttp(const std::string& HostUrl)
{
	if (UrlDetail::StartsWith(HostUrl, "ws")) {
		return "http" + HostUrl.substr(2); // like hostUrl.replace(/^ws/, 'http')
	}
	return HostUrl;
}

std::string Origin(const std::string& AnyUrl)
{
	const size_t Scheme = AnyUrl.find("://");
	if (Scheme == std::string::npos) {
		return AnyUrl;
	}
	const size_t PathStart = AnyUrl.find('/', Scheme + 3);
	return PathStart == std::string::npos ? AnyUrl : AnyUrl.substr(0, PathStart);
}

std::string RoomSocket(const std::string& HostUrl, const Value& Reservation, const std::string& ReconnectionToken)
{
	const bool bSecure = UrlDetail::StartsWith(HostUrl, "wss") || UrlDetail::StartsWith(HostUrl, "https");
	const size_t Scheme = HostUrl.find("://");
	std::string Address = UrlDetail::StripTrailingSlashes(Scheme == std::string::npos ? HostUrl : HostUrl.substr(Scheme + 3));
	const Value& RoomInfo = Reservation.Get("room");
	const std::string& PublicAddress = RoomInfo.Get("publicAddress").AsString();
	if (!PublicAddress.empty()) {
		Address = UrlDetail::StripTrailingSlashes(PublicAddress);
	}
	std::string Result = std::string(bSecure ? "wss://" : "ws://") + Address + "/" + RoomInfo.Get("processId").AsString() + "/" + RoomInfo.Get("roomId").AsString() + "?sessionId=" + UrlDetail::Encode(Reservation.Get("sessionId").AsString());
	if (!ReconnectionToken.empty()) {
		Result += "&reconnectionToken=" + UrlDetail::Encode(ReconnectionToken);
	}
	return Result;
}

} // namespace Url

// ---- A socket carrying the room -----------------------------------------------------------

struct FRoom::FLink
{
	std::shared_ptr<IWebSocket> Socket;
	std::string RoomId;
	std::string Token; // "roomId:token" once joined
	bool bJoined = false;
	bool bDead = false;
	FLinkJoined Joined;
	uint64_t ConnectTimer = 0;
};

namespace RoomDetail {

FPlayer ReadPlayer(const Value& Data)
{
	FPlayer Player;
	Player.Id = Data.Get("id").AsInt();
	Player.Name = Data.Get("name").AsString();
	Player.Seat = static_cast<int>(Data.Get("seat").AsInt());
	const Value* Connected = Data.Find("connected");
	Player.bConnected = Connected ? Connected->AsBool() : true;
	Player.Options = Data.Get("options");
	return Player;
}

std::string DetailText(const Value& Detail)
{
	if (Detail.IsString()) {
		return Detail.AsString();
	}
	return Detail.IsNull() ? std::string() : Json::Write(Detail);
}

std::string ReasonForCloseCode(int Code)
{
	switch (Code) {
		case CloseCode::Left:
			return "left";
		case CloseCode::Ended:
			return "ended";
		case CloseCode::Kicked:
			return "kicked";
		case CloseCode::Error:
			return "error";
		case CloseCode::NoMatch:
			return "no_match";
		default:
			return std::string();
	}
}

} // namespace RoomDetail

// ---- FRoom --------------------------------------------------------------------------------

FRoom::FRoom(std::shared_ptr<FSessionContext> InContext, std::string InHostUrl) :
	Context(std::move(InContext)), HostUrl(std::move(InHostUrl))
{
}

FRoom::~FRoom()
{
	CancelTimer(HelloTimer);
	CancelTimer(RetryTimer);
	if (ReconnectCall) {
		ReconnectCall->Cancel();
	}
	// Dropped without Leave(): leave on purpose rather than leave a seat held.
	DropLink(Current, !bClosed);
	DropLink(Pending, false);
}

const std::string& FRoom::ReconnectionToken() const
{
	return SavedToken;
}

// ---- listeners ----

FRoom::FListenerId FRoom::OnMessage(FMessageListener Listener)
{
	const FListenerId Id = NextListenerId++;
	MessageListeners.push_back({Id, Listener});
	// Nothing is lost if the game adds its listener a moment after joining.
	if (!UnheardMessages.empty() && Listener) {
		std::vector<std::pair<std::string, Value>> Unheard;
		Unheard.swap(UnheardMessages);
		std::shared_ptr<FRoom> Self = shared_from_this();
		for (const auto& Message : Unheard) {
			Listener(Message.first, Message.second);
		}
	}
	return Id;
}

FRoom::FListenerId FRoom::OnPlayers(FPlayersListener Listener)
{
	const FListenerId Id = NextListenerId++;
	PlayersListeners.push_back({Id, Listener});
	if (bHasPlayers && Listener) {
		std::shared_ptr<FRoom> Self = shared_from_this();
		const std::vector<FPlayer> Copy = PlayerList;
		Listener(Copy);
	}
	return Id;
}

FRoom::FListenerId FRoom::OnReconnecting(FEventListener Listener)
{
	const FListenerId Id = NextListenerId++;
	ReconnectingListeners.push_back({Id, std::move(Listener)});
	return Id;
}

FRoom::FListenerId FRoom::OnReconnected(FEventListener Listener)
{
	const FListenerId Id = NextListenerId++;
	ReconnectedListeners.push_back({Id, std::move(Listener)});
	return Id;
}

FRoom::FListenerId FRoom::OnClosed(FClosedListener Listener)
{
	const FListenerId Id = NextListenerId++;
	ClosedListeners.push_back({Id, std::move(Listener)});
	return Id;
}

namespace RoomDetail {

template <typename T>
void RemoveListener(std::vector<T>& Listeners, uint64_t Id)
{
	for (size_t Index = 0; Index < Listeners.size(); ++Index) {
		if (Listeners[Index].Id == Id) {
			Listeners.erase(Listeners.begin() + static_cast<std::ptrdiff_t>(Index));
			return;
		}
	}
}

} // namespace RoomDetail

void FRoom::Off(FListenerId Id)
{
	RoomDetail::RemoveListener(MessageListeners, Id);
	RoomDetail::RemoveListener(PlayersListeners, Id);
	RoomDetail::RemoveListener(ReconnectingListeners, Id);
	RoomDetail::RemoveListener(ReconnectedListeners, Id);
	RoomDetail::RemoveListener(ClosedListeners, Id);
}

void FRoom::EmitMessage(const std::string& Type, const Value& Data)
{
	if (MessageListeners.empty()) {
		if (UnheardMessages.size() < Reconnect::BufferedMessagesMax) {
			UnheardMessages.emplace_back(Type, Data);
		}
		return;
	}
	const auto Listeners = MessageListeners;
	for (const auto& Listener : Listeners) {
		if (Listener.Callback) {
			Listener.Callback(Type, Data);
		}
	}
}

void FRoom::EmitPlayers()
{
	const auto Listeners = PlayersListeners;
	const std::vector<FPlayer> Copy = PlayerList;
	for (const auto& Listener : Listeners) {
		if (Listener.Callback) {
			Listener.Callback(Copy);
		}
	}
}

void FRoom::EmitSimple(const std::vector<FListener<FEventListener>>& Listeners)
{
	const auto Copy = Listeners;
	for (const auto& Listener : Copy) {
		if (Listener.Callback) {
			Listener.Callback();
		}
	}
}

void FRoom::EmitClosed(const std::string& Reason, const std::string& Detail)
{
	const auto Listeners = ClosedListeners;
	for (const auto& Listener : Listeners) {
		if (Listener.Callback) {
			Listener.Callback(Reason, Detail);
		}
	}
}

// ---- sending and leaving ----

bool FRoom::Send(const std::string& Type, const Value& Data, std::string* Error)
{
	if (Type.empty()) {
		if (Error) {
			*Error = "Send: the message type must be a non-empty string, for example Send(\"move\", data).";
		}
		return false;
	}
	if (bClosed || bReconnecting || !Current) {
		return true; // like the browser client: nothing is sent while the connection is down
	}
	Value Payload = Value::MakeArray();
	Payload.Push(Type);
	Payload.Push(Data);
	const std::vector<uint8_t> Bytes = Frames::RoomData("m", &Payload);
	if (Bytes.size() > MessageMaxBytes) {
		if (Error) {
			*Error = "Send: the \"" + Type + "\" message is " + std::to_string(Bytes.size()) + " bytes; the limit is " + std::to_string(MessageMaxBytes) + ", and the host drops bigger ones.";
		}
		return false;
	}
	SendRaw(Bytes);
	return true;
}

void FRoom::SendRaw(const std::vector<uint8_t>& Bytes)
{
	if (Current && Current->Socket && !Current->bDead) {
		Current->Socket->Send(Bytes);
	}
}

void FRoom::Leave()
{
	if (bClosed) {
		return;
	}
	if (bReconnecting || !Current) {
		Close("left"); // nothing to tell the server over; it will time the seat out
		return;
	}
	SendRaw(Frames::Leave()); // the server answers by closing with 4000 -> 'left'
}

// ---- connecting ----

void FRoom::Enter(const Value& Reservation, FEnterDone Done)
{
	KeepAlive = shared_from_this();
	EnterDone = std::move(Done);
	std::weak_ptr<FRoom> Weak = shared_from_this();
	ConnectLink(Reservation, std::string(), [Weak](bool bJoined, const std::string& Problem) {
		std::shared_ptr<FRoom> Self = Weak.lock();
		if (!Self) {
			return;
		}
		if (!bJoined) {
			Self->bClosed = true;
			FError Error;
			Error.Message = "Could not connect to the room at " + Self->HostUrl + ". " + Problem;
			Self->FinishEnter(Error);
			return;
		}
		Self->WaitForHello();
	});
}

void FRoom::EnterWithToken(const std::string& Token, std::function<void(const FError& Error, bool bRoomGone)> Done)
{
	KeepAlive = shared_from_this();
	EnterDone = [Done](const FError& Error) { Done(Error, false); };
	std::weak_ptr<FRoom> Weak = shared_from_this();
	RequestSeat(Token, [Weak, Done, Token](bool bOk, const Value& Reservation, bool bRoomGone) {
		std::shared_ptr<FRoom> Self = Weak.lock();
		if (!Self) {
			return;
		}
		if (!bOk) {
			Self->bClosed = true;
			Self->EnterDone = nullptr;
			std::shared_ptr<FRoom> Keep = std::move(Self->KeepAlive);
			FError Error;
			Error.Message = bRoomGone ? "That room no longer exists." : "Could not get back into the room.";
			Done(Error, bRoomGone);
			return;
		}
		const size_t Colon = Token.find(':');
		const std::string TokenPart = Colon == std::string::npos ? Token : Token.substr(Colon + 1);
		Self->ConnectLink(Reservation, TokenPart, [Weak](bool bJoined, const std::string& Problem) {
			std::shared_ptr<FRoom> Inner = Weak.lock();
			if (!Inner) {
				return;
			}
			if (!bJoined) {
				Inner->bClosed = true;
				FError Error;
				Error.Message = "Could not connect to the room at " + Inner->HostUrl + ". " + Problem;
				Inner->FinishEnter(Error);
				return;
			}
			Inner->WaitForHello();
		});
	});
}

void FRoom::WaitForHello()
{
	if (bReady) {
		return;
	}
	std::weak_ptr<FRoom> Weak = shared_from_this();
	HelloTimer = Context->Platform.Scheduler->After(Reconnect::HelloTimeoutSeconds, [Weak]() {
		std::shared_ptr<FRoom> Self = Weak.lock();
		if (!Self) {
			return;
		}
		Self->HelloTimer = 0;
		if (Self->bReady || !Self->EnterDone) {
			return;
		}
		Self->DropLink(Self->Current, true);
		Self->bClosed = true;
		FError Error;
		Error.Message = "Connected to the room, but it did not answer. Try joining again.";
		Self->FinishEnter(Error);
	});
}

void FRoom::FinishEnter(const FError& Error)
{
	CancelTimer(HelloTimer);
	FEnterDone Done = std::move(EnterDone);
	EnterDone = nullptr;
	std::shared_ptr<FRoom> Keep = std::move(KeepAlive);
	KeepAlive = nullptr;
	if (Done) {
		Done(Error);
	}
}

void FRoom::ConnectLink(const Value& Reservation, const std::string& ReconnectTokenPart, FLinkJoined Joined)
{
	DropLink(Pending, false);
	std::shared_ptr<FLink> Link = std::make_shared<FLink>();
	Link->RoomId = Reservation.Get("room").Get("roomId").AsString();
	Link->Joined = std::move(Joined);
	if (Link->RoomId.empty() || Reservation.Get("sessionId").AsString().empty()) {
		FLinkJoined Callback = std::move(Link->Joined);
		Callback(false, "The seat reservation from the server is incomplete.");
		return;
	}
	Pending = Link;

	std::weak_ptr<FRoom> Weak = shared_from_this();
	std::weak_ptr<FLink> WeakLink = Link;
	FWebSocketEvents Events;
	Events.OnOpen = []() {};
	Events.OnMessage = [Weak, WeakLink](const std::vector<uint8_t>& Bytes) {
		std::shared_ptr<FRoom> Self = Weak.lock();
		std::shared_ptr<FLink> Strong = WeakLink.lock();
		if (Self && Strong) {
			Self->HandleFrame(Strong, Bytes);
		}
	};
	Events.OnClosed = [Weak, WeakLink](int Code, const std::string& Reason) {
		std::shared_ptr<FRoom> Self = Weak.lock();
		std::shared_ptr<FLink> Strong = WeakLink.lock();
		if (Self && Strong) {
			Self->HandleLinkClosed(Strong, Code, Reason);
		}
	};

	const std::string SocketUrl = Url::RoomSocket(HostUrl, Reservation, ReconnectTokenPart);
	Link->Socket = Context->Platform.Sockets->Create(SocketUrl, std::move(Events));
	Link->ConnectTimer = Context->Platform.Scheduler->After(Reconnect::ConnectTimeoutSeconds, [Weak, WeakLink]() {
		std::shared_ptr<FRoom> Self = Weak.lock();
		std::shared_ptr<FLink> Strong = WeakLink.lock();
		if (!Self || !Strong) {
			return;
		}
		Strong->ConnectTimer = 0;
		if (!Strong->bJoined && !Strong->bDead) {
			Self->HandleLinkClosed(Strong, 1006, "timed out connecting");
		}
	});
	if (!Link->Socket) {
		HandleLinkClosed(Link, 1006, "the socket could not be created");
		return;
	}
	Link->Socket->Connect();
}

void FRoom::DropLink(std::shared_ptr<FLink>& Link, bool bSayLeaving)
{
	if (!Link) {
		return;
	}
	std::shared_ptr<FLink> Dropped = std::move(Link);
	Link = nullptr;
	if (Dropped->ConnectTimer && Context && Context->Platform.Scheduler) {
		Context->Platform.Scheduler->Cancel(Dropped->ConnectTimer);
		Dropped->ConnectTimer = 0;
	}
	if (Dropped->bDead) {
		return;
	}
	Dropped->bDead = true;
	Dropped->Joined = nullptr;
	if (Dropped->Socket) {
		if (bSayLeaving && Dropped->bJoined) {
			Dropped->Socket->Send(Frames::Leave());
		}
		Dropped->Socket->Close(1000, "");
	}
}

void FRoom::HandleFrame(const std::shared_ptr<FLink>& Link, const std::vector<uint8_t>& Bytes)
{
	if (Link->bDead) {
		return;
	}
	FFrame Frame;
	std::string Problem;
	if (!Frames::Decode(Bytes, Frame, &Problem)) {
		Context->Log("GameFuse Multiplayer: ignored a frame the client could not read (" + Problem + ").");
		return;
	}

	if (Frame.Code == Protocol::JoinRoom) {
		if (Link->bJoined) {
			return;
		}
		Link->bJoined = true;
		if (Link->ConnectTimer) {
			Context->Platform.Scheduler->Cancel(Link->ConnectTimer);
			Link->ConnectTimer = 0;
		}
		Link->Token = Link->RoomId + ":" + Frame.ReconnectionToken;
		SavedToken = Link->Token;
		if (Pending == Link) {
			Pending = nullptr;
		}
		Current = Link;
		Link->Socket->Send(Frames::JoinAck()); // acknowledge, or the server sends nothing more
		FLinkJoined Joined = std::move(Link->Joined);
		Link->Joined = nullptr;
		if (Joined) {
			Joined(true, std::string());
		}
		return;
	}

	if (Link != Current) {
		return;
	}
	switch (Frame.Code) {
		case Protocol::RoomData:
			if (!Frame.bTypeIsNumber) {
				HandleRoomData(Frame.Type, Frame.Payload);
			}
			break;
		case Protocol::LeaveRoom:
			SendRaw(Frames::Leave()); // the server asks us to leave: confirm, it then closes
			break;
		case Protocol::RoomError:
			Context->Log("GameFuse Multiplayer: the room reported error " + std::to_string(Frame.ErrorCode) + ": " + Frame.ErrorMessage);
			break;
		default:
			break; // state frames: gf rooms keep no shared state
	}
}

void FRoom::HandleRoomData(const std::string& Type, const Value& Data)
{
	if (Type == "hello") {
		MePlayer = RoomDetail::ReadPlayer(Data.Get("me"));
		MePlayer.bConnected = true;
		RoomCode = Data.Get("code").AsString();
		RoomReconnectSeconds = static_cast<int>(Data.Get("reconnectSeconds").AsInt());
		SaveSession(); // the token changes on every (re)connect
		const bool bFirst = !bReady;
		bReady = true;
		if (bFirst) {
			FinishEnter(FError());
		}
		if (bReconnecting) {
			bReconnecting = false;
			CancelTimer(RetryTimer);
			EmitSimple(ReconnectedListeners);
		}
	} else if (Type == "players") {
		PlayerList.clear();
		for (const Value& Item : Data.Items()) {
			PlayerList.push_back(RoomDetail::ReadPlayer(Item));
		}
		bHasPlayers = true;
		EmitPlayers();
	} else if (Type == "m") {
		EmitMessage(Data.At(0).AsString(), Data.At(1));
	} else if (Type == "bye") {
		CloseDetail = RoomDetail::DetailText(Data.Get("detail"));
		// The server says why just before it closes the socket. A proxy in front of it (on
		// gamefuse.co) drops the close code, so this is the only place the reason arrives.
		const Value& ByeValue = Data.Get("reason");
		const std::string Said = ByeValue.IsString() ? ByeValue.AsString() : std::string();
		if (Said == "ended" || Said == "kicked" || Said == "error" || Said == "no_match") {
			ByeReason = Said;
		}
	}
}

void FRoom::HandleLinkClosed(const std::shared_ptr<FLink>& Link, int Code, const std::string& Reason)
{
	if (Link->bDead) {
		return;
	}
	Link->bDead = true;
	if (Link->ConnectTimer) {
		Context->Platform.Scheduler->Cancel(Link->ConnectTimer);
		Link->ConnectTimer = 0;
	}
	if (!Link->bJoined) {
		if (Pending == Link) {
			Pending = nullptr;
		}
		FLinkJoined Joined = std::move(Link->Joined);
		Link->Joined = nullptr;
		if (Joined) {
			Joined(false, "The connection closed (" + std::to_string(Code) + (Reason.empty() ? std::string() : ": " + Reason) + ").");
		}
		return;
	}
	if (Link == Current) {
		Current = nullptr;
		SocketClosed(Code);
	}
}

void FRoom::SocketClosed(int Code)
{
	if (bClosed) {
		return;
	}
	const std::string Reason = RoomDetail::ReasonForCloseCode(Code);
	if (!Reason.empty()) {
		Close(Reason);
		return;
	}
	// The server said goodbye first, so this close is final even though its code got lost on the way.
	if (!ByeReason.empty()) {
		Close(ByeReason);
		return;
	}
	// Anything else is a connection that dropped.
	if (bReconnecting) {
		ScheduleNextTry(); // dropped again before the room said hello
		return;
	}
	if (!bReady || !Context->bAutoReconnect || RoomReconnectSeconds <= 0) {
		Close("lost");
		return;
	}
	StartReconnecting();
}

void FRoom::StartReconnecting()
{
	bReconnecting = true;
	GiveUpAt = Context->Platform.Scheduler->Now() + RoomReconnectSeconds + Reconnect::ServerNoticeSeconds;
	Attempt = 0;
	EmitSimple(ReconnectingListeners);
	if (!bClosed) {
		ScheduleNextTry();
	}
}

void FRoom::ScheduleNextTry()
{
	if (bClosed || !bReconnecting) {
		return;
	}
	const double Wait = Reconnect::DelayFor(Attempt);
	if (Context->Platform.Scheduler->Now() + Wait > GiveUpAt) {
		Close("lost");
		return;
	}
	std::weak_ptr<FRoom> Weak = shared_from_this();
	RetryTimer = Context->Platform.Scheduler->After(Wait, [Weak]() {
		if (std::shared_ptr<FRoom> Self = Weak.lock()) {
			Self->RetryTimer = 0;
			Self->TryReconnect();
		}
	});
}

void FRoom::TryReconnect()
{
	if (bClosed || !bReconnecting) {
		return;
	}
	++Attempt;
	const std::string Token = SavedToken;
	std::weak_ptr<FRoom> Weak = shared_from_this();
	RequestSeat(Token, [Weak, Token](bool bOk, const Value& Reservation, bool bRoomGone) {
		std::shared_ptr<FRoom> Self = Weak.lock();
		if (!Self || Self->bClosed || !Self->bReconnecting) {
			return;
		}
		if (!bOk) {
			if (bRoomGone) {
				Self->Close("lost");
			} else {
				Self->ScheduleNextTry(); // still offline, or the server has not noticed the drop yet
			}
			return;
		}
		const size_t Colon = Token.find(':');
		const std::string TokenPart = Colon == std::string::npos ? Token : Token.substr(Colon + 1);
		Self->ConnectLink(Reservation, TokenPart, [Weak](bool bJoined, const std::string& /*Problem*/) {
			std::shared_ptr<FRoom> Inner = Weak.lock();
			if (!Inner || Inner->bClosed) {
				return;
			}
			if (!bJoined) {
				Inner->ScheduleNextTry();
			}
			// Joined: 'reconnected' is emitted when the room's hello arrives.
		});
	});
}

void FRoom::RequestSeat(const std::string& Token, std::function<void(bool bOk, const Value& Reservation, bool bRoomGone)> Done)
{
	const size_t Colon = Token.find(':');
	if (Colon == std::string::npos) {
		Done(false, Value(), true);
		return;
	}
	const std::string RoomId = Token.substr(0, Colon);
	Value Body = Value::MakeObject();
	Body.Set("reconnectionToken", Token.substr(Colon + 1));
	const FHeaders Headers{{"Accept", "application/json"}, {"Content-Type", "application/json"}};
	const std::string Address = Url::ToHttp(HostUrl);
	std::weak_ptr<FRoom> Weak = shared_from_this();
	ReconnectCall = Context->Platform.Http->Post(Address + "/matchmake/reconnect/" + RoomId, Headers, Json::Write(Body), [Weak, Done](const FHttpResponse& Response) {
		std::shared_ptr<FRoom> Self = Weak.lock();
		if (!Self) {
			return;
		}
		Self->ReconnectCall = nullptr;
		if (!Response.bConnected) {
			Done(false, Value(), false);
			return;
		}
		Value Answer;
		Json::Parse(Response.Body, Answer);
		if (Response.Status < 200 || Response.Status >= 300 || Answer.Find("error") || !Answer.IsObject()) {
			Done(false, Value(), Answer.Get("code").AsInt() == CloseCode::RoomGone);
			return;
		}
		Done(true, Answer, false);
	});
}

void FRoom::Close(const std::string& Reason)
{
	if (bClosed) {
		return;
	}
	bClosed = true;
	bReconnecting = false;
	CancelTimer(RetryTimer);
	if (ReconnectCall) {
		ReconnectCall->Cancel();
		ReconnectCall = nullptr;
	}
	DropLink(Pending, false);
	ClearSession();
	if (EnterDone) {
		// Closed before the room said hello: the join fails instead.
		FError Error;
		Error.Message = "Connected to the room, but it closed (" + Reason + ") before answering. Try joining again.";
		FinishEnter(Error);
		return;
	}
	EmitClosed(Reason, CloseDetail);
}

void FRoom::SaveSession()
{
	if (!Current) {
		return;
	}
	SavedToken = Current->Token;
	if (Context->Platform.SessionStorage && !Context->SessionKey.empty()) {
		Value Saved = Value::MakeObject();
		Saved.Set("hostUrl", HostUrl);
		Saved.Set("token", SavedToken);
		Context->Platform.SessionStorage->Set(Context->SessionKey, Json::Write(Saved));
	}
}

void FRoom::ClearSession()
{
	if (Context->Platform.SessionStorage && !Context->SessionKey.empty()) {
		Context->Platform.SessionStorage->Remove(Context->SessionKey);
	}
}

void FRoom::CancelTimer(uint64_t& TimerId)
{
	if (TimerId && Context && Context->Platform.Scheduler) {
		Context->Platform.Scheduler->Cancel(TimerId);
	}
	TimerId = 0;
}

} // namespace GameFuseMP
