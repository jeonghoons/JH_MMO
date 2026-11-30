#pragma once
#include <string>

// 서버 프로세스의 CPU·메모리 샘플링
class ServerProcSampler
{
public:
	~ServerProcSampler();
	bool Open(const std::string& exeName);
	bool IsOpen() const { return _handle != nullptr; }
	// 서버 CPU 사용률(코어 1개 = 100%)과 메모리(MB)
	void Sample(double& cpuPct, double& memMb);

private:
	unsigned long long Cpu();

	void* _handle = nullptr;
	unsigned long long _lastCpu100ns = 0;
	long long _lastWallUs = 0;
};
