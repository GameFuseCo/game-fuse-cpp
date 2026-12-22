/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#include "GFFiles.h"

#include <cstddef>

namespace GameFuseFiles {

// (A named namespace rather than an anonymous one, so unity builds cannot collide it with another file's helpers.)
namespace FilesDetail {

bool IsUnreserved(unsigned char Character)
{
	return (Character >= 'A' && Character <= 'Z') || (Character >= 'a' && Character <= 'z') || (Character >= '0' && Character <= '9') ||
		   Character == '-' || Character == '.' || Character == '_' || Character == '~';
}

std::string Encode(const std::string& Text)
{
	static const char* Hex = "0123456789ABCDEF";
	std::string Out;
	Out.reserve(Text.size());
	for (const char Raw : Text) {
		const unsigned char Character = static_cast<unsigned char>(Raw);
		if (IsUnreserved(Character)) {
			Out.push_back(Raw);
		} else {
			Out.push_back('%');
			Out.push_back(Hex[Character >> 4]);
			Out.push_back(Hex[Character & 15]);
		}
	}
	return Out;
}

std::string WithoutTrailingSlashes(std::string Text)
{
	while (!Text.empty() && Text.back() == '/') {
		Text.pop_back();
	}
	return Text;
}

/** Only digits, so the text is safe to put in a sentence. */
bool IsNumber(const std::string& Text)
{
	if (Text.empty() || Text.size() > 9) {
		return false;
	}
	for (const char Character : Text) {
		if (Character < '0' || Character > '9') {
			return false;
		}
	}
	return true;
}

} // namespace FilesDetail

// ---- Paths and addresses ----

bool IsSafePath(const std::string& Path)
{
	if (Path.empty()) {
		return false;
	}
	size_t PartStart = 0;
	for (size_t Index = 0; Index <= Path.size(); ++Index) {
		if (Index < Path.size()) {
			const unsigned char Character = static_cast<unsigned char>(Path[Index]);
			if (Character == '\\' || Character < 0x20 || Character == 0x7F) {
				return false;
			}
			if (Character != '/') {
				continue;
			}
		}
		const std::string Part = Path.substr(PartStart, Index - PartStart);
		if (Part.empty() || Part == "." || Part == "..") {
			return false;
		}
		PartStart = Index + 1;
	}
	return true;
}

std::string EncodePath(const std::string& Path)
{
	std::string Out;
	size_t PartStart = 0;
	for (size_t Index = 0; Index <= Path.size(); ++Index) {
		if (Index < Path.size() && Path[Index] != '/') {
			continue;
		}
		Out += FilesDetail::Encode(Path.substr(PartStart, Index - PartStart));
		if (Index < Path.size()) {
			Out.push_back('/');
		}
		PartStart = Index + 1;
	}
	return Out;
}

std::string BuildUrl(const std::string& FilesUrl, const std::string& Path)
{
	return FilesDetail::WithoutTrailingSlashes(FilesUrl) + "/" + EncodePath(Path);
}

std::string BuildUrlWithKey(const std::string& FilesUrl, const std::string& Path, const std::string& Key)
{
	return BuildUrl(FilesUrl, Path) + "?key=" + FilesDetail::Encode(Key);
}

std::string ErrorText(int Status, const std::string& Path, const std::string& RetryAfter)
{
	const std::string Quoted = "\"" + Path + "\"";
	const std::string Code = " (" + std::to_string(Status) + ")";
	if (Status == 0) {
		return "Could not reach GameFuse to download " + Quoted + ". Check the internet connection.";
	}
	if (Status == 401) {
		return "The file key was refused" + Code + ". SetUpGame gets the key for you; if a new key was made on the Files tab, call SetUpGame again.";
	}
	if (Status == 404) {
		return "There is no game file at " + Quoted + Code + ". Check the path on the Files tab of your game.";
	}
	if (Status == 410) {
		return "The game file " + Quoted + " was taken offline" + Code + ".";
	}
	if (Status == 429) {
		const std::string When = FilesDetail::IsNumber(RetryAfter) ? "in " + RetryAfter + " seconds" : "later";
		return "Too many downloads from this internet address" + Code + ". Try again " + When + ".";
	}
	if (Status >= 500) {
		return "GameFuse could not send " + Quoted + " right now" + Code + ". Try again in a moment.";
	}
	return "The download of " + Quoted + " failed" + Code + ".";
}

// ---- Copies on the device ----

FStore::FStore(std::shared_ptr<IDisk> InDisk, std::string InRoot) :
	Disk(std::move(InDisk)), Root(FilesDetail::WithoutTrailingSlashes(std::move(InRoot)))
{
}

std::string FStore::LocalPath(const std::string& Path) const
{
	if (!IsReady() || !IsSafePath(Path)) {
		return std::string();
	}
	return Root + "/" + Path;
}

std::string FStore::ETagPath(const std::string& Path) const
{
	return Root + ".etags/" + Path;
}

std::string FStore::TempPath(const std::string& Path) const
{
	return Root + ".etags/" + Path + ".part";
}

bool FStore::Has(const std::string& Path) const
{
	const std::string Local = LocalPath(Path);
	return !Local.empty() && Disk->Exists(Local);
}

std::string FStore::ETag(const std::string& Path) const
{
	std::string Text;
	if (!Has(Path) || !Disk->Read(ETagPath(Path), Text)) {
		return std::string();
	}
	while (!Text.empty() && (Text.back() == '\n' || Text.back() == '\r' || Text.back() == ' ')) {
		Text.pop_back();
	}
	return Text;
}

bool FStore::Read(const std::string& Path, std::string& OutBytes) const
{
	const std::string Local = LocalPath(Path);
	return !Local.empty() && Disk->Exists(Local) && Disk->Read(Local, OutBytes);
}

bool FStore::Write(const std::string& Path, const std::string& Bytes, const std::string& InETag) const
{
	const std::string Local = LocalPath(Path);
	if (Local.empty()) {
		return false;
	}
	// The old etag goes first: if the game stops half way, the copy has no etag and is downloaded again.
	Disk->Delete(ETagPath(Path));
	const std::string Temp = TempPath(Path);
	if (!Disk->Write(Temp, Bytes)) {
		Disk->Delete(Temp);
		return false;
	}
	if (!Disk->Move(Temp, Local)) {
		Disk->Delete(Temp);
		return false;
	}
	if (!InETag.empty()) {
		Disk->Write(ETagPath(Path), InETag);
	}
	return true;
}

bool FStore::Delete(const std::string& Path) const
{
	const std::string Local = LocalPath(Path);
	if (Local.empty()) {
		return false;
	}
	Disk->Delete(ETagPath(Path));
	Disk->Delete(TempPath(Path));
	return Disk->Delete(Local);
}

bool FStore::Clear() const
{
	if (!IsReady()) {
		return false;
	}
	const bool bETagsGone = Disk->DeleteFolder(Root + ".etags");
	return Disk->DeleteFolder(Root) && bETagsGone;
}

// ---- Downloading ----

struct FDownloader::FShared
{
	std::shared_ptr<IHttp> Http;
	std::shared_ptr<IDisk> Disk;
	FRefreshKey RefreshKey;
	bool bSetUp = false;
	std::string FilesUrl;
	std::string FilesKey;
	std::string StoreRoot;
};

struct FDownloader::FJob
{
	std::shared_ptr<FShared> Shared;
	FStore Store{nullptr, std::string()};
	std::string Path;
	bool bSaveToDevice = false;
	bool bKeyRefreshed = false; // a 401 already asked for the key again
	bool bWholeFile = false;    // do not send If-None-Match (the copy went missing)
	FDone Done;
};

FDownloader::FDownloader(std::shared_ptr<IHttp> InHttp, std::shared_ptr<IDisk> InDisk, FRefreshKey InRefreshKey) :
	Shared(std::make_shared<FShared>())
{
	Shared->Http = std::move(InHttp);
	Shared->Disk = std::move(InDisk);
	Shared->RefreshKey = std::move(InRefreshKey);
}

void FDownloader::SetGame(bool bSetUp, const std::string& InFilesUrl, const std::string& InFilesKey, const std::string& StoreRoot)
{
	Shared->bSetUp = bSetUp;
	Shared->FilesUrl = InFilesUrl;
	Shared->FilesKey = InFilesKey;
	Shared->StoreRoot = StoreRoot;
}

bool FDownloader::IsSetUp() const
{
	return Shared->bSetUp;
}

std::string FDownloader::FilesUrl() const
{
	return Shared->FilesUrl;
}

std::string FDownloader::FilesKey() const
{
	return Shared->FilesKey;
}

FStore FDownloader::Store() const
{
	return FStore(Shared->Disk, Shared->StoreRoot);
}

std::string FDownloader::FileUrl(const std::string& Path) const
{
	if (!Shared->bSetUp || Shared->FilesUrl.empty() || !IsSafePath(Path)) {
		return std::string();
	}
	return BuildUrlWithKey(Shared->FilesUrl, Path, Shared->FilesKey);
}

void FDownloader::Download(const std::string& Path, bool bSaveToDevice, FDone Done)
{
	const std::shared_ptr<FJob> Job = std::make_shared<FJob>();
	Job->Shared = Shared;
	Job->Path = Path;
	Job->bSaveToDevice = bSaveToDevice;
	Job->Done = Done ? std::move(Done) : FDone([](const FResult&) {});

	// Checked before any request or disk access.
	if (!IsSafePath(Path)) {
		Fail(Job, 0,
			"\"" + Path + "\" is not a path GameFuse can use. Write it like maps/forest.png: no \"..\", no backslash, no slash at the start or end and no empty parts.");
		return;
	}
	if (!Shared->bSetUp) {
		Fail(Job, 0, "GameFuse is not set up yet. Call SetUpGame and wait for it to finish before downloading game files.");
		return;
	}
	if (Shared->FilesUrl.empty() || Shared->FilesKey.empty()) {
		Fail(Job, 0, "GameFuse did not send a files address and file key for this game. Call SetUpGame again.");
		return;
	}
	if (!Shared->Http) {
		Fail(Job, 0, ErrorText(0, Path));
		return;
	}
	if (bSaveToDevice) {
		Job->Store = FStore(Shared->Disk, Shared->StoreRoot);
	}
	Send(Job);
}

void FDownloader::Send(const std::shared_ptr<FJob>& Job)
{
	const FShared& State = *Job->Shared;
	FHeaders Headers;
	Headers.emplace_back("gamefuse-file-key", State.FilesKey);
	if (Job->bSaveToDevice && !Job->bWholeFile) {
		const std::string Saved = Job->Store.ETag(Job->Path);
		if (!Saved.empty()) {
			Headers.emplace_back("If-None-Match", Saved);
		}
	}
	State.Http->Get(BuildUrl(State.FilesUrl, Job->Path), Headers, [Job](const FHttpAnswer& Answer) {
		OnAnswer(Job, Answer);
	});
}

void FDownloader::OnAnswer(const std::shared_ptr<FJob>& Job, const FHttpAnswer& Answer)
{
	const int Status = Answer.bConnected ? Answer.Status : 0;

	if (Status == 200) {
		FResult Result;
		Result.bSuccess = true;
		Result.Path = Job->Path;
		Result.Status = Status;
		if (Job->bSaveToDevice && Job->Store.Write(Job->Path, Answer.Body, Answer.ETag)) {
			Result.LocalPath = Job->Store.LocalPath(Job->Path);
		}
		Result.Bytes = Answer.Body;
		Job->Done(Result);
		return;
	}

	if (Status == 304) {
		if (FinishFromDevice(Job, Status)) {
			return;
		}
		if (!Job->bWholeFile) {
			// The copy went missing between asking and the answer: download the whole file.
			Job->bWholeFile = true;
			Send(Job);
			return;
		}
		Fail(Job, Status, ErrorText(Status, Job->Path));
		return;
	}

	if (Status == 401) {
		if (!Job->bKeyRefreshed && Job->Shared->RefreshKey) {
			Job->bKeyRefreshed = true;
			Job->Shared->RefreshKey([Job](bool bOk, const std::string& NewFilesUrl, const std::string& NewFilesKey) {
				if (!bOk || NewFilesUrl.empty() || NewFilesKey.empty()) {
					Fail(Job, 401, ErrorText(401, Job->Path));
					return;
				}
				Job->Shared->FilesUrl = NewFilesUrl;
				Job->Shared->FilesKey = NewFilesKey;
				Send(Job);
			});
			return;
		}
		Fail(Job, Status, ErrorText(Status, Job->Path));
		return;
	}

	if (Status == 404 || Status == 410) {
		if (Job->bSaveToDevice) {
			Job->Store.Delete(Job->Path); // the file is gone from the server, so the copy goes too
		}
		Fail(Job, Status, ErrorText(Status, Job->Path));
		return;
	}

	// No answer, 429 or 5xx: the copy on the device is better than nothing.
	if ((Status == 0 || Status == 429 || Status >= 500) && FinishFromDevice(Job, Status)) {
		return;
	}
	Fail(Job, Status, ErrorText(Status, Job->Path, Answer.RetryAfter));
}

bool FDownloader::FinishFromDevice(const std::shared_ptr<FJob>& Job, int Status)
{
	if (!Job->bSaveToDevice) {
		return false;
	}
	FResult Result;
	if (!Job->Store.Read(Job->Path, Result.Bytes)) {
		return false;
	}
	Result.bSuccess = true;
	Result.Path = Job->Path;
	Result.LocalPath = Job->Store.LocalPath(Job->Path);
	Result.bFromDevice = true;
	Result.Status = Status;
	Job->Done(Result);
	return true;
}

void FDownloader::Fail(const std::shared_ptr<FJob>& Job, int Status, const std::string& Error)
{
	FResult Result;
	Result.Path = Job->Path;
	Result.Error = Error;
	Result.Status = Status;
	Job->Done(Result);
}

} // namespace GameFuseFiles
