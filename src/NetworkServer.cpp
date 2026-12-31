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
#define _WINSOCK_DEPRECATED_NO_WARNINGS

#include "NetworkServer.h"
#include <stdlib.h>
#include <IPHlpApi.h>

// Upper bound on spawn-list walks, matching the ground-item walk's
// existing cycle guard (see IPT_ground below). Guards against a
// corrupted/cyclic list (offsets out of sync with the running client)
// spinning the receive thread forever -- well above any realistic
// zone's spawn count.
static const int kMaxSpawnWalk = 5000;

// RFC 1918 private ranges: 10.0.0.0/8, 172.16.0.0/12 and 192.168.0.0/16
static bool isPrivateAddress(const in_addr& addr)
{
	return addr.s_net == 10 || (addr.s_net == 172 && addr.s_host >= 16 && addr.s_host <= 31) || (addr.s_net == 192 && addr.s_host == 168);
}

NetworkServer::NetworkServer()
{
	sockAddrSize   = sizeof(sockAddr);
	psockAddrIn	   = (sockaddr_in*)&sockAddr;
	zoneName	   = "StartUp";
	sockClient	   = INVALID_SOCKET;
	LastProcess	   = 0;
	change_process = false;
	pendingSent	   = 0;
	logGameData	   = false;
	loggedNoData   = false;
}

NetworkServer::~NetworkServer(void)
{
	WSACleanup();
}

void NetworkServer::listIPAddresses()
{
	// Logged to the dialog's log pane rather than a blocking MessageBox, so
	// listing addresses doesn't stall the UI and the text can be selected/
	// copied like any other log line.
	vector<string> seen;
	int count = 0;

	auto logIfNew = [&](const string& addr)
	{
		if (count > 10 || find(seen.begin(), seen.end(), addr) != seen.end())
			return;
		seen.push_back(addr);
		count++;
		logEvent("Local IP address: " + addr);
	};

	hostent* localHost = gethostbyname("localhost");
	for (int i = 0; localHost && localHost->h_addr_list[i] != 0; ++i)
	{
		struct in_addr addr;
		memcpy(&addr, localHost->h_addr_list[i], sizeof(struct in_addr));
		logIfNew(inet_ntoa(addr));
	}

	localHost = gethostbyname("");
	for (int i = 0; localHost && localHost->h_addr_list[i] != 0; ++i)
	{
		struct in_addr addr;
		memcpy(&addr, localHost->h_addr_list[i], sizeof(struct in_addr));
		logIfNew(inet_ntoa(addr));
	}
}

