// Unit tests for the game files core (Source/GameFuse/Private/Files/Core): addresses, which
// paths are refused, the copies kept on the device and what each answer from
// GET {files_url}/{path} does. HTTP is a list of prepared answers; the disk is a real
// temporary folder.

#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#include <unistd.h>

#include "GFFiles.h"
#include "TestFramework.h"

using namespace GameFuseFiles;

namespace {

namespace fs = std::filesystem;

const std::string FilesUrl = "https://hosting.gamefuse.co/_gamefuse/files/123";
const std::string FilesKey = "gfk_0123456789abcdef0123456789abcdef";

struct FSentRequest
{
	std::string Url;
	FHeaders Headers;

	std::string Header(const std::string& Name) const
	{
		for (const auto& Pair : Headers) {
			if (Pair.first == Name) {
				return Pair.second;
			}
		}
		return std::string();
	}
};

/** Answers each GET with the next prepared answer (no answer left: no connection). */
class FFakeHttp : public IHttp
{
public:

	virtual void Get(const std::string& Url, const FHeaders& Headers, FHttpDone Done) override
	{
		Sent.push_back(FSentRequest{Url, Headers});
		FHttpAnswer Answer;
		if (!Answers.empty()) {
			Answer = Answers.front();
			Answers.pop_front();
		}
		Done(Answer);
	}

	void Answer(int Status, const std::string& Body = "", const std::string& ETag = "", const std::string& RetryAfter = "")
	{
		FHttpAnswer Next;
		Next.bConnected = true;
		Next.Status = Status;
		Next.Body = Body;
		Next.ETag = ETag;
		Next.RetryAfter = RetryAfter;
		Answers.push_back(Next);
	}

	void NoConnection() { Answers.push_back(FHttpAnswer()); }

	std::vector<FSentRequest> Sent;
	std::deque<FHttpAnswer> Answers;
};

/** A real folder on this machine; counts every call. */
class FRealDisk : public IDisk
{
public:

	virtual bool Exists(const std::string& FullPath) override
	{
		++Calls;
		std::error_code Error;
		return fs::is_regular_file(FullPath, Error);
	}

	virtual bool Read(const std::string& FullPath, std::string& OutBytes) override
	{
		++Calls;
		std::ifstream In(FullPath, std::ios::binary);
		if (!In) {
			return false;
		}
		std::ostringstream Text;
		Text << In.rdbuf();
		OutBytes = Text.str();
		return true;
	}

	virtual bool Write(const std::string& FullPath, const std::string& Bytes) override
	{
		++Calls;
		if (bFailWrites) {
			return false;
		}
		std::error_code Error;
		fs::create_directories(fs::path(FullPath).parent_path(), Error);
		std::ofstream Out(FullPath, std::ios::binary | std::ios::trunc);
		Out.write(Bytes.data(), static_cast<std::streamsize>(Bytes.size()));
		return Out.good();
	}

	virtual bool Move(const std::string& From, const std::string& To) override
	{
		++Calls;
		++Moves;
		std::error_code Error;
		fs::create_directories(fs::path(To).parent_path(), Error);
		fs::rename(From, To, Error);
		return !Error;
	}

	virtual bool Delete(const std::string& FullPath) override
	{
		++Calls;
		std::error_code Error;
		fs::remove(FullPath, Error);
		return !fs::exists(FullPath, Error);
	}

	virtual bool DeleteFolder(const std::string& FullPath) override
	{
		++Calls;
		std::error_code Error;
		fs::remove_all(FullPath, Error);
		return !fs::exists(FullPath, Error);
	}

	int Calls = 0;
	int Moves = 0;
	bool bFailWrites = false;
};

/** A downloader for game 123 with its copies in a new temporary folder (deleted at the end). */
struct FFixture
{
	FFixture()
	{
		static int Counter = 0;
		Folder = (fs::temp_directory_path() / ("gamefuse-file-tests-" + std::to_string(getpid()) + "-" + std::to_string(++Counter))).string();
		Root = Folder + "/GameFuse/Files/123";
		Http = std::make_shared<FFakeHttp>();
		Disk = std::make_shared<FRealDisk>();
		Downloader = std::make_unique<FDownloader>(Http, Disk, [this](FKeyDone Done) {
			++KeyRefreshes;
			Done(bRefreshWorks, FilesUrl, NewKey);
		});
		Downloader->SetGame(true, FilesUrl, FilesKey, Root);
	}

