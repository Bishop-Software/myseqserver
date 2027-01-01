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

#include "PortDialog.h"

#include "Theme.h"
#include "resource.h"

namespace
{
struct PortDialogData
{
	UINT port;
	ServerController& controller;
};

INT_PTR CALLBACK PortDialog(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
	switch (message)
	{
		case WM_INITDIALOG:
			SetWindowLongPtr(hDlg, DWLP_USER, lParam);
			SendDlgItemMessage(hDlg, IDC_EDIT_PORT, EM_SETLIMITTEXT, 5, 0);
			SetDlgItemInt(hDlg, IDC_EDIT_PORT, ((const PortDialogData*)lParam)->port, FALSE);
			UseTheme(hDlg);
			return (INT_PTR)TRUE;
		case WM_COMMAND:
			if (LOWORD(wParam) == IDOK)
			{
				const PortDialogData* data = (const PortDialogData*)GetWindowLongPtr(hDlg, DWLP_USER);

				// Returns 0 for an empty field
				string problem = data->controller.changePort(GetDlgItemInt(hDlg, IDC_EDIT_PORT, NULL, FALSE));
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
} // namespace

void ShowPortDialog(HWND owner, const NetworkServer& server, ServerController& controller)
{
	PortDialogData data = {server.getPort(), controller};
	DialogBoxParam(GetModuleHandle(NULL), MAKEINTRESOURCE(IDD_PORT), owner, PortDialog, (LPARAM)&data);
}
