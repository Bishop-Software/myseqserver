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

#include "stdafx.h"

#include "ClientConnection.h"
#include "Debugger.h"
#include "IniReader.h"
#include "MemReader.h"
#include "NetworkServer.h"
#include "OffsetFinder.h"
#include "ServerController.h"
#include "ServerService.h"
#include "ServerWindow.h"
#include "StartupOptions.h"
#include "Theme.h"
#include "resource.h"

#include <process.h>
#include <iostream>

using namespace std;

namespace
{
const UINT kSocketMessage = 1045; // see NetworkServer::openListenerSocket

// The ini files, and what the command line asks for
StartupOptions options;

// Whether this process is the Debug Console instead of a server
bool debug_mode = false;

IniReader iniReader;
MemReader memReader;
NetworkServer netServer;
Debugger debugger;

ClientConnection connection(netServer, memReader, iniReader);
ServerController controller(netServer, connection, iniReader, options);
OffsetFinder offsetFinder(netServer, iniReader, controller);
ServerWindow serverWindow(netServer, connection, controller, iniReader, options, offsetFinder);

// The hidden main window, which gets the messages of the sockets
LRESULT CALLBACK MainWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	switch (message)
	{
		case kSocketMessage:
			if (WSAGETSELECTEVENT(lParam) == FD_ACCEPT)
				MessageBeep(MB_OK);
			else if (WSAGETSELECTEVENT(lParam) == FD_CLOSE)
				MessageBeep(MB_ICONERROR);

			connection.handleSocketMessage(lParam);
			return 0;
		case WM_DESTROY:
			PostQuitMessage(0);
			return 0;
	}
	return DefWindowProc(window, message, wParam, lParam);
}

HWND CreateMainWindow(HINSTANCE instance)
{
	TCHAR title[100]	 = "";
	TCHAR className[100] = "";
	LoadString(instance, IDS_APP_TITLE, title, sizeof(title));
	LoadString(instance, IDC_MYSEQSERVER, className, sizeof(className));

	WNDCLASSEX windowClass	  = {sizeof(windowClass)};
	windowClass.lpfnWndProc	  = MainWindowProc;
	windowClass.hInstance	  = instance;
	windowClass.hIcon		  = LoadIcon(instance, MAKEINTRESOURCE(IDI_MYSEQSERVER));
	windowClass.hIconSm		  = windowClass.hIcon;
	windowClass.hCursor		  = LoadCursor(NULL, IDC_ARROW);
	windowClass.lpszClassName = className;
	RegisterClassEx(&windowClass);

	HWND window = CreateWindow(className, title, WS_OVERLAPPED, CW_USEDEFAULT, CW_USEDEFAULT, 300, 250, NULL, NULL, instance, NULL);

	// The first ShowWindow of a process can ignore its argument, so don't leave that to the server window
	if (window)
		ShowWindow(window, SW_HIDE);
	return window;
}

void OpenConsole(HINSTANCE instance)
{
	AllocConsole();
	// Redirect the streams to the console
	FILE* stream;
	freopen_s(&stream, "CON", "w", stdout);
	std::cout.clear();
	freopen_s(&stream, "CON", "r", stdin);
	std::cin.clear();
	ios::sync_with_stdio();

	Sleep(100);

	HWND console = GetConsoleWindow();
	HICON icon	 = LoadIcon(instance, MAKEINTRESOURCE(IDI_MYSEQSERVER));
	SendMessage(console, WM_SETICON, ICON_SMALL, (LPARAM)icon);
	SendMessage(console, WM_SETICON, ICON_BIG, (LPARAM)icon);

	// The title is the name of the executable
	TCHAR path[MAX_PATH + 1] = "";
	GetModuleFileName(NULL, path, MAX_PATH);
	string exe = path;
	SetWindowText(console, exe.substr(exe.find_last_of("\\/") + 1).c_str());
}

// Entry point for a second instance of this exe launched in debug mode (see
// MYSEQ_DEBUG_CONSOLE in WinMain), run on its own thread while the main
// thread pumps the hidden window's message loop. Exits this whole (separate)
// process when the REPL ends — closing the console window itself is enough
// to do that, since there's no server or GUI dialog in this process to keep alive.
void DoDebugLoop(void*)
{
	debugger.enterDebugLoop(&memReader, &iniReader);

	ShowWindow(GetConsoleWindow(), SW_HIDE);

	ExitProcess(3);
}

