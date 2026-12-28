/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "Objects/GameFuseP2PSession.h"

#include "Library/GameFuseLog.h"
#include "Multiplayer/Core/GFMPJson.h"
#include "Multiplayer/Core/GFP2PSession.h"
#include "Multiplayer/GameFuseMultiplayerPlatform.h"

namespace GameFuseP2PSessionDetail {

// The kinds of event (FHeldEvent::Kind).
const int32 KindPlayers = 0;
const int32 KindHost = 1;
const int32 KindMessage = 2;
const int32 KindState = 3;
const int32 KindRound = 4;
const int32 KindClosed = 5;

const int32 HeldMessagesMax = 200;

FString ToJsonText(const GameFuseMP::Value& InValue)
{
	return GameFuseMPUnreal::ToFString(GameFuseMP::Json::Write(InValue));
}

TSharedPtr<FJsonObject> ToJsonObject(const GameFuseMP::Value& InValue)
{
	if (!InValue.IsObject()) {
		return nullptr;
	}
	const TSharedPtr<FJsonValue> Converted = GameFuseMPUnreal::ToJsonValue(InValue);
	return Converted.IsValid() && Converted->Type == EJson::Object ? Converted->AsObject() : nullptr;
}

FGFP2PPlayer ToPlayer(const GameFuseMP::FP2PPlayer& Player)
{
	FGFP2PPlayer Result;
	Result.Id = static_cast<int64>(Player.Id);
	Result.Name = GameFuseMPUnreal::ToFString(Player.Name);
	Result.Seat = Player.Seat;
	Result.bConnected = Player.bConnected;
	const GameFuseMP::Value Options = Player.Options.IsObject() ? Player.Options : GameFuseMP::Value::MakeObject();
	Result.OptionsJson = ToJsonText(Options);
	Result.Options = ToJsonObject(Options);
	return Result;
}

TArray<FGFP2PPlayer> ToPlayers(const std::vector<GameFuseMP::FP2PPlayer>& Players)
{
	TArray<FGFP2PPlayer> Result;
	for (const GameFuseMP::FP2PPlayer& Player : Players) {
		Result.Add(ToPlayer(Player));
	}
	return Result;
}

FGFP2PRound ToRound(const GameFuseMP::Value& Round)
{
	FGFP2PRound Result;
	if (!Round.IsObject()) {
		return Result;
	}
	Result.bHasRound = true;
	Result.MultiplayerGameRoundId = static_cast<int64>(Round.Get("multiplayerGameRoundId").AsInt());
	const GameFuseMP::Value& Ids = Round.Get("gameRoundIds");
	if (Ids.IsObject()) {
		for (size_t Index = 0; Index < Ids.Size(); ++Index) {
			const int64 PlayerId = FCString::Atoi64(*GameFuseMPUnreal::ToFString(Ids.Keys()[Index]));
			Result.GameRoundIds.Add(PlayerId, static_cast<int64>(Ids.Items()[Index].AsInt()));
		}
	}
	return Result;
}

} // namespace GameFuseP2PSessionDetail

