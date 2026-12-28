/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "Subsystems/GameFuseP2PMultiplayer.h"

#include "Engine/GameInstance.h"

#include "Library/GameFuseLog.h"
#include "Multiplayer/Core/GFMPJson.h"
#include "Multiplayer/Core/GFP2PClient.h"
#include "Multiplayer/GameFuseMultiplayerPlatform.h"
#include "Multiplayer/GameFuseP2PWebRTC.h"
#include "Subsystems/GameFuseManager.h"
#include "Subsystems/GameFuseUser.h"

namespace GameFuseP2PMultiplayerDetail {

FGFMultiplayerError ToError(const GameFuseMP::FError& Error)
{
	FGFMultiplayerError Result;
	Result.Message = GameFuseMPUnreal::ToFString(Error.Message);
	Result.Code = GameFuseMPUnreal::ToFString(Error.Code);
	Result.Status = Error.Status;
	return Result;
}

std::vector<GameFuseMP::FP2PIceServer> ToIceServers(const TArray<FGFP2PIceServer>& Servers)
{
	std::vector<GameFuseMP::FP2PIceServer> Result;
	for (const FGFP2PIceServer& Server : Servers) {
		GameFuseMP::FP2PIceServer Entry;
		for (const FString& Url : Server.Urls) {
			if (!Url.TrimStartAndEnd().IsEmpty()) {
				Entry.Urls.push_back(GameFuseMPUnreal::ToStd(Url.TrimStartAndEnd()));
			}
		}
		if (Entry.Urls.empty()) {
			continue;
		}
		Entry.Username = GameFuseMPUnreal::ToStd(Server.Username);
		Entry.Credential = GameFuseMPUnreal::ToStd(Server.Credential);
		Result.push_back(Entry);
	}
	return Result;
}

} // namespace GameFuseP2PMultiplayerDetail

#pragma region Subsystem

void UGameFuseP2PMultiplayer::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency(UGameFuseManager::StaticClass());
	Collection.InitializeDependency(UGameFuseUser::StaticClass());
}

void UGameFuseP2PMultiplayer::Deinitialize()
{
	// Leave on purpose rather than leave seats held for players who are gone.
	TArray<TObjectPtr<UGameFuseP2PSession>> Sessions = OpenSessions;
	OpenSessions.Empty();
	for (UGameFuseP2PSession* Session : Sessions) {
		if (Session) {
			Session->OnClosedInternal.RemoveAll(this);
			Session->Leave();
		}
	}
	Client.reset();
	Super::Deinitialize();
}

#pragma endregion

#pragma region Settings

void UGameFuseP2PMultiplayer::SetApiUrl(const FString& InApiUrl)
{
	ApiUrl = InApiUrl;
}

FString UGameFuseP2PMultiplayer::GetApiUrl() const
{
	return ApiUrl;
}

void UGameFuseP2PMultiplayer::SetGame(int32 InGameId, const FString& InGameToken)
{
	GameIdOverride = InGameId;
	GameTokenOverride = InGameToken;
}

void UGameFuseP2PMultiplayer::SetClientVersion(const FString& InClientVersion)
{
	ClientVersion = InClientVersion;
}

void UGameFuseP2PMultiplayer::SetNoMatchSeconds(float Seconds)
{
	NoMatchSeconds = FMath::Max(Seconds, 1.0f);
	if (Client) {
		Client->SetNoMatchSeconds(NoMatchSeconds);
	}
}

float UGameFuseP2PMultiplayer::GetNoMatchSeconds() const
{
	return NoMatchSeconds;
}

void UGameFuseP2PMultiplayer::SetIceServers(const TArray<FGFP2PIceServer>& Servers)
{
	IceServers = Servers;
	if (Client) {
		Client->SetIceServers(GameFuseP2PMultiplayerDetail::ToIceServers(IceServers));
	}
}

bool UGameFuseP2PMultiplayer::IsDirectSupported()
{
	return GameFuseMPUnreal::HasWebRTC();
}

void UGameFuseP2PMultiplayer::SetSyncSeconds(float Fast, float Open)
{
	SyncFast = Fast;
	SyncOpen = Open;
	bClientStale = true;
}