int RunMessageLoop(HINSTANCE instance)
{
	HACCEL accelerators = LoadAccelerators(instance, MAKEINTRESOURCE(IDC_MYSEQSERVER));

	MSG msg = {};
	while (GetMessage(&msg, NULL, 0, 0) > 0)
	{
		HWND dialog = serverWindow.handle();
		if (!dialog || (!TranslateAccelerator(msg.hwnd, accelerators, &msg) && !IsDialogMessage(dialog, &msg)))
		{
			TranslateMessage(&msg);
			DispatchMessage(&msg);
		}
	}
	return (int)msg.wParam;
}
} // namespace

int APIENTRY _tWinMain(_In_ HINSTANCE hInstance,
	_In_opt_ HINSTANCE,
	_In_ LPTSTR,
	_In_ int)
{
	// Without this, Windows treats the process as DPI-unaware and bitmap-
	// stretches the whole window on a scaled display, which renders small
	// multiline text (e.g. the server dialog's log pane) as garbled/
	// overlapping. Per-Monitor-V2 is the modern default (Windows 10 1703+).
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

	const vector<string> args(__argv + 1, __argv + __argc);
	options = readStartupOptions(args, getStartupFolders());

	// Not a documented command-line option — set internally by the Tools >
	// Debug Console menu item when it launches a second instance of this exe,
	// so that instance runs as a standalone debug console instead of a server.
	char* debugConsoleEnv	  = NULL;
	size_t debugConsoleEnvLen = 0;
	_dupenv_s(&debugConsoleEnv, &debugConsoleEnvLen, "MYSEQ_DEBUG_CONSOLE");
	debug_mode = (debugConsoleEnv != NULL);
	free(debugConsoleEnv);

	switch (options.mode)
	{
		case StartupOptions::Mode::Server:
			break;
		case StartupOptions::Mode::Service:
			RunServerService(options, iniReader, memReader, netServer);
			return 0;
		case StartupOptions::Mode::InstallService:
			if (InstallServerService(options.configFile))
				MessageBox(NULL, "MySEQ Open Services Installed Sucessfully", "MySEQ Open Service Installer", 0);
			else
				MessageBox(NULL, "Error Installing MySEQ Open Services", "MySEQ Open Service Installer", 0);
			return 0;
		case StartupOptions::Mode::RemoveService:
			if (RemoveServerService())
				MessageBox(NULL, "MySEQ Open Services UnInstalled Sucessfully", "MySEQ Open Service Uninstaller", 0);
			else
				MessageBox(NULL, "Error UnInstalling MySEQ Open Services", "MySEQ Open Service Uninstaller", 0);
			return 0;
		case StartupOptions::Mode::Unknown:
			string usage = "Unknown option: " + args[0] + "\n\nOptions:\n-f <file>\tUse another file instead of myseqserver.ini\n-i\tInstall the server as a Windows service\n-d\tRemove the service";
			MessageBox(NULL, usage.c_str(), "MySEQ Server", MB_OK | MB_ICONERROR);
			return 1;
	}

	controller.openIniFiles();
	SetTheme(iniReader.readTheme());

	netServer.hwnd = CreateMainWindow(hInstance);
	if (!netServer.hwnd)
		return 0;
	if (debug_mode)
		OpenConsole(hInstance);
	else if (!serverWindow.create(netServer.hwnd))
		return 0;

	if (debug_mode)
	{
		cout << "========================" << endl
			 << " MySEQ Server Debug Mode" << endl
			 << "========================" << endl
			 << endl;
	}
	else
	{
		cout << "========================" << endl
			 << "   MySEQServer v3.3.0   " << endl
			 << "========================" << endl
			 << endl
			 << "This software is covered under the GNU Public License (GPL)" << endl
			 << "Copyright MySEQ Project 2003-2013" << endl
			 << endl;
	}

	// Debug priviledges allow us to peek inside the EQ process.
	memReader.enableDebugPrivileges();

	if (debug_mode)
	{
		memReader.openFirstProcess("eqgame");
		_beginthread(DoDebugLoop, 0, NULL);
		return RunMessageLoop(hInstance);
	}

	netServer.setEvents(&serverWindow);
	connection.setEvents(&serverWindow);
	controller.setEvents(&serverWindow);

	int result = 0;
	if (controller.start())
	{
		serverWindow.showStarted();
		result = RunMessageLoop(hInstance);
	}

	netServer.closeClientSocket();
	netServer.closeListenerSocket();
	WSACleanup();
	return result;
}
