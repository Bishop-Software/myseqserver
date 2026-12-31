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

#include "MemReader.h"

#include "Spawn.h"

#include "Item.h"

#include "World.h"

#include "ServerEvents.h"

#include <winsock2.h>

class NetworkServerInterface

{

public:
	virtual QWORD current_offset(int type) = 0;
};

class NetworkServer : public NetworkServerInterface

{

public:
	enum offset_types
	{
		OT_zonename,
		OT_spawnlist,
		OT_self,
		OT_target,
		OT_ground,
		OT_world,
		OT_max
	};

private:
	UINT port;

	SOCKET sockListener;

	bool hasListened = false; // at least once

	SOCKET sockClient;

	struct sockaddr sockAddr;

	struct sockaddr_in* psockAddrIn;

	int sockAddrSize;

	int clientRequest;

	bool change_process;

	// The reply being sent, and how much of it the socket has accepted so far.
	// The client socket is non-blocking, so one send() may not take all of it.
	vector<char> pendingOutput;

	size_t pendingSent;

	int loopCount;

	QWORD offsets[OT_max];

	// Set when the zone or the game process changes. Cleared once a request for
	// the spawns has written the zone's addresses and counts to the log.
	bool logGameData;

	// Whether the log already says that there is no game data to send
	bool loggedNoData;

	string zoneName;

	DWORD LastProcess;

	Spawn spawnParser;

	Item itemParser;

	World worldParser;

	ServerEvents noEvents;

	ServerEvents* events = &noEvents;

	void logEvent(const string& message);

	// Sends the packed net buffer to the client. Returns false if the connection failed.
	bool sendReply();

public:
	// Bit flags (in clientRequest) determining what data the client is requesting. See client's Structures.cs.

	enum inc_packet_types : int

	{

		IPT_zone = 0x01,

		IPT_self = 0x02,

		IPT_target = 0x04,

		IPT_spawns = 0x08,

		IPT_ground = 0x10,

		IPT_getproc = 0x20,

		IPT_setproc = 0x40,

		IPT_world = 0x80,

		// Only answered when it is the whole request
		IPT_version = 0x100

	};

	// The type of element we are sending back to client. Lives in the 'flags' field of the outgoing packets.

	enum out_packet_types : int

	{

		OPT_spawns = 0x00,

		OPT_target = 0x01,

		OPT_zone = 0x04,

		OPT_ground = 0x05,

		OPT_process = 0x06,

		OPT_world = 0x08,

		OPT_version = 0x09,

		OPT_self = 0xFD

	};

public:
	// Raise this when a client written for the old format would read the records
	// wrong, and describe the change in docs/protocol.md
	static constexpr UINT kProtocolVersion = 1;

	// The window that gets the socket messages. It does not have to be visible.
	HWND hwnd;

	NetworkServer();

	~NetworkServer(void);

	// Who to tell about changes, or NULL for nobody. Has to outlive this object or the next call.
	void setEvents(ServerEvents* newEvents);

	void listIPAddresses();

	bool openListenerSocket(bool service = false);

	void closeListenerSocket();

	bool isListening() const;

	UINT getPort() const;

	// Used from the next openListenerSocket on
	void setPort(UINT newPort);

	// Whether openListenerSocket would be able to use this port. False for the
	// port that this server is listening on.
	static bool isPortAvailable(UINT portToCheck);

	void openClientSocket();

	void closeClientSocket();

	void setOffset(offset_types ot, QWORD value);

	void init(IniReaderInterface* ir_intf);

	// False until both Offset Finder scans have been run, or an ini file with
	// their results was read. The game's memory is not read until then.
	bool hasOffsets() const;

	void enterReceiveLoop(MemReaderInterface* mr_intf);

	bool processReceivedData(MemReaderInterface* mr_intf);

	// Sends what is left of the last reply. Returns false if the connection failed.
	// Returns true with output still pending if the socket can't take more yet.
	bool flushPendingOutput();

	bool hasPendingOutput() const;

	bool requestContains(inc_packet_types pt);

	string getCharName(MemReaderInterface* mr_intf);

	QWORD current_offset(int type) override;
};
