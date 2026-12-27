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

#include <cstddef>

#include "Common.h"

#include "IniReader.h"

#include "Item.h"

#include "World.h"

#pragma pack(push, 1)

struct netBuffer_t

{

	char name[30];

	float x, y, z;

	float heading, speed;

	UINT id;

	UINT owner;

	/*
	 * This is the only packet shape ever sent on the wire, so a world-clock
	 * update (flags == NetworkServer::OPT_world, see packNetBufferWorld())
	 * has nowhere else to go: it reuses these same 8 bytes, read back out
	 * on the receiving end as EverQuest's in-game clock instead of spawn
	 * attributes. The union makes that reinterpretation explicit and
	 * type-checked instead of relying on unrelated field names lining up
	 * by coincidence - both members must keep this exact byte layout.
	 */
	// Nameless struct/union is an MSVC extension (C4201), not standard C++ -
	// but it's exactly what makes the reinterpretation above type-checked and
	// field-named instead of relying on manual offsets, so it's kept and the
	// warning is suppressed locally rather than restructuring the design.
#pragma warning(push)
#pragma warning(disable : 4201)
	union
	{
		struct
		{
			BYTE type, _class;

			UINT race;

			BYTE level, hidden;
		};

		struct
		{
			BYTE hour, minute;

			DWORD year;

			BYTE day, month;
		} worldClock;
	};
#pragma warning(pop)

	UINT primary;

	UINT offhand;

	char lastName[22];

	UINT flags;
};

// Catches either view drifting out of sync with the other's byte size
// (e.g. widening `race` or `worldClock.year` alone) at compile time.
static_assert(offsetof(netBuffer_t, primary) - offsetof(netBuffer_t, type) == sizeof(decltype(netBuffer_t::worldClock)),
	"netBuffer_t's spawn-attribute view and worldClock view must stay byte-identical in size");

#pragma pack(pop)

class Spawn

{

public:
	enum offset_types
	{
		OT_name,
		OT_lastname,
		OT_x,
		OT_y,
		OT_z,
		OT_speed,
		OT_heading,

		OT_id,
		OT_owner,
		OT_race,
		OT_class,
		OT_type,
		OT_level,
		OT_hidden,

		OT_primary,
		OT_offhand,

		OT_prev,
		OT_next,
		OT_max
	};

	UINT largestOffset;

	// mutable: the const extractRaw* accessors below index into this buffer
	// via reinterpret_cast, matching the non-const pointee semantics the
	// previous raw char* member had even when accessed from a const method.
	mutable vector<char> rawBuffer;

	/*

	BYTES_TO_STRING(NameOffset, s, send->Name, 30);

	BYTES_TO_FLOAT(YOffset, s, send->Y);

	BYTES_TO_FLOAT(XOffset, s, send->X);

	BYTES_TO_FLOAT(ZOffset, s, send->Z);

	BYTES_TO_FLOAT(HeadingOffset, s, send->Heading);

	BYTES_TO_FLOAT(SpeedOffset, s, send->SpeedRun);

	BYTES_TO_INT(SpawnIDOffset, s, send->SpawnID);

	BYTES_TO_BYTE(TypeOffset, s, send->Type);

	BYTES_TO_BYTE(ClassOffset, s, send->Class);

	BYTES_TO_INT(RaceOffset, s, send->Race);

	BYTES_TO_BYTE(LevelOffset, s, send->Level);

	BYTES_TO_BYTE(HideOffset, s, send->Hide);

	BYTES_TO_STRING(LastnameOffset, s, send->Lastname, 22);

	*/

	netBuffer_t tempNetBuffer{};

	vector<netBuffer_t> spawnList;

	// string name, lastname;

	// float x,y,z;

	// float speed, heading;

	// UINT id, race;

	// BYTE _class, type, level, hidden;

private:
	string extractRawString(const offset_types ot) const
	{
		const UINT start = offsets[ot];

		const UINT maxLen = (start < largestOffset) ? (largestOffset - start) : 0;

		const char* p = &rawBuffer[start];

		UINT len = 0;

		while (len < maxLen && p[len] != '\0')
			len++;

		return string(p, len);
	}

	float extractRawFloat(const offset_types ot) const
	{
		return *reinterpret_cast<float*>(&rawBuffer[offsets[ot]]);
	}

	DWORD extractRawDWord(const offset_types ot) const
	{
		return *reinterpret_cast<DWORD*>(&rawBuffer[offsets[ot]]);
	}

	QWORD extractRawQWord(const offset_types ot) const
	{
		return *reinterpret_cast<QWORD*>(&rawBuffer[offsets[ot]]);
	}

	WORD extractRawWord(const offset_types ot) const
	{
		return *reinterpret_cast<WORD*>(&rawBuffer[offsets[ot]]);
	}

public:
	BYTE extractRawByte(const offset_types ot) const
	{
		return *reinterpret_cast<BYTE*>(&rawBuffer[offsets[ot]]);
	}

	UINT offsets[OT_max]{};

	string ptrNames[OT_max];

	Spawn();

	Spawn(const Spawn&)			   = delete;
	Spawn& operator=(const Spawn&) = delete;

	void setOffset(offset_types ot, UINT value, const string& ptrName);

	void init(IniReaderInterface* ir_intf);

	void packNetBufferStrings(UINT flags, const string& firstname, const string& lastname);

	void packNetBufferRaw(UINT flags, QWORD _this);

	void packNetBufferEmpty(UINT flags, QWORD _this);

	/* when you are done filling out a NetBuffer, push it for shipping across the network */

	void pushNetBuffer()
	{
		spawnList.push_back(tempNetBuffer);
	}

	UINT getNetBufferSize() const
	{
		return static_cast<UINT>(spawnList.size());
	}

	netBuffer_t* getNetBufferStart()
	{
		return &spawnList.front();
	}

	/* when you are done shipping all the data across the network, reset/clear the NetBuffers */

	void clearNetBuffer()
	{
		spawnList.clear();
	}

	QWORD extractNextPointer() const
	{
		return extractRawQWord(OT_next);
	}

	QWORD extractPrevPointer() const
	{
		return extractRawQWord(OT_prev);
	}

	/* convert other structures into spawn structures for shipping across the network */

	void packNetBufferFrom(const Item& item);

	void packNetBufferWorld(const World& world);

	void packNetBufferVersion(UINT flags, UINT version);

private:
	bool race8{};
};