bool NetworkServer::openListenerSocket(bool service)
{
	WSADATA wsa;

	if (WSAStartup(MAKEWORD(1, 1), &wsa) != 0)
	{
		MessageBox(NULL, "Error: NetworkServer: Failed to initialize Winsock.", "Failed to initialize Winsock", 0);
		return false;
	}
	// Attempt to get a socket
	sockListener = socket(AF_INET, SOCK_STREAM, 0);
	if (sockListener == INVALID_SOCKET)
	{
		MessageBox(NULL, "Error: NetworkServer: Error creating listener socket.", "Failed to create listener socket.", 0);
		return false;
	}

	// Fill out the sockaddr structure with typical values
	memset(&sockAddr, 0, sockAddrSize);
	psockAddrIn->sin_family = AF_INET;

	psockAddrIn->sin_addr.s_addr = INADDR_ANY;

	// Attempt to bind the listener socket
	psockAddrIn->sin_port = htons(static_cast<u_short>(port));

	if (bind(sockListener, (struct sockaddr*)&sockAddr, sockAddrSize) == SOCKET_ERROR)
	{
		cout << "MySEQServer: Failed binding to port: " << port << endl;
		logEvent("Failed binding to port " + std::to_string(port));
		std::string str("Failed binding to port: ");
		std::stringstream strm;
		strm << dec << port;
		str.append(strm.str());
		str.append("\r\nCheck for a suitable port or currently running MySEQ Server.\r\nExiting.");
		MessageBox(NULL, str.c_str(), "WindSock Error: Failed binding to port.", MB_OK | MB_TOPMOST | MB_ICONERROR);
		return false;
	}

	// Setup the backlog
	if (service)
	{
		if (listen(sockListener, 10) == SOCKET_ERROR)
		{
			MessageBox(NULL, "Error: NetworkServer: Listen request failed.", "Listen request failed", 0);
			return false;
		}
	}
	else
	{
		// Setup the backlog
		if (listen(sockListener, 10) == SOCKET_ERROR)
		{
			MessageBox(NULL, "Error: NetworkServer: Listen request failed.", "Listen request failed", 0);
			return false;
		}
		// Switch to Non-Blocking mode. Accepted client sockets inherit these events.
		WSAAsyncSelect(sockListener, hwnd, 1045, FD_READ | FD_WRITE | FD_CONNECT | FD_CLOSE | FD_ACCEPT);

		TCHAR active_address[128]{};
		hostent* localHost;

		localHost = gethostbyname("localhost");
		for (int i = 0; localHost && localHost->h_addr_list[i] != 0; ++i)
		{
			struct in_addr addr;
			memcpy(&addr, localHost->h_addr_list[i], sizeof(struct in_addr));
			// assign our local host to the designated ip address
			sprintf_s(active_address, "%s", inet_ntoa(addr));
			cout << "MySEQServer: Listening on " << inet_ntoa(addr) << ":" << dec << port << endl;
		}

		// use this to store the current non-localhost address being used
		in_addr current_host;
		current_host.S_un.S_addr = NULL;

		localHost = gethostbyname("");
		for (int i = 0; localHost && localHost->h_addr_list[i] != 0; ++i)
		{
			struct in_addr addr;
			memcpy(&addr, localHost->h_addr_list[i], sizeof(struct in_addr));
			if (addr.s_net == 0)
			{
				// Broadcast address
			}
			else if (addr.s_net == 127)
			{
				// Localhost
			}
			else if (addr.s_net == 169 && addr.s_host == 254)
			{
				// Autoconfig address
			}
			else if (addr.s_net == 192 && addr.s_host == 0)
			{
				// Test-Net-1 address
			}
			else if (addr.s_net == 198 && addr.s_host == 51 && addr.s_lh == 100)
			{
				// Test-Net-2 address
			}
			else if (addr.s_net == 203 && addr.s_host == 0 && addr.s_lh == 113)
			{
				// Test-Net-3 address
			}
			else if (addr.s_net == 192 && addr.s_host == 88 && addr.s_lh == 99)
			{
				// 6 to 4 anycast relays address
			}
			else if (addr.s_net == 198 && (addr.s_host == 18 || addr.s_host == 19))
			{
				// inter-network comms address
			}
			else if (addr.s_net >= 224 && addr.s_net <= 240)
			{
				// Multicast / Limited broadcast address
			}
			else
			{
				if (current_host.S_un.S_addr == NULL)
				{
					memcpy(&current_host, localHost->h_addr_list[i], sizeof(struct in_addr));
					sprintf_s(active_address, "%s", inet_ntoa(addr));
				}
				else
				{
					// we have a value in current host
					// do some handling for lan addresses
					if (isPrivateAddress(addr) && !isPrivateAddress(current_host))
					{
						// our current address does not look like a lan address, so set it.
						memcpy(&current_host, localHost->h_addr_list[i], sizeof(struct in_addr));
					}
					// now update for better (lower) addresses on the same net/host range
					if (addr.s_net == current_host.s_net && addr.s_host == current_host.s_host && ((addr.s_lh < current_host.s_lh) || (addr.s_lh <= current_host.s_lh && addr.s_impno <= current_host.s_impno)))
					{
						memcpy(&current_host, localHost->h_addr_list[i], sizeof(struct in_addr));
					}
				}
				sprintf_s(active_address, "%s", inet_ntoa(current_host));
			}
			cout << "MySEQServer: Listening on " << inet_ntoa(addr) << ":" << dec << port << endl;
		}

		// Set the port in the gui
		if (h_MySEQServer != NULL)
		{
			char buffer[65];
			_itoa_s(port, buffer, 65, 10);
			SetDlgItemText(h_MySEQServer, IDC_TEXT_PORT, (LPCSTR)&buffer);
			// Set the best ip address in the gui
			SetDlgItemText(h_MySEQServer, IDC_TEXT_PRIMARY, (LPCSTR)&active_address);
		}

		logEvent("Listening on " + std::string(active_address) + ":" + std::to_string(port));
	}
	return true;
}

