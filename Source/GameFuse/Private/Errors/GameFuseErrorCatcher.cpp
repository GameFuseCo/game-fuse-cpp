/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "Errors/GameFuseErrorCatcher.h"

#include "Async/Async.h"
#include "CoreGlobals.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GeneralProjectSettings.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformProperties.h"
#include "HAL/PlatformStackWalk.h"
#include "HAL/PlatformTime.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"

#include "Library/GameFuseLog.h"
#include "Multiplayer/Core/GFMPJson.h"
#include "Multiplayer/GameFuseMultiplayerPlatform.h"
#include "Subsystems/GameFuseManager.h"
#include "Subsystems/GameFuseUser.h"

// (A named namespace rather than an anonymous one, so unity builds cannot collide it with another file's helpers.)
namespace GameFuseErrorCatcherDetail {

const TCHAR* const ErrorsUrl = TEXT("https://gamefuse.co/api/v3/errors");

/** Set while this thread runs catcher code: log lines it causes are not reported (no loops). */
thread_local bool bInsideCatcher = false;

struct FInsideCatcher
{
	bool bWas;
	FInsideCatcher() : bWas(bInsideCatcher) { bInsideCatcher = true; }
	~FInsideCatcher() { bInsideCatcher = bWas; }
};

/** Log categories an error request of ours can produce lines in. */
bool IsSendingCategory(const FName& Category)
{
	static const FName LogHttp(TEXT("LogHttp"));
	static const FName LogSockets(TEXT("LogSockets"));
	static const FName LogSSL(TEXT("LogSSL"));
	static const FName LogCurl(TEXT("LogCurl"));
	return Category == LogHttp || Category == LogSockets || Category == LogSSL || Category == LogCurl;
}

/** A frame line of a logged call stack (an ensure or a fatal error logs one Error line per frame). */
bool IsCallstackLine(const TCHAR* Line)
{
	return FCString::Strstr(Line, TEXT("[Callstack]")) != nullptr;
}

/** First non-empty line of Text. */
FString FirstLine(const FString& Text)
{
	TArray<FString> Lines;
	Text.ParseIntoArrayLines(Lines, true);
	for (const FString& Line : Lines) {
		FString Trimmed = Line.TrimStartAndEnd();
		if (!Trimmed.IsEmpty()) {
			return Trimmed;
		}
	}
	return FString();
}

} // namespace GameFuseErrorCatcherDetail

FGameFuseErrorCatcher& FGameFuseErrorCatcher::Get()
{
	// Never deleted: it must still be there for a crash or a log line at the very end.
	static FGameFuseErrorCatcher* Instance = new FGameFuseErrorCatcher();
	return *Instance;
}

FGameFuseErrorCatcher::FGameFuseErrorCatcher()
{
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("GameFuse");
	QueuePath = Dir / TEXT("PendingErrors.json");
	MarkerPath = Dir / TEXT("Running.marker");
}

void FGameFuseErrorCatcher::EnsureStarted()
{
	if (bStarted || !IsInGameThread()) {
		return;
	}
	bStarted = true;
	GameFuseErrorCatcherDetail::FInsideCatcher Guard;

	FString SdkVersion = TEXT("unknown");
	if (const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("GameFuse"))) {
		SdkVersion = Plugin->GetDescriptor().VersionName;
	}
	FString OsLabel;
	FString OsSubLabel;
	FPlatformMisc::GetOSVersions(OsLabel, OsSubLabel);
	FString OsText = OsLabel.TrimStartAndEnd();
	if (OsText.IsEmpty()) {
		OsText = FString(FPlatformProperties::IniPlatformName()) + TEXT(" ") + FPlatformMisc::GetOSVersion();
	} else if (!OsSubLabel.TrimStartAndEnd().IsEmpty()) {
		OsText += TEXT(" ") + OsSubLabel.TrimStartAndEnd();
	}
	const FString ProjectVersion = GetDefault<UGeneralProjectSettings>()->ProjectVersion;
