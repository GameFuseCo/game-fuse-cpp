// Test-only POSIX implementations of the core's platform interfaces. See PosixPlatform.h.

#include "PosixPlatform.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <random>
#include <thread>

#include "GFMPJson.h"

namespace GameFuseMPTest {

// ---- event loop ----------------------------------------------------------------------------

void FEventLoop::Post(std::function<void()> Task)
{
	{
		std::lock_guard<std::mutex> Lock(Mutex);
		Tasks.push_back(std::move(Task));
	}
	Wake.notify_all();
}

double FEventLoop::Now() const
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now() - Start).count();
}

uint64_t FEventLoop::After(double Seconds, std::function<void()> Task)
{
	std::lock_guard<std::mutex> Lock(Mutex);
	const uint64_t Id = NextTimer++;
	Timers[Id] = FTimer{Now() + Seconds, std::move(Task)};
	return Id;
}

void FEventLoop::Cancel(uint64_t TimerId)
{
	std::lock_guard<std::mutex> Lock(Mutex);
	Timers.erase(TimerId);
}

void FEventLoop::RunOnce(double MaxWait)
{
	std::vector<std::function<void()>> Ready;
	{
		std::unique_lock<std::mutex> Lock(Mutex);
		double Wait = MaxWait;
		for (const auto& Timer : Timers) {
			Wait = std::min(Wait, Timer.second.At - Now());
		}
		if (Tasks.empty() && Wait > 0) {
			Wake.wait_for(Lock, std::chrono::duration<double>(Wait));
		}
		Ready.swap(Tasks);
		// Due timers, earliest first, one at a time (a task may cancel a later timer).
	}
	for (auto& Task : Ready) {
		Task();
	}
	while (true) {
		std::function<void()> Task;
		{
			std::lock_guard<std::mutex> Lock(Mutex);
			auto Due = Timers.end();
			for (auto It = Timers.begin(); It != Timers.end(); ++It) {
				if (It->second.At <= Now() && (Due == Timers.end() || It->second.At < Due->second.At)) {
					Due = It;
				}
			}
			if (Due == Timers.end()) {
				break;
			}
			Task = std::move(Due->second.Task);
			Timers.erase(Due);
		}
		Task();
	}
}

bool FEventLoop::RunUntil(const std::function<bool()>& Done, double TimeoutSeconds)
{
	const double End = Now() + TimeoutSeconds;
	while (!Done()) {
		const double Left = End - Now();
		if (Left <= 0) {
			return Done();
		}
		RunOnce(std::min(Left, 0.02));
	}
	return true;
}

void FEventLoop::RunFor(double Seconds)
{
	const double End = Now() + Seconds;
	while (Now() < End) {
		RunOnce(std::min(End - Now(), 0.02));
	}
}

// ---- sockets -------------------------------------------------------------------------------