void UGameFuseP2PSession::Init(std::shared_ptr<GameFuseMP::FP2PSession> InSession)
{
	using namespace GameFuseP2PSessionDetail;
	Session = MoveTemp(InSession);
	if (!Session) {
		return;
	}
	TWeakObjectPtr<UGameFuseP2PSession> Weak(this);

	// The core hands over what it kept before these listeners existed; Deliver keeps it again
	// until the game binds something.
	Session->OnPlayers([Weak](const std::vector<GameFuseMP::FP2PPlayer>& Players) {
		if (UGameFuseP2PSession* Self = Weak.Get()) {
			const TArray<FGFP2PPlayer> List = ToPlayers(Players);
			Self->PlayerCache.Reset();
			for (const FGFP2PPlayer& Player : List) {
				Self->PlayerCache.Add(Player.Id, Player);
			}
			Self->Deliver(KindPlayers, [Weak, List]() {
				if (UGameFuseP2PSession* Again = Weak.Get()) {
					Again->OnPlayersNative.Broadcast(List);
					Again->OnPlayers.Broadcast(List);
				}
			});
		}
	});
	Session->OnHost([Weak](const GameFuseMP::FP2PPlayer& Host, bool bIsMe) {
		if (UGameFuseP2PSession* Self = Weak.Get()) {
			const FGFP2PPlayer HostPlayer = ToPlayer(Host);
			Self->Deliver(KindHost, [Weak, HostPlayer, bIsMe]() {
				if (UGameFuseP2PSession* Again = Weak.Get()) {
					Again->OnHostNative.Broadcast(HostPlayer, bIsMe);
					Again->OnHost.Broadcast(HostPlayer, bIsMe);
				}
			});
		}
	});
	Session->OnMessage([Weak](const std::string& Type, const GameFuseMP::Value& Data, const GameFuseMP::FP2PPlayer& From) {
		if (UGameFuseP2PSession* Self = Weak.Get()) {
			const FString TypeText = GameFuseMPUnreal::ToFString(Type);
			const FGFP2PPlayer* Known = Self->PlayerCache.Find(static_cast<int64>(From.Id));
			const FGFP2PPlayer Sender = Known ? *Known : ToPlayer(From);
			// The data is converted only for what is bound: JSON text for the Blueprint event, an
			// FJsonValue for the C++ one. A game that binds one of them pays for one conversion.
			if (Self->CanFireNow(KindMessage)) {
				if (Self->OnMessageNative.IsBound()) {
					Self->OnMessageNative.Broadcast(TypeText, GameFuseMPUnreal::ToJsonValue(Data), Sender);
				}
				if (UGameFuseP2PSession* Again = Weak.Get()) {
					if (Again->OnMessage.IsBound()) {
						Again->OnMessage.Broadcast(TypeText, ToJsonText(Data), Sender);
					}
				}
				return;
			}
			// Nothing bound yet: keep the data as it is, and convert when it is handed over.
			const TSharedRef<GameFuseMP::Value> Kept = MakeShared<GameFuseMP::Value>(Data);
			Self->Deliver(KindMessage, [Weak, TypeText, Kept, Sender]() {
				if (UGameFuseP2PSession* Again = Weak.Get()) {
					if (Again->OnMessageNative.IsBound()) {
						Again->OnMessageNative.Broadcast(TypeText, GameFuseMPUnreal::ToJsonValue(*Kept), Sender);
					}
					if (Again->OnMessage.IsBound()) {
						Again->OnMessage.Broadcast(TypeText, ToJsonText(*Kept), Sender);
					}
				}
			});
		}
	});
	Session->OnState([Weak](const GameFuseMP::Value& State, const GameFuseMP::Value* Patch) {
		if (UGameFuseP2PSession* Self = Weak.Get()) {
			// The state changed: what Get State handed out before is out of date.
			Self->bCachedState = false;
			Self->bCachedStateJson = false;
			Self->CachedState.Reset();
			Self->CachedStateJson.Reset();
			if (!Self->CanFireNow(KindState)) {
				// (Nothing bound yet: Deliver keeps one event that reads the state when it is handed over.)
				Self->Deliver(KindState, []() {});
				return;
			}
			// Converted only for what is bound, and the whole state at most once for each change.
			if (Self->OnStateNative.IsBound()) {
				TSharedPtr<FJsonObject> StateObject = ToJsonObject(State);
				if (!StateObject.IsValid()) {
					StateObject = MakeShared<FJsonObject>();
				}
				if (&State == &Self->Session->State()) {
					Self->CachedState = StateObject;
					Self->bCachedState = true;
				}
				Self->OnStateNative.Broadcast(StateObject, Patch ? ToJsonObject(*Patch) : nullptr);
			}
			if (UGameFuseP2PSession* Again = Weak.Get()) {
				if (Again->OnState.IsBound()) {
					Again->OnState.Broadcast(ToJsonText(State), Patch ? ToJsonText(*Patch) : FString());
				}
			}
		}
	});
	Session->OnRound([Weak](const GameFuseMP::Value& Round) {
		if (UGameFuseP2PSession* Self = Weak.Get()) {
			const FGFP2PRound Converted = ToRound(Round);
			Self->Deliver(KindRound, [Weak, Converted]() {
				if (UGameFuseP2PSession* Again = Weak.Get()) {
					Again->OnRoundNative.Broadcast(Converted);
					Again->OnRound.Broadcast(Converted);
				}
			});
		}
	});
	Session->OnCallFailed([Weak](const std::string& Call, const std::string& Error) {
		UGameFuseP2PSession* Self = Weak.Get();
		if (!Self) {
			return;
		}
		// Lock, Kick and End return true when the call is on its way; this is how the game hears it did not arrive.
		const FString ErrorText = GameFuseMPUnreal::ToFString(Error);
		if (Call == "end") {
			Self->LastError = ErrorText;
		} else {
			Self->LastError = FString::Printf(TEXT("%s did not go through: %s"), Call == "lock" ? TEXT("Lock") : TEXT("Kick"), *ErrorText);
		}
		UE_LOG(LogGameFuse, Warning, TEXT("P2P session %s: %s"), *Self->GetCode(), *Self->LastError);
		if (Call == "end") {
			const FString Said = Self->LastError;
			Self->OnEndFailedNative.Broadcast(Said);
			if (UGameFuseP2PSession* Again = Weak.Get()) {
				Again->OnEndFailed.Broadcast(Said);
			}
		}
	});
	Session->OnConnectFailed([Weak](const GameFuseMP::FP2PPlayer& Player) {
		UGameFuseP2PSession* Self = Weak.Get();
		if (!Self) {
			return;
		}
		const FGFP2PPlayer Stuck = ToPlayer(Player);
		UE_LOG(LogGameFuse, Warning, TEXT("P2P session %s: player %lld (%s) was matched but could not connect to the host."), *Self->GetCode(), Stuck.Id, *Stuck.Name);
		Self->OnConnectFailedNative.Broadcast(Stuck);
		if (UGameFuseP2PSession* Again = Weak.Get()) {
			Again->OnConnectFailed.Broadcast(Stuck);
		}
	});
	Session->OnReconnecting([Weak]() {
		if (UGameFuseP2PSession* Self = Weak.Get()) {
			Self->OnReconnectingNative.Broadcast();
			Self->OnReconnecting.Broadcast();
		}
	});
	Session->OnReconnected([Weak]() {
		if (UGameFuseP2PSession* Self = Weak.Get()) {
			Self->OnReconnectedNative.Broadcast();
			Self->OnReconnected.Broadcast();
		}
	});
	Session->OnClosed([Weak](const std::string& Reason, const std::string& Detail) {
		UGameFuseP2PSession* Self = Weak.Get();
		if (!Self) {
			return;
		}
		const FString ReasonText = GameFuseMPUnreal::ToFString(Reason);
		const FString DetailText = GameFuseMPUnreal::ToFString(Detail);
		UE_LOG(LogGameFuse, Log, TEXT("P2P session %s closed: %s"), *Self->GetCode(), *ReasonText);
		Self->FlushHeldEvents(0.0f); // deliver what can be delivered first
		Self->Deliver(KindClosed, [Weak, ReasonText, DetailText]() {
			if (UGameFuseP2PSession* Again = Weak.Get()) {
				Again->OnClosedNative.Broadcast(ReasonText, DetailText);
				Again->OnClosed.Broadcast(ReasonText, DetailText);
			}
		});
		Self->OnClosedInternal.Broadcast(Self);
	});
}

