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

#include "ServerController.h"

ServerController::ServerController(NetworkServer& server, ClientConnection& connection, IniReader& ini, const StartupOptions& options) :
	server(server),
	connection(connection),
	ini(ini),
	options(options)
{
}

void ServerController::setEvents(ServerEvents* newEvents)
{
	events = newEvents ? newEvents : &noEvents;
}

void ServerController::openIniFiles()
{
	ini.openFile(options.offsetsFile);
	ini.openConfigFile(options.configFile);
	ini.openOffsetsFile(options.patternsFile);
}

bool ServerController::openListener()
{
	bool opened = server.openListenerSocket(false);
	connection.listenerChanged();
	return opened;
}

bool ServerController::start()
{
	events->onLog("Offsets file: " + options.offsetsFile);
	events->onLog("Settings file: " + options.configFile);
	server.init(&ini);

	bool opened = openListener();
	if (!server.hasOffsets())
		events->onLog("No offsets in " + options.offsetsFile + ". Run both Offset Finder scans.");
	return opened;
}

bool ServerController::applyIniFiles()
{
	UINT oldPort = server.getPort();
	server.init(&ini);
	UINT newPort = server.getPort();

	bool portUsable = newPort == oldPort || NetworkServer::isPortAvailable(newPort);
	if (!portUsable)
	{
		server.setPort(oldPort);
		events->onLog("Port " + to_string(newPort) + " can't be used, still using " + to_string(oldPort) + ". Another program has it, or Windows reserves it.");
	}

	server.closeListenerSocket();
	openListener();
	return portUsable;
}

void ServerController::reload()
{
	openIniFiles();
	bool portApplied = applyIniFiles();
	connection.recheckGameBuild();

	if (!server.isListening())
		events->onLog("Reload: config reloaded, but the listener failed to reopen (check the port)");
	else if (!portApplied)
		events->onLog("Reload: offsets reloaded, but the port was not changed");
	else if (!server.hasOffsets())
		events->onLog("Reload: no offsets in " + options.offsetsFile + ". Run both Offset Finder scans.");
	else
		events->onLog("Reload: offsets and config reloaded successfully");
}

string ServerController::changePort(UINT newPort)
{
	if (newPort < 1 || newPort > 65535)
		return "Enter a number from 1 to 65535.";

	// The same port can be tried again if it could not be opened before
	bool open = newPort != server.getPort() || !server.isListening();
	if (open && !NetworkServer::isPortAvailable(newPort))
		return "Port " + to_string(newPort) + " can't be used. Another program has it, or Windows reserves it. Choose another one.";

	if (!ini.writePort(newPort))
		return "The port could not be saved in " + options.configFile;

	if (open)
	{
		server.setPort(newPort);
		server.closeListenerSocket();
		if (!openListener())
			return "Port " + to_string(newPort) + " was saved, but it could not be opened. Try again, or choose another one.";
	}
	events->onLog("Port " + to_string(newPort) + " saved in " + options.configFile + ". Set the same port in the MySEQ client.");
	return "";
}

string ServerController::patchText() const
{
	if (!server.hasOffsets())
		return "None - run the Offset Finder";
	return ini.GetPatchDisplay() + (connection.gameBuildDiffers() ? " - not the running build" : "");
}

OffsetCheck ServerController::checkGame(const string& scannedHash)
{
	MemReader game;
	return CheckRunningGame(&game, &ini, scannedHash);
}

ScanReport ServerController::finishScan(const ScanResult& result)
{
	ScanReport report;
	if (!result.fileFound)
	{
		report.text	  = result.text();
		report.status = "Scan failed - see the log above for details.";
		return report;
	}

	// The primary scan writes the patch date even if no offset changed
	ini.openFile(options.offsetsFile);

	const bool written = result.count(ScannedOffset::State::Written) > 0;
	if (written)
		applyIniFiles();
	connection.recheckGameBuild();

	OffsetCheck distances = CheckOffsetDistances(&ini);
	OffsetCheck live;
	if (server.hasOffsets() && ini.offsetsMatchBuild(result.clientHash))
		live = checkGame(result.clientHash);
	else
		live.text = "Not checked yet. Run the other scan too.\r\n";

	if (distances.problems > 0)
		report.text = "[Warning]\r\n" + distances.text + "\r\n";
	report.text += "[Values in the game]\r\n" + live.text + "\r\n" + result.text();

	if (!server.hasOffsets())
		report.status = "Offsets are still missing. Run both scans, and check the log above for \"Not Found\".";
	else if (distances.problems + live.problems > 0)
		report.status = "Some offsets may be wrong. See the top of the log above for details.";
	else if (result.count(ScannedOffset::State::NotFound) > 0)
		report.status = "Some offsets were not found and may be out of date. See the log above for details.";
	else if (!ini.offsetsMatchBuild(ini.clientHash))
		report.status = "Saved. Now run the other scan too, because its offsets are for another game build.";
	else if (written)
		report.status = "Changed offsets written to the ini file and reloaded.";
	else
		report.status = "No offsets changed - nothing written. See the log above for details.";
	return report;
}
