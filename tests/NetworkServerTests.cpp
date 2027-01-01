/*
 * Offline tests for the connection code in NetworkServer. A fake memory
 * reader stands in for eqgame.exe, and a client socket talks to the real
 * NetworkServer over loopback.
 *
 * Client and server share one thread: every wait pumps the server's socket
 * messages until something happens or a deadline passes, so no test depends
 * on a fixed sleep.
 */
#include "stdafx.h"

#include "ClientConnection.h"
#include "EQGameScanner.h"
#include "NetworkServer.h"
#include "OffsetCheck.h"
#include "ServerController.h"
#include "UpdateCheck.h"

#include <cstddef>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <thread>
#include <vector>

namespace
{
int g_checks   = 0;
int g_failures = 0;

// printf rather than cout: main() silences cout to hide the server's own output
#define CHECK_EQ(actual, expected)                                                                         \
	do                                                                                                     \
	{                                                                                                      \
		++g_checks;                                                                                        \
		long long _a = (long long)(actual);                                                                \
		long long _e = (long long)(expected);                                                              \
		if (_a != _e)                                                                                      \
		{                                                                                                  \
			++g_failures;                                                                                  \
			printf("FAIL %d: %s == %s (got %lld, expected %lld)\n", __LINE__, #actual, #expected, _a, _e); \
		}                                                                                                  \
	} while (0)

#define CHECK(cond)                                   \
	do                                                \
	{                                                 \
		++g_checks;                                   \
		if (!(cond))                                  \
		{                                             \
			++g_failures;                             \
			printf("FAIL %d: %s\n", __LINE__, #cond); \
		}                                             \
	} while (0)

const UINT kSocketMessage	= 1045; // the message openListenerSocket registers
const ULONGLONG kDeadlineMs = 5000;
const int kSpawnCount		= 4000;
const QWORD kSpawnListAddr	= 0x1000;

// Offsets of the fields in the fake spawns, also written to the ini file
const UINT kNextOffset	= 0x08;
const UINT kPrevOffset	= 0x10;
const UINT kNameOffset	= 0x20;
const UINT kXOffset		= 0x60;
const UINT kIdOffset	= 0x70;
const UINT kLevelOffset = 0x80;
const UINT kTypeOffset	= 0x81;

// Holds a list of kSpawnCount spawns at addresses 1, 2, 3, ... Each spawn's id is its address.
class FakeMemReader : public MemReaderInterface
{
public:
	int memoryReads = 0;
	bool valid		= true;
	DWORD pid		= 42;
	std::string exePath;
	int searches = 0; // for a game process

	bool isValid() override
	{
		return valid;
	}
	bool openFirstProcess(const string&, bool) override
	{
		searches++;
		return valid;
	}
	bool openNextProcess(const string&, bool) override
	{
		return false;
	}
	QWORD extractPointer(QWORD) override
	{
		return 0;
	}
	QWORD extractRAWPointer(QWORD offset) override
	{
		memoryReads++;
		return offset == kSpawnListAddr ? 1 : 0;
	}
	string extractString(QWORD) override
	{
		return "";
	}
	string extractString2(QWORD) override
	{
		memoryReads++;
		return "qeynos";
	}
	bool extractToBuffer(QWORD offset, char* buffer, UINT size) override
	{
		memoryReads++;
		memset(buffer, 0, size);
		QWORD next = offset < (QWORD)kSpawnCount ? offset + 1 : 0;
		float x	   = (float)offset;
		UINT id	   = (UINT)offset;
		memcpy(buffer + kNextOffset, &next, sizeof(next));
		memcpy(buffer + kNameOffset, "a_rat", 6);
		memcpy(buffer + kXOffset, &x, sizeof(x));
		memcpy(buffer + kIdOffset, &id, sizeof(id));
		buffer[kLevelOffset] = 7;
		buffer[kTypeOffset]	 = (char)(id % 4 < 2 ? 1 : id % 4 == 2 ? 0
																   : 2); // half NPCs, a quarter each players and corpses
		return true;
	}
	DWORD getCurrentPID() override
	{
		return pid;
	}
	string getCurrentExePath() const override
	{
		return exePath;
	}
	QWORD getCurrentBaseAddress() override
	{
		return 0;
	}
	HANDLE getCurrentHandle() override
	{
		return NULL;
	}
	float extractFloat(QWORD) override
	{
		return 0;
	}
	BYTE extractBYTE(QWORD) override
	{
		return 0;
	}
	UINT extractUINT(QWORD) override
	{
		return 0;
	}
};

FakeMemReader g_reader;
NetworkServer* g_server		   = nullptr;
ClientConnection* g_connection = nullptr;
u_short g_port				   = 0;
int g_reads					   = 0; // FD_READ messages handled
int g_closes				   = 0; // FD_CLOSE messages handled

LRESULT CALLBACK TestWndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message != kSocketMessage)
		return DefWindowProc(hWnd, message, wParam, lParam);

	g_reads += WSAGETSELECTEVENT(lParam) == FD_READ;
	g_closes += WSAGETSELECTEVENT(lParam) == FD_CLOSE;
	g_connection->handleSocketMessage(lParam);
	return 0;
}

void PumpMessages()
{
	MSG msg;
	while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE))
		DispatchMessage(&msg);
}

template <typename Condition>
bool WaitUntil(Condition condition)
{
	ULONGLONG deadline = GetTickCount64() + kDeadlineMs;
	while (!condition())
	{
		if (GetTickCount64() > deadline)
			return false;
		// Wakes up early if a socket message arrives
		MsgWaitForMultipleObjects(0, NULL, FALSE, 1, QS_ALLINPUT);
		PumpMessages();
	}
	return true;
}

