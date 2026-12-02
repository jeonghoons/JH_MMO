#include "pch.h"
#include "Utils/Shutdown.h"
#include <iostream>
#include <thread>

namespace
{
	HANDLE g_requested = nullptr;   // 수동 리셋 이벤트: 종료 요청
	HANDLE g_done = nullptr;        // 수동 리셋 이벤트: 종료 끝(창 닫기 처리기가 기다림)
	std::atomic<bool> g_requestedFlag = false;

	// 콘솔 신호. 처리기는 시스템이 만든 별도 스레드에서 돈다.
	BOOL WINAPI OnConsoleCtrl(DWORD ctrlType)
	{
		switch (ctrlType)
		{
		case CTRL_C_EVENT:
		case CTRL_BREAK_EVENT:
			// 두 번째 Ctrl+C: 종료가 멈췄을 때(응답 없는 DB 등)의 탈출구 — 기본 처리(즉시 종료)로 넘긴다. 마지막 주기 저장 이후 진행은 잃는다.
			if (Shutdown::IsRequested())
			{
				LOG_WARN("Shutdown", "종료 중 두 번째 {} — 기다리지 않고 바로 끝냅니다", ctrlType == CTRL_C_EVENT ? "Ctrl+C" : "Ctrl+Break");
				Logger::Shutdown();
				return FALSE;
			}
			Shutdown::Request(ctrlType == CTRL_C_EVENT ? "Ctrl+C" : "Ctrl+Break");
			return TRUE;   // 처리함 — 프로세스는 main의 종료 절차로 끝난다
		default:
			// 창 닫기·로그오프·시스템 종료: 처리기에서 돌아오면 바로 끝나고, 돌아오지 않아도 약 5초 뒤 강제로 끝난다.
			// 그 안에서 종료 절차가 끝나기를 기다린다(최선). 못 끝내면 큐에 남은 로그만 쓴다.
			Shutdown::Request("console close");
			if (::WaitForSingleObject(g_done, 4500) != WAIT_OBJECT_0)
				Logger::Shutdown();
			return FALSE;
		}
	}
}

void Shutdown::Init()
{
	g_requested = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
	g_done = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
	::SetConsoleCtrlHandler(OnConsoleCtrl, TRUE);
}

void Shutdown::Request(const char* reason)
{
	if (g_requestedFlag.exchange(true))
		return;
	LOG_INFO("Shutdown", "종료 요청: {}", reason);
	::SetEvent(g_requested);
}

bool Shutdown::IsRequested()
{
	return g_requestedFlag.load();
}

void Shutdown::WaitRequested()
{
	::WaitForSingleObject(g_requested, INFINITE);
}

void Shutdown::MarkDone()
{
	::SetEvent(g_done);
}

void Shutdown::StartConsoleInput()
{
	// getline이 입력을 기다리며 막혀 있으므로 join하지 않는다(프로세스가 끝나면 함께 사라짐).
	std::thread([] {
		std::string line;
		while (std::getline(std::cin, line))
		{
			while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
				line.pop_back();
			if (line == "quit")
			{
				Shutdown::Request("console quit");
				return;
			}
			if (!line.empty())
				LOG_INFO("Shutdown", "알 수 없는 콘솔 명령 '{}' — 종료는 quit", line);
		}
	}).detach();
}
