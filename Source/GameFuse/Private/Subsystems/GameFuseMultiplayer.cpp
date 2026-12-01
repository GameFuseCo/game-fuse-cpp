/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "Subsystems/GameFuseMultiplayer.h"

#include "Engine/GameInstance.h"

#include "Library/GameFuseLog.h"
#include "Multiplayer/Core/GFMPClient.h"
#include "Multiplayer/Core/GFMPJson.h"
#include "Multiplayer/GameFuseMultiplayerPlatform.h"
#include "Subsystems/GameFuseManager.h"
#include "Subsystems/GameFuseUser.h"

namespace GameFuseMultiplayerDetail {

FGFMultiplayerError ToError(const GameFuseMP::FError& Error)
{
	FGFMultiplayerError Result;
	Result.Message = GameFuseMPUnreal::ToFString(Error.Message);
	Result.Code = GameFuseMPUnreal::ToFString(Error.Code);
	Result.Status = Error.Status;
	return Result;
}

GameFuseMP::Value ToOptions(const TSharedPtr<FJsonObject>& Options)
{
	if (!Options.IsValid()) {
		return GameFuseMP::Value::MakeObject();
	}
	return GameFuseMPUnreal::FromJsonValue(MakeShared<FJsonValueObject>(Options));
}

} // namespace GameFuseMultiplayerDetail

#pragma region Subsystem

void UGameFuseMultiplayer::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency(UGameFuseManager::StaticClass());
	Collection.InitializeDependency(UGameFuseUser::StaticClass());
}

void UGameFuseMultiplayer::Deinitialize()
{
	// Leave on purpose rather than leave seats held for players who are gone.
	TArray<TObjectPtr<UGameFuseRoom>> Rooms = OpenRooms;
	OpenRooms.Empty();
	for (UGameFuseRoom* Room : Rooms) {
		if (Room) {
			Room->OnClosedInternal.RemoveAll(this);
			Room->Leave();
		}
	}
	Client.reset();
	Super::Deinitialize();
}

#pragma endregion

#pragma region Settings

void UGameFuseMultiplayer::SetApiUrl(const FString& InApiUrl)
{
	ApiUrl = InApiUrl;
}

FString UGameFuseMultiplayer::GetApiUrl() const
{
	return ApiUrl;
}

void UGameFuseMultiplayer::SetGame(int32 InGameId, const FString& InGameToken)
{
	GameIdOverride = InGameId;
	GameTokenOverride = InGameToken;
}

void UGameFuseMultiplayer::SetAutoReconnect(bool bInAutoReconnect)
{
	bAutoReconnect = bInAutoReconnect;
	if (Client) {
		Client->SetAutoReconnect(bInAutoReconnect);
	}
}

void UGameFuseMultiplayer::SetClientVersion(const FString& InClientVersion)
{
	ClientVersion = InClientVersion;
	Client.reset(); // made again with the new version on next use (the sign-in carries over)
}

GameFuseMP::FClient* UGameFuseMultiplayer::GetClient()
{
	int32 GameId = GameIdOverride;
	FString GameToken = GameTokenOverride;
	if (GameId == 0) {
		if (UGameFuseManager* Manager = GetGameInstance()->GetSubsystem<UGameFuseManager>()) {
			GameId = Manager->GetGameId();
			GameToken = Manager->GetGameToken();
		}
	}
	if (!Client || ClientGameId != GameId || ClientGameToken != GameToken || ClientApiUrl != ApiUrl) {
		// Carry the sign-in over to the new client.
		std::string Token;
		bool bWasGuest = false;
		const int32 PreviousGameId = ClientGameId;
		if (Client) {
			Token = Client->Token();
			bWasGuest = Client->IsGuest();
		}
		GameFuseMP::FClientConfig Config;
		Config.ApiUrl = GameFuseMPUnreal::ToStd(ApiUrl);
		Config.GameId = GameId;
		Config.GameToken = GameFuseMPUnreal::ToStd(GameToken);
		Config.bAutoReconnect = bAutoReconnect;
		Config.ClientVersion = GameFuseMPUnreal::ToStd(ClientVersion);
		Client = GameFuseMP::FClient::Create(Config, GameFuseMPUnreal::MakeUnrealPlatform());
		ClientGameId = GameId;
		ClientGameToken = GameToken;
		ClientApiUrl = ApiUrl;
		// A guest belongs to one game, so only a signed-in player's token carries over to another game.
		if (!Token.empty() && (!bWasGuest || PreviousGameId == GameId)) {
			Client->UseToken(Token);
		}
	}
	return Client.get();
}

