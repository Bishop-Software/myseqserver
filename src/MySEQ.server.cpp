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

#include "MySEQ.server.h"
#include "OffsetCheck.h"
#include "ServerWindow.h"

#include <winsvc.h>
#include "time.h"
#include <ShellAPI.h>
#include <CommCtrl.h>
#include <process.h>
#include <iostream>
#include <CommDlg.h>
#include <io.h>
#include <ShlObj.h>

#include "EQGameScanner.h"

using namespace std;

// Credits:
//
// Code for minimizing to system tray gracefully borrowed from
// bobobobo's weblog http://bobobobo.wordpress.com
// which takes code from http://www.gidforums.com/t-5815.html
//
// Changing dialog extended style, so button for dialog shows in taskbar:
// Code taken from #Winprog FAQ http://winprog.org/faq

#define MAX_LOADSTRING 100

#define ID_TRAY_EXIT_CONTEXT_MENU_ITEM 3000
#define ID_TRAY_OPEN_CONTEXT_MENU_ITEM 3001
#define ID_TRAY_START_MINIMIZED_MENU_ITEM 3002
#define ID_TRAY_SEPARATOR_MENU_ITEM 3003
#define ID_TRAY_APP_ICON 6000
#define WM_TRAYICON (WM_USER + 1)
#define WM_OFFER_SCAN (WM_APP + 1)

// Status heartbeat: periodically checks whether a "Connected" client has
// gone quiet (no FD_READ in a while) despite the socket still being open,
// so the status text/color don't stay on stale green data indefinitely.
#define IDT_STATUS_HEARTBEAT 1
#define STATUS_HEARTBEAT_INTERVAL_MS 5000
#define STATUS_STALE_THRESHOLD_MS 15000

UINT WM_TASKBARCREATED = 0;

// #define _DEBUG_SERVICE

// Services Variables
LPCTSTR lpszServiceName		   = "MySEQServer";
LPCTSTR lpszServiceNameDisplay = "MySEQ Open";
SERVICE_STATUS m_ServiceStatus;
SERVICE_STATUS_HANDLE m_ServiceStatusHandle;

// background color
HBRUSH g_hbrBackground = GetSysColorBrush(COLOR_MENU);
bool bRunning;

// Bold variant of the server dialog's font, used for its section headers
// (created in ServerDialog's WM_INITDIALOG, freed on WM_DESTROY).
HFONT g_hHeaderFont = NULL;

// Global Variables:
HINSTANCE hInst; // current instance
bool running;

HWND h_Main			 = NULL;
HWND h_MySEQServer	 = NULL;
HWND h_EQGameScanner = NULL;
HWND h_MyConsole	 = NULL;
HWND h_NotePad		 = NULL;
HMENU g_menu;

TCHAR eqFileName[_MAX_PATH];
TCHAR eqFilePath[_MAX_PATH];
TCHAR eqExeName[_MAX_PATH];

STARTUPINFO siStartupInfo;
PROCESS_INFORMATION piProcessInfo;

NOTIFYICONDATA g_notifyIconData;

TCHAR szTitle[MAX_LOADSTRING];
TCHAR szWindowClass[MAX_LOADSTRING]; // the main window class name

int nClients = 0;

ServerWindow serverWindow;

// Result of the last CheckGameBuild
DWORD checkedPID	  = 0;
bool gameBuildDiffers = false;
string offeredHash; // the game build that a scan was last offered for

