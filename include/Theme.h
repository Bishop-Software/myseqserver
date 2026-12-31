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

#include "IniReader.h"

// The colors of the windows. This is the only code that uses darkmodelib.
// High contrast mode of Windows always uses the light theme, which has the system colors.

// Changes the theme of the windows that are open, and of those opened later
void SetTheme(ColorTheme theme);

// Whether the dark theme is used now, also if that is because of Windows
bool IsDarkTheme();

// Makes a dialog use the theme, also when it changes. Call this at the end of WM_INITDIALOG.
// If its dialog procedure handles WM_CTLCOLORSTATIC, that comes first.
void UseTheme(HWND dialog);

HBRUSH ThemeBackground();
COLORREF ThemeTextColor();

// Like MessageBox
int ShowMessage(HWND owner, const string& text, const string& title, UINT type);
