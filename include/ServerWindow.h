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

#include "ServerEvents.h"

// Shows what the server reports in the server window
class ServerWindow : public ServerEvents
{
public:
	// Until this is called, the events are ignored, except for errors
	void setDialog(HWND newDialog);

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

private:
	void setText(int control, const string& text);

	HWND dialog = NULL;

	// Backing text for the log pane (IDC_LOG_EDIT). Kept in memory and pushed
	// via SetWindowText on each update rather than incremental EM_REPLACESEL
	// inserts, which showed repaint/ghosting glitches on a plain EDIT control.
	string logBuffer;
};