#if PLATFORM_DESKTOP
	const FString DeviceText = FPlatformMisc::GetCPUBrand().TrimStartAndEnd();
#else
	const FString DeviceText = FPlatformMisc::GetDeviceMakeAndModel().Replace(TEXT("|"), TEXT(" ")).TrimStartAndEnd(); // "Make|Model"
#endif

	FString Saved;
	const bool bHaveSaved = FFileHelper::LoadFileToString(Saved, *QueuePath);
	{
		FScopeLock ScopeLock(&Lock);
		Sdk = TEXT("game-fuse-cpp ") + SdkVersion;
		if (Release.IsEmpty()) {
			Release = ProjectVersion;
		}
		Os = OsText;
		Device = DeviceText;
		if (bHaveSaved) {
			// The queue left by the last run goes first, marked from_last_session.
			Reporter.LoadSaved(GameFuseMPUnreal::ToStd(Saved), FPlatformTime::Seconds());
		}
	}

	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FGameFuseErrorCatcher::Tick), 0.25f);
	FCoreDelegates::OnPreExit.AddRaw(this, &FGameFuseErrorCatcher::OnExit);
	FCoreDelegates::OnExit.AddRaw(this, &FGameFuseErrorCatcher::OnExit);
}

void FGameFuseErrorCatcher::CatchErrors(const FString& InRelease, bool bCaptureLoggedErrors)
{
	if (!IsInGameThread()) {
		AsyncTask(ENamedThreads::GameThread, [this, InRelease, bCaptureLoggedErrors]() {
			CatchErrors(InRelease, bCaptureLoggedErrors);
		});
		return;
	}
	GameFuseErrorCatcherDetail::FInsideCatcher Guard;
	if (!InRelease.IsEmpty()) {
		FScopeLock ScopeLock(&Lock);
		Release = InRelease;
	}
	EnsureStarted();
	bCaptureLogged = bCaptureLoggedErrors;
	bCapturing = true;

	if (!bHooked) {
		bHooked = true;
		if (GLog) {
			GLog->AddOutputDevice(this);
		}
		FCoreDelegates::OnHandleSystemError.AddRaw(this, &FGameFuseErrorCatcher::OnSystemError);
	}

#if PLATFORM_DESKTOP && !WITH_EDITOR
	// A marker left from the last run means it did not close cleanly (and wrote no crash itself).
	if (!bMarkerChecked) {
		bMarkerChecked = true;
		IFileManager& Files = IFileManager::Get();
		if (Files.FileExists(*MarkerPath)) {
			FScopeLock ScopeLock(&Lock);
			Reporter.AddUnlimited(MakeEventLocked(TEXT("crash"), FString(), TEXT("The game closed unexpectedly last time"), FString(), false, TMap<FString, FString>(), true), FPlatformTime::Seconds(), true);
		}
		Files.MakeDirectory(*FPaths::GetPath(MarkerPath), true);
		FFileHelper::SaveStringToFile(TEXT("running"), *MarkerPath);
	}
#endif

	UE_LOG(LogGameFuse, Log, TEXT("GameFuse is catching errors%s"), bCaptureLoggedErrors ? TEXT(" (and logged errors)") : TEXT(""));
}

void FGameFuseErrorCatcher::Report(const FString& Level, const FString& Type, const FString& Message, const FString& Stack, bool bHandled, const TMap<FString, FString>& Context)
{
	GameFuseErrorCatcherDetail::FInsideCatcher Guard;
	if (!bStarted) {
		if (IsInGameThread()) {
			EnsureStarted();
		} else {
			AsyncTask(ENamedThreads::GameThread, [this]() { EnsureStarted(); });
		}
	}
	FScopeLock ScopeLock(&Lock);
	Reporter.Add(MakeEventLocked(Level, Type, Message, Stack, bHandled, Context), FPlatformTime::Seconds(), Level == TEXT("crash"));
}

void FGameFuseErrorCatcher::RegisterManager(UGameFuseManager* InManager)
{
	Manager = InManager;
}

