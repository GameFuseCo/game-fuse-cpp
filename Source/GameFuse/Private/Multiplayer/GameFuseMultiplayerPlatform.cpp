/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "Multiplayer/GameFuseMultiplayerPlatform.h"

#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "HAL/PlatformTime.h"
#include "HttpModule.h"
#include "IWebSocket.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/Base64.h"
#include "Misc/ConfigCacheIni.h"
#include "Modules/ModuleManager.h"
#include "WebSocketsModule.h"

#include "Library/GameFuseLog.h"
#include "Multiplayer/GameFuseP2PWebRTC.h"

#include <cmath>
#include <memory>
#include <vector>

namespace GameFuseMPUnreal {

// (A named namespace rather than an anonymous one, so unity builds cannot collide it with another file's helpers.)
namespace PlatformDetail {

/** Runs Task on the game thread later (never inside the current call). */
void Defer(TUniqueFunction<void()> Task)
{
	AsyncTask(ENamedThreads::GameThread, MoveTemp(Task));
}

// ---- HTTP ----

class FUnrealHttpCall : public GameFuseMP::IHttpCall
{
public:

	FUnrealHttpCall(TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> InRequest, std::shared_ptr<bool> InCancelled) :
		Request(MoveTemp(InRequest)), bCancelled(MoveTemp(InCancelled))
	{
	}

	virtual void Cancel() override
	{
		*bCancelled = true;
		if (Request.IsValid()) {
			Request->CancelRequest();
		}
	}

private:

	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> Request;
	std::shared_ptr<bool> bCancelled;
};

class FUnrealHttp : public GameFuseMP::IHttp
{
public:

	virtual std::shared_ptr<GameFuseMP::IHttpCall> Post(const std::string& Url, const GameFuseMP::FHeaders& Headers, const std::string& Body, GameFuseMP::FHttpDone Done) override
	{
		return Send(TEXT("POST"), Url, Headers, Body, MoveTemp(Done));
	}

	virtual std::shared_ptr<GameFuseMP::IHttpCall> Get(const std::string& Url, const GameFuseMP::FHeaders& Headers, GameFuseMP::FHttpDone Done) override
	{
		return Send(TEXT("GET"), Url, Headers, std::string(), MoveTemp(Done));
	}

private:

	std::shared_ptr<GameFuseMP::IHttpCall> Send(const TCHAR* Verb, const std::string& Url, const GameFuseMP::FHeaders& Headers, const std::string& Body, GameFuseMP::FHttpDone Done)
	{
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
		Request->SetURL(ToFString(Url));
		Request->SetVerb(Verb);
		for (const auto& Header : Headers) {
			Request->SetHeader(ToFString(Header.first), ToFString(Header.second));
		}
		if (!Body.empty()) {
			TArray<uint8> Bytes;
			Bytes.Append(reinterpret_cast<const uint8*>(Body.data()), static_cast<int32>(Body.size()));
			Request->SetContent(Bytes);
		}

		std::shared_ptr<bool> bCancelled = std::make_shared<bool>(false);
		Request->OnProcessRequestComplete().BindLambda([Done, bCancelled](FHttpRequestPtr /*Request*/, FHttpResponsePtr Response, bool bConnectedSuccessfully) {
			GameFuseMP::FHttpResponse Result;
			if (bConnectedSuccessfully && Response.IsValid()) {
				Result.bConnected = true;
				Result.Status = Response->GetResponseCode();
				const TArray<uint8>& Content = Response->GetContent();
				Result.Body.assign(reinterpret_cast<const char*>(Content.GetData()), static_cast<size_t>(Content.Num()));
			} else {
				Result.Error = "no response";
			}
			Defer([Done, bCancelled, Result]() {
				if (!*bCancelled) {
					Done(Result);
				}
			});
		});
		Request->ProcessRequest();
		return std::make_shared<FUnrealHttpCall>(Request, bCancelled);
	}
};

// ---- WebSocket ----

struct FSocketState
{
	GameFuseMP::FWebSocketEvents Events;
	bool bDisabled = false;	   // the owner is gone (game thread)
	bool bClosedFired = false; // OnClosed was delivered (game thread)
	TArray<uint8> Partial;	   // binary fragments so far (socket callback thread)
};

void FireClosed(const std::shared_ptr<FSocketState>& State, int Code, const std::string& Reason)
{
	if (State->bDisabled || State->bClosedFired) {
		return;
	}
	State->bClosedFired = true;
	if (State->Events.OnClosed) {
		State->Events.OnClosed(Code, Reason);
	}
}

class FUnrealWebSocket : public GameFuseMP::IWebSocket
{
public:

	FUnrealWebSocket(const std::string& InUrl, GameFuseMP::FWebSocketEvents InEvents) :
		Url(ToFString(InUrl)), State(std::make_shared<FSocketState>())
	{
		State->Events = MoveTemp(InEvents);
	}

	virtual ~FUnrealWebSocket() override
	{
		State->bDisabled = true;
		if (Socket.IsValid()) {
			Socket->OnConnected().Clear();
			Socket->OnConnectionError().Clear();
			Socket->OnClosed().Clear();
			Socket->OnBinaryMessage().Clear();
			if (Socket->IsConnected()) {
				Socket->Close(1000, FString());
			}
		}
	}

	virtual void Connect() override
	{
		// (No sub-protocol: the multiplayer host does not use one.)
		Socket = FModuleManager::LoadModuleChecked<FWebSocketsModule>(TEXT("WebSockets")).CreateWebSocket(Url);
		std::weak_ptr<FSocketState> Weak = State;

		Socket->OnConnected().AddLambda([Weak]() {
			Defer([Weak]() {
				std::shared_ptr<FSocketState> Strong = Weak.lock();
				if (Strong && !Strong->bDisabled && !Strong->bClosedFired && Strong->Events.OnOpen) {
					Strong->Events.OnOpen();
				}
			});
		});
		Socket->OnConnectionError().AddLambda([Weak](const FString& Error) {
			const std::string Reason = ToStd(Error);
			Defer([Weak, Reason]() {
				if (std::shared_ptr<FSocketState> Strong = Weak.lock()) {
					FireClosed(Strong, 1006, Reason);
				}
			});
		});
		Socket->OnClosed().AddLambda([Weak](int32 StatusCode, const FString& Reason, bool /*bWasClean*/) {
			const std::string ReasonText = ToStd(Reason);
			const int Code = StatusCode == 0 ? 1006 : static_cast<int>(StatusCode);
			Defer([Weak, Code, ReasonText]() {
				if (std::shared_ptr<FSocketState> Strong = Weak.lock()) {
					FireClosed(Strong, Code, ReasonText);
				}
			});
		});
		Socket->OnBinaryMessage().AddLambda([Weak](const void* Data, SIZE_T Size, bool bIsLastFragment) {
			std::shared_ptr<FSocketState> Strong = Weak.lock();
			if (!Strong) {
				return;
			}
			// Data is only valid during this call: copy it now.
			Strong->Partial.Append(static_cast<const uint8*>(Data), static_cast<int32>(Size));
			if (!bIsLastFragment) {
				return;
			}
			std::vector<uint8_t> Message(Strong->Partial.GetData(), Strong->Partial.GetData() + Strong->Partial.Num());
			Strong->Partial.Reset();
			Defer([Weak, Message]() {
				std::shared_ptr<FSocketState> Inner = Weak.lock();
				if (Inner && !Inner->bDisabled && !Inner->bClosedFired && Inner->Events.OnMessage) {
					Inner->Events.OnMessage(Message);
				}
			});
		});
		Socket->Connect();
	}

	virtual void Send(const std::vector<uint8_t>& Data) override
	{
		if (Socket.IsValid() && Socket->IsConnected()) {
			Socket->Send(Data.data(), static_cast<SIZE_T>(Data.size()), true);
		}
	}

	virtual void Close(int Code, const std::string& Reason) override
	{
		if (Socket.IsValid()) {
			Socket->Close(static_cast<int32>(Code), ToFString(Reason));
		}
	}

private:

	FString Url;
	TSharedPtr< ::IWebSocket> Socket; // (Unreal's IWebSocket; the unqualified name here is the core interface we derive from)
	std::shared_ptr<FSocketState> State;
};

class FUnrealWebSocketFactory : public GameFuseMP::IWebSocketFactory
{
public:

	virtual std::shared_ptr<GameFuseMP::IWebSocket> Create(const std::string& Url, GameFuseMP::FWebSocketEvents Events) override
	{
		return std::make_shared<FUnrealWebSocket>(Url, MoveTemp(Events));
	}
};

// ---- timers ----

struct FTimerState
{
	uint64 NextId = 1;
	TMap<uint64, FTSTicker::FDelegateHandle> Handles;
};

class FUnrealScheduler : public GameFuseMP::IScheduler
{
public:

	FUnrealScheduler() :
		State(std::make_shared<FTimerState>())
	{
	}

	virtual ~FUnrealScheduler() override
	{
		for (const TPair<uint64, FTSTicker::FDelegateHandle>& Pair : State->Handles) {
			FTSTicker::GetCoreTicker().RemoveTicker(Pair.Value);
		}
		State->Handles.Reset();
	}

	virtual double Now() override
	{
		return FPlatformTime::Seconds();
	}

	virtual uint64_t After(double Seconds, std::function<void()> Callback) override
	{
		const uint64 Id = State->NextId++;
		std::weak_ptr<FTimerState> Weak = State;
		FTSTicker::FDelegateHandle Handle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda([Weak, Id, Callback](float /*DeltaTime*/) -> bool {
			std::shared_ptr<FTimerState> Strong = Weak.lock();
			if (Strong && Strong->Handles.Remove(Id) > 0 && Callback) {
				Callback();
			}
			return false; // once
		}),
		static_cast<float>(Seconds < 0 ? 0 : Seconds));
		State->Handles.Add(Id, Handle);
		return static_cast<uint64_t>(Id);
	}

	virtual void Cancel(uint64_t TimerId) override
	{
		FTSTicker::FDelegateHandle Handle;
		if (State->Handles.RemoveAndCopyValue(static_cast<uint64>(TimerId), Handle)) {
			FTSTicker::GetCoreTicker().RemoveTicker(Handle);
		}
	}

private:

	std::shared_ptr<FTimerState> State;
};

// ---- storage: GameUserSettings.ini, values base64-encoded so any text survives the ini format ----

class FConfigStorage : public GameFuseMP::IStorage
{
public:

	virtual bool Get(const std::string& Key, std::string& OutValue) override
	{
		FString Encoded;
		if (!GConfig || !GConfig->GetString(Section, *ToFString(Key), Encoded, GGameUserSettingsIni) || Encoded.IsEmpty()) {
			return false;
		}
		TArray<uint8> Bytes;
		if (!FBase64::Decode(Encoded, Bytes)) {
			return false;
		}
		OutValue.assign(reinterpret_cast<const char*>(Bytes.GetData()), static_cast<size_t>(Bytes.Num()));
		return true;
	}

