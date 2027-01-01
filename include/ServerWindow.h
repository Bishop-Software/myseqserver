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
#include "IniReader.h"
#include "NetworkServer.h"
#include "OffsetFinder.h"
#include "ServerController.h"
#include "ServerEvents.h"
#include "StartupOptions.h"
#include "UpdateCheck.h"

#include <ShellAPI.h>

// The server window and its tray icon. Shows what the server reports.
class ServerWindow : public ServerEvents
{
public:
	ServerWindow(NetworkServer& server, ClientConnection& connection, ServerController& controller, IniReader& ini, const StartupOptions& options, OffsetFinder& offsetFinder);

	ServerWindow(const ServerWindow&)			 = delete;
	ServerWindow& operator=(const ServerWindow&) = delete;

	// Creates the window, but does not show it yet. Until this is called, the
	// events are ignored, except for errors.
	bool create(HWND owner);

	// Shows the window or the tray icon, once the server has started. Opens the
	// Offset Finder if there are no offsets.
	void showStarted();

	void removeTrayIcon();

	HWND handle() const;

	// Adds a line with the time to the log pane, and removes the oldest lines
	// once there are a couple hundred
	void onLog(const string& message) override;

	void onError(const string& title, const string& text) override;

	void onListening(const string& address, UINT port) override;

	void onOffset(int type, QWORD value) override;

	void onCharacter(const string& zone, const string& name) override;

	void onSpawnCounts(int npcs, int players, int corpses) override;

	void onItemCount(int items) override;

	void onStatus(ServerStatus status) override;

	// Shows whether the offsets are for the game that is running, and offers a scan if not
	void onGameBuild(bool differs, const string& path, bool firstTime) override;

private:
	static INT_PTR CALLBACK dialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);

	INT_PTR handleMessage(UINT message, WPARAM wParam, LPARAM lParam);
	void init();
	void command(int id);
	void quit();

	// The color of a label, or its background for the log pane
	INT_PTR labelColor(HDC hdc, HWND label);

	void setText(int control, const string& text);
	void showPatch();
	void showTheme(ColorTheme theme);
	void offerScan();
	void editOffsets();
	void openDebugConsole();

	// Asks in the background, and adds the new version to the menu if there is one
	void lookForNewVersion();
	void showNewVersion(const UpdateResult& result);
	void openReleasePage();

	void minimize();
	void restore();
	void createTrayIcon();
	void showTrayMenu();
	void checkStartMinimized();

	NetworkServer& server;
	ClientConnection& connection;
	ServerController& controller;
	IniReader& ini;
	const StartupOptions& options;
	OffsetFinder& offsetFinder;

	HWND dialog = NULL;

	// Bold variant of the dialog's font, for its section headers
	HFONT headerFont = NULL;

	HMENU trayMenu			= NULL;
	NOTIFYICONDATA trayIcon = {};
	UINT taskbarCreated		= 0; // sent when the taskbar restarts, which removes the tray icon

	string newVersion; // empty if there is none, or not known yet

	HANDLE notepad = NULL; // the one that Edit Offsets opened

	// Backing text for the log pane (IDC_LOG_EDIT). Kept in memory and pushed
	// via SetWindowText on each update rather than incremental EM_REPLACESEL
	// inserts, which showed repaint/ghosting glitches on a plain EDIT control.
	string logBuffer;
};