void UGameFuseP2PSession::BeginDestroy()
{
	StopFlushTicker();
	HeldEvents.Empty();
	// Releasing the core session leaves on purpose if it is still open.
	Session.reset();
	Super::BeginDestroy();
}

#pragma region Held events

bool UGameFuseP2PSession::HasListener(int32 Kind) const
{
	using namespace GameFuseP2PSessionDetail;
	switch (Kind) {
		case KindPlayers:
			return OnPlayers.IsBound() || OnPlayersNative.IsBound();
		case KindHost:
			return OnHost.IsBound() || OnHostNative.IsBound();
		case KindMessage:
			return OnMessage.IsBound() || OnMessageNative.IsBound();
		case KindState:
			return OnState.IsBound() || OnStateNative.IsBound();
		case KindRound:
			return OnRound.IsBound() || OnRoundNative.IsBound();
		case KindClosed:
			return OnClosed.IsBound() || OnClosedNative.IsBound();
		default:
			return true;
	}
}

bool UGameFuseP2PSession::CanFireNow(int32 Kind) const
{
	for (const FHeldEvent& Held : HeldEvents) {
		if (Held.Kind == Kind) {
			return false;
		}
	}
	return HasListener(Kind);
}

void UGameFuseP2PSession::Deliver(int32 Kind, TFunction<void()> Fire)
{
	using namespace GameFuseP2PSessionDetail;
	int32 HeldOfKind = 0;
	for (const FHeldEvent& Held : HeldEvents) {
		if (Held.Kind == Kind) {
			++HeldOfKind;
		}
	}
	if (HeldOfKind == 0 && HasListener(Kind)) {
		Fire();
		return;
	}
	// Nothing bound yet: keep it until something is.
	if (Kind == KindMessage) {
		if (HeldOfKind >= HeldMessagesMax) {
			return;
		}
	} else if (HeldOfKind > 0) {
		// Only the newest counts. A first listener gets the players, the host, the round and the
		// whole state as they are when it is bound.
		HeldEvents.RemoveAll([Kind](const FHeldEvent& Held) { return Held.Kind == Kind; });
	}
	if (Kind == KindState) {
		TWeakObjectPtr<UGameFuseP2PSession> Weak(this);
		Fire = [Weak]() {
			if (UGameFuseP2PSession* Self = Weak.Get()) {
				if (Self->OnStateNative.IsBound()) {
					Self->OnStateNative.Broadcast(Self->GetState(), nullptr);
				}
				if (Self->OnState.IsBound()) {
					Self->OnState.Broadcast(Self->GetStateJson(), FString());
				}
			}
		};
	}
	FHeldEvent Held;
	Held.Kind = Kind;
	Held.Fire = MoveTemp(Fire);
	HeldEvents.Add(MoveTemp(Held));
	if (!FlushTicker.IsValid()) {
		FlushTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UGameFuseP2PSession::FlushHeldEvents));
	}
}

