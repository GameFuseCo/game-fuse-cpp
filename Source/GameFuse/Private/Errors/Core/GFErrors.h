/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// GameFuse error catcher core: the saved queue, flood limits, request bodies and what to do
// with each answer from POST /api/v3/errors.
//
// Plain C++17 with no Unreal includes (like Multiplayer/Core, whose JSON value it reuses), so
// the standalone tests in Tests/Standalone compile exactly the code the plugin ships. It is not
// thread safe: the Unreal layer (GameFuseErrorCatcher.cpp) holds a lock around every call.

#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "../../Multiplayer/Core/GFMPValue.h"

namespace GameFuseErrors {

using GameFuseMP::Value;

/** Limits from the contract (errors/CONTRACT.md). */
struct FLimits
{
	size_t MaxQueued = 50;      // events kept on disk; the oldest are dropped
	size_t BatchSize = 25;      // events per request
	double BatchDelay = 2.0;    // seconds between the first new event and sending
	size_t PerMinute = 30;      // events a minute from this player
	size_t SamePerMinute = 5;   // events a minute with the same type + message
	size_t MaxMessage = 1000;   // characters
	size_t MaxType = 200;
	size_t MaxStack = 16000;
	size_t MaxShort = 200;      // os, device
	size_t MaxContextBytes = 4096;
};

/** The fields of one event. Empty strings and a zero user id are left out of the JSON. */
struct FEventFields
{
	std::string Level = "error"; // "error", "exception" or "crash"
	std::string Type;
	std::string Message;
	std::string Stack;
	bool bHandled = false;
	std::string Platform;
	std::string Sdk;
	std::string Release;
	std::string Os;
	std::string Device;
	int64_t UserId = 0;
	std::string OccurredAt; // ISO 8601
	bool bFromLastSession = false;
	Value Context;          // an object, or null for none
	std::string Fingerprint;
};

/** Cuts UTF-8 text to at most MaxCharacters code points (never inside a character). */
std::string Truncate(const std::string& Text, size_t MaxCharacters);

/** Builds the JSON object for one event, applying the length limits. */
Value MakeEvent(const FEventFields& Fields, const FLimits& Limits = FLimits());

/** The request body: {"game_id", "game_token", "events"}. */
std::string BuildBody(int64_t GameId, const std::string& GameToken, const std::vector<Value>& Events);

/** What an answer means for the events that were sent. */
enum class EOutcome
{
	Remove,     // 202 or 400: drop them from the queue
	RemoveStop, // 401: drop them and stop sending this session
	Keep        // 429, 5xx, network error (status 0) or anything else: keep and try later
};

EOutcome ClassifyStatus(int Status);

/** At most PerMinute events a minute, and SamePerMinute with the same type + message. */
class FRateLimiter
{
public:

	explicit FRateLimiter(const FLimits& InLimits = FLimits()) : Limits(InLimits) {}

	/** Whether an event may be queued at time Now (seconds); counts it if so. */
	bool Allow(const std::string& Type, const std::string& Message, double Now);

private:

	struct FEntry
	{
		double Time;
		std::string Key;
	};

	FLimits Limits;
	std::deque<FEntry> Recent; // events allowed in the last minute
};

/**
 * The queue and the sending schedule. Events are saved (SaveText) before they are sent; a
 * batch goes out BatchDelay seconds after the first new event (at once for urgent ones) and
 * after an answer that keeps the events, nothing is sent again until a new event arrives.
 */
class FReporter
{
public:

	explicit FReporter(const FLimits& InLimits = FLimits());

	/**
	 * Queues an event (from MakeEvent) and returns its id for Find, or 0 if the flood limits
	 * dropped it. bUrgent (a crash) sends at the next chance instead of after BatchDelay.
	 */
	uint64_t Add(Value Event, double Now, bool bUrgent = false);

	/** Queues an event without the flood limits (used for crashes). Returns its id. */
	uint64_t AddUnlimited(Value Event, double Now, bool bUrgent);

	/** The queued event with this id (to update it), or nullptr. */
	Value* Find(uint64_t Id);

	/**
	 * Reads the queue saved by the last run (a JSON array of events) in front of the current
	 * queue, marks those events from_last_session and schedules sending them now. Returns how
	 * many were read (0 for missing or broken text).
	 */
	size_t LoadSaved(const std::string& Text, double Now);

	/** The queue as JSON text for the file (an array of events). */
	std::string SaveText() const;

	/** True when the queue changed since the last MarkSaved. */
	bool IsDirty() const { return bDirty; }
	void MarkSaved() { bDirty = false; }

	/** Whether a batch should be sent now. */
	bool IsDue(double Now) const;

	/**
	 * Takes the next batch (up to BatchSize of the oldest events) and writes its body.
	 * Returns false if nothing is due or a batch is already out.
	 */
	bool BeginSend(int64_t GameId, const std::string& GameToken, double Now, std::string& OutBody);

	/** Handles the answer to the batch from BeginSend (Status 0 for a network error). */
	EOutcome FinishSend(int Status, double Now);

	bool IsSending() const { return bSending; }
	bool IsStopped() const { return bStopped; }
	size_t Size() const { return Queue.size(); }

	/** The queued events, oldest first (for tests and the crash path). */
	std::vector<Value> Events() const;

private:

	struct FQueued
	{
		uint64_t Id;
		Value Event;
	};

	void Push(FQueued Item);
	void Schedule(double At);

	FLimits Limits;
	FRateLimiter Limiter;
	std::deque<FQueued> Queue;
	std::vector<uint64_t> InFlight;
	uint64_t NextId = 1;
	double DueAt = -1; // < 0: nothing scheduled
	bool bSending = false;
	bool bStopped = false;
	bool bDirty = false;
};

} // namespace GameFuseErrors