namespace {

struct FUrlParts
{
	std::string Host;
	std::string Port;
	std::string Path;
};

bool ParseUrl(const std::string& Url, FUrlParts& Out)
{
	const size_t Scheme = Url.find("://");
	if (Scheme == std::string::npos) {
		return false;
	}
	const std::string SchemeName = Url.substr(0, Scheme);
	const size_t PathStart = Url.find('/', Scheme + 3);
	const std::string Authority = Url.substr(Scheme + 3, PathStart == std::string::npos ? std::string::npos : PathStart - Scheme - 3);
	Out.Path = PathStart == std::string::npos ? "/" : Url.substr(PathStart);
	const size_t Colon = Authority.rfind(':');
	if (Colon != std::string::npos) {
		Out.Host = Authority.substr(0, Colon);
		Out.Port = Authority.substr(Colon + 1);
	} else {
		Out.Host = Authority;
		Out.Port = (SchemeName == "https" || SchemeName == "wss") ? "443" : "80";
	}
	return !Out.Host.empty();
}

int ConnectTcp(const FUrlParts& Parts)
{
	addrinfo Hints{};
	Hints.ai_family = AF_UNSPEC;
	Hints.ai_socktype = SOCK_STREAM;
	addrinfo* Found = nullptr;
	if (getaddrinfo(Parts.Host.c_str(), Parts.Port.c_str(), &Hints, &Found) != 0) {
		return -1;
	}
	int Fd = -1;
	for (addrinfo* Address = Found; Address; Address = Address->ai_next) {
		Fd = socket(Address->ai_family, Address->ai_socktype, Address->ai_protocol);
		if (Fd < 0) {
			continue;
		}
		if (connect(Fd, Address->ai_addr, Address->ai_addrlen) == 0) {
			break;
		}
		close(Fd);
		Fd = -1;
	}
	freeaddrinfo(Found);
	if (Fd >= 0) {
		int One = 1;
		setsockopt(Fd, IPPROTO_TCP, TCP_NODELAY, &One, sizeof(One));
	}
	return Fd;
}

bool SendAll(int Fd, const void* Data, size_t Size)
{
	const char* Cursor = static_cast<const char*>(Data);
	while (Size > 0) {
		const ssize_t Sent = send(Fd, Cursor, Size, 0);
		if (Sent <= 0) {
			return false;
		}
		Cursor += Sent;
		Size -= static_cast<size_t>(Sent);
	}
	return true;
}

std::string Lower(std::string Text)
{
	for (char& Character : Text) {
		Character = static_cast<char>(std::tolower(static_cast<unsigned char>(Character)));
	}
	return Text;
}

std::string HeaderValue(const std::string& Head, const std::string& Name)
{
	const std::string LowerHead = Lower(Head);
	const size_t At = LowerHead.find("\r\n" + Lower(Name) + ":");
	if (At == std::string::npos) {
		return std::string();
	}
	size_t Start = At + 3 + Name.size();
	const size_t End = Head.find("\r\n", Start);
	while (Start < End && Head[Start] == ' ') {
		++Start;
	}
	return Head.substr(Start, End - Start);
}

bool ParseHttpResponse(const std::string& Raw, int& Status, std::string& Body)
{
	const size_t HeadEnd = Raw.find("\r\n\r\n");
	if (HeadEnd == std::string::npos || Raw.compare(0, 5, "HTTP/") != 0) {
		return false;
	}
	const std::string Head = Raw.substr(0, HeadEnd);
	Status = std::atoi(Head.c_str() + Head.find(' ') + 1);
	std::string Rest = Raw.substr(HeadEnd + 4);
	if (Lower(HeaderValue(Head, "Transfer-Encoding")).find("chunked") != std::string::npos) {
		Body.clear();
		size_t Position = 0;
		while (Position < Rest.size()) {
			const size_t LineEnd = Rest.find("\r\n", Position);
			if (LineEnd == std::string::npos) {
				break;
			}
			const size_t Length = std::strtoul(Rest.substr(Position, LineEnd - Position).c_str(), nullptr, 16);
			if (Length == 0) {
				break;
			}
			Body += Rest.substr(LineEnd + 2, Length);
			Position = LineEnd + 2 + Length + 2;
		}
		return true;
	}
	const std::string Length = HeaderValue(Head, "Content-Length");
	Body = Length.empty() ? Rest : Rest.substr(0, std::strtoul(Length.c_str(), nullptr, 10));
	return true;
}

struct FHttpShared
{
	std::mutex Mutex;
	int Fd = -1;
	bool bCancelled = false;
};

class FPosixHttpCall : public GameFuseMP::IHttpCall
{
public:

	explicit FPosixHttpCall(std::shared_ptr<FHttpShared> InShared) :
		Shared(std::move(InShared)) {}

	void Cancel() override
	{
		std::lock_guard<std::mutex> Lock(Shared->Mutex);
		Shared->bCancelled = true;
		if (Shared->Fd >= 0) {
			shutdown(Shared->Fd, SHUT_RDWR);
		}
	}

private:

	std::shared_ptr<FHttpShared> Shared;
};

std::string RandomKey()
{
	static const char* Alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::random_device Device;
	std::string Key;
	for (int Index = 0; Index < 21; ++Index) {
		Key.push_back(Alphabet[Device() % 64]);
	}
	return Key + "A==";
}

} // namespace

std::shared_ptr<GameFuseMP::IHttpCall> FPosixHttp::Post(const std::string& Url, const GameFuseMP::FHeaders& Headers, const std::string& Body, GameFuseMP::FHttpDone Done)
{
	return Send("POST", Url, Headers, Body, std::move(Done));
}

