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

#include <string>

// Asks GitHub for the latest release. It downloads nothing, and sends nothing
// about the user or their settings.

extern const wchar_t* const kLatestRelease;

struct UpdateResult
{
	bool answered = false; // whether there was a usable answer
	std::string version;   // the latest release, if it is newer than this program
};

// Waits for the answer, so don't call this on the thread of a window
UpdateResult FindNewerVersion(const std::wstring& url, const std::string& current);

// Compares GitHub's description of a release, in JSON, with a version such as 3.2.0
UpdateResult CompareRelease(const std::string& release, const std::string& current);

// The page to download a version from
std::string ReleasePage(const std::string& version);

// The version of this program, such as 3.2.0, or empty if it has none
std::string ProgramVersion();
