/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "Multiplayer/GameFuseP2PWebRTC.h"

#include "CoreMinimal.h"

#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "HAL/CriticalSection.h"
#include "Misc/ScopeLock.h"

#include "Library/GameFuseLog.h"
#include "Multiplayer/GameFuseMultiplayerPlatform.h"

#include <mutex>
#include <string>
#include <vector>

#ifndef GAMEFUSE_WITH_WEBRTC
#define GAMEFUSE_WITH_WEBRTC 0
#endif

#if GAMEFUSE_WITH_WEBRTC

THIRD_PARTY_INCLUDES_START

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
// WebRTC is built with NOMINMAX and WIN32_LEAN_AND_MEAN; its headers need the same.
#if !defined(NOMINMAX)
#define NOMINMAX
#define GAMEFUSE_WEBRTC_NOMINMAX_DEFINED
#endif
#if !defined(WIN32_LEAN_AND_MEAN)
#define WIN32_LEAN_AND_MEAN
#define GAMEFUSE_WEBRTC_LEAN_AND_MEAN_DEFINED
#endif
#pragma warning(push)
#pragma warning(disable : 4582 6319 6323)
#endif // PLATFORM_WINDOWS

#include "api/data_channel_interface.h"
#include "api/make_ref_counted.h"
#include "api/peer_connection_interface.h"
#include "api/rtc_error.h"
#include "api/set_local_description_observer_interface.h"
#include "api/set_remote_description_observer_interface.h"
#include "api/task_queue/default_task_queue_factory.h"
#include "rtc_base/ssl_adapter.h"
#include "rtc_base/thread.h"

#if PLATFORM_WINDOWS
#pragma warning(pop)
#if defined(GAMEFUSE_WEBRTC_NOMINMAX_DEFINED)
#undef NOMINMAX
#undef GAMEFUSE_WEBRTC_NOMINMAX_DEFINED
#endif
#if defined(GAMEFUSE_WEBRTC_LEAN_AND_MEAN_DEFINED)
#undef WIN32_LEAN_AND_MEAN
#undef GAMEFUSE_WEBRTC_LEAN_AND_MEAN_DEFINED
#endif
#include "Windows/HideWindowsPlatformTypes.h"
#else
#ifdef PF_MAX
#undef PF_MAX
#endif
#endif // PLATFORM_WINDOWS

THIRD_PARTY_INCLUDES_END

namespace GameFuseMPUnreal {

namespace P2PWebRTCDetail {

/** How long to wait for the addresses of this player to be found before sending what there is. */
const float GatherSeconds = 3.0f;

/** WebRTC's three threads and the factory peer connections are made with. Shared by every peer; made on first use. */
struct FRuntime
{
	std::unique_ptr<rtc::Thread> Network;
	std::unique_ptr<rtc::Thread> Worker;
	std::unique_ptr<rtc::Thread> Signaling;
	rtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> Factory;

	FRuntime()
	{
		rtc::InitializeSSL();
		Network = rtc::Thread::CreateWithSocketServer();
		Network->SetName("GameFuseP2P network", nullptr);
		Network->Start();
		Worker = rtc::Thread::Create();
		Worker->SetName("GameFuseP2P worker", nullptr);
		Worker->Start();
		Signaling = rtc::Thread::Create();
		Signaling->SetName("GameFuseP2P signaling", nullptr);
		Signaling->Start();

		// Data channels only: no audio or video engine is given, so none is started.
		webrtc::PeerConnectionFactoryDependencies Dependencies;
		Dependencies.network_thread = Network.get();
		Dependencies.worker_thread = Worker.get();
		Dependencies.signaling_thread = Signaling.get();
		Dependencies.task_queue_factory = webrtc::CreateDefaultTaskQueueFactory();
		Factory = webrtc::CreateModularPeerConnectionFactory(std::move(Dependencies));
		if (!Factory) {
			UE_LOG(LogGameFuse, Error, TEXT("P2P Multiplayer: the engine's WebRTC library could not start."));
		}
	}