std::shared_ptr<GameFuseMP::IHttpCall> FPosixHttp::Get(const std::string& Url, const GameFuseMP::FHeaders& Headers, GameFuseMP::FHttpDone Done)
{
	return Send("GET", Url, Headers, std::string(), std::move(Done));
}

std::shared_ptr<GameFuseMP::IHttpCall> FPosixHttp::Send(const char* Verb, const std::string& Url, const GameFuseMP::FHeaders& Headers, const std::string& Body, GameFuseMP::FHttpDone Done)
{
	const size_t RecordIndex = Requests->size();
	Requests->push_back(FRecord{Url, Body, 0});
	std::shared_ptr<FHttpShared> Shared = std::make_shared<FHttpShared>();
	std::shared_ptr<FEventLoop> LoopRef = Loop;
	std::string Request;
	FUrlParts Parts;
	const bool bParsed = ParseUrl(Url, Parts);
	if (bParsed) {
		Request = std::string(Verb) + " " + Parts.Path + " HTTP/1.1\r\nHost: " + Parts.Host + ":" + Parts.Port + "\r\nConnection: close\r\nContent-Length: " + std::to_string(Body.size()) + "\r\n";
		for (const auto& Header : Headers) {
			Request += Header.first + ": " + Header.second + "\r\n";
		}
		Request += "\r\n" + Body;
	}
	std::shared_ptr<std::vector<FRecord>> Self = Requests;
	std::thread([Shared, LoopRef, Request, Parts, bParsed, Done, RecordIndex, Self]() {
		GameFuseMP::FHttpResponse Response;
		const int Fd = bParsed ? ConnectTcp(Parts) : -1;
		{
			std::lock_guard<std::mutex> Lock(Shared->Mutex);
			Shared->Fd = Fd;
			if (Shared->bCancelled && Fd >= 0) {
				shutdown(Fd, SHUT_RDWR);
			}
		}
		if (Fd < 0) {
			Response.Error = "could not connect";
		} else if (!SendAll(Fd, Request.data(), Request.size())) {
			Response.Error = "could not send";
		} else {
			std::string Raw;
			char Buffer[16384];
			while (true) {
				const ssize_t Got = recv(Fd, Buffer, sizeof(Buffer), 0);
				if (Got <= 0) {
					break;
				}
				Raw.append(Buffer, static_cast<size_t>(Got));
			}
			Response.bConnected = ParseHttpResponse(Raw, Response.Status, Response.Body);
			if (!Response.bConnected) {
				Response.Error = "no answer";
			}
		}
		{
			std::lock_guard<std::mutex> Lock(Shared->Mutex);
			if (Fd >= 0) {
				close(Fd);
			}
			Shared->Fd = -1;
		}
		LoopRef->Post([Done, Response, RecordIndex, Self]() {
			(*Self)[RecordIndex].Status = Response.Status;
			Done(Response);
		});
	}).detach();
	return std::make_shared<FPosixHttpCall>(Shared);
}

// ---- WebSocket -----------------------------------------------------------------------------

struct FPosixWebSocket::FShared
{
	std::mutex Mutex; // guards Fd and writes
	int Fd = -1;
	bool bCloseSent = false;
	bool bWantClose = false;
	std::atomic<bool> bDisabled{false};
	std::atomic<bool> bClosedPosted{false};
	GameFuseMP::FWebSocketEvents Events;

	bool WriteFrame(uint8_t Opcode, const uint8_t* Data, size_t Size)
	{
		std::lock_guard<std::mutex> Lock(Mutex);
		return WriteFrameLocked(Opcode, Data, Size);
	}

	bool WriteFrameLocked(uint8_t Opcode, const uint8_t* Data, size_t Size)
	{
		if (Fd < 0 || bCloseSent) {
			return false;
		}
		if (Opcode == 0x8) {
			bCloseSent = true;
		}
		std::vector<uint8_t> Frame;
		Frame.push_back(static_cast<uint8_t>(0x80 | Opcode));
		if (Size < 126) {
			Frame.push_back(static_cast<uint8_t>(0x80 | Size));
		} else if (Size <= 0xffff) {
			Frame.push_back(0x80 | 126);
			Frame.push_back(static_cast<uint8_t>(Size >> 8));
			Frame.push_back(static_cast<uint8_t>(Size & 0xff));
		} else {
			Frame.push_back(0x80 | 127);
			for (int Shift = 56; Shift >= 0; Shift -= 8) {
				Frame.push_back(static_cast<uint8_t>((static_cast<uint64_t>(Size) >> Shift) & 0xff));
			}
		}
		std::random_device Device;
		uint8_t Mask[4];
		for (uint8_t& Byte : Mask) {
			Byte = static_cast<uint8_t>(Device() & 0xff);
		}
		Frame.insert(Frame.end(), Mask, Mask + 4);
		for (size_t Index = 0; Index < Size; ++Index) {
			Frame.push_back(Data[Index] ^ Mask[Index % 4]);
		}
		return SendAll(Fd, Frame.data(), Frame.size());
	}

