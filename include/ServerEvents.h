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

#include "Common.h"

enum class ServerStatus
{
	Starting,
	PortClosed, // the port could not be opened, so no client can connect
	Listening,	// no client
	Connected,	// sending game data
	NoGame,		// a client is connected, but there is no game to read
	NoOffsets,	// a client is connected, but the offsets are not known
	Stale,		// a client is connected, but has gone quiet
};

// What NetworkServer and ClientConnection report while they run. Each function does nothing by
// default, so an implementation only needs the ones that it uses.
class ServerEvents
{
public:
	virtual ~ServerEvents() = default;

	// A line for the log, without a time or a line end
	virtual void onLog(const string& /*message*/)
	{
	}

	// Something the user has to know about before the server goes on or stops
	virtual void onError(const string& /*title*/, const string& /*text*/)
	{
	}

	// The address is the one that other PCs on the network can most likely use
	virtual void onListening(const string& /*address*/, UINT /*port*/)
	{
	}

	// Called for each NetworkServer::offset_types when the ini file is read. 0 if it is not set.
	virtual void onOffset(int /*type*/, QWORD /*value*/)
	{
	}

	// Both are empty if they are not known, for example after a switch to another game
	virtual void onCharacter(const string& /*zone*/, const string& /*name*/)
	{
	}

	// The counts are reported when the zone changes, and then once in every 20 requests or so
	virtual void onSpawnCounts(int /*npcs*/, int /*players*/, int /*corpses*/)
	{
	}

	virtual void onItemCount(int /*items*/)
	{
	}

	virtual void onStatus(ServerStatus /*status*/)
	{
	}

	// The offsets were compared with a game. If they are for another build, path is
	// that game, and firstTime is false if the same build was already reported.
	virtual void onGameBuild(bool /*differs*/, const string& /*path*/, bool /*firstTime*/)
	{
	}
};