// Client side of the connection
class TestClient
{
public:
	explicit TestClient(int receiveBufferSize = 0)
	{
		m_socket = socket(AF_INET, SOCK_STREAM, 0);
		if (receiveBufferSize)
			setsockopt(m_socket, SOL_SOCKET, SO_RCVBUF, (const char*)&receiveBufferSize, sizeof(receiveBufferSize));

		sockaddr_in address{};
		address.sin_family		= AF_INET;
		address.sin_port		= htons(g_port);
		address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		CHECK_EQ(connect(m_socket, (const sockaddr*)&address, sizeof(address)), 0);

		u_long nonBlocking = 1;
		ioctlsocket(m_socket, FIONBIO, &nonBlocking);
	}

	~TestClient()
	{
		closesocket(m_socket);
	}

	// Drops the connection the way a crash does, instead of closing it
	void reset()
	{
		linger now = {1, 0};
		setsockopt(m_socket, SOL_SOCKET, SO_LINGER, (const char*)&now, sizeof(now));
		closesocket(m_socket);
		m_socket = INVALID_SOCKET;
	}

	TestClient(const TestClient&)			 = delete;
	TestClient& operator=(const TestClient&) = delete;

	void request(int flags)
	{
		CHECK_EQ(send(m_socket, (const char*)&flags, sizeof(flags), 0), sizeof(flags));
	}

	// Reads one whole reply. Returns false if it does not arrive in time.
	bool readReply(std::vector<netBuffer_t>& records)
	{
		int count = 0;
		records.clear();
		if (!read((char*)&count, sizeof(count)) || count < 0 || count > kSpawnCount + 10)
			return false;
		records.resize((size_t)count);
		return count == 0 || read((char*)records.data(), records.size() * sizeof(netBuffer_t));
	}

private:
	SOCKET m_socket;

	bool read(char* buffer, size_t size)
	{
		size_t received = 0;
		bool closed		= false;
		auto readMore	= [&]
		{
			while (received < size)
			{
				int result = recv(m_socket, buffer + received, (int)(size - received), 0);
				if (result == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK)
					return false;
				if (result <= 0)
				{
					closed = true;
					return true;
				}
				received += (size_t)result;
			}
			return true;
		};
		return WaitUntil(readMore) && !closed;
	}
};

void CheckZoneReply(TestClient& client)
{
	std::vector<netBuffer_t> records;
	client.request(NetworkServer::IPT_zone);
	CHECK(client.readReply(records));
	CHECK_EQ(records.size(), 1);
	if (records.size() == 1)
	{
		CHECK_EQ(records[0].flags, NetworkServer::OPT_zone);
		CHECK_EQ(strncmp(records[0].name, "qeynos", sizeof(records[0].name)), 0);
	}
}

// The client reads these positions directly, so they can't change without a client change
void TestRecordLayout()
{
	CHECK_EQ(sizeof(netBuffer_t), 100);
	CHECK_EQ(offsetof(netBuffer_t, name), 0);
	CHECK_EQ(offsetof(netBuffer_t, x), 30);
	CHECK_EQ(offsetof(netBuffer_t, y), 34);
	CHECK_EQ(offsetof(netBuffer_t, z), 38);
	CHECK_EQ(offsetof(netBuffer_t, heading), 42);
	CHECK_EQ(offsetof(netBuffer_t, speed), 46);
	CHECK_EQ(offsetof(netBuffer_t, id), 50);
	CHECK_EQ(offsetof(netBuffer_t, owner), 54);
	CHECK_EQ(offsetof(netBuffer_t, type), 58);
	CHECK_EQ(offsetof(netBuffer_t, _class), 59);
	CHECK_EQ(offsetof(netBuffer_t, race), 60);
	CHECK_EQ(offsetof(netBuffer_t, level), 64);
	CHECK_EQ(offsetof(netBuffer_t, hidden), 65);
	CHECK_EQ(offsetof(netBuffer_t, primary), 66);
	CHECK_EQ(offsetof(netBuffer_t, offhand), 70);
	CHECK_EQ(offsetof(netBuffer_t, lastName), 74);
	CHECK_EQ(offsetof(netBuffer_t, flags), 96);

	CHECK_EQ(offsetof(netBuffer_t, worldClock.hour), 58);
	CHECK_EQ(offsetof(netBuffer_t, worldClock.minute), 59);
	CHECK_EQ(offsetof(netBuffer_t, worldClock.year), 60);
	CHECK_EQ(offsetof(netBuffer_t, worldClock.day), 64);
	CHECK_EQ(offsetof(netBuffer_t, worldClock.month), 65);
}

// #61: this reply has to stay the same in every version, so that any client can read it
void CheckVersionReply()
{
	TestClient client;
	std::vector<netBuffer_t> records;
	client.request(0x100);
	CHECK(client.readReply(records));
	CHECK_EQ(records.size(), 1);
	if (records.size() == 1)
	{
		netBuffer_t expected{};
		expected.id	   = 1;
		expected.flags = 9;
		CHECK_EQ(memcmp(&records[0], &expected, sizeof(expected)), 0);
	}
}

void TestProtocolVersion()
{
	CheckVersionReply();

	// With other flags, the reply is the same as without the version flag
	TestClient client;
	std::vector<netBuffer_t> records;
	client.request(NetworkServer::IPT_version | NetworkServer::IPT_spawns);
	CHECK(client.readReply(records));
	CHECK_EQ(records.size(), kSpawnCount);
	if (!records.empty())
		CHECK_EQ(records[0].flags, NetworkServer::OPT_spawns);
}

