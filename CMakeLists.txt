cmake_minimum_required(VERSION 3.20)
project(myseqserver CXX)

if (NOT WIN32)
    message(FATAL_ERROR "myseqserver is Windows-only (winsock2, tlhelp32, Win32 GUI APIs).")
endif()

if (NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "myseqserver only supports 64-bit builds. Configure with a 64-bit generator/toolchain (e.g. -A x64, or the CLion x64 Visual Studio toolchain).")
endif()

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_compile_definitions($<$<CONFIG:Debug>:_DEBUG> $<$<CONFIG:Release>:NDEBUG>)

# --- MySEQ.server: the GUI/tray application ---------------------------------
add_executable(MySEQ.server WIN32
    src/MySEQ.server.cpp
    src/AboutDialog.cpp
    src/NetworkServer.cpp
    src/MemReader.cpp
    src/EQGameScanner.cpp
    src/ClientConnection.cpp
    src/Debugger.cpp
    src/OffsetCheck.cpp
    src/OffsetFinder.cpp
    src/PortDialog.cpp
    src/ServerController.cpp
    src/ServerService.cpp
    src/ServerWindow.cpp
    src/StartupOptions.cpp
    src/Theme.cpp
    src/UpdateCheck.cpp
    src/Spawn.cpp
    src/Item.cpp
    src/World.cpp
    src/IniReader.cpp
    src/stdafx.cpp
    MySEQ.server.rc
)
set_target_properties(MySEQ.server PROPERTIES OUTPUT_NAME server)
target_compile_definitions(MySEQ.server PRIVATE WIN32 _WINDOWS)
target_compile_options(MySEQ.server PRIVATE /EHsc /W4 /WX /analyze)
target_link_libraries(MySEQ.server PRIVATE wsock32 iphlpapi ws2_32 psapi kernel32 bcrypt comctl32 shell32 winhttp version)
target_include_directories(MySEQ.server PRIVATE include)
target_precompile_headers(MySEQ.server PRIVATE include/stdafx.h)

# Embed a manifest requesting themed (Common Controls v6) visual styles -
# without it, buttons/edit boxes render with the classic Windows 95 look.
if (MSVC)
    target_link_options(MySEQ.server PRIVATE /MANIFEST:NO)
endif()

# MySEQ.server looks for its .ini files next to the executable. Only patterns.ini
# is needed to start, so copy it into the build output. The Offset
# Finder creates myseqserver.ini there. The settings are in AppData.
add_custom_command(TARGET MySEQ.server POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/resources/patterns.ini"
        "$<TARGET_FILE_DIR:MySEQ.server>"
)

# --- OffsetScanningTests: offline smoke tests for the byte-pattern scanner --
# Exercises EQGameScanner::findEQPointerOffset/findEQAbsolutePointer and
# IniReader::readEscapeStrings against synthetic PE/ini files on disk - no
# real eqgame.exe needed. A plain console app with a process exit code
# (0 = all checks passed), so it's CI-runnable as-is.
# Dark mode for the windows. Third-party code, so without our warning options.
file(GLOB DARKMODELIB_SOURCES third_party/darkmodelib/src/*.cpp)
add_library(darkmodelib STATIC ${DARKMODELIB_SOURCES})
target_include_directories(darkmodelib PRIVATE third_party/darkmodelib/include third_party/darkmodelib/src)
target_compile_definitions(darkmodelib PRIVATE UNICODE _UNICODE _DARKMODELIB_NO_INI_CONFIG)
target_compile_options(darkmodelib PRIVATE /EHsc)
set_target_properties(darkmodelib PROPERTIES CXX_STANDARD 20)
target_link_libraries(darkmodelib PUBLIC comctl32 dwmapi uxtheme gdi32 user32 advapi32)
target_link_libraries(MySEQ.server PRIVATE darkmodelib)
add_executable(OffsetScanningTests
    tests/OffsetScanningTests.cpp
    src/StartupOptions.cpp
    src/OffsetCheck.cpp
    src/EQGameScanner.cpp
    src/NetworkServer.cpp
    src/MemReader.cpp
    src/Spawn.cpp
    src/Item.cpp
    src/World.cpp
    src/IniReader.cpp
    src/stdafx.cpp
)
target_compile_definitions(OffsetScanningTests PRIVATE WIN32 _WINDOWS RESOURCES_DIR="${CMAKE_SOURCE_DIR}/resources")
target_compile_options(OffsetScanningTests PRIVATE /EHsc /W4 /WX /analyze)
target_include_directories(OffsetScanningTests PRIVATE include)
target_link_libraries(OffsetScanningTests PRIVATE wsock32 iphlpapi ws2_32 psapi kernel32 bcrypt shell32)
target_precompile_headers(OffsetScanningTests PRIVATE include/stdafx.h)

# --- NetworkServerTests: offline tests for the connection code ---------------
# Runs the real NetworkServer over loopback with a fake memory reader. Like
# OffsetScanningTests, a console app that exits with 0 if all checks passed.
add_executable(NetworkServerTests
    tests/NetworkServerTests.cpp
    src/ClientConnection.cpp
    src/OffsetCheck.cpp
    src/ServerController.cpp
    src/UpdateCheck.cpp
    src/EQGameScanner.cpp
    src/NetworkServer.cpp
    src/MemReader.cpp
    src/Spawn.cpp
    src/Item.cpp
    src/World.cpp
    src/IniReader.cpp
    src/stdafx.cpp
)
target_compile_definitions(NetworkServerTests PRIVATE WIN32 _WINDOWS)
target_compile_options(NetworkServerTests PRIVATE /EHsc /W4 /WX /analyze)
target_include_directories(NetworkServerTests PRIVATE include)
target_link_libraries(NetworkServerTests PRIVATE wsock32 iphlpapi ws2_32 psapi kernel32 bcrypt winhttp version)
target_precompile_headers(NetworkServerTests PRIVATE include/stdafx.h)

# --- DebuggerTests: offline tests for the debug console ----------------------
# Types commands into the real Debugger with a fake memory reader, and checks
# what it prints. Exits with 0 if all checks passed.
add_executable(DebuggerTests
    tests/DebuggerTests.cpp
    src/Debugger.cpp
    src/MemReader.cpp
    src/Spawn.cpp
    src/Item.cpp
    src/World.cpp
    src/IniReader.cpp
    src/stdafx.cpp
)
target_compile_definitions(DebuggerTests PRIVATE WIN32 _WINDOWS)
target_compile_options(DebuggerTests PRIVATE /EHsc /W4 /WX /analyze)
target_include_directories(DebuggerTests PRIVATE include)
target_link_libraries(DebuggerTests PRIVATE wsock32 iphlpapi ws2_32 psapi kernel32 bcrypt)
target_precompile_headers(DebuggerTests PRIVATE include/stdafx.h)
