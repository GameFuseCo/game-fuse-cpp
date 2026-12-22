/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "Files/GameFuseFilesPlatform.h"

#include "HAL/FileManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include "Multiplayer/GameFuseMultiplayerPlatform.h"

#if PLATFORM_APPLE
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace GameFuseFilesUnreal {

// (A named namespace rather than an anonymous one, so unity builds cannot collide it with another file's helpers.)
namespace FilesPlatformDetail {

using GameFuseMPUnreal::ToFString;
using GameFuseMPUnreal::ToStd;

class FUnrealFilesHttp : public GameFuseFiles::IHttp
{
public:

	virtual void Get(const std::string& Url, const GameFuseFiles::FHeaders& Headers, GameFuseFiles::FHttpDone Done) override
	{
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
		Request->SetURL(ToFString(Url));
		Request->SetVerb(TEXT("GET"));
		for (const auto& Header : Headers) {
			Request->SetHeader(ToFString(Header.first), ToFString(Header.second));
		}
		// (The answer comes on the game thread, which is where the core is used.)
		Request->OnProcessRequestComplete().BindLambda([Done](FHttpRequestPtr /*Request*/, FHttpResponsePtr Response, bool bConnectedSuccessfully) {
			GameFuseFiles::FHttpAnswer Answer;
			if (bConnectedSuccessfully && Response.IsValid()) {
				Answer.bConnected = true;
				Answer.Status = Response->GetResponseCode();
				const TArray<uint8>& Content = Response->GetContent();
				Answer.Body.assign(reinterpret_cast<const char*>(Content.GetData()), static_cast<size_t>(Content.Num()));
				Answer.ETag = ToStd(Response->GetHeader(TEXT("ETag")));
				Answer.RetryAfter = ToStd(Response->GetHeader(TEXT("Retry-After")));
			}
			Done(Answer);
		});
		if (!Request->ProcessRequest()) {
			Request->OnProcessRequestComplete().Unbind();
			Done(GameFuseFiles::FHttpAnswer());
		}
	}
};

class FUnrealFilesDisk : public GameFuseFiles::IDisk
{
public:

	virtual bool Exists(const std::string& FullPath) override
	{
		return IFileManager::Get().FileExists(*ToFString(FullPath));
	}

	virtual bool Read(const std::string& FullPath, std::string& OutBytes) override
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *ToFString(FullPath), FILEREAD_Silent)) {
			return false;
		}
		OutBytes.assign(reinterpret_cast<const char*>(Bytes.GetData()), static_cast<size_t>(Bytes.Num()));
		return true;
	}

	// On iPhone, iPad and Mac the Saved folder is backed up (iCloud, Time Machine). Apple asks that files an
	// app can download again are kept out of the backup, so each file written here is marked.
	static void KeepOutOfBackup(const FString& File)
	{
#if PLATFORM_APPLE
		const FString Real = IFileManager::Get().ConvertToAbsolutePathForExternalAppForWrite(*File);
		CFStringRef Path = FPlatformString::TCHARToCFString(*Real);
		if (CFURLRef Url = CFURLCreateWithFileSystemPath(nullptr, Path, kCFURLPOSIXPathStyle, false)) {
			CFURLSetResourcePropertyForKey(Url, kCFURLIsExcludedFromBackupKey, kCFBooleanTrue, nullptr);
			CFRelease(Url);
		}
		CFRelease(Path);
#endif
	}

	virtual bool Write(const std::string& FullPath, const std::string& Bytes) override
	{
		const TArrayView64<const uint8> View(reinterpret_cast<const uint8*>(Bytes.data()), static_cast<int64>(Bytes.size()));
		const FString Target = ToFString(FullPath);
		if (!FFileHelper::SaveArrayToFile(View, *Target)) {
			return false;
		}
		KeepOutOfBackup(Target);
		return true;
	}

	virtual bool Move(const std::string& From, const std::string& To) override
	{
		const FString Target = ToFString(To);
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Target), true);
		if (!IFileManager::Get().Move(*Target, *ToFString(From), true, true)) {
			return false;
		}
		KeepOutOfBackup(Target);
		return true;
	}

	virtual bool Delete(const std::string& FullPath) override
	{
		const FString Target = ToFString(FullPath);
		IFileManager::Get().Delete(*Target, false, true, true);
		return !IFileManager::Get().FileExists(*Target);
	}

	virtual bool DeleteFolder(const std::string& FullPath) override
	{
		const FString Target = ToFString(FullPath);
		IFileManager::Get().DeleteDirectory(*Target, false, true);
		return !IFileManager::Get().DirectoryExists(*Target);
	}
};

} // namespace FilesPlatformDetail

std::shared_ptr<GameFuseFiles::IHttp> MakeUnrealHttp()
{
	return std::make_shared<FilesPlatformDetail::FUnrealFilesHttp>();
}

std::shared_ptr<GameFuseFiles::IDisk> MakeUnrealDisk()
{
	return std::make_shared<FilesPlatformDetail::FUnrealFilesDisk>();
}

FString StoreRoot(int32 GameId)
{
	if (GameId <= 0) {
		return FString();
	}
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()) / TEXT("GameFuse") / TEXT("Files") / FString::FromInt(GameId);
}

} // namespace GameFuseFilesUnreal