	~FRuntime()
	{
		Factory = nullptr;
		Signaling->Stop();
		Worker->Stop();
		Network->Stop();
	}

	/** The one runtime, kept alive by whoever holds it. */
	static std::shared_ptr<FRuntime> Get()
	{
		static std::mutex Guard;
		static std::weak_ptr<FRuntime> Shared;
		std::lock_guard<std::mutex> Lock(Guard);
		std::shared_ptr<FRuntime> Runtime = Shared.lock();
		if (!Runtime) {
			Runtime = std::make_shared<FRuntime>();
			Shared = Runtime;
		}
		return Runtime;
	}
};

class FUnrealPeer;

/** Runs Task on the game thread later, if the peer is still there. */
void ToGame(const std::weak_ptr<FUnrealPeer>& Peer, TUniqueFunction<void(FUnrealPeer&)> Task)
{
	AsyncTask(ENamedThreads::GameThread, [Peer, Task = MoveTemp(Task)]() {
		if (std::shared_ptr<FUnrealPeer> Strong = Peer.lock()) {
			Task(*Strong);
		}
	});
}

class FSetLocalObserver : public webrtc::SetLocalDescriptionObserverInterface
{
public:

	explicit FSetLocalObserver(TFunction<void(const std::string& Error)> InDone) :
		Done(MoveTemp(InDone)) {}
	virtual void OnSetLocalDescriptionComplete(webrtc::RTCError Error) override
	{
		Done(Error.ok() ? std::string() : std::string(Error.message()));
	}

private:

	TFunction<void(const std::string& Error)> Done;
};

class FSetRemoteObserver : public webrtc::SetRemoteDescriptionObserverInterface
{
public:

	explicit FSetRemoteObserver(TFunction<void(const std::string& Error)> InDone) :
		Done(MoveTemp(InDone)) {}
	virtual void OnSetRemoteDescriptionComplete(webrtc::RTCError Error) override
	{
		Done(Error.ok() ? std::string() : std::string(Error.message()));
	}

private:

	TFunction<void(const std::string& Error)> Done;
};

/**
 * The WebRTC side of one peer: the peer connection, its "gf" data channel, and the observer
 * WebRTC calls on its signaling thread. Everything it hears is passed to the game thread.
 */
class FPeerCore : public webrtc::PeerConnectionObserver, public webrtc::DataChannelObserver, public std::enable_shared_from_this<FPeerCore>
{
public:

	std::weak_ptr<FUnrealPeer> Owner;

	rtc::scoped_refptr<webrtc::PeerConnectionInterface> GetConnection()
	{
		FScopeLock Lock(&Guard);
		return Connection;
	}

	rtc::scoped_refptr<webrtc::DataChannelInterface> GetChannel()
	{
		FScopeLock Lock(&Guard);
		return Channel;
	}

	void SetConnection(rtc::scoped_refptr<webrtc::PeerConnectionInterface> InConnection)
	{
		FScopeLock Lock(&Guard);
		Connection = InConnection;
	}

	/** Takes Candidate as this peer's channel if it has none yet. */
	bool AdoptChannel(rtc::scoped_refptr<webrtc::DataChannelInterface> Candidate)
	{
		{
			FScopeLock Lock(&Guard);
			if (Channel || bShutDown) {
				return false;
			}
			Channel = Candidate;
		}
		Candidate->RegisterObserver(this);
		return true;
	}

	/** Closes the channel and the connection. WebRTC calls nothing on this object afterwards. */
	void Shutdown(rtc::Thread* SignalingThread)
	{
		rtc::scoped_refptr<webrtc::PeerConnectionInterface> OldConnection;
		rtc::scoped_refptr<webrtc::DataChannelInterface> OldChannel;
		{
			FScopeLock Lock(&Guard);
			if (bShutDown) {
				return;
			}
			bShutDown = true;
			OldConnection = Connection;
			OldChannel = Channel;
			Connection = nullptr;
			Channel = nullptr;
		}
		if (OldChannel) {
			OldChannel->UnregisterObserver();
			OldChannel->Close();
		}
		if (OldConnection) {
			OldConnection->Close();
		}
		OldChannel = nullptr;
		OldConnection = nullptr;
		// Stay alive until whatever the signaling thread still has queued for this observer has run.
		if (SignalingThread) {
			std::shared_ptr<FPeerCore> Keep = shared_from_this();
			SignalingThread->PostTask([Keep]() {});
		}
	}