// Forward declarations of functions included in this code module:
ATOM MyRegisterClass(HINSTANCE hInstance);
BOOL InitInstance(HINSTANCE, int);
LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK ServerDialog(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK OffsetDialog(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK AboutDialog(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK PortDialog(HWND, UINT, WPARAM, LPARAM);

void DoDebugLoop(void*);

static void ShowPatch();
static bool ApplyIniFiles();
static void CheckGameBuild();
static void RecheckGameBuild();

// Services Functions
void WINAPI ServiceMain(DWORD argc, LPTSTR* argv);

void WINAPI ServiceCtrlHandler(DWORD Opcode);

BOOL InstallService();

BOOL DeleteService();

void WINAPI ServiceMain(DWORD, LPTSTR*)
{
	m_ServiceStatus.dwServiceType = SERVICE_WIN32;

	m_ServiceStatus.dwCurrentState = SERVICE_START_PENDING;

	m_ServiceStatus.dwControlsAccepted = SERVICE_ACCEPT_STOP;

	m_ServiceStatus.dwWin32ExitCode = 0;

	m_ServiceStatus.dwServiceSpecificExitCode = 0;

	m_ServiceStatus.dwCheckPoint = 0;

	m_ServiceStatus.dwWaitHint = 0;

	m_ServiceStatusHandle = RegisterServiceCtrlHandler(lpszServiceName, ServiceCtrlHandler);

	if (m_ServiceStatusHandle == (SERVICE_STATUS_HANDLE)0)
	{
		return;
	}

	m_ServiceStatus.dwCurrentState = SERVICE_RUNNING;

	m_ServiceStatus.dwCheckPoint = 0;

	m_ServiceStatus.dwWaitHint = 0;

	if (!SetServiceStatus(m_ServiceStatusHandle, &m_ServiceStatus))
	{
	}

	bRunning = true;

	while (bRunning)
	{
		// Start up service

		memReader.enableDebugPrivileges();

		iniReader.openFile(iniFile);
		iniReader.openConfigFile(configIniFile);
		iniReader.openOffsetsFile(patternsIniFile);

		netServer.init(&iniReader);

		netServer.closeListenerSocket();

		// A service will sit here on this step waiting for a client to connect.
		bRunning = netServer.openListenerSocket(true);
		if (!bRunning)
		{
			// Nobody can see an error message here, so let Windows show that the service stopped
			m_ServiceStatus.dwWin32ExitCode			  = ERROR_SERVICE_SPECIFIC_ERROR;
			m_ServiceStatus.dwServiceSpecificExitCode = 1;
			m_ServiceStatus.dwCurrentState			  = SERVICE_STOPPED;
			SetServiceStatus(m_ServiceStatusHandle, &m_ServiceStatus);
			return;
		}

		netServer.openClientSocket();

		// since we are non-blocking, for services, we will reload the ini
		// any new connection.  That way restarting services is not necessary
		// if the offsets are updated.

		iniReader.openFile(iniFile);

		iniReader.openConfigFile(configIniFile);

		iniReader.openOffsetsFile(patternsIniFile);

		netServer.init(&iniReader);

		if (netServer.hasOffsets() && memReader.openFirstProcess("eqgame"))
		{
			netServer.enterReceiveLoop(&memReader);
		}

		netServer.closeClientSocket();

		netServer.closeListenerSocket();

		WSACleanup();

		Sleep(3000);
	}

	return;
}

void WINAPI ServiceCtrlHandler(DWORD Opcode)
{
	switch (Opcode)

	{

		case SERVICE_CONTROL_PAUSE:

			m_ServiceStatus.dwCurrentState = SERVICE_PAUSED;

			break;

		case SERVICE_CONTROL_CONTINUE:

			m_ServiceStatus.dwCurrentState = SERVICE_RUNNING;

			break;

		case SERVICE_CONTROL_STOP:

			m_ServiceStatus.dwWin32ExitCode = 0;

			m_ServiceStatus.dwCurrentState = SERVICE_STOPPED;

			m_ServiceStatus.dwCheckPoint = 0;

			m_ServiceStatus.dwWaitHint = 0;

			SetServiceStatus(m_ServiceStatusHandle, &m_ServiceStatus);

			bRunning = false;

			break;

		case SERVICE_CONTROL_INTERROGATE:

			break;
	}

	return;
}

BOOL InstallService()
{
	SERVICE_DESCRIPTION sd;
	TCHAR szDesc[] = TEXT("This is the MySEQ Open Service for Everquest");
	SC_HANDLE schSCManager;
	SC_HANDLE schService;
	TCHAR ServiceAppPath[MAX_PATH + 1];

	GetModuleFileNameA(0, ServiceAppPath, MAX_PATH);

	// The service runs as another user, whose AppData folder is not the one with the settings
	string serviceCommand = "\"" + string(ServiceAppPath) + "\" -k \"" + configIniFile + "\"";

	schSCManager = OpenSCManager(NULL, NULL, SC_MANAGER_ALL_ACCESS);

	if (schSCManager == NULL)
	{

		return false;
	}
	LPCTSTR lpszBinaryPathName = serviceCommand.c_str();

	schService = CreateService(schSCManager, lpszServiceName,

		lpszServiceNameDisplay, // service name to display

		SERVICE_ALL_ACCESS, // desired access

		SERVICE_WIN32_OWN_PROCESS, // service type

		SERVICE_AUTO_START, // start type

		SERVICE_ERROR_NORMAL, // error control type

		lpszBinaryPathName, // service's binary

		NULL, // no load ordering group

		NULL, // no tag identifier

		NULL, // no dependencies

		NULL, // LocalSystem account

		NULL); // no password

	if (schService != NULL)
	{
		sd.lpDescription = szDesc;
		ChangeServiceConfig2(schService, SERVICE_CONFIG_DESCRIPTION, &sd);
	}

	if (schService == NULL)
	{
		return false;
	}

	CloseServiceHandle(schService);

	return true;
}

BOOL DeleteService()
{
	SC_HANDLE schSCManager;
	SC_HANDLE hService;

	schSCManager = OpenSCManager(NULL, NULL, SC_MANAGER_ALL_ACCESS);

	if (schSCManager == NULL)
		return false;

	hService = OpenService(schSCManager, lpszServiceName, SERVICE_ALL_ACCESS);

	if (hService == NULL)
		return false;

	if (DeleteService(hService) == 0)
		return false;

	if (CloseServiceHandle(hService) == 0)
		return false;

	return true;
}

// Entry Point for WinMain

int APIENTRY _tWinMain(_In_ HINSTANCE hInstance,
	_In_opt_ HINSTANCE hPrevInstance,
	_In_ LPTSTR lpCmdLine,
	_In_ int nCmdShow)
{
	UNREFERENCED_PARAMETER(hPrevInstance);
	UNREFERENCED_PARAMETER(lpCmdLine);

	// Without this, Windows treats the process as DPI-unaware and bitmap-
	// stretches the whole window on a scaled display, which renders small
	// multiline text (e.g. the server dialog's log pane) as garbled/
	// overlapping. Per-Monitor-V2 is the modern default (Windows 10 1703+).
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

	MSG msg = {};
	HACCEL hAccelTable;

	// This is trigger for re-creating system tray icon if taskbar is restarted while minimized
	WM_TASKBARCREATED = RegisterWindowMessageA("TaskbarCreated");
	server_status	  = 0;
	check_delay		  = 0;
	// Read command line parameters

	int argc	= 0;
	char** argv = NULL;

	argc = __argc;
	argv = __argv;

	ReadArgs(argc, argv);

	// Not a documented command-line option — set internally by the Tools >
	// Debug Console menu item when it launches a second instance of this exe,
	// so that instance runs as a standalone debug console instead of a server.
	char* debugConsoleEnv	  = NULL;
	size_t debugConsoleEnvLen = 0;
	_dupenv_s(&debugConsoleEnv, &debugConsoleEnvLen, "MYSEQ_DEBUG_CONSOLE");
	debug_mode = (debugConsoleEnv != NULL);
	free(debugConsoleEnv);

	string arg;

	if (argc > 1)
	{
		arg = argv[1];
		if (arg == "-i")
		{
			DeleteService();

			if (InstallService())
				MessageBox(NULL, "MySEQ Open Services Installed Sucessfully", "MySEQ Open Service Installer", 0);
			else
				MessageBox(NULL, "Error Installing MySEQ Open Services", "MySEQ Open Service Installer", 0);

			return 0;
		}

		if (arg == "-d")
		{
			if (DeleteService())
				MessageBox(NULL, "MySEQ Open Services UnInstalled Sucessfully", "MySEQ Open Service Uninstaller", 0);
			else
				MessageBox(NULL, "Error UnInstalling MySEQ Open Services", "MySEQ Open Service Uninstaller", 0);

			return 0;
		}

		if (arg == "-k")
		{
			static TCHAR serviceName[]			= TEXT("MySEQServer");
			SERVICE_TABLE_ENTRY DispatchTable[] = {{serviceName, ServiceMain}, {NULL, NULL}};

			StartServiceCtrlDispatcher(DispatchTable);

			return 0;
		}
	}

	if (argc > 1 && !services && !otherini)
	{
		string usage = "Unknown option: " + arg + "\n\nOptions:\n-f <file>\tUse another file instead of myseqserver.ini\n-i\tInstall the server as a Windows service\n-d\tRemove the service";
		MessageBox(NULL, usage.c_str(), "MySEQ Server", MB_OK | MB_ICONERROR);
		return 1;
	}

	// Initialize global strings
	LoadString(hInstance, IDS_APP_TITLE, szTitle, MAX_LOADSTRING);
	LoadString(hInstance, IDC_MYSEQSERVER, szWindowClass, MAX_LOADSTRING);
	MyRegisterClass(hInstance);

	// Perform application initialization:
	if (!InitInstance(hInstance, nCmdShow))
	{
		return FALSE;
	}

	if (debug_mode)
	{
		cout << "========================" << endl
			 << " MySEQ Server Debug Mode" << endl
			 << "========================" << endl
			 << endl;
	}
	else if (!services)
	{
		cout << "========================" << endl
			 << "   MySEQServer v3.2.0   " << endl
			 << "========================" << endl
			 << endl
			 << "This software is covered under the GNU Public License (GPL)" << endl
			 << "Copyright MySEQ Project 2003-2013" << endl
			 << endl;
	}

	// Debug priviledges allow us to peek inside the EQ process.
	memReader.enableDebugPrivileges();

	iniReader.openFile(iniFile);

	iniReader.openConfigFile(configIniFile);

	iniReader.openOffsetsFile(patternsIniFile);

	netServer.hwnd = h_Main;

	serverWindow.setDialog(h_MySEQServer);
	netServer.setEvents(&serverWindow);

	if (!debug_mode)
	{
		serverWindow.onLog("Offsets file: " + string(iniFile));
		serverWindow.onLog("Settings file: " + string(configIniFile));
		netServer.init(&iniReader);

		running		  = netServer.openListenerSocket(false);
		server_status = 1;
		if (h_MySEQServer)
		{
			ShowPatch();
			SetDlgItemText(h_MySEQServer, IDC_TEXT_STATUS, "Listening");
			SetDlgItemText(h_MySEQServer, IDC_TEXT_ZONE, "");
			SetDlgItemText(h_MySEQServer, IDC_TEXT_NAME, "");
		}

		if (!netServer.hasOffsets())
		{
			cout << "MySEQServer: No offsets in " << iniFile << endl;
			serverWindow.onLog("No offsets in " + string(iniFile) + ". Run both Offset Finder scans.");
			Restore();
			// Opens the Offset Finder once the message loop runs
			if (h_MySEQServer)
				PostMessage(h_MySEQServer, WM_COMMAND, MAKEWPARAM(IDC_BUTTON4, BN_CLICKED), 0);
		}
		else if (iniReader.GetStartMinimized())
		{
			Minimize();
		}
		else
		{
			Restore();
		}
	}

	hAccelTable = LoadAccelerators(hInst, MAKEINTRESOURCE(IDC_MYSEQSERVER));

	// debug runs the debug console in a new thread
	if (debug_mode)
	{
		memReader.openFirstProcess("eqgame");
		_beginthread(DoDebugLoop, 0, NULL);
	}
	// Main message loop:
	while (running)
	{
		GetMessage(&msg, NULL, 0, 0);
		if (h_MySEQServer)
		{
			if (!TranslateAccelerator(msg.hwnd, hAccelTable, &msg) && !IsDialogMessage(h_MySEQServer, &msg))
			{
				TranslateMessage(&msg);
				DispatchMessage(&msg);
			}
		}
	}

	// debug never opens a listener socket
	if (!debug_mode)
	{
		netServer.closeClientSocket();

		netServer.closeListenerSocket();

		WSACleanup();
	}

	if (h_MySEQServer)
	{
		if (!IsWindowVisible(h_MySEQServer))
		{
			Shell_NotifyIcon(NIM_DELETE, &g_notifyIconData);
		}
	}

	return (int)msg.wParam;
}

//
//  FUNCTION: MyRegisterClass()
//
//  PURPOSE: Registers the window class.
//
//  COMMENTS:
//
//    This function and its usage are only necessary if you want this code
//    to be compatible with Win32 systems prior to the 'RegisterClassEx'
//    function that was added to Windows 95. It is important to call this function
//    so that the application will get 'well formed' small icons associated
//    with it.
//
ATOM MyRegisterClass(HINSTANCE hInstance)
{
	WNDCLASSEX wcex;

	wcex.cbSize = sizeof(WNDCLASSEX);

	wcex.style		   = CS_HREDRAW | CS_VREDRAW;
	wcex.lpfnWndProc   = WndProc;
	wcex.cbClsExtra	   = 0;
	wcex.cbWndExtra	   = 0;
	wcex.hInstance	   = hInstance;
	wcex.hIcon		   = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_MYSEQSERVER));
	wcex.hCursor	   = LoadCursor(NULL, IDC_ARROW);
	wcex.hbrBackground = (HBRUSH)(COLOR_WINDOW);
	wcex.lpszMenuName  = NULL;
	wcex.lpszClassName = szWindowClass;
	wcex.hIconSm	   = LoadIcon(wcex.hInstance, MAKEINTRESOURCE(IDI_MYSEQSERVER));
	return RegisterClassEx(&wcex);
}

//
//   FUNCTION: InitInstance(HINSTANCE, int)
//
//   PURPOSE: Saves instance handle and creates main window
//
//   COMMENTS:
//
//        In this function, we save the instance handle in a global variable and
//        create and display the main program window.
//
BOOL InitInstance(HINSTANCE hInstance, int)
{
	HWND hWnd;
	hInst = hInstance; // Store instance handle in our global variable

	// For the links in the About window
	INITCOMMONCONTROLSEX links = {sizeof(links), ICC_LINK_CLASS};
	InitCommonControlsEx(&links);

#define WS_SERVERWINDOW (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_BORDER | \
						 WS_MINIMIZEBOX)

	// This is the main window for the application.  We might add stuff to it later.  But not now.
	hWnd = CreateWindow(szWindowClass, szTitle, WS_SERVERWINDOW,
		CW_USEDEFAULT, CW_USEDEFAULT, 300, 250, NULL, NULL, hInstance, NULL);

	if (!hWnd)
	{
		return FALSE;
	}

	h_Main = hWnd; // store global hwnd

	running = true;

	// We are running a modeless dialog attached to the parent main window which is hidden.
	// We use the main window for network communictions
	if (!debug_mode)
	{
		h_MySEQServer = CreateDialog(hInstance, MAKEINTRESOURCE(IDD_SERVERBOX), hWnd, ServerDialog);
	}

	// Set window style of dialog so it shows a button in task bar, with main window hidden.
	// When the dialog is minimized, i minimizes to the system tray.
	// Code taken from #Winprog FAQ (winprog.org/faq)
	DWORD dwStyle, dwNewStyle;
	SetLastError(0);
	dwStyle	   = GetWindowLong(h_MySEQServer, GWL_EXSTYLE);
	dwNewStyle = (dwStyle & (~WS_EX_TOOLWINDOW)) | WS_EX_APPWINDOW;
	SetWindowLong(h_MySEQServer, GWL_EXSTYLE, dwNewStyle);
	SetWindowPos(h_MySEQServer, NULL, 0, 0, 0, 0, SWP_NOZORDER | SWP_NOMOVE | SWP_NOSIZE);

	if (debug_mode)
	{
		AllocConsole();
		// Redirect the streams to the console
		FILE* stream;
		freopen_s(&stream, "CON", "w", stdout);
		std::cout.clear();
		freopen_s(&stream, "CON", "r", stdin);
		std::cin.clear();
		ios::sync_with_stdio();
	}

	// ShowWindow(h_MySEQServer, SW_SHOW);
	ShowWindow(hWnd, SW_HIDE);

	UpdateWindow(hWnd);

	Sleep(100);

	h_MyConsole = GetConsoleWindow();

	// set up system tray
	memset(&g_notifyIconData, 0, sizeof(NOTIFYICONDATA));

	g_notifyIconData.cbSize = sizeof(NOTIFYICONDATA);

	/////
	// Tie the NOTIFYICONDATA struct to our
	// global HWND (that will have been initialized
	// before calling this function)
	g_notifyIconData.hWnd = h_MySEQServer;
	// Now GIVE the NOTIFYICON.. the thing that
	// will sit in the system tray, an ID.
	g_notifyIconData.uID = ID_TRAY_APP_ICON;
	// The COMBINATION of HWND and uID form
	// a UNIQUE identifier for EACH ITEM in the
	// system tray.  Windows knows which application
	// each icon in the system tray belongs to
	// by the HWND parameter.
	/////

	/////
	// Set up flags.
	g_notifyIconData.uFlags = NIF_ICON |	// promise that the hIcon member WILL BE A VALID ICON!!
							  NIF_MESSAGE | // when someone clicks on the system tray icon,
							  // we want a WM_ type message to be sent to our WNDPROC
							  NIF_TIP; // we're gonna provide a tooltip as well, son.

	g_notifyIconData.uCallbackMessage = WM_TRAYICON;

	g_notifyIconData.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_MYSEQSERVER));

	// set the tooltip text.  must be LESS THAN 64 chars
	strcpy_s(g_notifyIconData.szTip, TEXT(szTitle));
	// IDS_APP_TITLE
	//  Set dialog window icon
	if (h_MySEQServer)
	{
		SendMessage(h_MySEQServer, WM_SETICON, ICON_SMALL, (LPARAM)LoadIcon(hInstance, MAKEINTRESOURCE(IDI_MYSEQSERVER)));
		SendMessage(h_MySEQServer, WM_SETICON, ICON_BIG, (LPARAM)LoadIcon(hInstance, MAKEINTRESOURCE(IDI_MYSEQSERVER)));

		// Set caption title to be executable name
		TCHAR AppPath[MAX_PATH + 1];
		GetModuleFileName(0, AppPath, MAX_PATH);
		string::size_type index = string(AppPath).find_last_of("\\/");
		string myfilename		= string(AppPath).substr(index + 1, string(AppPath).size()).c_str();
		LPCSTR thisfilename		= myfilename.c_str();
		SetWindowText(h_MySEQServer, thisfilename);
	}

	if (debug_mode)
	{
		SendMessage(h_MyConsole, WM_SETICON, ICON_SMALL, (LPARAM)LoadIcon(hInstance, MAKEINTRESOURCE(IDI_MYSEQSERVER)));
		SendMessage(h_MyConsole, WM_SETICON, ICON_BIG, (LPARAM)LoadIcon(hInstance, MAKEINTRESOURCE(IDI_MYSEQSERVER)));

		// Set caption title to be executable name
		TCHAR AppPath[MAX_PATH + 1];
		GetModuleFileName(0, AppPath, MAX_PATH);
		string::size_type index = string(AppPath).find_last_of("\\/");
		string myfilename		= string(AppPath).substr(index + 1, string(AppPath).size()).c_str();
		LPCSTR thisfilename		= myfilename.c_str();
		SetWindowText(h_MyConsole, thisfilename);
	}

	// Set up process info for starting a notepad edit session
	memset(&siStartupInfo, 0, sizeof(siStartupInfo));
	memset(&piProcessInfo, 0, sizeof(piProcessInfo));

	siStartupInfo.cb = sizeof(siStartupInfo);

	return TRUE;
}

