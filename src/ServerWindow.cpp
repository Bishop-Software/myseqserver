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

#include "AboutDialog.h"
#include "PortDialog.h"
#include "Theme.h"
#include "resource.h"

#include <memory>
#include <thread>

// Credits:
//
// Code for minimizing to system tray gracefully borrowed from
// bobobobo's weblog http://bobobobo.wordpress.com
// which takes code from http://www.gidforums.com/t-5815.html
//
// Changing dialog extended style, so button for dialog shows in taskbar:
// Code taken from #Winprog FAQ http://winprog.org/faq

namespace
{
const UINT WM_TRAYICON	  = WM_USER + 1;
const UINT WM_OFFER_SCAN  = WM_APP + 1;
const UINT WM_NEW_VERSION = WM_APP + 2; // lParam is an UpdateResult, to delete

const UINT kTrayIconId		   = 6000;
const UINT kTrayExit		   = 3000;
const UINT kTrayOpen		   = 3001;
const UINT kTrayStartMinimized = 3002;

// Status heartbeat: periodically checks whether a "Connected" client has
// gone quiet (no FD_READ in a while) despite the socket still being open,
// so the status text/color don't stay on stale green data indefinitely.
const UINT_PTR kHeartbeatTimer = 1;
const UINT kHeartbeatMs		   = 5000;

string ExePath()
{
	TCHAR path[MAX_PATH + 1] = "";
	GetModuleFileName(NULL, path, MAX_PATH);
	return path;
}

COLORREF StatusColor(ServerStatus status)
{
	const bool dark = IsDarkTheme();
	switch (status)
	{
		case ServerStatus::Starting:
		case ServerStatus::PortClosed:
			return dark ? RGB(255, 110, 110) : RGB(255, 0, 0); // red
		case ServerStatus::Connected:
			return RGB(0, 255, 0); // green
		case ServerStatus::Stale:
			return RGB(255, 140, 0); // orange
		default:
			return dark ? RGB(110, 180, 255) : RGB(0, 0, 255); // blue
	}
}
} // namespace

ServerWindow::ServerWindow(NetworkServer& server, ClientConnection& connection, ServerController& controller, IniReader& ini, const StartupOptions& options, OffsetFinder& offsetFinder) :
	server(server),
	connection(connection),
	controller(controller),
	ini(ini),
	options(options),
	offsetFinder(offsetFinder)
{
}

HWND ServerWindow::handle() const
{
	return dialog;
}

bool ServerWindow::create(HWND owner)
{
	HINSTANCE instance = GetModuleHandle(NULL);
	taskbarCreated	   = RegisterWindowMessage("TaskbarCreated");

	if (!CreateDialogParam(instance, MAKEINTRESOURCE(IDD_SERVERBOX), owner, dialogProc, (LPARAM)this))
		return false;

	// Shows a button in the taskbar, although the owner is hidden
	LONG_PTR style = GetWindowLongPtr(dialog, GWL_EXSTYLE);
	SetWindowLongPtr(dialog, GWL_EXSTYLE, (style & ~WS_EX_TOOLWINDOW) | WS_EX_APPWINDOW);
	SetWindowPos(dialog, NULL, 0, 0, 0, 0, SWP_NOZORDER | SWP_NOMOVE | SWP_NOSIZE);

	HICON icon = LoadIcon(instance, MAKEINTRESOURCE(IDI_MYSEQSERVER));
	SendMessage(dialog, WM_SETICON, ICON_SMALL, (LPARAM)icon);
	SendMessage(dialog, WM_SETICON, ICON_BIG, (LPARAM)icon);

	// The title is the name of the executable
	string exe = ExePath();
	SetWindowText(dialog, exe.substr(exe.find_last_of("\\/") + 1).c_str());

	createTrayIcon();
	return true;
}

void ServerWindow::init()
{
	SetMenu(dialog, LoadMenu(GetModuleHandle(NULL), MAKEINTRESOURCE(IDC_MYSEQSERVER)));

	// Bold the section header labels that replaced the old GROUPBOX
	// frames, so they still read as section breaks without a drawn box.
	HFONT hDlgFont = (HFONT)SendMessage(dialog, WM_GETFONT, 0, 0);
	LOGFONT lf	   = {};
	if (hDlgFont && GetObject(hDlgFont, sizeof(lf), &lf))
	{
		lf.lfWeight = FW_BOLD;
		headerFont	= CreateFontIndirect(&lf);
		if (headerFont)
		{
			SendDlgItemMessage(dialog, IDC_HEADER_SERVER, WM_SETFONT, (WPARAM)headerFont, TRUE);
			SendDlgItemMessage(dialog, IDC_HEADER_OFFSETS, WM_SETFONT, (WPARAM)headerFont, TRUE);
			SendDlgItemMessage(dialog, IDC_HEADER_SPAWNS, WM_SETFONT, (WPARAM)headerFont, TRUE);
			SendDlgItemMessage(dialog, IDC_HEADER_LOG, WM_SETFONT, (WPARAM)headerFont, TRUE);
		}
	}

	CheckMenuItem(GetMenu(dialog), IDM_CHECK_UPDATES, ini.readCheckForUpdates() ? MF_CHECKED : MF_UNCHECKED);
	showTheme(ini.readTheme());
	UseTheme(dialog);

	SetTimer(dialog, kHeartbeatTimer, kHeartbeatMs, NULL);
}