	// ---- webrtc::PeerConnectionObserver (signaling thread) ----

	virtual void OnSignalingChange(webrtc::PeerConnectionInterface::SignalingState /*NewState*/) override {}
	virtual void OnIceCandidate(const webrtc::IceCandidateInterface* /*Candidate*/) override {} // (no trickle: the whole description is sent once)
	virtual void OnDataChannel(rtc::scoped_refptr<webrtc::DataChannelInterface> NewChannel) override;
	virtual void OnIceGatheringChange(webrtc::PeerConnectionInterface::IceGatheringState NewState) override;
	virtual void OnConnectionChange(webrtc::PeerConnectionInterface::PeerConnectionState NewState) override;

	// ---- webrtc::DataChannelObserver (signaling thread) ----

	virtual void OnStateChange() override;
	virtual void OnMessage(const webrtc::DataBuffer& Buffer) override;

private:

	FCriticalSection Guard;
	rtc::scoped_refptr<webrtc::PeerConnectionInterface> Connection;
	rtc::scoped_refptr<webrtc::DataChannelInterface> Channel;
	bool bShutDown = false;
};

/** The core's peer, on the game thread. */
class FUnrealPeer : public GameFuseMP::IP2PPeer, public std::enable_shared_from_this<FUnrealPeer>
{
public:

	FUnrealPeer(std::shared_ptr<FRuntime> InRuntime, GameFuseMP::FP2PPeerEvents InEvents) :
		Runtime(MoveTemp(InRuntime)), Events(MoveTemp(InEvents)), Core(std::make_shared<FPeerCore>())
	{
	}

	virtual ~FUnrealPeer() override
	{
		Close();
	}

	/** Makes the peer connection. Call once, right after make_shared. */
	void Init(const std::vector<GameFuseMP::FP2PIceServer>& IceServers)
	{
		Core->Owner = shared_from_this();
		webrtc::PeerConnectionInterface::RTCConfiguration Config;
		Config.sdp_semantics = webrtc::SdpSemantics::kUnifiedPlan;
		for (const GameFuseMP::FP2PIceServer& Server : IceServers) {
			webrtc::PeerConnectionInterface::IceServer Entry;
			Entry.urls = Server.Urls;
			Entry.username = Server.Username;
			Entry.password = Server.Credential;
			Config.servers.push_back(Entry);
		}
		auto Made = Runtime->Factory->CreatePeerConnectionOrError(Config, webrtc::PeerConnectionDependencies(Core.get()));
		if (!Made.ok()) {
			InitError = std::string("WebRTC could not make a peer connection: ") + Made.error().message();
			return;
		}
		Core->SetConnection(Made.MoveValue());
	}

	virtual void CreateOffer(FSdpDone Done) override
	{
		SdpDone = MoveTemp(Done);
		rtc::scoped_refptr<webrtc::PeerConnectionInterface> Connection = Core->GetConnection();
		if (!Connection) {
			FailSdpLater(InitError.empty() ? std::string("the connection is closed") : InitError);
			return;
		}
		// One channel, reliable and ordered (the defaults).
		auto Made = Connection->CreateDataChannelOrError("gf", nullptr);
		if (!Made.ok()) {
			FailSdpLater(std::string("WebRTC could not make a data channel: ") + Made.error().message());
			return;
		}
		Core->AdoptChannel(Made.MoveValue());
		SetLocal(Connection);
	}

