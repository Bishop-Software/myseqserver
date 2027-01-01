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

#include "ServerService.h"

#include <winsvc.h>

namespace
{
const char* const kServiceName		  = "MySEQServer";
const char* const kServiceDisplayName = "MySEQ Open";

// Windows calls ServiceMain without a way to pass these
const StartupOptions* serviceOptions = NULL;
IniReader* serviceIni				 = NULL;
MemReader* serviceReader			 = NULL;
NetworkServer* serviceServer		 = NULL;

SERVICE_STATUS serviceStatus			  = {};
SERVICE_STATUS_HANDLE serviceStatusHandle = NULL;
bool serviceRunning						  = false;

// Closes a handle of the service manager
class ServiceHandle
{
public:
	explicit ServiceHandle(SC_HANDLE openedHandle) :
		handle(openedHandle)
	{
	}

	~ServiceHandle()
	{
		if (handle)
			CloseServiceHandle(handle);
	}

	ServiceHandle(const ServiceHandle&)			   = delete;
	ServiceHandle& operator=(const ServiceHandle&) = delete;

	SC_HANDLE get() const
	{
		return handle;
	}

private:
	SC_HANDLE handle;
};

void WINAPI ServiceCtrlHandler(DWORD opcode)
{
	if (opcode != SERVICE_CONTROL_STOP)
		return;

	serviceStatus.dwWin32ExitCode = 0;
	serviceStatus.dwCurrentState  = SERVICE_STOPPED;
	SetServiceStatus(serviceStatusHandle, &serviceStatus);

	serviceRunning = false;
}

void LoadIniFiles()
{
	serviceIni->openFile(serviceOptions->offsetsFile);
	serviceIni->openConfigFile(serviceOptions->configFile);
	serviceIni->openOffsetsFile(serviceOptions->patternsFile);
	serviceServer->init(serviceIni);
}

void WINAPI ServiceMain(DWORD, LPSTR*)
{
	serviceStatus.dwServiceType		 = SERVICE_WIN32;
	serviceStatus.dwControlsAccepted = SERVICE_ACCEPT_STOP;

	serviceStatusHandle = RegisterServiceCtrlHandlerA(kServiceName, ServiceCtrlHandler);
	if (!serviceStatusHandle)
		return;

	serviceStatus.dwCurrentState = SERVICE_RUNNING;
	SetServiceStatus(serviceStatusHandle, &serviceStatus);

	serviceRunning = true;

	while (serviceRunning)
	{
		serviceReader->enableDebugPrivileges();

		LoadIniFiles();

		serviceServer->closeListenerSocket();

		// A service will sit here on this step waiting for a client to connect.
		serviceRunning = serviceServer->openListenerSocket(true);
		if (!serviceRunning)
		{
			// Nobody can see an error message here, so let Windows show that the service stopped
			serviceStatus.dwWin32ExitCode			= ERROR_SERVICE_SPECIFIC_ERROR;
			serviceStatus.dwServiceSpecificExitCode = 1;
			serviceStatus.dwCurrentState			= SERVICE_STOPPED;
			SetServiceStatus(serviceStatusHandle, &serviceStatus);
			return;
		}

		serviceServer->openClientSocket();

		// since we are non-blocking, for services, we will reload the ini
		// any new connection.  That way restarting services is not necessary
		// if the offsets are updated.
		LoadIniFiles();

		if (serviceServer->hasOffsets() && serviceReader->openFirstProcess("eqgame"))
		{
			serviceServer->enterReceiveLoop(serviceReader);
		}

		serviceServer->closeClientSocket();

		serviceServer->closeListenerSocket();

		WSACleanup();

		Sleep(3000);
	}
}
} // namespace

bool InstallServerService(const string& configFile)
{
	RemoveServerService();

	char exePath[MAX_PATH + 1] = "";
	GetModuleFileNameA(NULL, exePath, MAX_PATH);

	// The service runs as another user, whose AppData folder is not the one with the settings
	string command = "\"" + string(exePath) + "\" -k \"" + configFile + "\"";

	ServiceHandle manager(OpenSCManagerA(NULL, NULL, SC_MANAGER_ALL_ACCESS));
	if (!manager.get())
		return false;

	// No password: runs as LocalSystem
	ServiceHandle service(CreateServiceA(manager.get(), kServiceName, kServiceDisplayName, SERVICE_ALL_ACCESS,
		SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START, SERVICE_ERROR_NORMAL, command.c_str(), NULL, NULL, NULL, NULL, NULL));
	if (!service.get())
		return false;

	char text[]						 = "This is the MySEQ Open Service for Everquest";
	SERVICE_DESCRIPTIONA description = {text};
	ChangeServiceConfig2A(service.get(), SERVICE_CONFIG_DESCRIPTION, &description);
	return true;
}

bool RemoveServerService()
{
	ServiceHandle manager(OpenSCManagerA(NULL, NULL, SC_MANAGER_ALL_ACCESS));
	if (!manager.get())
		return false;

	ServiceHandle service(OpenServiceA(manager.get(), kServiceName, SERVICE_ALL_ACCESS));
	return service.get() && DeleteService(service.get());
}

void RunServerService(const StartupOptions& options, IniReader& ini, MemReader& reader, NetworkServer& server)
{
	serviceOptions = &options;
	serviceIni	   = &ini;
	serviceReader  = &reader;
	serviceServer  = &server;

	char name[]						= "MySEQServer";
	SERVICE_TABLE_ENTRYA services[] = {{name, ServiceMain}, {NULL, NULL}};
	StartServiceCtrlDispatcherA(services);
}