	~FFixture()
	{
		std::error_code Error;
		fs::remove_all(Folder, Error);
	}

	FResult Download(const std::string& Path, bool bSaveToDevice)
	{
		FResult Out;
		int Times = 0;
		Downloader->Download(Path, bSaveToDevice, [&](const FResult& Result) {
			Out = Result;
			++Times;
		});
		CHECK_EQ(Times, 1);
		return Out;
	}

	std::string FileText(const std::string& FullPath)
	{
		std::string Text;
		FRealDisk().Read(FullPath, Text);
		return Text;
	}

	bool OnDisk(const std::string& FullPath)
	{
		std::error_code Error;
		return fs::exists(FullPath, Error);
	}

	std::string Folder;
	std::string Root;
	std::shared_ptr<FFakeHttp> Http;
	std::shared_ptr<FRealDisk> Disk;
	std::unique_ptr<FDownloader> Downloader;
	int KeyRefreshes = 0;
	bool bRefreshWorks = true;
	std::string NewKey = "gfk_ffffffffffffffffffffffffffffffff";
};

} // namespace

UNIT_TEST("files: the address has each part of the path encoded")
{
	CHECK_EQ(BuildUrl(FilesUrl, "maps/forest.png"), FilesUrl + "/maps/forest.png");
	CHECK_EQ(BuildUrl(FilesUrl + "/", "maps/forest.png"), FilesUrl + "/maps/forest.png");
	CHECK_EQ(EncodePath("maps/level 1/big map #2?.png"), std::string("maps/level%201/big%20map%20%232%3F.png"));
	CHECK_EQ(EncodePath("a+b&c=d/100%.txt"), std::string("a%2Bb%26c%3Dd/100%25.txt"));
	CHECK_EQ(EncodePath("m\xC3\xBAsica/t\xC3\xA9ma.ogg"), std::string("m%C3%BAsica/t%C3%A9ma.ogg"));
	CHECK_EQ(EncodePath("keep-these_.~chars/AZaz09"), std::string("keep-these_.~chars/AZaz09"));
	CHECK_EQ(BuildUrlWithKey(FilesUrl, "maps/level 1.png", FilesKey), FilesUrl + "/maps/level%201.png?key=" + FilesKey);
	CHECK_EQ(BuildUrlWithKey(FilesUrl, "a.png", "odd key&x"), FilesUrl + "/a.png?key=odd%20key%26x");
}

UNIT_TEST("files: paths that could leave the folder are refused")
{
	for (const char* Good : {"a.png", "maps/forest.png", "a/b/c/d.bin", "name with spaces.txt", "..hidden", "a..b/c", "dots.../x"}) {
		if (!IsSafePath(Good)) {
			::GameFuseMPTest::ReportFailure(__FILE__, __LINE__, std::string("should be allowed: ") + Good);
		}
	}
	for (const std::string& Bad : {std::string(""), std::string("/a.png"), std::string("a.png/"), std::string("a//b.png"), std::string(".."),
			 std::string("../a.png"), std::string("a/../b.png"), std::string("a/.."), std::string("./a.png"), std::string("a/./b"),
			 std::string("a\\b.png"), std::string("..\\a.png"), std::string("a\nb"), std::string("a\0b", 3), std::string("/"),
			 std::string("C:\\x")}) {
		if (IsSafePath(Bad)) {
			::GameFuseMPTest::ReportFailure(__FILE__, __LINE__, "should be refused: " + Bad);
		}
	}
}