	virtual void AcceptOffer(const std::string& OfferSdp, FSdpDone Done) override
	{
		SdpDone = MoveTemp(Done);
		rtc::scoped_refptr<webrtc::PeerConnectionInterface> Connection = Core->GetConnection();
		if (!Connection) {
			FailSdpLater(InitError.empty() ? std::string("the connection is closed") : InitError);
			return;
		}
		webrtc::SdpParseError ParseError;
		std::unique_ptr<webrtc::SessionDescriptionInterface> Offer = webrtc::CreateSessionDescription(webrtc::SdpType::kOffer, OfferSdp, &ParseError);
		if (!Offer) {
			FailSdpLater("the offer could not be read: " + ParseError.description);
			return;
		}
		std::weak_ptr<FUnrealPeer> Weak = shared_from_this();
		Connection->SetRemoteDescription(MoveTemp(Offer), rtc::make_ref_counted<FSetRemoteObserver>([Weak](const std::string& Error) {
			ToGame(Weak, [Error](FUnrealPeer& Self) {
				if (Self.bClosed) {
					return;
				}
				if (!Error.empty()) {
					Self.FinishSdp("the offer was not accepted: " + Error);
					return;
				}
				if (rtc::scoped_refptr<webrtc::PeerConnectionInterface> Current = Self.Core->GetConnection()) {
					Self.SetLocal(Current); // makes the answer
				}
			});
		}));
	}

	virtual void AcceptAnswer(const std::string& AnswerSdp) override
	{
		rtc::scoped_refptr<webrtc::PeerConnectionInterface> Connection = Core->GetConnection();
		if (!Connection) {
			return;
		}
		webrtc::SdpParseError ParseError;
		std::unique_ptr<webrtc::SessionDescriptionInterface> Answer = webrtc::CreateSessionDescription(webrtc::SdpType::kAnswer, AnswerSdp, &ParseError);
		if (!Answer) {
			UE_LOG(LogGameFuse, Warning, TEXT("P2P Multiplayer: the host's answer could not be read: %s"), *ToFString(ParseError.description));
			return;
		}
		Connection->SetRemoteDescription(MoveTemp(Answer), rtc::make_ref_counted<FSetRemoteObserver>([](const std::string& Error) {
			if (!Error.empty()) {
				UE_LOG(LogGameFuse, Warning, TEXT("P2P Multiplayer: the host's answer was not accepted: %s"), *ToFString(Error));
			}
		}));
	}

	virtual bool Send(const std::string& Text) override
	{
		rtc::scoped_refptr<webrtc::DataChannelInterface> Channel = Core->GetChannel();
		if (bClosed || !Channel || Channel->state() != webrtc::DataChannelInterface::kOpen) {
			return false;
		}
		return Channel->Send(webrtc::DataBuffer(Text));
	}

	virtual void Close() override
	{
		bClosed = true;
		SdpDone = nullptr;
		StopGatherTicker();
		Core->Shutdown(Runtime->Signaling.get());
	}

	// ---- what the WebRTC side reports (game thread) ----

	void HandleOpen()
	{
		if (bClosed || bOpen) {
			return;
		}
		bOpen = true;
		const auto Open = Events.OnOpen;
		if (Open) {
			Open();
		}
	}

	void HandleMessage(const std::string& Text)
	{
		if (bClosed) {
			return;
		}
		const auto Message = Events.OnMessage;
		if (Message) {
			Message(Text);
		}
	}

	void HandleDisconnected(bool bDisconnected)
	{
		if (bClosed) {
			return;
		}
		const auto Disconnected = Events.OnDisconnected;
		if (Disconnected) {
			Disconnected(bDisconnected);
		}
	}

	void HandleClosed()
	{
		if (bClosed) {
			return;
		}
		Close();
		const auto Closed = Events.OnClosed;
		if (Closed) {
			Closed();
		}
	}

	void HandleGatheringComplete()
	{
		bGathered = true;
		if (bLocalSet) {
			FinishSdp(std::string());
		}
	}

private:

