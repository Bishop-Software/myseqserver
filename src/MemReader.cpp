/*==============================================================================

	Copyright (C) 2006-2013  All developers at http://sourceforge.net/projects/seq

	This program is free software; you can redistribute it and/or
	modify it under the terms of the GNU General Public License
	as published by the Free Software Foundation; either version 2
	of the License, or (at your option) any later version.

	This program is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with this program; if not, write to the Free Software
	Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.

  ==============================================================================*/

#include "stdafx.h"

#include "MemReader.h"

#include <Psapi.h>

// Runtime debug macros

// clang-format off
#define RTDEBUG(...) if (debug) cout << __VA_ARGS__ << endl
// clang-format on

// tolower() is only well-defined for values representable as unsigned char
// (or EOF); casting to unsigned char before the call (rather than just
// casting tolower's signature to match transform's expected type) avoids
// undefined behavior on platforms where char is signed and the string has
// extended-ASCII bytes.
#define TO_LOWER(str) (transform((str).begin(), (str).end(), (str).begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); }))

// Buffer size used by extractString/extractString2 for reading short,
// null-terminated names (spawn names, zone names, etc.) out of the target
// process. Kept as a single constant so the declared buffer and the amount
// actually read from the process can't drift apart.
static const size_t kNameBufLen = 30;

MemReader::MemReader() :

	readCount(0),

	currentEQProcessHandle(NULL),

	currentEQProcessID(0),

	currentEQProcessBaseAddress(0)

{
	currentEQProcessID			= 0;
	currentEQProcessHandle		= NULL;
	currentEQProcessBaseAddress = kEQImageBase;
}

MemReader::~MemReader()

{

	closeProcess();
}

bool MemReader::isValid()

{
	if (currentEQProcessID == 0)
		return false;

	return (validateProcess(false));
}

DWORD MemReader::getCurrentPID()

{

	return currentEQProcessID;
}

QWORD MemReader::getCurrentBaseAddress()

{

	return currentEQProcessBaseAddress;
}

HANDLE MemReader::getCurrentHandle()
{

	return currentEQProcessHandle;
}

string MemReader::getCurrentExePath() const
{
	char path[MAX_PATH];
	DWORD size = MAX_PATH;
	if (!currentEQProcessHandle || !QueryFullProcessImageNameA(currentEQProcessHandle, 0, path, &size))
		return "";
	return path;
}

void MemReader::enableDebugPrivileges()

{

	// Allows this process to peek into other another processes memory space.

	TOKEN_PRIVILEGES TP, OldTP;

	LUID ALUID;

	HANDLE hTokenRaw;

	DWORD Bufferlen;

	if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hTokenRaw))
	{
		cout << "MemReader: OpenProcessToken failed, error " << GetLastError() << endl;
		return;
	}
	ScopedHandle hToken(hTokenRaw);

	if (!LookupPrivilegeValue(NULL, SE_DEBUG_NAME, &ALUID))
	{
		cout << "MemReader: LookupPrivilegeValue failed, error " << GetLastError() << endl;
		return;
	}

	TP.PrivilegeCount = 1;

	TP.Privileges[0].Luid = ALUID;

	TP.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

	if (!AdjustTokenPrivileges(hToken.get(), false, &TP, sizeof(OldTP), &OldTP, &Bufferlen))
	{
		cout << "MemReader: AdjustTokenPrivileges failed, error " << GetLastError() << endl;
	}
}

/* Find the first process to match the given filename */

bool MemReader::openFirstProcess(const string& filename, bool debug)

{

	currentEQProcessHandle = NULL;

	currentEQProcessID = 0;

	currentEQProcessBaseAddress = kEQImageBase;

	return openProcess(filename, true, debug);
}

/* Find the next process to match the given filename */

bool MemReader::openNextProcess(const string& filename, bool debug)

{

	return openProcess(filename, false, debug);
}

/* Find the first process to match the given filename */

bool MemReader::openProcess(string filename, bool first, bool debug)

