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

#include "UpdateCheck.h"

#include <winhttp.h>

#include <array>
#include <memory>
#include <vector>

using std::string;

const wchar_t* const kLatestRelease = L"https://api.github.com/repos/Bishop-Software/myseqserver/releases/latest";

namespace
{
const size_t kMaxAnswer = 1024 * 1024;
const int kTimeoutMs	= 15000;

struct CloseInternet
{
	void operator()(HINTERNET handle) const
	{
		WinHttpCloseHandle(handle);
	}
};
using Internet = std::unique_ptr<void, CloseInternet>;

using Version = std::array<int, 3>;

// Reads x.y.z at the start of the text. Nothing else may follow, except the end character.
bool ParseVersion(const char* text, char end, Version& version)
{
	for (size_t part = 0; part < version.size(); part++)
	{
		if (part > 0 && *text++ != '.')
			return false;

		int digits	  = 0;
		version[part] = 0;
		for (; *text >= '0' && *text <= '9'; text++)
		{
			if (++digits > 5)
				return false;
			version[part] = version[part] * 10 + (*text - '0');
		}
		if (digits == 0)
			return false;
	}
	return *text == end;
}

const char* SkipSpaces(const char* text)
{
	while (*text == ' ' || *text == '\t' || *text == '\r' || *text == '\n')
		text++;
	return text;
}

string ToText(const Version& version)
{
	return std::to_string(version[0]) + "." + std::to_string(version[1]) + "." + std::to_string(version[2]);
}

// Returns an empty text if there is no good answer
string Download(const std::wstring& url)
{
	URL_COMPONENTS parts	= {sizeof(parts)};
	parts.dwHostNameLength	= (DWORD)-1;
	parts.dwUrlPathLength	= (DWORD)-1;
	parts.dwExtraInfoLength = (DWORD)-1;
	if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts) || !parts.lpszHostName)
		return "";
	const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);

	// GitHub refuses requests without a program name
	Internet session(WinHttpOpen(L"MySEQ-Server", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
	if (!session || !WinHttpSetTimeouts(session.get(), kTimeoutMs, kTimeoutMs, kTimeoutMs, kTimeoutMs))
		return "";
	Internet connection(WinHttpConnect(session.get(), host.c_str(), parts.nPort, 0));
	if (!connection)
		return "";
	const DWORD flags = parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
	Internet request(WinHttpOpenRequest(connection.get(), L"GET", parts.lpszUrlPath, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
	if (!request || !WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request.get(), NULL))
		return "";

	DWORD status	 = 0;
	DWORD statusSize = sizeof(status);
	if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX) || status != 200)
		return "";

	string answer;
	std::vector<char> buffer(16 * 1024);
	for (;;)
	{
		DWORD count = 0;
		if (!WinHttpReadData(request.get(), buffer.data(), (DWORD)buffer.size(), &count) || answer.size() + count > kMaxAnswer)
			return "";
		if (count == 0)
			return answer;
		answer.append(buffer.data(), count);
	}
}
} // namespace

UpdateResult CompareRelease(const string& release, const string& current)
{
	UpdateResult result;

	// In the text of the release notes, the quotes would have a backslash
	const string name = "\"tag_name\"";
	const size_t at	  = release.find(name);
	if (at == string::npos)
		return result;

	const char* text = SkipSpaces(release.c_str() + at + name.size());
	if (*text++ != ':')
		return result;
	text = SkipSpaces(text);
	if (*text++ != '"')
		return result;
	if (*text == 'v')
		text++;

	Version latest, own;
	if (!ParseVersion(text, '"', latest) || !ParseVersion(current.c_str(), '\0', own))
		return result;

	result.answered = true;
	if (latest > own)
		result.version = ToText(latest);
	return result;
}

UpdateResult FindNewerVersion(const std::wstring& url, const string& current)
{
	return CompareRelease(Download(url), current);
}

string ReleasePage(const string& version)
{
	return "https://github.com/Bishop-Software/myseqserver/releases/tag/v" + version;
}

string ProgramVersion()
{
	HRSRC found	   = FindResource(NULL, MAKEINTRESOURCE(VS_VERSION_INFO), RT_VERSION);
	HGLOBAL loaded = found ? LoadResource(NULL, found) : NULL;
	if (!loaded)
		return "";

	// VerQueryValue may write to its input, so give it a copy
	const char* data = (const char*)LockResource(loaded);
	const DWORD size = SizeofResource(NULL, found);
	if (!data || size == 0)
		return "";
	std::vector<char> block(data, data + size);

	VS_FIXEDFILEINFO* info = NULL;
	UINT length			   = 0;
	if (!VerQueryValue(block.data(), TEXT("\\"), (void**)&info, &length) || !info || length < sizeof(*info))
		return "";
	return ToText({HIWORD(info->dwFileVersionMS), LOWORD(info->dwFileVersionMS), HIWORD(info->dwFileVersionLS)});
}