UINT NetworkServer::getPort() const
{
	return port;
}

void NetworkServer::setPort(UINT newPort)
{
	port = newPort;
}

bool NetworkServer::isPortAvailable(UINT portToCheck)
{
	sockaddr_in address{};
	address.sin_family		= AF_INET;
	address.sin_addr.s_addr = INADDR_ANY;
	address.sin_port		= htons(static_cast<u_short>(portToCheck));

	SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
	if (s == INVALID_SOCKET)
		return false;
	bool available = bind(s, (const sockaddr*)&address, sizeof(address)) == 0;
	closesocket(s);
	return available;
}

void NetworkServer::openClientSocket()
{
	// Wait for incoming connections
	sockClient = accept(sockListener, &sockAddr, &sockAddrSize);

	if (sockClient == INVALID_SOCKET)
	{
		MessageBox(NULL, "Error: NetworkServer: Error with connection request.", "Error with connection request", 0);
		ostrstream strm;
		strm << "Error: NetworkServer: Error with connection request 0x" << dec << WSAGetLastError() << ends;
		throw Exception(EXCLEV_ERROR, strm.str());
	}
	// Don't carry a half-finished process switch or reply over from the last connection
	change_process = false;
	pendingOutput.clear();
	pendingSent	 = 0;
	loggedNoData = false;
	spawnParser.clearNetBuffer();

	zoneName = "StartUp";
	if (h_MySEQServer)
	{
		SetDlgItemText(h_MySEQServer, IDC_TEXT_ZONE, _T(""));
		SetDlgItemText(h_MySEQServer, IDC_TEXT_NAME, _T(""));
	}

	cout << "MySEQServer: New connection from: " << inet_ntoa(psockAddrIn->sin_addr) << endl;
	logEvent("New connection from " + std::string(inet_ntoa(psockAddrIn->sin_addr)));
}

void NetworkServer::closeClientSocket()
{
	if (sockClient != INVALID_SOCKET)
	{
		cout << "MySEQServer: Closing client socket" << endl
			 << endl;
		logEvent("Closing client socket");
		closesocket(sockClient);
		sockClient = INVALID_SOCKET;
	}
}

void NetworkServer::closeListenerSocket()
{
	cout << "MySEQServer: Closing listener socket" << endl
		 << endl;
	logEvent("Closing listener socket");
	closesocket(sockListener);
	sockListener = INVALID_SOCKET;
}

void NetworkServer::logEvent(const string& message)
{
	if (!h_MySEQServer)
		return;

	HWND hEdit = GetDlgItem(h_MySEQServer, IDC_LOG_EDIT);
	if (!hEdit)
		return;

	SYSTEMTIME st;
	GetLocalTime(&st);
	char buffer[512];
	sprintf_s(buffer, "[%02d:%02d:%02d] %s\r\n", st.wHour, st.wMinute, st.wSecond, message.c_str());

	logBuffer += buffer;

	// Trim the oldest 50 lines once we hit 200, so the buffer (and the edit
	// control's text length) stays bounded during a long-running session.
	int lineCount = 0;
	for (char c : logBuffer)
		if (c == '\n')
			lineCount++;

	if (lineCount > 200)
	{
		size_t cutAt = 0;
		for (int i = 0; i < 50; i++)
		{
			size_t nl = logBuffer.find('\n', cutAt);
			if (nl == string::npos)
				break;
			cutAt = nl + 1;
		}
		logBuffer.erase(0, cutAt);
	}

	// Rewrite the whole control on each update rather than doing an
	// incremental EM_REPLACESEL insert - the incremental approach showed
	// repaint/ghosting glitches (old and new lines visually overlapping) on
	// a plain EDIT control, while a full SetWindowText always repaints
	// cleanly. The log is small (<=200 lines), so the extra cost is trivial.
	SetWindowText(hEdit, logBuffer.c_str());

	int textLen = GetWindowTextLength(hEdit);
	SendMessage(hEdit, EM_SETSEL, (WPARAM)textLen, (LPARAM)textLen);
	SendMessage(hEdit, EM_SCROLLCARET, 0, 0);
}
bool NetworkServer::requestContains(inc_packet_types pt)
{
	return ((clientRequest & pt) != 0);
}