void ServerWindow::showStarted()
{
	showPatch();
	if (!server.hasOffsets())
	{
		restore();
		// Opens the Offset Finder once the message loop runs
		PostMessage(dialog, WM_COMMAND, MAKEWPARAM(IDC_BUTTON4, BN_CLICKED), 0);
	}
	else if (ini.GetStartMinimized())
	{
		minimize();
	}
	else
	{
		restore();
	}

	if (ini.readCheckForUpdates())
		lookForNewVersion();
}

INT_PTR CALLBACK ServerWindow::dialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == WM_INITDIALOG)
	{
		ServerWindow* created = (ServerWindow*)lParam;
		SetWindowLongPtr(hDlg, DWLP_USER, lParam);
		created->dialog = hDlg;
		created->init();
		return (INT_PTR)TRUE;
	}

	// The first messages come before WM_INITDIALOG
	ServerWindow* window = (ServerWindow*)GetWindowLongPtr(hDlg, DWLP_USER);
	return window ? window->handleMessage(message, wParam, lParam) : (INT_PTR)FALSE;
}

INT_PTR ServerWindow::handleMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == taskbarCreated && !IsWindowVisible(dialog))
	{
		minimize();
		return (INT_PTR)TRUE;
	}

	switch (message)
	{
		case WM_TIMER:
			if (wParam == kHeartbeatTimer)
				connection.checkStale(GetTickCount64());
			break;
		case WM_DESTROY:
			KillTimer(dialog, kHeartbeatTimer);
			removeTrayIcon();
			if (headerFont)
				DeleteObject(headerFont);
			headerFont = NULL;
			dialog	   = NULL;
			break;
		case WM_CTLCOLORDLG:
			return (INT_PTR)ThemeBackground();
		case WM_CTLCOLORSTATIC:
			return labelColor((HDC)wParam, (HWND)lParam);
		case WM_COMMAND:
			command(LOWORD(wParam));
			break;
		case WM_SYSCOMMAND:
			if ((wParam & 0xFFF0) == SC_MINIMIZE)
			{
				minimize();
				return (INT_PTR)TRUE;
			}
			break;
		case WM_CLOSE:
			// The X, Alt+F4 and Close in the window menu. Exit like File > Exit does:
			// only closing the window would leave the server running without one.
			quit();
			return (INT_PTR)TRUE;
		case WM_OFFER_SCAN:
			offerScan();
			return (INT_PTR)TRUE;
		case WM_NEW_VERSION:
			showNewVersion(*std::unique_ptr<UpdateResult>((UpdateResult*)lParam));
			return (INT_PTR)TRUE;
		case WM_TRAYICON:
			if (lParam == WM_LBUTTONDBLCLK)
				restore();
			else if (lParam == WM_RBUTTONDOWN) // rather than WM_RBUTTONUP, because it feels more responsive
				showTrayMenu();
			break;
	}
	return (INT_PTR)FALSE;
}

INT_PTR ServerWindow::labelColor(HDC hdc, HWND label)
{
	// WM_CTLCOLORSTATIC also fires for read-only EDIT controls, not just
	// static labels. The transparent-background handling below is meant
	// for label text painted directly over the dialog background; on a
	// scrollable multiline edit control it leaves newly-exposed lines
	// un-erased when the control scrolls internally, so old and new text
	// visually overlap. Let the log pane fall through to default
	// (opaque) handling instead.
	const int control = GetDlgCtrlID(label);
	if (control == IDC_LOG_EDIT)
		return (INT_PTR)FALSE;

	COLORREF color = ThemeTextColor();
	if (control == IDC_TEXT_STATUS)
		color = StatusColor(connection.status());
	else if (control == IDC_TEXT_PATCH && connection.gameBuildDiffers())
		color = IsDarkTheme() ? RGB(255, 160, 60) : RGB(200, 90, 0);

	SetTextColor(hdc, color);
	SetBkMode(hdc, TRANSPARENT);
	return (INT_PTR)ThemeBackground();
}

