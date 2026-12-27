/*
 * Smart EQ Offset Finder - GPL Edition
 * Copyright 2007-2009, Carpathian <Carpathian01@gmail.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */
#include "stdafx.h"
#include <algorithm>
#include <fstream>
#include <bcrypt.h>
#include "EQGameScanner.h"
#include "minwindef.h"

/*
 * Offset Value Storage
 *
 * Holds the resolved CharInfo pointer for the duration of a ScanSecondary
 * pass, used as a confidence signal only (see ScanSecondary) - the
 * SpawnInfo* patterns themselves are already fully concrete byte
 * signatures and don't need it as an input.
 */
namespace EQPrimaryOffsets
{
QWORD CharInfo = 0x0;
}; // namespace EQPrimaryOffsets

namespace
{
// The six [Memory Offsets] entries: absolute pointers resolved via
// findEQAbsolutePointer (RIP-relative disp32 resolution) and compared
// against/written back to their matching NetworkServer offset slot.
struct PrimaryOffsetEntry
{
	const char* iniSection;
	NetworkServer::offset_types offsetType;
};

const PrimaryOffsetEntry kPrimaryOffsets[] = {
	{"ZoneAddr", NetworkServer::OT_zonename},
	{"SpawnHeaderAddr", NetworkServer::OT_spawnlist},
	{"CharInfo", NetworkServer::OT_self},
	{"ItemsAddr", NetworkServer::OT_ground},
	{"TargetAddr", NetworkServer::OT_target},
	{"WorldAddr", NetworkServer::OT_world},
};

// The SpawnInfo struct-member offsets: plain immediate displacements
// resolved via findEQPointerOffset and compared against/written back to
// the matching [SpawnInfo Offsets] ini entry.
struct SpawnInfoOffsetEntry
{
	const char* iniSection;
	const char* displayName;
};

const SpawnInfoOffsetEntry kSpawnInfoOffsets[] = {
	{"SpawnInfoNextOffset", "NextOffset"},
	{"SpawnInfoPrevOffset", "PrevOffset"},
	{"SpawnInfoLastnameOffset", "LastnameOffset"},
	{"SpawnInfoXOffset", "XOffset"},
	{"SpawnInfoYOffset", "YOffset"},
	{"SpawnInfoZOffset", "ZOffset"},
	{"SpawnInfoSpeedOffset", "SpeedOffset"},
	{"SpawnInfoHeadingOffset", "HeadingOffset"},
	{"SpawnInfoNameOffset", "NameOffset"},
	{"SpawnInfoTypeOffset", "TypeOffset"},
	{"SpawnInfoSpawnIDOffset", "SpawnIDOffset"},
	{"SpawnInfoOwnerIDOffset", "OwnerIDOffset"},
	{"SpawnInfoHideOffset", "HideOffset"},
	{"SpawnInfoLevelOffset", "LevelOffset"},
	{"SpawnInfoRaceOffset", "RaceOffset"},
	{"SpawnInfoClassOffset", "ClassOffset"},
	{"SpawnInfoPrimaryOffset", "PrimaryOffset"},
	{"SpawnInfoOffhandOffset", "OffhandOffset"},
};
} // namespace

EQGameScanner::EQGameScanner() = default;

EQGameScanner::~EQGameScanner() = default;
void EQGameScanner::setExe(const TCHAR* str)
{
	executablePath = str;

	// loadPEInfo()'s cache is only valid for the exe it was built from;
	// invalidate it whenever the target changes, so findEQAbsolutePointer
	// can't silently resolve addresses using a previous exe's image base
	// and section table.
	peInfoLoaded = false;
	peSections.clear();
}
bool EQGameScanner::readExecutable(std::vector<BYTE>& data) const
{
	std::ifstream file(executablePath.c_str(), std::ios::in | std::ios::binary);
	if (!file)
		return false;

	data.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	return !data.empty();
}

int EQGameScanner::notFoundCount() const
{
	return notFound;
}