// #55: the first request after a half-finished process switch was taken as a process ID
void TestInterruptedProcessSwitch()
{
	int reads  = g_reads;
	int closes = g_closes;
	{
		TestClient client;
		client.request(NetworkServer::IPT_setproc);
		CHECK(WaitUntil([&]
			{ return g_reads > reads; }));
	}
	CHECK(WaitUntil([&]
		{ return g_closes > closes; }));

	TestClient client;
	CheckZoneReply(client);
}

// Sends more spawn requests than the socket has room to answer, and reads
// nothing until the server is stuck in the middle of a reply
void FillConnection(TestClient& client, int requests)
{
	for (int i = 0; i < requests; i++)
		client.request(NetworkServer::IPT_spawns);
	CHECK(WaitUntil([]
		{ return g_server->hasPendingOutput(); }));
}

// #56: replies were cut short when the socket could not take all of the data at once
void TestSlowClientGetsWholeReplies()
{
	const int requests = 20;
	TestClient client(4096);
	FillConnection(client, requests);

	int goodReplies = 0;
	std::vector<netBuffer_t> records;
	while (goodReplies < requests && client.readReply(records) && records.size() == (size_t)kSpawnCount)
	{
		bool inOrder = true;
		for (int i = 0; i < kSpawnCount; i++)
			inOrder = inOrder && records[(size_t)i].id == (UINT)(i + 1);
		if (!inOrder)
			break;
		goodReplies++;
	}
	CHECK_EQ(goodReplies, requests);

	if (goodReplies == requests)
	{
		CHECK_EQ(strncmp(records[0].name, "a_rat", sizeof(records[0].name)), 0);
		CHECK(records[0].x == 1.0f);
		CHECK_EQ(records[0].level, 7);
		CHECK_EQ(records[0].flags, NetworkServer::OPT_spawns);
	}
}

// The rest of a reply to a client that has gone must not reach the next one
void TestUnsentReplyIsDroppedOnNewConnection()
{
	{
		TestClient client(4096);
		FillConnection(client, 20);
	}

	TestClient client;
	CheckZoneReply(client);
}

// #74: without offsets, the server answers but does not read the game's memory
void TestNoOffsets()
{
	IniReader noIni;
	noIni.openFile("C:\\no-such-folder\\myseqserver.ini");
	g_server->init(&noIni);
	CHECK(!g_server->hasOffsets());

	int memoryReads = g_reader.memoryReads;
	TestClient client;
	std::vector<netBuffer_t> records;
	client.request(NetworkServer::IPT_zone | NetworkServer::IPT_self | NetworkServer::IPT_spawns | NetworkServer::IPT_ground | NetworkServer::IPT_world);
	CHECK(client.readReply(records));
	CHECK_EQ(records.size(), 1);
	if (records.size() == 1)
	{
		CHECK_EQ(records[0].flags, NetworkServer::OPT_process);
		CHECK_EQ(records[0].id, 0);
	}
	CHECK_EQ(g_reader.memoryReads, memoryReads);

	CheckVersionReply();
}

u_short FindFreePort();

// Keeps everything that the server reports
class RecordedEvents : public ServerEvents
{
public:
	std::vector<std::string> log, errors, listening, characters, counts;
	std::vector<std::string> builds;
	std::vector<ServerStatus> statuses;
	std::map<int, QWORD> offsets;

	void onLog(const string& message) override
	{
		log.push_back(message);
	}
	void onError(const string&, const string& text) override
	{
		errors.push_back(text);
	}
	void onListening(const string& address, UINT port) override
	{
		listening.push_back(address + ":" + std::to_string(port));
	}
	void onOffset(int type, QWORD value) override
	{
		offsets[type] = value;
	}
	void onCharacter(const string& zone, const string& name) override
	{
		characters.push_back(zone + "/" + name);
	}
	void onSpawnCounts(int npcs, int players, int corpses) override
	{
		counts.push_back(std::to_string(npcs) + " npcs, " + std::to_string(players) + " players, " + std::to_string(corpses) + " corpses");
	}
	void onStatus(ServerStatus status) override
	{
		statuses.push_back(status);
	}
	void onGameBuild(bool differs, const string& path, bool firstTime) override
	{
		builds.push_back(std::string(differs ? "differs " : "same ") + path + (firstTime ? " first" : ""));
	}
	void onItemCount(int items) override
	{
		counts.push_back(std::to_string(items) + " items");
	}

	int logged(const char* text) const
	{
		int count = 0;
		for (const std::string& line : log)
			count += line.find(text) != std::string::npos;
		return count;
	}
};

// Starts to record once the client of the last test is gone
void Record(RecordedEvents* events)
{
	CHECK(WaitUntil([]
		{ return g_connection->status() == ServerStatus::Listening; }));
	g_server->setEvents(events);
	g_connection->setEvents(events);
}