#pragma endregion

#pragma region Signing in

bool UGameFuseMultiplayer::IsSignedIn() const
{
	return Client && Client->IsSignedIn();
}

void UGameFuseMultiplayer::SignInAsGuest(FGFMultiplayerCallback Callback)
{
	TWeakObjectPtr<UGameFuseMultiplayer> Weak(this);
	GetClient()->SignInAsGuest([Weak, Callback](const GameFuseMP::FError& Error) {
		if (!Weak.IsValid()) {
			return;
		}
		if (Error.IsSet()) {
			UE_LOG(LogGameFuse, Error, TEXT("Multiplayer guest sign-in failed: %s"), *GameFuseMPUnreal::ToFString(Error.Message));
		}
		Callback.ExecuteIfBound(!Error.IsSet(), GameFuseMultiplayerDetail::ToError(Error));
	});
}

void UGameFuseMultiplayer::BP_SignInAsGuest(const FBP_GFMultiplayerCallback& Callback)
{
	SignInAsGuest(FGFMultiplayerCallback::CreateLambda([Callback](bool bSuccess, const FGFMultiplayerError& Error) {
		Callback.ExecuteIfBound(bSuccess, Error);
	}));
}

bool UGameFuseMultiplayer::UseGameFuseUserToken()
{
	UGameFuseUser* User = GetGameInstance()->GetSubsystem<UGameFuseUser>();
	if (!User || !User->IsSignedIn() || User->GetAuthenticationToken().IsEmpty()) {
		UE_LOG(LogGameFuse, Warning, TEXT("UseGameFuseUserToken: no GameFuse user is signed in. Sign in with UGameFuseUser first, or use SignInAsGuest."));
		return false;
	}
	UseToken(User->GetAuthenticationToken());
	return true;
}

void UGameFuseMultiplayer::UseToken(const FString& AuthenticationToken)
{
	GetClient()->UseToken(GameFuseMPUnreal::ToStd(AuthenticationToken));
}

#pragma endregion

#pragma region Joining

bool UGameFuseMultiplayer::ParseOptions(const FString& OptionsJson, GameFuseMP::Value& OutOptions, FGFMultiplayerError& OutError)
{
	OutOptions = GameFuseMP::Value::MakeObject();
	if (OptionsJson.TrimStartAndEnd().IsEmpty()) {
		return true;
	}
	std::string Problem;
	GameFuseMP::Value Parsed;
	if (!GameFuseMP::Json::Parse(GameFuseMPUnreal::ToStd(OptionsJson), Parsed, &Problem) || !Parsed.IsObject()) {
		OutError.Message = TEXT("The join options must be a JSON object, for example {\"clientVersion\":\"1\"}. ") + GameFuseMPUnreal::ToFString(Problem);
		return false;
	}
	OutOptions = Parsed;
	return true;
}

FGFMultiplayerJoinCallback UGameFuseMultiplayer::FromBlueprint(const FBP_GFMultiplayerJoinCallback& Callback)
{
	return FGFMultiplayerJoinCallback::CreateLambda([Callback](bool bSuccess, UGameFuseRoom* Room, const FGFMultiplayerError& Error) {
		Callback.ExecuteIfBound(bSuccess, Room, Error);
	});
}

void UGameFuseMultiplayer::Join(int32 Mode, const FString& Argument, const GameFuseMP::Value& Options, FGFMultiplayerJoinCallback Callback)
{
	TWeakObjectPtr<UGameFuseMultiplayer> Weak(this);
	auto Done = [Weak, Callback](std::shared_ptr<GameFuseMP::FRoom> Room, const GameFuseMP::FError& Error) {
		if (UGameFuseMultiplayer* Self = Weak.Get()) {
			Self->HandleJoined(Room, Error, Callback);
		}
	};
	const std::string Text = GameFuseMPUnreal::ToStd(Argument);
	GameFuseMP::FClient* Core = GetClient();
	switch (Mode) {
		case 0:
			Core->JoinQueue(Text, Options, Done);
			break;
		case 1:
			Core->CreateRoom(Text, Options, Done);
			break;
		default:
			Core->JoinRoom(Text, Options, Done);
			break;
	}
}

void UGameFuseMultiplayer::JoinQueue(const FString& Queue, const TSharedPtr<FJsonObject>& Options, FGFMultiplayerJoinCallback Callback)
{
	Join(0, Queue, GameFuseMultiplayerDetail::ToOptions(Options), Callback);
}