	void PostClosed(const std::shared_ptr<FEventLoop>& Loop, const std::shared_ptr<FShared>& Self, int Code, const std::string& Reason)
	{
		if (bClosedPosted.exchange(true)) {
			return;
		}
		Loop->Post([Self, Code, Reason]() {
			if (!Self->bDisabled && Self->Events.OnClosed) {
				Self->Events.OnClosed(Code, Reason);
			}
		});
	}
};

FPosixWebSocket::FPosixWebSocket(std::shared_ptr<FEventLoop> InLoop, std::string InUrl, GameFuseMP::FWebSocketEvents InEvents) :
	Loop(std::move(InLoop)), SocketUrl(std::move(InUrl)), Shared(std::make_shared<FShared>())
{
	Shared->Events = std::move(InEvents);
}

FPosixWebSocket::~FPosixWebSocket()
{
	Shared->bDisabled = true;
	std::lock_guard<std::mutex> Lock(Shared->Mutex);
	Shared->bWantClose = true;
	if (Shared->Fd >= 0) {
		shutdown(Shared->Fd, SHUT_RDWR);
	}
}

void FPosixWebSocket::Connect()
{
	std::shared_ptr<FShared> S = Shared;
	std::shared_ptr<FEventLoop> L = Loop;
	const std::string Url = SocketUrl;
	std::thread([S, L, Url]() {
		FUrlParts Parts;
		const int Fd = ParseUrl(Url, Parts) ? ConnectTcp(Parts) : -1;
		if (Fd < 0) {
			S->PostClosed(L, S, 1006, "could not connect");
			return;
		}
		{
			std::lock_guard<std::mutex> Lock(S->Mutex);
			S->Fd = Fd;
			if (S->bWantClose) {
				shutdown(Fd, SHUT_RDWR);
			}
		}
		const std::string Handshake = "GET " + Parts.Path + " HTTP/1.1\r\nHost: " + Parts.Host + ":" + Parts.Port + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + RandomKey() + "\r\nSec-WebSocket-Version: 13\r\n\r\n";
		std::string Buffer;
		size_t Position = 0;
		auto Fill = [&](size_t Need) {
			while (Buffer.size() - Position < Need) {
				char Chunk[16384];
				const ssize_t Got = recv(Fd, Chunk, sizeof(Chunk), 0);
				if (Got <= 0) {
					return false;
				}
				Buffer.append(Chunk, static_cast<size_t>(Got));
			}
			return true;
		};

		bool bOpen = false;
		{
			std::lock_guard<std::mutex> Lock(S->Mutex);
			bOpen = SendAll(Fd, Handshake.data(), Handshake.size());
		}
		if (bOpen) {
			bOpen = false;
			while (true) {
				const size_t End = Buffer.find("\r\n\r\n");
				if (End != std::string::npos) {
					bOpen = Buffer.compare(0, 12, "HTTP/1.1 101") == 0;
					Position = End + 4;
					break;
				}
				if (!Fill(Buffer.size() + 1)) {
					break;
				}
			}
		}
		int CloseCode = 1006;
		std::string CloseReason = bOpen ? "connection lost" : "the WebSocket handshake failed";
		if (bOpen) {
			L->Post([S]() {
				if (!S->bDisabled && S->Events.OnOpen) {
					S->Events.OnOpen();
				}
			});
			std::vector<uint8_t> Message;
			while (true) {
				if (!Fill(2)) {
					break;
				}
				const uint8_t B0 = static_cast<uint8_t>(Buffer[Position]);
				const uint8_t B1 = static_cast<uint8_t>(Buffer[Position + 1]);
				Position += 2;
				const bool bFin = (B0 & 0x80) != 0;
				const uint8_t Opcode = B0 & 0x0f;
				const bool bMasked = (B1 & 0x80) != 0;
				uint64_t Length = B1 & 0x7f;
				if (Length == 126 || Length == 127) {
					const size_t Bytes = Length == 126 ? 2 : 8;
					if (!Fill(Bytes)) {
						break;
					}
					Length = 0;
					for (size_t Index = 0; Index < Bytes; ++Index) {
						Length = (Length << 8) | static_cast<uint8_t>(Buffer[Position++]);
					}
				}
				uint8_t Mask[4] = {0, 0, 0, 0};
				if (bMasked) {
					if (!Fill(4)) {
						break;
					}
					std::memcpy(Mask, Buffer.data() + Position, 4);
					Position += 4;
				}
				if (!Fill(static_cast<size_t>(Length))) {
					break;
				}
				std::vector<uint8_t> Payload(Buffer.begin() + static_cast<std::ptrdiff_t>(Position), Buffer.begin() + static_cast<std::ptrdiff_t>(Position + Length));
				Position += static_cast<size_t>(Length);
				if (bMasked) {
					for (size_t Index = 0; Index < Payload.size(); ++Index) {
						Payload[Index] ^= Mask[Index % 4];
					}
				}
				if (Position > 65536) {
					Buffer.erase(0, Position);
					Position = 0;
				}

				if (Opcode == 0x8) {
					CloseCode = Payload.size() >= 2 ? (Payload[0] << 8 | Payload[1]) : 1005;
					CloseReason = Payload.size() > 2 ? std::string(Payload.begin() + 2, Payload.end()) : std::string();
					const uint8_t Reply[2] = {static_cast<uint8_t>(CloseCode >> 8), static_cast<uint8_t>(CloseCode & 0xff)};
					S->WriteFrame(0x8, Reply, CloseCode == 1005 ? 0 : 2);
					break;
				}
				if (Opcode == 0x9) {
					S->WriteFrame(0xA, Payload.data(), Payload.size());
					continue;
				}
				if (Opcode == 0xA) {
					continue;
				}
				if (Opcode == 0x1 || Opcode == 0x2) {
					Message = std::move(Payload);
				} else if (Opcode == 0x0) {
					Message.insert(Message.end(), Payload.begin(), Payload.end());
				}
				if (bFin) {
					std::vector<uint8_t> Whole = std::move(Message);
					Message.clear();
					L->Post([S, Whole]() {
						if (!S->bDisabled && !S->bClosedPosted && S->Events.OnMessage) {
							S->Events.OnMessage(Whole);
						}
					});
				}
			}
		}
		{
			std::lock_guard<std::mutex> Lock(S->Mutex);
			shutdown(Fd, SHUT_RDWR);
			close(Fd);
			S->Fd = -1;
		}
		S->PostClosed(L, S, CloseCode, CloseReason);
	}).detach();
}