void FGameFuseErrorCatcher::UnregisterManager(UGameFuseManager* InManager)
{
	if (Manager.Get() == InManager || !Manager.IsValid()) {
		Manager.Reset();
		// In the editor a play session has ended: stop reporting the editor's own errors until
		// the next play session calls CatchErrors again. (A packaged game only gets here at exit.)
		if (GIsEditor) {
			bCapturing = false;
		}
	}
}

GameFuseErrors::Value FGameFuseErrorCatcher::MakeEventLocked(const FString& Level, const FString& Type, const FString& Message, const FString& Stack, bool bHandled, const TMap<FString, FString>& Context, bool bFromLastSession) const
{
	GameFuseErrors::FEventFields Fields;
	Fields.Level = GameFuseMPUnreal::ToStd(Level);
	Fields.Type = GameFuseMPUnreal::ToStd(Type);
	Fields.Message = GameFuseMPUnreal::ToStd(Message.TrimStartAndEnd());
	Fields.Stack = GameFuseMPUnreal::ToStd(Stack);
	Fields.bHandled = bHandled;
	Fields.Platform = "unreal";
	Fields.Sdk = GameFuseMPUnreal::ToStd(Sdk);
	Fields.Release = GameFuseMPUnreal::ToStd(Release);
	Fields.Os = GameFuseMPUnreal::ToStd(Os);
	Fields.Device = GameFuseMPUnreal::ToStd(Device);
	Fields.UserId = UserId;
	Fields.OccurredAt = GameFuseMPUnreal::ToStd(FDateTime::UtcNow().ToIso8601());
	Fields.bFromLastSession = bFromLastSession;
	Fields.Context = GameFuseErrors::Value::MakeObject();
	if (!MapName.IsEmpty()) {
		Fields.Context.Set("map", GameFuseMPUnreal::ToStd(MapName));
	}
	for (const TPair<FString, FString>& Pair : Context) {
		Fields.Context.Set(GameFuseMPUnreal::ToStd(Pair.Key), GameFuseMPUnreal::ToStd(Pair.Value));
	}
	return GameFuseErrors::MakeEvent(Fields);
}

void FGameFuseErrorCatcher::Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category)
{
	const ELogVerbosity::Type Level = static_cast<ELogVerbosity::Type>(Verbosity & ELogVerbosity::VerbosityMask);
	if (Level != ELogVerbosity::Error && Level != ELogVerbosity::Fatal) {
		return;
	}
	if (GameFuseErrorCatcherDetail::bInsideCatcher || !bCapturing || V == nullptr) {
		return;
	}
	if (Level == ELogVerbosity::Error && !bCaptureLogged) {
		return;
	}
	if (bSending && GameFuseErrorCatcherDetail::IsSendingCategory(Category)) {
		return; // caused by sending errors
	}
	if (Level == ELogVerbosity::Error && GameFuseErrorCatcherDetail::IsCallstackLine(V)) {
		return; // one event per frame line would flood the queue
	}
	GameFuseErrorCatcherDetail::FInsideCatcher Guard;
	const FString Message(V);
	if (Level == ELogVerbosity::Error) {
		if (Message.TrimStartAndEnd().IsEmpty()) {
			return;
		}
		FScopeLock ScopeLock(&Lock);
		Reporter.Add(MakeEventLocked(TEXT("error"), Category.ToString(), Message, FString(), false, TMap<FString, FString>()), FPlatformTime::Seconds());
		return;
	}
	// Fatal: the process is about to die. Write it now; the system error handler adds the stack.
	std::string Text;
	{
		FScopeLock ScopeLock(&Lock);
		if (FatalEventId == 0) {
			FatalEventId = Reporter.AddUnlimited(MakeEventLocked(TEXT("crash"), TEXT("Fatal"), Message, FString(), false, TMap<FString, FString>()), FPlatformTime::Seconds(), true);
		}
		Text = Reporter.SaveText();
		Reporter.MarkSaved();
	}
	bCrashWritten = true;
	WriteQueueFile(Text);
	IFileManager::Get().Delete(*MarkerPath, false, false, true);
}