UNIT_TEST("files: an unsafe path fails before any request or disk access")
{
	FFixture F;
	for (const char* Bad : {"../secret.txt", "/etc/passwd", "a\\..\\b", "a//b", ""}) {
		for (const bool bSave : {false, true}) {
			const FResult Result = F.Download(Bad, bSave);
			CHECK(!Result.bSuccess);
			CHECK(Result.Error.find("is not a path GameFuse can use") != std::string::npos);
			CHECK(Result.Bytes.empty());
		}
		CHECK(F.Downloader->FileUrl(Bad).empty());
		CHECK(F.Downloader->Store().LocalPath(Bad).empty());
		CHECK(!F.Downloader->Store().Has(Bad));
		CHECK(!F.Downloader->Store().Delete(Bad));
		CHECK(!F.Downloader->Store().Write(Bad, "x", "\"e\""));
	}
	CHECK_EQ(F.Http->Sent.size(), size_t(0));
	CHECK_EQ(F.Disk->Calls, 0);
	CHECK(!F.OnDisk(F.Folder));
}

UNIT_TEST("files: before SetUpGame a download fails with words that say so")
{
	FFixture F;
	F.Downloader->SetGame(false, "", "", "");
	const FResult Result = F.Download("maps/forest.png", true);
	CHECK(!Result.bSuccess);
	CHECK(Result.Error.find("Call SetUpGame") != std::string::npos);
	CHECK(F.Downloader->FileUrl("maps/forest.png").empty());
	CHECK(!F.Downloader->Store().Has("maps/forest.png"));
	CHECK(!F.Downloader->Store().Clear());
	CHECK_EQ(F.Http->Sent.size(), size_t(0));
	CHECK_EQ(F.Disk->Calls, 0);

	// Set up, but the server did not send a files address (an old server).
	F.Downloader->SetGame(true, "", "", F.Root);
	const FResult NoAddress = F.Download("maps/forest.png", false);
	CHECK(!NoAddress.bSuccess);
	CHECK(NoAddress.Error.find("did not send a files address") != std::string::npos);
	CHECK_EQ(F.Http->Sent.size(), size_t(0));
}

UNIT_TEST("files: a download in memory sends the file key and does not touch the disk")
{
	FFixture F;
	const std::string Bytes("PNG\0\x01\xFF bytes", 13);
	F.Http->Answer(200, Bytes, "\"v1\"");
	const FResult Result = F.Download("maps/level 1/forest.png", false);
	CHECK(Result.bSuccess);
	CHECK_EQ(Result.Path, std::string("maps/level 1/forest.png"));
	CHECK_EQ(Result.Bytes, Bytes);
	CHECK(Result.LocalPath.empty());
	CHECK(!Result.bFromDevice);
	CHECK(Result.Error.empty());
	CHECK_EQ(Result.Status, 200);
	REQUIRE(F.Http->Sent.size() == 1);
	CHECK_EQ(F.Http->Sent[0].Url, FilesUrl + "/maps/level%201/forest.png");
	CHECK_EQ(F.Http->Sent[0].Header("gamefuse-file-key"), FilesKey);
	CHECK(F.Http->Sent[0].Header("If-None-Match").empty());
	CHECK(F.Http->Sent[0].Url.find("key=") == std::string::npos);
	CHECK_EQ(F.Disk->Calls, 0);
	CHECK(!F.OnDisk(F.Folder));
	CHECK_EQ(F.Downloader->FileUrl("maps/level 1/forest.png"), FilesUrl + "/maps/level%201/forest.png?key=" + FilesKey);
}

