/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

// GameFuse game files core: which paths are allowed, how the download address is built, the
// copies kept on the device (with the etag of each) and what to do with each answer from
// GET {files_url}/{path}.
//
// Plain C++17 with no Unreal includes (like Multiplayer/Core and Errors/Core), so the standalone
// tests in Tests/Standalone compile exactly the code the plugin ships. The Unreal layer
// (Files/GameFuseFilesPlatform.cpp) gives it HTTP and the disk. It is single-threaded: every
// callback must be called on the thread that uses the core (the game thread in Unreal).

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace GameFuseFiles {

using FHeaders = std::vector<std::pair<std::string, std::string>>;

/** The answer to one GET. */
struct FHttpAnswer
{
	/** False if no answer came back (offline, connection lost). */
	bool bConnected = false;
	int Status = 0;
	/** The file's bytes (for 200). */
	std::string Body;
	/** The `etag` response header, as sent. */
	std::string ETag;
	/** The `retry-after` response header (seconds), as sent. */
	std::string RetryAfter;
};

using FHttpDone = std::function<void(const FHttpAnswer&)>;

class IHttp
{
public:

	virtual ~IHttp() = default;
	/** GETs Url with Headers. Done is called once with the answer. */
	virtual void Get(const std::string& Url, const FHeaders& Headers, FHttpDone Done) = 0;
};

/** The disk. Paths are full paths with forward slashes. */
class IDisk
{
public:

	virtual ~IDisk() = default;
	virtual bool Exists(const std::string& FullPath) = 0;
	virtual bool Read(const std::string& FullPath, std::string& OutBytes) = 0;
	/** Writes the whole file, making its folders. */
	virtual bool Write(const std::string& FullPath, const std::string& Bytes) = 0;
	/** Moves From over To (replacing it), making To's folders. */
	virtual bool Move(const std::string& From, const std::string& To) = 0;
	/** True when the file is gone afterwards (also when it was never there). */
	virtual bool Delete(const std::string& FullPath) = 0;
	/** Deletes a folder and everything in it. True when it is gone afterwards. */
	virtual bool DeleteFolder(const std::string& FullPath) = 0;
};

// ---- Paths and addresses ----

/**
 * Whether Path may be asked for: parts separated by "/", no empty part (so no leading, trailing
 * or double slash), no "." or ".." part, no backslash and no control character.
 */
bool IsSafePath(const std::string& Path);

/** Path with each part percent-encoded (everything except letters, digits, "-", ".", "_", "~"). */
std::string EncodePath(const std::string& Path);

/** {FilesUrl}/{encoded path}. FilesUrl may end with a slash or not. */
std::string BuildUrl(const std::string& FilesUrl, const std::string& Path);

/** BuildUrl plus "?key={encoded key}", for places that cannot send a header. */
std::string BuildUrlWithKey(const std::string& FilesUrl, const std::string& Path, const std::string& Key);

/** The words for a failed download. Status 0 means no answer came back. */
std::string ErrorText(int Status, const std::string& Path, const std::string& RetryAfter = std::string());

// ---- Copies on the device ----

/**
 * The copies kept on the device for one game: each file at {Root}/{path}, its etag at
 * {Root}.etags/{path}. Every call refuses an unsafe path before touching the disk.
 */
class FStore
{
public:

	FStore(std::shared_ptr<IDisk> InDisk, std::string InRoot);

	/** False until there is a disk and a folder (before SetUpGame). */
	bool IsReady() const { return Disk != nullptr && !Root.empty(); }

	/** Where the copy of Path is (or would be), or empty for an unsafe path. */
	std::string LocalPath(const std::string& Path) const;

	bool Has(const std::string& Path) const;

	/** The etag saved with the copy, or empty. */
	std::string ETag(const std::string& Path) const;

	bool Read(const std::string& Path, std::string& OutBytes) const;

	/** Saves the copy (to a temporary file first, then moved into place) and its etag. */
	bool Write(const std::string& Path, const std::string& Bytes, const std::string& InETag) const;

	/** Deletes the copy and its etag. True when there is no copy afterwards. */
	bool Delete(const std::string& Path) const;

	/** Deletes every copy for this game. */
	bool Clear() const;

private:

	std::string ETagPath(const std::string& Path) const;
	std::string TempPath(const std::string& Path) const;

	std::shared_ptr<IDisk> Disk;
	std::string Root; // no trailing slash
};

// ---- Downloading ----

struct FResult
{
	bool bSuccess = false;
	/** The path that was asked for. */
	std::string Path;
	/** The file's bytes (empty when it failed). */
	std::string Bytes;
	/** Where the copy on the device is, or empty when none was kept. */
	std::string LocalPath;
	/** True when the bytes are the copy on the device (not changed on the server, or the server could not be reached). */
	bool bFromDevice = false;
	/** What went wrong, in words (empty when nothing did). */
	std::string Error;
	/** The HTTP status of the last answer, or 0 when there was none. */
	int Status = 0;
};

using FDone = std::function<void(const FResult&)>;

/** Asks the server for the game's files address and file key again (the connect call). */
using FKeyDone = std::function<void(bool bOk, const std::string& FilesUrl, const std::string& FilesKey)>;
using FRefreshKey = std::function<void(FKeyDone Done)>;

class FDownloader
{
public:

	FDownloader(std::shared_ptr<IHttp> InHttp, std::shared_ptr<IDisk> InDisk, FRefreshKey InRefreshKey);

	/**
	 * What the connect call answered. bSetUp false means SetUpGame has not finished. StoreRoot is
	 * the folder for this game's copies on the device.
	 */
	void SetGame(bool bSetUp, const std::string& FilesUrl, const std::string& FilesKey, const std::string& StoreRoot);

	bool IsSetUp() const;
	std::string FilesUrl() const;
	std::string FilesKey() const;

	/** The copies on the device for the current game. */
	FStore Store() const;

	/** The full address of a file with "?key=", or empty before SetUpGame or for an unsafe path. */
	std::string FileUrl(const std::string& Path) const;

	/**
	 * Downloads one file. Done is called once; it may be called before Download returns (an
	 * unsafe path, before SetUpGame) or later.
	 *
	 * bSaveToDevice false: the bytes come back in memory and the disk is not touched.
	 * bSaveToDevice true: a copy is kept on the device. If there already is one, the server is
	 * asked whether it changed (If-None-Match) and answers 304 when it did not, and the copy is
	 * returned without downloading again. The copy is also returned when the server cannot be
	 * reached or answers 429 or 5xx. A 404 or 410 deletes the copy.
	 *
	 * A 401 asks for the file key again once (the developer may have made a new one) and retries.
	 */
	void Download(const std::string& Path, bool bSaveToDevice, FDone Done);

private:

	struct FShared;
	struct FJob;

	static void Send(const std::shared_ptr<FJob>& Job);
	static void OnAnswer(const std::shared_ptr<FJob>& Job, const FHttpAnswer& Answer);
	static void Fail(const std::shared_ptr<FJob>& Job, int Status, const std::string& Error);
	static bool FinishFromDevice(const std::shared_ptr<FJob>& Job, int Status);

	std::shared_ptr<FShared> Shared;
};

} // namespace GameFuseFiles
