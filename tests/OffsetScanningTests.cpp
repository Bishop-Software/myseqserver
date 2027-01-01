/*
 * Offline smoke tests for the byte-pattern-scanning core of this tool:
 * EQGameScanner::findEQPointerOffset / findEQAbsolutePointer (which
 * findEQAbsolutePointer's PE-header handling and compareData's x/?/t
 * matching all run through), plus the IniReader::readEscapeStrings
 * decoder that turns an patterns.ini "Pattern=\x01\x48..." string into the
 * raw bytes those functions are handed.
 *
 * No real eqgame.exe is needed: each test builds a small synthetic PE32+
 * file (or a plain ini file) on disk, points the real production classes
 * at it, and checks the result - this is the same pipeline used against a
 * real client, just fed a byte layout we control so the expected answer
 * is known ahead of time. See improvement-suggestions #14 (this repo's
 * private tracking doc) for why this exists: everything here is pure and
 * offline-testable, and it's the actual mechanism that lets this tool
 * work at all against a given EQ client build.
 */
#include "stdafx.h"

#include "EQGameScanner.h"
#include "IniReader.h"
#include "NetworkServer.h"
#include "OffsetCheck.h"
#include "StartupOptions.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace
{
int g_checks   = 0;
int g_failures = 0;

#define CHECK_EQ(actual, expected)                                                                   \
	do                                                                                               \
	{                                                                                                \
		++g_checks;                                                                                  \
		QWORD _a = (QWORD)(actual);                                                                  \
		QWORD _e = (QWORD)(expected);                                                                \
		if (_a != _e)                                                                                \
		{                                                                                            \
			++g_failures;                                                                            \
			std::cout << "FAIL " << __LINE__ << ": " << #actual << " == " << #expected << " (got 0x" \
					  << std::hex << _a << ", expected 0x" << _e << std::dec << ")" << std::endl;    \
		}                                                                                            \
	} while (0)

#define CHECK(cond)                                                         \
	do                                                                      \
	{                                                                       \
		++g_checks;                                                         \
		if (!(cond))                                                        \
		{                                                                   \
			++g_failures;                                                   \
			std::cout << "FAIL " << __LINE__ << ": " << #cond << std::endl; \
		}                                                                   \
	} while (0)

std::string MakeTempFilePath(const char* suffix)
{
	char tempDir[MAX_PATH];
	GetTempPathA(MAX_PATH, tempDir);
	char tempFile[MAX_PATH];
	GetTempFileNameA(tempDir, "eqt", 0, tempFile);
	return std::string(tempFile) + suffix;
}

void WriteBinaryFile(const std::string& path, const std::vector<BYTE>& bytes)
{
	std::ofstream file(path.c_str(), std::ios::out | std::ios::binary | std::ios::trunc);
	file.write((const char*)bytes.data(), (std::streamsize)bytes.size());
}

void WriteTextFile(const std::string& path, const std::string& text)
{
	std::ofstream file(path.c_str(), std::ios::out | std::ios::trunc);
	file << text;
}

// Builds a minimal-but-valid (for EQGameScanner::loadPEInfo's purposes)
// PE32+ image: DOS/PE/COFF/optional headers plus a single section, with
// `patches` copied into the buffer at the given absolute file offsets -
// this is where callers embed the synthetic byte patterns under test.
std::vector<BYTE> BuildSyntheticPE(QWORD imageBase, QWORD sectionRVA, QWORD sectionVSize, QWORD sectionFileOffset,
	QWORD sectionFileSize, const std::vector<std::pair<QWORD, std::vector<BYTE>>>& patches)
{
	std::vector<BYTE> buf((size_t)(sectionFileOffset + sectionFileSize), 0);

	buf[0]		   = 'M';
	buf[1]		   = 'Z';
	DWORD e_lfanew = 0x80;
	memcpy(&buf[0x3C], &e_lfanew, sizeof(e_lfanew));

	size_t pos	 = e_lfanew;
	buf[pos + 0] = 'P';
	buf[pos + 1] = 'E';
	buf[pos + 2] = 0;
	buf[pos + 3] = 0;
	pos += 4;

	size_t coffStart		  = pos;
	WORD numSections		  = 1;
	WORD sizeOfOptionalHeader = 32; // covers magic(2) .. ImageBase(8 @ +24), ends at +32
	memcpy(&buf[coffStart + 2], &numSections, sizeof(numSections));
	memcpy(&buf[coffStart + 16], &sizeOfOptionalHeader, sizeof(sizeOfOptionalHeader));
	pos = coffStart + 20;

	size_t optHeaderStart = pos;
	WORD magic			  = 0x20B; // PE32+
	memcpy(&buf[optHeaderStart], &magic, sizeof(magic));
	memcpy(&buf[optHeaderStart + 24], &imageBase, sizeof(imageBase));

	pos = optHeaderStart + sizeOfOptionalHeader;

	DWORD vSize = (DWORD)sectionVSize;
	DWORD vAddr = (DWORD)sectionRVA;
	DWORD rSize = (DWORD)sectionFileSize;
	DWORD rPtr	= (DWORD)sectionFileOffset;
	memcpy(&buf[pos + 8], &vSize, sizeof(vSize));
	memcpy(&buf[pos + 12], &vAddr, sizeof(vAddr));
	memcpy(&buf[pos + 16], &rSize, sizeof(rSize));
	memcpy(&buf[pos + 20], &rPtr, sizeof(rPtr));

	for (const auto& patch : patches)
	{
		std::copy(patch.second.begin(), patch.second.end(), buf.begin() + (ptrdiff_t)patch.first);
	}

	return buf;
}

const QWORD kImageBase		 = 0x140000000ULL;
const QWORD kSectionRVA		 = 0x1000;
const QWORD kSectionVSize	 = 0x2000;
const QWORD kSectionStart	 = 0x400; // matches this repo's own patterns.ini convention
const QWORD kSectionSize	 = 0x2000;
const std::size_t kBlockSize = 0x2000;

void TestFindEQPointerOffset_WildcardAndByteCapture(EQGameScanner& scanner)
{
	// x?xt: byte0 exact, byte1 wildcarded, byte2 exact, byte3 captured (typelen=1).
	std::vector<std::pair<QWORD, std::vector<BYTE>>> patches = {
		{0x420, {0xAA, 0x77, 0xBB, 0x2A}},
	};
	auto pe	  = BuildSyntheticPE(kImageBase, kSectionRVA, kSectionVSize, kSectionStart, kSectionSize, patches);
	auto path = MakeTempFilePath(".exe");
	WriteBinaryFile(path, pe);

	BYTE byteMask[] = {0xAA, 0x00, 0xBB, 0x2A};
	char charMask[] = "x?xt";
	scanner.setExe((TCHAR*)path.c_str());
	QWORD result = scanner.findEQPointerOffset(kSectionStart, kBlockSize, byteMask, charMask);
	CHECK_EQ(result, 0x2A);

	DeleteFileA(path.c_str());
}

void TestFindEQPointerOffset_DWordCapture(EQGameScanner& scanner)
{
	std::vector<std::pair<QWORD, std::vector<BYTE>>> patches = {
		{0x430, {0x11, 0x22, 0x33, 0x44, 0x78, 0x56, 0x34, 0x12, 0x99}},
	};
	auto pe	  = BuildSyntheticPE(kImageBase, kSectionRVA, kSectionVSize, kSectionStart, kSectionSize, patches);
	auto path = MakeTempFilePath(".exe");
	WriteBinaryFile(path, pe);

	BYTE byteMask[] = {0x11, 0x22, 0x33, 0x44, 0x00, 0x00, 0x00, 0x00, 0x99};
	char charMask[] = "xxxxttttx";
	scanner.setExe((TCHAR*)path.c_str());
	QWORD result = scanner.findEQPointerOffset(kSectionStart, kBlockSize, byteMask, charMask);
	CHECK_EQ(result, 0x12345678);

	DeleteFileA(path.c_str());
}

void TestFindEQPointerOffset_NoMatchReturnsZero(EQGameScanner& scanner)
{
	std::vector<std::pair<QWORD, std::vector<BYTE>>> patches; // nothing embedded
	auto pe	  = BuildSyntheticPE(kImageBase, kSectionRVA, kSectionVSize, kSectionStart, kSectionSize, patches);
	auto path = MakeTempFilePath(".exe");
	WriteBinaryFile(path, pe);

	BYTE byteMask[] = {0xDE, 0xAD, 0xBE, 0xEF};
	char charMask[] = "xxxx";
	scanner.setExe((TCHAR*)path.c_str());
	QWORD result = scanner.findEQPointerOffset(kSectionStart, kBlockSize, byteMask, charMask);
	CHECK_EQ(result, 0);

	DeleteFileA(path.c_str());
}

void TestFindEQPointerOffset_ImplausibleValueIsRejected(EQGameScanner& scanner)
{
	// The byte pattern matches, but the captured DWORD (0x30000000) is
	// >= 536870912, so findEQPointerOffset's plausibility filter should
	// discard this match; since it's the only candidate, the result is 0.
	std::vector<std::pair<QWORD, std::vector<BYTE>>> patches = {
		{0x440, {0x55, 0x66, 0x00, 0x00, 0x00, 0x30, 0x77}},
	};
	auto pe	  = BuildSyntheticPE(kImageBase, kSectionRVA, kSectionVSize, kSectionStart, kSectionSize, patches);
	auto path = MakeTempFilePath(".exe");
	WriteBinaryFile(path, pe);

	BYTE byteMask[] = {0x55, 0x66, 0x00, 0x00, 0x00, 0x00, 0x77};
	char charMask[] = "xxttttx";
	scanner.setExe((TCHAR*)path.c_str());
	QWORD result = scanner.findEQPointerOffset(kSectionStart, kBlockSize, byteMask, charMask);
	CHECK_EQ(result, 0);

	DeleteFileA(path.c_str());
}

void TestFindEQAbsolutePointer_ResolvesRipRelative(EQGameScanner& scanner)
{
	// Same shape as patterns.ini's real ZoneAddr pattern: lea reg,[rip+disp32]
	// immediately followed by another instruction. disp32=0x500 is chosen
	// so the resolved address lands inside the synthetic section.
	std::vector<std::pair<QWORD, std::vector<BYTE>>> patches = {
		{0x410, {0x01, 0x48, 0x89, 0x1D, 0x00, 0x05, 0x00, 0x00, 0x48, 0x8B, 0x01, 0xFF}},
	};
	auto pe	  = BuildSyntheticPE(kImageBase, kSectionRVA, kSectionVSize, kSectionStart, kSectionSize, patches);
	auto path = MakeTempFilePath(".exe");
	WriteBinaryFile(path, pe);

	BYTE byteMask[] = {0x01, 0x48, 0x89, 0x1D, 0x00, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x01, 0xFF};
	char charMask[] = "xxxxttttxxxx";
	scanner.setExe((TCHAR*)path.c_str());
	QWORD result = scanner.findEQAbsolutePointer(kSectionStart, kBlockSize, byteMask, charMask);
	CHECK_EQ(result, kImageBase + 0x1518);

	DeleteFileA(path.c_str());
}

void TestFindEQAbsolutePointer_RejectsResolutionOutsideMappedSection(EQGameScanner& scanner)
{
	// Structurally matches, but its disp32 (0x500000) resolves far past
	// the synthetic section's end - this must be rejected as a likely
	// coincidental byte match rather than a genuine RIP-relative reference.
	std::vector<std::pair<QWORD, std::vector<BYTE>>> patches = {
		{0x450, {0x02, 0x49, 0x8A, 0x1E, 0x00, 0x00, 0x50, 0x00, 0x49, 0x8C, 0x02, 0xFE}},
	};
	auto pe	  = BuildSyntheticPE(kImageBase, kSectionRVA, kSectionVSize, kSectionStart, kSectionSize, patches);
	auto path = MakeTempFilePath(".exe");
	WriteBinaryFile(path, pe);

	BYTE byteMask[] = {0x02, 0x49, 0x8A, 0x1E, 0x00, 0x00, 0x00, 0x00, 0x49, 0x8C, 0x02, 0xFE};
	char charMask[] = "xxxxttttxxxx";
	scanner.setExe((TCHAR*)path.c_str());
	QWORD result = scanner.findEQAbsolutePointer(kSectionStart, kBlockSize, byteMask, charMask);
	CHECK_EQ(result, 0);

	DeleteFileA(path.c_str());
}

void TestFindEQAbsolutePointer_NonPEFileReturnsZero(EQGameScanner& scanner)
{
	std::vector<BYTE> notAPE(0x100, 0);
	notAPE[0] = 'X';
	notAPE[1] = 'X'; // deliberately not "MZ"
	auto path = MakeTempFilePath(".exe");
	WriteBinaryFile(path, notAPE);

	BYTE byteMask[] = {0x01, 0x02, 0x03, 0x04};
	char charMask[] = "xxtt";
	scanner.setExe((TCHAR*)path.c_str());
	QWORD result = scanner.findEQAbsolutePointer(0, 0x100, byteMask, charMask);
	CHECK_EQ(result, 0);

	DeleteFileA(path.c_str());
}

void TestReadEscapeStrings_DecodesRealPatternShape(IniReader& ini)
{
	auto path = MakeTempFilePath(".ini");
	WriteTextFile(path,
		"[TestZoneAddr]\r\n"
		"Pattern=\\x01\\x48\\x89\\x1D\\x00\\x05\\x00\\x00\\x48\\x8B\\x01\\xFF\r\n"
		"Mask=xxxxttttxxxx\r\n");

	ini.openOffsetsFile(path);
	std::string decoded = ini.readEscapeStrings("TestZoneAddr", "Pattern");
	std::string mask	= ini.readStringEntry("TestZoneAddr", "Mask", true);

	const BYTE expected[] = {0x01, 0x48, 0x89, 0x1D, 0x00, 0x05, 0x00, 0x00, 0x48, 0x8B, 0x01, 0xFF};
	CHECK_EQ(decoded.size(), sizeof(expected));
	bool bytesMatch = decoded.size() == sizeof(expected) &&
					  memcmp(decoded.data(), expected, sizeof(expected)) == 0;
	CHECK(bytesMatch);
	CHECK(mask == "xxxxttttxxxx");

	DeleteFileA(path.c_str());
}

void TestReadEscapeStrings_MalformedEscapeIsSkippedNotFatal(IniReader& ini)
{
	// \q isn't a valid \x escape (should be silently dropped), and the
	// bare "XY" that follows isn't part of any escape sequence either -
	// decoding should just resume cleanly with the next \xNN.
	auto path = MakeTempFilePath(".ini");
	WriteTextFile(path,
		"[TestMalformed]\r\n"
		"Pattern=\\xAB\\xCd\\x9F\\qXY\\x00\r\n");

	ini.openOffsetsFile(path);
	std::string decoded = ini.readEscapeStrings("TestMalformed", "Pattern");

	const BYTE expected[] = {0xAB, 0xCD, 0x9F, 0x00};
	CHECK_EQ(decoded.size(), sizeof(expected));
	bool bytesMatch = decoded.size() == sizeof(expected) &&
					  memcmp(decoded.data(), expected, sizeof(expected)) == 0;
	CHECK(bytesMatch);

	DeleteFileA(path.c_str());
}

std::vector<BYTE> BytesOf(const char* data, std::size_t len)
{
	return std::vector<BYTE>(data, data + len);
}

void TestFindBuildString_ParsesBannerAndBuildStamp(EQGameScanner& scanner)
{
	// Same layout as the real client: crash banner, padding, __TIME__,
	// padding, __DATE__ (space-padded day), then an unrelated string.
	static const char kData[] = "junk\0Fatal error occurred in mainthread! (Release Client #630)\n\0\0\0\0\0\0"
								"12:09:09\0\0\0\0\0\0\0\0Nov  2 2026\0\0\0\0\0Client Version: %s %s\0";
	auto path				  = MakeTempFilePath(".exe");
	WriteBinaryFile(path, BytesOf(kData, sizeof(kData)));

	scanner.setExe((TCHAR*)path.c_str());
	CHECK(scanner.findBuildString() == "Release Client #630 12:09:09 Nov  2 2026");

	DeleteFileA(path.c_str());
}

void TestFindBuildString_NoStampReturnsBannerOnly(EQGameScanner& scanner)
{
	static const char kData[] = "(Release Client #12)\0\0unrelated\0";
	auto path				  = MakeTempFilePath(".exe");
	WriteBinaryFile(path, BytesOf(kData, sizeof(kData)));

	scanner.setExe((TCHAR*)path.c_str());
	CHECK(scanner.findBuildString() == "Release Client #12");

	DeleteFileA(path.c_str());
}

void TestFindBuildString_NoBannerReturnsEmpty(EQGameScanner& scanner)
{
	static const char kData[] = "Release Client #\0 12:09:09\0Nov 12 2026\0";
	auto path				  = MakeTempFilePath(".exe");
	WriteBinaryFile(path, BytesOf(kData, sizeof(kData)));

	scanner.setExe((TCHAR*)path.c_str());
	CHECK(scanner.findBuildString().empty());

	DeleteFileA(path.c_str());
}

void TestComputeClientHash_KnownSha1(EQGameScanner& scanner)
{
	auto path = MakeTempFilePath(".exe");
	WriteBinaryFile(path, BytesOf("abc", 3));

	scanner.setExe((TCHAR*)path.c_str());
	CHECK(scanner.computeClientHash() == "a9993e364706816aba3e25717850c26c9cd0d89d");

	DeleteFileA(path.c_str());
}

// Writes the two ini files and returns the port the server would use. An empty
// config means that there is no config.ini.
UINT ReadPortFrom(const std::string& config, const std::string& portSection)
{
	std::string iniPath	   = MakeTempFilePath(".ini");
	std::string configPath = MakeTempFilePath(".config.ini");
	WriteTextFile(iniPath, "[File Info]\nPatchDate=1/1/2026\n" + portSection);
	if (!config.empty())
		WriteTextFile(configPath, config);

	IniReader ini;
	ini.openFile(iniPath);
	ini.openConfigFile(configPath);
	UINT port = ini.readPort();

	DeleteFileA(iniPath.c_str());
	DeleteFileA(configPath.c_str());
	return port;
}

void TestReadPort()
{
	const std::string oldPlace = "[Port]\nport=6001\n";

	CHECK_EQ(ReadPortFrom("[Server]\nPort=6002\n", oldPlace), 6002);

	// Setups from before 3.1.0 have no port in config.ini, or no config.ini
	CHECK_EQ(ReadPortFrom("[Server]\nStartMinimized=1\n", oldPlace), 6001);
	CHECK_EQ(ReadPortFrom("", oldPlace), 6001);

	// Values that are not a port are skipped
	CHECK_EQ(ReadPortFrom("[Server]\nPort=70000\n", oldPlace), 6001);
	CHECK_EQ(ReadPortFrom("[Server]\nPort=-1\n", oldPlace), 6001);
	CHECK_EQ(ReadPortFrom("[Server]\nPort=abc\n", oldPlace), 6001);
	CHECK_EQ(ReadPortFrom("", "[Port]\nport=70000\n"), 5555);

	CHECK_EQ(ReadPortFrom("", ""), 5555);
}

void TestWritePort()
{
	const std::string configPath = MakeTempFilePath(".config.ini");
	IniReader ini;
	ini.openConfigFile(configPath);

	// Creates the file
	CHECK(ini.writePort(6003));
	CHECK_EQ(ini.readPort(), 6003);

	// Keeps the other settings and the comments
	WriteTextFile(configPath, "; note\n[Server]\nStartMinimized=1\n;Port=5555\n");
	CHECK(ini.writePort(6004));
	CHECK(ini.writePort(6005));
	CHECK_EQ(ini.readPort(), 6005);
	IniReader reopened;
	reopened.openConfigFile(configPath);
	CHECK(reopened.GetStartMinimized());
	{
		std::ifstream file(configPath);
		std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		CHECK(text.find("; note") != std::string::npos);
		CHECK(text.find(";Port=5555") != std::string::npos);
		CHECK(text.find("6004") == std::string::npos);
	}
	DeleteFileA(configPath.c_str());

	ini.openConfigFile("C:\\no-such-folder\\config.ini");
	CHECK(!ini.writePort(6006));
}

// #95
void TestTheme()
{
	const std::string configPath = MakeTempFilePath(".config.ini");
	WriteTextFile(configPath, "[Server]\nPort=6004\n");
	IniReader ini;
	ini.openConfigFile(configPath);
	CHECK(ini.readTheme() == ColorTheme::Light);

	for (ColorTheme theme : {ColorTheme::Dark, ColorTheme::Windows, ColorTheme::Light})
	{
		CHECK(ini.writeTheme(theme));
		CHECK(ini.readTheme() == theme);
	}
	CHECK_EQ(ini.readPort(), 6004);

	WriteTextFile(configPath, "[Server]\nTheme=dark\n");
	ini.openConfigFile(configPath);
	CHECK(ini.readTheme() == ColorTheme::Dark);
	WriteTextFile(configPath, "[Server]\nTheme=Purple\n");
	ini.openConfigFile(configPath);
	CHECK(ini.readTheme() == ColorTheme::Light);
	DeleteFileA(configPath.c_str());

	ini.openConfigFile("C:\\no-such-folder\\config.ini");
	CHECK(!ini.writeTheme(ColorTheme::Dark));
}

void TestPrepareConfigFile()
{
	const std::string folder	= MakeTempFilePath(".settings");
	const std::string oldConfig = MakeTempFilePath(".config.ini");
	const std::string newConfig = folder + "\\server-config.ini";

	// Nothing to copy: the path is there, but the file is only created on the first save
	CHECK(prepareConfigFile(folder, oldConfig) == newConfig);
	CHECK(GetFileAttributesA(newConfig.c_str()) == INVALID_FILE_ATTRIBUTES);

	// Copies the old settings once, and does not touch the old file or the client's
	WriteTextFile(folder + "\\config.ini", "[SpawnList]\n");
	WriteTextFile(oldConfig, "[Server]\nPort=6007\n");
	CHECK(prepareConfigFile(folder, oldConfig) == newConfig);
	IniReader ini;
	ini.openConfigFile(newConfig);
	CHECK_EQ(ini.readPort(), 6007);

	CHECK(ini.writePort(6008));
	CHECK(prepareConfigFile(folder, oldConfig) == newConfig);
	CHECK_EQ(ini.readPort(), 6008);
	ini.openConfigFile(oldConfig);
	CHECK_EQ(ini.readPort(), 6007);
	ini.openConfigFile(folder + "\\config.ini");
	CHECK_EQ(ini.readPort(), 5555);

	CHECK(prepareConfigFile("C:\\no-such-folder\\MySEQ", oldConfig) == oldConfig);

	DeleteFileA((folder + "\\config.ini").c_str());
	DeleteFileA(newConfig.c_str());
	DeleteFileA(oldConfig.c_str());
	RemoveDirectoryA(folder.c_str());
}

// #81: patterns.ini was called offsets.ini up to 3.1.0
void TestFindPatternsFile()
{
	const std::string folder   = MakeTempFilePath(".patterns");
	const std::string patterns = folder + "\\patterns.ini";
	const std::string oldName  = folder + "\\offsets.ini";
	CHECK(CreateDirectoryA(folder.c_str(), NULL) != 0);

	CHECK(findPatternsFile(folder) == patterns);
	WriteTextFile(oldName, "[ZoneAddr]\n");
	CHECK(findPatternsFile(folder) == oldName);
	WriteTextFile(patterns, "[ZoneAddr]\n");
	CHECK(findPatternsFile(folder) == patterns);

	DeleteFileA(oldName.c_str());
	CHECK(findPatternsFile(folder) == patterns);
	DeleteFileA(patterns.c_str());
	RemoveDirectoryA(folder.c_str());
}

void TestStartupOptions()
{
	typedef StartupOptions::Mode Mode;

	const std::string root = MakeTempFilePath(".startup");
	StartupFolders folders;
	folders.exe		= root + "\\exe";
	folders.current = root + "\\current";
	folders.appData = root + "\\appdata";
	for (const std::string& folder : {root, folders.exe, folders.current, folders.appData})
		CHECK(CreateDirectoryA(folder.c_str(), NULL) != 0);

	const std::string settings	  = folders.appData + "\\MySEQ\\server-config.ini";
	const std::string oldSettings = folders.exe + "\\config.ini";
	WriteTextFile(oldSettings, "[Server]\nPort=6009\n");

	// As a service, or with another file, the settings in AppData are not used or created
	StartupOptions options = readStartupOptions({"-k", "D:\\Some Folder\\server-config.ini"}, folders);
	CHECK(options.mode == Mode::Service);
	CHECK(options.offsetsFile == folders.exe + "\\myseqserver.ini");
	CHECK(options.configFile == "D:\\Some Folder\\server-config.ini");
	CHECK(options.patternsFile == folders.exe + "\\patterns.ini");

	// Installed by 3.0.3 or older
	options = readStartupOptions({"-k"}, folders);
	CHECK(options.mode == Mode::Service);
	CHECK(options.configFile == oldSettings);

	options = readStartupOptions({"-f", "other.ini"}, folders);
	CHECK(options.mode == Mode::Server);
	CHECK(options.offsetsFile == folders.current + "\\other.ini");
	CHECK(options.configFile == folders.current + "\\config.ini");
	CHECK(options.patternsFile == folders.current + "\\patterns.ini");

	options = readStartupOptions({"-f", "D:\\Offsets\\other.ini"}, folders);
	CHECK(options.offsetsFile == "D:\\Offsets\\other.ini");
	CHECK(options.configFile == folders.current + "\\config.ini");
	CHECK(options.patternsFile == folders.current + "\\patterns.ini");
	CHECK(GetFileAttributesA(settings.c_str()) == INVALID_FILE_ATTRIBUTES);

	// The old settings are copied to AppData
	options = readStartupOptions({}, folders);
	CHECK(options.mode == Mode::Server);
	CHECK(options.offsetsFile == folders.exe + "\\myseqserver.ini");
	CHECK(options.configFile == settings);
	CHECK(options.patternsFile == folders.exe + "\\patterns.ini");
	IniReader ini;
	ini.openConfigFile(settings);
	CHECK_EQ(ini.readPort(), 6009);

	// -f without a file is a normal start
	options = readStartupOptions({"-f"}, folders);
	CHECK(options.mode == Mode::Server);
	CHECK(options.offsetsFile == folders.exe + "\\myseqserver.ini");
	CHECK(options.configFile == settings);

	// The service gets the settings of the user who installs it
	options = readStartupOptions({"-i"}, folders);
	CHECK(options.mode == Mode::InstallService);
	CHECK(options.configFile == settings);

	CHECK(readStartupOptions({"-d"}, folders).mode == Mode::RemoveService);
	CHECK(readStartupOptions({"console"}, folders).mode == Mode::Unknown);
	CHECK(readStartupOptions({""}, folders).mode == Mode::Unknown);

	folders.appData = "";
	CHECK(readStartupOptions({}, folders).configFile == oldSettings);

	DeleteFileA(settings.c_str());
	DeleteFileA(oldSettings.c_str());
	for (const std::string& folder : {root + "\\appdata\\MySEQ", root + "\\appdata", folders.current, folders.exe, root})
		CHECK(RemoveDirectoryA(folder.c_str()) != 0);
}

void TestFindEqGame()
{
	const std::string programFiles = MakeTempFilePath(".programs");
	const std::string current	   = MakeTempFilePath(".current");

	std::vector<std::string> created = {programFiles, current};
	std::vector<std::string> games	 = {current}; // the ones to look in, last one first
	for (const char* path : {"\\everquest", "\\soe\\everquest", "\\sony\\everquest", "\\Sony Online Entertainment\\Installed Games\\EverQuest"})
	{
		const std::string subPath = path;
		for (size_t end = subPath.find('\\', 1); end != std::string::npos; end = subPath.find('\\', end + 1))
			created.push_back(programFiles + subPath.substr(0, end));
		created.push_back(programFiles + subPath);
		games.push_back(programFiles + subPath);
	}
	for (const std::string& folder : created)
		CHECK(CreateDirectoryA(folder.c_str(), NULL) != 0);

	// The folders exist, but the game is not in them
	CHECK(findEqGame(programFiles, current).empty());

	for (const std::string& folder : games)
	{
		WriteTextFile(folder + "\\eqgame.exe", "");
		CHECK(findEqGame(programFiles, current) == folder + "\\eqgame.exe");
	}

	for (const std::string& folder : games)
		DeleteFileA((folder + "\\eqgame.exe").c_str());
	for (size_t i = created.size(); i-- > 0;)
		CHECK(RemoveDirectoryA(created[i].c_str()) != 0);
}

const char* const kPrimaryNames[] = {"ZoneAddr", "SpawnHeaderAddr", "CharInfo", "TargetAddr", "ItemsAddr", "WorldAddr"};
const char* const kSpawnNames[]	  = {"Next", "Prev", "Lastname", "X", "Y", "Z", "Speed", "Heading", "Name", "Type", "SpawnID", "OwnerID", "Hide", "Level", "Class", "Race", "Primary", "Offhand"};

// The little-endian value of the bytes that the mask marks with 't'
QWORD CapturedValue(const std::string& pattern, const std::string& mask)
{
	QWORD value = 0;
	int shift	= 0;
	for (size_t i = 0; i < mask.size() && i < pattern.size(); i++)
	{
		if (mask[i] == 't')
		{
			value |= (QWORD)(BYTE)pattern[i] << shift;
			shift += 8;
		}
	}
	return value;
}

// #74: both scans create a complete myseqserver.ini from nothing. The game file
// here holds the example bytes of every pattern in the real patterns.ini.
void TestScansCreateIniFile(EQGameScanner& scanner)
{
	const std::string iniPath = MakeTempFilePath(".ini");
	const std::string exePath = MakeTempFilePath(".exe");

	IniReader ini;
	ini.openFile(iniPath);
	ini.openOffsetsFile(RESOURCES_DIR "/patterns.ini");
	CHECK(ini.GetPatchDate().empty());

	static NetworkServer server;
	server.init(&ini);
	CHECK(!server.hasOffsets());

	std::vector<std::pair<QWORD, std::vector<BYTE>>> patches;
	auto addPattern = [&](const std::string& section)
	{
		std::string pattern = ini.readEscapeStrings(section, "Pattern");
		CHECK(!pattern.empty());
		patches.push_back({kSectionStart + 0x40 + patches.size() * 0x80, BytesOf(pattern.data(), pattern.size())});
	};
	for (const char* name : kPrimaryNames)
		addPattern(name);
	for (const char* name : kSpawnNames)
		addPattern("SpawnInfo" + std::string(name) + "Offset");

	// The section is large in memory, so that the primary offsets point into it
	WriteBinaryFile(exePath, BuildSyntheticPE(kImageBase, kSectionRVA, 0x4000000, kSectionStart, kSectionSize, patches));
	scanner.setExe((TCHAR*)exePath.c_str());

	// One scan is not enough
	using State = ScannedOffset::State;

	// Without write_out, the ini file stays as it is
	CHECK_EQ(scanner.ScanExecutable(&ini, &server).count(State::Differs), 6);
	CHECK(ini.readStringEntry("Memory Offsets", "ZoneAddr").empty());

	ScanResult primary = scanner.ScanExecutable(&ini, &server, true);
	CHECK(primary.fileFound);
	CHECK_EQ(primary.count(State::Written), 6);
	CHECK(primary.clientHash == scanner.computeClientHash());
	CHECK(primary.text().find("[File Info]\r\nPatchDate=" + primary.patchDate + "\r\nClientHash=" + primary.clientHash + "\r\nBuildString=\r\n\r\n[Memory Offsets]\r\nZoneAddr=0x") == 0);
	ini.openFile(iniPath);
	server.init(&ini);
	CHECK(!ini.GetPatchDate().empty());
	CHECK(!server.hasOffsets());

	ScanResult secondary = scanner.ScanSecondary(&ini, true);
	CHECK_EQ(secondary.count(State::Written), 18);
	CHECK(secondary.text().find(secondary.fileName + " Modified=" + secondary.patchDate + "\r\n\r\n[SpawnInfo Offsets]\r\nSpawnInfoNextOffset=0x8 # Written to ini file\r\n") == 0);
	ini.openFile(iniPath);
	server.init(&ini);
	CHECK(server.hasOffsets());

	// The second time there is nothing to change, apart from how a value is written
	std::string zoneAddr = ini.readStringEntry("Memory Offsets", "ZoneAddr");
	std::string upper	 = zoneAddr;
	std::transform(upper.begin() + 2, upper.end(), upper.begin() + 2, [](unsigned char c)
		{ return (char)toupper(c); });
	ini.writeStringEntry("Memory Offsets", "ZoneAddr", upper);
	CHECK_EQ(scanner.ScanExecutable(&ini, &server, true).count(State::Match), 6);
	CHECK(ini.readStringEntry("Memory Offsets", "ZoneAddr") == zoneAddr);
	CHECK_EQ(scanner.ScanSecondary(&ini, true).count(State::Match), 18);
	CHECK(ini.offsetsMatchBuild(scanner.computeClientHash()));

	for (const char* name : kPrimaryNames)
		CHECK(ini.readIntegerEntry("Memory Offsets", name) > kImageBase);
	for (const char* name : kSpawnNames)
	{
		std::string section = "SpawnInfo" + std::string(name) + "Offset";
		CHECK_EQ(ini.readIntegerEntry("SpawnInfo Offsets", std::string(name) + "Offset"),
			CapturedValue(ini.readEscapeStrings(section, "Pattern"), ini.readStringEntry(section, "Mask", true)));
	}

	DeleteFileA(iniPath.c_str());
	DeleteFileA(exePath.c_str());
}

// #76: after a patch, the offsets only match the game again once both scans are done
void TestScansAfterPatch(EQGameScanner& scanner)
{
	const std::string iniPath = MakeTempFilePath(".ini");
	const std::string exePath = MakeTempFilePath(".exe");
	WriteBinaryFile(exePath, BuildSyntheticPE(kImageBase, kSectionRVA, kSectionVSize, kSectionStart, kSectionSize, {}));
	scanner.setExe((TCHAR*)exePath.c_str());
	const std::string newHash = scanner.computeClientHash();
	const std::string oldHash = "7efd594b1a02a596f31e5d598690b384dd3e3ddd";

	static NetworkServer server;
	IniReader ini;
	ini.openOffsetsFile(RESOURCES_DIR "/patterns.ini");

	// Without a hash there is nothing to compare
	WriteTextFile(iniPath, "[File Info]\nPatchDate=1/1/2026\n");
	ini.openFile(iniPath);
	CHECK(ini.offsetsMatchBuild(newHash));

	// An ini file from before 3.1.0
	WriteTextFile(iniPath, "[File Info]\nPatchDate=1/1/2026\nClientHash=" + oldHash + "\n");
	ini.openFile(iniPath);
	server.init(&ini);
	CHECK(ini.offsetsMatchBuild(oldHash));
	CHECK(ini.offsetsMatchBuild("7EFD594B1A02A596F31E5D598690B384DD3E3DDD"));
	CHECK(ini.offsetsMatchBuild(""));
	CHECK(!ini.offsetsMatchBuild(newHash));

	// Nothing is found in this file, but the scans still count. Run the first one
	// twice, to check that it does not take over the hash of the second one.
	for (int i = 0; i < 2; i++)
	{
		CHECK_EQ(scanner.ScanExecutable(&ini, &server, true).count(ScannedOffset::State::NotFound), 6);
		ini.openFile(iniPath);
		CHECK(ini.clientHash == newHash);
		CHECK(ini.spawnInfoHash == oldHash);
		CHECK(!ini.offsetsMatchBuild(newHash));
	}

	ScanResult notFound = scanner.ScanSecondary(&ini, true);
	CHECK_EQ(notFound.count(ScannedOffset::State::NotFound), 18);
	CHECK(notFound.text().find("SpawnInfoNextOffset=0x0 #Not Found\r\n") != std::string::npos);
	ini.openFile(iniPath);
	CHECK(ini.offsetsMatchBuild(newHash));
	CHECK(!ini.offsetsMatchBuild(oldHash));

	DeleteFileA(iniPath.c_str());
	DeleteFileA(exePath.c_str());
}

// #91: these offsets have been the same distance apart in every known build
void TestOffsetDistances()
{
	const std::string iniPath = MakeTempFilePath(".ini");
	IniReader ini;
	auto check = [&](const std::string& offsets)
	{
		WriteTextFile(iniPath, "[File Info]\nPatchDate=1/1/2026\n[SpawnInfo Offsets]\n" + offsets);
		ini.openFile(iniPath);
		return CheckOffsetDistances(&ini);
	};

	OffsetCheck good = check("RaceOffset=0xfe4\nClassOffset=0xfec\nPrimaryOffset=0x10f4\nOffhandOffset=0x1108\n");
	CHECK_EQ(good.problems, 0);
	CHECK(good.text.empty());

	OffsetCheck wrongOffhand = check("RaceOffset=0xfe4\nClassOffset=0xfec\nPrimaryOffset=0x10f4\nOffhandOffset=0x1110\n");
	CHECK_EQ(wrongOffhand.problems, 1);
	CHECK(wrongOffhand.text.find("OffhandOffset is 0x1110, but PrimaryOffset + 0x14 is 0x1108.") != std::string::npos);

	// An offset in the middle is wrong in both directions
	CHECK_EQ(check("RaceOffset=0xfe4\nClassOffset=0xff0\nPrimaryOffset=0x10f4\nOffhandOffset=0x1108\n").problems, 2);

	// Offsets that were never found are reported by the scan itself
	CHECK_EQ(check("").problems, 0);

	DeleteFileA(iniPath.c_str());
}

// A game with a list of three spawns. The character is the second one.
class FakeGame : public MemReaderInterface
{
public:
	static const QWORD kSelfOffset = 0x140001000;
	static const QWORD kListOffset = 0x140002000;
	static const QWORD kFirstSpawn = 0x5000;
	static const QWORD kSpawnSize  = 0x100;

	std::vector<char> memory = std::vector<char>(3 * kSpawnSize);
	std::string zone		 = "qeynos";
	bool inZone				 = true;

	template <typename T>
	void set(int spawn, size_t offset, T value)
	{
		memcpy(&memory[spawn * kSpawnSize + offset], &value, sizeof(value));
	}

	FakeGame()
	{
		for (int i = 0; i < 3; i++)
		{
			set<QWORD>(i, 0x08, i < 2 ? kFirstSpawn + (i + 1) * kSpawnSize : 0);
			set<QWORD>(i, 0x10, i > 0 ? kFirstSpawn + (i - 1) * kSpawnSize : 0);
		}
		memcpy(&memory[kSpawnSize + 0x20], "Tester", 7);
		set<float>(1, 0x60, 10.5f);	 // X
		set<float>(1, 0x64, -20.0f); // Y
		set<float>(1, 0x68, 3.0f);	 // Z
		set<float>(1, 0x6c, 128.0f); // heading
		set<UINT>(1, 0x70, 128);	 // race
		set<BYTE>(1, 0x74, 5);		 // class
		set<BYTE>(1, 0x75, 60);		 // level
	}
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
		return inZone && (offset == kSelfOffset || offset == kListOffset) ? kFirstSpawn + kSpawnSize : 0;
	}
	string extractString(QWORD) override
	{
		return "";
	}
	string extractString2(QWORD) override
	{
		return zone;
	}
	bool extractToBuffer(QWORD offset, char* buffer, UINT size) override
	{
		if (offset < kFirstSpawn || offset + size > kFirstSpawn + memory.size() + 0x100)
			return false;
		memset(buffer, 0, size);
		size_t start = (size_t)(offset - kFirstSpawn);
		memcpy(buffer, &memory[start], min((size_t)size, memory.size() - start));
		return true;
	}
	DWORD getCurrentPID() override
	{
		return 42;
	}
	QWORD getCurrentBaseAddress() override
	{
		return kEQImageBase;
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

void TestLiveValues()
{
	const std::string iniPath = MakeTempFilePath(".ini");
	WriteTextFile(iniPath, "[File Info]\nPatchDate=1/1/2026\n[Memory Offsets]\nCharInfo=0x140001000\nSpawnHeaderAddr=0x140002000\nZoneAddr=0x140003000\n"
						   "[SpawnInfo Offsets]\nNextOffset=0x8\nPrevOffset=0x10\nNameOffset=0x20\nXOffset=0x60\nYOffset=0x64\nZOffset=0x68\n"
						   "HeadingOffset=0x6c\nRaceOffset=0x70\nClassOffset=0x74\nLevelOffset=0x75\n");
	IniReader ini;
	ini.openFile(iniPath);
	auto contains = [](const OffsetCheck& check, const char* text)
	{ return check.text.find(text) != std::string::npos; };

	FakeGame game;
	OffsetCheck good = CheckLiveValues(&game, &ini);
	CHECK(good.hasCharacter);
	CHECK_EQ(good.problems, 0);
	CHECK(good.text == "Name: Tester\r\nLevel: 60\r\nRace: Iksar\r\nClass: Shadow Knight\r\nZone: qeynos\r\n"
					   "Position (Y, X, Z, as in /loc): -20.00, 10.50, 3.00\r\nHeading: 128.0 (0 to 512)\r\nSpawns: 3\r\n");

	// An illusion is not a mistake
	game.set<UINT>(1, 0x70, 75);
	CHECK_EQ(CheckLiveValues(&game, &ini).problems, 0);

	FakeGame bad;
	bad.zone = "";
	bad.set<BYTE>(1, 0x20, 0x01);
	bad.set<UINT>(1, 0x60, 0x7fc00000); // not a number
	bad.set<float>(1, 0x6c, -1.0f);
	bad.set<UINT>(1, 0x70, 0);
	bad.set<BYTE>(1, 0x74, 0);
	bad.set<BYTE>(1, 0x75, 0);
	bad.set<QWORD>(2, 0x08, FakeGame::kFirstSpawn); // the list goes round in circles
	OffsetCheck wrong = CheckLiveValues(&bad, &ini);
	CHECK_EQ(wrong.problems, 8);
	CHECK(contains(wrong, "Name: ?ester  <-- can't be right"));
	CHECK(contains(wrong, "Level: 0  <-- can't be right"));
	CHECK(contains(wrong, "Zone: (empty)  <-- can't be right"));
	CHECK(contains(wrong, "Spawns: the list does not end  <-- can't be right"));

	FakeGame loginScreen;
	loginScreen.inZone	= false;
	OffsetCheck nothing = CheckLiveValues(&loginScreen, &ini);
	CHECK(!nothing.hasCharacter);
	CHECK_EQ(nothing.problems, 0);
	CHECK(contains(nothing, "No character found"));

	DeleteFileA(iniPath.c_str());
}

// The scans don't cover the world and ground item offsets, so these have defaults
void TestDefaultOffsets()
{
	const std::string iniPath = MakeTempFilePath(".ini");
	IniReader noIni;
	noIni.openFile(iniPath);

	World world;
	world.init(&noIni);
	CHECK_EQ(world.offsets[World::OT_hour], 8);
	CHECK_EQ(world.offsets[World::OT_minute], 9);
	CHECK_EQ(world.offsets[World::OT_day], 10);
	CHECK_EQ(world.offsets[World::OT_month], 11);
	CHECK_EQ(world.offsets[World::OT_year], 12);

	Item item;
	item.init(&noIni);
	CHECK_EQ(item.offsets[Item::OT_prev], 0);
	CHECK_EQ(item.offsets[Item::OT_next], 0x8);
	CHECK_EQ(item.offsets[Item::OT_id], 0x10);
	CHECK_EQ(item.offsets[Item::OT_dropid], 0x18);
	CHECK_EQ(item.offsets[Item::OT_name], 0x38);
	CHECK_EQ(item.offsets[Item::OT_x], 0x8c);
	CHECK_EQ(item.offsets[Item::OT_y], 0x90);
	CHECK_EQ(item.offsets[Item::OT_z], 0x94);

	// Values in the file go first, also if they are 0
	WriteTextFile(iniPath, "[WorldInfo Offsets]\nWorldHourOffset=0x20\n[GroundItem Offsets]\nNextOffset=0\n");
	world.init(&noIni);
	item.init(&noIni);
	CHECK_EQ(world.offsets[World::OT_hour], 0x20);
	CHECK_EQ(world.offsets[World::OT_minute], 9);
	CHECK_EQ(item.offsets[Item::OT_next], 0);

	DeleteFileA(iniPath.c_str());
}

void TestComputeClientHash_MissingFileReturnsEmpty(EQGameScanner& scanner)
{
	scanner.setExe((TCHAR*)MakeTempFilePath(".missing").c_str());
	CHECK(scanner.computeClientHash().empty());

	IniReader ini;
	ScanResult result = scanner.ScanSecondary(&ini, true);
	CHECK(!result.fileFound);
	CHECK(result.text().find("Error: Could not locate") == 0);
}

} // namespace

int main()
{
	EQGameScanner scanner;
	IniReader ini;

	TestFindEQPointerOffset_WildcardAndByteCapture(scanner);
	TestFindEQPointerOffset_DWordCapture(scanner);
	TestFindEQPointerOffset_NoMatchReturnsZero(scanner);
	TestFindEQPointerOffset_ImplausibleValueIsRejected(scanner);
	TestFindEQAbsolutePointer_ResolvesRipRelative(scanner);
	TestFindEQAbsolutePointer_RejectsResolutionOutsideMappedSection(scanner);
	TestFindEQAbsolutePointer_NonPEFileReturnsZero(scanner);
	TestReadEscapeStrings_DecodesRealPatternShape(ini);
	TestReadEscapeStrings_MalformedEscapeIsSkippedNotFatal(ini);
	TestFindBuildString_ParsesBannerAndBuildStamp(scanner);
	TestFindBuildString_NoStampReturnsBannerOnly(scanner);
	TestFindBuildString_NoBannerReturnsEmpty(scanner);
	TestComputeClientHash_KnownSha1(scanner);
	TestComputeClientHash_MissingFileReturnsEmpty(scanner);
	TestReadPort();
	TestWritePort();
	TestTheme();
	TestPrepareConfigFile();
	TestFindPatternsFile();
	TestStartupOptions();
	TestFindEqGame();
	TestScansCreateIniFile(scanner);
	TestScansAfterPatch(scanner);
	TestOffsetDistances();
	TestLiveValues();
	TestDefaultOffsets();

	std::cout << (g_checks - g_failures) << "/" << g_checks << " checks passed" << std::endl;
	return g_failures == 0 ? 0 : 1;
}