GameFuseMP::FP2PClient* UGameFuseP2PMultiplayer::GetClient()
{
	int32 GameId = GameIdOverride;
	FString GameToken = GameTokenOverride;
	if (GameId == 0) {
		if (UGameFuseManager* Manager = GetGameInstance()->GetSubsystem<UGameFuseManager>()) {
			GameId = Manager->GetGameId();
			GameToken = Manager->GetGameToken();
		}
	}
	if (!Client || bClientStale || ClientGameId != GameId || ClientGameToken != GameToken || ClientApiUrl != ApiUrl) {
		// Carry the sign-in over to the new client.
		std::string Token;
		bool bWasGuest = false;
		const int32 PreviousGameId = ClientGameId;
		if (Client) {
			Token = Client->Token();
			bWasGuest = Client->IsGuest();
		}
		GameFuseMP::FP2PClientConfig Config;
		Config.ApiUrl = GameFuseMPUnreal::ToStd(ApiUrl);
		Config.GameId = GameId;
		Config.GameToken = GameFuseMPUnreal::ToStd(GameToken);
		Config.IceServers = GameFuseP2PMultiplayerDetail::ToIceServers(IceServers);
		Config.NoMatchSeconds = NoMatchSeconds;
		Config.SyncFastSeconds = SyncFast;
		Config.SyncOpenSeconds = SyncOpen;
		Client = GameFuseMP::FP2PClient::Create(Config, GameFuseMPUnreal::MakeUnrealPlatform());
		ClientGameId = GameId;
		ClientGameToken = GameToken;
		ClientApiUrl = ApiUrl;
		bClientStale = false;
		// A guest belongs to one game, so only a signed-in player's token carries over to another game.
		if (!Token.empty() && (!bWasGuest || PreviousGameId == GameId)) {
			Client->UseToken(Token);
		}
	}
	return Client.get();
}

#pragma endregion

#pragma region Signing in

bool UGameFuseP2PMultiplayer::IsSignedIn() const
{
	return Client && Client->IsSignedIn();
}

FString UGameFuseP2PMultiplayer::GetAuthenticationToken() const
{
	return Client ? GameFuseMPUnreal::ToFString(Client->Token()) : FString();
}

bool UGameFuseP2PMultiplayer::IsGuest() const
{
	return Client && Client->IsSignedIn() && Client->IsGuest();
}

void UGameFuseP2PMultiplayer::SignInAsGuest(FGFMultiplayerCallback Callback)
{
	TWeakObjectPtr<UGameFuseP2PMultiplayer> Weak(this);
	GetClient()->SignInAsGuest([Weak, Callback](const GameFuseMP::FError& Error) {
		if (!Weak.IsValid()) {
			return;
		}
		if (Error.IsSet()) {
			UE_LOG(LogGameFuse, Error, TEXT("P2P Multiplayer guest sign-in failed: %s"), *GameFuseMPUnreal::ToFString(Error.Message));
		}
		Callback.ExecuteIfBound(!Error.IsSet(), GameFuseP2PMultiplayerDetail::ToError(Error));
	});
}

void UGameFuseP2PMultiplayer::BP_SignInAsGuest(const FBP_GFMultiplayerCallback& Callback)
{
	SignInAsGuest(FGFMultiplayerCallback::CreateLambda([Callback](bool bSuccess, const FGFMultiplayerError& Error) {
		Callback.ExecuteIfBound(bSuccess, Error);
	}));
}

bool UGameFuseP2PMultiplayer::UseGameFuseUserToken()
{
	UGameFuseUser* User = GetGameInstance()->GetSubsystem<UGameFuseUser>();
	if (!User || !User->IsSignedIn() || User->GetAuthenticationToken().IsEmpty()) {
		UE_LOG(LogGameFuse, Warning, TEXT("UseGameFuseUserToken: no GameFuse user is signed in. Sign in with UGameFuseUser first, or use SignInAsGuest."));
		return false;
	}
	UseToken(User->GetAuthenticationToken());
	return true;
}

void UGameFuseP2PMultiplayer::UseToken(const FString& AuthenticationToken)
{
	GetClient()->UseToken(GameFuseMPUnreal::ToStd(AuthenticationToken));
}

#pragma endregion

#pragma region Joining

FGFP2PJoinCallback UGameFuseP2PMultiplayer::FromBlueprint(const FBP_GFP2PJoinCallback& Callback)
{
	return FGFP2PJoinCallback::CreateLambda([Callback](bool bSuccess, UGameFuseP2PSession* Session, const FGFMultiplayerError& Error) {
		Callback.ExecuteIfBound(bSuccess, Session, Error);
	});
}

