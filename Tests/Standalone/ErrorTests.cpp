// Unit tests for the error catcher core (Source/GameFuse/Private/Errors/Core): event JSON,
// limits, the saved queue, batching and what each answer from /api/v3/errors does.

#include <string>
#include <vector>

#include "GFErrors.h"
#include "GFMPJson.h"
#include "TestFramework.h"

using namespace GameFuseErrors;

namespace {

Value Event(const std::string& Message, const std::string& Type = "")
{
	FEventFields Fields;
	Fields.Message = Message;
	Fields.Type = Type;
	return MakeEvent(Fields);
}

Value ParseJson(const std::string& Text)
{
	Value Out;
	GameFuseMP::Json::Parse(Text, Out);
	return Out;
}

} // namespace

UNIT_TEST("errors: event fields, defaults and length limits")
{
	FEventFields Fields;
	Fields.Level = "crash";
	Fields.Type = std::string(300, 'T');
	Fields.Message = std::string(1500, 'm');
	Fields.Stack = std::string(20000, 's');
	Fields.bHandled = true;
	Fields.Platform = "unreal";
	Fields.Sdk = "game-fuse-cpp 3.1.0";
	Fields.Release = "1.0.3";
	Fields.Os = std::string(250, 'o');
	Fields.UserId = 4512;
	Fields.OccurredAt = "2026-12-01T18:03:11.402Z";
	Fields.Context = Value::MakeObject();
	Fields.Context.Set("map", "Level2");
	const Value E = MakeEvent(Fields);
	CHECK_EQ(E.Get("level").AsString(), std::string("crash"));
	CHECK_EQ(E.Get("type").AsString().size(), size_t(200));
	CHECK_EQ(E.Get("message").AsString().size(), size_t(1000));
	CHECK_EQ(E.Get("stack").AsString().size(), size_t(16000));
	CHECK_EQ(E.Get("os").AsString().size(), size_t(200));
	CHECK(E.Get("handled").AsBool());
	CHECK_EQ(E.Get("platform").AsString(), std::string("unreal"));
	CHECK_EQ(E.Get("user_id").AsInt(), int64_t(4512));
	CHECK_EQ(E.Get("context").Get("map").AsString(), std::string("Level2"));
	CHECK(E.Get("from_last_session").IsBool() && !E.Get("from_last_session").AsBool());
	CHECK(E.Find("device") == nullptr);
	CHECK(E.Find("fingerprint") == nullptr);

	const Value Plain = Event("");
	CHECK_EQ(Plain.Get("level").AsString(), std::string("error"));
	CHECK(!Plain.Get("message").AsString().empty());
	CHECK(Plain.Find("user_id") == nullptr);
	CHECK(Plain.Find("type") == nullptr);
	CHECK(Plain.Find("context") == nullptr);

	FEventFields Big;
	Big.Message = "x";
	Big.Context = Value::MakeObject();
	Big.Context.Set("blob", std::string(5000, 'b'));
	CHECK(MakeEvent(Big).Find("context") == nullptr);
}

UNIT_TEST("errors: truncation counts characters and never splits one")
{
	CHECK_EQ(Truncate("hello", 3), std::string("hel"));
	CHECK_EQ(Truncate("hello", 10), std::string("hello"));
	const std::string Accents = "\xC3\xA9\xC3\xA9\xC3\xA9"; // three e-acute, 6 bytes
	CHECK_EQ(Truncate(Accents, 2), std::string("\xC3\xA9\xC3\xA9"));
	const std::string Emoji = "a\xF0\x9F\x98\x80" "b";
	CHECK_EQ(Truncate(Emoji, 2), std::string("a\xF0\x9F\x98\x80"));
	CHECK_EQ(Truncate(Emoji, 1), std::string("a"));
	CHECK_EQ(Truncate("", 0), std::string(""));
}

UNIT_TEST("errors: request body")
{
	const std::string Body = BuildBody(12, "abc", {Event("one"), Event("two")});
	const Value Parsed = ParseJson(Body);
	CHECK_EQ(Parsed.Get("game_id").AsInt(), int64_t(12));
	CHECK_EQ(Parsed.Get("game_token").AsString(), std::string("abc"));
	REQUIRE(Parsed.Get("events").IsArray());
	CHECK_EQ(Parsed.Get("events").Size(), size_t(2));
	CHECK_EQ(Parsed.Get("events").At(1).Get("message").AsString(), std::string("two"));
}