void FGameFuseErrorCatcher::OnSystemError()
{
	if (!bCapturing || GameFuseErrorCatcherDetail::bInsideCatcher) {
		return;
	}
	GameFuseErrorCatcherDetail::FInsideCatcher Guard;

	FString Stack(GErrorHist);
	FString Message = GameFuseErrorCatcherDetail::FirstLine(Stack);
	if (Message.IsEmpty()) {
		Message = TEXT("The game crashed");
	}
	if (!Stack.Contains(TEXT("\n"))) {
		// GErrorHist has no call stack (yet): walk this thread's stack ourselves.
		static ANSICHAR StackText[16384];
		StackText[0] = 0;
		int32 IgnoreCount = 0; // (a variable, not a literal 0, so the int32 overload is chosen over the void* ProgramCounter one)
		FPlatformStackWalk::StackWalkAndDump(StackText, sizeof(StackText), IgnoreCount);
		Stack += TEXT("\n");
		Stack += ANSI_TO_TCHAR(StackText);
	}

	// The crashing thread may be the one holding the lock; do not wait for it for long.
	bool bLocked = false;
	for (int32 Attempt = 0; Attempt < 20 && !bLocked; ++Attempt) {
		bLocked = Lock.TryLock();
		if (!bLocked) {
			FPlatformProcess::SleepNoStats(0.01f);
		}
	}
	std::string Text;
	if (bLocked) {
		GameFuseErrors::Value* Fatal = FatalEventId != 0 ? Reporter.Find(FatalEventId) : nullptr;
		if (Fatal != nullptr) {
			Fatal->Set("stack", GameFuseErrors::Truncate(GameFuseMPUnreal::ToStd(Stack), GameFuseErrors::FLimits().MaxStack));
		} else {
			Reporter.AddUnlimited(MakeEventLocked(TEXT("crash"), TEXT("Crash"), Message, Stack, false, TMap<FString, FString>()), FPlatformTime::Seconds(), true);
		}
		Text = Reporter.SaveText();
		Reporter.MarkSaved();
		Lock.Unlock();
	} else {
		// Could not get the queue: save the crash alone rather than nothing.
		GameFuseErrors::FEventFields Fields;
		Fields.Level = "crash";
		Fields.Type = "Crash";
		Fields.Message = GameFuseMPUnreal::ToStd(Message);
		Fields.Stack = GameFuseMPUnreal::ToStd(Stack);
		Fields.Platform = "unreal";
		Fields.OccurredAt = GameFuseMPUnreal::ToStd(FDateTime::UtcNow().ToIso8601());
		Text = GameFuseMP::Json::Write(GameFuseErrors::Value::MakeArray({GameFuseErrors::MakeEvent(Fields)}));
	}
	bCrashWritten = true;
	WriteQueueFile(Text);
	// This crash is reported with its stack; the marker would only add a vaguer duplicate.
	IFileManager::Get().Delete(*MarkerPath, false, false, true);
}

void FGameFuseErrorCatcher::OnExit()
{
	GameFuseErrorCatcherDetail::FInsideCatcher Guard;
	if (TickerHandle.IsValid()) {
		FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}
	if (bHooked) {
		bHooked = false;
		if (GLog) {
			GLog->RemoveOutputDevice(this);
		}
		FCoreDelegates::OnHandleSystemError.RemoveAll(this);
	}
	bCapturing = false;
	if (bStarted) {
		SaveIfDirty();
	}
	// A clean exit: no "closed unexpectedly" next time.
	if (!bCrashWritten) {
		IFileManager::Get().Delete(*MarkerPath, false, false, true);
	}
}

bool FGameFuseErrorCatcher::Tick(float DeltaTime)
{
	GameFuseErrorCatcherDetail::FInsideCatcher Guard;
	RefreshFromManager();
	SaveIfDirty(); // save first, then send
	SendIfDue();
	return true;
}

