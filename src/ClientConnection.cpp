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

#include "stdafx.h"

#include "ClientConnection.h"

#include "EQGameScanner.h"

ClientConnection::ClientConnection(NetworkServer& server, MemReaderInterface& reader, IniReader& ini) :
	server(server),
	reader(reader),
	ini(ini)
{
}

void ClientConnection::setEvents(ServerEvents* newEvents)
{
	events = newEvents ? newEvents : &noEvents;
}

ServerStatus ClientConnection::status() const
{
	return currentStatus;
}

bool ClientConnection::gameBuildDiffers() const
{
	return buildDiffers;
}

void ClientConnection::setStatus(ServerStatus newStatus)
{
	if (newStatus == currentStatus)
		return;
	currentStatus = newStatus;
	events->onStatus(newStatus);
}

ServerStatus ClientConnection::statusWithoutData() const
{
	return server.hasOffsets() ? ServerStatus::NoGame : ServerStatus::NoOffsets;
}

void ClientConnection::showNoClient()
{
	setStatus(server.isListening() ? ServerStatus::Listening : ServerStatus::PortClosed);
	events->onCharacter("", "");
}

void ClientConnection::listenerChanged()
{
	// A connected client stays connected
	if (currentStatus == ServerStatus::Starting || currentStatus == ServerStatus::PortClosed || currentStatus == ServerStatus::Listening)
		showNoClient();
}

void ClientConnection::handleSocketMessage(LPARAM lParam)
{
	// The other half of lParam is an error code. If the connection was lost, it
	// says why, so don't compare lParam as a whole.
	switch (WSAGETSELECTEVENT(lParam))
	{
		case FD_ACCEPT:
			accept();
			break;
		case FD_READ:
			read();
			break;
		case FD_WRITE:
			write();
			break;
		case FD_CLOSE:
			disconnect();
			break;
	}
}

void ClientConnection::accept()
{
	if (reader.getCurrentPID() == 0)
		reader.openFirstProcess("eqgame", false);

	server.closeClientSocket();
	server.openClientSocket();

	lastDataTick = GetTickCount64();
	checkDelay	 = 0;
	setStatus(reader.getCurrentPID() != 0 && server.hasOffsets() ? ServerStatus::Connected : statusWithoutData());
	checkGameBuild();
}

void ClientConnection::read()
{
	if (reader.isValid() && server.hasOffsets())
	{
		checkDelay	 = 0;
		lastDataTick = GetTickCount64();
		setStatus(ServerStatus::Connected);
	}
	else
	{
		setStatus(statusWithoutData());
		checkDelay = (checkDelay + 1) % 10;
		if (checkDelay == 2 && !reader.isValid() && !reader.openFirstProcess("eqgame", false))
			events->onCharacter("", "");
	}

	if (server.processReceivedData(&reader))
		disconnect();

	// The client may have switched to another game process
	checkGameBuild();
}

// There is room to send the rest of a reply
void ClientConnection::write()
{
	if (!server.hasPendingOutput())
		return;

	// Once it is all out, pick up a request that arrived in the meantime
	if (!server.flushPendingOutput() || (!server.hasPendingOutput() && server.processReceivedData(&reader)))
		disconnect();
}

void ClientConnection::disconnect()
{
	server.closeClientSocket();
	showNoClient();
}

void ClientConnection::checkStale(ULONGLONG now)
{
	if (currentStatus == ServerStatus::Connected && now > lastDataTick + kStaleAfterMs)
		setStatus(ServerStatus::Stale);
}

void ClientConnection::checkGameBuild()
{
	DWORD pid = reader.getCurrentPID();
	if (pid == 0 || pid == checkedPID || !server.hasOffsets())
		return;
	checkedPID = pid;

	string path = reader.getCurrentExePath();
	EQGameScanner game;
	game.setExe(path.c_str());
	string hash = game.computeClientHash();

	buildDiffers   = !ini.offsetsMatchBuild(hash);
	bool firstTime = buildDiffers && hash != reportedHash;
	if (firstTime)
		reportedHash = hash;
	events->onGameBuild(buildDiffers, path, firstTime);

	if (buildDiffers)
		events->onLog("The offsets are for another build than " + path + ". Run both Offset Finder scans.");
}

void ClientConnection::recheckGameBuild()
{
	checkedPID	 = 0;
	buildDiffers = false;
	events->onGameBuild(false, "", false);
	checkGameBuild();
}