{

	PROCESSENTRY32 pe32 = {};

	bool okToAttach = first;

	bool rtn = false;

	//  Fill in the size of the structure before using it.

	pe32.dwSize = sizeof(PROCESSENTRY32);

	RTDEBUG("Looking for process with name: " << filename);

	TO_LOWER(filename);

	//  Take a snapshot of all processes in the system.

	ScopedHandle hProcessSnap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0), INVALID_HANDLE_VALUE);

	RTDEBUG("hProcessSnap is 0x" << hex << hProcessSnap.get());

	// Walk thru each process looking for the given filename

	if (hProcessSnap.valid() && Process32First(hProcessSnap.get(), &pe32))

	{

		do

		{

			string procExe(pe32.szExeFile);

			RTDEBUG("->Detected process with name: " << procExe);

			TO_LOWER(procExe);

			if (procExe.find(filename.c_str()) != string::npos)

			{

				/* During our walk thru matching processes, only attach to

				   a PID after we have seen our current PID. If this is our

				   initial PID, just attach immediately */

				if (!okToAttach)

				{

					RTDEBUG("->Match found (PID:0x" << pe32.th32ProcessID << "), but we are in 'Next' mode. Continuing search...");

					if (pe32.th32ProcessID == currentEQProcessID)

						okToAttach = true;

					continue;
				}

				// We found a matching process that we are allowed to open

				RTDEBUG("->Match found (PID:0x" << pe32.th32ProcessID << "). Attempting to attach...");

				HANDLE hCandidate = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, false, pe32.th32ProcessID);

				if (hCandidate)

				{

					// Access granted. Stop searching and set 'current' values.

					RTDEBUG("-->Access granted.");

					currentEQProcessID = pe32.th32ProcessID;

					currentEQProcessHandle = hCandidate;

					currentEQProcessBaseAddress = GetModuleBaseAddress(pe32.th32ProcessID, pe32.szExeFile);

					originalFilename = procExe;

					rtn = true;

					break;
				}

				else

				{

					// Access denied. Continue search

					RTDEBUG("-->Access denied.");

					currentEQProcessID = 0;

					currentEQProcessBaseAddress = kEQImageBase;

					currentEQProcessHandle = NULL;
				}
			}

		}

		while (hProcessSnap.valid() && Process32Next(hProcessSnap.get(), &pe32));
	}

	if (rtn)
		cout << "MemReader: Found process ID " << dec << currentEQProcessID << " Base Address: 0x" << hex << currentEQProcessBaseAddress << endl;
	else if (first)
		cout << "MemReader: Failed to locate process '" << filename << "'" << endl;

	return rtn;
}

void MemReader::closeProcess()

{

	if (currentEQProcessHandle)

		CloseHandle(currentEQProcessHandle);

	currentEQProcessHandle = 0;

	currentEQProcessID = 0;

	currentEQProcessBaseAddress = kEQImageBase;
}

bool MemReader::validateProcess(bool forceCheck)

{

	bool stillValid = true; // only return false if we check and fail

	// Every 100 checks, make sure the process is still around
	// This is now called only once for each receive.

	readCount = (readCount + 1) % 100;

	if (forceCheck || (readCount == 2))

	{

		PROCESSENTRY32 pe32 = {};

		stillValid = false;

		//  Fill in the size of the structure before using it.

		pe32.dwSize = sizeof(PROCESSENTRY32);

		//  Take a snapshot of all processes in the system.

		ScopedHandle hProcessSnap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0), INVALID_HANDLE_VALUE);

		// Walk thru each process looking for the process ID we had before

		if (hProcessSnap.valid() && Process32First(hProcessSnap.get(), &pe32))

		{

			do

			{

				if (currentEQProcessID != 0 && pe32.th32ProcessID == currentEQProcessID)

				{

					string procExe(pe32.szExeFile);

					TO_LOWER(procExe);

					if (procExe == originalFilename)

					{

						stillValid = true;
					}

					break;
				}

			}

			while (Process32Next(hProcessSnap.get(), &pe32));
		}

		if (!stillValid)

			closeProcess();
	}

	return stillValid;
}

QWORD MemReader::extractPointer(QWORD offset)

{

	QWORD rtn = 0;

	ReadProcessMemory(currentEQProcessHandle, (void*)offset, (void*)&rtn, sizeof(rtn), NULL);

	return rtn;
}

QWORD MemReader::extractRAWPointer(QWORD offset)