void UGameFuseMultiplayer::BP_JoinQueue(const FString& Queue, const FString& OptionsJson, const FBP_GFMultiplayerJoinCallback& Callback)
{
	GameFuseMP::Value Options;
	FGFMultiplayerError Error;
	if (!ParseOptions(OptionsJson, Options, Error)) {
		Callback.ExecuteIfBound(false, nullptr, Error);
		return;
	}
	Join(0, Queue, Options, FromBlueprint(Callback));
}

void UGameFuseMultiplayer::CreateRoom(const FString& GameMode, const TSharedPtr<FJsonObject>& Options, FGFMultiplayerJoinCallback Callback)
{
	Join(1, GameMode, GameFuseMultiplayerDetail::ToOptions(Options), Callback);
}

void UGameFuseMultiplayer::BP_CreateRoom(const FString& GameMode, const FString& OptionsJson, const FBP_GFMultiplayerJoinCallback& Callback)
{
	GameFuseMP::Value Options;
	FGFMultiplayerError Error;
	if (!ParseOptions(OptionsJson, Options, Error)) {
		Callback.ExecuteIfBound(false, nullptr, Error);
		return;
	}
	Join(1, GameMode, Options, FromBlueprint(Callback));
}

void UGameFuseMultiplayer::JoinRoom(const FString& Code, const TSharedPtr<FJsonObject>& Options, FGFMultiplayerJoinCallback Callback)
{
	Join(2, Code, GameFuseMultiplayerDetail::ToOptions(Options), Callback);
}

void UGameFuseMultiplayer::BP_JoinRoom(const FString& Code, const FString& OptionsJson, const FBP_GFMultiplayerJoinCallback& Callback)
{
	GameFuseMP::Value Options;
	FGFMultiplayerError Error;
	if (!ParseOptions(OptionsJson, Options, Error)) {
		Callback.ExecuteIfBound(false, nullptr, Error);
		return;
	}
	Join(2, Code, Options, FromBlueprint(Callback));
}

void UGameFuseMultiplayer::LeaveQueue()
{
	if (Client) {
		Client->LeaveQueue();
	}
}

void UGameFuseMultiplayer::Resume(FGFMultiplayerJoinCallback Callback)
{
	TWeakObjectPtr<UGameFuseMultiplayer> Weak(this);
	GetClient()->Resume([Weak, Callback](std::shared_ptr<GameFuseMP::FRoom> Room, const GameFuseMP::FError& Error) {
		if (UGameFuseMultiplayer* Self = Weak.Get()) {
			Self->HandleJoined(Room, Error, Callback);
		}
	});
}

void UGameFuseMultiplayer::BP_Resume(const FBP_GFMultiplayerJoinCallback& Callback)
{
	Resume(FromBlueprint(Callback));
}

TArray<UGameFuseRoom*> UGameFuseMultiplayer::GetOpenRooms() const
{
	TArray<UGameFuseRoom*> Rooms;
	for (UGameFuseRoom* Room : OpenRooms) {
		if (Room) {
			Rooms.Add(Room);
		}
	}
	return Rooms;
}

void UGameFuseMultiplayer::HandleJoined(const std::shared_ptr<GameFuseMP::FRoom>& Room, const GameFuseMP::FError& Error, FGFMultiplayerJoinCallback Callback)
{
	if (!Room) {
		if (Error.IsSet()) {
			UE_LOG(LogGameFuse, Warning, TEXT("Multiplayer join failed: %s"), *GameFuseMPUnreal::ToFString(Error.Message));
		}
		Callback.ExecuteIfBound(false, nullptr, GameFuseMultiplayerDetail::ToError(Error));
		return;
	}
	UGameFuseRoom* Wrapped = AdoptRoom(Room);
	UE_LOG(LogGameFuse, Log, TEXT("Joined multiplayer room %s as seat %d"), *Wrapped->GetCode(), Wrapped->GetMe().Seat);
	Callback.ExecuteIfBound(true, Wrapped, FGFMultiplayerError());
}

UGameFuseRoom* UGameFuseMultiplayer::AdoptRoom(const std::shared_ptr<GameFuseMP::FRoom>& Room)
{
	UGameFuseRoom* Wrapped = NewObject<UGameFuseRoom>(this);
	Wrapped->Init(Room);
	Wrapped->OnClosedInternal.AddUObject(this, &UGameFuseMultiplayer::HandleRoomClosed);
	OpenRooms.Add(Wrapped);
	return Wrapped;
}

void UGameFuseMultiplayer::HandleRoomClosed(UGameFuseRoom* Room)
{
	OpenRooms.Remove(Room);
}

#pragma endregion