UNIT_TEST("files: a copy is kept on the device with its etag, and used again on 304")
{
	FFixture F;
	const std::string Bytes("first \0 version", 15);
	F.Http->Answer(200, Bytes, "\"v1\"");
	const FResult First = F.Download("maps/forest.png", true);
	CHECK(First.bSuccess);
	CHECK(!First.bFromDevice);
	CHECK_EQ(First.Bytes, Bytes);
	CHECK_EQ(First.LocalPath, F.Root + "/maps/forest.png");
	CHECK_EQ(F.FileText(F.Root + "/maps/forest.png"), Bytes);
	CHECK_EQ(F.FileText(F.Root + ".etags/maps/forest.png"), std::string("\"v1\""));
	CHECK(!F.OnDisk(F.Root + ".etags/maps/forest.png.part")); // written to a temporary file, then moved
	CHECK_EQ(F.Disk->Moves, 1);
	CHECK(F.Http->Sent[0].Header("If-None-Match").empty());
	CHECK(F.Downloader->Store().Has("maps/forest.png"));
	CHECK_EQ(F.Downloader->Store().ETag("maps/forest.png"), std::string("\"v1\""));

	F.Http->Answer(304);
	const FResult Second = F.Download("maps/forest.png", true);
	CHECK(Second.bSuccess);
	CHECK(Second.bFromDevice);
	CHECK_EQ(Second.Bytes, Bytes);
	CHECK_EQ(Second.LocalPath, F.Root + "/maps/forest.png");
	CHECK_EQ(Second.Status, 304);
	REQUIRE(F.Http->Sent.size() == 2);
	CHECK_EQ(F.Http->Sent[1].Header("If-None-Match"), std::string("\"v1\""));
	CHECK_EQ(F.Http->Sent[1].Header("gamefuse-file-key"), FilesKey);
	CHECK_EQ(F.Disk->Moves, 1);

	// Asking for it in memory does not use the copy or send its etag.
	F.Http->Answer(200, Bytes, "\"v1\"");
	const FResult InMemory = F.Download("maps/forest.png", false);
	CHECK(InMemory.bSuccess && !InMemory.bFromDevice && InMemory.LocalPath.empty());
	CHECK(F.Http->Sent[2].Header("If-None-Match").empty());
}

UNIT_TEST("files: a new etag replaces the copy on the device")
{
	FFixture F;
	F.Http->Answer(200, "old bytes", "\"v1\"");
	F.Download("music/theme.ogg", true);
	F.Http->Answer(200, "new and longer bytes", "\"v2\"");
	const FResult Result = F.Download("music/theme.ogg", true);
	CHECK(Result.bSuccess);
	CHECK(!Result.bFromDevice);
	CHECK_EQ(Result.Bytes, std::string("new and longer bytes"));
	CHECK_EQ(F.Http->Sent[1].Header("If-None-Match"), std::string("\"v1\""));
	CHECK_EQ(F.FileText(F.Root + "/music/theme.ogg"), std::string("new and longer bytes"));
	CHECK_EQ(F.FileText(F.Root + ".etags/music/theme.ogg"), std::string("\"v2\""));

	F.Http->Answer(304);
	const FResult Again = F.Download("music/theme.ogg", true);
	CHECK(Again.bFromDevice);
	CHECK_EQ(Again.Bytes, std::string("new and longer bytes"));
	CHECK_EQ(F.Http->Sent[2].Header("If-None-Match"), std::string("\"v2\""));
}

UNIT_TEST("files: a copy without an etag, or a 304 for a missing copy, downloads the whole file")
{
	FFixture F;
	F.Http->Answer(200, "no etag", "");
	F.Download("a.bin", true);
	CHECK(!F.OnDisk(F.Root + ".etags/a.bin"));
	F.Http->Answer(200, "no etag", "");
	const FResult Again = F.Download("a.bin", true);
	CHECK(Again.bSuccess && !Again.bFromDevice);
	CHECK(F.Http->Sent[1].Header("If-None-Match").empty());

	// The etag file is there but the copy is not: nothing to compare, so no If-None-Match.
	F.Http->Answer(200, "b", "\"b1\"");
	F.Download("b.bin", true);
	fs::remove(F.Root + "/b.bin");
	F.Http->Answer(200, "b", "\"b1\"");
	const FResult Missing = F.Download("b.bin", true);
	CHECK(Missing.bSuccess && !Missing.bFromDevice);
	CHECK(F.Http->Sent[3].Header("If-None-Match").empty());
	CHECK_EQ(F.FileText(F.Root + "/b.bin"), std::string("b"));

	// A 304 with no copy to give back asks once more for the whole file; a second 304 fails.
	F.Http->Answer(304);
	F.Http->Answer(304);
	const FResult Odd = F.Download("never-saved.bin", true);
	CHECK(!Odd.bSuccess);
	CHECK_EQ(F.Http->Sent.size(), size_t(6));
}