//
//  FUNCTION: WndProc(HWND, UINT, WPARAM, LPARAM)
//
//  PURPOSE:  Processes messages for the main window.
//
//  WM_COMMAND	- process the application menu
//  WM_PAINT	- Paint the main window
//  WM_DESTROY	- post a quit message and return
//
//
LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	int wmId;
	PAINTSTRUCT ps;
	HDC hdc;

	if (message == WM_TASKBARCREATED && h_MySEQServer != NULL && !IsWindowVisible(h_MySEQServer))
	{
		Minimize();
		return 0;
	}

	switch (message)
	{
		// Winsock related message...
		case 1045:
			switch (lParam)
			{
				case FD_CONNECT: // Connected OK
					MessageBeep(MB_OK);
					fprintf(stdout, "New Connection Established.\n");
					netServer.closeClientSocket();

					break;

				case FD_CLOSE: // Lost connection
					MessageBeep(MB_ICONERROR);

					// Clean up
					netServer.closeClientSocket();
					// WSACleanup();
					server_status = 1;
					if (h_MySEQServer)
					{
						SetDlgItemText(h_MySEQServer, IDC_TEXT_STATUS, "Listening");
						SetDlgItemText(h_MySEQServer, IDC_TEXT_ZONE, "");
						SetDlgItemText(h_MySEQServer, IDC_TEXT_NAME, "");
					}

					fprintf(stdout, "Connection to MySEQ Client Lost.\n");
					break;

				case FD_READ: // Incoming data to receive
					if (memReader.isValid() && netServer.hasOffsets())
					{
						// we have a good eqgame.exe process
						check_delay	 = 0;
						lastDataTick = GetTickCount64();
						if (server_status != 2 && h_MySEQServer)
							SetDlgItemText(h_MySEQServer, IDC_TEXT_STATUS, "Connected");
						server_status = 2;
					}
					else
					{
						if (server_status != 1 && h_MySEQServer)
							SetDlgItemText(h_MySEQServer, IDC_TEXT_STATUS, netServer.hasOffsets() ? "Connected (no EQ)" : "No offsets");
						server_status = 1;
						check_delay	  = (check_delay + 1) % 10;
						if (check_delay == 2 && !memReader.isValid())
						{
							if (!memReader.openFirstProcess("eqgame", false))
							{
								if (h_MySEQServer)
								{
									SetDlgItemText(h_MySEQServer, IDC_TEXT_ZONE, _T(""));
									SetDlgItemText(h_MySEQServer, IDC_TEXT_NAME, _T(""));
								}
							}
						}
					}
					if (netServer.processReceivedData(&memReader) == true)
						netServer.closeClientSocket();
					// The client may have switched to another game process
					CheckGameBuild();
					break;

				case FD_WRITE: // Room to send the rest of a reply
					if (netServer.hasPendingOutput())
					{
						if (!netServer.flushPendingOutput())
							netServer.closeClientSocket();
						// Once it is all out, pick up a request that arrived in the meantime
						else if (!netServer.hasPendingOutput() && netServer.processReceivedData(&memReader))
							netServer.closeClientSocket();
					}
					break;

				case FD_ACCEPT: // Incoming Client Connection
				{
					MessageBeep(MB_OK);
					if (memReader.getCurrentPID() == 0)
						memReader.openFirstProcess("eqgame", false);
					netServer.closeClientSocket();
					netServer.openClientSocket();
					lastDataTick = GetTickCount64();
					if (memReader.getCurrentPID() == 0 || !netServer.hasOffsets())
						server_status = 1;
					else
						server_status = 2;
					if (h_MySEQServer)
					{
						SetDlgItemText(h_MySEQServer, IDC_TEXT_STATUS, server_status == 2 ? "Connected" : netServer.hasOffsets() ? "Connected (no EQ)"
																																 : "No offsets");
						check_delay = 0;
					}
					CheckGameBuild();
				}
				break;

				case 658833440: // Connection crashed
				{
					netServer.closeClientSocket();
					server_status = 1;
					if (h_MySEQServer)
					{
						SetDlgItemText(h_MySEQServer, IDC_TEXT_STATUS, "Listening");
						SetDlgItemText(h_MySEQServer, IDC_TEXT_ZONE, "");
						SetDlgItemText(h_MySEQServer, IDC_TEXT_NAME, "");
					}

					fprintf(stdout, "Connection to MySEQ Client Lost.\n");
				}
				break;
			}
			break;
		case WM_CREATE:
			// create the tray icon context menu
			g_menu = CreatePopupMenu();
			AppendMenu(g_menu, MF_STRING, ID_TRAY_START_MINIMIZED_MENU_ITEM, "Start Minimized");
			AppendMenu(g_menu, MF_SEPARATOR, ID_TRAY_SEPARATOR_MENU_ITEM, "");
			AppendMenu(g_menu, MF_STRING, ID_TRAY_OPEN_CONTEXT_MENU_ITEM, TEXT("Open Server"));
			AppendMenu(g_menu, MF_STRING, ID_TRAY_EXIT_CONTEXT_MENU_ITEM, TEXT("Exit MySEQ"));

			break;
		case WM_COMMAND:
			wmId = LOWORD(wParam);
			// Parse the menu selections:
			switch (wmId)
			{
				case IDM_ABOUT:
					// DialogBox(hInst, MAKEINTRESOURCE(IDD_SERVERBOX), hWnd, Server);
					break;
				case IDM_EXIT:
					DestroyWindow(hWnd);
					break;
				default:
					return DefWindowProc(hWnd, message, wParam, lParam);
			}
			break;
		case WM_PAINT:
			hdc = BeginPaint(hWnd, &ps);
			// TODO: Add any drawing code here...
			SetTextColor(hdc, GetSysColor(COLOR_MENUTEXT));
			TextOut(hdc, 10, 10, "Patch Date:", 11);
			// TextOut(hdc,10,30, "Offsets:", 8);
			// TextOut(hdc,10,50, "Port:", 5);
			// TextOut(hdc, 10,70, "Status:", 7);
			/// TextOut(hdc, 10,90, "Zone:", 5);
			// TextOut(hdc, 10,110,"Spawns:",7);
			// TextOut(hdc, 10,130,"Ground Items:",13);
			EndPaint(hWnd, &ps);
			break;

		case WM_CLOSE:
			DestroyWindow(hWnd);
			Shell_NotifyIcon(NIM_DELETE, &g_notifyIconData);
			//	Minimize() ;
			return 0;
			break;
		case WM_QUIT:
		case WM_DESTROY:
			running = false;
			FreeConsole();
			Shell_NotifyIcon(NIM_DELETE, &g_notifyIconData);
			PostQuitMessage(0);
			break;
		default:
			return DefWindowProc(hWnd, message, wParam, lParam);
	}
	return 0;
}