{

	QWORD rtn = 0;

	ReadProcessMemory(currentEQProcessHandle, (void*)(offset - kEQImageBase + currentEQProcessBaseAddress), (void*)&rtn, sizeof(rtn), NULL);

	// cout << "offset " << offset << " currenteq " << currentEQProcessBaseAddress << endl;

	return rtn;
}

string MemReader::extractString(QWORD offset)
{
	string rtn("");

	char buffer[kNameBufLen];

	memset(buffer, 0, kNameBufLen);

	ReadProcessMemory(currentEQProcessHandle, (void*)offset, (void*)buffer, kNameBufLen, NULL);

	buffer[kNameBufLen - 1] = 0;

	return (string)buffer;
}

string MemReader::extractString2(QWORD offset)

{
	// This one is for extracting a string that must begin with an alphanumeric
	// Zones always should begin with an alpha numeric
	string rtn("");

	char buffer[kNameBufLen];

	memset(buffer, 0, kNameBufLen);

	ReadProcessMemory(currentEQProcessHandle, (void*)offset, (void*)buffer, kNameBufLen, NULL);

	if (isalnum(buffer[0]))
		rtn = buffer;

	return rtn;
}

bool MemReader::extractToBuffer(QWORD offset, char* buffer, UINT size)
{
	// better check if we can actually read this much memory... -eqmule 12/31 2014
	// Basically if we ask ReadProcessMemory to read <size> bytes but the
	// region we read from is smaller than <size> we end up in a scenario where we dont get ANY
	// data read at all... tis fixes the bug where mobs wont show up on map for example...
	// it also explains why client will work on one machine but not on another...
	const int nSizeUpperBound = size;
	BYTE* lpAddressToReadFrom = (BYTE*)offset;
	MEMORY_BASIC_INFORMATION memInfo;
	ZeroMemory(&memInfo, sizeof(MEMORY_BASIC_INFORMATION));

	if (VirtualQueryEx(currentEQProcessHandle, lpAddressToReadFrom, &memInfo, sizeof(MEMORY_BASIC_INFORMATION)))
	{

		int nBytesIntoRegion		  = (int)(lpAddressToReadFrom - (BYTE*)memInfo.BaseAddress);
		int nBytesAwayFromEnd		  = (int)(memInfo.RegionSize - nBytesIntoRegion);
		int ActualNumberOfBytesToRead = min(nSizeUpperBound, nBytesAwayFromEnd);
		if (ActualNumberOfBytesToRead < (int)size)
			size = ActualNumberOfBytesToRead;
	}
	bool rtn = (ReadProcessMemory(currentEQProcessHandle, (void*)offset, (void*)buffer, size, NULL) != 0);
	return rtn;
}

float MemReader::extractFloat(QWORD offset)

{

	float rtn = 0.0f;

	ReadProcessMemory(currentEQProcessHandle, (void*)offset, (void*)&rtn, 4, NULL);

	return rtn;
}

BYTE MemReader::extractBYTE(QWORD offset)

{

	BYTE rtn = 0;

	ReadProcessMemory(currentEQProcessHandle, (void*)offset, (void*)&rtn, 1, NULL);

	return rtn;
}

UINT MemReader::extractUINT(QWORD offset)

{

	UINT rtn = 0;

	ReadProcessMemory(currentEQProcessHandle, (void*)offset, (void*)&rtn, 4, NULL);

	return rtn;
}

QWORD MemReader::GetModuleBaseAddress(DWORD iProcId, TCHAR* DLLName)
{
	MODULEENTRY32 xModule; // Module information structure.

	ScopedHandle hSnap(CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, iProcId), INVALID_HANDLE_VALUE); // Creates a module snapshot.
	if (!hSnap.valid())
		return 0;

	xModule.dwSize = sizeof(MODULEENTRY32); // Needed for Module32First/Next to work.

	BOOL bModule = Module32First(hSnap.get(), &xModule);
	while (bModule)
	{

		if (lstrcmpi(xModule.szModule, DLLName) == 0) // If this is the module we want...
		{
			return (QWORD)xModule.modBaseAddr; // return the base address.
		}

		bModule = Module32Next(hSnap.get(), &xModule); // Loops through the rest of the modules.
	}

	return 0; // If the result of the function is 0, it didn't find the base address.
}