string NetworkServer::getCharName(MemReaderInterface* mr_intf)
{
	// get current character name
	string rtn	= "";
	QWORD pTemp = 0;
	QWORD nameOff;

	if (offsets[OT_self])
		pTemp = mr_intf->extractRAWPointer(offsets[OT_self]);

	nameOff = spawnParser.offsets[spawnParser.OT_name];
	if (pTemp)
	{
		rtn = mr_intf->extractString(pTemp + nameOff);
	}
	return rtn;
}

void NetworkServer::setOffset(offset_types ot, QWORD value)
{
	offsets[ot] = value;
}

void NetworkServer::init(IniReaderInterface* ir_intf)
{
	spawnParser.init(ir_intf);
	itemParser.init(ir_intf);
	worldParser.init(ir_intf);

	port = ir_intf->readPort();

	setOffset(OT_spawnlist, ir_intf->readIntegerEntry("Memory Offsets", "SpawnHeaderAddr"));
	setOffset(OT_self, ir_intf->readIntegerEntry("Memory Offsets", "CharInfo"));
	setOffset(OT_target, ir_intf->readIntegerEntry("Memory Offsets", "TargetAddr"));
	setOffset(OT_zonename, ir_intf->readIntegerEntry("Memory Offsets", "ZoneAddr"));
	setOffset(OT_ground, ir_intf->readIntegerEntry("Memory Offsets", "ItemsAddr"));
	setOffset(OT_world, ir_intf->readIntegerEntry("Memory Offsets", "WorldAddr"));

	if (h_MySEQServer)
	{
		// Set offsets in GUI
		TCHAR ot_spawnlist[16];
		TCHAR ot_self[16];
		TCHAR ot_target[16];
		TCHAR ot_zonename[16];
		TCHAR ot_ground[16];
		TCHAR ot_world[16];
		// Put in our offsets in a hex format
		sprintf_s(ot_spawnlist, "0x%llx", offsets[OT_spawnlist]);
		sprintf_s(ot_self, "0x%llx", offsets[OT_self]);
		sprintf_s(ot_target, "0x%llx", offsets[OT_target]);
		sprintf_s(ot_zonename, "0x%llx", offsets[OT_zonename]);
		sprintf_s(ot_ground, "0x%llx", offsets[OT_ground]);
		sprintf_s(ot_world, "0x%llx", offsets[OT_world]);
		// Update the dialog
		SetDlgItemText(h_MySEQServer, IDC_TEXT_SPAWNHEADER, ot_spawnlist);
		SetDlgItemText(h_MySEQServer, IDC_TEXT_CHARINFO, ot_self);
		SetDlgItemText(h_MySEQServer, IDC_TEXT_TARGETADDR, ot_target);
		SetDlgItemText(h_MySEQServer, IDC_TEXT_ZONEADDR, ot_zonename);
		SetDlgItemText(h_MySEQServer, IDC_ITEMSADDR, ot_ground);
		SetDlgItemText(h_MySEQServer, IDC_TEXT_WORLDADDR, ot_world);
	}

	cout << "MySEQServer: Port value and memory offsets read in." << endl;
	logEvent("Port value and memory offsets read in");
}