void ServerWindow::command(int id)
{
	switch (id)
	{
		case IDCANCEL:
		case IDM_EXIT:
			quit();
			break;
		case IDM_ABOUT:
			ShowAboutDialog(dialog);
			break;
		case IDM_THEME_LIGHT:
		case IDM_THEME_DARK:
		case IDM_THEME_WINDOWS:
		{
			ColorTheme theme = (ColorTheme)(id - IDM_THEME_LIGHT);
			if (!ini.writeTheme(theme))
				onLog("The color theme could not be saved in " + options.configFile);
			showTheme(theme);
			break;
		}
		case IDM_CHECK_UPDATES:
		{
			const bool check = !ini.readCheckForUpdates();
			if (!ini.writeCheckForUpdates(check))
				onLog("The setting could not be saved in " + options.configFile);
			CheckMenuItem(GetMenu(dialog), IDM_CHECK_UPDATES, ini.readCheckForUpdates() ? MF_CHECKED : MF_UNCHECKED);
			break;
		}
		case IDM_NEW_VERSION:
			openReleasePage();
			break;
		case IDM_DEBUG_CONSOLE:
			openDebugConsole();
			break;
		case IDC_BUTTON1:
			editOffsets();
			break;
		case IDC_BUTTON2:
			controller.reload();
			showTheme(ini.readTheme());
			break;
		case IDC_BUTTON3:
			server.listIPAddresses();
			break;
		case IDC_BUTTON_PORT:
			ShowPortDialog(dialog, server, controller);
			break;
		case IDC_BUTTON4:
			offsetFinder.show(dialog);
			break;
	}
}

// Ends the message loop, and with it the server
void ServerWindow::quit()
{
	removeTrayIcon();
	ShowWindow(dialog, SW_HIDE);
	PostQuitMessage(0);
}

void ServerWindow::openDebugConsole()
{
	// Launch a second instance of this exe in debug mode. A separate
	// process (rather than an in-process console) means closing its
	// window only ends that process — Windows won't touch this one —
	// with no special close-handling needed, and its own MemReader
	// attach can't collide with this server's.
	STARTUPINFO startupInfo			= {sizeof(startupInfo)};
	PROCESS_INFORMATION processInfo = {};

	_putenv_s("MYSEQ_DEBUG_CONSOLE", "1");
	BOOL launched = CreateProcess(ExePath().c_str(), NULL, 0, 0, FALSE, CREATE_DEFAULT_ERROR_MODE, 0, 0, &startupInfo, &processInfo);
	_putenv_s("MYSEQ_DEBUG_CONSOLE", "");

	if (launched)
	{
		CloseHandle(processInfo.hProcess);
		CloseHandle(processInfo.hThread);
	}
	else
	{
		onLog("Failed to launch debug console.");
	}
}

void ServerWindow::lookForNewVersion()
{
	// The thread only uses its own data, because the window may close before the answer comes
	std::thread([window = dialog, current = ProgramVersion()]
		{
			std::unique_ptr<UpdateResult> result(new UpdateResult(FindNewerVersion(kLatestRelease, current)));
			if (PostMessage(window, WM_NEW_VERSION, 0, (LPARAM)result.get()))
				result.release(); // the window deletes it
		})
		.detach();
}

void ServerWindow::showNewVersion(const UpdateResult& result)
{
	if (!result.answered)
	{
		onLog("Could not look for a new version");
		return;
	}
	if (result.version.empty())
		return;

	newVersion = result.version;
	AppendMenu(GetMenu(dialog), MF_STRING, IDM_NEW_VERSION, ("Version " + newVersion + " is available").c_str());
	DrawMenuBar(dialog);
	onLog("Version " + newVersion + " is available: " + ReleasePage(newVersion));
}

void ServerWindow::openReleasePage()
{
	// The server runs as administrator. Explorer opens the browser without those rights.
	if (!newVersion.empty())
		ShellExecute(dialog, "open", "explorer.exe", ReleasePage(newVersion).c_str(), NULL, SW_SHOWNORMAL);
}