// Message handler for server dialog.
INT_PTR CALLBACK ServerDialog(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
	UNREFERENCED_PARAMETER(lParam);

	switch (message)
	{
		case WM_INITDIALOG:
			SetMenu(hDlg, LoadMenu(hInst, MAKEINTRESOURCE(IDC_MYSEQSERVER)));

			// Bold the section header labels that replaced the old GROUPBOX
			// frames, so they still read as section breaks without a drawn box.
			{
				HFONT hDlgFont = (HFONT)SendMessage(hDlg, WM_GETFONT, 0, 0);
				LOGFONT lf	   = {};
				if (hDlgFont && GetObject(hDlgFont, sizeof(lf), &lf))
				{
					lf.lfWeight	  = FW_BOLD;
					g_hHeaderFont = CreateFontIndirect(&lf);
					if (g_hHeaderFont)
					{
						SendDlgItemMessage(hDlg, IDC_HEADER_SERVER, WM_SETFONT, (WPARAM)g_hHeaderFont, TRUE);
						SendDlgItemMessage(hDlg, IDC_HEADER_OFFSETS, WM_SETFONT, (WPARAM)g_hHeaderFont, TRUE);
						SendDlgItemMessage(hDlg, IDC_HEADER_SPAWNS, WM_SETFONT, (WPARAM)g_hHeaderFont, TRUE);
						SendDlgItemMessage(hDlg, IDC_HEADER_LOG, WM_SETFONT, (WPARAM)g_hHeaderFont, TRUE);
					}
				}
			}

			SetTimer(hDlg, IDT_STATUS_HEARTBEAT, STATUS_HEARTBEAT_INTERVAL_MS, NULL);

			return (INT_PTR)TRUE;
		case WM_TIMER:
			if (wParam == IDT_STATUS_HEARTBEAT)
			{
				if (server_status == 2 && (GetTickCount64() - lastDataTick) > STATUS_STALE_THRESHOLD_MS)
				{
					server_status = 3;
					SetDlgItemText(hDlg, IDC_TEXT_STATUS, "Connected (stale)");
				}
			}
			break;
		case WM_DESTROY:
			KillTimer(hDlg, IDT_STATUS_HEARTBEAT);
			if (g_hHeaderFont)
			{
				DeleteObject(g_hHeaderFont);
				g_hHeaderFont = NULL;
			}
			break;
		case WM_CTLCOLORDLG:
			return (INT_PTR)g_hbrBackground;
		case WM_CTLCOLORSTATIC:
		{
			HDC hdcStatic = (HDC)wParam;

			// WM_CTLCOLORSTATIC also fires for read-only EDIT controls, not just
			// static labels. The transparent-background handling below is meant
			// for label text painted directly over the dialog background; on a
			// scrollable multiline edit control it leaves newly-exposed lines
			// un-erased when the control scrolls internally, so old and new text
			// visually overlap. Let the log pane fall through to default
			// (opaque) handling instead.
			if (GetDlgCtrlID((HWND)lParam) == IDC_LOG_EDIT)
				break;

			switch (GetDlgCtrlID((HWND)lParam))
			{
				case IDC_TEXT_PATCH:
					SetTextColor(hdcStatic, gameBuildDiffers ? RGB(200, 90, 0) : GetSysColor(COLOR_MENUTEXT));
					break;
				case IDC_TEXT_STATUS:
					if (server_status == 0) // Starting Up - Red
						SetTextColor(hdcStatic, RGB(255, 0, 0));
					else if (server_status == 1) // Listening - Blue
												 // or Connected and no eqgame.exe found
						SetTextColor(hdcStatic, RGB(0, 0, 255));
					else if (server_status == 3) // Connected but gone quiet - Orange
						SetTextColor(hdcStatic, RGB(255, 140, 0));
					else // connected with EQGame - Green
						SetTextColor(hdcStatic, RGB(0, 255, 0));
					break;
				default:
					SetTextColor(hdcStatic, GetSysColor(COLOR_MENUTEXT));
			}
			SetBkMode(hdcStatic, TRANSPARENT);
			return (INT_PTR)g_hbrBackground;
		}
		break;
		case WM_COMMAND:
			if (LOWORD(wParam) == IDCANCEL || LOWORD(wParam) == IDM_EXIT)
			{
				EndDialog(hDlg, LOWORD(wParam));
				running = false;
				FreeConsole();
				// Wakes the message loop, so that it sees that running is false
				PostQuitMessage(0);
				return (INT_PTR)FALSE;
			}
			if (LOWORD(wParam) == IDM_ABOUT)
			{
				DialogBox(hInst, MAKEINTRESOURCE(IDD_ABOUTBOX), hDlg, AboutDialog);
			}
			if (LOWORD(wParam) == IDM_DEBUG_CONSOLE)
			{
				// Launch a second instance of this exe in debug mode. A separate
				// process (rather than an in-process console) means closing its
				// window only ends that process — Windows won't touch this one —
				// with no special close-handling needed, and its own MemReader
				// attach can't collide with this server's.
				TCHAR appPath[MAX_PATH + 1];
				GetModuleFileName(NULL, appPath, MAX_PATH);

				_putenv_s("MYSEQ_DEBUG_CONSOLE", "1");

				STARTUPINFO debugStartupInfo;
				PROCESS_INFORMATION debugProcessInfo;
				memset(&debugStartupInfo, 0, sizeof(debugStartupInfo));
				memset(&debugProcessInfo, 0, sizeof(debugProcessInfo));
				debugStartupInfo.cb = sizeof(debugStartupInfo);

				BOOL launched = CreateProcess(appPath, NULL, 0, 0, FALSE, CREATE_DEFAULT_ERROR_MODE,
					0, 0, &debugStartupInfo, &debugProcessInfo);

				_putenv_s("MYSEQ_DEBUG_CONSOLE", "");

				if (launched)
				{
					CloseHandle(debugProcessInfo.hProcess);
					CloseHandle(debugProcessInfo.hThread);
				}
				else
				{
					serverWindow.onLog("Failed to launch debug console.");
				}
			}
			if (LOWORD(wParam) == IDC_BUTTON1)
			{
				// edit offsets
				DWORD dwStatus;
				GetExitCodeProcess(piProcessInfo.hProcess, &dwStatus);
				if (dwStatus != STILL_ACTIVE)
				{
					// Check in case notepad.exe not in C:\Windows
					TCHAR basePath[_MAX_PATH + 1];
					TCHAR notePad[MAX_PATH + 1];
					if (!GetWindowsDirectory(basePath, MAX_PATH))
						cout << "Windows directory lookup failed";
					strcpy_s(notePad, basePath);
					strcat_s(notePad, "\\NOTEPAD.exe");
					if (_access(notePad, 0) != 0)
					{
						strcpy_s(notePad, basePath);
						strcat_s(notePad, "\\System32\\NOTEPAD.exe");
						if (_access(notePad, 0) != 0)
						{
							strcpy_s(notePad, basePath);
							strcat_s(notePad, "\\SysWOW64\\NOTEPAD.exe");
						}
					}

					// we need to add a space in front of file opening, for command line
					TCHAR commandLine[MAX_PATH];
					strcpy_s(commandLine, " ");
					strcat_s(commandLine, iniFile);
					CreateProcess(notePad,
						commandLine,
						0,
						0,
						FALSE,
						CREATE_DEFAULT_ERROR_MODE,
						0, 0,
						&siStartupInfo,
						&piProcessInfo);
				}
			}
			if (LOWORD(wParam) == IDC_BUTTON2)
			{
				// reload offsets
				iniReader.openFile(iniFile);
				iniReader.openConfigFile(configIniFile);
				iniReader.openOffsetsFile(patternsIniFile);
				bool portApplied = ApplyIniFiles();

				RecheckGameBuild();

				if (!running)
					serverWindow.onLog("Reload: config reloaded, but the listener failed to reopen (check the port)");
				else if (!portApplied)
					serverWindow.onLog("Reload: offsets reloaded, but the port was not changed");
				else if (!netServer.hasOffsets())
					serverWindow.onLog("Reload: no offsets in " + string(iniFile) + ". Run both Offset Finder scans.");
				else
					serverWindow.onLog("Reload: offsets and config reloaded successfully");
			}
			if (LOWORD(wParam) == IDC_BUTTON3)
			{
				// list local IP Addresses
				netServer.listIPAddresses();
			}
			if (LOWORD(wParam) == IDC_BUTTON_PORT)
			{
				DialogBox(hInst, MAKEINTRESOURCE(IDD_PORT), hDlg, PortDialog);
			}
			if (LOWORD(wParam) == IDC_BUTTON4)
			{
				// show dialog for smart offset finder
				DialogBox(GetModuleHandle(NULL), MAKEINTRESOURCE(IDD_EQOFFSETSFINDER), h_MySEQServer, OffsetDialog);
			}
			break;

		case WM_SYSCOMMAND:
			switch (wParam & 0xFFF0)
			{
				case SC_MINIMIZE:
					Minimize();
					return (INT_PTR)TRUE;
				default:
					break;
			}
			break;

		case WM_CLOSE:
			// The X, Alt+F4 and Close in the window menu. Exit like File > Exit does:
			// only closing the window would leave the server running without one.
			SendMessage(hDlg, WM_COMMAND, IDM_EXIT, 0);
			return (INT_PTR)TRUE;

		case WM_OFFER_SCAN:
			// Not while another dialog is open, which may be the Offset Finder
			if (gameBuildDiffers && IsWindowEnabled(hDlg))
			{
				Restore();
				if (MessageBox(hDlg, "The offsets are for another build of EverQuest than the one that is running. The client may show wrong data or none.\n\nOpen the Offset Finder to scan the game for new offsets?", "MySEQ Server", MB_YESNO | MB_ICONWARNING) == IDYES)
					DialogBox(hInst, MAKEINTRESOURCE(IDD_EQOFFSETSFINDER), hDlg, OffsetDialog);
			}
			return (INT_PTR)TRUE;

		case WM_TRAYICON:
		{
			switch (wParam)
			{
				case ID_TRAY_APP_ICON:
					break;
			}

			// the mouse button has been released.
			/*if (lParam == WM_LBUTTONUP)

			{
				Restore();
			}
			else */
			if (lParam == WM_LBUTTONDBLCLK)
			{
				Restore();
			}
			else if (lParam == WM_RBUTTONDOWN) // I'm using WM_RBUTTONDOWN here because
			{
				// it gives the app a more responsive feel.  Some apps
				// DO use this trick as well.  Right clicks won't make
				// the icon disappear, so you don't get any annoying behavior
				// with this (try it out!)

				// Get current mouse position.
				POINT curPoint;
				GetCursorPos(&curPoint);

				// should SetForegroundWindow according
				// to original poster so the popup shows on top
				SetForegroundWindow(hDlg);

				// TrackPopupMenu blocks the app until TrackPopupMenu returns
				UINT clicked = TrackPopupMenu(g_menu,
					TPM_RETURNCMD | TPM_NONOTIFY, // don't send me WM_COMMAND messages about this window, instead return the identifier of the clicked menu item
					curPoint.x,
					curPoint.y,
					0,
					hDlg,
					NULL);

				if (clicked == ID_TRAY_EXIT_CONTEXT_MENU_ITEM)
				{
					// quit the application.
					Shell_NotifyIcon(NIM_DELETE, &g_notifyIconData);
					running = false;
					EndDialog(hDlg, (INT_PTR)clicked);
					FreeConsole();
					PostQuitMessage(0);
				}
				else if (clicked == ID_TRAY_OPEN_CONTEXT_MENU_ITEM)
				{
					Restore();
				}
				else if (clicked == ID_TRAY_START_MINIMIZED_MENU_ITEM)
				{
					ToggleStartMinimized();

					if (iniReader.GetStartMinimized())
						CheckMenuItem(g_menu, ID_TRAY_START_MINIMIZED_MENU_ITEM, MF_CHECKED);
					else
						CheckMenuItem(g_menu, ID_TRAY_START_MINIMIZED_MENU_ITEM, MF_UNCHECKED);
				}
			}
		} // end of case WM_TRAYICON:
		break;
	}
	return (INT_PTR)FALSE;
}