bool NetworkServer::hasOffsets() const
{
	bool hasPrimary = false;
	for (const auto offset : offsets)
		hasPrimary = hasPrimary || offset != 0;

	// Without these, walking the spawn list would follow pointers that aren't there
	return hasPrimary && spawnParser.offsets[Spawn::OT_next] && spawnParser.offsets[Spawn::OT_prev] && spawnParser.offsets[Spawn::OT_name];
}

void NetworkServer::enterReceiveLoop(MemReaderInterface* mr_intf)
{
	bool exitLoop = false;

	while (!exitLoop)
	{
		exitLoop = processReceivedData(mr_intf);
	}
}

QWORD NetworkServer::current_offset(int type)
{
	return offsets[(offset_types)type];
}

bool NetworkServer::sendReply()
{
	int numElements		= (int)spawnParser.getNetBufferSize();
	const char* pHeader = (const char*)&numElements;

	// The number of elements goes first, followed by the array of elements
	pendingOutput.assign(pHeader, pHeader + sizeof(numElements));
	if (numElements)
	{
		const char* pElements = (const char*)spawnParser.getNetBufferStart();
		pendingOutput.insert(pendingOutput.end(), pElements, pElements + numElements * sizeof(netBuffer_t));
		spawnParser.clearNetBuffer();
	}
	pendingSent = 0;

	return flushPendingOutput();
}

bool NetworkServer::flushPendingOutput()
{
	while (hasPendingOutput())
	{
		int sent = send(sockClient, pendingOutput.data() + pendingSent, (int)(pendingOutput.size() - pendingSent), 0);
		if (sent == SOCKET_ERROR)
		{
			int error = WSAGetLastError();
			if (error == WSAEWOULDBLOCK)
				return true; // FD_WRITE tells us when there is room for the rest

			logEvent("Sending to the client failed, error " + std::to_string(error));
			return false;
		}
		pendingSent += sent;
	}
	pendingOutput.clear();
	pendingSent = 0;
	return true;
}

bool NetworkServer::hasPendingOutput() const
{
	return pendingSent < pendingOutput.size();
}

