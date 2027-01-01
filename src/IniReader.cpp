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

#include "IniReader.h"

#include "resource.h"

// Macro to assist in decoding escape sequence
#define IS_HEX_CHAR(st) ((st >= _T('0')) && (st <= _T('9'))) || ((st >= _T('a')) && (st <= _T('f'))) || ((st >= _T('A')) && (st <= _T('F')))

IniReader::IniReader()
{
	StartMinimized = false;
}

IniReader::~IniReader()
{
}

string IniReader::GetPatchDate()
{

	return patchDate;
}

void IniReader::openFile(const string& _filename)

{

	filename = _filename;

	patchDate	= readStringEntry("File Info", "PatchDate");
	clientHash	= readStringEntry("File Info", "ClientHash");
	buildString = readStringEntry("File Info", "BuildString");

	spawnInfoHash = readStringEntry("File Info", "SpawnInfoHash");

	if (patchDate == "")

	{
		// Not an error: the Offset Finder creates the file or fills it in
		cout << "IniReader: No patch date in " << filename << endl;
	}

	else

	{

		cout << "IniReader: Reading INI file" << endl;

		cout << "IniFile: " << filename << endl;

		cout << "Patch Date: " << patchDate << endl;

		if (!clientHash.empty())
			cout << "Client Hash: " << clientHash << endl;

		if (!buildString.empty())
			cout << "Build String: " << buildString << endl;
	}
}

string IniReader::GetPatchDisplay() const
{
	if (patchDate.empty())
		return "Unknown";

	static const string kBanner = "Release Client #";
	if (buildString.compare(0, kBanner.size(), kBanner) != 0)
		return patchDate;

	string::size_type end = buildString.find(' ', kBanner.size());
	return patchDate + " (Client #" + buildString.substr(kBanner.size(), end - kBanner.size()) + ")";
}

bool IniReader::offsetsMatchBuild(const string& hash) const
{
	auto matches = [&](const string& scanned)
	{
		return hash.empty() || scanned.empty() || _stricmp(scanned.c_str(), hash.c_str()) == 0;
	};
	return matches(clientHash) && matches(spawnInfoHash);
}

void IniReader::openConfigFile(const string& _filename)

{

	configfilename = _filename;

	UINT rtn = 0;

	rtn = GetPrivateProfileInt("Server", "StartMinimized", 0, configfilename.c_str());

	if (rtn > 0)

		SetStartMinimized(true);

	cout << "IniReader: Reading Config INI file" << endl;

	cout << "ConfigIniFile: " << configfilename << endl;
}

void IniReader::openOffsetsFile(const string& _filename)

{

	offsetsfilename = _filename;

	cout << "IniReader: Reading Offsets INI file" << endl;

	cout << "OffsetsIniFile: " << offsetsfilename << endl;
}

string IniReader::readStringEntry(const string& section, const string& entry, bool config)

{

	string rtn("");

	if (GetPrivateProfileString(section.c_str(), entry.c_str(), TEXT(""), buffer, sizeof(buffer), config ? offsetsfilename.c_str() : filename.c_str()) > 0)

	{

		rtn = buffer;
	}
	else
	{
		return "";
	}

	return rtn;
}

string IniReader::readEscapeStrings(const string& section, const string& entry)

{

	string rtn("");
	TCHAR newbuff[1024];
	if (GetPrivateProfileString(section.c_str(), entry.c_str(), TEXT(""), newbuff, sizeof(newbuff), offsetsfilename.c_str()) > 0)

	{
		bool inescape = false;
		bool inhex	  = false;
		int digits	  = 0;
		string in	  = newbuff;
		string out("");
		for (size_t i = 0; i < in.length(); i++)
		{
			if (inescape == true)
			{
				if (_T(in.at(i)) == _T('x'))
				{
					inhex	 = true;
					inescape = false;
					digits	 = 1;
				}
				else
				{
					// Bad escape sequence, so reset.  Should always start with \x
					inescape = false;
				}
			}
			else if (inhex == true)
			{
				if (IS_HEX_CHAR(_T(in.at(i))))
				{
					// add a check to make sure they are hex digits, ie 0-9, a-f
					if (digits++ == 2)
					{
						char buff[16];
						buff[0]	  = '0';
						buff[1]	  = 'x';
						buff[2]	  = in[i - 1];
						buff[3]	  = in[i];
						buff[4]	  = '\0';
						int value = strtol(buff, NULL, 16);
						out += char(value);
						inhex = false;
					}
				}
				else
				{
					// Bad hex character, so let's not try to convert it
					inhex = false;
				}
			}
			else if (_T(in.at(i)) == _T('\\'))
			{
				inescape = true;
			}
			else
			{
				inescape = false;
			}
		}

		rtn = out;
	}

	return rtn;
}

