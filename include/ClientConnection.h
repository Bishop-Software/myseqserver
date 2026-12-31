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

#include "IniReader.h"
#include "MemReader.h"
#include "NetworkServer.h"
#include "ServerEvents.h"

// Handles the connection with the client: answers the socket messages, finds
// the game to read, and keeps track of the status. Needs no visible window.
class ClientConnection
{
public:
	// A connected client that sends nothing for this long is shown as stale
	static constexpr ULONGLONG kStaleAfterMs = 15000;

	ClientConnection(NetworkServer& server, MemReaderInterface& reader, IniReader& ini);

	ClientConnection(const ClientConnection&)			 = delete;
	ClientConnection& operator=(const ClientConnection&) = delete;

	// Who to tell about changes, or NULL for nobody
	void setEvents(ServerEvents* newEvents);

	// Call this when the server has started to listen, or could not
	void listenerChanged();

	// Handles a message from WSAAsyncSelect
	void handleSocketMessage(LPARAM lParam);

	// Call this now and then with GetTickCount64(), to notice a client that has gone quiet
	void checkStale(ULONGLONG now);

	// Call this when the offsets have changed
	void recheckGameBuild();

	ServerStatus status() const;

	// Whether the offsets are for another build than the game that is being read
	bool gameBuildDiffers() const;

private:
	void accept();
	void read();
	void write();
	void disconnect();

	void showNoClient();

	void setStatus(ServerStatus newStatus);

	// The status of a connected client when there is no data to send
	ServerStatus statusWithoutData() const;

	// Compares the game with the one that the offsets were scanned from, once
	// for each process. The server keeps sending data if they differ, because a
	// small patch may not have moved the offsets.
	void checkGameBuild();

	NetworkServer& server;
	MemReaderInterface& reader;
	IniReader& ini;

	ServerEvents noEvents;
	ServerEvents* events = &noEvents;

	ServerStatus currentStatus = ServerStatus::Starting;

	// Counts the requests without a game, to look for one at some of them
	int checkDelay = 0;

	// When the last request came for which there was a game to read
	ULONGLONG lastDataTick = 0;

	// Result of the last checkGameBuild
	DWORD checkedPID  = 0;
	bool buildDiffers = false;
	string reportedHash; // the last other build that was reported
};