// #67: the log shows what only console mode used to print. #97: so do the events.
void TestGameDataEvents()
{
	RecordedEvents events;
	Record(&events);
	g_reader.pid = 43;

	{
		TestClient client;
		std::vector<netBuffer_t> records;
		const int everything = NetworkServer::IPT_zone | NetworkServer::IPT_self | NetworkServer::IPT_target | NetworkServer::IPT_spawns | NetworkServer::IPT_ground | NetworkServer::IPT_world;

		// The zone alone has no counts to show
		CheckZoneReply(client);
		CHECK_EQ(events.logged("Reading game process 43, base address 0x0"), 1);
		CHECK_EQ(events.logged("Zone "), 0);
		CHECK(events.characters == std::vector<std::string>({"/", "qeynos/"}));
		CHECK(events.counts.empty());

		// Written once, not for each request
		for (int i = 0; i < 3; i++)
		{
			client.request(everything);
			CHECK(client.readReply(records));
		}
		CHECK_EQ(events.logged("Zone qeynos: 4000 spawns, 0 items"), 1);
		CHECK_EQ(events.logged("Addresses: self none, spawns 0x1, target none, items none, world none"), 1);
		CHECK(events.counts == std::vector<std::string>({"2000 npcs, 1000 players, 1000 corpses", "0 items"}));
		CHECK_EQ(events.characters.size(), 2);

		g_reader.valid = false;
		for (int i = 0; i < 3; i++)
		{
			client.request(everything);
			CHECK(client.readReply(records));
		}
		CHECK_EQ(events.logged("No game process found"), 1);
		g_reader.valid = true;
	}

	CHECK(events.errors.empty());
	Record(NULL);
}

// #97: the status of the connection
void TestStatus()
{
	using S			  = ServerStatus;
	const int request = NetworkServer::IPT_zone;
	std::vector<netBuffer_t> records;
	RecordedEvents events;
	Record(&events);

	{
		TestClient client;
		CheckZoneReply(client);
		CHECK(g_connection->status() == S::Connected);

		// Only a client that sends nothing for a while is stale, and it can come back
		g_connection->checkStale(GetTickCount64());
		CHECK(g_connection->status() == S::Connected);
		g_connection->checkStale(GetTickCount64() + ClientConnection::kStaleAfterMs + 1000);
		CHECK(g_connection->status() == S::Stale);
		client.request(request);
		CHECK(client.readReply(records));
		CHECK(g_connection->status() == S::Connected);

		// Without a game, the server looks for one at some of the requests
		g_reader.valid	  = false;
		g_reader.searches = 0;
		for (int i = 0; i < 10; i++)
		{
			client.request(request);
			CHECK(client.readReply(records));
		}
		CHECK(g_connection->status() == S::NoGame);
		CHECK_EQ(g_reader.searches, 1);
		g_reader.valid = true;
	}
	CHECK(WaitUntil([]
		{ return g_connection->status() == S::Listening; }));
	CHECK(events.statuses == std::vector<S>({S::Connected, S::Stale, S::Connected, S::NoGame, S::Listening}));
	CHECK(events.characters.back() == "/");
	Record(NULL);
}

// A lost connection comes with one of several error codes. Only WSAECONNABORTED used to be handled.
void TestLostConnection()
{
	RecordedEvents events;
	Record(&events);

	TestClient client;
	CheckZoneReply(client);
	client.reset();
	CHECK(WaitUntil([]
		{ return g_connection->status() == ServerStatus::Listening; }));
	CHECK_EQ(events.logged("Closing client socket"), 1);

	// Every error code means that the connection is gone
	for (int error : {WSAECONNABORTED, WSAECONNRESET, WSAENETDOWN})
	{
		TestClient next;
		CheckZoneReply(next);
		g_connection->handleSocketMessage(WSAMAKESELECTREPLY(FD_CLOSE, error));
		CHECK(g_connection->status() == ServerStatus::Listening);
	}
	Record(NULL);
}

// #76: the offsets are compared with the game once for each process
void TestGameBuild(IniReader& ini)
{
	char tempDir[MAX_PATH];
	char exePath[MAX_PATH];
	CHECK(GetTempPathA(MAX_PATH, tempDir) && GetTempFileNameA(tempDir, "exe", 0, exePath));
	{
		std::ofstream file(exePath);
		file << "another build";
	}
	g_reader.exePath = exePath;
	ini.clientHash = ini.spawnInfoHash = "7efd594b1a02a596f31e5d598690b384dd3e3ddd";

	RecordedEvents events;
	Record(&events);
	const std::string differs = std::string("differs ") + exePath;
	{
		TestClient client;
		g_reader.pid = 50;
		CheckZoneReply(client);
		client.request(NetworkServer::IPT_zone | NetworkServer::IPT_self);
		std::vector<netBuffer_t> records;
		CHECK(client.readReply(records));
		CHECK(events.builds == std::vector<std::string>({differs + " first"}));
		CHECK(g_connection->gameBuildDiffers());
		CHECK_EQ(events.logged("The offsets are for another build"), 1);

		// Another process of the same build
		g_reader.pid = 51;
		client.request(NetworkServer::IPT_self);
		CHECK(client.readReply(records));
		CHECK(events.builds.back() == differs);

		// After a scan of this build
		EQGameScanner scanner;
		scanner.setExe(exePath);
		ini.clientHash = ini.spawnInfoHash = scanner.computeClientHash();
		events.builds.clear();
		g_connection->recheckGameBuild();
		CHECK(events.builds == std::vector<std::string>({"same ", std::string("same ") + exePath}));
		CHECK(!g_connection->gameBuildDiffers());
	}
	Record(NULL);
	g_reader.exePath = "";
	DeleteFileA(exePath);
}

