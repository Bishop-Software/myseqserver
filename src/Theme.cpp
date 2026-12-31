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

#include "Theme.h"

#include <CommCtrl.h>

#include "../third_party/darkmodelib/include/Darkmodelib.h"

#include <algorithm>
#include <vector>

namespace
{
const UINT_PTR kSubclassId = 1;

ColorTheme chosenTheme = ColorTheme::Light;
vector<HWND> dialogs; // the open ones

bool IsHighContrast()
{
	HIGHCONTRASTA settings = {sizeof(settings)};
	return SystemParametersInfoA(SPI_GETHIGHCONTRAST, sizeof(settings), &settings, 0) && (settings.dwFlags & HCF_HIGHCONTRASTON);
}

bool ShouldBeDark()
{
	if (IsHighContrast())
		return false;
	return chosenTheme == ColorTheme::Dark || (chosenTheme == ColorTheme::Windows && dmlib::isDarkModeReg());
}

LRESULT CALLBACK DialogSubclass(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR);

void Refresh(HWND dialog)
{
	if (IsDarkTheme())
	{
		// The last subclass gets the messages first, and that has to be ours
		RemoveWindowSubclass(dialog, DialogSubclass, kSubclassId);
		dmlib::setDarkWndNotifySafe(dialog);
		if (GetMenu(dialog))
			dmlib::setWindowMenuBarSubclass(dialog);
		SetWindowSubclass(dialog, DialogSubclass, kSubclassId, 0);
	}
	else
	{
		dmlib::setDarkTitleBarEx(dialog, true);
		dmlib::setChildCtrlsTheme(dialog);
	}
	RedrawWindow(dialog, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
}

void Update()
{
	bool dark = ShouldBeDark();
	if (dark == IsDarkTheme())
		return;

	// Leaves the light theme to Windows, so that it looks the same as without darkmodelib
	dmlib::initDarkMode();
	dmlib::setDarkModeConfigEx(static_cast<UINT>(dark ? dmlib::DarkModeType::dark : dmlib::DarkModeType::classic));
	dmlib::setDefaultColors(true);

	for (HWND dialog : dialogs)
		Refresh(dialog);
}

LRESULT CALLBACK DialogSubclass(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR)
{
	switch (message)
	{
		case WM_CTLCOLORSTATIC:
			// darkmodelib gives all labels the same color, so ask the dialog first
			if (IsDarkTheme())
			{
				DLGPROC procedure = (DLGPROC)GetWindowLongPtr(dialog, DWLP_DLGPROC);
				INT_PTR brush	  = procedure ? procedure(dialog, message, wParam, lParam) : 0;
				if (brush)
					return brush;
			}
			break;
		case WM_SETTINGCHANGE:
			// Windows may have switched between light and dark, or to high contrast
			Update();
			break;
		case WM_NCDESTROY:
			dialogs.erase(remove(dialogs.begin(), dialogs.end(), dialog), dialogs.end());
			RemoveWindowSubclass(dialog, DialogSubclass, id);
			break;
	}
	return DefSubclassProc(dialog, message, wParam, lParam);
}

wstring ToWide(const string& text)
{
	int length = MultiByteToWideChar(CP_ACP, 0, text.c_str(), (int)text.size(), NULL, 0);
	wstring wide((size_t)length, L'\0');
	MultiByteToWideChar(CP_ACP, 0, text.c_str(), (int)text.size(), &wide[0], length);
	return wide;
}
} // namespace

void SetTheme(ColorTheme theme)
{
	chosenTheme = theme;
	Update();
}

bool IsDarkTheme()
{
	// darkmodelib starts in the dark mode, before it is used
	return dmlib::isEnabled() && dmlib::isExperimentalActive();
}

void UseTheme(HWND dialog)
{
	dialogs.push_back(dialog);
	SetWindowSubclass(dialog, DialogSubclass, kSubclassId, 0);
	if (IsDarkTheme())
		Refresh(dialog);
}

HBRUSH ThemeBackground()
{
	return IsDarkTheme() ? dmlib::getDlgBackgroundBrush() : GetSysColorBrush(COLOR_MENU);
}

COLORREF ThemeTextColor()
{
	return IsDarkTheme() ? dmlib::getTextColor() : GetSysColor(COLOR_MENUTEXT);
}

int ShowMessage(HWND owner, const string& text, const string& title, UINT type)
{
	if (!IsDarkTheme())
		return MessageBoxA(owner, text.c_str(), title.c_str(), type);
	return dmlib::darkMessageBoxW(owner, ToWide(text).c_str(), ToWide(title).c_str(), type);
}
