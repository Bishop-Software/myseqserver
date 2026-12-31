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

#include "OffsetCheck.h"

#include "EQGameScanner.h"

#include "Spawn.h"

#include <cmath>
#include <iterator>
#include <sstream>

namespace
{
struct Distance
{
	const char* from;
	const char* to;
	QWORD bytes;
};

// The same in the builds from 9/16/2026 to 12/3/2026, and in the one from 5/19/2021
const Distance kDistances[] = {
	{"RaceOffset", "ClassOffset", 0x8},
	{"ClassOffset", "PrimaryOffset", 0x108},
	{"PrimaryOffset", "OffhandOffset", 0x14},
};

// Class 1 is the first one
const char* const kClasses[] = {"Warrior", "Cleric", "Paladin", "Ranger", "Shadow Knight", "Druid", "Monk", "Bard", "Rogue", "Shaman", "Necromancer", "Wizard", "Magician", "Enchanter", "Beastlord", "Berserker"};

struct Race
{
	UINT id;
	const char* name;
};

const Race kPlayerRaces[] = {{1, "Human"}, {2, "Barbarian"}, {3, "Erudite"}, {4, "Wood Elf"}, {5, "High Elf"}, {6, "Dark Elf"}, {7, "Half Elf"}, {8, "Dwarf"}, {9, "Troll"}, {10, "Ogre"}, {11, "Halfling"}, {12, "Gnome"}, {128, "Iksar"}, {130, "Vah Shir"}, {330, "Froglok"}, {522, "Drakkin"}};

// Far above the real limits, so that only garbage is outside them
const int kMaxLevel		 = 200;
const UINT kMaxRace		 = 5000;
const float kMaxPosition = 100000;
const float kMaxHeading	 = 512;
const int kMaxSpawns	 = 5000;

void AddLine(OffsetCheck& check, const char* label, const string& value, bool plausible)
{
	check.text += string(label) + ": " + value + (plausible ? "" : "  <-- can't be right") + "\r\n";
	if (!plausible)
		check.problems++;
}

// Wrong offsets give any bytes at all, so don't show those that aren't text
string Printable(const string& text)
{
	string result;
	for (char c : text)
		result += c >= ' ' && c <= '~' ? c : '?';
	return result.empty() ? "(empty)" : result;
}

bool IsName(const string& text)
{
	return !text.empty() && isalpha((unsigned char)text[0]) && Printable(text) == text;
}

// Returns -1 if the list does not end
int CountSpawns(MemReaderInterface* mr_intf, Spawn& spawn, QWORD address)
{
	auto read = [&]
	{ return mr_intf->extractToBuffer(address, spawn.rawBuffer.data(), spawn.largestOffset); };

	// The pointer can be to the middle of the list, so go to the start first
	for (int i = 0; address && read() && spawn.extractPrevPointer(); i++)
	{
		if (i == kMaxSpawns)
			return -1;
		address = spawn.extractPrevPointer();
	}

	int count = 0;
	while (address && read())
	{
		if (++count > kMaxSpawns)
			return -1;
		address = spawn.extractNextPointer();
	}
	return count;
}
} // namespace

OffsetCheck CheckOffsetDistances(IniReaderInterface* ir_intf)
{
	OffsetCheck check;
	for (const Distance& distance : kDistances)
	{
		QWORD from = ir_intf->readIntegerEntry("SpawnInfo Offsets", distance.from);
		QWORD to   = ir_intf->readIntegerEntry("SpawnInfo Offsets", distance.to);
		if (from == 0 || to == 0 || to == from + distance.bytes)
			continue;

		std::ostringstream line;
		line << distance.to << " is 0x" << std::hex << to << ", but " << distance.from << " + 0x" << distance.bytes << " is 0x" << from + distance.bytes << ". One of them may be wrong.\r\n";
		check.text += line.str();
		check.problems++;
	}
	return check;
}