// #97: starting the server needs no window, also when it fails
void TestStartEvents()
{
	RecordedEvents events;
	static NetworkServer second;
	second.setEvents(&events);
	second.hwnd = g_server->hwnd;

	const std::string iniPath = "C:\\no-such-folder\\myseqserver.ini";
	IniReader noIni;
	noIni.openFile(iniPath);
	second.init(&noIni);
	CHECK_EQ(events.offsets.size(), NetworkServer::OT_max);
	CHECK_EQ(events.offsets[NetworkServer::OT_spawnlist], 0);

	second.setPort(g_port); // the first server has it
	CHECK(!second.openListenerSocket());
	CHECK_EQ(events.errors.size(), 1);
	CHECK(events.listening.empty());
	second.closeListenerSocket();

	u_short port = FindFreePort();
	second.setPort(port);
	CHECK(second.openListenerSocket());
	CHECK_EQ(events.errors.size(), 1);
	CHECK_EQ(events.listening.size(), 1);
	CHECK(!events.listening.empty() && events.listening[0].find(":" + std::to_string(port)) != std::string::npos);
	second.closeListenerSocket();
	second.setEvents(NULL);
}

u_short FindFreePort()
{
	sockaddr_in address{};
	address.sin_family		= AF_INET;
	address.sin_addr.s_addr = htonl(INADDR_ANY);
	int size				= sizeof(address);
	SOCKET s				= socket(AF_INET, SOCK_STREAM, 0);
	bool ok					= bind(s, (const sockaddr*)&address, sizeof(address)) == 0 && getsockname(s, (sockaddr*)&address, &size) == 0;
	closesocket(s);
	return ok ? ntohs(address.sin_port) : (u_short)0;
}

// #72: the port can be changed while the server runs
void TestChangePort()
{
	u_short oldPort = g_port;
	CHECK_EQ(g_server->getPort(), oldPort);
	CHECK(!NetworkServer::isPortAvailable(oldPort));

	g_port = FindFreePort();
	CHECK(NetworkServer::isPortAvailable(g_port));
	g_server->setPort(g_port);
	g_server->closeListenerSocket();
	CHECK(g_server->openListenerSocket());

	CHECK(NetworkServer::isPortAvailable(oldPort));
	CHECK(!NetworkServer::isPortAvailable(g_port));
	TestClient client;
	CheckZoneReply(client);
}

// Runs the actions on its own server, and never looks for a real game
class TestController : public ServerController
{
public:
	using ServerController::ServerController;

	OffsetCheck gameCheck;
	std::vector<std::string> checkedHashes;

protected:
	OffsetCheck checkGame(const string& scannedHash) override
	{
		checkedHashes.push_back(scannedHash);
		return gameCheck;
	}
};

struct ControllerFixture
{
	FakeMemReader reader;
	NetworkServer server;
	IniReader ini;
	ClientConnection connection{server, reader, ini};
	StartupOptions options;
	TestController controller{server, connection, ini, options};
	RecordedEvents events;

	ControllerFixture()
	{
		char tempDir[MAX_PATH] = "";
		char path[MAX_PATH]	   = "";
		CHECK(GetTempPathA(MAX_PATH, tempDir) && GetTempFileNameA(tempDir, "ctl", 0, path));
		options.offsetsFile	 = path;
		options.configFile	 = options.offsetsFile + ".config.ini";
		options.patternsFile = options.offsetsFile + ".patterns.ini";

		reader.pid	= 0;
		server.hwnd = g_server->hwnd;
		server.setEvents(&events);
		connection.setEvents(&events);
		controller.setEvents(&events);
	}

	~ControllerFixture()
	{
		server.closeListenerSocket();
		DeleteFileA(options.offsetsFile.c_str());
		DeleteFileA(options.configFile.c_str());
	}

	ControllerFixture(const ControllerFixture&)			   = delete;
	ControllerFixture& operator=(const ControllerFixture&) = delete;

	void writeOffsets(const std::string& primaryHash, const std::string& secondaryHash, const std::string& spawnInfo = "")
	{
		std::ofstream file(options.offsetsFile);
		file << "[File Info]\nPatchDate=1/1/2026\nClientHash=" << primaryHash << "\nSpawnInfoHash=" << secondaryHash
			 << "\n[Memory Offsets]\nSpawnHeaderAddr=0x1000\nZoneAddr=0x1008\n[SpawnInfo Offsets]\nNextOffset=8\nPrevOffset=0x10\nNameOffset=0x20\n"
			 << spawnInfo;
	}

	void writePort(UINT port)
	{
		std::ofstream file(options.configFile);
		file << "[Server]\nPort=" << port << "\n";
	}

	bool start()
	{
		controller.openIniFiles();
		return controller.start();
	}
};

// Keeps a port from being used, until it is destroyed
class PortBlocker
{
public:
	explicit PortBlocker(u_short port) :
		m_socket(socket(AF_INET, SOCK_STREAM, 0))
	{
		sockaddr_in address{};
		address.sin_family		= AF_INET;
		address.sin_port		= htons(port);
		address.sin_addr.s_addr = htonl(INADDR_ANY);
		CHECK_EQ(bind(m_socket, (const sockaddr*)&address, sizeof(address)), 0);
	}
	~PortBlocker()
	{
		closesocket(m_socket);
	}
	PortBlocker(const PortBlocker&)			   = delete;
	PortBlocker& operator=(const PortBlocker&) = delete;

private:
	SOCKET m_socket;
};

