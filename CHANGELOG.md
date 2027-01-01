# Changelog

## 3.3.0

31 December 2026

The server has a dark theme, tells you when there is a new version, and checks the offsets after a scan.

### Before you upgrade

- Exit the server, then extract the zip over the old folder. Your `myseqserver.ini` and your settings are kept.
- If you run the server as a Windows service, stop the service before you extract the zip, and start it again afterwards.
- If your version is older than 3.2.0, read the notes for 3.2.0 too. The program and `offsets.ini` got new names in that version.
- Older clients still work with this version.

### Window

- Dark theme. Choose **Light**, **Dark** or **Same as Windows** under **Tools > Color Theme**.
- The menu shows when a newer version is available, with a link to the download page. The server asks GitHub for this when it starts. It downloads nothing. To turn it off, use **Tools > Look for New Version at Startup**.
- The log shows more: the files in use, the game process, and the zone with its spawn and item counts.

### Offset Finder

- After both scans, it shows your character, zone, position and the number of spawns, read with the new offsets, so you can compare them with the game.
- It warns if some offsets may be wrong.

### Fixed

- The server no longer closes if another program takes its port while you use **Reload**. It shows "Port not open" and works again after a reload or a port change, once the port is free.
- Debug Console: `spo` sets the offset again, `sfa` no longer crashes, and wrong input shows an error. `sfa`, `sft` and `sfs` now scan 4 KB from the start address.

### Removed

- The `console` option. It accepted a client but never answered it. **Tools > Debug Console** is still there. Unknown options now show a message with the valid ones.

## 3.2.0

27 December 2026

The X now closes the server, the program has a shorter name, and the client can check that it matches the server.

### Before you upgrade

- Exit the server, then extract the zip over the old folder. Your `myseqserver.ini` and your settings are kept.
- Delete `MySEQ.server.exe` and `offsets.ini`, and change shortcuts to `server.exe`. The old program would start the old version.
- If you installed the server as a Windows service, stop the service, then run `server.exe -i` as administrator. Running as a service has not been tested in this version.
- If your version is older than 3.1.0, read the notes for 3.1.0 too.
- Older clients still work with this version.

### Window

- The X now closes the server. Use the minimize button to send it to the tray. The Exit button is gone.
- The About window has links to the forums and to the releases.
- Versions have three parts, such as 3.2.0.

### File names

- `MySEQ.server.exe` is now `server.exe`.
- `offsets.ini` is now `patterns.ini`, because it holds the patterns that the Offset Finder searches for.

### Client and server

