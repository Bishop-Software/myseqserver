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

#include "OffsetFinder.h"

#include "Theme.h"
#include "resource.h"

#include <CommDlg.h>
#include <ShlObj.h>

namespace
{
// Looks for EQgame.exe in the folders where EverQuest is usually installed
string FindInstalledGame()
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
} // namespace

OffsetFinder::OffsetFinder(NetworkServer& server, IniReader& ini, ServerController& controller) :
	server(server),
	ini(ini),
	controller(controller)
{
}

void OffsetFinder::setGame(const string& path)
{
	gamePath = path;
}

void OffsetFinder::show(HWND owner)
{
	DialogBoxParam(GetModuleHandle(NULL), MAKEINTRESOURCE(IDD_EQOFFSETSFINDER), owner, dialogProc, (LPARAM)this);
}

void OffsetFinder::init(HWND hDlg)
{
	if (gamePath.empty())
	{
		// use the game that is running, if there is one
		MemReader game;
		if (game.openFirstProcess("eqgame"))
			gamePath = game.getCurrentExePath();
	}
	if (gamePath.empty())
		gamePath = FindInstalledGame();

	SetDlgItemText(hDlg, IDC_EQFILENAME, gamePath.c_str());
	UseTheme(hDlg);
	if (!server.hasOffsets())
		SetDlgItemText(hDlg, IDC_TEXT_OFFSETSTATUS, "No offsets yet. Find EQgame.exe, then choose Scan Primary and Scan Secondary.");
}

void OffsetFinder::browse(HWND hDlg)
{
	// Starts at the file that is shown
	TCHAR chosenFile[_MAX_PATH];
	strcpy_s(chosenFile, gamePath.c_str());

	OPENFILENAME ofn = {sizeof(ofn)};
	ofn.hwndOwner	 = hDlg;
	ofn.lpstrFilter	 = "EverQuest Executable (eqgame.exe)\0eqgame.exe\0All Files (*.*)\0*.*\0";
	ofn.lpstrFile	 = chosenFile;
	ofn.nMaxFile	 = _MAX_PATH;
	ofn.lpstrDefExt	 = "exe";
	ofn.Flags		 = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
	if (GetOpenFileName(&ofn))
	{
		gamePath = chosenFile;
		SetDlgItemText(hDlg, IDC_EDIT2, "");
		SetDlgItemText(hDlg, IDC_EQFILENAME, chosenFile);
	}
}

void OffsetFinder::scan(HWND hDlg, bool primary)
{
	// The scan itself is fast (one bulk read of the exe file off disk plus an
	// in-memory byte search), but it still runs synchronously on this thread,
	// so give some feedback that a click was registered rather than the dialog
	// looking frozen.
	ScopedScanCursor scanCursor(hDlg);
	scanner.setExe(gamePath.c_str());
	ScanReport report = controller.finishScan(primary ? scanner.ScanExecutable(&ini, &server, true) : scanner.ScanSecondary(&ini, true));
	SetDlgItemText(hDlg, IDC_EDIT2, report.text.c_str());
	SetDlgItemText(hDlg, IDC_TEXT_OFFSETSTATUS, report.status.c_str());
}

INT_PTR CALLBACK OffsetFinder::dialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == WM_INITDIALOG)
	{
		SetWindowLongPtr(hDlg, DWLP_USER, lParam);
		((OffsetFinder*)lParam)->init(hDlg);
		return TRUE;
	}
	if (message != WM_COMMAND)
		return FALSE;

	OffsetFinder* finder = (OffsetFinder*)GetWindowLongPtr(hDlg, DWLP_USER);
	switch (LOWORD(wParam))
	{
		case IDOK:
			finder->scan(hDlg, true);
			break;
		case IDC_BUTTON3:
			finder->scan(hDlg, false);
			break;
		case IDC_BUTTON1:
			finder->browse(hDlg);
			break;
		case IDCANCEL:
			EndDialog(hDlg, IDCANCEL);
			break;
	}
	return TRUE;
}
