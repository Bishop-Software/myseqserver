/*
 * Offline tests for the debug console. They type commands into the real
 * Debugger, with a fake memory reader in place of eqgame.exe, and check what
 * it prints.
 */
#include "stdafx.h"

#include "Debugger.h"

#include <cstdio>
#include <iostream>
#include <map>
#include <sstream>
#include <string>

namespace
{
int g_checks   = 0;
int g_failures = 0;

// printf rather than cout: Run() redirects cout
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

const QWORD kSelfAddr = 0x140ecc0c8; // needs more than 32 bits
const QWORD kSpawn	  = 0x10000;

// One spawn, at the address that kSelfAddr points to
class FakeMemReader : public MemReaderInterface
{
public:
	std::map<QWORD, float> floats;
	int floatReads	= 0;
	UINT bufferSize = 0; // of the last extractToBuffer

	bool isValid() override
	{
		return true;
	}
	bool openFirstProcess(const string&, bool) override
	{
		return true;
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
		return offset == kSelfAddr ? kSpawn : 0;
	}
	string extractString(QWORD) override
	{
		return "";
	}
	string extractString2(QWORD) override
	{
		return "";
	}
	bool extractToBuffer(QWORD, char* buffer, UINT size) override
	{
		bufferSize = size;
		memset(buffer, 0, size);
		return true;
	}
	DWORD getCurrentPID() override
	{
		return 42;
	}
	QWORD getCurrentBaseAddress() override
	{
		return 0;
	}
	HANDLE getCurrentHandle() override
	{
		return NULL;
	}
	float extractFloat(QWORD offset) override
	{
		floatReads++;
		auto found = floats.find(offset);
		return found == floats.end() ? -5000.0f : found->second;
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

// Runs the commands, one per line, in a new debug console without offsets. Returns the output.
std::string Run(const std::string& commands, FakeMemReader& reader)
{
	std::istringstream input(commands);
	std::ostringstream output;
	std::streambuf* oldIn  = std::cin.rdbuf(input.rdbuf());
	std::streambuf* oldOut = std::cout.rdbuf(output.rdbuf());

	IniReader noIni;
	noIni.openFile("C:\\no-such-folder\\myseqserver.ini");
	Debugger debugger;
	debugger.enterDebugLoop(&reader, &noIni);

	std::cin.rdbuf(oldIn);
	std::cout.rdbuf(oldOut);
	std::cin.clear();
	return output.str();
}

std::string Run(const std::string& commands)
{
	FakeMemReader reader;
	return Run(commands, reader);
}

bool Contains(const std::string& text, const char* part)
{
	return text.find(part) != std::string::npos;
}

void TestSetPrimaryOffset()
{
	CHECK(Contains(Run("spo pSelf 0x140ecc0c8\nd\n"), "pSelf = 0x140ecc0c8\n"));
	CHECK(Contains(Run("spo pself 140ecc0c8\nd\n"), "pSelf = 0x140ecc0c8\n"));
	CHECK(Contains(Run("spo 2 0x140ecc0c8\nd\n"), "pSelf = 0x140ecc0c8\n"));

	for (const char* bad : {"spo\n", "spo pSelf\n", "spo pSelf xyz\n", "spo pSelf 0x12zz\n", "spo pSelf -1\n", "spo pSelf 0x11112222333344445\n"})
		CHECK(Contains(Run(bad), "Proper usage - spo"));
	for (const char* bad : {"spo pNothing 0x10\n", "spo 6 0x10\n", "spo -1 0x10\n"})
		CHECK(Contains(Run(bad), "there is no primary offset"));
}

void TestSetSecondaryOffset()
{
	CHECK(Contains(Run("sso Level 0x250\n"), "(Level) was set to 0x250\n"));
	CHECK(Contains(Run("sso first name b4\n"), "(First Name) was set to 0xb4\n"));

	for (const char* bad : {"sso\n", "sso Level\n", "sso Level xyz\n"})
		CHECK(Contains(Run(bad), "Proper usage - sso"));
	for (const char* bad : {"sso Nothing 0x10\n", "sso 99 0x10\n", "sso -1 0x10\n"})
		CHECK(Contains(Run(bad), "there is no secondary offset"));
	CHECK(Contains(Run("sso Level 0x140ecc0c8\n"), "can't be larger than 0xffff"));

	// The spawn buffer has to grow with the offset
	FakeMemReader reader;
	Run("spo pSelf 0x140ecc0c8\nsso Level 0x5000\nps\n", reader);
	CHECK(reader.bufferSize > 0x5000);
}

void AddPosition(FakeMemReader& reader, QWORD address)
{
	reader.floats[address]	   = 100.0f;
	reader.floats[address + 4] = 200.0f;
	reader.floats[address + 8] = 300.0f;
}

void TestScanForFloat()
{
	FakeMemReader reader;
	AddPosition(reader, kSpawn + 0x60);
	AddPosition(reader, kSpawn + 0x1000); // just outside the 4 KB

	for (const char* command : {"spo pSelf 0x140ecc0c8\nsfs 100,200,300\n", "spo pTarget 0x140ecc0c8\nsft 100,200,300\n", "sfa 100,200,300,0x10000\n", "sfa 100, 200, 300, 10000\n"})
	{
		reader.floatReads  = 0;
		std::string output = Run(command, reader);
		CHECK(Contains(output, "X,Y,Z match found at offset 0x60,"));
		CHECK(!Contains(output, "offset 0x1000"));
		CHECK(reader.floatReads == 3 * 0x1000 / 4);
	}

	CHECK(Contains(Run("spo pSelf 0x140ecc0c8\nsfs 100\n", reader), "X match found at offset 0x60\n"));
	CHECK(Contains(Run("spo pSelf 0x140ecc0c8\nsfs 100,200\n", reader), "X,Y match found at offset 0x60,"));

	for (const char* bad : {"sfa\n", "sfa 100,200\n", "sfa 100,200,300\n", "sfa 100,200,300,xyz\n", "sfa 1,x,3,0x10000\n", "sfa 1,2,3,0x10000,5\n"})
		CHECK(Contains(Run(bad), "Proper usage - sfa"));
	CHECK(Contains(Run("sft\n"), "Proper usage - sft"));
	CHECK(Contains(Run("sfs 1,2,3,4\n"), "Proper usage - sfs"));
	CHECK(Contains(Run("sft 1,2,3\n"), "there is no spawn to scan"));
}
} // namespace

int main()
{
	TestSetPrimaryOffset();
	TestSetSecondaryOffset();
	TestScanForFloat();

	printf("%d/%d checks passed\n", g_checks - g_failures, g_checks);
	return g_failures == 0 ? 0 : 1;
}