// #101: starting, and reading the ini files again
void TestStartAndReload()
{
	ControllerFixture f;
	const u_short port	   = FindFreePort();
	const std::string hash = "aa";
	f.writePort(port);
	CHECK(f.start());
	CHECK(f.server.isListening());
	CHECK_EQ(f.server.getPort(), port);
	CHECK(f.connection.status() == ServerStatus::Listening);
	CHECK_EQ(f.events.logged("Run both Offset Finder scans"), 1);
	CHECK(f.controller.patchText() == "None - run the Offset Finder");

	f.controller.reload();
	CHECK(f.events.log.back().find("Reload: no offsets in " + f.options.offsetsFile) == 0);

	f.writeOffsets(hash, hash);
	f.controller.reload();
	CHECK(f.events.log.back() == "Reload: offsets and config reloaded successfully");
	CHECK(f.server.hasOffsets());
	CHECK(f.controller.patchText().find("1/1/2026") != std::string::npos);

	// Another port in the settings file
	const u_short secondPort = FindFreePort();
	f.writePort(secondPort);
	f.controller.reload();
	CHECK_EQ(f.server.getPort(), secondPort);
	CHECK(NetworkServer::isPortAvailable(port));
	CHECK(!NetworkServer::isPortAvailable(secondPort));

	// One that can't be used: the server stays on the port that it has
	f.writePort(g_port);
	f.controller.reload();
	CHECK_EQ(f.server.getPort(), secondPort);
	CHECK(f.server.isListening());
	CHECK_EQ(f.events.logged("can't be used, still using"), 1);
	CHECK(f.events.log.back() == "Reload: offsets reloaded, but the port was not changed");
	CHECK(f.events.errors.empty());
}

// #101: the server closed if its port could not be opened again
void TestPortLost()
{
	ControllerFixture f;
	const u_short port = FindFreePort();
	f.writePort(port);
	{
		PortBlocker other(port);
		CHECK(!f.start());
		CHECK(!f.server.isListening());
		CHECK(f.connection.status() == ServerStatus::PortClosed);
		CHECK_EQ(f.events.errors.size(), 1);
		CHECK(f.events.errors.back().find("Exiting.") != std::string::npos);
	}
	f.controller.reload();
	CHECK(f.server.isListening());
	CHECK(f.connection.status() == ServerStatus::Listening);

	f.server.closeListenerSocket();
	{
		PortBlocker other(port);
		f.controller.reload();
		CHECK(!f.server.isListening());
		CHECK(f.connection.status() == ServerStatus::PortClosed);
		CHECK(f.events.log.back() == "Reload: config reloaded, but the listener failed to reopen (check the port)");
		CHECK_EQ(f.events.errors.size(), 2);
		CHECK(f.events.errors.back().find("Exiting.") == std::string::npos);

		CHECK(f.controller.changePort(port).find("can't be used") != std::string::npos);
	}

	// The same port works once it is free
	CHECK(f.controller.changePort(port).empty());
	CHECK(f.server.isListening());
	CHECK(f.connection.status() == ServerStatus::Listening);
}

// #72: the Change button next to the port
void TestChangePortAction()
{
	ControllerFixture f;
	const u_short port = FindFreePort();
	f.writePort(port);
	CHECK(f.start());

	CHECK(f.controller.changePort(0) == "Enter a number from 1 to 65535.");
	CHECK(f.controller.changePort(65536) == "Enter a number from 1 to 65535.");
	CHECK(f.controller.changePort(g_port).find("can't be used") != std::string::npos);
	CHECK_EQ(f.server.getPort(), port);
	CHECK_EQ(f.ini.readPort(), port);

	const u_short newPort = FindFreePort();
	CHECK(f.controller.changePort(newPort).empty());
	CHECK_EQ(f.server.getPort(), newPort);
	CHECK_EQ(f.ini.readPort(), newPort);
	CHECK(!NetworkServer::isPortAvailable(newPort));
	CHECK(NetworkServer::isPortAvailable(port));
	CHECK(f.events.log.back().find("Port " + std::to_string(newPort) + " saved in " + f.options.configFile) == 0);

	// The same port is saved again, but there is no need to open it again
	size_t opened = f.events.listening.size();
	CHECK(f.controller.changePort(newPort).empty());
	CHECK_EQ(f.events.listening.size(), opened);

	// Nothing changes if it can't be saved
	f.ini.openConfigFile("C:\\no-such-folder\\config.ini");
	CHECK(f.controller.changePort(port).find("could not be saved") != std::string::npos);
	CHECK_EQ(f.server.getPort(), newPort);
}

ScanResult MakeScan(const std::string& hash, ScannedOffset::State state)
{
	ScannedOffset offset;
	offset.name	 = "ZoneAddr";
	offset.value = 0x1008;
	offset.state = state;

	ScanResult result;
	result.fileFound  = true;
	result.clientHash = hash;
	result.offsets.push_back(offset);
	return result;
}