- The client can now ask which protocol version the server uses. Client 3.1.0 does this, and tells you what to update if they don't match.
- The protocol is described in [docs/protocol.md](https://github.com/Bishop-Software/myseqserver/blob/main/docs/protocol.md).

## 3.1.0

26 December 2026

The server can now create its own offsets file, warns you after an EverQuest patch, and lets you change the port in its window.

### Before you upgrade

- Exit the server, then extract the zip over the old folder. This replaces `offsets.ini` and keeps your `myseqserver.ini`.
- The first start copies your settings from `config.ini` to the new place. A port that you set in `myseqserver.ini` still works.
- From now on, new versions do not bring new offsets. Run both scans after an EverQuest patch.
- If you installed the server as a Windows service, run `MySEQ.server.exe -i` as administrator again, so that it uses the new settings file. Running as a service has not been tested in this version.
- You do not need to update the MySEQ client.

### Installing for the first time

Choose **Find EQgame.exe** if the path is empty, then run **Scan Primary** and **Scan Secondary**. The client gets no game data until both are done.

### Offsets

- The download no longer contains `myseqserver.ini`. If the file is missing, the server opens the Offset Finder, and its two scans create the file.
- When a client connects, the server checks whether your offsets are for the EverQuest build that is running. If not, it says so and offers a scan.
- The Offset Finder fills in the path if EverQuest is running, and says when offsets were not found.

### Port and settings

- **Change** in the server window sets the port. The server uses it right away.
- **Reload** no longer closes the server if the new port can't be used. It keeps the old one.
- The port and other settings are now in `%APPDATA%\MySEQ\server-config.ini`, so upgrades do not touch them.

## 3.0.3

26 December 2026

Offsets for the EverQuest client of December 3, 2026, and fixes for the connection to the client.

### Before you upgrade

- The zip replaces `myseqserver.ini`, `config.ini` and `offsets.ini`. If you changed the port or another setting, note it first.
- You do not need to update the MySEQ client.

### Offsets

- Updated for the 12/3/2026 client.

### Fixed

- An interrupted character switch no longer leaves the next connection without an answer.
- Replies are no longer cut short on a slow connection.
- 172.16.x.x to 172.31.x.x addresses are recognized as local network addresses, so the server window shows the right address.
- 198.19.x.x addresses are skipped when picking the address to show.
- Leftover debug output is gone.

### Other changes

- The zip includes the license.
- There is a [README](https://github.com/Bishop-Software/myseqserver/blob/main/README.md) with instructions for installing the server and updating it after an EverQuest patch.

## 3.0.2

22 November 2026

This list comes from the pull requests for this version.

- Updated the offsets for the 11/12/2026 client.
- The Offset Finder also saves which EverQuest build the offsets are for, and the server window shows its number next to the patch date.
- The Offset Finder writes all offsets in lowercase.

## 3.0.1

21 October 2026

This list comes from the pull requests for this version.

- Updated the offsets for the 10/19/2026 client.
- The Offset Finder finds all offsets again. On the 10/19/2026 client it found only 7 of 24. The new patterns depend less on code that changes with every patch.
- **Scan Primary** and **Scan Secondary** now save changed offsets to `myseqserver.ini` and load them right away. The "Write Offsets to ini file" button is gone.

## 3.0.0

26 September 2026

This list comes from the pull requests for this version.

### New

- The server window has a menu bar, an About window, and a log that shows connections and reloads.
- The window uses the current Windows style and is sharp on high-resolution screens.
- **Tools > Debug Console** opens the debug commands in a window of their own, while the server keeps running.
- The status shows "Connected (no EQ)" if EverQuest is not running, and "Connected (stale)" if the client has sent nothing for 15 seconds.
- The Offset Finder's search patterns moved from `config.ini` to the new file `offsets.ini`.

### Fixed

- The Offset Finder works with the 64-bit EverQuest client.
- Closing the window no longer leaves the server running without a window or tray icon. It goes to the tray instead.
- **Reload** says whether it worked, and no longer crashes if the ini file is not valid.
- A damaged spawn list in the game's memory no longer makes the server hang.
- Several memory and handle leaks are fixed.

### Removed

- The 32-bit version and the separate console version of the server.

## 2.4.1

8 February 2014

- Fixed a buffer overflow in extractToBuffer which would cause the client to display spawns on some machines but not others.
- Added level 105 support in a previous update but didnt make a note of it, so here it is.
- Added concolors by level in a previous update but didnt make a note of it, so here it is.

## 2.3.1

14 March 2013

- Fixed some of the secondary offset scanning code so it will handle searching for different data type patterns.
- Added a debug command, sfu (should have used stfu as it would be funnier), to search for an unsigned int in CharInfo struct, that should point to your character. I added this so I can search for items in primary and secondary, based on their ID. Needs more testing probably.
- Added more secondary offset patterns provided by Fireblade. Thanks.
- Updated offsets to EQLive dated 3-13-2013
- The secondary offset finder will now use the CharInfo offset based on search patterns in config.ini first. If it does not get a match, then it will use what is in the myseqserver.ini file.

## 2.3.0

11 February 2013

- Added some optimizations to server code. The server code is not very cpu intensive already, but this saved 20-40% when testing.
- Fixed a bug where that would cause the client/server to get out of sync.
- Changed how server/client interact when switching characters between multiple EQ sessions. This requires both the client and server to be updated to 2.3.0 or higher to work correctly. This fixes an issue that caused the client/server connection to be lost while switching characters.
- Improved the detection for a running eqgame.exe process. This should require less stopping and restarting the client connection to maintain a MySEQ session operating.

## 2.2.13

24 January 2013

- They /system32 folder will be checked for notepad.exe when using the Edit Offsets button. This helps the button work on newer versions of Windows Server. I normally run EQ on Windows Server 2008 R2, so now the button works. Yea!!!
- Updated Offsets to EQLive dated 1/16/2013
- Added 2 more patterns to secondary offset finder. Thanks Fireblade.

## 2.2.12

14 December 2012

- Added framework for finding secondary offsets. The patterns and masks are not set up to work yet.
- Changed the primary offset finder output text. Maybe it will be less confusing. Maybe not.
- Updated offsets to EQLive dated 12/12/2012. Thanks Fireblade.
- Reverted the Items offset finder patterns and mask to prior to the last big changes. So it is back to working with what is currently on live.
- Moved sending target info after spawns, so on initial startup with a running client that has a target. The target id has something to match. Otherwise targeting only works after retargeting.

## 2.2.9

10 November 2012

- Updated offset finder patterns. Thanks Fireblade.
- Updated offsets to EQLive dated 11/9/2012
- Updated some of debug mode code. It still needs more work.

## 2.2.8

9 November 2012

- Updated server to support ASLR.
- Updated offsets to EQLive dated 11/7/2012

## 2.2.7

26 October 2012

- Moved the 8 bit config settings into the myseqserver.ini file, since it is exe specific.
- Updated offsets to EQLive dated 10/12/2012

## 2.2.6

27 September 2012

- Added the ability for the offset finder to write offsets that have changed to the ini file.
- Updated offsets to EQLive dated 9/27/2012

## 2.2.5

21 September 2012

- Hovering over the minimized system tray icon will now display the server version.
- Starting the server with the port unavailable will no longer increment the port number and continue.
- If you try to start two sessions of the server on the same listening port, it will now give you an error message when it does not find the port available. That session of the server will exit, rather than start up on the next port number.
- Improved the client/server connection behavior. If the client and server are connected and eqgame.exe is not running, it will now properly identify the process when it is started.
- Added sending over the OwnerID in the spawn structures. This is used to identify pets easier.
- Updated offsets to EQLive dated 9/19/2012

## 2.2.4

30 August 2012

- Single left clicking the minimized system tray icon will no longer restore the server. This is to help prevent accidently restoring the server when running EQ in windowed mode.
- Double left clicking the minimized system tray icon will now restore the server to being visible.
- Server config parameters will be stored in config.ini. This is separate from the offsets ini file.
- Added option to start up the server minimized. This option is accessible on the pull down menu from the minimized system tray icon. It can also by edited directly using the StartMinimized parameter in the config.ini file.
- Added a setting in config.ini to use an 8 bit race value in memory. This is enabled by setting EightBitRace=1 in config.ini. Very old clients would use this. Think old trilogy client, for those wanting to know who would have a use for it. This also sets the material parameters to be a 16 bit value in memory.
- Fixed some issues with the server when switching between multiple eqgame.exe sessions.

## 2.2.3

28 July 2012

- Updated myseqserver.ini offsets to EQLive release dated 7-18-2012
- Single left clicking the minimized system tray icon will no longer restore the server. This is to help prevent accidently restoring the server when running EQ in windowed mode.
- Double left clicking the minimized system tray icon will now restore the server to being visible.
- Server config parameters will be stored in config.ini. This is separate from the offsets ini file.
- Added option to start up the server minimized. This option is accessible on the pull down menu from the minimized system tray icon. It can also by edited directly using the StartMinimized parameter in the config.ini file.
- Moved the Smart Offset Finder search patterns and masks into the config.ini.

## 2.2.2

12 July 2012

- Integrated Carpathian's Smart Offset Finder into the server. It will only search for primary offsets in the selected eqgame.exe file.

## 2.2.1

13 March 2012

- Added a displayed IP address. The logic to display this may not always show what you expect for your local lan ip address due to possible virtual interfaces.
- Added a button to display all of your ip addresses in a message box.

## 2.2.0

5 March 2012

- Changed the server from a console application, to a WIN32 API based application.
- Added a dialog window to display basic server information.
- The executable is now server.exe, instead of myseqserver.exe.
- The MySEQ Open Server will now minimize to the System Tray instead of the Taskbar.
- The window title caption of the dialog will be the name of the executable.
- There are now buttons on the dialog to allow editing, and reloading offsets. The edit function brings up the current ini file in use with notepad.
- Running in debug, will bring up a console to interact with.
- Code for minimizing to system tray gracefully borrowed from bobobobo's weblog http://bobobobo.wordpress.com which takes code from http://www.gidforums.com/t-5815.html
- Changing dialog extended style, so button for dialog shows in taskbar: Code taken from #Winprog FAQ http://winprog.org/faq
- I think everything is functional. The old server code will still run fine with this client version. I might have gotten some coding tips from other places. I tried to give credit where I used large hunks of stuff.

## 2.0.0

15 October 2011

- Updated Version to 2.0.0.

## 1.28.1

12 October 2011

- Cleaned up way localhost ip address is looked up.

## 1.28.0

2 October 2011

- The server will now work with versions that have either single and double pointers to ground spawn item offsets.
- The myseqserver.exe will now prompt for UAC control to run with appropriate privledges.
- The IP addresses being listened to by the server, will list out on starting up the server.

## 1.27.3

14 March 2010

- Ground Items Offsets updated to a double in-directed pointer.
- Updated debugger to find ground items based on a double pointer.

## 1.27

18 October 2009

- Added Primary and Offhand offsets. This server requires client version 1.27 or higher.
- This server version is not compatible with older clients.

## 1.26

1 August 2009

- Added -f [filename] option to commandline to allow loading other names of ini files. This option does not allow to specify complete path, only filename with no spaces.

## 1.24.1

11 April 2009

- Changed Index for Cleared Target.
- This Server is compatible with Client 1.24.3 and higher.

## 1.24

9 April 2009

- Added offsets for sending EQ date & time to client. New debug command: `sfw mm/dd/yyyy`. The date is the game date from using /time in game. This is used to find world offsets.
- Updated behavior of target offsets to clear client target when in game target is cleared.
- This Server is compatible with Client 1.19.2 and higher. Only 1.24 client and higher will make use of date & time.

## 1.23

31 January 2009

- Fixed Bug where list of Chars was sending each twice
- This Server is compatible with Client 1.19.2 and higher

## 1.19.3

8 November 2008

- Added Release 1.20.0 content
- Added ability to run under Windows Services.
  - To install as service run "myseqserver -i"
  - To remove windows service run "myseqserver -d"
  - To run as windows service copy myseqserver.ini to the System32 folder.
  - Start and Stop the service using the Service Control Manager (services.msc).
- Fixed some issues with timers.
- Changed display message slightly.
- This version is compatible with the 1.22 Client.

## 1.20.0

22 March 2007

- Added Beta 1.19.2 content
- Added in setproc/getproc packets needed for 1.20 client. Requires 1.20.0 client or greater.
- Fixed some bugs where server could potentially hang and consume CPU during zone changes.
- Changed display message slightly.
- Fixed subtle bug where multiple reconnects could cause spawns and ground items to slowly drop from list.
- Added ground item offset scanner to debugger.

## 1.19.2

27 January 2007 (beta)

- Added ground item detection back into server. Requires Beta 1.19.2 client or greater.

## 1.19.1

23 February 2006

- Fixed a bug whereby if the process name was in uppercase, we would not find process.
- Added 'scan process' debug menu option.

## 1.19.0

22 January 2006

- This server has been completely overhauled. It has been re-written almost entirely in C++.
- The debug modes were completely overhauled. There is now a command line debug interface for assistance in locating new offsets. There are comments in the INI file to assist you with the new debug interface.
- The INI file is completely cleaned out.
- INI file changes are reloaded with each connection, so you do not need to restart the server.
- There is an auto-close feature that closes the server once EQ shuts down.
- These release notes were added back into the server release zipfile.
- There are more messages displayed for normal mode operation.

## 1.18.2

16 December 2005

- v1.18.1 required NET v2.0 in order to work. This new version is identical to v1.18.1 but without the NET v2.0 requirement.

## 1.18.1

10 December 2005

- v1.18.0 was accidentally shipped with debug enabled, requiring a special debug DLL to work. This new version is identical to v1.18.0 but without debug enabled.

## 1.18.0

9 December 2005

- Added new schema flag for walking spawnlist in reverse (required for 12/7/05 patch)
- New offsets for 12/7/2005 update
- Added GPL messages to source, ini and runtime message
- Added new schema flag to allow pSelf to be a direct pointer (required for 11/16/05 patch)
- Removed some unused INI entries
- Added several new debug modes for help in locating offsets

## 1.17.0

10 October 2004

- Server now corrects problem with reversed X + Y offsets in SpawnInfo
  - Existing offset files should work without change.
  - New offset files will have a SchemaVersion=2 line to indicate that the X + Y offsets are NOT reversed...
- Made a Major change to how the Client requests data from the server. This will make the process much more flexible. However it does mean that the new server will ONLY work with client 1.17.0+
- Changed the version number to match the client to help indicate which client + server can talk to each other. Note the build number does not need to match only the Major + minor versions i.e. 1.17.*

## 1.12.0

28 September 2004

- Added the ability to select which EQ Process to monitor when multi-boxing. Note: MySeq Client V1.16.2 or better is required to perform this action.

## 1.11.0

26 November 2003

- Changed the version number becuase there had been multiple versions of Server 1.9b which made it difficult to troubleshoot issues.

## 1.9b

13 October 2003

- Fixed problem with player level when riding a horse - (Added another level of indirection. CharInfoPtr->CharInfo Struct.  CharInfo.SpawnInfoPtr->SpawnInfo Struct.)