UNIT_TEST("files: when the request fails the copy on the device is returned")
{
	FFixture F;
	F.Http->Answer(200, "saved bytes", "\"v1\"");
	F.Download("maps/forest.png", true);

	F.Http->NoConnection();
	const FResult Offline = F.Download("maps/forest.png", true);
	CHECK(Offline.bSuccess);
	CHECK(Offline.bFromDevice);
	CHECK_EQ(Offline.Bytes, std::string("saved bytes"));
	CHECK_EQ(Offline.LocalPath, F.Root + "/maps/forest.png");
	CHECK_EQ(Offline.Status, 0);

	for (const int Status : {500, 502, 503, 429}) {
		F.Http->Answer(Status, "error page", "", "30");
		const FResult Result = F.Download("maps/forest.png", true);
		CHECK(Result.bSuccess);
		CHECK(Result.bFromDevice);
		CHECK_EQ(Result.Bytes, std::string("saved bytes"));
		CHECK_EQ(Result.Status, Status);
	}
	CHECK_EQ(F.FileText(F.Root + "/maps/forest.png"), std::string("saved bytes"));

	// With no copy (or in memory) the same answers are errors.
	F.Http->NoConnection();
	const FResult NoCopy = F.Download("maps/other.png", true);
	CHECK(!NoCopy.bSuccess);
	CHECK(NoCopy.Error.find("Could not reach GameFuse") != std::string::npos);
	F.Http->Answer(503);
	const FResult InMemory = F.Download("maps/forest.png", false);
	CHECK(!InMemory.bSuccess);
	CHECK(InMemory.Bytes.empty());
	CHECK(InMemory.Error.find("(503)") != std::string::npos);
	CHECK_EQ(InMemory.Status, 503);
}

UNIT_TEST("files: a 401 asks for the file key again once and retries")
{
	FFixture F;
	F.Http->Answer(401);
	F.Http->Answer(200, "bytes", "\"v1\"");
	const FResult Result = F.Download("maps/forest.png", true);
	CHECK(Result.bSuccess);
	CHECK_EQ(Result.Bytes, std::string("bytes"));
	CHECK_EQ(F.KeyRefreshes, 1);
	REQUIRE(F.Http->Sent.size() == 2);
	CHECK_EQ(F.Http->Sent[0].Header("gamefuse-file-key"), FilesKey);
	CHECK_EQ(F.Http->Sent[1].Header("gamefuse-file-key"), F.NewKey);
	CHECK_EQ(F.Downloader->FilesKey(), F.NewKey);
	CHECK_EQ(F.Downloader->FileUrl("a.png"), FilesUrl + "/a.png?key=" + F.NewKey);

	// Still 401 with the new key: one refresh, one retry, then the error. The copy is not returned.
	F.Http->Answer(401);
	F.Http->Answer(401);
	const FResult Refused = F.Download("maps/forest.png", true);
	CHECK(!Refused.bSuccess);
	CHECK_EQ(Refused.Status, 401);
	CHECK(Refused.Error.find("The file key was refused (401)") != std::string::npos);
	CHECK(Refused.Bytes.empty());
	CHECK_EQ(F.KeyRefreshes, 2);
	CHECK_EQ(F.Http->Sent.size(), size_t(4));

	// The connect call itself fails: no retry.
	F.bRefreshWorks = false;
	F.Http->Answer(401);
	const FResult NoKey = F.Download("maps/forest.png", false);
	CHECK(!NoKey.bSuccess);
	CHECK_EQ(NoKey.Status, 401);
	CHECK_EQ(F.KeyRefreshes, 3);
	CHECK_EQ(F.Http->Sent.size(), size_t(5));
}

