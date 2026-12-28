/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "GFP2PDirectLink.h"

#include <random>

#include "GFMPJson.h"

namespace GameFuseMP {

namespace P2PDirectDetail {

const char* const CouldNotConnect = "Could not connect to the host. Some networks block direct connections.";
const size_t WaitingFramesMax = 200;
const size_t SignalsPerSync = 10;

/** A new id for an offer: the host's answer carries it back. */
std::string NewOfferId()
{
	static std::mt19937_64 Engine{std::random_device{}()};
	static const char* const Digits = "0123456789abcdef";
	uint64_t Bits = Engine();
	std::string Id;
	for (int Index = 0; Index < 16; ++Index) {
		Id.push_back(Digits[Bits & 15u]);
		Bits >>= 4;
	}
	return Id;
}

/** Why a call to GameFuse did not go through, in words. */
std::string CallError(const FHttpResponse& Response)
{
	if (!Response.bConnected) {
		return "Could not reach GameFuse. Check your connection.";
	}
	Value Answer;
	Json::Parse(Response.Body, Answer);
	const std::string& Said = Answer.Get("error").AsString();
	return Said.empty() ? "GameFuse refused the call (" + std::to_string(Response.Status) + ")." : Said;
}

bool TooLong(const std::string& Text, std::string* Error)
{
	if (Text.size() <= P2P::FrameMaxBytes) {
		return false;
	}
	if (Error) {
		*Error = "The message is " + std::to_string(Text.size()) + " bytes as JSON with its type; the limit for one message is " + std::to_string(P2P::FrameMaxBytes) + " (64 KB). Send less, or split it up.";
	}
	return true;
}

FP2PPlayer ReadPlayer(const Value& Data, const char* ConnectedKey)
{
	FP2PPlayer Player;
	Player.Id = Data.Get("id").AsInt();
	Player.Name = Data.Get("name").AsString();
	Player.Seat = static_cast<int>(Data.Get("seat").AsInt());
	Player.bConnected = Data.Get(ConnectedKey).AsBool();
	const Value& Options = Data.Get("options");
	Player.Options = Options.IsObject() ? Options : Value::MakeObject();
	return Player;
}

Value WritePlayers(const std::vector<FP2PPlayer>& Players)
{
	Value List = Value::MakeArray();
	for (const FP2PPlayer& Player : Players) {
		Value Item = Value::MakeObject();
		Item.Set("id", Player.Id);
		Item.Set("name", Player.Name);
		Item.Set("seat", Player.Seat);
		Item.Set("connected", Player.bConnected);
		Item.Set("options", Player.Options);
		List.Push(std::move(Item));
	}
	return List;
}

} // namespace P2PDirectDetail

std::vector<FP2PIceServer> ReadIceServers(const Value& List)
{
	std::vector<FP2PIceServer> Servers;
	for (const Value& Item : List.Items()) {
		FP2PIceServer Server;
		const Value& Urls = Item.Get("urls");
		if (Urls.IsString()) {
			Server.Urls.push_back(Urls.AsString());
		}
		for (const Value& Url : Urls.Items()) {
			if (Url.IsString()) {
				Server.Urls.push_back(Url.AsString());
			}
		}
		Server.Username = Item.Get("username").AsString();
		Server.Credential = Item.Get("credential").AsString();
		if (!Server.Urls.empty()) {
			Servers.push_back(std::move(Server));
		}
	}
	return Servers;
}

Value ReadP2PRound(const Value& Round)
{
	if (!Round.IsObject()) {
		return Value();
	}
	Value Result = Value::MakeObject();
	Result.Set("multiplayerGameRoundId", Round.Get("multiplayer_game_round_id"));
	const Value& Ids = Round.Get("game_round_ids");
	Result.Set("gameRoundIds", Ids.IsObject() ? Ids : Value::MakeObject());
	return Result;
}

FP2PDirectLink::FP2PDirectLink(FPlatform InPlatform, FP2PDirectConfig InConfig, const Value& Room) :
	Platform(std::move(InPlatform)), Config(std::move(InConfig))
{
	RoomId = Room.Get("id").AsInt();
	RoomCode = Room.Get("code").AsString();
	bQueue = Room.Get("queue").IsString();
	RoomStatus = Room.Get("status").AsString();
	RoomEpoch = Room.Get("epoch").AsInt();
	HostId = Room.Get("host_id").AsInt();
	RoomPlayers = Room.Get("players").IsArray() ? Room.Get("players") : Value::MakeArray();
	RoundRaw = Room.Get("round").IsObject() ? Room.Get("round") : Value();
	RoundInfo = ReadP2PRound(RoundRaw);
	bMatched = RoomPlayers.Size() >= 2;

	const Value& Me = Room.Get("me");
	MePlayer.Id = Me.Get("id").AsInt();
	MePlayer.Name = Me.Get("name").AsString();
	MePlayer.Seat = static_cast<int>(Me.Get("seat").AsInt());
	for (const Value& Item : RoomPlayers.Items()) {
		if (Item.Get("id").AsInt() == MePlayer.Id && Item.Get("options").IsObject()) {
			MePlayer.Options = Item.Get("options");
		}
	}
	bHost = HostId == MePlayer.Id;
}

FP2PDirectLink::~FP2PDirectLink()
{
	if (!bClosed) {
		// Dropped without Leave(): leave on purpose rather than hold the seat.
		bClosed = true;
		if (bStarted && Platform.Http) {
			Post("leave", Value::MakeObject(), nullptr);
		}
	}
	CancelTimer(SyncTimer);
	CancelTimer(OfferTimer);
	CancelTimer(LostTimer);
	CancelTimer(NoMatchTimer);
	CancelTimer(ResendTimer);
	CancelTimer(EndTimer);
	StopConnectWatches();
	if (SyncCall) {
		SyncCall->Cancel();
	}
	DropHostSlot();
	DropAllClients();
}

void FP2PDirectLink::Log(const std::string& Line) const
{
	if (Platform.Log) {
		Platform.Log("GameFuse P2P: " + Line);
	}
}

std::string FP2PDirectLink::RoomUrl(const char* Action) const
{
	return Config.ApiUrl + "/api/v3/p2p/rooms/" + std::to_string(RoomId) + "/" + Action;
}

void FP2PDirectLink::Post(const char* Action, const Value& Body, FHttpDone Done)
{
	const FHeaders Headers{{"Content-Type", "application/json"}, {"Accept", "application/json"}, {"authentication-token", Config.AuthToken}};
	if (!Done) {
		Done = [](const FHttpResponse&) {};
	}
	std::shared_ptr<IHttpCall> Call = Platform.Http->Post(RoomUrl(Action), Headers, Json::Write(Body), std::move(Done));
	if (std::string(Action) == "sync") {
		SyncCall = Call;
	}
}

void FP2PDirectLink::CancelTimer(uint64_t& TimerId)
{
	if (TimerId && Platform.Scheduler) {
		Platform.Scheduler->Cancel(TimerId);
	}
	TimerId = 0;
}

// ---- starting ----

void FP2PDirectLink::Start(FP2PLinkEvents InEvents)
{
	Events = std::move(InEvents);
	bStarted = true;
	std::shared_ptr<FP2PDirectLink> Self = shared_from_this();
	std::weak_ptr<FP2PDirectLink> Weak = Self;

	if (Events.OnHost) {
		Events.OnHost(HostId);
	}
	ReportPlayers();
	if (!RoundInfo.IsNull() && Events.OnRound) {
		Events.OnRound(RoundInfo);
	}
	if (bClosed) {
		return;
	}
	if (bQueue && !bMatched && Config.NoMatchSeconds > 0) {
		NoMatchTimer = Platform.Scheduler->After(Config.NoMatchSeconds, [Weak]() {
			std::shared_ptr<FP2PDirectLink> Inner = Weak.lock();
			if (!Inner) {
				return;
			}
			Inner->NoMatchTimer = 0;
			if (Inner->IsWaitingInQueue()) {
				Inner->Post("leave", Value::MakeObject(), nullptr);
				Inner->Close("no_match", "Nobody else joined the queue in time.");
			}
		});
	}
	if (!bHost) {
		StartOffer();
	}
	WatchConnects();
	if (!bClosed) {
		ScheduleSync();
	}
}

// ---- the room ----

bool FP2PDirectLink::IsInRoom(int64_t PlayerId) const
{
	for (const Value& Item : RoomPlayers.Items()) {
		if (Item.Get("id").AsInt() == PlayerId) {
			return true;
		}
	}
	return false;
}

std::vector<FP2PPlayer> FP2PDirectLink::BuildPlayers() const
{
	std::vector<FP2PPlayer> Players;
	for (const Value& Item : RoomPlayers.Items()) {
		FP2PPlayer Player = P2PDirectDetail::ReadPlayer(Item, "present");
		if (bHost) {
			const auto Found = Clients.find(Player.Id);
			Player.bConnected = Player.Id == MePlayer.Id || (Found != Clients.end() && Found->second->bOpen);
		}
		Players.push_back(std::move(Player));
	}
	return Players;
}

void FP2PDirectLink::ReportPlayers()
{
	if (bClosed || (!bHost && bHavePlayersFrame)) {
		return; // a client follows the host's list once it has one
	}
	const std::vector<FP2PPlayer> Players = BuildPlayers();
	const Value List = P2PDirectDetail::WritePlayers(Players);
	const std::string Text = Json::Write(List);
	if (Text == LastPlayersJson) {
		return;
	}
	LastPlayersJson = Text;
	if (bHost) {
		BroadcastFrame(Value::MakeArray({"p", List}), 0, nullptr);
	}
	if (Events.OnPlayers) {
		Events.OnPlayers(Players);
	}
}

void FP2PDirectLink::ApplyRoom(const Value& Room)
{
	if (bClosed || !Room.IsObject()) {
		return;
	}
	std::shared_ptr<FP2PDirectLink> Self = shared_from_this();
	RoomStatus = Room.Get("status").AsString();
	if (RoomStatus == "closed") {
		Close(Room.Get("close_reason").AsString() == "ended" ? "ended" : "lost", std::string());
		return;
	}
	if (Room.Get("players").IsArray()) {
		RoomPlayers = Room.Get("players");
	}
	if (RoomPlayers.Size() >= 2 && !bMatched) {
		bMatched = true;
		CancelTimer(NoMatchTimer);
	}
	const int64_t NewEpoch = Room.Get("epoch").AsInt();
	const int64_t NewHostId = Room.Get("host_id").AsInt();
	if (NewHostId != 0 && (NewEpoch != RoomEpoch || NewHostId != HostId)) {
		HostChanged(NewHostId, NewEpoch);
		if (bClosed) {
			return;
		}
	}
	if (bHost) {
		// A player who is no longer in the room (left, kicked, timed out) has no connection to keep.
		std::vector<int64_t> Gone;
		for (const auto& Pair : Clients) {
			if (!IsInRoom(Pair.first) && !Pair.second->CloseTimer) {
				Gone.push_back(Pair.first);
			}
		}
		for (const int64_t PlayerId : Gone) {
			DropClient(PlayerId);
		}
	}
	ReportPlayers();
	WatchConnects();
	if (!bClosed && Room.Find("round")) {
		SetRound(Room.Get("round"));
	}
}

void FP2PDirectLink::SetRound(const Value& Raw)
{
	const Value Clean = Raw.IsObject() ? Raw : Value();
	if (Clean == RoundRaw) {
		return;
	}
	RoundRaw = Clean;
	RoundInfo = ReadP2PRound(RoundRaw);
	if (bHost) {
		// Connected clients do not sync, so this frame is how they learn their game round.
		BroadcastFrame(Value::MakeArray({"round", RoundRaw}), 0, nullptr);
	}
	if (!bClosed && Events.OnRound) {
		Events.OnRound(RoundInfo);
	}
}

void FP2PDirectLink::HostChanged(int64_t NewHostId, int64_t NewEpoch)
{
	const bool bWasHost = bHost;
	RoomEpoch = NewEpoch;
	HostId = NewHostId;
	bHost = NewHostId == MePlayer.Id;
	OutSignals = Value::MakeArray(); // they were for the old host
	SentSignals = Value::MakeArray();
	bConnectedAcked = false;
	LastPlayersJson.clear();
	Log("the host is now player " + std::to_string(NewHostId) + (bHost ? " (this player)" : ""));

	if (bHost) {
		// This player takes over: the others will offer to it.
		DropHostSlot();
		CancelTimer(OfferTimer);
		Waiting.clear();
		bHavePlayersFrame = false;
		if (Events.OnHost) {
			Events.OnHost(HostId);
		}
		EndLost();
		return;
	}
	if (bWasHost) {
		DropAllClients();
	}
	DropHostSlot();
	bHavePlayersFrame = false;
	BeginLost();
	if (!bClosed && Events.OnHost) {
		Events.OnHost(HostId);
	}
	if (!bClosed) {
		Tries = 0;
		StartOffer();
	}
}

// ---- sync ----

Value FP2PDirectLink::ConnectedList() const
{
	Value List = Value::MakeArray();
	for (const auto& Pair : Clients) {
		if (Pair.second->bOpen) {
			List.Push(Pair.first);
		}
	}
	return List;
}

// Contract, "When to call sync". A client: only while it has no open connection to the host.
// The host: while the room is open, or a player of the room is not connected, or GameFuse has
// not yet been told who is connected. Otherwise nobody calls GameFuse.
bool FP2PDirectLink::NeedsSync() const
{
	if (bClosed) {
		return false;
	}
	if (!bHost) {
		return !bHostOpen;
	}
	if (RoomStatus != "locked" || OutSignals.Size() > 0) {
		return true;
	}
	for (const Value& Item : RoomPlayers.Items()) {
		const int64_t PlayerId = Item.Get("id").AsInt();
		const auto Found = Clients.find(PlayerId);
		if (PlayerId != MePlayer.Id && (Found == Clients.end() || !Found->second->bOpen)) {
			return true; // it is about to offer: its offer comes in a sync
		}
	}
	return !bConnectedAcked || Json::Write(ConnectedList()) != AckedConnected;
}

double FP2PDirectLink::SyncEvery() const
{
	if (!bHost) {
		return Config.FastSeconds;
	}
	// Fast while a player GameFuse counts as there has no open connection; otherwise the slower pace of an open room.
	for (const Value& Item : RoomPlayers.Items()) {
		const int64_t PlayerId = Item.Get("id").AsInt();
		const auto Found = Clients.find(PlayerId);
		if (PlayerId != MePlayer.Id && Item.Get("present").AsBool() && (Found == Clients.end() || !Found->second->bOpen)) {
			return Config.FastSeconds;
		}
	}
	return Config.OpenSeconds;
}

void FP2PDirectLink::ScheduleSync()
{
	if (bClosed || SyncCall) {
		return;
	}
	CancelTimer(SyncTimer);
	if (!NeedsSync()) {
		return; // everyone is connected: nothing to ask GameFuse until a connection drops
	}
	std::weak_ptr<FP2PDirectLink> Weak = shared_from_this();
	SyncTimer = Platform.Scheduler->After(SyncEvery(), [Weak]() {
		if (std::shared_ptr<FP2PDirectLink> Self = Weak.lock()) {
			Self->SyncTimer = 0;
			if (Self->NeedsSync()) {
				Self->SyncNow();
			}
		}
	});
}

void FP2PDirectLink::QueueSignal(int64_t To, Value Data)
{
	Value Signal = Value::MakeObject();
	Signal.Set("to", To);
	Signal.Set("data", std::move(Data));
	OutSignals.Push(std::move(Signal));
}

void FP2PDirectLink::SyncNow()
{
	if (bClosed) {
		return;
	}
	if (SyncCall) {
		bSyncAgain = true;
		return;
	}
	if (!bHost && bHostOpen) {
		return; // a connected client never syncs
	}
	CancelTimer(SyncTimer);
	Value Body = Value::MakeObject();
	SentSignals = Value::MakeArray();
	if (OutSignals.Size() > 0) {
		Value Later = Value::MakeArray();
		for (size_t Index = 0; Index < OutSignals.Size(); ++Index) {
			(Index < P2PDirectDetail::SignalsPerSync ? SentSignals : Later).Push(OutSignals.At(Index));
		}
		OutSignals = std::move(Later);
		Body.Set("signals", SentSignals);
	}
	if (bHost) {
		Value Connected = ConnectedList();
		SentConnected = Json::Write(Connected);
		Body.Set("connected", std::move(Connected));
	}
	if (bLost && !bHost && LostEpoch == RoomEpoch) {
		// Only about the host this player really lost: after a host change the report is not
		// repeated for the new host, or two players would take the host from each other in turn.
		Body.Set("host_lost", true);
		Body.Set("epoch", LostEpoch);
	}
	std::weak_ptr<FP2PDirectLink> Weak = shared_from_this();
	Post("sync", Body, [Weak](const FHttpResponse& Response) {
		if (std::shared_ptr<FP2PDirectLink> Self = Weak.lock()) {
			Self->SyncCall = nullptr;
			Self->HandleSyncAnswer(Response);
		}
	});
}

void FP2PDirectLink::HandleSyncAnswer(const FHttpResponse& Response)
{
	if (bClosed) {
		return;
	}
	const double Now = Platform.Scheduler->Now();
	if (!Response.bConnected || Response.Status >= 500 || Response.Status == 429) {
		// The signals of that call did not arrive: they go out again, before any newer ones.
		if (SentSignals.Size() > 0) {
			Value Again = std::move(SentSignals);
			for (const Value& Signal : OutSignals.Items()) {
				Again.Push(Signal);
			}
			OutSignals = std::move(Again);
		}
		SentSignals = Value::MakeArray();
		if (FailingSince < 0) {
			FailingSince = Now;
		}
		// A host that still has players connected keeps its match: the players do not need GameFuse to play.
		const bool bPlaying = bHost && ConnectedList().Size() > 0;
		if (!bPlaying && Now - FailingSince > Config.LostSeconds) {
			Close("lost", "Could not reach GameFuse for " + std::to_string(static_cast<int>(Config.LostSeconds)) + " seconds. Check your connection.");
			return;
		}
		bSyncAgain = false;
		ScheduleSync();
		return;
	}
	FailingSince = -1;
	SentSignals = Value::MakeArray();
	Value Answer;
	Json::Parse(Response.Body, Answer);
	if (Response.Status == 404) {
		// No longer in the room. The room (when it still exists) says whether it ended.
		// ('kicked' is only ever said by the host's bye frame, never guessed from here.)
		const Value& Room = Answer.Get("room");
		if (Room.Get("status").AsString() == "closed" && Room.Get("close_reason").AsString() == "ended") {
			Close("ended", std::string());
		} else if (ByeReason == "kicked") {
			Close("kicked", std::string());
		} else {
			Close("lost", "This player is no longer in the room.");
		}
		return;
	}
	if (Response.Status < 200 || Response.Status >= 300) {
		// Refused for good (the game was switched off, the token is no longer good): trying again cannot help.
		const std::string& Said = Answer.Get("error").AsString();
		Log("sync was refused (" + std::to_string(Response.Status) + "): " + Said);
		Close("lost", Said.empty() ? "GameFuse refused this player's calls (" + std::to_string(Response.Status) + ")." : Said);
		return;
	}
	std::shared_ptr<FP2PDirectLink> Self = shared_from_this();
	if (bHost) {
		AckedConnected = SentConnected;
		bConnectedAcked = true;
	}
	ApplyRoom(Answer.Get("room"));
	if (bClosed) {
		return;
	}
	for (const Value& Signal : Answer.Get("signals").Items()) {
		HandleSignal(Signal.Get("from").AsInt(), Signal.Get("data"));
		if (bClosed) {
			return;
		}
	}
	const bool bAgain = bSyncAgain || OutSignals.Size() > 0;
	bSyncAgain = false;
	if (bAgain && NeedsSync()) {
		SyncNow();
	} else {
		ScheduleSync();
	}
}

void FP2PDirectLink::HandleSignal(int64_t From, const Value& Data)
{
	if (!Data.IsObject() || Data.Get("epoch").AsInt() != RoomEpoch) {
		return; // from before a host change
	}
	const std::string& Kind = Data.Get("t").AsString();
	const std::string& Sdp = Data.Get("sdp").AsString();
	if (Kind == "offer" && bHost && From != MePlayer.Id && IsInRoom(From)) {
		AnswerOffer(From, Sdp, Data.Get("id"));
	} else if (Kind == "answer" && !bHost && From == HostId && HostSlot && HostSlot->Peer && !HostSlot->bAnswered) {
		const Value& AnswerId = Data.Get("id");
		if (!AnswerId.IsNull() && (!AnswerId.IsString() || AnswerId.AsString() != OfferId)) {
			return; // the answer to an older offer (one with no id, from an older SDK, is taken)
		}
		HostSlot->bAnswered = true;
		HostSlot->Peer->AcceptAnswer(Sdp);
	}
}

// ---- connections ----

void FP2PDirectLink::DropSlot(const std::shared_ptr<FPeerSlot>& Slot)
{
	if (!Slot) {
		return;
	}
	CancelTimer(Slot->DisconnectTimer);
	CancelTimer(Slot->CloseTimer);
	Slot->bOpen = false;
	if (Slot->Peer) {
		std::shared_ptr<IP2PPeer> Peer = std::move(Slot->Peer);
		Slot->Peer = nullptr;
		Peer->Close();
	}
}

void FP2PDirectLink::WatchDisconnect(const std::shared_ptr<FPeerSlot>& Slot, bool bDisconnected, std::function<void()> Lost)
{
	if (!bDisconnected) {
		CancelTimer(Slot->DisconnectTimer);
		return;
	}
	if (Slot->DisconnectTimer) {
		return;
	}
	std::weak_ptr<FPeerSlot> WeakSlot = Slot;
	Slot->DisconnectTimer = Platform.Scheduler->After(Config.DisconnectedSeconds, [WeakSlot, Lost]() {
		if (std::shared_ptr<FPeerSlot> Strong = WeakSlot.lock()) {
			Strong->DisconnectTimer = 0;
			Lost();
		}
	});
}

// client side

void FP2PDirectLink::DropHostSlot()
{
	std::shared_ptr<FPeerSlot> Slot = std::move(HostSlot);
	HostSlot = nullptr;
	bHostOpen = false;
	DropSlot(Slot);
}

void FP2PDirectLink::StartOffer()
{
	if (bClosed || bHost) {
		return;
	}
	CancelTimer(OfferTimer);
	DropHostSlot();
	if (Tries >= Config.OfferTries) {
		Close("lost", P2PDirectDetail::CouldNotConnect);
		return;
	}
	++Tries;

	std::shared_ptr<FPeerSlot> Slot = std::make_shared<FPeerSlot>();
	HostSlot = Slot;
	std::weak_ptr<FP2PDirectLink> Weak = shared_from_this();
	std::weak_ptr<FPeerSlot> WeakSlot = Slot;
	FP2PPeerEvents PeerEvents;
	PeerEvents.OnOpen = [Weak, WeakSlot]() {
		std::shared_ptr<FP2PDirectLink> Self = Weak.lock();
		std::shared_ptr<FPeerSlot> Strong = WeakSlot.lock();
		if (Self && Strong) {
			Self->HostChannelOpened(Strong);
		}
	};
	PeerEvents.OnMessage = [Weak, WeakSlot](const std::string& Text) {
		std::shared_ptr<FP2PDirectLink> Self = Weak.lock();
		std::shared_ptr<FPeerSlot> Strong = WeakSlot.lock();
		if (Self && Strong) {
			Self->HostChannelMessage(Strong, Text);
		}
	};
	PeerEvents.OnClosed = [Weak, WeakSlot]() {
		std::shared_ptr<FP2PDirectLink> Self = Weak.lock();
		std::shared_ptr<FPeerSlot> Strong = WeakSlot.lock();
		if (Self && Strong) {
			Self->HostChannelClosed(Strong);
		}
	};
	PeerEvents.OnDisconnected = [Weak, WeakSlot](bool bDisconnected) {
		std::shared_ptr<FP2PDirectLink> Self = Weak.lock();
		std::shared_ptr<FPeerSlot> Strong = WeakSlot.lock();
		if (Self && Strong && Strong == Self->HostSlot) {
			Self->WatchDisconnect(Strong, bDisconnected, [Weak, WeakSlot]() {
				std::shared_ptr<FP2PDirectLink> Inner = Weak.lock();
				std::shared_ptr<FPeerSlot> InnerSlot = WeakSlot.lock();
				if (Inner && InnerSlot) {
					Inner->HostChannelClosed(InnerSlot);
				}
			});
		}
	};
	Slot->Peer = Platform.Peers ? Platform.Peers->Create(Config.IceServers, std::move(PeerEvents)) : nullptr;
	if (!Slot->Peer) {
		Close("lost", "This player's game could not make a direct connection.");
		return;
	}
	Slot->Peer->CreateOffer([Weak, WeakSlot](const std::string& Sdp, const std::string& Error) {
		std::shared_ptr<FP2PDirectLink> Self = Weak.lock();
		std::shared_ptr<FPeerSlot> Strong = WeakSlot.lock();
		if (!Self || !Strong || Self->bClosed || Strong != Self->HostSlot) {
			return;
		}
		if (!Error.empty() || Sdp.empty()) {
			Self->Log("could not make an offer: " + Error);
			Self->HostChannelClosed(Strong);
			return;
		}
		Value Data = Value::MakeObject();
		Data.Set("t", "offer");
		Data.Set("sdp", Sdp);
		Data.Set("epoch", Self->RoomEpoch);
		Self->OfferId = P2PDirectDetail::NewOfferId();
		Data.Set("id", Self->OfferId);
		Self->OutSignals = Value::MakeArray(); // an older offer still waiting is of no use now
		Self->SentSignals = Value::MakeArray();
		Self->QueueSignal(Self->HostId, std::move(Data));
		Self->SyncNow();
	});
	OfferTimer = Platform.Scheduler->After(Config.OfferSeconds, [Weak]() {
		std::shared_ptr<FP2PDirectLink> Self = Weak.lock();
		if (!Self) {
			return;
		}
		Self->OfferTimer = 0;
		if (!Self->bHostOpen) {
			if (Self->bLost) {
				Self->LostEpoch = Self->RoomEpoch; // this host cannot be reached either
			}
			Self->StartOffer();
		}
	});
}

void FP2PDirectLink::HostChannelOpened(const std::shared_ptr<FPeerSlot>& Slot)
{
	if (bClosed || Slot != HostSlot || bHostOpen) {
		return;
	}
	std::shared_ptr<FP2PDirectLink> Self = shared_from_this();
	Slot->bOpen = true;
	bHostOpen = true;
	bEverOpen = true;
	Tries = 0;
	CancelTimer(OfferTimer);
	std::vector<std::string> Held;
	Held.swap(Waiting);
	for (const std::string& Text : Held) {
		Slot->Peer->Send(Text);
	}
	// Connected: this player stops calling GameFuse until the connection is lost.
	OutSignals = Value::MakeArray();
	CancelTimer(SyncTimer);
	bSyncAgain = false;
	EndLost();
}

void FP2PDirectLink::HostChannelClosed(const std::shared_ptr<FPeerSlot>& Slot)
{
	if (bClosed || Slot != HostSlot) {
		return;
	}
	std::shared_ptr<FP2PDirectLink> Self = shared_from_this();
	const bool bWasOpen = bHostOpen;
	DropHostSlot();
	if (bWasOpen) {
		// Lost the host without a goodbye: get back to it, or find out who the host is now.
		LostEpoch = RoomEpoch;
		BeginLost();
		if (bClosed) {
			return;
		}
		Tries = 0;
		StartOffer();
		SyncNow();
		return;
	}
	// A try that failed before it opened: go again soon (StartOffer counts the tries).
	CancelTimer(OfferTimer);
	std::weak_ptr<FP2PDirectLink> Weak = Self;
	OfferTimer = Platform.Scheduler->After(1.0, [Weak]() {
		if (std::shared_ptr<FP2PDirectLink> Inner = Weak.lock()) {
			Inner->OfferTimer = 0;
			Inner->StartOffer();
		}
	});
}

void FP2PDirectLink::HostChannelMessage(const std::shared_ptr<FPeerSlot>& Slot, const std::string& Text)
{
	if (bClosed || Slot != HostSlot || Text.size() > P2P::FrameMaxBytes) {
		return; // (a frame over 64 KB is dropped before it is parsed)
	}
	Value Frame;
	if (!Json::Parse(Text, Frame) || !Frame.IsArray() || !Frame.At(0).IsString()) {
		return;
	}
	std::shared_ptr<FP2PDirectLink> Self = shared_from_this();
	const std::string& Kind = Frame.At(0).AsString();
	if (Kind == "p") {
		std::vector<FP2PPlayer> Players;
		for (const Value& Item : Frame.At(1).Items()) {
			Players.push_back(P2PDirectDetail::ReadPlayer(Item, "connected"));
		}
		bHavePlayersFrame = true;
		if (Events.OnPlayers) {
			Events.OnPlayers(Players);
		}
	} else if (Kind == "round") {
		SetRound(Frame.At(1));
	} else if (Kind == "bye") {
		const std::string Reason = Frame.At(1).AsString();
		if (Reason == "ended" || Reason == "kicked") {
			ByeReason = Reason;
			Close(Reason, Frame.At(2).IsString() ? Frame.At(2).AsString() : std::string());
		}
	} else if (Events.OnFrame) {
		Events.OnFrame(HostId, Frame);
	}
}

void FP2PDirectLink::BeginLost()
{
	if (bLost || bClosed) {
		return;
	}
	bLost = true;
	std::weak_ptr<FP2PDirectLink> Weak = shared_from_this();
	LostTimer = Platform.Scheduler->After(Config.LostSeconds, [Weak]() {
		std::shared_ptr<FP2PDirectLink> Self = Weak.lock();
		if (!Self) {
			return;
		}
		Self->LostTimer = 0;
		if (Self->bLost) {
			Self->Close("lost", "Lost the connection to the host and could not get it back.");
		}
	});
	if (Events.OnReconnecting) {
		Events.OnReconnecting();
	}
}

void FP2PDirectLink::EndLost()
{
	if (!bLost || bClosed) {
		return;
	}
	bLost = false;
	CancelTimer(LostTimer);
	if (Events.OnReconnected) {
		Events.OnReconnected();
	}
}

// host side

void FP2PDirectLink::AnswerOffer(int64_t From, const std::string& Sdp, const Value& OfferIdValue)
{
	DropClient(From); // a newer offer replaces an older connection
	std::shared_ptr<FPeerSlot> Slot = std::make_shared<FPeerSlot>();
	Clients[From] = Slot;
	std::weak_ptr<FP2PDirectLink> Weak = shared_from_this();
	std::weak_ptr<FPeerSlot> WeakSlot = Slot;

	// Whether Slot is still that player's connection.
	auto Current = [Weak, WeakSlot, From](std::shared_ptr<FP2PDirectLink>& Self, std::shared_ptr<FPeerSlot>& Strong) {
		Self = Weak.lock();
		Strong = WeakSlot.lock();
		if (!Self || !Strong || Self->bClosed) {
			return false;
		}
		const auto Found = Self->Clients.find(From);
		return Found != Self->Clients.end() && Found->second == Strong;
	};

	FP2PPeerEvents PeerEvents;
	PeerEvents.OnOpen = [Current, From]() {
		std::shared_ptr<FP2PDirectLink> Self;
		std::shared_ptr<FPeerSlot> Strong;
		if (!Current(Self, Strong) || Strong->bOpen) {
			return;
		}
		Strong->bOpen = true;
		Self->WatchConnects(); // connected: this player is not waited for any more
		Self->ReportPlayers(); // (the list goes to every open channel, this new one included)
		if (Strong->Peer) {
			Self->SendToClient(Strong, Json::Write(Value::MakeArray({"round", Self->RoundRaw})));
		}
		if (!Self->bClosed && Self->Events.OnPeerReady) {
			Self->Events.OnPeerReady(From);
		}
		if (!Self->bClosed) {
			Self->SyncNow(); // tells GameFuse this player is connected
		}
	};
	PeerEvents.OnMessage = [Current, From](const std::string& Text) {
		std::shared_ptr<FP2PDirectLink> Self;
		std::shared_ptr<FPeerSlot> Strong;
		if (!Current(Self, Strong) || Text.size() > P2P::FrameMaxBytes) {
			return; // (a frame over 64 KB is dropped before it is parsed)
		}
		Value Frame;
		if (Json::Parse(Text, Frame) && Frame.IsArray() && Self->Events.OnFrame) {
			Self->Events.OnFrame(From, Frame);
		}
	};
	PeerEvents.OnClosed = [Current, From]() {
		std::shared_ptr<FP2PDirectLink> Self;
		std::shared_ptr<FPeerSlot> Strong;
		if (Current(Self, Strong)) {
			Self->ClientLost(From);
		}
	};
	PeerEvents.OnDisconnected = [Current, From](bool bDisconnected) {
		std::shared_ptr<FP2PDirectLink> Self;
		std::shared_ptr<FPeerSlot> Strong;
		if (!Current(Self, Strong)) {
			return;
		}
		Self->WatchDisconnect(Strong, bDisconnected, [Current, From]() {
			std::shared_ptr<FP2PDirectLink> Inner;
			std::shared_ptr<FPeerSlot> InnerSlot;
			if (Current(Inner, InnerSlot)) {
				Inner->ClientLost(From);
			}
		});
	};
	Slot->Peer = Platform.Peers ? Platform.Peers->Create(Config.IceServers, std::move(PeerEvents)) : nullptr;
	if (!Slot->Peer) {
		Clients.erase(From);
		return;
	}
	Slot->Peer->AcceptOffer(Sdp, [Current, From, OfferIdValue](const std::string& Answer, const std::string& Error) {
		std::shared_ptr<FP2PDirectLink> Self;
		std::shared_ptr<FPeerSlot> Strong;
		if (!Current(Self, Strong)) {
			return;
		}
		if (!Error.empty() || Answer.empty()) {
			Self->Log("could not answer player " + std::to_string(From) + ": " + Error);
			Self->DropClient(From);
			return;
		}
		Value Data = Value::MakeObject();
		Data.Set("t", "answer");
		Data.Set("sdp", Answer);
		Data.Set("epoch", Self->RoomEpoch);
		if (!OfferIdValue.IsNull()) {
			Data.Set("id", OfferIdValue);
		}
		Self->QueueSignal(From, std::move(Data));
		Self->SyncNow();
	});
}

void FP2PDirectLink::ClientLost(int64_t PlayerId)
{
	// The host starts syncing again at once: it is how that player's new offer reaches it.
	DropClient(PlayerId);
	ReportPlayers();
	WatchConnects(); // if it does not get back in time, the game is told
	if (!bClosed) {
		SyncNow();
	}
}

bool FP2PDirectLink::SendToClient(const std::shared_ptr<FPeerSlot>& Slot, const std::string& Text)
{
	if (!Slot->Peer || Slot->Peer->Send(Text)) {
		return true;
	}
	// The frame did not go out, so this client may now have missed a change. It gets the whole
	// state on the next tick; if that cannot be sent either, its connection is dropped and it
	// connects again (and gets the state then).
	if (Slot->bResending) {
		Slot->bFailedAgain = true;
		return false;
	}
	Slot->bResend = true;
	if (!ResendTimer) {
		std::weak_ptr<FP2PDirectLink> Weak = shared_from_this();
		ResendTimer = Platform.Scheduler->After(0.0, [Weak]() {
			if (std::shared_ptr<FP2PDirectLink> Self = Weak.lock()) {
				Self->ResendTimer = 0;
				Self->ResendNow();
			}
		});
	}
	return false;
}

void FP2PDirectLink::ResendNow()
{
	if (bClosed || !bHost) {
		return;
	}
	std::shared_ptr<FP2PDirectLink> Self = shared_from_this();
	std::vector<int64_t> Ids;
	for (const auto& Pair : Clients) {
		if (Pair.second->bResend) {
			Ids.push_back(Pair.first);
		}
	}
	for (const int64_t PlayerId : Ids) {
		const auto Found = Clients.find(PlayerId);
		if (bClosed || Found == Clients.end()) {
			continue;
		}
		std::shared_ptr<FPeerSlot> Slot = Found->second;
		Slot->bResend = false;
		Slot->bResending = true;
		Slot->bFailedAgain = false;
		if (Events.OnPeerReady) {
			Events.OnPeerReady(PlayerId); // the session sends this player the whole state
		}
		Slot->bResending = false;
		const auto Still = Clients.find(PlayerId);
		if (Slot->bFailedAgain && !bClosed && Still != Clients.end() && Still->second == Slot) {
			Log("could not send to player " + std::to_string(PlayerId) + ": dropping the connection so it connects again");
			ClientLost(PlayerId);
		}
	}
}

void FP2PDirectLink::DropClient(int64_t PlayerId)
{
	const auto Found = Clients.find(PlayerId);
	if (Found == Clients.end()) {
		return;
	}
	std::shared_ptr<FPeerSlot> Slot = Found->second;
	Clients.erase(Found);
	DropSlot(Slot);
}

void FP2PDirectLink::DropAllClients()
{
	std::map<int64_t, std::shared_ptr<FPeerSlot>> All;
	All.swap(Clients);
	for (const auto& Pair : All) {
		DropSlot(Pair.second);
	}
}

// The host watches each player who is in the room and there (GameFuse hears from them) but has
// no open connection to it. One who stays like that for ConnectFailedSeconds is reported once
// (connect failed); they are reported again only after their connection opened and was lost again.
// A player who is away is not timed, and a client or a closed link watches nobody.
void FP2PDirectLink::WatchConnects()
{
	if (bClosed || !bHost) {
		StopConnectWatches();
		return;
	}
	for (auto& Pair : ConnectWatches) {
		if (!IsInRoom(Pair.first)) {
			CancelTimer(Pair.second.Timer);
		}
	}
	std::weak_ptr<FP2PDirectLink> Weak = shared_from_this();
	for (const Value& Item : RoomPlayers.Items()) {
		const int64_t PlayerId = Item.Get("id").AsInt();
		if (PlayerId == MePlayer.Id) {
			continue;
		}
		const auto Found = Clients.find(PlayerId);
		if (Found != Clients.end() && Found->second->bOpen) {
			const auto Watched = ConnectWatches.find(PlayerId);
			if (Watched != ConnectWatches.end()) {
				CancelTimer(Watched->second.Timer);
				ConnectWatches.erase(Watched);
			}
			continue;
		}
		FConnectWatch& Watch = ConnectWatches[PlayerId];
		if (!Item.Get("present").AsBool()) {
			CancelTimer(Watch.Timer);
		} else if (!Watch.bReported && !Watch.Timer) {
			Watch.Timer = Platform.Scheduler->After(Config.ConnectFailedSeconds, [Weak, PlayerId]() {
				if (std::shared_ptr<FP2PDirectLink> Self = Weak.lock()) {
					Self->ConnectFailed(PlayerId);
				}
			});
		}
	}
}

void FP2PDirectLink::StopConnectWatches()
{
	for (auto& Pair : ConnectWatches) {
		CancelTimer(Pair.second.Timer);
	}
}

void FP2PDirectLink::ConnectFailed(int64_t PlayerId)
{
	const auto Watched = ConnectWatches.find(PlayerId);
	if (Watched == ConnectWatches.end()) {
		return;
	}
	Watched->second.Timer = 0;
	const auto Found = Clients.find(PlayerId);
	if (bClosed || !bHost || Watched->second.bReported || (Found != Clients.end() && Found->second->bOpen)) {
		return;
	}
	for (const Value& Item : RoomPlayers.Items()) {
		if (Item.Get("id").AsInt() == PlayerId && Item.Get("present").AsBool()) {
			Watched->second.bReported = true;
			FP2PPlayer Player = P2PDirectDetail::ReadPlayer(Item, "present");
			Player.bConnected = false;
			Log("player " + std::to_string(PlayerId) + " was matched but could not connect to the host in " + std::to_string(static_cast<int>(Config.ConnectFailedSeconds)) + " seconds");
			if (Events.OnConnectFailed) {
				Events.OnConnectFailed(Player);
			}
			return;
		}
	}
}

// ---- frames ----

bool FP2PDirectLink::SendFrame(int64_t To, const Value& Frame, std::string* Error)
{
	if (bClosed) {
		return true;
	}
	if (bHost) {
		const auto Found = Clients.find(To);
		if (Found != Clients.end() && Found->second->bOpen && Found->second->Peer) {
			const std::string Text = Json::Write(Frame);
			if (P2PDirectDetail::TooLong(Text, Error)) {
				return false;
			}
			SendToClient(Found->second, Text);
		}
		return true;
	}
	if (To != HostId) {
		return true;
	}
	const bool bOpenNow = bHostOpen && HostSlot && HostSlot->Peer;
	const bool bHold = !bOpenNow && !bEverOpen && !bLost && Waiting.size() < P2PDirectDetail::WaitingFramesMax;
	if (bOpenNow || bHold) {
		std::string Text = Json::Write(Frame);
		if (P2PDirectDetail::TooLong(Text, Error)) {
			return false;
		}
		if (bOpenNow) {
			HostSlot->Peer->Send(Text);
		} else {
			Waiting.push_back(std::move(Text)); // still connecting for the first time: it goes out when the connection opens
		}
	}
	return true;
}

bool FP2PDirectLink::BroadcastFrame(const Value& Frame, int64_t Except, std::string* Error)
{
	if (bClosed || !bHost || Clients.empty()) {
		return true;
	}
	const std::string Text = Json::Write(Frame);
	if (P2PDirectDetail::TooLong(Text, Error)) {
		return false;
	}
	// (A failed send only marks the client and sets a timer; it never changes Clients here.)
	for (const auto& Pair : Clients) {
		if (Pair.first != Except && Pair.second->bOpen && Pair.second->Peer) {
			SendToClient(Pair.second, Text);
		}
	}
	return true;
}

void FP2PDirectLink::CallFailed(const char* Call, const std::string& Error)
{
	Log(std::string(Call) + " did not go through: " + Error);
	if (Events.OnCallFailed) {
		Events.OnCallFailed(Call, Error);
	}
}

// ---- host calls ----

void FP2PDirectLink::Lock()
{
	std::weak_ptr<FP2PDirectLink> Weak = shared_from_this();
	Post("lock", Value::MakeObject(), [Weak](const FHttpResponse& Response) {
		std::shared_ptr<FP2PDirectLink> Self = Weak.lock();
		if (!Self || Self->bClosed) {
			return;
		}
		Value Answer;
		Json::Parse(Response.Body, Answer);
		if (!Response.bConnected || Response.Status < 200 || Response.Status >= 300) {
			Self->CallFailed("lock", P2PDirectDetail::CallError(Response));
			return;
		}
		Self->ApplyRoom(Answer.Get("room"));
		if (!Self->bClosed && !Self->SyncCall) {
			Self->ScheduleSync(); // (a locked room with everyone connected needs no more syncs)
		}
	});
}

void FP2PDirectLink::Kick(int64_t PlayerId, const std::string& Reason)
{
	const auto Found = Clients.find(PlayerId);
	std::weak_ptr<FP2PDirectLink> Weak = shared_from_this();
	if (Found != Clients.end()) {
		std::shared_ptr<FPeerSlot> Slot = Found->second;
		// The goodbye goes first, then the call: it is the only way that player hears 'kicked'.
		if (Slot->bOpen && Slot->Peer) {
			Slot->Peer->Send(Json::Write(Value::MakeArray({"bye", "kicked", Reason})));
		}
		// Give the goodbye a moment to arrive before the connection goes.
		std::weak_ptr<FPeerSlot> WeakSlot = Slot;
		CancelTimer(Slot->CloseTimer);
		Slot->CloseTimer = Platform.Scheduler->After(1.0, [Weak, WeakSlot, PlayerId]() {
			std::shared_ptr<FP2PDirectLink> Self = Weak.lock();
			std::shared_ptr<FPeerSlot> Strong = WeakSlot.lock();
			if (!Self || !Strong) {
				return;
			}
			Strong->CloseTimer = 0;
			const auto Still = Self->Clients.find(PlayerId);
			if (Still != Self->Clients.end() && Still->second == Strong) {
				Self->DropClient(PlayerId);
				Self->ReportPlayers();
				if (!Self->bClosed && !Self->SyncCall) {
					Self->ScheduleSync();
				}
			}
		});
	}
	Value Body = Value::MakeObject();
	Body.Set("user_id", PlayerId);
	Post("kick", Body, [Weak](const FHttpResponse& Response) {
		std::shared_ptr<FP2PDirectLink> Self = Weak.lock();
		if (!Self || Self->bClosed) {
			return;
		}
		Value Answer;
		Json::Parse(Response.Body, Answer);
		if (!Response.bConnected || Response.Status < 200 || Response.Status >= 300) {
			Self->CallFailed("kick", P2PDirectDetail::CallError(Response));
			return;
		}
		Self->ApplyRoom(Answer.Get("room"));
		if (!Self->bClosed && !Self->SyncCall) {
			Self->ScheduleSync();
		}
	});
}

void FP2PDirectLink::End(const Value& Results, const Value& Metadata)
{
	if (bClosed || bEnding) {
		return; // (one End at a time)
	}
	Value Body = Value::MakeObject();
	Value List = Value::MakeArray();
	for (const Value& Item : Results.Items()) {
		Value Result = Value::MakeObject();
		Result.Set("user_id", Item.Get("userId"));
		for (const char* Key : {"score", "place", "metadata"}) {
			if (const Value* Found = Item.Find(Key)) {
				if (!Found->IsNull()) {
					Result.Set(Key, *Found);
				}
			}
		}
		List.Push(std::move(Result));
	}
	Body.Set("results", std::move(List));
	if (!Metadata.IsNull()) {
		Body.Set("metadata", Metadata);
	}
	bEnding = true;
	EndTried = 0;
	PostEnd(Body);
}

// GameFuse first: the players are told 'ended' only once the results are saved. A call that
// got no answer (or a 429 or 5xx) is tried again; when it still fails, the game is told and
// the session stays open.
void FP2PDirectLink::PostEnd(const Value& Body)
{
	++EndTried;
	std::weak_ptr<FP2PDirectLink> Weak = shared_from_this();
	Post("end", Body, [Weak, Body](const FHttpResponse& Response) {
		std::shared_ptr<FP2PDirectLink> Self = Weak.lock();
		if (!Self || Self->bClosed) {
			return;
		}
		bool bSaved = Response.bConnected && Response.Status >= 200 && Response.Status < 300;
		if (!bSaved && Response.bConnected && Response.Status == 404) {
			// (An earlier try was saved and only its answer was lost: the room is already ended.)
			Value Answer;
			Json::Parse(Response.Body, Answer);
			const Value& Room = Answer.Get("room");
			bSaved = Room.Get("status").AsString() == "closed" && Room.Get("close_reason").AsString() == "ended";
		}
		if (!bSaved) {
			const bool bRetry = !Response.bConnected || Response.Status >= 500 || Response.Status == 429;
			if (bRetry && Self->EndTried < Self->Config.EndTries) {
				Self->EndTimer = Self->Platform.Scheduler->After(1.0 * Self->EndTried, [Weak, Body]() {
					std::shared_ptr<FP2PDirectLink> Inner = Weak.lock();
					if (Inner && !Inner->bClosed) {
						Inner->EndTimer = 0;
						Inner->PostEnd(Body);
					}
				});
				return;
			}
			Self->bEnding = false;
			Self->CallFailed("end", "End: GameFuse did not save the results, so the session is still open. " + P2PDirectDetail::CallError(Response));
			return;
		}
		Self->BroadcastFrame(Value::MakeArray({"bye", "ended", ""}), 0, nullptr);
		// Keep the connections a moment longer so the goodbye arrives, then let them go.
		std::shared_ptr<std::map<int64_t, std::shared_ptr<FPeerSlot>>> Kept = std::make_shared<std::map<int64_t, std::shared_ptr<FPeerSlot>>>();
		Kept->swap(Self->Clients);
		Self->Platform.Scheduler->After(1.0, [Kept]() {
			for (const auto& Pair : *Kept) {
				if (Pair.second->Peer) {
					Pair.second->Peer->Close();
					Pair.second->Peer = nullptr;
				}
			}
		});
		Self->Close("ended", std::string());
	});
}

void FP2PDirectLink::Leave()
{
	if (bClosed) {
		return;
	}
	Post("leave", Value::MakeObject(), nullptr);
	Close("left", std::string());
}

void FP2PDirectLink::Close(const std::string& Reason, const std::string& Detail)
{
	if (bClosed) {
		return;
	}
	bClosed = true;
	bLost = false;
	CancelTimer(SyncTimer);
	CancelTimer(OfferTimer);
	CancelTimer(LostTimer);
	CancelTimer(NoMatchTimer);
	CancelTimer(ResendTimer);
	CancelTimer(EndTimer);
	StopConnectWatches();
	if (SyncCall) {
		SyncCall->Cancel();
		SyncCall = nullptr;
	}
	DropHostSlot();
	DropAllClients();
	Log("closed: " + Reason + (Detail.empty() ? std::string() : " (" + Detail + ")"));
	const auto Closed = Events.OnClosed;
	if (Closed) {
		Closed(Reason, Detail);
	}
}

} // namespace GameFuseMP
