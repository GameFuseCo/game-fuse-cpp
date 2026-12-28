/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "GFP2PRelayLink.h"

namespace GameFuseMP {

FP2PRelayLink::FP2PRelayLink(std::shared_ptr<FRoom> InRoom, std::shared_ptr<IScheduler> InScheduler, Value MyOptions, bool bInQueue) :
	Room(std::move(InRoom)), Scheduler(std::move(InScheduler)), Options(std::move(MyOptions)), bQueue(bInQueue)
{
	Room->SetMessageMaxBytes(P2P::RelayMessageMaxBytes);
}

FP2PRelayLink::~FP2PRelayLink()
{
	if (HostKnownTimer && Scheduler) {
		Scheduler->Cancel(HostKnownTimer);
	}
}

FP2PPlayer FP2PRelayLink::Me() const
{
	FP2PPlayer Player;
	Player.Id = Room->Me().Id;
	Player.Name = Room->Me().Name;
	Player.Seat = Room->Me().Seat;
	Player.bConnected = true;
	Player.Options = Options.IsObject() ? Options : Value::MakeObject();
	return Player;
}

void FP2PRelayLink::Start(FP2PLinkEvents InEvents)
{
	Events = std::move(InEvents);
	std::weak_ptr<FP2PRelayLink> Weak = shared_from_this();
	// (The room hands over at once what arrived before these listeners were added.)
	Room->OnClosed([Weak](const std::string& Reason, const std::string& Detail) {
		if (std::shared_ptr<FP2PRelayLink> Self = Weak.lock()) {
			Self->HandleClosed(Reason, Detail);
		}
	});
	Room->OnReconnecting([Weak]() {
		std::shared_ptr<FP2PRelayLink> Self = Weak.lock();
		if (Self && Self->Events.OnReconnecting) {
			Self->Events.OnReconnecting();
		}
	});
	Room->OnReconnected([Weak]() {
		std::shared_ptr<FP2PRelayLink> Self = Weak.lock();
		if (Self && Self->Events.OnReconnected) {
			Self->Events.OnReconnected();
		}
	});
	Room->OnPlayers([Weak](const std::vector<FPlayer>& List) {
		if (std::shared_ptr<FP2PRelayLink> Self = Weak.lock()) {
			Self->HandlePlayers(List);
		}
	});
	Room->OnMessage([Weak](const std::string& Type, const Value& Data) {
		if (std::shared_ptr<FP2PRelayLink> Self = Weak.lock()) {
			Self->HandleMessage(Type, Data);
		}
	});
	if (Room->IsClosed()) {
		HandleClosed("lost", std::string());
	}
}

void FP2PRelayLink::HandleMessage(const std::string& Type, const Value& Data)
{
	if (bClosed) {
		return;
	}
	std::shared_ptr<FP2PRelayLink> Self = shared_from_this();
	if (Type == "host") {
		const int64_t NewHostId = Data.Get("id").AsInt();
		if (NewHostId == 0) {
			return;
		}
		if (NewHostId != HostId) {
			HostId = NewHostId;
			GivenState.clear();
			if (Events.OnHost) {
				Events.OnHost(HostId);
			}
		}
		FinishHostKnown(FError());
		GiveStateToNewPlayers();
	} else if (Type == "round") {
		if (Events.OnRound && Data.IsObject()) {
			Value Round = Value::MakeObject();
			Round.Set("multiplayerGameRoundId", Data.Get("multiplayerGameRoundId"));
			Round.Set("gameRoundIds", Data.Get("gameRoundIds").IsObject() ? Data.Get("gameRoundIds") : Value::MakeObject());
			Events.OnRound(Round);
		}
	} else if (Type == "r") {
		const int64_t From = Data.Get("from").AsInt();
		// A client hears only the host; the host hears everyone.
		if (Events.OnFrame && From != 0 && (HostId == Room->Me().Id || From == HostId)) {
			Events.OnFrame(From, Data.Get("f"));
		}
	}
}

void FP2PRelayLink::HandlePlayers(const std::vector<FPlayer>& List)
{
	if (bClosed) {
		return;
	}
	std::shared_ptr<FP2PRelayLink> Self = shared_from_this();
	Players.clear();
	for (const FPlayer& Item : List) {
		FP2PPlayer Player;
		Player.Id = Item.Id;
		Player.Name = Item.Name;
		Player.Seat = Item.Seat;
		Player.bConnected = Item.bConnected;
		// The relay room lists what every player joined with (without maxPlayers and clientVersion).
		if (Item.Options.IsObject()) {
			Player.Options = Item.Options;
		} else if (Item.Id == Room->Me().Id && Options.IsObject()) {
			Player.Options = Options; // (an older relay room does not list options)
		}
		Players.push_back(std::move(Player));
	}
	if (Players.size() >= 2) {
		bMatched = true;
	}
	if (Events.OnPlayers) {
		Events.OnPlayers(Players);
	}
	GiveStateToNewPlayers();
}

void FP2PRelayLink::GiveStateToNewPlayers()
{
	if (bClosed || HostId == 0 || HostId != Room->Me().Id) {
		return;
	}
	std::set<int64_t> Connected;
	std::vector<int64_t> Fresh;
	for (const FP2PPlayer& Player : Players) {
		if (Player.Id == HostId || !Player.bConnected) {
			continue;
		}
		Connected.insert(Player.Id);
		if (!GivenState.count(Player.Id)) {
			Fresh.push_back(Player.Id);
		}
	}
	GivenState = Connected; // one who dropped gets the state again when they are back
	for (const int64_t PlayerId : Fresh) {
		if (!bClosed && Events.OnPeerReady) {
			Events.OnPeerReady(PlayerId);
		}
	}
}

void FP2PRelayLink::HandleClosed(const std::string& Reason, const std::string& Detail)
{
	if (bClosed) {
		return;
	}
	bClosed = true;
	std::shared_ptr<FP2PRelayLink> Self = shared_from_this();
	// (The room-code client also has 'error': the server closed the room. A session only knows the five below.)
	const bool bKnown = Reason == "ended" || Reason == "kicked" || Reason == "left" || Reason == "lost" || Reason == "no_match";
	const std::string Said = bKnown ? Reason : std::string("lost");
	const std::string Words = bKnown || !Detail.empty() ? Detail : std::string("The multiplayer server closed the room.");
	if (HostKnown) {
		FError Error;
		const bool bFull = Said == "kicked" && Detail == "full";
		Error.Code = bFull ? "full" : Said;
		Error.Message = bFull ? "That room is full or is no longer taking players." : "The room closed (" + Said + ") before the session began." + (Words.empty() ? std::string() : " " + Words);
		FinishHostKnown(Error);
	}
	const auto Closed = Events.OnClosed;
	if (Closed) {
		Closed(Said, Words);
	}
}

void FP2PRelayLink::WhenHostKnown(double TimeoutSeconds, std::function<void(const FError& Error)> Done)
{
	if (HostId != 0) {
		Done(FError());
		return;
	}
	if (bClosed) {
		FError Error;
		Error.Message = "The room closed before the session began.";
		Error.Code = "lost";
		Done(Error);
		return;
	}
	HostKnown = std::move(Done);
	std::weak_ptr<FP2PRelayLink> Weak = shared_from_this();
	HostKnownTimer = Scheduler->After(TimeoutSeconds, [Weak]() {
		std::shared_ptr<FP2PRelayLink> Self = Weak.lock();
		if (!Self) {
			return;
		}
		Self->HostKnownTimer = 0;
		if (Self->HostKnown) {
			FError Error;
			Error.Message = "Joined the room, but it did not say who the host is. Check that the game's multiplayer setup is \"relay\" on the GameFuse dashboard, then try again.";
			Self->FinishHostKnown(Error);
		}
	});
}

void FP2PRelayLink::FinishHostKnown(const FError& Error)
{
	if (HostKnownTimer) {
		Scheduler->Cancel(HostKnownTimer);
		HostKnownTimer = 0;
	}
	if (!HostKnown) {
		return;
	}
	std::function<void(const FError& Error)> Done = std::move(HostKnown);
	HostKnown = nullptr;
	Done(Error);
}

bool FP2PRelayLink::SendRoom(const std::string& Type, const Value& Data, std::string* Error)
{
	std::string Problem;
	if (Room->Send(Type, Data, &Problem)) {
		return true;
	}
	// The multiplayer server would drop it: say so instead of losing it without a word.
	if (Error) {
		*Error = Problem;
	}
	return false;
}

bool FP2PRelayLink::SendFrame(int64_t To, const Value& Frame, std::string* Error)
{
	if (bClosed || To == 0) {
		return true;
	}
	Value Data = Value::MakeObject();
	Data.Set("to", To);
	Data.Set("f", Frame);
	return SendRoom("r", Data, Error);
}

bool FP2PRelayLink::BroadcastFrame(const Value& Frame, int64_t Except, std::string* Error)
{
	if (bClosed) {
		return true;
	}
	// One message whatever the number of players: the server sends it to everyone else (but not to Except).
	Value Data = Value::MakeObject();
	Data.Set("to", 0);
	if (Except != 0) {
		Data.Set("except", Except);
	}
	Data.Set("f", Frame);
	return SendRoom("r", Data, Error);
}

void FP2PRelayLink::Lock()
{
	std::string Problem;
	if (!SendRoom("lock", Value::MakeObject(), &Problem) && Events.OnCallFailed) {
		Events.OnCallFailed("lock", Problem);
	}
}

void FP2PRelayLink::Kick(int64_t PlayerId, const std::string& Reason)
{
	Value Data = Value::MakeObject();
	Data.Set("id", PlayerId);
	Data.Set("reason", Reason);
	std::string Problem;
	if (!SendRoom("kick", Data, &Problem) && Events.OnCallFailed) {
		Events.OnCallFailed("kick", Problem);
	}
}

void FP2PRelayLink::End(const Value& Results, const Value& Metadata)
{
	Value Data = Value::MakeObject();
	Data.Set("results", Results.IsArray() ? Results : Value::MakeArray());
	if (!Metadata.IsNull()) {
		Data.Set("metadata", Metadata);
	}
	// (The multiplayer server saves the results and ends the room: every player then sees closed 'ended'.)
	std::string Problem;
	if (!SendRoom("end", Data, &Problem) && Events.OnCallFailed) {
		Events.OnCallFailed("end", "End: the results are too long to send, so the session is still open. " + Problem);
	}
}

void FP2PRelayLink::Leave()
{
	Room->Leave(); // the room reports closed 'left'
}

} // namespace GameFuseMP