// #101: what happens after a scan
void TestFinishScan()
{
	using State = ScannedOffset::State;
	ControllerFixture f;
	f.writePort(FindFreePort());
	f.writeOffsets("aa", "aa");
	CHECK(f.start());
	f.controller.gameCheck.text = "live values\r\n";
	const size_t opened			= f.events.listening.size();

	ScanResult missing;
	ScanReport report = f.controller.finishScan(missing);
	CHECK(report.text == missing.text());
	CHECK(report.status.find("Scan failed") == 0);
	CHECK(f.controller.checkedHashes.empty());

	const ScanResult match = MakeScan("aa", State::Match);
	report				   = f.controller.finishScan(match);
	CHECK(report.text == "[Values in the game]\r\nlive values\r\n\r\n" + match.text());
	CHECK(report.status.find("No offsets changed") == 0);
	CHECK(f.controller.checkedHashes == std::vector<std::string>({"aa"}));
	CHECK_EQ(f.events.listening.size(), opened);

	// Only changed offsets are loaded into the server
	report = f.controller.finishScan(MakeScan("aa", State::Written));
	CHECK(report.status.find("Changed offsets written") == 0);
	CHECK_EQ(f.events.listening.size(), opened + 1);

	CHECK(f.controller.finishScan(MakeScan("aa", State::NotFound)).status.find("Some offsets were not found") == 0);

	// After a patch, the values can only be checked once both scans are done
	f.controller.checkedHashes.clear();
	f.writeOffsets("bb", "aa");
	report = f.controller.finishScan(MakeScan("bb", State::Written));
	CHECK(report.status.find("Saved. Now run the other scan too") == 0);
	CHECK(report.text.find("Not checked yet. Run the other scan too.") != std::string::npos);
	CHECK(f.controller.checkedHashes.empty());
	f.writeOffsets("bb", "bb");
	report = f.controller.finishScan(MakeScan("bb", State::Written));
	CHECK(report.status.find("Changed offsets written") == 0);
	CHECK(f.controller.checkedHashes == std::vector<std::string>({"bb"}));

	// Problems come before anything else
	f.controller.gameCheck.problems = 1;
	CHECK(f.controller.finishScan(MakeScan("bb", State::NotFound)).status.find("Some offsets may be wrong") == 0);
	f.controller.gameCheck.problems = 0;
	f.writeOffsets("bb", "bb", "PrimaryOffset=0x10f4\nOffhandOffset=0x1110\n");
	report = f.controller.finishScan(match);
	CHECK(report.text.find("[Warning]\r\nOffhandOffset is 0x1110") == 0);
	report = f.controller.finishScan(MakeScan("bb", State::Match));
	CHECK(report.status.find("Some offsets may be wrong") == 0);

	{
		std::ofstream file(f.options.offsetsFile);
		file << "[File Info]\nPatchDate=1/1/2026\nClientHash=bb\n";
	}
	CHECK(f.controller.finishScan(MakeScan("bb", State::Written)).status.find("Offsets are still missing") == 0);
}

// Pretends that several games run
class SeveralGames : public FakeMemReader
{
public:
	std::vector<std::string> games; // paths
	size_t opened = 0;

	bool openFirstProcess(const string&, bool) override
	{
		opened = 0;
		return openNextProcess("", false);
	}
	bool openNextProcess(const string&, bool) override
	{
		if (opened == games.size())
			return false;
		exePath = games[opened++];
		return true;
	}
};

// #91: only the game that was scanned is checked
void TestCheckRunningGame()
{
	char tempDir[MAX_PATH];
	char exePath[MAX_PATH];
	CHECK(GetTempPathA(MAX_PATH, tempDir) && GetTempFileNameA(tempDir, "exe", 0, exePath));
	{
		std::ofstream file(exePath);
		file << "the scanned build";
	}
	EQGameScanner scanner;
	scanner.setExe(exePath);
	const std::string hash = scanner.computeClientHash();
	IniReader noIni;
	noIni.openFile("C:\\no-such-folder\\myseqserver.ini");

	SeveralGames reader;
	CHECK(CheckRunningGame(&reader, &noIni, hash).text.find("EverQuest is not running") == 0);

	reader.games = {"C:\\no-such-folder\\eqgame.exe"};
	CHECK(CheckRunningGame(&reader, &noIni, hash).text.find("The running game is not the EQgame.exe that was scanned") == 0);

	reader.games.push_back(exePath);
	OffsetCheck check = CheckRunningGame(&reader, &noIni, hash);
	CHECK_EQ(reader.opened, 2);
	CHECK(!check.text.empty());
	CHECK(check.text == CheckLiveValues(&reader, &noIni).text);
	DeleteFileA(exePath);
}

void TestCompareRelease()
{
	auto newer = [](const string& tag, const string& current)
	{ return CompareRelease("{\"id\": 1, \"tag_name\": \"" + tag + "\", \"name\": \"x\"}", current); };

	CHECK(newer("v3.3.0", "3.2.0").version == "3.3.0");
	CHECK(newer("3.2.1", "3.2.0").version == "3.2.1");
	CHECK(newer("v3.10.0", "3.9.0").version == "3.10.0");
	CHECK(newer("v4.0.0", "3.9.9").version == "4.0.0");

	for (const char* tag : {"v3.2.0", "v3.1.9", "v2.9.9"})
	{
		CHECK(newer(tag, "3.2.0").answered);
		CHECK(newer(tag, "3.2.0").version == "");
	}

	// The version becomes part of a link, so nothing but a plain version is accepted
	for (const char* tag : {"", "v", "v4", "v4.0", "v4.0.0.0", "v4.0.0-beta", "v4..0", "v-4.0.0", "v4.0.0 ", "v4.0.999999", "latest", "v4.0.0/../x"})
		CHECK(!newer(tag, "3.2.0").answered);

	for (const char* release : {"", "{}", "\"tag_name\"", "\"tag_name\":", "\"tag_name\": \"", "\"tag_name\": \"v4.0.0", "{\"tag_name\": null}", "<html>"})
		CHECK(!CompareRelease(release, "3.2.0").answered);

	CHECK(!newer("v4.0.0", "").answered);

	// Release notes that mention the field
	CHECK(CompareRelease("{\"body\": \"\\\"tag_name\\\": \\\"v9.0.0\\\"\", \"tag_name\":\"v3.3.0\"}", "3.2.0").version == "3.3.0");
	CHECK(ReleasePage("3.3.0") == "https://github.com/Bishop-Software/myseqserver/releases/tag/v3.3.0");
}