UNIT_TEST("errors: status handling")
{
	CHECK(ClassifyStatus(202) == EOutcome::Remove);
	CHECK(ClassifyStatus(400) == EOutcome::Remove);
	CHECK(ClassifyStatus(401) == EOutcome::RemoveStop);
	CHECK(ClassifyStatus(429) == EOutcome::Keep);
	CHECK(ClassifyStatus(500) == EOutcome::Keep);
	CHECK(ClassifyStatus(503) == EOutcome::Keep);
	CHECK(ClassifyStatus(0) == EOutcome::Keep);
}

UNIT_TEST("errors: flood limits, 30 a minute and the same error 5 a minute")
{
	FRateLimiter Limiter;
	int Allowed = 0;
	for (int Index = 0; Index < 10; ++Index) {
		Allowed += Limiter.Allow("T", "same", 0) ? 1 : 0;
	}
	CHECK_EQ(Allowed, 5);
	CHECK(Limiter.Allow("Other", "same", 1)); // a different type is a different error
	for (int Index = 0; Index < 40; ++Index) {
		Allowed += Limiter.Allow("T", "message " + std::to_string(Index), 2) ? 1 : 0;
	}
	CHECK_EQ(Allowed, 5 + 24); // 30 in all, counting the "Other" one
	CHECK(!Limiter.Allow("T", "new", 59.9));
	CHECK(Limiter.Allow("T", "same", 60.0)); // the first ones are a minute old now
}

UNIT_TEST("errors: queue keeps 50, saves before sending, sends in batches of 25 after 2 s")
{
	FReporter Reporter;
	for (int Index = 0; Index < 60; ++Index) {
		CHECK(Reporter.AddUnlimited(Event("e" + std::to_string(Index)), 0, false) != 0);
	}
	CHECK_EQ(Reporter.Size(), size_t(50));
	CHECK_EQ(Reporter.Events().front().Get("message").AsString(), std::string("e10")); // the oldest went
	CHECK(Reporter.IsDirty());
	const Value Saved = ParseJson(Reporter.SaveText());
	CHECK_EQ(Saved.Size(), size_t(50));
	Reporter.MarkSaved();

	std::string Body;
	CHECK(!Reporter.IsDue(1.9));
	CHECK(!Reporter.BeginSend(1, "t", 1.9, Body));
	REQUIRE(Reporter.BeginSend(1, "t", 2.0, Body));
	CHECK_EQ(ParseJson(Body).Get("events").Size(), size_t(25));
	CHECK(Reporter.IsSending());
	CHECK(!Reporter.BeginSend(1, "t", 2.0, Body)); // one batch at a time

	// An event that arrives while the batch is out is not lost when the answer removes the batch.
	Reporter.AddUnlimited(Event("during"), 2.5, false);
	CHECK(Reporter.FinishSend(202, 3) == EOutcome::Remove);
	CHECK_EQ(Reporter.Size(), size_t(26));
	CHECK(Reporter.IsDirty());
	CHECK(Reporter.IsDue(3)); // the rest goes at once
	REQUIRE(Reporter.BeginSend(1, "t", 3, Body));
	CHECK_EQ(ParseJson(Body).Get("events").At(0).Get("message").AsString(), std::string("e35"));
	CHECK(Reporter.FinishSend(202, 4) == EOutcome::Remove);
	REQUIRE(Reporter.BeginSend(1, "t", 4, Body));
	CHECK_EQ(ParseJson(Body).Get("events").Size(), size_t(1));
	CHECK(Reporter.FinishSend(202, 5) == EOutcome::Remove);
	CHECK_EQ(Reporter.Size(), size_t(0));
	CHECK(!Reporter.IsDue(100));
}

