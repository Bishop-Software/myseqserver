/*==============================================================================

	Copyright (C) 2006-2013  All developers at http://sourceforge.net/projects/seq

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

#include "Common.h"

#include "IniReader.h"

#include "MemReader.h"

struct OffsetCheck
{
	string text;			   // lines to show, each ending in \r\n
	int problems	  = 0;	   // how many values are wrong or suspicious
	bool hasCharacter = false; // whether CheckLiveValues found a character to read
};

// Compares the spawn offsets that have been the same distance apart in every
// known game build. The text is empty if they still are.
OffsetCheck CheckOffsetDistances(IniReaderInterface* ir_intf);

// Reads the character, the zone and the number of spawns from the game with the
// offsets in the ini file, and marks the values that can't be right.
OffsetCheck CheckLiveValues(MemReaderInterface* mr_intf, IniReaderInterface* ir_intf);

// Finds the running game that was scanned, and checks its values with CheckLiveValues.
// scannedHash is the ClientHash of the scanned file.
OffsetCheck CheckRunningGame(MemReaderInterface* mr_intf, IniReaderInterface* ir_intf, const string& scannedHash);
