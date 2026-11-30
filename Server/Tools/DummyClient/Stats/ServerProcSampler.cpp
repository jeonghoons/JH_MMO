// 서버 프로세스 CPU·메모리 샘플링(옛 BotEngine.cpp에서 옮김, CC4b)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>

#include <string>

#include "Stats/ServerProcSampler.h"
#include "Bot/BotEngine.h"

using namespace std;
using BotEngine::NowUs;

// ---------------------------------------------------------------- 서버 프로세스 샘플링
static DWORD FindPid(const string& name)
{
	HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snap == INVALID_HANDLE_VALUE) return 0;
	PROCESSENTRY32 pe{ sizeof(pe) };
	DWORD pid = 0;
	wstring wname(name.begin(), name.end());
	if (Process32First(snap, &pe))
		do { if (_wcsicmp(pe.szExeFile, wname.c_str()) == 0) { pid = pe.th32ProcessID; break; } } while (Process32Next(snap, &pe));
	CloseHandle(snap);
	return pid;
}

ServerProcSampler::~ServerProcSampler()
{
	if (_handle) CloseHandle(_handle);
}

bool ServerProcSampler::Open(const string& exeName)
{
	DWORD pid = FindPid(exeName);
	if (pid) _handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
	if (_handle) { _lastCpu100ns = Cpu(); _lastWallUs = NowUs(); }
	return _handle != nullptr;
}

unsigned long long ServerProcSampler::Cpu()
{
	FILETIME c, e, k, u;
	if (!GetProcessTimes(_handle, &c, &e, &k, &u)) return 0;
	return ((static_cast<ULONGLONG>(k.dwHighDateTime) << 32) | k.dwLowDateTime) +
		((static_cast<ULONGLONG>(u.dwHighDateTime) << 32) | u.dwLowDateTime);
}

void ServerProcSampler::Sample(double& cpuPct, double& memMb)
{
	cpuPct = 0; memMb = 0;
	if (!_handle) return;
	ULONGLONG cpu = Cpu();
	long long wall = NowUs();
	if (wall > _lastWallUs) cpuPct = (cpu - _lastCpu100ns) / 10.0 / (wall - _lastWallUs) * 100.0;
	_lastCpu100ns = cpu; _lastWallUs = wall;

	PROCESS_MEMORY_COUNTERS pmc{};
	if (GetProcessMemoryInfo(_handle, &pmc, sizeof(pmc))) memMb = pmc.WorkingSetSize / (1024.0 * 1024.0);
}