UNIT_TEST("files: error words for 404, 410, 429 and the rest")
{
	CHECK_EQ(ErrorText(404, "maps/nope.png"), std::string("There is no game file at \"maps/nope.png\" (404). Check the path on the Files tab of your game."));
	CHECK_EQ(ErrorText(410, "maps/x.png"), std::string("The game file \"maps/x.png\" was taken offline (410)."));
	CHECK_EQ(ErrorText(429, "a", "42"), std::string("Too many downloads from this internet address (429). Try again in 42 seconds."));
	CHECK_EQ(ErrorText(429, "a", ""), std::string("Too many downloads from this internet address (429). Try again later."));
	CHECK_EQ(ErrorText(429, "a", "Wed, 21 Oct"), std::string("Too many downloads from this internet address (429). Try again later."));
	CHECK(ErrorText(401, "a").find("call SetUpGame again") != std::string::npos);
	CHECK_EQ(ErrorText(503, "a.png"), std::string("GameFuse could not send \"a.png\" right now (503). Try again in a moment."));
	CHECK_EQ(ErrorText(0, "a.png"), std::string("Could not reach GameFuse to download \"a.png\". Check the internet connection."));
	CHECK_EQ(ErrorText(403, "a.png"), std::string("The download of \"a.png\" failed (403)."));

	FFixture F;
	F.Http->Answer(404);
	const FResult Missing = F.Download("maps/nope.png", false);
	CHECK(!Missing.bSuccess);
	CHECK_EQ(Missing.Status, 404);
	CHECK_EQ(Missing.Path, std::string("maps/nope.png"));
	CHECK_EQ(Missing.Error, ErrorText(404, "maps/nope.png"));
	F.Http->Answer(429, "", "", "17");
	const FResult Limited = F.Download("maps/nope.png", false);
	CHECK_EQ(Limited.Status, 429);
	CHECK_EQ(Limited.Error, ErrorText(429, "maps/nope.png", "17"));
	CHECK_EQ(F.KeyRefreshes, 0);
}

UNIT_TEST("files: a 404 or 410 deletes the copy on the device")
{
	FFixture F;
	for (const int Status : {404, 410}) {
		F.Http->Answer(200, "bytes", "\"v1\"");
		F.Download("gone.png", true);
		CHECK(F.Downloader->Store().Has("gone.png"));
		F.Http->Answer(Status);
		const FResult Result = F.Download("gone.png", true);
		CHECK(!Result.bSuccess);
		CHECK_EQ(Result.Status, Status);
		CHECK(!F.Downloader->Store().Has("gone.png"));
		CHECK(!F.OnDisk(F.Root + ".etags/gone.png"));
	}
}

UNIT_TEST("files: when the copy cannot be written the bytes still come back")
{
	FFixture F;
	F.Disk->bFailWrites = true;
	F.Http->Answer(200, "bytes", "\"v1\"");
	const FResult Result = F.Download("a/b.png", true);
	CHECK(Result.bSuccess);
	CHECK_EQ(Result.Bytes, std::string("bytes"));
	CHECK(Result.LocalPath.empty());
	CHECK(!F.Downloader->Store().Has("a/b.png"));
}

UNIT_TEST("files: delete one copy and clear all copies")
{
	FFixture F;
	for (const char* Path : {"a.png", "maps/b.png", "maps/deep/c.png"}) {
		F.Http->Answer(200, std::string("bytes of ") + Path, "\"e\"");
		F.Download(Path, true);
	}
	const FStore Store = F.Downloader->Store();
	CHECK(Store.Has("a.png") && Store.Has("maps/b.png") && Store.Has("maps/deep/c.png"));
	CHECK(!Store.Has("maps"));
	CHECK(!Store.Has("not-there.png"));

	CHECK(Store.Delete("maps/b.png"));
	CHECK(!Store.Has("maps/b.png"));
	CHECK(!F.OnDisk(F.Root + ".etags/maps/b.png"));
	CHECK(Store.Has("a.png") && Store.Has("maps/deep/c.png"));
	CHECK(Store.Delete("maps/b.png")); // already gone is fine
	CHECK(Store.ETag("maps/b.png").empty());

	// A file next to the game's folder is not touched by Clear.
	FRealDisk().Write(F.Folder + "/GameFuse/Files/456/other.png", "other game");
	CHECK(Store.Clear());
	CHECK(!Store.Has("a.png") && !Store.Has("maps/deep/c.png"));
	CHECK(!F.OnDisk(F.Root));
	CHECK(!F.OnDisk(F.Root + ".etags"));
	CHECK(F.OnDisk(F.Folder + "/GameFuse/Files/456/other.png"));
	CHECK(Store.Clear()); // nothing left is fine

	// After a clear the next download is the whole file again.
	F.Http->Answer(200, "fresh", "\"e2\"");
	const FResult Result = F.Download("a.png", true);
	CHECK(Result.bSuccess && !Result.bFromDevice);
	CHECK(F.Http->Sent.back().Header("If-None-Match").empty());
}
