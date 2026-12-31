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

#include "StartupOptions.h"

#include "IniReader.h"

#include <ShlObj.h>

StartupFolders getStartupFolders()
{
	StartupFolders folders;

	char exePath[MAX_PATH + 1] = "";
	GetModuleFileNameA(NULL, exePath, MAX_PATH);
	folders.exe = exePath;
	folders.exe = folders.exe.substr(0, folders.exe.find_last_of("\\/"));

	char current[MAX_PATH + 1] = "";
	GetCurrentDirectoryA(MAX_PATH, current);
	folders.current = current;

	char appData[MAX_PATH] = "";
	if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_APPDATA, NULL, 0, appData)))
		folders.appData = appData;

	return folders;
}

StartupOptions readStartupOptions(const vector<string>& args, const StartupFolders& folders)
{
	StartupOptions options;
	const string option = args.empty() ? "" : args[0];

	if (option == "-f" && args.size() > 1)
	{
		// Either a full path, or a file in the current folder
		const string& file	 = args[1];
		options.offsetsFile	 = file.find_first_of("\\/") != string::npos ? file : folders.current + "\\" + file;
		options.configFile	 = folders.current + "\\config.ini";
		options.patternsFile = findPatternsFile(folders.current);
		return options;
	}

	options.offsetsFile	 = folders.exe + "\\myseqserver.ini";
	options.configFile	 = folders.exe + "\\config.ini";
	options.patternsFile = findPatternsFile(folders.exe);

	if (option == "-k")
	{
		options.mode = StartupOptions::Mode::Service;

		// Set by InstallServerService. Services installed by 3.0.3 or older don't have it.
		if (args.size() > 1)
			options.configFile = args[1];
		return options;
	}

	if (option == "-i")
		options.mode = StartupOptions::Mode::InstallService;
	else if (option == "-d")
		options.mode = StartupOptions::Mode::RemoveService;
	else if (!args.empty() && option != "-f")
		options.mode = StartupOptions::Mode::Unknown;

	if (!folders.appData.empty())
		options.configFile = prepareConfigFile(folders.appData + "\\MySEQ", options.configFile);
	return options;
}