	virtual void Set(const std::string& Key, const std::string& InValue) override
	{
		if (!GConfig) {
			return;
		}
		TArray<uint8> Bytes;
		Bytes.Append(reinterpret_cast<const uint8*>(InValue.data()), static_cast<int32>(InValue.size()));
		GConfig->SetString(Section, *ToFString(Key), *FBase64::Encode(Bytes), GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}

	virtual void Remove(const std::string& Key) override
	{
		if (!GConfig) {
			return;
		}
		GConfig->RemoveKey(Section, *ToFString(Key), GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}

private:

	const TCHAR* Section = TEXT("GameFuse.Multiplayer");
};

} // namespace PlatformDetail

GameFuseMP::FPlatform MakeUnrealPlatform()
{
	GameFuseMP::FPlatform Platform;
	Platform.Http = std::make_shared<PlatformDetail::FUnrealHttp>();
	Platform.Sockets = std::make_shared<PlatformDetail::FUnrealWebSocketFactory>();
	Platform.Scheduler = std::make_shared<PlatformDetail::FUnrealScheduler>();
	std::shared_ptr<PlatformDetail::FConfigStorage> Storage = std::make_shared<PlatformDetail::FConfigStorage>();
	Platform.Storage = Storage;
	// Kept on disk too, so a game that restarts quickly can Resume into the seat it held.
	Platform.SessionStorage = Storage;
	Platform.Peers = MakeP2PPeerFactory();
	Platform.Log = [](const std::string& Line) {
		UE_LOG(LogGameFuse, Log, TEXT("%s"), *ToFString(Line));
	};
	return Platform;
}

std::string ToStd(const FString& Text)
{
	FTCHARToUTF8 Converted(*Text);
	return std::string(Converted.Get(), static_cast<size_t>(Converted.Length()));
}

FString ToFString(const std::string& Text)
{
	FUTF8ToTCHAR Converted(Text.data(), static_cast<int32>(Text.size()));
	return FString(Converted.Length(), Converted.Get());
}

TSharedPtr<FJsonValue> ToJsonValue(const GameFuseMP::Value& InValue)
{
	switch (InValue.Kind()) {
		case GameFuseMP::Value::EKind::Bool:
			return MakeShared<FJsonValueBoolean>(InValue.AsBool());
		case GameFuseMP::Value::EKind::Int:
		case GameFuseMP::Value::EKind::Float:
			return MakeShared<FJsonValueNumber>(InValue.AsDouble());
		case GameFuseMP::Value::EKind::String:
			return MakeShared<FJsonValueString>(ToFString(InValue.AsString()));
		case GameFuseMP::Value::EKind::Binary: {
			TArray<TSharedPtr<FJsonValue>> Items;
			for (const uint8_t Byte : InValue.AsBinary()) {
				Items.Add(MakeShared<FJsonValueNumber>(static_cast<double>(Byte)));
			}
			return MakeShared<FJsonValueArray>(Items);
		}
		case GameFuseMP::Value::EKind::Array: {
			TArray<TSharedPtr<FJsonValue>> Items;
			for (const GameFuseMP::Value& Item : InValue.Items()) {
				Items.Add(ToJsonValue(Item));
			}
			return MakeShared<FJsonValueArray>(Items);
		}
		case GameFuseMP::Value::EKind::Object: {
			TSharedPtr<FJsonObject> Object = MakeShared<FJsonObject>();
			for (size_t Index = 0; Index < InValue.Size(); ++Index) {
				Object->SetField(ToFString(InValue.Keys()[Index]), ToJsonValue(InValue.Items()[Index]));
			}
			return MakeShared<FJsonValueObject>(Object);
		}
		case GameFuseMP::Value::EKind::Null:
		default:
			return MakeShared<FJsonValueNull>();
	}
}

GameFuseMP::Value FromJsonValue(const TSharedPtr<FJsonValue>& InValue)
{
	if (!InValue.IsValid()) {
		return GameFuseMP::Value();
	}
	switch (InValue->Type) {
		case EJson::Boolean:
			return GameFuseMP::Value(InValue->AsBool());
		case EJson::Number: {
			const double Number = InValue->AsNumber();
			if (std::floor(Number) == Number && std::fabs(Number) <= 9007199254740992.0) {
				return GameFuseMP::Value(static_cast<long long>(Number));
			}
			return GameFuseMP::Value(Number);
		}
		case EJson::String:
			return GameFuseMP::Value(ToStd(InValue->AsString()));
		case EJson::Array: {
			GameFuseMP::Value Result = GameFuseMP::Value::MakeArray();
			for (const TSharedPtr<FJsonValue>& Item : InValue->AsArray()) {
				Result.Push(FromJsonValue(Item));
			}
			return Result;
		}
		case EJson::Object: {
			GameFuseMP::Value Result = GameFuseMP::Value::MakeObject();
			const TSharedPtr<FJsonObject>& Object = InValue->AsObject();
			if (Object.IsValid()) {
				for (const auto& Pair : Object->Values) { // (auto: the key type is FString before UE 5.8, UE::FSharedString from 5.8)
					Result.Set(ToStd(FString(*Pair.Key)), FromJsonValue(Pair.Value));
				}
			}
			return Result;
		}
		case EJson::None:
		case EJson::Null:
		default:
			return GameFuseMP::Value();
	}
}

} // namespace GameFuseMPUnreal
