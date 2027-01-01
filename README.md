# MySEQ server

MySEQ server is a Windows program that reads game data from a running EverQuest client and sends it over the network to the [MySEQ client](https://github.com/Bishop-Software/myseqclient). The data includes your zone, character and target, and the spawns and ground items around you.

The server does not draw a map. You need the MySEQ client to see anything.

## Install and start

You need 64-bit Windows 10 or 11 with the **Microsoft Visual C++ Redistributable (x64)**. Many PCs already have it. If the server does not start because `VCRUNTIME140.dll` or `MSVCP140.dll` is missing, [download it from Microsoft](https://aka.ms/vc14/vc_redist.x64.exe) and install it once.

1. Download `myseq.server.<version>.zip` from [Releases](https://github.com/Bishop-Software/myseqserver/releases).
2. Extract it to its own folder, such as `C:\MySEQ Server`. Keep `patterns.ini` next to the program.
3. Run `server.exe` on the PC that runs EverQuest. It asks for administrator rights, which it needs to read the game's memory.
4. The first time, the **Offset Finder** opens. Choose **Find EQgame.exe** and select the file in your EverQuest folder. Then choose **Scan Primary** and **Scan Secondary**.
5. Start EverQuest and enter the game.
6. In the MySEQ client, enter the server's address and port under **File > Options**, then choose **File > Connect**.

If the client runs on the same PC, use the address `127.0.0.1`. If it runs on another PC, use the **IP Address** shown in the server window, and allow the server through Windows Firewall. **List** shows all addresses of the PC in the log. The default port is `5555`.

Any device that can reach the port can connect, and there is no password. Only use the server on a network you trust, and do not open the port to the internet.

Only one client can be connected at a time. A new connection replaces the old one.

Closing the window only hides it: the server keeps running in the notification area. Double-click its icon to open the window again. To stop the server, choose **Exit** in the window or in the icon's menu.

## The ini files

| File | Contents |
| --- | --- |
| `myseqserver.ini` | The memory offsets for your build of the EverQuest client. The Offset Finder creates this file. |
| `server-config.ini` | Your settings: the port, the color theme, whether the server starts minimized, and whether it looks for new versions. This file is in `%APPDATA%\MySEQ`. |
| `patterns.ini` | The byte patterns that the Offset Finder searches for |

If `myseqserver.ini` is missing or has no offsets, the server opens the Offset Finder when it starts. Until both scans are done, the client gets no game data.

**Edit Offsets** opens `myseqserver.ini` in Notepad. Choose **Reload** after you save it.

To change the port, choose **Change** next to it in the server window. The server saves it in `server-config.ini` and uses it right away. Set the same port in the client. You can also edit the file yourself, or create it, and choose **Reload**:

```ini
[Server]
Port=5556
```

To change the colors of the windows, choose **Tools > Color Theme**: **Light**, **Dark** or **Same as Windows**. The change is immediate, and the client stays connected. The setting is `Theme` under `[Server]`, with the value `Light`, `Dark` or `Windows`. If high contrast is on in Windows, the server uses those colors instead.

When the server starts, it asks GitHub for the latest release. If that is newer, the menu shows **Version x.y.z is available**, with a link to the download page. Nothing is downloaded or installed, and nothing about you or your settings is sent. To turn this off, choose **Tools > Look for New Version at Startup**, or set `CheckForUpdates=0` under `[Server]`. The Windows service does not look for new versions.

Extracting a new version over the old one replaces `patterns.ini`, but keeps your `myseqserver.ini`. `patterns.ini` was called `offsets.ini` up to 3.1.0, so you can delete an old `offsets.ini`. Your settings are in another folder, so they are not affected.

Up to version 3.0.3, the settings were in `config.ini` next to the program. The first time you start a newer version, it copies them to `server-config.ini`, and no longer uses the old file. The port was in `myseqserver.ini`. A port that you set there still works, unless `server-config.ini` has one too.

## After an EverQuest patch

The offsets tell the server where to find data in the game's memory, and they change when EverQuest is patched. If the offsets do not match your game, the client shows wrong data or none. **Patch** in the server window shows which game build the offsets are for.

When a client connects, the server compares the running game with the one that the offsets are from. If they differ, **Patch** turns orange and the server offers to open the Offset Finder. It keeps sending data until you scan, because a small patch may not change the offsets. If you use the server only as a Windows service, there is no such warning.

To scan the new `eqgame.exe`:

1. Make a copy of `myseqserver.ini`.
2. Choose **Offset Finder** in the server window.
3. The path is filled in if EverQuest is running. If it is empty or wrong, choose **Find EQgame.exe** and select the file in your EverQuest folder.
4. Choose **Scan Primary**, then **Scan Secondary**.

After the second scan, the Offset Finder reads your character, zone, position and number of spawns with the new offsets, if the game is running with a character in a zone. Compare them with the game: a wrong value means a wrong offset. Values that can't be right are marked.

Each scan saves the offsets that changed to `myseqserver.ini` and loads them right away. It does not change offsets marked `Not Found`: the patch changed the game code around them, so their patterns in `patterns.ini` need an update. Check [Releases](https://github.com/Bishop-Software/myseqserver/releases) for a version with new patterns. The scans do not cover the `[WorldInfo Offsets]` and `[GroundItem Offsets]` sections, which rarely change. The server has built-in values for entries that are not in the file. If only the game time or the ground items are wrong, add the correct values by hand.

## Command line

| Option | What it does |
| --- | --- |
| `-f <file>` | Uses another file instead of `myseqserver.ini`. The settings and `patterns.ini` are then read from the current folder, with the settings in `config.ini`. |
| `-i` | Installs the server as a Windows service that starts with Windows. The service uses the settings of the user who installs it. If you installed it with version 3.1.0 or older, stop it and install it again. |
| `-d` | Removes the service |

## Build

You need Visual Studio 2022 or later with **Desktop development with C++** and **C++ CMake tools for Windows**. Run this from the repository root in a 64-bit developer prompt (**x64 Native Tools Command Prompt for VS**):

```powershell
cmake -G Ninja -S . -B cmake-build-release -DCMAKE_BUILD_TYPE=Release
cmake --build cmake-build-release
```

The program is then in `cmake-build-release`, with copies of the ini files from `resources`. Only x64 is supported.

## Test

Build first, then run the test programs. They do not need EverQuest.

```powershell
.\cmake-build-release\OffsetScanningTests.exe
.\cmake-build-release\NetworkServerTests.exe
.\cmake-build-release\DebuggerTests.exe
```

## Protocol

[docs/protocol.md](docs/protocol.md) describes what the client and the server send each other.

## License

GPL version 3. See [LICENSE](LICENSE).

The dark theme uses [darkmodelib](https://github.com/ozone10/win32-darkmodelib), under the Mozilla Public License 2.0. See [THIRD-PARTY-NOTICES.txt](third_party/THIRD-PARTY-NOTICES.txt).