// Message handler for the About dialog, shown from the server dialog's Help menu.
INT_PTR CALLBACK AboutDialog(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
	switch (message)
	{
		case WM_INITDIALOG:
		{
			HWND icon = GetDlgItem(hDlg, IDC_ABOUT_ICON);
			RECT area;
			GetClientRect(icon, &area);
			SendMessage(icon, STM_SETICON, (WPARAM)LoadImage(hInst, MAKEINTRESOURCE(IDI_MYSEQSERVER), IMAGE_ICON, area.right, area.bottom, LR_SHARED), 0);

			// A link control has no style to center its text
			for (int id : {IDC_ABOUT_FORUMS, IDC_ABOUT_PROJECT})
			{
				HWND link = GetDlgItem(hDlg, id);
				GetWindowRect(link, &area);
				MapWindowPoints(NULL, hDlg, (POINT*)&area, 2);
				SIZE size = {};
				SendMessage(link, LM_GETIDEALSIZE, area.right - area.left, (LPARAM)&size);
				SetWindowPos(link, NULL, (area.left + area.right - size.cx) / 2, area.top, size.cx, size.cy, SWP_NOZORDER | SWP_NOACTIVATE);
			}
			return (INT_PTR)TRUE;
		}
		case WM_NOTIFY:
		{
			const NMHDR* header = (const NMHDR*)lParam;
			if ((header->idFrom == IDC_ABOUT_FORUMS || header->idFrom == IDC_ABOUT_PROJECT) && (header->code == NM_CLICK || header->code == NM_RETURN))
			{
				// The server runs as administrator. Explorer opens the browser without those rights.
				ShellExecuteW(hDlg, L"open", L"explorer.exe", ((const NMLINK*)lParam)->item.szUrl, NULL, SW_SHOWNORMAL);
				return (INT_PTR)TRUE;
			}
			break;
		}
		case WM_COMMAND:
			if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)
			{
				EndDialog(hDlg, LOWORD(wParam));
				return (INT_PTR)TRUE;
			}
			break;
	}
	return (INT_PTR)FALSE;
}

