/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// The error catcher behind UGameFuseManager::CatchErrors / SendError. One per process (it
// outlives game instances so it can still write a crash at the very end). It:
//  - listens to GLog for Error lines (level "error") and Fatal lines (level "crash"),
//  - writes a "crash" event to the queue file from FCoreDelegates::OnHandleSystemError,
//  - on desktop builds keeps a "running" marker to notice a game that did not close cleanly,
//  - saves every event to Saved/GameFuse/PendingErrors.json, then sends batches from the
//    game thread with FHttpModule to POST https://gamefuse.co/api/v3/errors.
// The queue, limits and answers are handled by the plain C++ core in Errors/Core.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "HAL/CriticalSection.h"
#include "Misc/OutputDevice.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include <atomic>
#include <string>

#include "Errors/Core/GFErrors.h"

class UGameFuseManager;

class FGameFuseErrorCatcher : public FOutputDevice
{
public:

	/** The catcher (created on first use, never destroyed). */
	static FGameFuseErrorCatcher& Get();

	/** Turns on catching (game thread). Safe to call more than once. */
	void CatchErrors(const FString& Release, bool bCaptureLoggedErrors);

	/** Queues an event from any thread. Level "error", "exception" or "crash". */
	void Report(const FString& Level, const FString& Type, const FString& Message, const FString& Stack, bool bHandled, const TMap<FString, FString>& Context);

	/** The manager whose game id / token / signed-in user the events use (game thread). */
	void RegisterManager(UGameFuseManager* Manager);
	void UnregisterManager(UGameFuseManager* Manager);

	// FOutputDevice (any thread; the redirector serializes calls into one device at a time unless
	// CanBeUsedOnMultipleThreads, and leaves us out while the engine panics/crashes, where
	// OnSystemError takes over).
	using FOutputDevice::Serialize; // keep the (..., double Time) overload visible (-Woverloaded-virtual)
	virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) override;
	virtual bool CanBeUsedOnAnyThread() const override { return true; }

private:

	FGameFuseErrorCatcher();

	/** Ticker, info and the queue left from the last run (game thread, once). */
	void EnsureStarted();
	bool Tick(float DeltaTime);
	void RefreshFromManager();
	void SaveIfDirty();
	void SendIfDue();
	void OnSent(uint32 Serial, int32 Status);
	void OnSystemError();
	void OnExit();

	/** Builds an event with the platform fields filled. Call with Lock held. */
	GameFuseErrors::Value MakeEventLocked(const FString& Level, const FString& Type, const FString& Message, const FString& Stack, bool bHandled, const TMap<FString, FString>& Context, bool bFromLastSession = false) const;

	/** Writes the queue file now (any thread). */
	void WriteQueueFile(const std::string& Text) const;

	FCriticalSection Lock;
	GameFuseErrors::FReporter Reporter;

	// Filled on the game thread, read under Lock.
	FString Sdk;
	FString Release;
	FString Os;
	FString Device;
	FString MapName;
	int64 UserId = 0;

	FString QueuePath;
	FString MarkerPath;

	// Game thread only.
	TWeakObjectPtr<UGameFuseManager> Manager;
	FTSTicker::FDelegateHandle TickerHandle;
	bool bHooked = false;
	uint32 SendSerial = 0;                     // the request OnSent answers for
	bool bMarkerChecked = false;

	std::atomic<bool> bStarted{false};         // set on the game thread, read from any
	std::atomic<bool> bCapturing{false};       // CatchErrors is on
	std::atomic<bool> bCaptureLogged{false};   // also logged errors
	std::atomic<bool> bSending{false};         // a request of ours is out
	std::atomic<bool> bCrashWritten{false};
	uint64 FatalEventId = 0;                   // under Lock
};