OffsetCheck CheckLiveValues(MemReaderInterface* mr_intf, IniReaderInterface* ir_intf)
{
	OffsetCheck check;
	Spawn spawn;
	spawn.init(ir_intf);

	QWORD selfOffset = ir_intf->readIntegerEntry("Memory Offsets", "CharInfo");
	QWORD self		 = selfOffset ? mr_intf->extractRAWPointer(selfOffset) : 0;
	if (!self || !mr_intf->extractToBuffer(self, spawn.rawBuffer.data(), spawn.largestOffset))
	{
		check.text = "No character found. If your character is in a zone, CharInfo is wrong.\r\n";
		return check;
	}
	check.hasCharacter = true;

	spawn.packNetBufferRaw(0, self);
	const netBuffer_t& character = spawn.tempNetBuffer;

	string name(character.name, strnlen(character.name, sizeof(character.name)));
	AddLine(check, "Name", Printable(name), IsName(name));
	AddLine(check, "Level", to_string(character.level), character.level >= 1 && character.level <= kMaxLevel);

	// An illusion can give the character any race
	string race = to_string(character.race);
	for (const Race& known : kPlayerRaces)
		if (known.id == character.race)
			race = known.name;
	AddLine(check, "Race", race, character.race >= 1 && character.race <= kMaxRace);

	bool knownClass = character._class >= 1 && character._class <= std::size(kClasses);
	AddLine(check, "Class", knownClass ? kClasses[character._class - 1] : to_string(character._class), knownClass);

	QWORD zoneOffset = ir_intf->readIntegerEntry("Memory Offsets", "ZoneAddr");
	string zone		 = zoneOffset ? mr_intf->extractString2(zoneOffset - kEQImageBase + mr_intf->getCurrentBaseAddress()) : "";
	AddLine(check, "Zone", Printable(zone), IsName(zone));

	// NaN fails every comparison, so it is not plausible either
	auto inRange = [](float value)
	{ return fabs(value) < kMaxPosition; };
	char buffer[200];
	sprintf_s(buffer, "%.2f, %.2f, %.2f", character.y, character.x, character.z);
	AddLine(check, "Position (Y, X, Z, as in /loc)", buffer,
		inRange(character.x) && inRange(character.y) && inRange(character.z) && (character.x != 0 || character.y != 0 || character.z != 0));
	sprintf_s(buffer, "%.1f (0 to 512)", character.heading);
	AddLine(check, "Heading", buffer, character.heading >= 0 && character.heading <= kMaxHeading);

	QWORD listOffset = ir_intf->readIntegerEntry("Memory Offsets", "SpawnHeaderAddr");
	int spawns		 = CountSpawns(mr_intf, spawn, listOffset ? mr_intf->extractRAWPointer(listOffset) : 0);
	AddLine(check, "Spawns", spawns < 0 ? "the list does not end" : to_string(spawns), spawns > 0);

	return check;
}

OffsetCheck CheckRunningGame(MemReaderInterface* mr_intf, IniReaderInterface* ir_intf, const string& scannedHash)
{
	OffsetCheck check;

	// With more than one game running, prefer one with a character in a zone
	bool gameRuns = false;
	bool found	  = false;
	for (bool open = mr_intf->openFirstProcess("eqgame"); open && !check.hasCharacter; open = mr_intf->openNextProcess("eqgame"))
	{
		gameRuns = true;
		EQGameScanner exe;
		exe.setExe(mr_intf->getCurrentExePath().c_str());
		if (exe.computeClientHash() != scannedHash)
			continue;
		found = true;
		check = CheckLiveValues(mr_intf, ir_intf);
	}

	if (!gameRuns)
		check.text = "EverQuest is not running, so the values could not be checked.\r\n";
	else if (!found)
		check.text = "The running game is not the EQgame.exe that was scanned, so the values could not be checked.\r\n";
	return check;
}