// Saves the port and starts listening on it. Returns "" or what went wrong, in
// which case the server keeps using the old port.
static string ChangePort(UINT newPort)
{
	if (newPort < 1 || newPort > 65535)
		return "Enter a number from 1 to 65535.";

	bool portChanged = newPort != netServer.getPort();
	if (portChanged && !NetworkServer::isPortAvailable(newPort))
		return "Port " + std::to_string(newPort) + " can't be used. Another program has it, or Windows reserves it. Choose another one.";

	if (!iniReader.writePort(newPort))
		return "The port could not be saved in " + string(configIniFile);

	if (portChanged)
	{
		netServer.setPort(newPort);
		netServer.closeListenerSocket();
		running = netServer.openListenerSocket(false);
	}
	serverWindow.onLog("Port " + std::to_string(newPort) + " saved in " + configIniFile + ". Set the same port in the MySEQ client.");
	return "";
}

// Message handler for the dialog behind the Change button next to the port
INT_PTR CALLBACK PortDialog(HWND hDlg, UINT message, WPARAM wParam, LPARAM)
{
	switch (message)
	{
		case WM_INITDIALOG:
			SendDlgItemMessage(hDlg, IDC_EDIT_PORT, EM_SETLIMITTEXT, 5, 0);
			SetDlgItemInt(hDlg, IDC_EDIT_PORT, netServer.getPort(), FALSE);
			return (INT_PTR)TRUE;
		case WM_COMMAND:
			if (LOWORD(wParam) == IDOK)
			{
				// Returns 0 for an empty field
				string problem = ChangePort(GetDlgItemInt(hDlg, IDC_EDIT_PORT, NULL, FALSE));
				SetDlgItemText(hDlg, IDC_TEXT_PORTSTATUS, problem.c_str());
				if (problem.empty())
					EndDialog(hDlg, IDOK);
				return (INT_PTR)TRUE;
			}
			if (LOWORD(wParam) == IDCANCEL)
			{
				EndDialog(hDlg, IDCANCEL);
				return (INT_PTR)TRUE;
			}
			break;
	}
	return (INT_PTR)FALSE;
}

// Checks whether <baseDir><subPath>\eqgame.exe exists (subPath must begin
// with a path separator, e.g. "\\sony\\everquest", or be empty to check
// baseDir itself). On success, fills outExePath with the full path to
// eqgame.exe, optionally fills outDir with the resolved directory and
// outExeName with "eqgame.exe", and returns true. On failure, none of the
// outputs are touched, so callers can chain candidates with ||.
static bool TryEqGamePath(const TCHAR* baseDir, const TCHAR* subPath, TCHAR* outDir, TCHAR* outExePath, TCHAR* outExeName)
{
	TCHAR candidateDir[_MAX_PATH];
	strcpy_s(candidateDir, baseDir);
	strcat_s(candidateDir, subPath);

	if (_access(candidateDir, 0) != 0)
		return false;

	TCHAR candidateExe[_MAX_PATH];
	strcpy_s(candidateExe, candidateDir);
	strcat_s(candidateExe, "\\eqgame.exe");

	if (_access(candidateExe, 0) != 0)
		return false;

	if (outDir)
		strcpy_s(outDir, _MAX_PATH, candidateDir);

	strcpy_s(outExePath, _MAX_PATH, candidateExe);

	if (outExeName)
		strcpy_s(outExeName, _MAX_PATH, "eqgame.exe");

	return true;
}

// Shows a wait cursor and disables the Offset Finder's scan buttons for as
// long as a scan is running, so a click registers visibly even though the
// scan itself runs synchronously on the dialog's thread.
class ScopedScanCursor
{
public:
	explicit ScopedScanCursor(HWND dlg) :
		hDlg(dlg)
	{
		previousCursor = SetCursor(LoadCursor(NULL, IDC_WAIT));
		EnableWindow(GetDlgItem(hDlg, IDOK), FALSE);
		EnableWindow(GetDlgItem(hDlg, IDC_BUTTON3), FALSE);
	}

	~ScopedScanCursor()
	{
		SetCursor(previousCursor);
		EnableWindow(GetDlgItem(hDlg, IDOK), TRUE);
		EnableWindow(GetDlgItem(hDlg, IDC_BUTTON3), TRUE);
	}

	ScopedScanCursor(const ScopedScanCursor&)			 = delete;
	ScopedScanCursor& operator=(const ScopedScanCursor&) = delete;

private:
	HWND hDlg;
	HCURSOR previousCursor;
};