void FGameFuseErrorCatcher::RefreshFromManager()
{
	UGameFuseManager* Current = Manager.Get();
	if (Current == nullptr) {
		return;
	}
	int64 SignedInId = 0;
	FString CurrentMap;
	if (UGameInstance* GameInstance = Current->GetGameInstance()) {
		if (UGameFuseUser* User = GameInstance->GetSubsystem<UGameFuseUser>()) {
			if (User->IsSignedIn()) {
				SignedInId = User->GetCurrentUserData().Id;
			}
		}
		if (UWorld* World = GameInstance->GetWorld()) {
			CurrentMap = UWorld::RemovePIEPrefix(World->GetMapName());
		}
	}
	FScopeLock ScopeLock(&Lock);
	UserId = SignedInId;
	MapName = CurrentMap;
}

void FGameFuseErrorCatcher::SaveIfDirty()
{
	std::string Text;
	{
		FScopeLock ScopeLock(&Lock);
		if (!Reporter.IsDirty()) {
			return;
		}
		Text = Reporter.SaveText();
		Reporter.MarkSaved();
	}
	WriteQueueFile(Text);
}

void FGameFuseErrorCatcher::SendIfDue()
{
	UGameFuseManager* Current = Manager.Get();
	if (Current == nullptr || !Current->IsSetUp()) {
		return; // events wait until SetUpGame has given the game id and token
	}
	std::string Body;
	{
		FScopeLock ScopeLock(&Lock);
		if (!Reporter.BeginSend(Current->GetGameId(), GameFuseMPUnreal::ToStd(Current->GetGameToken()), FPlatformTime::Seconds(), Body)) {
			return;
		}
	}
	bSending = true;
	const uint32 Serial = ++SendSerial;
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(GameFuseErrorCatcherDetail::ErrorsUrl);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
	Request->SetTimeout(20.0f);
	TArray<uint8> Bytes;
	Bytes.Append(reinterpret_cast<const uint8*>(Body.data()), static_cast<int32>(Body.size()));
	Request->SetContent(MoveTemp(Bytes));
	Request->OnProcessRequestComplete().BindLambda([Serial](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected) {
		const int32 Status = (bConnected && Response.IsValid()) ? Response->GetResponseCode() : 0;
		FGameFuseErrorCatcher::Get().OnSent(Serial, Status);
	});
	if (!Request->ProcessRequest()) {
		// (Some engine versions also call the completion delegate for a request that did not
		// start; the serial makes the second answer a no-op.)
		OnSent(Serial, 0);
	}
}

void FGameFuseErrorCatcher::OnSent(uint32 Serial, int32 Status)
{
	if (Serial != SendSerial) {
		return; // a second answer for a request already handled
	}
	++SendSerial; // this request is answered: ignore any later call for it
	GameFuseErrorCatcherDetail::FInsideCatcher Guard;
	GameFuseErrors::EOutcome Outcome = GameFuseErrors::EOutcome::Keep;
	{
		FScopeLock ScopeLock(&Lock);
		if (!Reporter.IsSending()) {
			bSending = false;
			return;
		}
		Outcome = Reporter.FinishSend(Status, FPlatformTime::Seconds());
	}
	bSending = false;
	if (Outcome == GameFuseErrors::EOutcome::RemoveStop) {
		UE_LOG(LogGameFuse, Warning, TEXT("GameFuse errors: the game id or token was refused (401); not sending errors again this session"));
	} else if (Outcome == GameFuseErrors::EOutcome::Keep) {
		UE_LOG(LogGameFuse, Log, TEXT("GameFuse errors: could not send (status %d); kept for later"), Status);
	}
	SaveIfDirty();
}

void FGameFuseErrorCatcher::WriteQueueFile(const std::string& Text) const
{
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(QueuePath), true);
	FFileHelper::SaveStringToFile(GameFuseMPUnreal::ToFString(Text), *QueuePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
