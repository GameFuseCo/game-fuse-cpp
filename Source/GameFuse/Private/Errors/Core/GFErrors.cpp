/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "GFErrors.h"

#include <algorithm>
#include <utility>

#include "../../Multiplayer/Core/GFMPJson.h"

namespace GameFuseErrors {

std::string Truncate(const std::string& Text, size_t MaxCharacters)
{
	size_t Characters = 0;
	for (size_t Index = 0; Index < Text.size(); ++Index) {
		const unsigned char Byte = static_cast<unsigned char>(Text[Index]);
		if ((Byte & 0xC0) != 0x80) { // the first byte of a character
			if (Characters == MaxCharacters) {
				return Text.substr(0, Index);
			}
			++Characters;
		}
	}
	return Text;
}

Value MakeEvent(const FEventFields& Fields, const FLimits& Limits)
{
	Value Event = Value::MakeObject();
	Event.Set("level", Fields.Level.empty() ? std::string("error") : Fields.Level);
	if (!Fields.Type.empty()) {
		Event.Set("type", Truncate(Fields.Type, Limits.MaxType));
	}
	Event.Set("message", Fields.Message.empty() ? std::string("(no message)") : Truncate(Fields.Message, Limits.MaxMessage));
	if (!Fields.Stack.empty()) {
		Event.Set("stack", Truncate(Fields.Stack, Limits.MaxStack));
	}
	Event.Set("handled", Fields.bHandled);
	const std::pair<const char*, const std::string*> ShortFields[] = {
		{"platform", &Fields.Platform}, {"sdk", &Fields.Sdk}, {"release", &Fields.Release},
		{"os", &Fields.Os}, {"device", &Fields.Device}, {"occurred_at", &Fields.OccurredAt},
		{"fingerprint", &Fields.Fingerprint},
	};
	for (const auto& Field : ShortFields) {
		if (!Field.second->empty()) {
			Event.Set(Field.first, Truncate(*Field.second, Limits.MaxShort));
		}
	}
	if (Fields.UserId > 0) {
		Event.Set("user_id", static_cast<long long>(Fields.UserId));
	}
	Event.Set("from_last_session", Fields.bFromLastSession);
	// The server drops a context over 4 KB; leave it out here so the queue stays small.
	if (Fields.Context.IsObject() && Fields.Context.Size() > 0 && GameFuseMP::Json::Write(Fields.Context).size() <= Limits.MaxContextBytes) {
		Event.Set("context", Fields.Context);
	}
	return Event;
}

std::string BuildBody(int64_t GameId, const std::string& GameToken, const std::vector<Value>& Events)
{
	Value Body = Value::MakeObject();
	Body.Set("game_id", static_cast<long long>(GameId));
	Body.Set("game_token", GameToken);
	Body.Set("events", Value::MakeArray(Events));
	return GameFuseMP::Json::Write(Body);
}

EOutcome ClassifyStatus(int Status)
{
	if (Status == 202 || Status == 200 || Status == 201 || Status == 400) {
		return EOutcome::Remove;
	}
	if (Status == 401) {
		return EOutcome::RemoveStop;
	}
	return EOutcome::Keep;
}

// ---- FRateLimiter ----

bool FRateLimiter::Allow(const std::string& Type, const std::string& Message, double Now)
{
	while (!Recent.empty() && Now - Recent.front().Time >= 60.0) {
		Recent.pop_front();
	}
	if (Recent.size() >= Limits.PerMinute) {
		return false;
	}
	std::string Key = Type;
	Key.push_back('\n');
	Key += Message;
	size_t Same = 0;
	for (const FEntry& Entry : Recent) {
		if (Entry.Key == Key) {
			++Same;
		}
	}
	if (Same >= Limits.SamePerMinute) {
		return false;
	}
	Recent.push_back(FEntry{Now, std::move(Key)});
	return true;
}

// ---- FReporter ----

FReporter::FReporter(const FLimits& InLimits) : Limits(InLimits), Limiter(InLimits)
{
}

uint64_t FReporter::Add(Value Event, double Now, bool bUrgent)
{
	if (!Limiter.Allow(Event.Get("type").AsString(), Event.Get("message").AsString(), Now)) {
		return 0;
	}
	return AddUnlimited(std::move(Event), Now, bUrgent);
}

uint64_t FReporter::AddUnlimited(Value Event, double Now, bool bUrgent)
{
	const uint64_t Id = NextId++;
	Push(FQueued{Id, std::move(Event)});
	Schedule(bUrgent ? Now : Now + Limits.BatchDelay);
	return Id;
}

Value* FReporter::Find(uint64_t Id)
{
	for (FQueued& Item : Queue) {
		if (Item.Id == Id) {
			bDirty = true; // the caller is about to change it
			return &Item.Event;
		}
	}
	return nullptr;
}

size_t FReporter::LoadSaved(const std::string& Text, double Now)
{
	Value Saved;
	if (Text.empty() || !GameFuseMP::Json::Parse(Text, Saved) || !Saved.IsArray()) {
		return 0;
	}
	std::deque<FQueued> Loaded;
	for (const Value& Item : Saved.Items()) {
		if (!Item.IsObject() || !Item.Get("message").IsString()) {
			continue;
		}
		Value Event = Item;
		Event.Set("from_last_session", true);
		Loaded.push_back(FQueued{NextId++, std::move(Event)});
	}
	const size_t Count = Loaded.size();
	if (Count == 0) {
		return 0;
	}
	for (FQueued& Item : Queue) {
		Loaded.push_back(std::move(Item));
	}
	Queue.clear();
	for (FQueued& Item : Loaded) {
		Push(std::move(Item));
	}
	Schedule(Now);
	return Count;
}

std::string FReporter::SaveText() const
{
	return GameFuseMP::Json::Write(Value::MakeArray(Events()));
}

std::vector<Value> FReporter::Events() const
{
	std::vector<Value> Out;
	Out.reserve(Queue.size());
	for (const FQueued& Item : Queue) {
		Out.push_back(Item.Event);
	}
	return Out;
}

bool FReporter::IsDue(double Now) const
{
	return !bStopped && !bSending && !Queue.empty() && DueAt >= 0 && Now >= DueAt;
}

bool FReporter::BeginSend(int64_t GameId, const std::string& GameToken, double Now, std::string& OutBody)
{
	if (!IsDue(Now)) {
		return false;
	}
	std::vector<Value> Batch;
	InFlight.clear();
	for (const FQueued& Item : Queue) {
		if (Batch.size() >= Limits.BatchSize) {
			break;
		}
		Batch.push_back(Item.Event);
		InFlight.push_back(Item.Id);
	}
	OutBody = BuildBody(GameId, GameToken, Batch);
	bSending = true;
	DueAt = -1;
	return true;
}

EOutcome FReporter::FinishSend(int Status, double Now)
{
	const EOutcome Outcome = ClassifyStatus(Status);
	bSending = false;
	if (Outcome == EOutcome::Keep) {
		// Try again with the next new event (or the next start), not in a loop.
		DueAt = -1;
	} else {
		const size_t Before = Queue.size();
		Queue.erase(std::remove_if(Queue.begin(), Queue.end(), [this](const FQueued& Item) {
			return std::find(InFlight.begin(), InFlight.end(), Item.Id) != InFlight.end();
		}), Queue.end());
		if (Queue.size() != Before) {
			bDirty = true;
		}
		if (Outcome == EOutcome::RemoveStop) {
			bStopped = true;
		} else if (!Queue.empty()) {
			Schedule(Now); // more than one batch was waiting, or events came in meanwhile
		}
	}
	InFlight.clear();
	return Outcome;
}

void FReporter::Push(FQueued Item)
{
	Queue.push_back(std::move(Item));
	while (Queue.size() > Limits.MaxQueued) {
		Queue.pop_front();
	}
	bDirty = true;
}

void FReporter::Schedule(double At)
{
	if (DueAt < 0 || At < DueAt) {
		DueAt = At;
	}
}

} // namespace GameFuseErrors
