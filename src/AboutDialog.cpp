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

#include "AboutDialog.h"

#include "Theme.h"
#include "resource.h"

#include <CommCtrl.h>
#include <ShellAPI.h>

namespace
{
INT_PTR CALLBACK AboutDialog(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
	switch (message)
	{
		case WM_INITDIALOG:
		{
			HWND icon = GetDlgItem(hDlg, IDC_ABOUT_ICON);
			RECT area;
			GetClientRect(icon, &area);
			SendMessage(icon, STM_SETICON, (WPARAM)LoadImage(GetModuleHandle(NULL), MAKEINTRESOURCE(IDI_MYSEQSERVER), IMAGE_ICON, area.right, area.bottom, LR_SHARED), 0);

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
			UseTheme(hDlg);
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
} // namespace

void ShowAboutDialog(HWND owner)
{
	// For the links
	INITCOMMONCONTROLSEX links = {sizeof(links), ICC_LINK_CLASS};
	InitCommonControlsEx(&links);

	DialogBox(GetModuleHandle(NULL), MAKEINTRESOURCE(IDD_ABOUTBOX), owner, AboutDialog);
}