QWORD IniReader::readIntegerEntry(const string& section, const string& entry, bool config)

{

	QWORD rtn = 0;
	_TCHAR intBuffer[255];
	if (GetPrivateProfileString(section.c_str(), entry.c_str(), TEXT(""), intBuffer, sizeof(intBuffer), config ? offsetsfilename.c_str() : filename.c_str()) > 0)

	{

		// See if number is hex (prefixed with 0x) or decimal (no prefix)

		if (intBuffer[0] == '0')

			rtn = strtoull(intBuffer, NULL, 16);

		else

			rtn = (QWORD)atoi(intBuffer);
	}

	return rtn;
}

string prepareConfigFile(const string& folder, const string& oldConfig)
{
	if (!CreateDirectory(folder.c_str(), NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
		return oldConfig;

	// Not config.ini: the MySEQ client has a file with that name in this folder
	string config = folder + "\\server-config.ini";
	CopyFile(oldConfig.c_str(), config.c_str(), TRUE); // TRUE: never overwrite
	return config;
}

string findPatternsFile(const string& folder)
{
	string patterns = folder + "\\patterns.ini";
	string oldName	= folder + "\\offsets.ini";
	if (GetFileAttributes(patterns.c_str()) == INVALID_FILE_ATTRIBUTES && GetFileAttributes(oldName.c_str()) != INVALID_FILE_ATTRIBUTES)
		return oldName;
	return patterns;
}

QWORD readOffsetEntry(IniReaderInterface* ir_intf, const string& section, const string& entry, QWORD defaultValue)
{
	return ir_intf->readStringEntry(section, entry).empty() ? defaultValue : ir_intf->readIntegerEntry(section, entry);
}

UINT IniReader::readPort()
{
	const UINT defaultPort = 5555;
	const UINT maxPort	   = 65535;

	// Windows reads win.ini if the file name is empty
	if (!configfilename.empty())
	{
		UINT port = GetPrivateProfileInt("Server", "Port", 0, configfilename.c_str());
		if (port > 0 && port <= maxPort)
			return port;
	}

	QWORD port = readIntegerEntry("Port", "Port");
	return (port > 0 && port <= maxPort) ? (UINT)port : defaultPort;
}

bool IniReader::writePort(UINT port)
{
	return WritePrivateProfileString("Server", "Port", std::to_string(port).c_str(), configfilename.c_str()) != 0;
}

ColorTheme IniReader::readTheme() const
{
	char theme[16] = "";
	GetPrivateProfileString("Server", "Theme", "", theme, sizeof(theme), configfilename.c_str());
	if (_stricmp(theme, "Dark") == 0)
		return ColorTheme::Dark;
	if (_stricmp(theme, "Windows") == 0)
		return ColorTheme::Windows;
	return ColorTheme::Light;
}

bool IniReader::writeTheme(ColorTheme theme)
{
	const char* name = theme == ColorTheme::Dark ? "Dark" : theme == ColorTheme::Windows ? "Windows"
																						 : "Light";
	return WritePrivateProfileString("Server", "Theme", name, configfilename.c_str()) != 0;
}

bool IniReader::readCheckForUpdates() const
{
	return GetPrivateProfileInt("Server", "CheckForUpdates", 1, configfilename.c_str()) != 0;
}

bool IniReader::writeCheckForUpdates(bool check)
{
	return WritePrivateProfileString("Server", "CheckForUpdates", check ? "1" : "0", configfilename.c_str()) != 0;
}

bool IniReader::writeStringEntry(const string& section, const string& entry, const string& value, bool config)

{

	if (WritePrivateProfileString(section.c_str(), entry.c_str(), value.c_str(), config ? offsetsfilename.c_str() : filename.c_str()) > 0)
		return true;
	else
		return false;
}

void IniReader::ToggleStartMinimized()
{
	SetStartMinimized(GetStartMinimized() == false);

	if (GetStartMinimized())

		WritePrivateProfileString("Server", "StartMinimized", TEXT("1"), configfilename.c_str());
	else

		WritePrivateProfileString("Server", "StartMinimized", TEXT("0"), configfilename.c_str());
}