bool UGameFuseP2PSession::FlushHeldEvents(float /*DeltaTime*/)
{
	if (HeldEvents.Num() > 0) {
		// Which kinds have a listener now: decided once, so events of one kind stay in order.
		TArray<FHeldEvent> Ready;
		TArray<FHeldEvent> Waiting;
		for (FHeldEvent& Held : HeldEvents) {
			if (HasListener(Held.Kind)) {
				Ready.Add(MoveTemp(Held));
			} else {
				Waiting.Add(MoveTemp(Held));
			}
		}
		HeldEvents = MoveTemp(Waiting);
		for (const FHeldEvent& Held : Ready) {
			Held.Fire();
		}
	}
	if (HeldEvents.Num() == 0) {
		StopFlushTicker();
		return false;
	}
	return true; // keep checking each frame
}

void UGameFuseP2PSession::StopFlushTicker()
{
	if (FlushTicker.IsValid()) {
		FTSTicker::GetCoreTicker().RemoveTicker(FlushTicker);
		FlushTicker.Reset();
	}
}

#pragma endregion

#pragma region The session

FString UGameFuseP2PSession::GetCode() const
{
	return Session ? GameFuseMPUnreal::ToFString(Session->Code()) : FString();
}

FString UGameFuseP2PSession::GetTransport() const
{
	return Session ? GameFuseMPUnreal::ToFString(Session->Transport()) : FString();
}

FGFP2PPlayer UGameFuseP2PSession::GetMe() const
{
	return Session ? GameFuseP2PSessionDetail::ToPlayer(Session->Me()) : FGFP2PPlayer();
}

TArray<FGFP2PPlayer> UGameFuseP2PSession::GetPlayers() const
{
	return Session ? GameFuseP2PSessionDetail::ToPlayers(Session->Players()) : TArray<FGFP2PPlayer>();
}

FGFP2PPlayer UGameFuseP2PSession::GetHost() const
{
	return Session ? GameFuseP2PSessionDetail::ToPlayer(Session->Host()) : FGFP2PPlayer();
}

bool UGameFuseP2PSession::IsHost() const
{
	return Session && Session->IsHost();
}

// (Both are converted once for each state change: the state event clears what is kept here.)
FString UGameFuseP2PSession::GetStateJson() const
{
	if (!Session) {
		return FString(TEXT("{}"));
	}
	if (!bCachedStateJson) {
		CachedStateJson = GameFuseP2PSessionDetail::ToJsonText(Session->State());
		bCachedStateJson = true;
	}
	return CachedStateJson;
}