// Loads the offsets and the port from the ini files that iniReader has open,
// and reopens the listener. If the port is a new one that can't be used, keeps
// the old one and returns false.
static bool ApplyIniFiles()
{
	UINT oldPort = netServer.getPort();
	netServer.init(&iniReader);
	UINT newPort = netServer.getPort();

	bool portUsable = newPort == oldPort || NetworkServer::isPortAvailable(newPort);
	if (!portUsable)
	{
		netServer.setPort(oldPort);
		serverWindow.onLog("Port " + std::to_string(newPort) + " can't be used, still using " + std::to_string(oldPort) + ". Another program has it, or Windows reserves it.");
	}

	netServer.closeListenerSocket();
	running = netServer.openListenerSocket(false);
	return portUsable;
}

// Shows which game build the offsets are for in the server dialog
static void ShowPatch()
{
	string text = netServer.hasOffsets() ? iniReader.GetPatchDisplay() : "None - run the Offset Finder";
	if (gameBuildDiffers && netServer.hasOffsets())
		text += " - not the running build";
	SetDlgItemText(h_MySEQServer, IDC_TEXT_PATCH, text.c_str());
}

// Compares the attached game with the one that the offsets were scanned from,
// once for each process. If they differ, says so and offers a scan. Keeps
// serving data, because a small patch may not have moved the offsets.
static void CheckGameBuild()
{
	DWORD pid = memReader.getCurrentPID();
	if (pid == 0 || pid == checkedPID || !netServer.hasOffsets())
		return;
	checkedPID = pid;

	string path = memReader.getCurrentExePath();
	EQGameScanner game;
	game.setExe(path.c_str());
	string hash = game.computeClientHash();

	gameBuildDiffers = !iniReader.offsetsMatchBuild(hash);
	ShowPatch();
	if (!gameBuildDiffers)
		return;

	cout << "MySEQServer: The offsets are for another build than " << path << endl;
	serverWindow.onLog("The offsets are for another build than " + path + ". Run both Offset Finder scans.");
	strcpy_s(eqFileName, path.c_str());

	// Ask once for each build, and only after the current message is handled
	if (h_MySEQServer && hash != offeredHash)
	{
		offeredHash = hash;
		PostMessage(h_MySEQServer, WM_OFFER_SCAN, 0, 0);
	}
}

// For when the offsets have changed. Also updates the patch in the window.
static void RecheckGameBuild()
{
	checkedPID		 = 0;
	gameBuildDiffers = false;
	ShowPatch();
	CheckGameBuild();
}

// Reads values from the running game with the offsets in the ini file, so that
// the user can compare them with the game
static OffsetCheck CheckRunningGame()
{
	OffsetCheck check;
	string scannedHash = scanner.computeClientHash();
	if (!netServer.hasOffsets() || !iniReader.offsetsMatchBuild(scannedHash))
	{
		check.text = "Not checked yet. Run the other scan too.\r\n";
		return check;
	}

	// With more than one game running, prefer one with a character in a zone
	MemReader game;
	bool gameRuns = false;
	bool found	  = false;
	for (bool open = game.openFirstProcess("eqgame"); open && !check.hasCharacter; open = game.openNextProcess("eqgame"))
	{
		gameRuns = true;
		EQGameScanner exe;
		exe.setExe(game.getCurrentExePath().c_str());
		if (exe.computeClientHash() != scannedHash)
			continue;
		found = true;
		check = CheckLiveValues(&game, &iniReader);
	}

	if (!gameRuns)
		check.text = "EverQuest is not running, so the values could not be checked.\r\n";
	else if (!found)
		check.text = "The running game is not the EQgame.exe that was scanned, so the values could not be checked.\r\n";
	return check;
}

// Puts the results of the checks above those of the scan. Returns the number of problems.
static int ShowOffsetChecks(HWND hDlg)
{
	OffsetCheck distances = CheckOffsetDistances(&iniReader);
	OffsetCheck live	  = CheckRunningGame();

	string text = "[Values in the game]\r\n" + live.text + "\r\n";
	if (distances.problems > 0)
		text = "[Warning]\r\n" + distances.text + "\r\n" + text;

	HWND edit = GetDlgItem(hDlg, IDC_EDIT2);
	string scanResult((size_t)GetWindowTextLength(edit) + 1, '\0');
	scanResult.resize((size_t)GetWindowText(edit, &scanResult[0], (int)scanResult.size()));
	SetWindowText(edit, (text + scanResult).c_str());

	return distances.problems + live.problems;
}

// Both Offset Finder scans write any changed offsets straight to the ini
// (EQGameScanner::ScanExecutable/ScanSecondary with write_out); when one
// did, reload so the running server picks the new values up, then report
// the outcome in the status line.
static void FinishOffsetScan(HWND hDlg, bool written)
{
	if (!scanner.executableExists())
	{
		SetDlgItemText(hDlg, IDC_TEXT_OFFSETSTATUS, "Scan failed - see the log above for details.");
		return;
	}

	// The primary scan writes the patch date even if no offset changed
	iniReader.openFile(iniFile);

	if (written)
	{
		ApplyIniFiles();
	}

	RecheckGameBuild();

	int problems = ShowOffsetChecks(hDlg);

	if (!netServer.hasOffsets())
		SetDlgItemText(hDlg, IDC_TEXT_OFFSETSTATUS, "Offsets are still missing. Run both scans, and check the log above for \"Not Found\".");
	else if (problems > 0)
		SetDlgItemText(hDlg, IDC_TEXT_OFFSETSTATUS, "Some offsets may be wrong. See the top of the log above for details.");
	else if (scanner.notFoundCount() > 0)
		SetDlgItemText(hDlg, IDC_TEXT_OFFSETSTATUS, "Some offsets were not found and may be out of date. See the log above for details.");
	else if (!iniReader.offsetsMatchBuild(iniReader.clientHash))
		SetDlgItemText(hDlg, IDC_TEXT_OFFSETSTATUS, "Saved. Now run the other scan too, because its offsets are for another game build.");
	else if (written)
		SetDlgItemText(hDlg, IDC_TEXT_OFFSETSTATUS, "Changed offsets written to the ini file and reloaded.");
	else
		SetDlgItemText(hDlg, IDC_TEXT_OFFSETSTATUS, "No offsets changed - nothing written. See the log above for details.");
}

