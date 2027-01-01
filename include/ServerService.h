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
#include "MemReader.h"
#include "NetworkServer.h"
#include "StartupOptions.h"

// The server as a Windows service, which has no window

// Installs the service, replacing the one that is installed. It uses the settings in configFile.
bool InstallServerService(const string& configFile);

bool RemoveServerService();

// Runs the service until Windows stops it. Only works if Windows started this process as a service.
void RunServerService(const StartupOptions& options, IniReader& ini, MemReader& reader, NetworkServer& server);