UNIT_TEST("errors: 429 and 5xx keep the events until the next new event; 400 drops; 401 stops")
{
	FReporter Reporter;
	Reporter.Add(Event("a"), 0);
	std::string Body;
	REQUIRE(Reporter.BeginSend(1, "t", 2, Body));
	CHECK(Reporter.FinishSend(429, 2.1) == EOutcome::Keep);
	CHECK_EQ(Reporter.Size(), size_t(1));
	CHECK(!Reporter.IsDue(100)); // no retry loop
	Reporter.Add(Event("b"), 100);
	CHECK(Reporter.IsDue(102));
	REQUIRE(Reporter.BeginSend(1, "t", 102, Body));
	CHECK_EQ(ParseJson(Body).Get("events").Size(), size_t(2));
	CHECK(Reporter.FinishSend(0, 103) == EOutcome::Keep); // network error
	CHECK_EQ(Reporter.Size(), size_t(2));

	Reporter.Add(Event("c"), 200);
	REQUIRE(Reporter.BeginSend(1, "t", 202, Body));
	CHECK(Reporter.FinishSend(400, 203) == EOutcome::Remove);
	CHECK_EQ(Reporter.Size(), size_t(0));

	Reporter.Add(Event("d"), 300);
	REQUIRE(Reporter.BeginSend(1, "bad", 302, Body));
	CHECK(Reporter.FinishSend(401, 303) == EOutcome::RemoveStop);
	CHECK_EQ(Reporter.Size(), size_t(0));
	CHECK(Reporter.IsStopped());
	Reporter.Add(Event("e"), 400);
	CHECK(!Reporter.IsDue(1000)); // nothing more this session
	CHECK_EQ(Reporter.Size(), size_t(1)); // but it is still saved for the next start
}

UNIT_TEST("errors: flood limits apply to Add, crashes are urgent")
{
	FReporter Reporter;
	int Queued = 0;
	for (int Index = 0; Index < 8; ++Index) {
		Queued += Reporter.Add(Event("same", "T"), 0) != 0 ? 1 : 0;
	}
	CHECK_EQ(Queued, 5);
	FReporter Crashes;
	Crashes.AddUnlimited(Event("boom", "Fatal"), 10, true);
	CHECK(Crashes.IsDue(10));
}

UNIT_TEST("errors: the queue from the last run is sent first with from_last_session")
{
	FReporter Last;
	Last.Add(Event("old one"), 0);
	Last.Add(Event("old two"), 0);
	const std::string Text = Last.SaveText();

	FReporter Reporter;
	Reporter.Add(Event("new"), 50);
	CHECK_EQ(Reporter.LoadSaved(Text, 50), size_t(2));
	CHECK(Reporter.IsDue(50)); // at once, not after 2 s
	const std::vector<Value> Events = Reporter.Events();
	REQUIRE(Events.size() == 3);
	CHECK_EQ(Events[0].Get("message").AsString(), std::string("old one"));
	CHECK(Events[0].Get("from_last_session").AsBool());
	CHECK(Events[1].Get("from_last_session").AsBool());
	CHECK(!Events[2].Get("from_last_session").AsBool());

	FReporter Broken;
	CHECK_EQ(Broken.LoadSaved("", 0), size_t(0));
	CHECK_EQ(Broken.LoadSaved("{not json", 0), size_t(0));
	CHECK_EQ(Broken.LoadSaved("{\"a\":1}", 0), size_t(0));
	CHECK_EQ(Broken.LoadSaved("[1, {\"x\":2}, {\"message\":\"ok\",\"level\":\"crash\"}]", 0), size_t(1));
	CHECK_EQ(Broken.Size(), size_t(1));

	// Too many saved: the oldest are dropped down to 50.
	FReporter Full;
	for (int Index = 0; Index < 40; ++Index) {
		Full.AddUnlimited(Event("now " + std::to_string(Index)), 0, false);
	}
	CHECK_EQ(Full.LoadSaved(Reporter.SaveText() + "", 0), size_t(3));
	Value Many = Value::MakeArray();
	for (int Index = 0; Index < 30; ++Index) {
		Many.Push(Event("saved " + std::to_string(Index)));
	}
	CHECK_EQ(Full.LoadSaved(GameFuseMP::Json::Write(Many), 0), size_t(30));
	CHECK_EQ(Full.Size(), size_t(50));
	CHECK_EQ(Full.Events().back().Get("message").AsString(), std::string("now 39"));
}

UNIT_TEST("errors: a queued event can be updated (crash stack added later)")
{
	FReporter Reporter;
	const uint64_t Id = Reporter.AddUnlimited(Event("Fatal error"), 0, true);
	Reporter.MarkSaved();
	Value* Found = Reporter.Find(Id);
	REQUIRE(Found != nullptr);
	Found->Set("stack", "frame 1\nframe 2");
	CHECK(Reporter.IsDirty());
	CHECK_EQ(Reporter.Events()[0].Get("stack").AsString(), std::string("frame 1\nframe 2"));
	CHECK(Reporter.Find(999) == nullptr);
}
