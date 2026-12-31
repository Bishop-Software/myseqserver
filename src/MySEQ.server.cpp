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
#include "ClientConnection.h"
#include "ServerService.h"
#include "ServerWindow.h"
#include "StartupOptions.h"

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

UINT WM_TASKBARCREATED = 0;

// background color
HBRUSH g_hbrBackground = GetSysColorBrush(COLOR_MENU);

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

// The EQgame.exe that the Offset Finder scans
string eqFileName;

// The ini files, and what the command line asks for
StartupOptions options;

STARTUPINFO siStartupInfo;
PROCESS_INFORMATION piProcessInfo;

NOTIFYICONDATA g_notifyIconData;

TCHAR szTitle[MAX_LOADSTRING];
TCHAR szWindowClass[MAX_LOADSTRING]; // the main window class name

int nClients = 0;

// Also shows whether the offsets are for the game that is running
class MainServerWindow : public ServerWindow
{
public:
	void onGameBuild(bool differs, const string& path, bool firstTime) override;
};

MainServerWindow serverWindow;

ClientConnection connection(netServer, memReader, iniReader);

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
	else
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

	iniReader.openFile(options.offsetsFile);

	iniReader.openConfigFile(options.configFile);

	iniReader.openOffsetsFile(options.patternsFile);

	netServer.hwnd = h_Main;

	serverWindow.setDialog(h_MySEQServer);
	netServer.setEvents(&serverWindow);
	connection.setEvents(&serverWindow);

	if (!debug_mode)
	{
		serverWindow.onLog("Offsets file: " + options.offsetsFile);
		serverWindow.onLog("Settings file: " + options.configFile);
		netServer.init(&iniReader);

		running = netServer.openListenerSocket(false);
		connection.listening();
		ShowPatch();

		if (!netServer.hasOffsets())
		{
			cout << "MySEQServer: No offsets in " << options.offsetsFile << endl;
			serverWindow.onLog("No offsets in " + options.offsetsFile + ". Run both Offset Finder scans.");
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
			if (WSAGETSELECTEVENT(lParam) == FD_ACCEPT)
				MessageBeep(MB_OK);
			else if (WSAGETSELECTEVENT(lParam) == FD_CLOSE)
				MessageBeep(MB_ICONERROR);

			connection.handleSocketMessage(lParam);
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
				connection.checkStale(GetTickCount64());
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
					SetTextColor(hdcStatic, connection.gameBuildDiffers() ? RGB(200, 90, 0) : GetSysColor(COLOR_MENUTEXT));
					break;
				case IDC_TEXT_STATUS:
					switch (connection.status())
					{
						case ServerStatus::Starting:
							SetTextColor(hdcStatic, RGB(255, 0, 0)); // red
							break;
						case ServerStatus::Connected:
							SetTextColor(hdcStatic, RGB(0, 255, 0)); // green
							break;
						case ServerStatus::Stale:
							SetTextColor(hdcStatic, RGB(255, 140, 0)); // orange
							break;
						default:
							SetTextColor(hdcStatic, RGB(0, 0, 255)); // blue
					}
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
					strcat_s(commandLine, options.offsetsFile.c_str());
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
				iniReader.openFile(options.offsetsFile);
				iniReader.openConfigFile(options.configFile);
				iniReader.openOffsetsFile(options.patternsFile);
				bool portApplied = ApplyIniFiles();

				connection.recheckGameBuild();

				if (!running)
					serverWindow.onLog("Reload: config reloaded, but the listener failed to reopen (check the port)");
				else if (!portApplied)
					serverWindow.onLog("Reload: offsets reloaded, but the port was not changed");
				else if (!netServer.hasOffsets())
					serverWindow.onLog("Reload: no offsets in " + options.offsetsFile + ". Run both Offset Finder scans.");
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
			if (connection.gameBuildDiffers() && IsWindowEnabled(hDlg))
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
		return "The port could not be saved in " + options.configFile;

	if (portChanged)
	{
		netServer.setPort(newPort);
		netServer.closeListenerSocket();
		running = netServer.openListenerSocket(false);
	}
	serverWindow.onLog("Port " + std::to_string(newPort) + " saved in " + options.configFile + ". Set the same port in the MySEQ client.");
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

// Looks for EQgame.exe in the folders where EverQuest is usually installed
static string FindInstalledGame()
{
	TCHAR programFiles[_MAX_PATH]  = "";
	TCHAR currentFolder[_MAX_PATH] = "";
	SHGetFolderPath(NULL, CSIDL_PROGRAM_FILES, NULL, 0, programFiles);
	GetCurrentDirectory(_MAX_PATH, currentFolder);
	return findEqGame(programFiles, currentFolder);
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
	if (connection.gameBuildDiffers() && netServer.hasOffsets())
		text += " - not the running build";
	SetDlgItemText(h_MySEQServer, IDC_TEXT_PATCH, text.c_str());
}

void MainServerWindow::onGameBuild(bool differs, const string& path, bool firstTime)
{
	ShowPatch();
	if (!differs)
		return;

	eqFileName = path;

	// Ask once for each build, and only after the current message is handled
	if (h_MySEQServer && firstTime)
		PostMessage(h_MySEQServer, WM_OFFER_SCAN, 0, 0);
}

// Reads values from the running game with the offsets in the ini file, so that
// the user can compare them with the game
static OffsetCheck CheckRunningGame(const string& scannedHash)
{
	OffsetCheck check;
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

// Shows the results of the scan, below those of the checks. Returns the number of problems.
static int ShowScanResult(HWND hDlg, const ScanResult& result)
{
	OffsetCheck distances = CheckOffsetDistances(&iniReader);
	OffsetCheck live	  = CheckRunningGame(result.clientHash);

	string text = "[Values in the game]\r\n" + live.text + "\r\n";
	if (distances.problems > 0)
		text = "[Warning]\r\n" + distances.text + "\r\n" + text;

	SetDlgItemText(hDlg, IDC_EDIT2, (text + result.text()).c_str());

	return distances.problems + live.problems;
}

// Both Offset Finder scans write any changed offsets straight to the ini file.
// If there are any, reload it so the running server picks the new values up.
// Then show the results, with the outcome in the status line.
static void FinishOffsetScan(HWND hDlg, const ScanResult& result)
{
	if (!result.fileFound)
	{
		SetDlgItemText(hDlg, IDC_EDIT2, result.text().c_str());
		SetDlgItemText(hDlg, IDC_TEXT_OFFSETSTATUS, "Scan failed - see the log above for details.");
		return;
	}

	const bool written = result.count(ScannedOffset::State::Written) > 0;

	// The primary scan writes the patch date even if no offset changed
	iniReader.openFile(options.offsetsFile);

	if (written)
	{
		ApplyIniFiles();
	}

	connection.recheckGameBuild();

	int problems = ShowScanResult(hDlg, result);

	if (!netServer.hasOffsets())
		SetDlgItemText(hDlg, IDC_TEXT_OFFSETSTATUS, "Offsets are still missing. Run both scans, and check the log above for \"Not Found\".");
	else if (problems > 0)
		SetDlgItemText(hDlg, IDC_TEXT_OFFSETSTATUS, "Some offsets may be wrong. See the top of the log above for details.");
	else if (result.count(ScannedOffset::State::NotFound) > 0)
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
			if (eqFileName.empty())
			{
				// use the game that is running, if there is one
				MemReader game;
				if (game.openFirstProcess("eqgame"))
					eqFileName = game.getCurrentExePath();
			}
			if (eqFileName.empty())
			{
				eqFileName = FindInstalledGame();
			}
			SetDlgItemText(hDlg, IDC_EQFILENAME, eqFileName.c_str());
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
					scanner.setExe(eqFileName.c_str());
					FinishOffsetScan(hDlg, scanner.ScanExecutable(&iniReader, &netServer, true));
					// EndDialog(hDlg, IDOK);
					break;
				}
				case IDC_BUTTON3:
				{
					ScopedScanCursor scanCursor(hDlg);
					scanner.setExe(eqFileName.c_str());
					FinishOffsetScan(hDlg, scanner.ScanSecondary(&iniReader, true));
					// EndDialog(hDlg, IDOK);
					break;
				}
				case IDCANCEL:
					EndDialog(hDlg, IDCANCEL);
					break;
				case IDC_BUTTON1:
				{
					// Starts at the file that is shown
					TCHAR chosenFile[_MAX_PATH];
					strcpy_s(chosenFile, eqFileName.c_str());

					OPENFILENAME ofn = {sizeof(ofn)};
					ofn.hwndOwner	 = hDlg;
					ofn.lpstrFilter	 = "EverQuest Executable (eqgame.exe)\0eqgame.exe\0All Files (*.*)\0*.*\0";
					ofn.lpstrFile	 = chosenFile;
					ofn.nMaxFile	 = _MAX_PATH;
					ofn.lpstrDefExt	 = "exe";
					ofn.Flags		 = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
					if (GetOpenFileName(&ofn))
					{
						eqFileName = chosenFile;
						SetDlgItemText(hDlg, IDC_EDIT2, "");
						SetDlgItemText(hDlg, IDC_EQFILENAME, chosenFile);
					}
					break;
				}
			}
			break;
		default:
			return FALSE;
	}
	return TRUE;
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
