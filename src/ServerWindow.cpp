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

#include "ServerWindow.h"

#include "NetworkServer.h"
#include "Theme.h"
#include "resource.h"

void ServerWindow::setDialog(HWND newDialog)
{
	dialog = newDialog;
}

void ServerWindow::setText(int control, const string& text)
{
	if (dialog)
		SetDlgItemText(dialog, control, text.c_str());
}

void ServerWindow::onLog(const string& message)
{
	if (!dialog)
		return;

	HWND hEdit = GetDlgItem(dialog, IDC_LOG_EDIT);
	if (!hEdit)
		return;

	SYSTEMTIME st;
	GetLocalTime(&st);
	char buffer[512];
	sprintf_s(buffer, "[%02d:%02d:%02d] %s\r\n", st.wHour, st.wMinute, st.wSecond, message.c_str());

	logBuffer += buffer;

	// Trim the oldest 50 lines once we hit 200, so the buffer (and the edit
	// control's text length) stays bounded during a long-running session.
	int lineCount = 0;
	for (char c : logBuffer)
		if (c == '\n')
			lineCount++;

	if (lineCount > 200)
	{
		size_t cutAt = 0;
		for (int i = 0; i < 50; i++)
		{
			size_t nl = logBuffer.find('\n', cutAt);
			if (nl == string::npos)
				break;
			cutAt = nl + 1;
		}
		logBuffer.erase(0, cutAt);
	}

	// Rewrite the whole control on each update rather than doing an
	// incremental EM_REPLACESEL insert - the incremental approach showed
	// repaint/ghosting glitches (old and new lines visually overlapping) on
	// a plain EDIT control, while a full SetWindowText always repaints
	// cleanly. The log is small (<=200 lines), so the extra cost is trivial.
	SetWindowText(hEdit, logBuffer.c_str());

	int textLen = GetWindowTextLength(hEdit);
	SendMessage(hEdit, EM_SETSEL, (WPARAM)textLen, (LPARAM)textLen);
	SendMessage(hEdit, EM_SCROLLCARET, 0, 0);
}
void ServerWindow::onError(const string& title, const string& text)
{
	ShowMessage(NULL, text, title, MB_OK | MB_TOPMOST | MB_ICONERROR);
}

void ServerWindow::onListening(const string& address, UINT port)
{
	setText(IDC_TEXT_PORT, to_string(port));
	setText(IDC_TEXT_PRIMARY, address);
}

void ServerWindow::onOffset(int type, QWORD value)
{
	int control = 0;
	switch (type)
	{
		case NetworkServer::OT_spawnlist:
			control = IDC_TEXT_SPAWNHEADER;
			break;
		case NetworkServer::OT_self:
			control = IDC_TEXT_CHARINFO;
			break;
		case NetworkServer::OT_target:
			control = IDC_TEXT_TARGETADDR;
			break;
		case NetworkServer::OT_zonename:
			control = IDC_TEXT_ZONEADDR;
			break;
		case NetworkServer::OT_ground:
			control = IDC_ITEMSADDR;
			break;
		case NetworkServer::OT_world:
			control = IDC_TEXT_WORLDADDR;
			break;
		default:
			return;
	}

	char text[32];
	sprintf_s(text, "0x%llx", value);
	setText(control, text);
}

void ServerWindow::onCharacter(const string& zone, const string& name)
{
	setText(IDC_TEXT_ZONE, zone);
	setText(IDC_TEXT_NAME, name);
}

void ServerWindow::onSpawnCounts(int npcs, int players, int corpses)
{
	setText(IDC_TEXT_SPAWNS, to_string(npcs));
	setText(IDC_TEXT_SPAWNS2, to_string(players));
	setText(IDC_TEXT_SPAWNS3, to_string(corpses));
}

void ServerWindow::onItemCount(int items)
{
	setText(IDC_TEXT_ITEMS, to_string(items));
}

void ServerWindow::onStatus(ServerStatus status)
{
	const char* text = "";
	switch (status)
	{
		case ServerStatus::Starting:
			text = "Starting";
			break;
		case ServerStatus::PortClosed:
			text = "Port not open";
			break;
		case ServerStatus::Listening:
			text = "Listening";
			break;
		case ServerStatus::Connected:
			text = "Connected";
			break;
		case ServerStatus::NoGame:
			text = "Connected (no EQ)";
			break;
		case ServerStatus::NoOffsets:
			text = "No offsets";
			break;
		case ServerStatus::Stale:
			text = "Connected (stale)";
			break;
	}
	setText(IDC_TEXT_STATUS, text);
}