void FPosixWebSocket::Send(const std::vector<uint8_t>& Data)
{
	Shared->WriteFrame(0x2, Data.data(), Data.size());
}

void FPosixWebSocket::Close(int Code, const std::string& Reason)
{
	std::lock_guard<std::mutex> Lock(Shared->Mutex);
	Shared->bWantClose = true;
	if (Shared->Fd < 0) {
		return;
	}
	std::vector<uint8_t> Payload{static_cast<uint8_t>(Code >> 8), static_cast<uint8_t>(Code & 0xff)};
	Payload.insert(Payload.end(), Reason.begin(), Reason.end());
	Shared->WriteFrameLocked(0x8, Payload.data(), Payload.size());
}

void FPosixWebSocket::ForceDrop()
{
	std::lock_guard<std::mutex> Lock(Shared->Mutex);
	if (Shared->Fd >= 0) {
		shutdown(Shared->Fd, SHUT_RDWR);
	}
}

std::shared_ptr<GameFuseMP::IWebSocket> FPosixWebSocketFactory::Create(const std::string& Url, GameFuseMP::FWebSocketEvents Events)
{
	std::shared_ptr<FPosixWebSocket> Socket = std::make_shared<FPosixWebSocket>(Loop, Url, std::move(Events));
	Made.push_back(Socket);
	return Socket;
}