std::string EQGameScanner::computeClientHash() const
{
	std::vector<BYTE> data;
	if (!readExecutable(data) || data.size() > ULONG_MAX)
		return "";

	BCRYPT_ALG_HANDLE hAlg = nullptr;
	if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA1_ALGORITHM, nullptr, 0)))
		return "";

	BYTE digest[20] = {};
	NTSTATUS status = BCryptHash(hAlg, nullptr, 0, data.data(), (ULONG)data.size(), digest, sizeof(digest));
	BCryptCloseAlgorithmProvider(hAlg, 0);
	if (!BCRYPT_SUCCESS(status))
		return "";

	static const char kHex[] = "0123456789abcdef";
	std::string hex;
	hex.reserve(sizeof(digest) * 2);
	for (BYTE b : digest)
	{
		hex += kHex[b >> 4];
		hex += kHex[b & 0x0F];
	}
	return hex;
}

namespace
{
bool isDigitChar(char c)
{
	return c >= '0' && c <= '9';
}

bool isAlphaChar(char c)
{
	return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

// __TIME__ format: "HH:MM:SS"
bool looksLikeBuildTime(const std::string& s)
{
	return s.size() == 8 && isDigitChar(s[0]) && isDigitChar(s[1]) && s[2] == ':' && isDigitChar(s[3]) && isDigitChar(s[4]) && s[5] == ':' &&
		   isDigitChar(s[6]) && isDigitChar(s[7]);
}

// __DATE__ format: "Mmm dd yyyy" (day space-padded when < 10)
bool looksLikeBuildDate(const std::string& s)
{
	return s.size() == 11 && isAlphaChar(s[0]) && isAlphaChar(s[1]) && isAlphaChar(s[2]) && s[3] == ' ' && (s[4] == ' ' || isDigitChar(s[4])) &&
		   isDigitChar(s[5]) && s[6] == ' ' && isDigitChar(s[7]) && isDigitChar(s[8]) && isDigitChar(s[9]) && isDigitChar(s[10]);
}
} // namespace

std::string EQGameScanner::findBuildString() const
{
	std::vector<BYTE> data;
	if (!readExecutable(data))
		return "";

	static const char kBanner[] = "Release Client #";
	const std::size_t bannerLen = sizeof(kBanner) - 1;

	auto it = std::search(data.begin(), data.end(), kBanner, kBanner + bannerLen);
	if (it == data.end())
		return "";

	std::size_t pos = (std::size_t)(it - data.begin()) + bannerLen;
	std::string number;
	while (pos < data.size() && isDigitChar((char)data[pos]))
		number += (char)data[pos++];
	if (number.empty())
		return "";

	std::string result = kBanner + number;

	// Skip the rest of the banner string, then look at the next few
	// null-terminated strings for the __TIME__ / __DATE__ literals.
	while (pos < data.size() && data[pos] != 0)
		++pos;

	const std::size_t limit = (std::min)(data.size(), pos + 128);
	std::string timeStr, dateStr;
	while (pos < limit && (timeStr.empty() || dateStr.empty()))
	{
		if (data[pos] == 0)
		{
			++pos;
			continue;
		}
		std::size_t start = pos;
		while (pos < limit && data[pos] != 0)
			++pos;
		std::string s(data.begin() + start, data.begin() + pos);
		if (timeStr.empty() && looksLikeBuildTime(s))
			timeStr = s;
		else if (dateStr.empty() && looksLikeBuildDate(s))
			dateStr = s;
	}

	if (!timeStr.empty() && !dateStr.empty())
		result += " " + timeStr + " " + dateStr;

	return result;
}

bool EQGameScanner::executableExists() const
{
	std::ifstream file(executablePath.c_str(), std::ios::in);

	if (file)
	{
		file.close();
		return true;
	}

	return false;
}

QWORD EQGameScanner::findEQPointerOffset(QWORD startAddress, std::size_t blockSize, const PBYTE byteMask, const PCHAR charMask)
{
	std::string mask(charMask);
	size_t tPos = mask.find_first_of("t");

	// A mask with no 't' capture character has nothing to extract; bail out
	// rather than doing pointer arithmetic with std::string::npos below.
	if (tPos == std::string::npos)
		return NULL;

	std::ifstream file(executablePath.c_str(), std::ios::in | std::ios::binary);

	// If the file can't be opened, return NULL for pointer offset.
	if (!file)
		return NULL;

	int typelen = (int)mask.find_last_of("t") - (int)tPos + 1;

	if (typelen < 1)
		typelen = 4;

	// Set up our temporary storage variables. Zero-initialized, so no
	// separate memset is needed.
	std::vector<BYTE> buffer(blockSize, 0);
	QWORD matchAddr = 0;
	bool found		= false;

	// Move get pointer to the start of the block we want to search
	// Then attempt to read blockSize to the buffer
	file.seekg(startAddress, std::ios::beg);
	file.read(reinterpret_cast<char*>(buffer.data()), blockSize);

	// Search for a position that fits our masks in memory.
	// Thanks to dom1n1k for the piece of code this is based off of.
	for (QWORD i = 0; i + mask.size() <= blockSize; ++i)
	{
		if (compareData(buffer.data() + i, byteMask, charMask))
		{
			QWORD checkRet;
			matchAddr = i;
			if (typelen == 1)
			{
				BYTE chechbyteRet = *reinterpret_cast<PBYTE>(buffer.data() + matchAddr + tPos);
				checkRet		  = (QWORD)chechbyteRet;
			}
			else if (typelen == 2)
			{
				WORD checkwordRet = *reinterpret_cast<PWORD>(buffer.data() + matchAddr + tPos);
				checkRet		  = (QWORD)checkwordRet;
			}
			else if (typelen >= 8)
			{
				checkRet = *reinterpret_cast<PQWORD>(buffer.data() + matchAddr + tPos);
			}
			else
			{
				checkRet = *reinterpret_cast<PDWORD>(buffer.data() + matchAddr + tPos);
			}
			if (checkRet < 536870912)
			{
				found = true;
				break;
			}
		}
	}

	// If we didn't find a match, return NULL
	if (!found)
	{
		return NULL;
	}

	QWORD nRet;

	// Find where our target address we're searching for is stored, and return its value.
	if (typelen == 1)
	{
		BYTE cRet = *reinterpret_cast<PBYTE>(buffer.data() + matchAddr + tPos);
		nRet	  = (QWORD)cRet;
	}
	else if (typelen == 2)
	{
		WORD wRet = *reinterpret_cast<PWORD>(buffer.data() + matchAddr + tPos);
		nRet	  = (QWORD)wRet;
	}
	else if (typelen >= 8)
	{
		nRet = *reinterpret_cast<PQWORD>(buffer.data() + matchAddr + tPos);
	}
	else
	{
		nRet = *reinterpret_cast<PDWORD>(buffer.data() + matchAddr + tPos);
	}

	return nRet;
}

bool EQGameScanner::loadPEInfo()
{
	if (peInfoLoaded)
		return true;

	std::ifstream file(executablePath.c_str(), std::ios::in | std::ios::binary);
	if (!file)
		return false;

	BYTE dosHeader[64];
	file.read((char*)dosHeader, sizeof(dosHeader));
	if (file.gcount() != sizeof(dosHeader) || dosHeader[0] != 'M' || dosHeader[1] != 'Z')
		return false;

	DWORD e_lfanew = *reinterpret_cast<DWORD*>(dosHeader + 0x3C);

	file.seekg(e_lfanew, std::ios::beg);
	BYTE peSig[4];
	file.read((char*)peSig, sizeof(peSig));
	if (peSig[0] != 'P' || peSig[1] != 'E' || peSig[2] != 0 || peSig[3] != 0)
		return false;

	BYTE coffHeader[20];
	file.read((char*)coffHeader, sizeof(coffHeader));
	WORD numSections			  = *reinterpret_cast<WORD*>(coffHeader + 2);
	WORD sizeOfOptionalHeader	  = *reinterpret_cast<WORD*>(coffHeader + 16);
	std::streamoff optHeaderStart = file.tellg();

	WORD magic;
	file.read((char*)&magic, sizeof(magic));
	if (magic != 0x20B) // PE32+ (x64) only - this repo no longer supports 32-bit clients
		return false;

	// ImageBase sits at offset 24 within the PE32+ optional header.
	file.seekg(optHeaderStart + 24, std::ios::beg);
	QWORD base = 0;
	file.read((char*)&base, sizeof(base));
	imageBase = base;

	file.seekg(optHeaderStart + sizeOfOptionalHeader, std::ios::beg);

	peSections.clear();
	for (WORD i = 0; i < numSections; i++)
	{
		BYTE sectionHeader[40];
		file.read((char*)sectionHeader, sizeof(sectionHeader));

		PESection sec;
		sec.virtualSize	   = *reinterpret_cast<DWORD*>(sectionHeader + 8);
		sec.virtualAddress = *reinterpret_cast<DWORD*>(sectionHeader + 12);
		sec.rawSize		   = *reinterpret_cast<DWORD*>(sectionHeader + 16);
		sec.rawPointer	   = *reinterpret_cast<DWORD*>(sectionHeader + 20);
		peSections.push_back(sec);
	}

	peInfoLoaded = true;
	return true;
}

bool EQGameScanner::fileOffsetToRVA(QWORD fileOffset, QWORD& rva) const
{
	for (const auto& sec : peSections)
	{
		if (fileOffset >= sec.rawPointer && fileOffset < sec.rawPointer + sec.rawSize)
		{
			rva = sec.virtualAddress + (fileOffset - sec.rawPointer);
			return true;
		}
	}
	return false;
}

std::size_t EQGameScanner::scanBlockSize(QWORD startAddress)
{
	// Search to the end of the PE section containing startAddress (for
	// Start=0x400, the whole .text section), so the scan grows with the
	// client instead of silently missing code past a fixed window.
	if (loadPEInfo())
	{
		for (const auto& sec : peSections)
		{
			if (startAddress >= sec.rawPointer && startAddress < sec.rawPointer + sec.rawSize)
				return (std::size_t)(sec.rawPointer + sec.rawSize - startAddress);
		}
	}

	// Not a PE32+ image, or Start lies outside every section: scan to EOF.
	std::ifstream file(executablePath.c_str(), std::ios::in | std::ios::binary | std::ios::ate);
	if (!file)
		return 0;

	QWORD fileSize = (QWORD)file.tellg();
	return startAddress < fileSize ? (std::size_t)(fileSize - startAddress) : 0;
}

bool EQGameScanner::rvaInMappedSection(QWORD rva) const
{
	for (const auto& sec : peSections)
	{
		if (rva >= sec.virtualAddress && rva < sec.virtualAddress + sec.virtualSize)
			return true;
	}
	return false;
}

QWORD EQGameScanner::findEQAbsolutePointer(QWORD startAddress, std::size_t blockSize, const PBYTE byteMask, const PCHAR charMask)
{
	if (!loadPEInfo())
		return 0;

	std::string mask(charMask);
	size_t tPos = mask.find_first_of("t");
	size_t tLen = mask.find_last_of("t") - tPos + 1;
	if (tPos == std::string::npos || tLen != 4)
		return 0; // this resolver only understands a 4-byte disp32 capture

	std::ifstream file(executablePath.c_str(), std::ios::in | std::ios::binary);
	if (!file)
		return 0;

	std::vector<BYTE> buffer(blockSize, 0);

	file.seekg(startAddress, std::ios::beg);
	file.read(reinterpret_cast<char*>(buffer.data()), blockSize);

	QWORD result = 0;

	for (QWORD i = 0; i + mask.size() <= blockSize; i++)
	{
		if (!compareData(buffer.data() + i, byteMask, charMask))
			continue;

		INT32 disp = *reinterpret_cast<INT32*>(buffer.data() + i + tPos);

		QWORD rvaAfterField;
		if (!fileOffsetToRVA(startAddress + i + tPos + 4, rvaAfterField))
			continue;

		QWORD candidate	   = imageBase + rvaAfterField + disp;
		QWORD candidateRva = candidate - imageBase;

		// A genuine RIP-relative reference must resolve into a mapped
		// section; this also weeds out incidental byte-pattern matches.
		if (!rvaInMappedSection(candidateRva))
			continue;

		result = candidate;
		break;
	}

	return result;
}

// Thanks to dom1n1k for the piece of code this is based off of.
bool EQGameScanner::compareData(PBYTE data, PBYTE byteMask, PCHAR charMask)
{
	for (; *charMask; ++charMask, ++data, ++byteMask)
	{
		if ((*charMask == 'x' || *charMask == 'o') && *data != *byteMask)
			return false;
	}
	return (*charMask) == NULL;
}

// A matching offset may still be stored in a different spelling (e.g. a
// hand-entered "0x140ECAE64"); rewrite it in the scanner's canonical
// lowercase form so the ini stays consistent. The value is unchanged, so
// no reload is needed.
void EQGameScanner::normalizeHexEntry(IniReaderInterface* ir_intf, const char* section, const char* key, QWORD value)
{
	std::stringstream strm;
	strm << "0x" << std::hex << value;
	if (ir_intf->readStringEntry(section, key) != strm.str())
		ir_intf->writeStringEntry(section, key, strm.str());
}

bool EQGameScanner::ScanExecutable(HWND hDlg, IniReaderInterface* ir_intf, NetworkServerInterface* net_intf, bool write_out)
{
	if (!executableExists())
	{
		SetDlgItemText(hDlg, IDC_EDIT2, "Error: Could not locate the specified executable file.");
		return false;
	}
	bool reload = false;
	notFound	= 0;

	std::ostringstream outputStream;

	WIN32_FILE_ATTRIBUTE_DATA FileData = {};
	if (GetFileAttributesEx(executablePath.c_str(), GetFileExInfoStandard, &FileData))
	{
		TCHAR szFileDate[255];
		FILETIME ftLastMod = FileData.ftLastWriteTime;
		SYSTEMTIME st;
		FileTimeToSystemTime(&ftLastMod, &st);
		GetDateFormat(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &st, NULL, szFileDate, 255);
		string clientHash  = computeClientHash();
		string buildString = findBuildString();
		if (write_out)
		{
			ir_intf->writeStringEntry("File Info", "PatchDate", szFileDate);
			if (!clientHash.empty())
			{
				// Ini files from before 3.1.0 have one hash for both scans. Keep it for the
				// spawn offsets, which stay as they are until the secondary scan.
				string oldHash = ir_intf->readStringEntry("File Info", "ClientHash");
				if (!oldHash.empty() && ir_intf->readStringEntry("File Info", "SpawnInfoHash").empty())
					ir_intf->writeStringEntry("File Info", "SpawnInfoHash", oldHash);
				ir_intf->writeStringEntry("File Info", "ClientHash", clientHash);
			}
			if (!buildString.empty())
				ir_intf->writeStringEntry("File Info", "BuildString", buildString);
		}
		outputStream << "[File Info]\r\n";
		outputStream << "PatchDate=" << szFileDate << "\r\n";
		outputStream << "ClientHash=" << clientHash << "\r\n";
		outputStream << "BuildString=" << buildString << "\r\n\r\n";
		outputStream << "[Port]\r\n";
		UINT ini_port = ir_intf->readPort();
		outputStream << "Port=" << ini_port << "\r\n\r\n";
	}

	outputStream << "[Memory Offsets]" << "\r\n";

	for (const auto& entry : kPrimaryOffsets)
	{
		QWORD mystart	 = (QWORD)ir_intf->readIntegerEntry(entry.iniSection, "Start", true);
		string mypattern = ir_intf->readEscapeStrings(entry.iniSection, "Pattern");
		string mymask	 = ir_intf->readStringEntry(entry.iniSection, "Mask", true);

		QWORD matchAddr = findEQAbsolutePointer(mystart, scanBlockSize(mystart), (PBYTE)mypattern.c_str(), (PCHAR)mymask.c_str());

		outputStream << entry.iniSection << "=0x" << std::hex << matchAddr;

		if (matchAddr == NULL)
		{
			outputStream << " #Not Found\r\n";
			notFound++;
			continue;
		}

		if (matchAddr == net_intf->current_offset((int)entry.offsetType))
		{
			if (write_out)
				normalizeHexEntry(ir_intf, "Memory Offsets", entry.iniSection, matchAddr);
			outputStream << " # Match\r\n";
			continue;
		}

		if (!write_out)
		{
			outputStream << " # Does not match ini file.\r\n";
			continue;
		}

		std::stringstream strm;
		strm << "0x" << std::hex << matchAddr;
		if (ir_intf->writeStringEntry("Memory Offsets", entry.iniSection, strm.str().c_str()))
		{
			reload = true;
			outputStream << " # Written to ini file\r\n";
		}
		else
		{
			outputStream << " # Found - Write failed\r\n";
		}
	}

	SetDlgItemText(hDlg, IDC_EDIT2, outputStream.str().c_str());

	return reload;
}

bool EQGameScanner::ScanSecondary(HWND hDlg, IniReaderInterface* ir_intf, NetworkServerInterface* net_intf, bool write_out)
{
	if (!executableExists())
	{
		SetDlgItemText(hDlg, IDC_EDIT2, "Error: Could not locate the specified executable file.");
		return false;
	}
	bool reload = false;
	notFound	= 0;

	std::ostringstream findResults;
	std::ostringstream outputStream;

	WIN32_FILE_ATTRIBUTE_DATA FileData = {};
	if (GetFileAttributesEx(executablePath.c_str(), GetFileExInfoStandard, &FileData))
	{
		TCHAR szFileDate[255];
		FILETIME ftLastMod = FileData.ftLastWriteTime;
		SYSTEMTIME st;
		FileTimeToSystemTime(&ftLastMod, &st);
		GetDateFormat(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &st, NULL, szFileDate, 255);
		string::size_type index = executablePath.find_last_of("\\/");
		string myfilename		= executablePath.substr(index + 1, executablePath.size()).c_str();
		findResults << myfilename.c_str() << " Modified=" << szFileDate << "\r\n";
	}

	// Resolve CharInfo for this scan; a live pattern match is preferred,
	// falling back to whatever the ini currently has.
	EQPrimaryOffsets::CharInfo = net_intf->current_offset((int)NetworkServer::OT_self);
	{
		QWORD mystart	 = (QWORD)ir_intf->readIntegerEntry("CharInfo", "Start", true);
		string mypattern = ir_intf->readEscapeStrings("CharInfo", "Pattern");
		string mymask	 = ir_intf->readStringEntry("CharInfo", "Mask", true);

		QWORD matchAddr = findEQAbsolutePointer(mystart, scanBlockSize(mystart), (PBYTE)mypattern.c_str(), (PCHAR)mymask.c_str());
		if (matchAddr != NULL)
			EQPrimaryOffsets::CharInfo = matchAddr;
	}

	outputStream << "[SpawnInfo Offsets]" << "\r\n";

	for (const auto& entry : kSpawnInfoOffsets)
	{
		QWORD mystart	 = (QWORD)ir_intf->readIntegerEntry(entry.iniSection, "Start", true);
		string mypattern = ir_intf->readEscapeStrings(entry.iniSection, "Pattern");
		string mymask	 = ir_intf->readStringEntry(entry.iniSection, "Mask", true);

		QWORD matchAddr = findEQPointerOffset(mystart, scanBlockSize(mystart), (PBYTE)mypattern.c_str(), (PCHAR)mymask.c_str());

		outputStream << entry.iniSection << "=0x" << std::hex << matchAddr;

		if (matchAddr == NULL)
		{
			outputStream << " #Not Found\r\n";
			notFound++;
			continue;
		}

		QWORD currentValue = (QWORD)ir_intf->readIntegerEntry("SpawnInfo Offsets", entry.displayName);

		if (matchAddr == currentValue)
		{
			if (write_out)
				normalizeHexEntry(ir_intf, "SpawnInfo Offsets", entry.displayName, matchAddr);
			outputStream << " # Match\r\n";
			continue;
		}

		if (!write_out)
		{
			outputStream << " # Does not match ini file.\r\n";
			continue;
		}

		std::stringstream strm;
		strm << "0x" << std::hex << matchAddr;
		if (ir_intf->writeStringEntry("SpawnInfo Offsets", entry.displayName, strm.str().c_str()))
		{
			reload = true;
			outputStream << " # Written to ini file\r\n";
		}
		else
		{
			outputStream << " # Found - Write failed\r\n";
		}
	}

	string clientHash = computeClientHash();
	if (write_out && !clientHash.empty())
		ir_intf->writeStringEntry("File Info", "SpawnInfoHash", clientHash);

	findResults << "\r\n";

	std::string v = findResults.str() + outputStream.str();
	SetDlgItemText(hDlg, IDC_EDIT2, v.c_str());

	return reload;
}