TSharedPtr<FJsonObject> UGameFuseP2PSession::GetState() const
{
	if (!Session) {
		return MakeShared<FJsonObject>();
	}
	if (!bCachedState || !CachedState.IsValid()) {
		CachedState = GameFuseP2PSessionDetail::ToJsonObject(Session->State());
		if (!CachedState.IsValid()) {
			CachedState = MakeShared<FJsonObject>();
		}
		bCachedState = true;
	}
	return CachedState;
}

FGFP2PRound UGameFuseP2PSession::GetRound() const
{
	return Session ? GameFuseP2PSessionDetail::ToRound(Session->Round()) : FGFP2PRound();
}

bool UGameFuseP2PSession::IsReconnecting() const
{
	return Session && Session->IsReconnecting();
}

bool UGameFuseP2PSession::IsClosed() const
{
	return !Session || Session->IsClosed();
}

FString UGameFuseP2PSession::GetLastError() const
{
	return LastError;
}

#pragma endregion

#pragma region Calls

bool UGameFuseP2PSession::Fail(const FString& Error)
{
	LastError = Error;
	UE_LOG(LogGameFuse, Error, TEXT("%s"), *Error);
	return false;
}

bool UGameFuseP2PSession::Done(bool bOk, const std::string& Error)
{
	if (!bOk) {
		return Fail(GameFuseMPUnreal::ToFString(Error));
	}
	LastError.Reset();
	return true;
}

bool UGameFuseP2PSession::ParseData(const TCHAR* Call, const FString& Json, bool bObject, GameFuseMP::Value& OutValue)
{
	if (Json.TrimStartAndEnd().IsEmpty()) {
		OutValue = bObject ? GameFuseMP::Value::MakeObject() : GameFuseMP::Value();
		return true;
	}
	std::string Problem;
	if (!GameFuseMP::Json::Parse(GameFuseMPUnreal::ToStd(Json), OutValue, &Problem)) {
		return Fail(FString::Printf(TEXT("%s: the text is not valid JSON (%s)."), Call, *GameFuseMPUnreal::ToFString(Problem)));
	}
	if (bObject && !OutValue.IsObject()) {
		return Fail(FString::Printf(TEXT("%s: the text must be a JSON object, for example {\"score\":3}."), Call));
	}
	return true;
}

bool UGameFuseP2PSession::SendJson(const FString& Type, const FString& DataJson)
{
	GameFuseMP::Value Data;
	if (!ParseData(TEXT("Send (JSON)"), DataJson, false, Data)) {
		return false;
	}
	if (!Session) {
		return Fail(TEXT("Send: this session was never joined."));
	}
	std::string Error;
	return Done(Session->Send(GameFuseMPUnreal::ToStd(Type), Data, &Error), Error);
}

bool UGameFuseP2PSession::SendToJson(int64 PlayerId, const FString& Type, const FString& DataJson)
{
	GameFuseMP::Value Data;
	if (!ParseData(TEXT("Send To (JSON)"), DataJson, false, Data)) {
		return false;
	}
	if (!Session) {
		return Fail(TEXT("SendTo: this session was never joined."));
	}
	std::string Error;
	return Done(Session->SendTo(PlayerId, GameFuseMPUnreal::ToStd(Type), Data, &Error), Error);
}

bool UGameFuseP2PSession::BroadcastJson(const FString& Type, const FString& DataJson)
{
	GameFuseMP::Value Data;
	if (!ParseData(TEXT("Broadcast (JSON)"), DataJson, false, Data)) {
		return false;
	}
	if (!Session) {
		return Fail(TEXT("Broadcast: this session was never joined."));
	}
	std::string Error;
	return Done(Session->Broadcast(GameFuseMPUnreal::ToStd(Type), Data, &Error), Error);
}

bool UGameFuseP2PSession::Send(const FString& Type, const TSharedPtr<FJsonValue>& Data)
{
	if (!Session) {
		return Fail(TEXT("Send: this session was never joined."));
	}
	std::string Error;
	return Done(Session->Send(GameFuseMPUnreal::ToStd(Type), GameFuseMPUnreal::FromJsonValue(Data), &Error), Error);
}

bool UGameFuseP2PSession::SendTo(int64 PlayerId, const FString& Type, const TSharedPtr<FJsonValue>& Data)
{
	if (!Session) {
		return Fail(TEXT("SendTo: this session was never joined."));
	}
	std::string Error;
	return Done(Session->SendTo(PlayerId, GameFuseMPUnreal::ToStd(Type), GameFuseMPUnreal::FromJsonValue(Data), &Error), Error);
}