std::shared_ptr<FPosixWebSocket> FPosixWebSocketFactory::Latest()
{
	for (auto It = Made.rbegin(); It != Made.rend(); ++It) {
		if (std::shared_ptr<FPosixWebSocket> Socket = It->lock()) {
			return Socket;
		}
	}
	return nullptr;
}

// ---- the test stack ------------------------------------------------------------------------

FTestStack::~FTestStack()
{
	Stop();
}

bool FTestStack::Start(const std::string& MultiplayerDir, int RailsPort, int HostPort, std::string& Error)
{
	int In[2];
	int Out[2];
	if (pipe(In) != 0 || pipe(Out) != 0) {
		Error = "pipe failed";
		return false;
	}
	const std::string Script = MultiplayerDir + "/scripts/test-stack.mjs";
	const std::string Rails = std::to_string(RailsPort);
	const std::string Host = std::to_string(HostPort);
	Pid = fork();
	if (Pid == 0) {
		dup2(In[0], 0);
		dup2(Out[1], 1);
		close(In[1]);
		close(Out[0]);
		execlp("node", "node", Script.c_str(), "--rails-port", Rails.c_str(), "--host-port", Host.c_str(), "--exit-with-stdin", static_cast<char*>(nullptr));
		_exit(127);
	}
	close(In[0]);
	close(Out[1]);
	StdinFd = In[1];
	StdoutFd = Out[0];
	if (Pid < 0) {
		Error = "fork failed";
		return false;
	}

	std::string Line;
	const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
	while (std::chrono::steady_clock::now() < Deadline) {
		pollfd Poll{StdoutFd, POLLIN, 0};
		if (poll(&Poll, 1, 200) <= 0) {
			continue;
		}
		char Character = 0;
		const ssize_t Got = read(StdoutFd, &Character, 1);
		if (Got <= 0) {
			Error = "the test stack exited before it was ready (is node installed, and is " + Script + " there?)";
			return false;
		}
		if (Character != '\n') {
			Line.push_back(Character);
			continue;
		}
		GameFuseMP::Value Ready;
		if (!Line.empty() && Line[0] == '{' && GameFuseMP::Json::Parse(Line, Ready) && Ready.Get("ready").AsBool()) {
			ApiUrl = Ready.Get("apiUrl").AsString();
			HostUrl = Ready.Get("hostUrl").AsString();
			GameId = Ready.Get("gameId").AsInt();
			GameToken = Ready.Get("gameToken").AsString();
			// The game set up for P2P Multiplayer. (The stack has called it "relayGame"; "p2pGame" is taken when it names no other.)
			const char* P2PName = Ready.Get("relayGameId").AsInt() != 0 ? "relayGame" : "p2pGame";
			P2PGameId = Ready.Get(std::string(P2PName) + "Id").AsInt();
			P2PGameToken = Ready.Get(std::string(P2PName) + "Token").AsString();
			// Keep reading what it prints so it never blocks on a full pipe.
			const int Fd = StdoutFd;
			const bool bVerbose = std::getenv("GFMP_VERBOSE") != nullptr;
			std::thread([Fd, bVerbose]() {
				char Buffer[4096];
				ssize_t Count;
				while ((Count = read(Fd, Buffer, sizeof(Buffer))) > 0) {
					if (bVerbose) {
						fwrite(Buffer, 1, static_cast<size_t>(Count), stderr);
					}
				}
			}).detach();
			return true;
		}
		Line.clear();
	}
	Error = "the test stack did not say it was ready within 30 seconds";
	return false;
}

void FTestStack::Stop()
{
	if (StdinFd >= 0) {
		close(StdinFd); // --exit-with-stdin: it stops when its stdin closes
		StdinFd = -1;
	}
	if (Pid > 0) {
		int Status = 0;
		for (int Wait = 0; Wait < 50; ++Wait) {
			if (waitpid(Pid, &Status, WNOHANG) == Pid) {
				Pid = -1;
				break;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
		}
		if (Pid > 0) {
			kill(Pid, SIGTERM);
			std::this_thread::sleep_for(std::chrono::milliseconds(500));
			kill(Pid, SIGKILL);
			waitpid(Pid, &Status, 0);
			Pid = -1;
		}
	}
}

} // namespace GameFuseMPTest