// Answers one request on this computer, and returns what FindNewerVersion makes of it
UpdateResult AskLocalServer(const string& reply, string* request = nullptr)
{
	SOCKET listener			= socket(AF_INET, SOCK_STREAM, 0);
	sockaddr_in address		= {};
	address.sin_family		= AF_INET;
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	int size				= sizeof(address);
	CHECK(bind(listener, (sockaddr*)&address, size) == 0 && listen(listener, 1) == 0 && getsockname(listener, (sockaddr*)&address, &size) == 0);

	string received;
	std::thread web([&]
		{
			SOCKET client	= accept(listener, NULL, NULL);
			char data[2048] = "";
			int count		= 1;
			while (received.find("\r\n\r\n") == string::npos && (count = recv(client, data, sizeof(data), 0)) > 0)
				received.append(data, count);
			send(client, reply.c_str(), (int)reply.size(), 0);
			shutdown(client, SD_SEND);
			while (recv(client, data, sizeof(data), 0) > 0)
				;
			closesocket(client); });
	UpdateResult result = FindNewerVersion(L"http://127.0.0.1:" + std::to_wstring(ntohs(address.sin_port)) + L"/latest?x=1", "3.2.0");
	web.join();
	closesocket(listener);
	if (request)
		*request = received;
	return result;
}

void TestFindNewerVersion()
{
	const string release = "{\"tag_name\":\"v3.3.0\"}";
	const string ok		 = "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n";

	string request;
	CHECK(AskLocalServer(ok + release, &request).version == "3.3.0");
	CHECK(request.find("GET /latest?x=1 ") == 0);
	CHECK(request.find("User-Agent: MySEQ-Server\r\n") != string::npos);

	CHECK(AskLocalServer(ok + "{\"body\":\"" + string(100000, 'x') + "\"," + release.substr(1)).version == "3.3.0");
	CHECK(!AskLocalServer(ok + release + string(2000000, ' ')).answered); // too long
	CHECK(!AskLocalServer("HTTP/1.1 404 Not Found\r\nConnection: close\r\n\r\n" + release).answered);
	CHECK(!AskLocalServer("").answered);
	CHECK(!FindNewerVersion(L"not a url", "3.2.0").answered);
}

void TestCheckForUpdatesSetting()
{
	const char* file = "update-check-test.ini";
	DeleteFile(file);
	string path = string(".\\") + file;
	IniReader ini;
	ini.openConfigFile(path);
	CHECK(ini.readCheckForUpdates());
	CHECK(ini.writeCheckForUpdates(false));
	CHECK(!ini.readCheckForUpdates());
	CHECK(ini.writeCheckForUpdates(true));
	CHECK(ini.readCheckForUpdates());
	DeleteFile(file);
}

bool StartServer(IniReader& ini)
{
	g_port = FindFreePort();
	if (g_port == 0)
		return false;

	char tempDir[MAX_PATH];
	char iniPath[MAX_PATH];
	if (!GetTempPathA(MAX_PATH, tempDir) || !GetTempFileNameA(tempDir, "net", 0, iniPath))
		return false;
	{
		std::ofstream file(iniPath);
		file << "[File Info]\nPatchDate=1/1/2026\n[Port]\nPort=" << g_port << "\n[Memory Offsets]\nSpawnHeaderAddr=" << kSpawnListAddr
			 << "\nZoneAddr=" << kSpawnListAddr + 8 << "\n[SpawnInfo Offsets]\nNextOffset=" << kNextOffset
			 << "\nPrevOffset=" << kPrevOffset << "\nNameOffset=" << kNameOffset << "\nXOffset=" << kXOffset
			 << "\nSpawnIDOffset=" << kIdOffset << "\nLevelOffset=" << kLevelOffset << "\nTypeOffset=" << kTypeOffset << "\n";
	}

	WNDCLASSA windowClass{};
	windowClass.lpfnWndProc	  = TestWndProc;
	windowClass.lpszClassName = "NetworkServerTests";
	RegisterClassA(&windowClass);

	g_server->hwnd = CreateWindowA("NetworkServerTests", "", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);

	ini.openFile(iniPath);
	g_server->init(&ini);
	DeleteFileA(iniPath);

	if (g_server->hwnd == NULL || !g_server->openListenerSocket())
		return false;
	g_connection->listenerChanged();
	return true;
}

} // namespace

int main()
{
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
	{
		printf("FAIL: could not start Winsock\n");
		return 1;
	}

	std::cout.rdbuf(nullptr);

	static NetworkServer server;
	g_server = &server;
	static IniReader ini;
	static ClientConnection connection(server, g_reader, ini);
	g_connection = &connection;
	if (!StartServer(ini))
	{
		printf("FAIL: could not start the server\n");
		return 1;
	}

	TestRecordLayout();
	TestProtocolVersion();
	TestInterruptedProcessSwitch();
	TestSlowClientGetsWholeReplies();
	TestUnsentReplyIsDroppedOnNewConnection();
	TestChangePort();
	TestGameDataEvents();
	TestStartEvents();
	TestStatus();
	TestLostConnection();
	TestGameBuild(ini);
	TestStartAndReload();
	TestPortLost();
	TestChangePortAction();
	TestFinishScan();
	TestCheckRunningGame();
	TestCompareRelease();
	TestFindNewerVersion();
	TestCheckForUpdatesSetting();
	TestNoOffsets(); // last, because it clears the offsets

	printf("%d/%d checks passed\n", g_checks - g_failures, g_checks);
	return g_failures == 0 ? 0 : 1;
}