bool NetworkServer::processReceivedData(MemReaderInterface* mr_intf)
{
	int bytesRecvd, maxLoop;
	QWORD pTemp, pTemp2;
	string newZoneName;
	int numSpawns = 0, numItems = 0;

	// Leave new requests unread until the last reply is fully sent. The FD_WRITE
	// handler calls back in here once it is.
	if (hasPendingOutput())
		return false;

	if (LastProcess != mr_intf->getCurrentPID())
	{
		logGameData = true;
		LastProcess = mr_intf->getCurrentPID();
		if (LastProcess)
		{
			std::stringstream strm;
			strm << "Reading game process " << LastProcess << ", base address 0x" << hex << mr_intf->getCurrentBaseAddress();
			logEvent(strm.str());
		}
	}

	// Wait for request from the client
	bytesRecvd = recv(sockClient, (char*)&clientRequest, sizeof(clientRequest), 0);

	// Nothing to read after all, e.g. a notification left over from a closed socket
	if (bytesRecvd == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK)
		return false;

	if (bytesRecvd == 0 || bytesRecvd == SOCKET_ERROR || bytesRecvd != sizeof(clientRequest))
	{
		return true;
	}

	if (change_process) // The last request was to change the process.  So this packet
						// should contain the process id, to switch to
	{
		DWORD originalPID = mr_intf->getCurrentPID();
		cout << "MySEQServer: Setting process to 0x" << hex << clientRequest << endl;
		{
			std::stringstream strm;
			strm << "Setting process to 0x" << hex << clientRequest;
			logEvent(strm.str());
		}
		mr_intf->openFirstProcess("eqgame", false);
		while (1)
		{
			if (mr_intf->getCurrentPID() == (DWORD)clientRequest)
			{
				zoneName = "StartUp";
				SetDlgItemText(h_MySEQServer, IDC_TEXT_ZONE, _T(""));
				SetDlgItemText(h_MySEQServer, IDC_TEXT_NAME, _T(""));
				break;
			}
			if (!mr_intf->openNextProcess("eqgame"))
				break;
		}
		if (mr_intf->getCurrentPID() != (DWORD)clientRequest)
		{
			// we failed to connect to the desired PID
			// lets see if we can open a process
			if (mr_intf->openFirstProcess("eqgame", false))
			{
				if (originalPID != mr_intf->getCurrentPID())
				{
					zoneName = "StartUp";
					SetDlgItemText(h_MySEQServer, IDC_TEXT_ZONE, _T(""));
					SetDlgItemText(h_MySEQServer, IDC_TEXT_NAME, _T(""));
				}
			}
		}
		// the client no longer expects a return packet for this.
		// the client continue requesting data the next tick().
		change_process = false;
		return false;
	}

	// Doesn't depend on the game, so it is answered without a process too
	if (clientRequest == IPT_version)
	{
		spawnParser.packNetBufferVersion(OPT_version, kProtocolVersion);
		spawnParser.pushNetBuffer();
		return !sendReply();
	}

	if (!mr_intf->isValid() || !hasOffsets())
	{
		// we dont have a valid process, or don't know where to look in it
		// send a reply to keep stream connected

		spawnParser.packNetBufferRaw(OPT_process, 0);
		spawnParser.pushNetBuffer();

		if (!loggedNoData)
		{
			loggedNoData = true;
			logEvent(hasOffsets() ? "No game process found, so there is no data to send yet" : "No offsets, so there is no data to send");
		}

		return !sendReply();
	}
	loggedNoData = false;

	// The addresses that this request reads from, for the log
	std::stringstream addresses;
	auto addAddress = [&addresses](const char* name, QWORD address)
	{
		addresses << (addresses.tellp() > 0 ? ", " : "") << name << " ";
		if (address)
			addresses << "0x" << hex << address;
		else
			addresses << "none";
	};

	// Send get_process requests
	if (requestContains(IPT_getproc))
	{
		pTemp = 0;
		MemReader tempMemReader;

		// Look for the first available process match
		tempMemReader.openFirstProcess("eqgame");
		while (tempMemReader.isValid())
		{
			if (offsets[OT_self])
				pTemp = tempMemReader.extractRAWPointer(offsets[OT_self]);

			if (pTemp)
			{
				if (tempMemReader.extractToBuffer(pTemp, spawnParser.rawBuffer.data(), spawnParser.largestOffset))
				{
					// For this type of packet, we only use the gamer name and the PID
					spawnParser.packNetBufferRaw(OPT_process, tempMemReader.getCurrentPID());
					spawnParser.pushNetBuffer();
				}
			}

			// Look for the next available process match
			if (!tempMemReader.openNextProcess("eqgame"))
				break;
		}
	}

	// Send set_process requests
	if (requestContains(IPT_setproc))
	{
		change_process = true;
		return false;
		// client does not expect a return packet now
	}

	// Send zonename requests
	if (requestContains(IPT_zone))
	{
		if (offsets[OT_zonename])
			newZoneName = mr_intf->extractString2(offsets[OT_zonename] - kEQImageBase + (QWORD)mr_intf->getCurrentBaseAddress());

		// Only send zonename response if zone changed
		if (newZoneName != zoneName)
		{
			logGameData = true;
			zoneName	= newZoneName;
			if (h_MySEQServer)
			{
				if (zoneName != "StartUp")
				{
					string charName = getCharName(mr_intf);
					SetDlgItemText(h_MySEQServer, IDC_TEXT_NAME, charName.c_str());
					SetDlgItemText(h_MySEQServer, IDC_TEXT_ZONE, zoneName.c_str());
					// force an update of the spawns count numbers on gui
					loopCount = 50;
				}
				else
				{
					SetDlgItemText(h_MySEQServer, IDC_TEXT_NAME, _T(""));
					SetDlgItemText(h_MySEQServer, IDC_TEXT_ZONE, _T(""));
				}
			}
			spawnParser.packNetBufferStrings(OPT_zone, zoneName, "");
			spawnParser.pushNetBuffer();
		}
	}

	// Send player requests
	if (requestContains(IPT_self))
	{
		pTemp = 0;

		if (offsets[OT_self])
			pTemp = mr_intf->extractRAWPointer(offsets[OT_self]);

		addAddress("self", pTemp);

		if (pTemp)
			if (mr_intf->extractToBuffer(pTemp, spawnParser.rawBuffer.data(), spawnParser.largestOffset))
			{
				spawnParser.packNetBufferRaw(OPT_self, pTemp);
				spawnParser.pushNetBuffer();
			}
	}

	// Send spawnlist requests
	if (requestContains(IPT_spawns))
	{
		pTemp = 0;

		if (offsets[OT_spawnlist])
			pTemp = mr_intf->extractRAWPointer(offsets[OT_spawnlist]);

		/* As of TSS, after shrouds or hover, this pointer may point to a spawn in the
			middle of the list. Back up to the top of the spawn list just to be sure we
			grab the whole thing. */
		for (maxLoop = 0; maxLoop < 2000; maxLoop++)
		{
			if (mr_intf->extractToBuffer(pTemp, spawnParser.rawBuffer.data(), spawnParser.largestOffset))
			{
				if (spawnParser.extractPrevPointer())
					pTemp = spawnParser.extractPrevPointer();
				else
					break;
			}
		}

		addAddress("spawns", pTemp);
		if (pTemp && maxLoop == 2000)
			addresses << " (start of the list not found)";
		loopCount++;

		while (pTemp)
		{
			if (mr_intf->extractToBuffer(pTemp, spawnParser.rawBuffer.data(), spawnParser.largestOffset))
			{
				spawnParser.packNetBufferRaw(OPT_spawns, pTemp);
				spawnParser.pushNetBuffer();
				numSpawns++;
				// Avoid infinite loops from a corrupted/cyclic spawn list
				if ((numSpawns > kMaxSpawnWalk) || (pTemp == spawnParser.extractNextPointer()))
					pTemp = 0;
				else
					pTemp = spawnParser.extractNextPointer();
			}
			else
				pTemp = 0;
		}
		if (loopCount > 20)
		{
			// Update the gui with the spawn/item counts
			if (offsets[OT_spawnlist])
				pTemp = mr_intf->extractRAWPointer(offsets[OT_spawnlist]);

			// Get us to the top of the list
			for (maxLoop = 0; maxLoop < 2000; maxLoop++)
			{
				if (mr_intf->extractToBuffer(pTemp, spawnParser.rawBuffer.data(), spawnParser.largestOffset))
				{
					if (spawnParser.extractPrevPointer())
						pTemp = spawnParser.extractPrevPointer();
					else
						break;
				}
			}
			BYTE result;
			int pcNum = 0, npcNum = 0, corpseNum = 0, tallyCount = 0;
			while (pTemp)
			{
				if (mr_intf->extractToBuffer(pTemp, spawnParser.rawBuffer.data(), spawnParser.largestOffset))
				{
					result = spawnParser.extractRawByte(spawnParser.OT_type);
					switch (result)
					{
						case 0:
							pcNum++;
							break;
						case 1:
							npcNum++;
							break;
						default:
							corpseNum++;
					}
					tallyCount++;
					// Avoid infinite loops from a corrupted/cyclic spawn list
					if ((tallyCount > kMaxSpawnWalk) || (pTemp == spawnParser.extractNextPointer()))
						pTemp = 0;
					else
						pTemp = spawnParser.extractNextPointer();
				}
				else
					pTemp = 0;
			}

			char buffer[65];
			_itoa_s(npcNum, buffer, 65, 10);
			SetDlgItemText(h_MySEQServer, IDC_TEXT_SPAWNS, (LPCSTR)&buffer);
			_itoa_s(pcNum, buffer, 65, 10);
			SetDlgItemText(h_MySEQServer, IDC_TEXT_SPAWNS2, (LPCSTR)&buffer);
			_itoa_s(corpseNum, buffer, 65, 10);
			SetDlgItemText(h_MySEQServer, IDC_TEXT_SPAWNS3, (LPCSTR)&buffer);
		}
	}

	// Send target requests
	if (requestContains(IPT_target))
	{
		pTemp = 0;

		if (offsets[OT_target])
			pTemp = mr_intf->extractRAWPointer(offsets[OT_target]);

		addAddress("target", pTemp);

		if (pTemp)
		{
			if (mr_intf->extractToBuffer(pTemp, spawnParser.rawBuffer.data(), spawnParser.largestOffset))
			{
				spawnParser.packNetBufferRaw(OPT_target, pTemp);
				spawnParser.pushNetBuffer();
			}
			else
			{
				// Send target of spawn ID 99999 (no target)
				spawnParser.packNetBufferEmpty(OPT_target, pTemp);
				spawnParser.pushNetBuffer();
			}
		}
		else
		{
			// Send target of spawn ID 99999 (no target)
			spawnParser.packNetBufferEmpty(OPT_target, pTemp);
			spawnParser.pushNetBuffer();
		}
	}

	// Send grounditem requests
	if (requestContains(IPT_ground))
	{
		pTemp = pTemp2 = 0;
		UINT nameOff;
		string itName = "";
		nameOff		  = itemParser.offsets[itemParser.OT_name];

		if (offsets[OT_ground])
			pTemp2 = mr_intf->extractRAWPointer(offsets[OT_ground]);

		if (pTemp2)
			itName = mr_intf->extractString(pTemp2 + nameOff);

		if (itName.compare(0, 2, "IT") == 0)
		{
			pTemp = pTemp2;
		}
		else if (pTemp2)
		{
			pTemp = mr_intf->extractPointer(pTemp2);
		}
		addAddress("items", pTemp);

		while (pTemp)
		{
			if (mr_intf->extractToBuffer(pTemp, itemParser.rawBuffer.data(), itemParser.largestOffset))
			{
				itemParser.packItemBuffer(OPT_ground);
				spawnParser.packNetBufferFrom(itemParser);
				spawnParser.pushNetBuffer();
				numItems++;
				// Avoid infinite loops
				if ((numItems > 300) || (pTemp == itemParser.extractNextPointer()))
					pTemp = 0;
				else
					pTemp = itemParser.extractNextPointer();
			}
			else
				pTemp = 0;
		}
		if (loopCount > 20)
		{
			// Update the gui with the spawn/item counts
			char buffer[65];
			_itoa_s(numItems, buffer, 65, 10);
			SetDlgItemText(h_MySEQServer, IDC_TEXT_ITEMS, (LPCSTR)&buffer);

			loopCount = 0;
		}
	}

	// Send world requests
	if (requestContains(IPT_world))
	{
		pTemp = 0;

		if (offsets[OT_world])
			pTemp = mr_intf->extractRAWPointer(offsets[OT_world]);

		addAddress("world", pTemp);

		if (pTemp)
			if (mr_intf->extractToBuffer(pTemp, worldParser.rawBuffer.data(), worldParser.largestOffset))
			{
				worldParser.packWorldBuffer(OPT_world);
				spawnParser.packNetBufferWorld(worldParser);
				spawnParser.pushNetBuffer();
			}
	}

	// A request without the spawns has no counts to show, so wait for one that has them
	if (logGameData && requestContains(IPT_spawns))
	{
		logGameData	   = false;
		string summary = "Zone " + (zoneName.empty() || zoneName == "StartUp" ? "unknown" : zoneName) + ": " + std::to_string(numSpawns) + " spawns";
		if (requestContains(IPT_ground))
			summary += ", " + std::to_string(numItems) + " items";
		logEvent(summary);
		logEvent("Addresses: " + addresses.str());
	}

	return !sendReply();
}