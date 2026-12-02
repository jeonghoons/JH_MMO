#pragma once
#include <string>

// 정상 종료 신호(CC3, D-330). 종료는 main 스레드가 한다 — 신호는 이벤트 하나만 켠다.
// 신호: 콘솔 Ctrl+C·Ctrl+Break·창 닫기(OnConsoleCtrl), 표준 입력의 "quit" 한 줄(StartConsoleInput — 시험 스크립트용).
// 종료 중 두 번째 Ctrl+C는 기다리지 않고 바로 끝낸다(멈췄을 때의 탈출구).
// 창 닫기·로그오프는 Windows가 처리기를 약 5초만 기다리므로 그 안에 끝나지 않으면 저장이 보장되지 않는다(Ctrl+C·quit을 쓴다).
namespace Shutdown
{
	// 콘솔 처리기를 등록하고 이벤트를 만든다. main 시작에서 한 번.
	void Init();
	// 종료를 요청한다(어느 스레드든). 두 번째부터는 아무것도 하지 않는다.
	void Request(const char* reason);
	bool IsRequested();
	// 종료 요청까지 기다린다(main 스레드).
	void WaitRequested();
	// 종료가 끝났다(main이 로그를 닫기 직전). 창 닫기 처리기가 이것을 기다린다.
	void MarkDone();
	// 표준 입력을 읽는 스레드를 시작한다. "quit"이면 Request. 입력이 닫히면(EOF — 백그라운드 실행) 아무것도 하지 않고 끝난다.
	void StartConsoleInput();
}