void UGameFuseP2PMultiplayer::Join(int32 Mode, const FString& Argument, const FGFP2PJoinOptions& Options, FGFP2PJoinCallback Callback)
{
	GameFuseMP::FP2PJoinOptions CoreOptions;
	CoreOptions.MaxPlayers = Options.MaxPlayers;
	CoreOptions.ClientVersion = GameFuseMPUnreal::ToStd(Options.ClientVersion.IsEmpty() ? ClientVersion : Options.ClientVersion);
	if (Options.Options.IsValid()) {
		CoreOptions.Options = GameFuseMPUnreal::FromJsonValue(MakeShared<FJsonValueObject>(Options.Options));
	} else if (!Options.OptionsJson.TrimStartAndEnd().IsEmpty()) {
		std::string Problem;
		GameFuseMP::Value Parsed;
		if (!GameFuseMP::Json::Parse(GameFuseMPUnreal::ToStd(Options.OptionsJson), Parsed, &Problem) || !Parsed.IsObject()) {
			FGFMultiplayerError Error;
			Error.Message = TEXT("The player's options must be a JSON object, for example {\"skin\":\"red\"}. ") + GameFuseMPUnreal::ToFString(Problem);
			UE_LOG(LogGameFuse, Warning, TEXT("P2P Multiplayer join failed: %s"), *Error.Message);
			Callback.ExecuteIfBound(false, nullptr, Error);
			return;
		}
		CoreOptions.Options = Parsed;
	}

	TWeakObjectPtr<UGameFuseP2PMultiplayer> Weak(this);
	auto Done = [Weak, Callback](std::shared_ptr<GameFuseMP::FP2PSession> Session, const GameFuseMP::FError& Error) {
		if (UGameFuseP2PMultiplayer* Self = Weak.Get()) {
			Self->HandleJoined(Session, Error, Callback);
		}
	};
	const std::string Text = GameFuseMPUnreal::ToStd(Argument);
	GameFuseMP::FP2PClient* Core = GetClient();
	switch (Mode) {
		case 0:
			Core->JoinQueue(Text, CoreOptions, Done);
			break;
		case 1:
			Core->CreateRoom(CoreOptions, Done);
			break;
		default:
			Core->JoinRoom(Text, CoreOptions.Options, Done);
			break;
	}
}

void UGameFuseP2PMultiplayer::JoinQueue(const FString& Queue, const FGFP2PJoinOptions& Options, FGFP2PJoinCallback Callback)
{
	Join(0, Queue, Options, Callback);
}

void UGameFuseP2PMultiplayer::BP_JoinQueue(const FString& Queue, const FGFP2PJoinOptions& Options, const FBP_GFP2PJoinCallback& Callback)
{
	Join(0, Queue, Options, FromBlueprint(Callback));
}

void UGameFuseP2PMultiplayer::CreateRoom(const FGFP2PJoinOptions& Options, FGFP2PJoinCallback Callback)
{
	Join(1, FString(), Options, Callback);
}

void UGameFuseP2PMultiplayer::BP_CreateRoom(const FGFP2PJoinOptions& Options, const FBP_GFP2PJoinCallback& Callback)
{
	Join(1, FString(), Options, FromBlueprint(Callback));
}

void UGameFuseP2PMultiplayer::JoinRoom(const FString& Code, const FGFP2PJoinOptions& Options, FGFP2PJoinCallback Callback)
{
	Join(2, Code, Options, Callback);
}

void UGameFuseP2PMultiplayer::BP_JoinRoom(const FString& Code, const FGFP2PJoinOptions& Options, const FBP_GFP2PJoinCallback& Callback)
{
	Join(2, Code, Options, FromBlueprint(Callback));
}

void UGameFuseP2PMultiplayer::LeaveQueue()
{
	if (Client) {
		Client->LeaveQueue();
	}
}

TArray<UGameFuseP2PSession*> UGameFuseP2PMultiplayer::GetOpenSessions() const
{
	TArray<UGameFuseP2PSession*> Sessions;
	for (UGameFuseP2PSession* Session : OpenSessions) {
		if (Session) {
			Sessions.Add(Session);
		}
	}
	return Sessions;
}

void UGameFuseP2PMultiplayer::HandleJoined(const std::shared_ptr<GameFuseMP::FP2PSession>& Session, const GameFuseMP::FError& Error, FGFP2PJoinCallback Callback)
{
	if (!Session) {
		if (Error.IsSet()) {
			UE_LOG(LogGameFuse, Warning, TEXT("P2P Multiplayer join failed: %s"), *GameFuseMPUnreal::ToFString(Error.Message));
		}
		Callback.ExecuteIfBound(false, nullptr, GameFuseP2PMultiplayerDetail::ToError(Error));
		return;
	}
	UGameFuseP2PSession* Wrapped = NewObject<UGameFuseP2PSession>(this);
	// (Kept and watched before Init: a session that has already closed says so from inside it.)
	OpenSessions.Add(Wrapped);
	Wrapped->OnClosedInternal.AddUObject(this, &UGameFuseP2PMultiplayer::HandleSessionClosed);
	Wrapped->Init(Session);
	UE_LOG(LogGameFuse, Log, TEXT("Joined P2P session %s (%s) as seat %d%s"), *Wrapped->GetCode(), *Wrapped->GetTransport(), Wrapped->GetMe().Seat, Wrapped->IsHost() ? TEXT(", as the host") : TEXT(""));
	Callback.ExecuteIfBound(true, Wrapped, FGFMultiplayerError());
}

void UGameFuseP2PMultiplayer::HandleSessionClosed(UGameFuseP2PSession* Session)
{
	OpenSessions.Remove(Session);
}

#pragma endregion
