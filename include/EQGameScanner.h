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

#ifndef EQGAMESCANNER_H
#define EQGAMESCANNER_H

#include <string>
#include <vector>

#include <windows.h> // Provides "Windows Style" Type Definitions
#include "IniReader.h"
#include "NetworkServer.h"

// What a scan found for one offset
struct ScannedOffset
{
	enum class State
	{
		NotFound,	 // the old value is still in the ini file
		Match,		 // the ini file already has this value
		Differs,	 // the ini file has another value, and the scan was not asked to change it
		Written,	 // the new value is in the ini file now
		WriteFailed, // the ini file could not be changed
	};

	string name;
	QWORD value{};
	State state = State::NotFound;
};

struct ScanResult
{
	bool primary   = true;
	bool fileFound = false; // the other fields are only set if the executable was there

	string fileName;
	string patchDate;
	string clientHash;
	string buildString; // only the primary scan looks for it
	vector<ScannedOffset> offsets;

	int count(ScannedOffset::State state) const;

	// The report for the Offset Finder. Its lines end in \r\n.
	string text() const;
};

// The path of EQgame.exe in one of the folders where EverQuest is usually
// installed, or else in the current folder. Empty if it is in none of them.
string findEqGame(const string& programFiles, const string& currentFolder);

class EQGameScanner
{
public:
	EQGameScanner();
	~EQGameScanner();

public:
	bool executableExists() const;
	void setExe(const TCHAR* str);
	QWORD findEQPointerOffset(QWORD startAddress, std::size_t blockSize, const PBYTE byteMask, const PCHAR charMask);

	// Locates a RIP-relative reference (e.g. `lea reg, [rip+disp32]` /
	// `mov [rip+disp32], reg`) matching byteMask/charMask - the 4 bytes
	// marked 't' must be the instruction's disp32 field - and resolves it
	// to the absolute address it references (imageBase + instructionEndRVA
	// + disp32). This is the correct way to recover an absolute pointer
	// from x64 code, which references far data via RIP-relative
	// displacements rather than embedding the address as a literal, the
	// way 32-bit code did. Returns 0 if no match resolves into a mapped
	// section of the executable.
	QWORD findEQAbsolutePointer(QWORD startAddress, std::size_t blockSize, const PBYTE byteMask, const PCHAR charMask);

	// With write_out, both scans also write every found offset that differs
	// from the ini file to it. If the result has any with State::Written, the
	// caller should reload the file.
	ScanResult ScanExecutable(IniReaderInterface* ir_intf, NetworkServerInterface* net_intf, bool write_out = false);
	ScanResult ScanSecondary(IniReaderInterface* ir_intf, bool write_out = false);

	// SHA-1 of the executable as 40 lowercase hex chars; "" on failure.
	// Identifies the exact client build, unlike the file-mtime PatchDate.
	std::string computeClientHash() const;

	// "Release Client #N HH:MM:SS Mmm dd yyyy", assembled from the client's
	// "(Release Client #N)" crash banner and the __TIME__/__DATE__ literals
	// stored right after it. Returns just "Release Client #N" if the
	// time/date literals aren't found nearby, or "" if there's no banner.
	std::string findBuildString() const;

private:
	bool readExecutable(std::vector<BYTE>& data) const;
	void readFileInfo(ScanResult& result) const;
	static void recordOffset(ScanResult& result, IniReaderInterface* ir_intf, const char* section, const char* key, const char* name, QWORD value, QWORD currentValue, bool write_out);
	bool compareData(PBYTE data, PBYTE byteMask, PCHAR charMask);

	struct PESection
	{
		QWORD virtualAddress;
		QWORD virtualSize;
		QWORD rawPointer;
		QWORD rawSize;
	};

	// Parses the DOS/NT/section headers of executablePath once, caching
	// the image base and section table needed to convert between file
	// offsets and RVAs. Returns false if the file isn't a valid PE32+
	// (x64) image.
	bool loadPEInfo();
	bool fileOffsetToRVA(QWORD fileOffset, QWORD& rva) const;
	bool rvaInMappedSection(QWORD rva) const;

	// Bytes to scan from startAddress (a file offset): to the end of the
	// PE section containing it, or to EOF if there's no such section.
	std::size_t scanBlockSize(QWORD startAddress);

private:
	std::string executablePath;

	bool peInfoLoaded{};
	QWORD imageBase{};
	std::vector<PESection> peSections;
};

#endif // EQGAMESCANNER_H
