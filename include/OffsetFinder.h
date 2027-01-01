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

#include "EQGameScanner.h"
#include "IniReader.h"
#include "NetworkServer.h"
#include "ServerController.h"

// The window that scans EQgame.exe for the offsets
class OffsetFinder
{
public:
	OffsetFinder(NetworkServer& server, IniReader& ini, ServerController& controller);

	OffsetFinder(const OffsetFinder&)			 = delete;
	OffsetFinder& operator=(const OffsetFinder&) = delete;

	// Returns when the user closes the window
	void show(HWND owner);

	// Which EQgame.exe to scan. If this was never called, show looks for one.
	void setGame(const string& path);

private:
	static INT_PTR CALLBACK dialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);

	void init(HWND hDlg);
	void browse(HWND hDlg);
	void scan(HWND hDlg, bool primary);

	NetworkServer& server;
	IniReader& ini;
	ServerController& controller;

	EQGameScanner scanner;
	string gamePath;
};