bool UGameFuseP2PSession::Broadcast(const FString& Type, const TSharedPtr<FJsonValue>& Data)
{
	if (!Session) {
		return Fail(TEXT("Broadcast: this session was never joined."));
	}
	std::string Error;
	return Done(Session->Broadcast(GameFuseMPUnreal::ToStd(Type), GameFuseMPUnreal::FromJsonValue(Data), &Error), Error);
}

bool UGameFuseP2PSession::SetStateJson(const FString& StateJson)
{
	GameFuseMP::Value State;
	if (!ParseData(TEXT("Set State (JSON)"), StateJson, true, State)) {
		return false;
	}
	if (!Session) {
		return Fail(TEXT("SetState: this session was never joined."));
	}
	std::string Error;
	return Done(Session->SetState(State, &Error), Error);
}

bool UGameFuseP2PSession::UpdateStateJson(const FString& PatchJson)
{
	GameFuseMP::Value Patch;
	if (!ParseData(TEXT("Update State (JSON)"), PatchJson, true, Patch)) {
		return false;
	}
	if (!Session) {
		return Fail(TEXT("UpdateState: this session was never joined."));
	}
	std::string Error;
	return Done(Session->UpdateState(Patch, &Error), Error);
}

bool UGameFuseP2PSession::SetState(const TSharedPtr<FJsonObject>& State)
{
	if (!Session) {
		return Fail(TEXT("SetState: this session was never joined."));
	}
	const GameFuseMP::Value Converted = State.IsValid() ? GameFuseMPUnreal::FromJsonValue(MakeShared<FJsonValueObject>(State)) : GameFuseMP::Value::MakeObject();
	std::string Error;
	return Done(Session->SetState(Converted, &Error), Error);
}

bool UGameFuseP2PSession::UpdateState(const TSharedPtr<FJsonObject>& Patch)
{
	if (!Session) {
		return Fail(TEXT("UpdateState: this session was never joined."));
	}
	const GameFuseMP::Value Converted = Patch.IsValid() ? GameFuseMPUnreal::FromJsonValue(MakeShared<FJsonValueObject>(Patch)) : GameFuseMP::Value::MakeObject();
	std::string Error;
	return Done(Session->UpdateState(Converted, &Error), Error);
}

bool UGameFuseP2PSession::Lock()
{
	if (!Session) {
		return Fail(TEXT("Lock: this session was never joined."));
	}
	std::string Error;
	return Done(Session->Lock(&Error), Error);
}

bool UGameFuseP2PSession::Kick(int64 PlayerId, const FString& Reason)
{
	if (!Session) {
		return Fail(TEXT("Kick: this session was never joined."));
	}
	std::string Error;
	return Done(Session->Kick(PlayerId, GameFuseMPUnreal::ToStd(Reason), &Error), Error);
}

bool UGameFuseP2PSession::End(const TArray<FGFP2PResult>& Results, const FString& MetadataJson)
{
	GameFuseMP::Value Metadata;
	if (!ParseData(TEXT("End"), MetadataJson, false, Metadata)) {
		return false;
	}
	GameFuseMP::Value List = GameFuseMP::Value::MakeArray();
	for (const FGFP2PResult& Result : Results) {
		GameFuseMP::Value Entry = GameFuseMP::Value::MakeObject();
		Entry.Set("userId", static_cast<int64_t>(Result.UserId));
		if (Result.bHasScore) {
			Entry.Set("score", static_cast<double>(Result.Score));
		}
		if (Result.Place > 0) {
			Entry.Set("place", static_cast<int64_t>(Result.Place));
		}
		GameFuseMP::Value ResultMetadata;
		if (!ParseData(TEXT("End (a result's metadata)"), Result.MetadataJson, false, ResultMetadata)) {
			return false;
		}
		if (!ResultMetadata.IsNull()) {
			Entry.Set("metadata", ResultMetadata);
		}
		List.Push(Entry);
	}
	if (!Session) {
		return Fail(TEXT("End: this session was never joined."));
	}
	std::string Error;
	return Done(Session->End(List, Metadata, &Error), Error);
}

void UGameFuseP2PSession::Leave()
{
	if (Session) {
		Session->Leave();
	}
}

#pragma endregion