void ServerWindow::editOffsets()
{
	if (notepad)
	{
		if (WaitForSingleObject(notepad, 0) == WAIT_TIMEOUT)
			return; // still open
		CloseHandle(notepad);
		notepad = NULL;
	}

	TCHAR windowsFolder[MAX_PATH + 1] = "";
	if (!GetWindowsDirectory(windowsFolder, MAX_PATH))
		return;
	string program;
	for (const char* path : {"\\NOTEPAD.exe", "\\System32\\NOTEPAD.exe", "\\SysWOW64\\NOTEPAD.exe"})
	{
		program = string(windowsFolder) + path;
		if (GetFileAttributes(program.c_str()) != INVALID_FILE_ATTRIBUTES)
			break;
	}

	// The space is where the name of the program would be
	string commandLine				= " " + options.offsetsFile;
	STARTUPINFO startupInfo			= {sizeof(startupInfo)};
	PROCESS_INFORMATION processInfo = {};
	if (CreateProcess(program.c_str(), &commandLine[0], 0, 0, FALSE, CREATE_DEFAULT_ERROR_MODE, 0, 0, &startupInfo, &processInfo))
	{
		CloseHandle(processInfo.hThread);
		notepad = processInfo.hProcess;
	}
}

// Changes the theme of all windows, and marks it in the menu
void ServerWindow::showTheme(ColorTheme theme)
{
	SetTheme(theme);
	CheckMenuRadioItem(GetMenu(dialog), IDM_THEME_LIGHT, IDM_THEME_WINDOWS, IDM_THEME_LIGHT + (UINT)theme, MF_BYCOMMAND);
}

// Shows which game build the offsets are for
void ServerWindow::showPatch()
{
	setText(IDC_TEXT_PATCH, controller.patchText());
}

void ServerWindow::onGameBuild(bool differs, const string& path, bool firstTime)
{
	showPatch();
	if (!differs)
		return;

	offsetFinder.setGame(path);

	// Ask once for each build, and only after the current message is handled
	if (dialog && firstTime)
		PostMessage(dialog, WM_OFFER_SCAN, 0, 0);
}

void ServerWindow::offerScan()
{
	// Not while another dialog is open, which may be the Offset Finder
	if (!connection.gameBuildDiffers() || !IsWindowEnabled(dialog))
		return;

	restore();
	if (ShowMessage(dialog, "The offsets are for another build of EverQuest than the one that is running. The client may show wrong data or none.\n\nOpen the Offset Finder to scan the game for new offsets?", "MySEQ Server", MB_YESNO | MB_ICONWARNING) == IDYES)
		offsetFinder.show(dialog);
}

void ServerWindow::createTrayIcon()
{
	trayMenu = CreatePopupMenu();
	AppendMenu(trayMenu, MF_STRING, kTrayStartMinimized, "Start Minimized");
	AppendMenu(trayMenu, MF_SEPARATOR, 0, NULL);
	AppendMenu(trayMenu, MF_STRING, kTrayOpen, "Open Server");
	AppendMenu(trayMenu, MF_STRING, kTrayExit, "Exit MySEQ");

	trayIcon.cbSize			  = sizeof(trayIcon);
	trayIcon.hWnd			  = dialog;
	trayIcon.uID			  = kTrayIconId;
	trayIcon.uFlags			  = NIF_ICON | NIF_MESSAGE | NIF_TIP;
	trayIcon.uCallbackMessage = WM_TRAYICON;
	trayIcon.hIcon			  = LoadIcon(GetModuleHandle(NULL), MAKEINTRESOURCE(IDI_MYSEQSERVER));
	LoadString(GetModuleHandle(NULL), IDS_APP_TITLE, trayIcon.szTip, sizeof(trayIcon.szTip));
}

void ServerWindow::removeTrayIcon()
{
	Shell_NotifyIcon(NIM_DELETE, &trayIcon);
}

void ServerWindow::checkStartMinimized()
{
	CheckMenuItem(trayMenu, kTrayStartMinimized, ini.GetStartMinimized() ? MF_CHECKED : MF_UNCHECKED);
}

void ServerWindow::showTrayMenu()
{
	POINT position;
	GetCursorPos(&position);

	// Without this, the menu would stay open after a click outside of it
	SetForegroundWindow(dialog);

	// Returns what was chosen, instead of sending a message
	checkStartMinimized();
	switch (TrackPopupMenu(trayMenu, TPM_RETURNCMD | TPM_NONOTIFY, position.x, position.y, 0, dialog, NULL))
	{
		case kTrayExit:
			quit();
			break;
		case kTrayOpen:
			restore();
			break;
		case kTrayStartMinimized:
			ini.ToggleStartMinimized();
			break;
	}
}

// Replaces the window with the tray icon
void ServerWindow::minimize()
{
	Shell_NotifyIcon(NIM_ADD, &trayIcon);
	ShowWindow(dialog, SW_HIDE);
}

void ServerWindow::restore()
{
	removeTrayIcon();

	// ..and show the window, bringing it to the front so restoring from
	// the tray doesn't leave it sitting behind other windows.
	ShowWindow(dialog, SW_SHOW);
	SetForegroundWindow(dialog);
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
