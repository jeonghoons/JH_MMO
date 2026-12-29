// 접속 포트를 연 로컬 서버의 CPU·메모리만 측정한다.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <psapi.h>
#include <filesystem>
#include <string>
#include <vector>

#include "Stats/ServerProcSampler.h"
#include "Bot/BotEngine.h"

#pragma comment(lib, "iphlpapi.lib")

using namespace std;
using BotEngine::NowUs;

// 원격 서버와 같은 이름의 로컬 프로세스를 잘못 재지 않도록 루프백만 허용한다.
static DWORD FindListenerPid()
{
	IN_ADDR addr{};
	if (inet_pton(AF_INET, GConfig.host.c_str(), &addr) != 1 || addr.S_un.S_un_b.s_b1 != 127) return 0;
	DWORD size = 0;
	vector<BYTE> buffer;
	DWORD result = ERROR_INSUFFICIENT_BUFFER;
	for (int attempt = 0; attempt < 3 && result == ERROR_INSUFFICIENT_BUFFER; ++attempt)
	{
		buffer.resize(size);
		result = GetExtendedTcpTable(buffer.empty() ? nullptr : buffer.data(), &size, FALSE,
			AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0);
	}
	if (result != NO_ERROR || buffer.empty()) return 0;

	const auto* table = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(buffer.data());
	DWORD pid = 0;
	for (DWORD i = 0; i < table->dwNumEntries; ++i)
	{
		const auto& row = table->table[i];
		if (row.dwLocalAddr != INADDR_ANY && row.dwLocalAddr != addr.s_addr) continue;
		if (ntohs(static_cast<u_short>(row.dwLocalPort)) != GConfig.port) continue;
		if (pid && pid != row.dwOwningPid) return 0;
		pid = row.dwOwningPid;
	}
	return pid;
}

ServerProcSampler::~ServerProcSampler()
{
	if (_handle) CloseHandle(_handle);
}

bool ServerProcSampler::Open()
{
	const DWORD pid = FindListenerPid();
	if (!pid) return false;
	_handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
	if (!_handle) return false;

	WCHAR path[MAX_PATH];
	DWORD len = MAX_PATH;
	const wstring expected(GConfig.serverProc.begin(), GConfig.serverProc.end());
	if (!QueryFullProcessImageNameW(_handle, 0, path, &len) ||
		_wcsicmp(filesystem::path(path).filename().c_str(), expected.c_str()) != 0 || !ReadCpu(_lastCpu100ns))
	{
		CloseHandle(_handle);
		_handle = nullptr;
		return false;
	}
	_pid = pid;
	_lastWallUs = NowUs();
	return true;
}

bool ServerProcSampler::ReadCpu(unsigned long long& cpu)
{
	FILETIME c, e, k, u;
	if (!GetProcessTimes(_handle, &c, &e, &k, &u)) return false;
	cpu = ((static_cast<ULONGLONG>(k.dwHighDateTime) << 32) | k.dwLowDateTime) +
		((static_cast<ULONGLONG>(u.dwHighDateTime) << 32) | u.dwLowDateTime);
	return true;
}

bool ServerProcSampler::Sample(double& cpuPct, double& memMb)
{
	if (!_handle || WaitForSingleObject(_handle, 0) != WAIT_TIMEOUT) return false;
	ULONGLONG cpu;
	PROCESS_MEMORY_COUNTERS pmc{};
	if (!ReadCpu(cpu) || !GetProcessMemoryInfo(_handle, &pmc, sizeof(pmc))) return false;
	const long long wall = NowUs();
	if (wall <= _lastWallUs || cpu < _lastCpu100ns) return false;
	cpuPct = (cpu - _lastCpu100ns) / 10.0 / (wall - _lastWallUs) * 100.0;
	memMb = pmc.WorkingSetSize / (1024.0 * 1024.0);
	_lastCpu100ns = cpu;
	_lastWallUs = wall;
	return true;
}