INT_PTR CALLBACK OffsetDialog(HWND hDlg, UINT message, WPARAM wParam, LPARAM)
{
	switch (message)
	{
		case WM_INITDIALOG:
		{
			// attempt to set initial eqgame.exe values
			if (eqFileName[0] == _T('\0'))
			{
				// use the game that is running, if there is one
				MemReader game;
				if (game.openFirstProcess("eqgame"))
					strcpy_s(eqFileName, game.getCurrentExePath().c_str());
			}
			if (eqFileName[0] == _T('\0'))
			{
				TCHAR basePath[_MAX_PATH];
				if (SUCCEEDED(SHGetFolderPath(NULL, CSIDL_PROGRAM_FILES, NULL, 0, basePath)))
				{
					TryEqGamePath(basePath, "\\sony\\everquest", NULL, eqFileName, NULL) || TryEqGamePath(basePath, "\\soe\\everquest", NULL, eqFileName, NULL) || TryEqGamePath(basePath, "\\everquest", NULL, eqFileName, NULL);
				}
			}

			if (eqFileName[0] != _T('\0'))
				SetDlgItemText(hDlg, IDC_EQFILENAME, eqFileName);

			if (!netServer.hasOffsets())
				SetDlgItemText(hDlg, IDC_TEXT_OFFSETSTATUS, "No offsets yet. Find EQgame.exe, then choose Scan Primary and Scan Secondary.");

			return TRUE;
		}
		break;
		case WM_COMMAND:
			switch (LOWORD(wParam))
			{
				case IDOK:
				{
					// The scan itself is fast (one bulk read of the exe file off
					// disk plus an in-memory byte search), but it still runs
					// synchronously on this thread, so give some feedback that a
					// click was registered rather than the dialog looking frozen.
					ScopedScanCursor scanCursor(hDlg);
					scanner.setExe(eqFileName);
					FinishOffsetScan(hDlg, scanner.ScanExecutable(hDlg, &iniReader, &netServer, true));
					// EndDialog(hDlg, IDOK);
					break;
				}
				case IDC_BUTTON3:
				{
					ScopedScanCursor scanCursor(hDlg);
					scanner.setExe(eqFileName);
					FinishOffsetScan(hDlg, scanner.ScanSecondary(hDlg, &iniReader, &netServer, true));
					// EndDialog(hDlg, IDOK);
					break;
				}
				case IDCANCEL:
					EndDialog(hDlg, IDCANCEL);
					break;
				case IDC_BUTTON1:

					GetDlgItemText(hDlg, IDC_EQFILENAME, eqFileName, _MAX_PATH);
					OPENFILENAME ofn;
					ZeroMemory(&ofn, sizeof(ofn));
					ofn.lStructSize = sizeof(ofn);
					ofn.hwndOwner	= hDlg;
					ofn.lpstrFilter = "EverQuest Executable (eqgame.exe)\0eqgame.exe\0All Files (*.*)\0*.*\0";

					ofn.nMaxFile = _MAX_PATH;
					// if we have an already selected eqgame, set path to it's patch

					// no eqgame selected, so use some default paths, checked in order:
					// "c:\program files\sony online entertainment\installed games\everquest\"
					// "c:\program files\sony\everquest\"
					// "c:\program files\soe\everquest\"
					// "c:\program files\everquest\"
					// current working directory
					if (eqExeName[0] == _T('\0'))
					{
						TCHAR basePath[_MAX_PATH];
						if (SUCCEEDED(SHGetFolderPath(NULL, CSIDL_PROGRAM_FILES, NULL, 0, basePath)))
						{
							TryEqGamePath(basePath, "\\Sony Online Entertainment\\Installed Games\\EverQuest", eqFilePath, eqFileName, eqExeName) || TryEqGamePath(basePath, "\\sony\\everquest", eqFilePath, eqFileName, eqExeName) || TryEqGamePath(basePath, "\\soe\\everquest", eqFilePath, eqFileName, eqExeName) || TryEqGamePath(basePath, "\\everquest", eqFilePath, eqFileName, eqExeName);
						}
						if (eqExeName[0] == _T('\0'))
						{
							GetCurrentDirectory(_MAX_PATH, eqFilePath);
							TryEqGamePath(eqFilePath, "", NULL, eqFileName, eqExeName);
						}
						if (eqExeName[0] != _T('\0'))
							ofn.lpstrInitialDir = eqFilePath;
					}
					if (ofn.lpstrInitialDir == 0)
					{
						if (eqFilePath[0] == _T('\0'))
							GetCurrentDirectory(_MAX_PATH, eqFilePath);
						ofn.lpstrInitialDir = eqFilePath;
					}
					ofn.lpstrFile = eqExeName;

					ofn.Flags		= OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
					ofn.lpstrDefExt = "exe";
					struct _stat buffer;
					memset((void*)&buffer, 0, sizeof(buffer));
					if (GetOpenFileName(&ofn))
					{

						strcpy_s(eqFileName, eqExeName);
						SetDlgItemText(hDlg, IDC_EDIT2, "");
						SetDlgItemText(hDlg, IDC_EQFILENAME, eqFileName);
					}

					break;
			}
			break;
		default:
			return FALSE;
	}
	return TRUE;
}

void ReadArgs(int argc, char* argv[])
{
	string arg;

	if (argc > 1)

		arg = argv[1];

	services = (arg == "-k");

	otherini = (arg == "-f");

	if ((arg == "-f") && (argc > 2))
	{
		string::size_type index = string(argv[2]).find_last_of("\\/");
		if (index != string::npos)
		{
			// assume that it contains entire path and file name
			strcpy_s(iniFile, argv[2]);
		}
		else
		{
			GetCurrentDirectory(_MAX_PATH, iniFile);

			strcat_s(iniFile, "\\");

			strcat_s(iniFile, argv[2]);
		}
		GetCurrentDirectory(_MAX_PATH, configIniFile);
		strcat_s(configIniFile, "\\config.ini");
		GetCurrentDirectory(_MAX_PATH, patternsIniFile);
		strcpy_s(patternsIniFile, findPatternsFile(patternsIniFile).c_str());
	}
	else if (arg == "-k")
	{
		TCHAR AppPath[MAX_PATH + 1];
		string mypath;
		iniFile[0] = _T('\0');
		GetModuleFileName(0, AppPath, MAX_PATH);
		string::size_type index = string(AppPath).find_last_of("\\/");
		mypath					= string(AppPath).substr(0, index);
		string(mypath)._Copy_s(iniFile, MAX_PATH, index, 0);
		string(mypath)._Copy_s(configIniFile, _MAX_PATH, index, 0);
		string(mypath)._Copy_s(patternsIniFile, _MAX_PATH, index, 0);

		strcat_s(iniFile, "\\myseqserver.ini");
		strcat_s(configIniFile, "\\config.ini");
		strcpy_s(patternsIniFile, findPatternsFile(patternsIniFile).c_str());

		// Set by InstallService. Services installed by 3.0.3 or older don't have it.
		if (argc > 2)
			strcpy_s(configIniFile, argv[2]);

#ifdef _DEBUG_CONSOLE

		AllocConsole();
		// Redirect the streams to the console
		FILE* stream;
		freopen_s(&stream, "CON", "w", stdout);
		std::cout.clear();
		freopen_s(&stream, "CON", "r", stdin);
		std::cin.clear();

		ios::sync_with_stdio();

		printf("%s\n", AppPath);
		printf("%s\n", mypath);
		printf("%s\n", iniFile);
#endif
	}
	else
	{
		TCHAR AppPath[MAX_PATH + 1];
		string mypath;
		iniFile[0] = _T('\0');
		GetModuleFileName(0, AppPath, MAX_PATH);
		string::size_type index = string(AppPath).find_last_of("\\/");
		mypath					= string(AppPath).substr(0, index);
		string(mypath)._Copy_s(iniFile, MAX_PATH, index, 0);
		string(mypath)._Copy_s(configIniFile, _MAX_PATH, index, 0);
		string(mypath)._Copy_s(patternsIniFile, _MAX_PATH, index, 0);

		strcat_s(iniFile, "\\myseqserver.ini");
		strcat_s(configIniFile, "\\config.ini");
		strcpy_s(patternsIniFile, findPatternsFile(patternsIniFile).c_str());

		TCHAR appData[MAX_PATH];
		if (SUCCEEDED(SHGetFolderPath(NULL, CSIDL_APPDATA, NULL, 0, appData)))
			strcpy_s(configIniFile, prepareConfigFile(string(appData) + "\\MySEQ", configIniFile).c_str());
	}
}

// Entry point for a second instance of this exe launched in debug mode (see
// MYSEQ_DEBUG_CONSOLE in WinMain), run on its own thread while the main
// thread pumps the hidden window's message loop. Exits this whole (separate)
// process when the REPL ends — closing the console window itself is enough
// to do that (see the debug_mode branch in InitInstance/WinMain), since
// there's no server or GUI dialog in this process to keep alive.
void DoDebugLoop(void*)
{
	debugger.enterDebugLoop(&memReader, &iniReader);

	running = false;

	ShowWindow(h_MyConsole, SW_HIDE);

	ExitProcess(3);
}

void Minimize()
{
	// Update whether the Start Minimized is checked.
	if (iniReader.GetStartMinimized())
		CheckMenuItem(g_menu, ID_TRAY_START_MINIMIZED_MENU_ITEM, MF_CHECKED);
	else
		CheckMenuItem(g_menu, ID_TRAY_START_MINIMIZED_MENU_ITEM, MF_UNCHECKED);

	// add the icon to the system tray
	Shell_NotifyIcon(NIM_ADD, &g_notifyIconData);

	// hide the console
	ShowWindow(h_MySEQServer, SW_HIDE);
}

void Restore()
{
	// Remove the icon from the system tray
	Shell_NotifyIcon(NIM_DELETE, &g_notifyIconData);

	// ..and show the window, bringing it to the front so restoring from
	// the tray doesn't leave it sitting behind other windows.
	ShowWindow(h_MySEQServer, SW_SHOW);
	SetForegroundWindow(h_MySEQServer);
}

void ToggleStartMinimized()
{
	iniReader.ToggleStartMinimized();
}
