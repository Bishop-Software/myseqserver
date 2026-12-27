# MySEQ protocol, version 1

The client connects to the server over TCP, on port 5555 by default. The client sends requests, and the server answers each one with a list of records. All numbers are little-endian. The server talks to one client at a time: a new connection replaces the old one.

## Requests

A request is a 4-byte integer. Each bit asks for something, and bits can be combined:

| Bit | Asks for | Records in the reply |
| --- | --- | --- |
| `0x01` | Zone | One zone record, but only if the zone changed since the server last sent it |
| `0x02` | Your character | One player record |
| `0x04` | Target | One target record. Its ID is 99999 if there is no target. |
| `0x08` | Spawns | One record for each spawn |
| `0x10` | Ground items | One record for each item |
| `0x20` | Game processes | One process record for each running game with a character |
| `0x40` | Switch to another game process | None, see [Switching processes](#switching-processes) |
| `0x80` | Game clock | One clock record |
| `0x100` | Protocol version | One version record, see [Protocol version](#protocol-version) |

The server ignores bits that it doesn't know. A record is left out if the server can't read it from the game.

## Replies

A reply is a 4-byte record count, followed by that many records. The count can be 0.

If the server isn't attached to a game, or has no offsets, every reply except the one for the version is a single process record with ID 0.

## Records

Every record is 100 bytes, with no padding:

| Offset | Size | Type | Field |
| --- | --- | --- | --- |
| 0 | 30 | text | Name, ends with a zero byte |
| 30 | 4 | float | Position from the server's `XOffset`. The client uses it as Y. |
| 34 | 4 | float | Position from the server's `YOffset`. The client uses it as X. |
| 38 | 4 | float | Z |
| 42 | 4 | float | Heading |
| 46 | 4 | float | Speed |
| 50 | 4 | unsigned integer | ID |
| 54 | 4 | unsigned integer | ID of the owner, for pets |
| 58 | 1 | byte | Type: 0 is a player, 1 is an NPC, others are corpses |
| 59 | 1 | byte | Class |
| 60 | 4 | unsigned integer | Race |
| 64 | 1 | byte | Level |
| 65 | 1 | byte | Hidden |
| 66 | 4 | unsigned integer | Primary item |
| 70 | 4 | unsigned integer | Offhand item |
| 74 | 22 | text | Last name, ends with a zero byte |
| 96 | 4 | unsigned integer | Record type |

The record type says which fields to use. The others can hold leftover data, so ignore them.

| Record type | Record | Fields |
| --- | --- | --- |
| 0 | Spawn | All |
| 1 | Target | All, or only the ID if it is 99999 |
| 4 | Zone | Name is the short name of the zone |
| 5 | Ground item | Name, position and ID |
| 6 | Process | Name is the character, ID is the process ID |
| 8 | Clock | See below |
| 9 | Version | ID is the protocol version. The other fields are 0. |
| 253 | Your character | All |

A clock record has the time in the game at offsets 58 to 65:

| Offset | Size | Field |
| --- | --- | --- |
| 58 | 1 | Hour |
| 59 | 1 | Minute |
| 60 | 4 | Year |
| 64 | 1 | Day |
| 65 | 1 | Month |

## Switching processes

Send `0x40` as a request of its own, then the process ID as another 4-byte integer. The server answers neither of them. If it can't attach to that process, it uses the first game that it finds.

This only works while the server is attached to a game and has its offsets. Otherwise the server answers both as normal requests.

## Protocol version

Send `0x100` as a request of its own, right after connecting. The reply is always one version record, also when no game is running. Together with other bits, `0x100` is ignored.

Servers up to 3.1.0 don't know this request. They answer with no records, or with a process record with ID 0. Treat both as version 1.

### Changing the protocol

Raise `kProtocolVersion` in [NetworkServer.h](../include/NetworkServer.h) when a client written for the old version would read the records wrong, for example when a field moves or gets another meaning. A new request bit with its own record type doesn't need it, because older clients never ask for it.

The version request and its reply must stay the same in every version: a count of 1 and a 100-byte record with the version at offset 50 and the type at offset 96. Otherwise older clients can't read the version.

| Version | Server | Changes |
| --- | --- | --- |
| 1 | All so far | The first numbered version. The version request itself is new after 3.1.0. |