	std::shared_ptr<FRuntime> Runtime;
	GameFuseMP::FP2PPeerEvents Events;
	std::shared_ptr<FPeerCore> Core;
	std::string InitError;
	FSdpDone SdpDone;
	FTSTicker::FDelegateHandle GatherTicker;
	bool bClosed = false;
	bool bOpen = false;
	bool bLocalSet = false;
	bool bGathered = false;

	/** Makes the offer or the answer and sets it; then waits for this player's addresses to be found. */
	void SetLocal(const rtc::scoped_refptr<webrtc::PeerConnectionInterface>& Connection)
	{
		std::weak_ptr<FUnrealPeer> Weak = shared_from_this();
		Connection->SetLocalDescription(rtc::make_ref_counted<FSetLocalObserver>([Weak](const std::string& Error) {
			ToGame(Weak, [Error](FUnrealPeer& Self) {
				if (Self.bClosed) {
					return;
				}
				if (!Error.empty()) {
					Self.FinishSdp("WebRTC could not describe this side of the connection: " + Error);
					return;
				}
				Self.bLocalSet = true;
				if (Self.bGathered) {
					Self.FinishSdp(std::string());
					return;
				}
				// No trickle: wait for every address, but not longer than 3 seconds.
				std::weak_ptr<FUnrealPeer> Later = Self.shared_from_this();
				Self.GatherTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Later](float /*DeltaTime*/) -> bool {
					if (std::shared_ptr<FUnrealPeer> Strong = Later.lock()) {
						Strong->GatherTicker.Reset();
						Strong->FinishSdp(std::string());
					}
					return false;
				}), GatherSeconds);
			});
		}));
	}

	void FailSdpLater(const std::string& Error)
	{
		// (Never answer from inside the call that asked.)
		ToGame(shared_from_this(), [Error](FUnrealPeer& Self) {
			Self.FinishSdp(Error);
		});
	}

	void FinishSdp(const std::string& Error)
	{
		StopGatherTicker();
		if (!SdpDone) {
			return;
		}
		FSdpDone Done = MoveTemp(SdpDone);
		SdpDone = nullptr;
		if (!Error.empty()) {
			Done(std::string(), Error);
			return;
		}
		UE_LOG(LogGameFuse, Verbose, TEXT("P2P Multiplayer: this side of the connection is described (%s)."), bGathered ? TEXT("every address found") : TEXT("after the 3 second wait for addresses"));
		std::string Sdp;
		rtc::scoped_refptr<webrtc::PeerConnectionInterface> Connection = Core->GetConnection();
		const webrtc::SessionDescriptionInterface* Local = Connection ? Connection->local_description() : nullptr;
		if (!Local || !Local->ToString(&Sdp) || Sdp.empty()) {
			Done(std::string(), "WebRTC gave no description of this side of the connection");
			return;
		}
		Done(Sdp, std::string());
	}

	void StopGatherTicker()
	{
		if (GatherTicker.IsValid()) {
			FTSTicker::GetCoreTicker().RemoveTicker(GatherTicker);
			GatherTicker.Reset();
		}
	}
};

void FPeerCore::OnDataChannel(rtc::scoped_refptr<webrtc::DataChannelInterface> NewChannel)
{
	if (!NewChannel || NewChannel->label() != "gf" || !AdoptChannel(NewChannel)) {
		return;
	}
	if (NewChannel->state() == webrtc::DataChannelInterface::kOpen) {
		ToGame(Owner, [](FUnrealPeer& Peer) { Peer.HandleOpen(); });
	}
}

void FPeerCore::OnIceGatheringChange(webrtc::PeerConnectionInterface::IceGatheringState NewState)
{
	if (NewState == webrtc::PeerConnectionInterface::kIceGatheringComplete) {
		ToGame(Owner, [](FUnrealPeer& Peer) { Peer.HandleGatheringComplete(); });
	}
}

