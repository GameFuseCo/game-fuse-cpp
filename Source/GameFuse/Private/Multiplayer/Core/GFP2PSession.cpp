/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "GFP2PSession.h"

#include "GFMPJson.h"

namespace GameFuseMP {

namespace P2P {

Value MergePatch(const Value& Target, const Value& Patch)
{
	if (!Patch.IsObject()) {
		return Patch;
	}
	Value Result = Target.IsObject() ? Target : Value::MakeObject();
	MergePatchInto(Result, Patch);
	return Result;
}

void MergePatchInto(Value& Target, const Value& Patch)
{
	if (!Patch.IsObject()) {
		Target = Patch;
		return;
	}
	if (!Target.IsObject()) {
		Target = Value::MakeObject();
	}
	for (size_t Index = 0; Index < Patch.Size(); ++Index) {
		const std::string& Key = Patch.Keys()[Index];
		const Value& Item = Patch.Items()[Index];
		if (Item.IsNull()) {
			Target.Remove(Key);
		} else if (!Item.IsObject()) {
			Target.Set(Key, Item);
		} else {
			if (!Target.FindMutable(Key)) {
				Target.Set(Key, Value::MakeObject());
			}
			MergePatchInto(*Target.FindMutable(Key), Item);
		}
	}
}

} // namespace P2P

namespace P2PSessionDetail {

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

void SetError(std::string* Error, const std::string& Text)
{
	if (Error) {
		*Error = Text;
	}
}

Value Frame(std::initializer_list<Value> Items)
{
	return Value::MakeArray(std::vector<Value>(Items));
}

} // namespace P2PSessionDetail

std::shared_ptr<FP2PSession> FP2PSession::Create(std::shared_ptr<IP2PLink> InLink)
{
	std::shared_ptr<FP2PSession> Session = std::make_shared<FP2PSession>(std::move(InLink));
	Session->Start();
	return Session;
}

FP2PSession::FP2PSession(std::shared_ptr<IP2PLink> InLink) :
	Link(std::move(InLink))
{
	MePlayer = Link->Me();
}

FP2PSession::~FP2PSession()
{
	// Dropped without Leave(): leave on purpose rather than leave a seat held.
	if (!bClosed) {
		bClosed = true;
		Link->Leave();
	}
}

void FP2PSession::Start()
{
	std::weak_ptr<FP2PSession> Weak = shared_from_this();
	FP2PLinkEvents Events;
	Events.OnHost = [Weak](int64_t NewHostId) {
		if (std::shared_ptr<FP2PSession> Self = Weak.lock()) {
			Self->HandleHost(NewHostId);
		}
	};
	Events.OnPlayers = [Weak](const std::vector<FP2PPlayer>& Players) {
		if (std::shared_ptr<FP2PSession> Self = Weak.lock()) {
			Self->HandlePlayers(Players);
		}
	};
	Events.OnFrame = [Weak](int64_t From, const Value& Frame) {
		if (std::shared_ptr<FP2PSession> Self = Weak.lock()) {
			Self->HandleFrame(From, Frame);
		}
	};
	Events.OnPeerReady = [Weak](int64_t PlayerId) {
		if (std::shared_ptr<FP2PSession> Self = Weak.lock()) {
			Self->HandlePeerReady(PlayerId);
		}
	};
	Events.OnRound = [Weak](const Value& Round) {
		if (std::shared_ptr<FP2PSession> Self = Weak.lock()) {
			Self->HandleRound(Round);
		}
	};
	Events.OnReconnecting = [Weak]() {
		std::shared_ptr<FP2PSession> Self = Weak.lock();
		if (!Self || Self->bClosed || Self->bReconnecting) {
			return;
		}
		Self->bReconnecting = true;
		const auto Listeners = Self->ReconnectingListeners;
		for (const auto& Listener : Listeners) {
			if (Listener.Callback) {
				Listener.Callback();
			}
		}
	};
	Events.OnReconnected = [Weak]() {
		std::shared_ptr<FP2PSession> Self = Weak.lock();
		if (!Self || Self->bClosed || !Self->bReconnecting) {
			return;
		}
		Self->bReconnecting = false;
		const auto Listeners = Self->ReconnectedListeners;
		for (const auto& Listener : Listeners) {
			if (Listener.Callback) {
				Listener.Callback();
			}
		}
	};
	Events.OnClosed = [Weak](const std::string& Reason, const std::string& Detail) {
		if (std::shared_ptr<FP2PSession> Self = Weak.lock()) {
			Self->HandleClosed(Reason, Detail);
		}
	};
	Events.OnCallFailed = [Weak](const std::string& Call, const std::string& Error) {
		if (std::shared_ptr<FP2PSession> Self = Weak.lock()) {
			Self->HandleCallFailed(Call, Error);
		}
	};
	Events.OnConnectFailed = [Weak](const FP2PPlayer& Player) {
		if (std::shared_ptr<FP2PSession> Self = Weak.lock()) {
			Self->HandleConnectFailed(Player);
		}
	};
	Link->Start(std::move(Events));
}

FP2PPlayer FP2PSession::PlayerFor(int64_t Id) const
{
	for (const FP2PPlayer& Player : PlayerList) {
		if (Player.Id == Id) {
			return Player;
		}
	}
	if (Id == MePlayer.Id) {
		return MePlayer;
	}
	FP2PPlayer Unknown;
	Unknown.Id = Id;
	Unknown.bConnected = false;
	return Unknown;
}

// ---- listeners ----

FP2PSession::FListenerId FP2PSession::OnPlayers(FPlayersListener Listener)
{
	const FListenerId Id = NextListenerId++;
	PlayersListeners.push_back({Id, Listener});
	if (bUnheardPlayers && Listener) {
		bUnheardPlayers = false;
		std::shared_ptr<FP2PSession> Self = shared_from_this();
		const std::vector<FP2PPlayer> Copy = PlayerList;
		Listener(Copy);
	}
	return Id;
}

FP2PSession::FListenerId FP2PSession::OnHost(FHostListener Listener)
{
	const FListenerId Id = NextListenerId++;
	HostListeners.push_back({Id, Listener});
	if (bUnheardHost && Listener) {
		bUnheardHost = false;
		std::shared_ptr<FP2PSession> Self = shared_from_this();
		Listener(Host(), bIsHost);
	}
	return Id;
}

FP2PSession::FListenerId FP2PSession::OnMessage(FMessageListener Listener)
{
	const FListenerId Id = NextListenerId++;
	MessageListeners.push_back({Id, Listener});
	if (!UnheardMessages.empty() && Listener) {
		std::vector<FHeldMessage> Unheard;
		Unheard.swap(UnheardMessages);
		std::shared_ptr<FP2PSession> Self = shared_from_this();
		for (const FHeldMessage& Message : Unheard) {
			Listener(Message.Type, Message.Data, Message.From);
		}
	}
	return Id;
}

FP2PSession::FListenerId FP2PSession::OnState(FStateListener Listener)
{
	const FListenerId Id = NextListenerId++;
	StateListeners.push_back({Id, Listener});
	if (bUnheardState && Listener) {
		bUnheardState = false;
		std::shared_ptr<FP2PSession> Self = shared_from_this();
		const std::shared_ptr<Value> Held = SharedState;
		Listener(*Held, nullptr);
	}
	return Id;
}

FP2PSession::FListenerId FP2PSession::OnRound(FRoundListener Listener)
{
	const FListenerId Id = NextListenerId++;
	RoundListeners.push_back({Id, Listener});
	if (bUnheardRound && Listener) {
		bUnheardRound = false;
		std::shared_ptr<FP2PSession> Self = shared_from_this();
		const Value Copy = RoundInfo;
		Listener(Copy);
	}
	return Id;
}

FP2PSession::FListenerId FP2PSession::OnReconnecting(FEventListener Listener)
{
	const FListenerId Id = NextListenerId++;
	ReconnectingListeners.push_back({Id, std::move(Listener)});
	return Id;
}

FP2PSession::FListenerId FP2PSession::OnReconnected(FEventListener Listener)
{
	const FListenerId Id = NextListenerId++;
	ReconnectedListeners.push_back({Id, std::move(Listener)});
	return Id;
}

FP2PSession::FListenerId FP2PSession::OnClosed(FClosedListener Listener)
{
	const FListenerId Id = NextListenerId++;
	ClosedListeners.push_back({Id, Listener});
	if (bUnheardClosed && Listener) {
		bUnheardClosed = false;
		std::shared_ptr<FP2PSession> Self = shared_from_this();
		Listener(ClosedReason, ClosedDetail);
	}
	return Id;
}

FP2PSession::FListenerId FP2PSession::OnCallFailed(FCallFailedListener Listener)
{
	const FListenerId Id = NextListenerId++;
	CallFailedListeners.push_back({Id, std::move(Listener)});
	return Id;
}

FP2PSession::FListenerId FP2PSession::OnConnectFailed(FConnectFailedListener Listener)
{
	const FListenerId Id = NextListenerId++;
	ConnectFailedListeners.push_back({Id, std::move(Listener)});
	return Id;
}

void FP2PSession::Off(FListenerId Id)
{
	P2PSessionDetail::RemoveListener(ConnectFailedListeners, Id);
	P2PSessionDetail::RemoveListener(CallFailedListeners, Id);
	P2PSessionDetail::RemoveListener(PlayersListeners, Id);
	P2PSessionDetail::RemoveListener(HostListeners, Id);
	P2PSessionDetail::RemoveListener(MessageListeners, Id);
	P2PSessionDetail::RemoveListener(StateListeners, Id);
	P2PSessionDetail::RemoveListener(RoundListeners, Id);
	P2PSessionDetail::RemoveListener(ReconnectingListeners, Id);
	P2PSessionDetail::RemoveListener(ReconnectedListeners, Id);
	P2PSessionDetail::RemoveListener(ClosedListeners, Id);
}

void FP2PSession::EmitMessage(const std::string& Type, const Value& Data, int64_t From)
{
	const FP2PPlayer Sender = PlayerFor(From);
	if (MessageListeners.empty()) {
		if (UnheardMessages.size() < P2P::BufferedMessagesMax) {
			UnheardMessages.push_back({Type, Data, Sender});
		}
		return;
	}
	const auto Listeners = MessageListeners;
	for (const auto& Listener : Listeners) {
		if (Listener.Callback) {
			Listener.Callback(Type, Data, Sender);
		}
	}
}

void FP2PSession::EmitState(const Value* Patch)
{
	if (StateListeners.empty()) {
		bUnheardState = true;
		return;
	}
	const auto Listeners = StateListeners;
	// (No copy: holding it makes a change from inside a listener go to a new copy instead.)
	const std::shared_ptr<Value> Held = SharedState;
	for (const auto& Listener : Listeners) {
		if (Listener.Callback) {
			Listener.Callback(*Held, Patch);
		}
	}
}

Value& FP2PSession::MutableState()
{
	if (SharedState.use_count() > 1) {
		SharedState = std::make_shared<Value>(*SharedState);
	}
	return *SharedState;
}

// ---- what the link reports ----

void FP2PSession::HandleHost(int64_t NewHostId)
{
	if (bClosed || NewHostId == 0 || NewHostId == HostId) {
		return;
	}
	const bool bHadHost = HostId != 0;
	HostId = NewHostId;
	bIsHost = NewHostId == MePlayer.Id;
	if (bIsHost && bHadHost) {
		// Taking over: this copy of the state is now the one everybody follows. The players
		// get all of it (HandlePeerReady) under a new version number.
		++Version;
	}
	StateBytesBound = P2P::MessageMaxBytes + 1; // not known: the next UpdateState measures it
	if (HostListeners.empty()) {
		bUnheardHost = true;
		return;
	}
	const auto Listeners = HostListeners;
	const FP2PPlayer HostPlayer = Host();
	for (const auto& Listener : Listeners) {
		if (Listener.Callback) {
			Listener.Callback(HostPlayer, bIsHost);
		}
	}
}

void FP2PSession::HandlePlayers(const std::vector<FP2PPlayer>& Players)
{
	if (bClosed) {
		return;
	}
	PlayerList = Players;
	for (const FP2PPlayer& Player : PlayerList) {
		if (Player.Id == MePlayer.Id) {
			MePlayer.Name = Player.Name;
			MePlayer.Seat = Player.Seat;
		}
	}
	if (PlayersListeners.empty()) {
		bUnheardPlayers = true;
		return;
	}
	const auto Listeners = PlayersListeners;
	const std::vector<FP2PPlayer> Copy = PlayerList;
	for (const auto& Listener : Listeners) {
		if (Listener.Callback) {
			Listener.Callback(Copy);
		}
	}
}

void FP2PSession::HandlePeerReady(int64_t PlayerId)
{
	if (bClosed || !bIsHost || PlayerId == MePlayer.Id) {
		return;
	}
	Link->SendFrame(PlayerId, P2PSessionDetail::Frame({"s", Version, *SharedState}), nullptr);
}

void FP2PSession::HandleRound(const Value& Round)
{
	if (bClosed || Round == RoundInfo) {
		return;
	}
	RoundInfo = Round;
	if (RoundListeners.empty()) {
		bUnheardRound = true;
		return;
	}
	const auto Listeners = RoundListeners;
	const Value Copy = RoundInfo;
	for (const auto& Listener : Listeners) {
		if (Listener.Callback) {
			Listener.Callback(Copy);
		}
	}
}

void FP2PSession::HandleClosed(const std::string& Reason, const std::string& Detail)
{
	if (bClosed) {
		return;
	}
	bClosed = true;
	bReconnecting = false;
	ClosedReason = Reason;
	ClosedDetail = Detail;
	if (ClosedListeners.empty()) {
		bUnheardClosed = true;
		return;
	}
	const auto Listeners = ClosedListeners;
	for (const auto& Listener : Listeners) {
		if (Listener.Callback) {
			Listener.Callback(Reason, Detail);
		}
	}
}

void FP2PSession::HandleCallFailed(const std::string& Call, const std::string& Error)
{
	if (bClosed) {
		return;
	}
	const auto Listeners = CallFailedListeners;
	for (const auto& Listener : Listeners) {
		if (Listener.Callback) {
			Listener.Callback(Call, Error);
		}
	}
}

void FP2PSession::HandleConnectFailed(const FP2PPlayer& Player)
{
	// Only the host hears it, and never about itself.
	if (bClosed || !bIsHost || Player.Id == MePlayer.Id) {
		return;
	}
	std::shared_ptr<FP2PSession> Self = shared_from_this(); // a listener may drop the session
	const auto Listeners = ConnectFailedListeners;
	for (const auto& Listener : Listeners) {
		if (Listener.Callback) {
			Listener.Callback(Player);
		}
	}
}

void FP2PSession::HandleFrame(int64_t From, const Value& Frame)
{
	if (bClosed || !Frame.IsArray() || !Frame.At(0).IsString()) {
		return;
	}
	const std::string& Kind = Frame.At(0).AsString();
	std::shared_ptr<FP2PSession> Self = shared_from_this(); // a listener may drop the session

	if (bIsHost) {
		// client -> host
		if (Kind == "m" && Frame.Size() == 3) {
			EmitMessage(Frame.At(1).AsString(), Frame.At(2), From);
		} else if (Kind == "to" && Frame.Size() == 4) {
			const int64_t Target = Frame.At(1).AsInt();
			if (Target == MePlayer.Id) {
				EmitMessage(Frame.At(2).AsString(), Frame.At(3), From);
			} else {
				Link->SendFrame(Target, P2PSessionDetail::Frame({"m", From, Frame.At(2), Frame.At(3)}), nullptr);
			}
		} else if (Kind == "all" && Frame.Size() == 3) {
			Link->BroadcastFrame(P2PSessionDetail::Frame({"m", From, Frame.At(1), Frame.At(2)}), From, nullptr);
			EmitMessage(Frame.At(1).AsString(), Frame.At(2), From);
		} else if (Kind == "resync") {
			// That player missed a change: it gets the whole state again.
			Link->SendFrame(From, P2PSessionDetail::Frame({"s", Version, *SharedState}), nullptr);
		}
		return;
	}

	// host -> client
	if (From != HostId) {
		return;
	}
	if (Kind == "m" && Frame.Size() == 4) {
		EmitMessage(Frame.At(2).AsString(), Frame.At(3), Frame.At(1).AsInt());
	} else if (Kind == "s" && Frame.Size() == 3) {
		Version = Frame.At(1).AsInt();
		SharedState = std::make_shared<Value>(Frame.At(2));
		EmitState(nullptr);
	} else if (Kind == "d" && Frame.Size() == 3) {
		if (Frame.At(1).AsInt() != Version + 1) {
			// Missed one (or this one is old): ask the host for the whole state, at most once a second.
			const double Now = Link->Now();
			if (Now - LastResyncAt >= 1.0) {
				LastResyncAt = Now;
				Link->SendFrame(HostId, P2PSessionDetail::Frame({"resync"}), nullptr);
			}
			return;
		}
		Version = Frame.At(1).AsInt();
		P2P::MergePatchInto(MutableState(), Frame.At(2));
		EmitState(&Frame.At(2));
	}
}

// ---- messages ----

bool FP2PSession::CheckMessage(const char* Call, const std::string& Type, const Value& Data, std::string* Error) const
{
	if (Type.empty()) {
		P2PSessionDetail::SetError(Error, std::string(Call) + ": the message type must be a non-empty string, for example " + Call + "(\"move\", data).");
		return false;
	}
	const size_t Bytes = Json::Write(Data).size();
	if (Bytes > P2P::MessageMaxBytes) {
		P2PSessionDetail::SetError(Error, std::string(Call) + ": the \"" + Type + "\" message is " + std::to_string(Bytes) + " bytes as JSON; the limit is " + std::to_string(P2P::MessageMaxBytes) + " (48 KB). Send less, or split it up.");
		return false;
	}
	return true;
}

bool FP2PSession::Send(const std::string& Type, const Value& Data, std::string* Error)
{
	if (!CheckMessage("Send", Type, Data, Error)) {
		return false;
	}
	if (bClosed) {
		return true;
	}
	if (bIsHost) {
		std::shared_ptr<FP2PSession> Self = shared_from_this();
		EmitMessage(Type, Data, MePlayer.Id);
		return true;
	}
	if (!bReconnecting) {
		return Link->SendFrame(HostId, P2PSessionDetail::Frame({"m", Type, Data}), Error);
	}
	return true;
}

bool FP2PSession::SendTo(int64_t PlayerId, const std::string& Type, const Value& Data, std::string* Error)
{
	if (!CheckMessage("SendTo", Type, Data, Error)) {
		return false;
	}
	if (bClosed) {
		return true;
	}
	if (PlayerId == MePlayer.Id) {
		std::shared_ptr<FP2PSession> Self = shared_from_this();
		EmitMessage(Type, Data, MePlayer.Id);
		return true;
	}
	if (bIsHost) {
		return Link->SendFrame(PlayerId, P2PSessionDetail::Frame({"m", MePlayer.Id, Type, Data}), Error);
	}
	if (!bReconnecting) {
		return Link->SendFrame(HostId, P2PSessionDetail::Frame({"to", PlayerId, Type, Data}), Error);
	}
	return true;
}

bool FP2PSession::Broadcast(const std::string& Type, const Value& Data, std::string* Error)
{
	if (!CheckMessage("Broadcast", Type, Data, Error)) {
		return false;
	}
	if (bClosed) {
		return true;
	}
	if (bIsHost) {
		return Link->BroadcastFrame(P2PSessionDetail::Frame({"m", MePlayer.Id, Type, Data}), 0, Error);
	}
	if (!bReconnecting) {
		return Link->SendFrame(HostId, P2PSessionDetail::Frame({"all", Type, Data}), Error);
	}
	return true;
}

// ---- host only ----

bool FP2PSession::CheckHost(const char* What, std::string* Error) const
{
	if (bClosed) {
		P2PSessionDetail::SetError(Error, std::string("This session is closed, so nobody can ") + What + ".");
		return false;
	}
	if (!bIsHost) {
		P2PSessionDetail::SetError(Error, std::string("Only the host can ") + What + ". Check IsHost first, or send the host a message and let it do it.");
		return false;
	}
	return true;
}

bool FP2PSession::SetState(const Value& NewState, std::string* Error)
{
	if (!CheckHost("set the state", Error)) {
		return false;
	}
	if (!NewState.IsObject()) {
		P2PSessionDetail::SetError(Error, "SetState: the state must be a JSON object, for example {\"score\":0}.");
		return false;
	}
	const size_t Bytes = Json::Write(NewState).size();
	if (Bytes > P2P::MessageMaxBytes) {
		P2PSessionDetail::SetError(Error, "SetState: the state is " + std::to_string(Bytes) + " bytes as JSON; the limit is " + std::to_string(P2P::MessageMaxBytes) + " (48 KB). Keep less in the shared state.");
		return false;
	}
	SharedState = std::make_shared<Value>(NewState);
	StateBytesBound = Bytes;
	++Version;
	Link->BroadcastFrame(P2PSessionDetail::Frame({"s", Version, *SharedState}), 0, nullptr);
	std::shared_ptr<FP2PSession> Self = shared_from_this();
	EmitState(nullptr);
	return true;
}

bool FP2PSession::UpdateState(const Value& Patch, std::string* Error)
{
	if (!CheckHost("change the state", Error)) {
		return false;
	}
	if (!Patch.IsObject()) {
		P2PSessionDetail::SetError(Error, "UpdateState: the change must be a JSON object holding the keys to change, for example {\"score\":3}. Use SetState to replace the whole state.");
		return false;
	}
	// A merged state is never longer than the state and the patch together, so while that sum
	// fits, the patch is applied in place and the whole state is neither copied nor measured.
	const size_t PatchBytes = Json::Write(Patch).size();
	if (StateBytesBound + PatchBytes <= P2P::MessageMaxBytes) {
		P2P::MergePatchInto(MutableState(), Patch);
		StateBytesBound += PatchBytes;
	} else {
		Value Merged = P2P::MergePatch(*SharedState, Patch);
		const size_t Bytes = Json::Write(Merged).size();
		if (Bytes > P2P::MessageMaxBytes) {
			P2PSessionDetail::SetError(Error, "UpdateState: the state would be " + std::to_string(Bytes) + " bytes as JSON; the limit is " + std::to_string(P2P::MessageMaxBytes) + " (48 KB). Keep less in the shared state.");
			return false;
		}
		SharedState = std::make_shared<Value>(std::move(Merged));
		StateBytesBound = Bytes;
	}
	++Version;
	if (!Link->BroadcastFrame(P2PSessionDetail::Frame({"d", Version, Patch}), 0, nullptr)) {
		// (A patch too long for one frame, for example one that removes very many keys: the whole state fits.)
		Link->BroadcastFrame(P2PSessionDetail::Frame({"s", Version, *SharedState}), 0, nullptr);
	}
	std::shared_ptr<FP2PSession> Self = shared_from_this();
	EmitState(&Patch);
	return true;
}

bool FP2PSession::Lock(std::string* Error)
{
	if (!CheckHost("lock the room", Error)) {
		return false;
	}
	Link->Lock();
	return true;
}

bool FP2PSession::Kick(int64_t PlayerId, const std::string& Reason, std::string* Error)
{
	if (!CheckHost("kick a player", Error)) {
		return false;
	}
	if (PlayerId == MePlayer.Id) {
		P2PSessionDetail::SetError(Error, "Kick: the host cannot kick itself. Use Leave.");
		return false;
	}
	Link->Kick(PlayerId, Reason);
	return true;
}

bool FP2PSession::End(const Value& Results, const Value& Metadata, std::string* Error)
{
	if (!CheckHost("end the session", Error)) {
		return false;
	}
	if (!Results.IsNull() && !Results.IsArray()) {
		P2PSessionDetail::SetError(Error, "End: the results must be a list, one entry for each player: [{\"userId\":1,\"score\":10,\"place\":1}].");
		return false;
	}
	Link->End(Results.IsArray() ? Results : Value::MakeArray(), Metadata);
	return true;
}

void FP2PSession::Leave()
{
	if (bClosed) {
		return;
	}
	Link->Leave(); // the link reports closed 'left'
}

} // namespace GameFuseMP
