#pragma once

// 서버 프로세스의 CPU·메모리 샘플링
class ServerProcSampler
{
public:
	~ServerProcSampler();
	bool Open();
	unsigned long GetPid() const { return _pid; }
	// 서버 CPU 사용률(코어 1개 = 100%)과 메모리(MB)
	bool Sample(double& cpuPct, double& memMb);

private:
	bool ReadCpu(unsigned long long& cpu);

	void* _handle = nullptr;
	unsigned long _pid = 0;
	unsigned long long _lastCpu100ns = 0;
	long long _lastWallUs = 0;
};
