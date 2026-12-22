/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "Objects/GameFuseRoom.h"

#include "Library/GameFuseLog.h"
#include "Multiplayer/Core/GFMPJson.h"
#include "Multiplayer/Core/GFMPRoom.h"
#include "Multiplayer/GameFuseMultiplayerPlatform.h"

namespace GameFuseRoomDetail {

const int32 HeldMessagesMax = 200;

FGFMultiplayerPlayer ToPlayer(const GameFuseMP::FPlayer& Player)
{
	FGFMultiplayerPlayer Result;
	Result.Id = static_cast<int64>(Player.Id);
	Result.Name = GameFuseMPUnreal::ToFString(Player.Name);
	Result.Seat = Player.Seat;
	Result.bConnected = Player.bConnected;
	return Result;
}

TArray<FGFMultiplayerPlayer> ToPlayers(const std::vector<GameFuseMP::FPlayer>& Players)
{
	TArray<FGFMultiplayerPlayer> Result;
	for (const GameFuseMP::FPlayer& Player : Players) {
		Result.Add(ToPlayer(Player));
	}
	return Result;
}

} // namespace GameFuseRoomDetail

void UGameFuseRoom::Init(std::shared_ptr<GameFuseMP::FRoom> InRoom)
{
	Room = MoveTemp(InRoom);
	if (!Room) {
		return;
	}
	TWeakObjectPtr<UGameFuseRoom> Weak(this);

	// The core hands over anything it kept before this listener existed.
	Room->OnMessage([Weak](const std::string& Type, const GameFuseMP::Value& Data) {
		UGameFuseRoom* Self = Weak.Get();
		if (!Self) {
			return;
		}
		FGFHeldRoomMessage Message;
		Message.Type = GameFuseMPUnreal::ToFString(Type);
		Message.DataJson = GameFuseMPUnreal::ToFString(GameFuseMP::Json::Write(Data));
		Message.Data = GameFuseMPUnreal::ToJsonValue(Data);
		if (Self->HasMessageListeners() && Self->HeldMessages.Num() == 0) {
			Self->DeliverMessage(Message);
			return;
		}
		// Nothing bound yet: keep it until something is.
		if (Self->HeldMessages.Num() < GameFuseRoomDetail::HeldMessagesMax) {
			Self->HeldMessages.Add(MoveTemp(Message));
		}
		if (!Self->FlushTicker.IsValid()) {
			Self->FlushTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(Self, &UGameFuseRoom::FlushHeldMessages));
		}
	});
	Room->OnPlayers([Weak](const std::vector<GameFuseMP::FPlayer>& Players) {
		if (UGameFuseRoom* Self = Weak.Get()) {
			const TArray<FGFMultiplayerPlayer> List = GameFuseRoomDetail::ToPlayers(Players);
			Self->OnPlayersNative.Broadcast(List);
			Self->OnPlayers.Broadcast(List);
		}
	});
	Room->OnReconnecting([Weak]() {
		if (UGameFuseRoom* Self = Weak.Get()) {
			Self->OnReconnectingNative.Broadcast();
			Self->OnReconnecting.Broadcast();
		}
	});
	Room->OnReconnected([Weak]() {
		if (UGameFuseRoom* Self = Weak.Get()) {
			Self->OnReconnectedNative.Broadcast();
			Self->OnReconnected.Broadcast();
		}
	});
	Room->OnClosed([Weak](const std::string& Reason, const std::string& Detail) {
		UGameFuseRoom* Self = Weak.Get();
		if (!Self) {
			return;
		}
		Self->FlushHeldMessages(0.0f); // deliver what can be delivered first
		UE_LOG(LogGameFuse, Log, TEXT("Multiplayer room %s closed: %s"), *Self->GetCode(), *GameFuseMPUnreal::ToFString(Reason));
		const FString ReasonText = GameFuseMPUnreal::ToFString(Reason);
		const FString DetailText = GameFuseMPUnreal::ToFString(Detail);
		Self->OnClosedNative.Broadcast(ReasonText, DetailText);
		Self->OnClosed.Broadcast(ReasonText, DetailText);
		Self->OnClosedInternal.Broadcast(Self);
	});
}

