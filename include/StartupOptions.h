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
#include <vector>

using namespace std;

// What the command line asks for, and which ini files to use
struct StartupOptions
{
	enum class Mode
	{
		Server,
		Service, // started by Windows as a service
		InstallService,
		RemoveService,
		Unknown // an option that does not exist
	};

	Mode mode = Mode::Server;

	string offsetsFile;	 // myseqserver.ini
	string configFile;	 // the settings
	string patternsFile; // patterns.ini
};

// The folders that the ini files can be in
struct StartupFolders
{
	string exe;
	string current;
	string appData; // empty if Windows doesn't know it
};

// Reads the folders from Windows
StartupFolders getStartupFolders();

// args are the command line arguments, without the name of the program. Copies
// the old settings to the AppData folder if that is needed, see prepareConfigFile.
StartupOptions readStartupOptions(const vector<string>& args, const StartupFolders& folders);
