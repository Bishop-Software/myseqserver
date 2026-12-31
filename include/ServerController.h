/*==============================================================================
	Copyright (C) 2006 - 2013  All developers at http://sourceforge.net/projects/seq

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

#include "ClientConnection.h"
#include "EQGameScanner.h"
#include "IniReader.h"
#include "NetworkServer.h"
#include "OffsetCheck.h"
#include "ServerEvents.h"
#include "StartupOptions.h"

// What the Offset Finder shows after a scan
struct ScanReport
{
	string text;   // lines ending in \r\n
	string status; // the outcome in one line
};

// What the user can do with the server: start it, reload the ini files, change
// the port, and use the results of an offset scan. Needs no window.
class ServerController
{
public:
	ServerController(NetworkServer& server, ClientConnection& connection, IniReader& ini, const StartupOptions& options);
	virtual ~ServerController() = default;

	ServerController(const ServerController&)			 = delete;
	ServerController& operator=(const ServerController&) = delete;

	// Who to tell about changes, or NULL for nobody
	void setEvents(ServerEvents* newEvents);

	// Opens the ini files, without using what is in them yet
	void openIniFiles();

	// Starts to listen, with the ini files that are open. Returns false if the port can't be opened.
	bool start();

	// Reads the ini files again and uses them. The log says how it went.
	void reload();

	// Saves the port and starts listening on it. Returns "" or what went wrong.
	string changePort(UINT newPort);

	// Both scans write any changed offsets straight to the ini file. This uses
	// the new ones, and checks them.
	ScanReport finishScan(const ScanResult& result);

	// Which game build the offsets are for
	string patchText() const;

protected:
	// Reads values from the running game, see CheckRunningGame. Tests replace this.
	virtual OffsetCheck checkGame(const string& scannedHash);

private:
	// Uses the offsets and the port from the ini files that are open, and opens
	// the listener again. If the port is a new one that can't be used, keeps the
	// old one and returns false.
	bool applyIniFiles();

	bool openListener();

	NetworkServer& server;
	ClientConnection& connection;
	IniReader& ini;
	const StartupOptions& options;

	ServerEvents noEvents;
	ServerEvents* events = &noEvents;
};
