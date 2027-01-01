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

#pragma once

#include "Common.h"

class IniReaderInterface

{

public:
	virtual void openFile(const string& filename) = 0;

	virtual void openConfigFile(const string& filename) = 0;

	virtual void openOffsetsFile(const string& filename) = 0;

	virtual string readStringEntry(const string& section, const string& entry, bool config = false) = 0;

	virtual QWORD readIntegerEntry(const string& section, const string& entry, bool config = false) = 0;

	virtual bool writeStringEntry(const string& section, const string& entry, const string& value, bool config = false) = 0;

	virtual string readEscapeStrings(const string& section, const string& entry) = 0;

	// The port to listen on: [Server] Port in the config file, else [Port] Port in
	// myseqserver.ini (the only place before 3.1.0), else the default.
	virtual UINT readPort() = 0;
};

// Returns the path of the config file in the given settings folder, which is
// created if needed. The first time, copies the settings from oldConfig, which
// was used up to 3.0.3. Returns oldConfig if the folder can't be created.
string prepareConfigFile(const string& folder, const string& oldConfig);

// Returns the path of the file with the byte patterns in the given folder:
// patterns.ini, or offsets.ini (its name up to 3.1.0) if only that one exists.
string findPatternsFile(const string& folder);

// For offsets that the Offset Finder can't find. They rarely change, so the
// server has built-in values for them. An entry in myseqserver.ini, even 0, goes first.
QWORD readOffsetEntry(IniReaderInterface* ir_intf, const string& section, const string& entry, QWORD defaultValue);

enum class ColorTheme
{
	Light,
	Dark,
	Windows, // the same as Windows
};

class IniReader : public IniReaderInterface

{
public:
	IniReader();

	~IniReader();

private:
	string filename;

	string configfilename;

	string offsetsfilename;

	_TCHAR buffer[255]{};

	bool StartMinimized;

public:
	void openFile(const string& filename) override;

	void openConfigFile(const string& filename) override;

	void openOffsetsFile(const string& filename) override;

	string readStringEntry(const string& section, const string& entry, bool config = false) override;

	string readEscapeStrings(const string& section, const string& entry) override;

	QWORD readIntegerEntry(const string& section, const string& entry, bool config = false) override;

	bool writeStringEntry(const string& section, const string& entry, const string& value, bool config = false) override;

	UINT readPort() override;

	// Saves the port in the config file, and creates the file if needed
	bool writePort(UINT port);

	// The colors of the windows, from the settings file. Light if it is not set.
	ColorTheme readTheme() const;

	bool writeTheme(ColorTheme theme);

	// Whether to look for a new version at startup. Yes if it is not set.
	bool readCheckForUpdates() const;

	bool writeCheckForUpdates(bool check);

	string GetPatchDate();

	string patchDate;

	// Optional [File Info] entries written by the Offset Finder; "" if absent.
	string clientHash;

	string buildString;

	// Like clientHash, but for the last secondary scan. The primary scan writes clientHash.
	string spawnInfoHash;

	// Whether both scans were made from the game file with this hash. Hashes
	// that are unknown, as in older ini files, count as a match.
	bool offsetsMatchBuild(const string& hash) const;

	// PatchDate plus the client build number (e.g. "11/19/2026 (Client #630)")
	// when BuildString is present, for the main dialog's Patch label.
	string GetPatchDisplay() const;

	bool GetStartMinimized()
	{
		return StartMinimized;
	}

	void ToggleStartMinimized();

private:
	void SetStartMinimized(bool value)
	{
		StartMinimized = value;
	}
};