void UGameFuseRoom::BeginDestroy()
{
	StopFlushTicker();
	// Releasing the core room leaves on purpose if it is still open.
	Room.reset();
	Super::BeginDestroy();
}

bool UGameFuseRoom::HasMessageListeners() const
{
	return OnMessage.IsBound() || OnMessageNative.IsBound();
}

void UGameFuseRoom::DeliverMessage(const FGFHeldRoomMessage& Message)
{
	OnMessageNative.Broadcast(Message.Type, Message.Data);
	OnMessage.Broadcast(Message.Type, Message.DataJson);
}

bool UGameFuseRoom::FlushHeldMessages(float /*DeltaTime*/)
{
	if (HeldMessages.Num() == 0) {
		StopFlushTicker();
		return false;
	}
	if (!HasMessageListeners()) {
		return true; // keep checking each frame
	}
	TArray<FGFHeldRoomMessage> Held = MoveTemp(HeldMessages);
	HeldMessages.Reset();
	for (const FGFHeldRoomMessage& Message : Held) {
		DeliverMessage(Message);
	}
	StopFlushTicker();
	return false;
}

void UGameFuseRoom::StopFlushTicker()
{
	if (FlushTicker.IsValid()) {
		FTSTicker::GetCoreTicker().RemoveTicker(FlushTicker);
		FlushTicker.Reset();
	}
}

FString UGameFuseRoom::GetCode() const
{
	return Room ? GameFuseMPUnreal::ToFString(Room->Code()) : FString();
}

FGFMultiplayerPlayer UGameFuseRoom::GetMe() const
{
	return Room ? GameFuseRoomDetail::ToPlayer(Room->Me()) : FGFMultiplayerPlayer();
}

TArray<FGFMultiplayerPlayer> UGameFuseRoom::GetPlayers() const
{
	return Room ? GameFuseRoomDetail::ToPlayers(Room->Players()) : TArray<FGFMultiplayerPlayer>();
}

int32 UGameFuseRoom::GetReconnectSeconds() const
{
	return Room ? Room->ReconnectSeconds() : 0;
}

bool UGameFuseRoom::IsReconnecting() const
{
	return Room && Room->IsReconnecting();
}

bool UGameFuseRoom::IsClosed() const
{
	return !Room || Room->IsClosed();
}

bool UGameFuseRoom::SendJson(const FString& Type, const FString& DataJson)
{
	GameFuseMP::Value Data;
	const std::string Text = GameFuseMPUnreal::ToStd(DataJson);
	std::string Problem;
	if (!DataJson.TrimStartAndEnd().IsEmpty() && !GameFuseMP::Json::Parse(Text, Data, &Problem)) {
		UE_LOG(LogGameFuse, Error, TEXT("Send (JSON) \"%s\": the data is not valid JSON (%s)"), *Type, *GameFuseMPUnreal::ToFString(Problem));
		return false;
	}
	if (!Room) {
		return false;
	}
	std::string Error;
	if (!Room->Send(GameFuseMPUnreal::ToStd(Type), Data, &Error)) {
		UE_LOG(LogGameFuse, Error, TEXT("%s"), *GameFuseMPUnreal::ToFString(Error));
		return false;
	}
	return true;
}

bool UGameFuseRoom::Send(const FString& Type, const TSharedPtr<FJsonValue>& Data)
{
	if (!Room) {
		return false;
	}
	std::string Error;
	if (!Room->Send(GameFuseMPUnreal::ToStd(Type), GameFuseMPUnreal::FromJsonValue(Data), &Error)) {
		UE_LOG(LogGameFuse, Error, TEXT("%s"), *GameFuseMPUnreal::ToFString(Error));
		return false;
	}
	return true;
}

bool UGameFuseRoom::SendObject(const FString& Type, const TSharedPtr<FJsonObject>& Data)
{
	TSharedPtr<FJsonValue> Value;
	if (Data.IsValid()) {
		Value = MakeShared<FJsonValueObject>(Data);
	}
	return Send(Type, Value);
}

void UGameFuseRoom::Leave()
{
	if (Room) {
		Room->Leave();
	}
}