void FPeerCore::OnConnectionChange(webrtc::PeerConnectionInterface::PeerConnectionState NewState)
{
	switch (NewState) {
		case webrtc::PeerConnectionInterface::PeerConnectionState::kConnected:
			ToGame(Owner, [](FUnrealPeer& Peer) { Peer.HandleDisconnected(false); });
			break;
		case webrtc::PeerConnectionInterface::PeerConnectionState::kDisconnected:
			ToGame(Owner, [](FUnrealPeer& Peer) { Peer.HandleDisconnected(true); });
			break;
		case webrtc::PeerConnectionInterface::PeerConnectionState::kFailed:
		case webrtc::PeerConnectionInterface::PeerConnectionState::kClosed:
			ToGame(Owner, [](FUnrealPeer& Peer) { Peer.HandleClosed(); });
			break;
		default:
			break;
	}
}

void FPeerCore::OnStateChange()
{
	rtc::scoped_refptr<webrtc::DataChannelInterface> Current = GetChannel();
	if (!Current) {
		return;
	}
	const webrtc::DataChannelInterface::DataState State = Current->state();
	if (State == webrtc::DataChannelInterface::kOpen) {
		ToGame(Owner, [](FUnrealPeer& Peer) { Peer.HandleOpen(); });
	} else if (State == webrtc::DataChannelInterface::kClosed) {
		ToGame(Owner, [](FUnrealPeer& Peer) { Peer.HandleClosed(); });
	}
}

void FPeerCore::OnMessage(const webrtc::DataBuffer& Buffer)
{
	if (Buffer.data.size() > 64 * 1024) {
		return; // (P2P-CONTRACT.md section 3: a frame over 64 KB is dropped before it is read)
	}
	std::string Text(Buffer.data.data<char>(), Buffer.data.size());
	ToGame(Owner, [Text = MoveTemp(Text)](FUnrealPeer& Peer) { Peer.HandleMessage(Text); });
}

class FUnrealPeerFactory : public GameFuseMP::IP2PPeerFactory
{
public:

	virtual std::string Unavailable() const override
	{
		return std::string();
	}

	virtual std::shared_ptr<GameFuseMP::IP2PPeer> Create(const std::vector<GameFuseMP::FP2PIceServer>& IceServers, GameFuseMP::FP2PPeerEvents Events) override
	{
		if (!Runtime) {
			Runtime = FRuntime::Get();
		}
		if (!Runtime->Factory) {
			return nullptr;
		}
		std::shared_ptr<FUnrealPeer> Peer = std::make_shared<FUnrealPeer>(Runtime, MoveTemp(Events));
		Peer->Init(IceServers);
		return Peer;
	}

private:

	std::shared_ptr<FRuntime> Runtime;
};

} // namespace P2PWebRTCDetail

std::shared_ptr<GameFuseMP::IP2PPeerFactory> MakeP2PPeerFactory()
{
	return std::make_shared<P2PWebRTCDetail::FUnrealPeerFactory>();
}

bool HasWebRTC()
{
	return true;
}

} // namespace GameFuseMPUnreal

#else // GAMEFUSE_WITH_WEBRTC

namespace GameFuseMPUnreal {

namespace P2PWebRTCDetail {

class FNoPeerFactory : public GameFuseMP::IP2PPeerFactory
{
public:

	virtual std::string Unavailable() const override
	{
		return "Unreal Engine has no WebRTC library for this platform (it has one for Windows, Linux x64, Mac, iOS and Android).";
	}

	virtual std::shared_ptr<GameFuseMP::IP2PPeer> Create(const std::vector<GameFuseMP::FP2PIceServer>& /*IceServers*/, GameFuseMP::FP2PPeerEvents /*Events*/) override
	{
		return nullptr;
	}
};

} // namespace P2PWebRTCDetail

std::shared_ptr<GameFuseMP::IP2PPeerFactory> MakeP2PPeerFactory()
{
	return std::make_shared<P2PWebRTCDetail::FNoPeerFactory>();
}

bool HasWebRTC()
{
	return false;
}

} // namespace GameFuseMPUnreal

#endif // GAMEFUSE_WITH_WEBRTC
