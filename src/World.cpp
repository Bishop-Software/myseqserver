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

#include "stdafx.h"

#include "World.h"

World::World(void)

{

	// Initialize member data

	worldList.reserve(1);

	largestOffset = 0;
}

void World::init(IniReaderInterface* ir_intf)

{
	if (ir_intf->readIntegerEntry("SpawnInfo Offsets", "EightBitRace") == 0)
		race8 = false;
	else
		race8 = true;
	setOffset(OT_hour, (UINT)readOffsetEntry(ir_intf, "WorldInfo Offsets", "WorldHourOffset", 8), "Hour");

	setOffset(OT_minute, (UINT)readOffsetEntry(ir_intf, "WorldInfo Offsets", "WorldMinuteOffset", 9), "Minute");

	setOffset(OT_day, (UINT)readOffsetEntry(ir_intf, "WorldInfo Offsets", "WorldDayOffset", 10), "Day");

	setOffset(OT_month, (UINT)readOffsetEntry(ir_intf, "WorldInfo Offsets", "WorldMonthOffset", 11), "Month");

	setOffset(OT_year, (UINT)readOffsetEntry(ir_intf, "WorldInfo Offsets", "WorldYearOffset", 12), "Year");

	// Determine how many bytes we should read at item in memory

	largestOffset = 0;

	for (const auto offset : offsets)

	{

		if (offset > largestOffset)

			largestOffset = offset;
	}

	largestOffset += 30;

	// Allocate memory for our temporary buffer

	// We use this to store the raw data from the EQ process

	rawBuffer.assign(largestOffset, 0);

	cout << "World: WorldInfo Offsets read in." << endl;
}

void World::setOffset(offset_types ot, int value, const string& name)

{

	offsets[ot] = value;

	offsetNames[ot] = name;
}

void World::packWorldBuffer(UINT flags)

{

	tempWorldBuffer.hour = extractRawByte(OT_hour);

	tempWorldBuffer.minute = extractRawByte(OT_minute);

	tempWorldBuffer.day = extractRawByte(OT_day);

	tempWorldBuffer.month = extractRawByte(OT_month);
	if (race8)
		tempWorldBuffer.year = extractRawWord(OT_year);
	else
		tempWorldBuffer.year = extractRawDWord(OT_year);

	tempWorldBuffer.flags = flags;
}